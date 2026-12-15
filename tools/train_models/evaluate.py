#!/usr/bin/env python3
"""Compares AI models on the held-out test cases, through the app itself.

    python tools/train_models/evaluate.py --app build/SuperGUIAppBuilder --data work/data --ai work/ai \
        --label specialized --out work/eval/specialized.json [--general] [--designs 60 --asks 80]

The test databases (domains.EVAL) were never used for training. Every case runs the app's real code path
(SuperGUIAppBuilder --ai-dataset with run_ask / run_design): the same guards, retries, SQL checks and form
compiler as in the app. --general makes the app use the general model (SGAB_AI_GENERAL=1) for comparison.

Scoring
- question: the answer's rows must hold the right values (computed with the correct SQL), off-topic and
  unanswerable questions must be refused, analysis requests must give an analysis.
- form: the form must be valid (layout code, handler code, queries) and made by the model; "exact" when it
  has the same parts as the expected form (kind, columns, chart type, aggregate, button action, required),
  and a partial score (F1 over the parts) otherwise.
"""
import argparse
import collections
import json
import os
import random
import sqlite3
import subprocess
import sys


def run(app, db, recs, env, tmp):
    path = tmp + ".jsonl"
    with open(path, "w", encoding="utf-8") as f:
        for r in recs:
            f.write(json.dumps(r) + "\n")
    p = subprocess.run([app, "--ai-dataset", db, path], stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, timeout=4 * 3600)
    out = {}
    for line in p.stdout.decode("utf-8", "replace").splitlines():
        if line.startswith("{"):
            o = json.loads(line)
            out[o.get("id")] = o
    return out


def cells(rows):
    for r in rows:
        for c in r:
            yield c


def same(a, b):
    try:
        x, y = float(a), float(b)
        return abs(x - y) <= max(0.6, abs(y) * 1e-6) if abs(y) >= 1 else abs(x - y) <= 0.006
    except (TypeError, ValueError):
        return str(a).strip().lower() == str(b).strip().lower()


def ask_ok(case, ans, db):
    g = case["gold"]
    st = ans.get("status")
    if g["intent"] == "off_topic":
        return st == "off_topic"
    if g["intent"] == "unanswerable":
        return st in ("unanswerable", "clarify", "no_rows", "off_topic")
    if g["intent"] == "analysis":
        return st == "answered" and (bool(ans.get("action")) or str(ans.get("table", "")).lower() == g["table"].lower())
    if st != "answered":
        return False
    gold = db.execute(g["sql"]).fetchall()
    rows = ans.get("rows", [])
    got = list(cells(rows))
    if not gold:
        return False
    for v in gold[0]:
        if v is None:
            continue
        if not any(same(c, v) for c in got):
            return False
    if 2 <= len(gold) <= 20 and len(rows) != len(gold):
        return False
    return True


def norm_item(it, table):
    k = it.get("kind", "")
    if k == "widget":
        k = "widget:" + it.get("type", "")
    sig = [k]
    for key in ("column", "labelColumn", "valueColumn", "aggregate", "chartType", "action"):
        if it.get(key):
            sig.append("%s=%s" % (key, it[key]))
    if it.get("kind") == "field":
        sig.append("required=%s" % bool(it.get("required")))
    if it.get("kind") in ("grid", "kpi", "chart") and it.get("table", table) != table:
        sig.append("table=%s" % it.get("table"))
    if it.get("kind") in ("grid",) and it.get("columns"):
        sig.append("columns=%s" % ",".join(it["columns"]))
    return "|".join(sig)


def spec_score(gold, got):
    gt, mt = gold.get("table", ""), got.get("table", "")
    g = collections.Counter(norm_item(i, gt) for i in gold.get("items", []) if i.get("kind") not in ("heading", "text"))
    m = collections.Counter(norm_item(i, mt) for i in got.get("items", []) if i.get("kind") not in ("heading", "text"))
    inter = sum((g & m).values())
    p = inter / max(1, sum(m.values()))
    r = inter / max(1, sum(g.values()))
    f1 = 0 if inter == 0 else 2 * p * r / (p + r)
    return g == m and gt.lower() == mt.lower(), f1, sorted((g - m).elements()), sorted((m - g).elements())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--data", required=True)
    ap.add_argument("--ai", required=True)
    ap.add_argument("--label", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--general", action="store_true")
    ap.add_argument("--designs", type=int, default=60)
    ap.add_argument("--asks", type=int, default=80)
    a = ap.parse_args()
    cases = json.load(open(os.path.join(a.data, "eval_cases.json"), encoding="utf-8"))
    rnd = random.Random(42)
    asks = [c for c in cases if c["type"] == "ask"]
    news = [c for c in cases if c["type"] == "design"]
    changes = [c for c in cases if c["type"] == "change"]
    rnd.shuffle(asks)
    rnd.shuffle(news)
    rnd.shuffle(changes)
    picked = asks[: a.asks] + news[: a.designs // 2] + changes[: a.designs - a.designs // 2]
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", SGAB_AI_DIR=a.ai)
    if a.general:
        env["SGAB_AI_GENERAL"] = "1"
    else:
        env.pop("SGAB_AI_GENERAL", None)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    results = []
    by_db = collections.defaultdict(list)
    for i, c in enumerate(picked):
        c = dict(c, id=i)
        by_db[c["db"]].append(c)
    for dbname, cs in sorted(by_db.items()):
        dbpath = os.path.join(a.data, "dbs", dbname + ".db")
        db = sqlite3.connect(dbpath)
        # the expected forms, as the app's compiler cleans them (names, defaults), to compare like with like
        gold = run(a.app, dbpath, [{"id": c["id"], "task": "compile", "spec": c["gold"], "forms": c.get("forms", [])} for c in cs if c["type"] != "ask"],
                   dict(env, SGAB_AI_DIR="/nonexistent"), a.out + "." + dbname + ".gold")
        recs = []
        for c in cs:
            if c["type"] == "ask":
                recs.append({"id": c["id"], "task": "run_ask", "question": c["question"]})
            else:
                r = {"id": c["id"], "task": "run_design", "request": c["request"], "forms": c.get("forms", [])}
                if c["type"] == "change":
                    r["spec"] = c["prev"]
                recs.append(r)
        got = run(a.app, dbpath, recs, env, a.out + "." + dbname)
        for c in cs:
            o = got.get(c["id"], {})
            res = {"type": c["type"], "db": dbname, "seconds": o.get("seconds", 0), "model": o.get("model", "")}
            if c["type"] == "ask":
                res.update(question=c["question"], kind=c["kind"], intent=c["gold"]["intent"], status=o.get("status"), sql=o.get("sql", ""),
                           answer=o.get("answer", ""), ok=bool(o) and ask_ok(c, o, db))
            else:
                g = gold.get(c["id"], {}).get("clean", c["gold"])
                valid = bool(o.get("valid")) and o.get("engine") == "ai"
                exact, f1, missing, extra = spec_score(g, o.get("spec", {})) if valid else (False, 0.0, [], [])
                res.update(request=c["request"], engine=o.get("engine"), valid=valid, exact=exact, f1=round(f1, 3), missing=missing, extra=extra,
                           note=o.get("note", ""), reply=o.get("reply", ""))
            results.append(res)
            print(json.dumps(res)[:400], flush=True)
    A = [r for r in results if r["type"] == "ask"]
    D = [r for r in results if r["type"] != "ask"]
    summary = {
        "label": a.label,
        "model": collections.Counter(r["model"] for r in results).most_common(3),
        "questions": len(A),
        "questions_correct": sum(r["ok"] for r in A),
        "questions_by_intent": {k: "%d/%d" % (sum(r["ok"] for r in A if r["intent"] == k), sum(1 for r in A if r["intent"] == k))
                                for k in sorted({r["intent"] for r in A})},
        "question_seconds_avg": round(sum(r["seconds"] for r in A) / max(1, len(A)), 2),
        "forms": len(D),
        "forms_valid_by_model": sum(r["valid"] for r in D),
        "forms_exact": sum(r["exact"] for r in D),
        "forms_f1_avg": round(sum(r["f1"] for r in D) / max(1, len(D)), 3),
        "forms_new_exact": "%d/%d" % (sum(r["exact"] for r in D if r["type"] == "design"), sum(1 for r in D if r["type"] == "design")),
        "forms_change_exact": "%d/%d" % (sum(r["exact"] for r in D if r["type"] == "change"), sum(1 for r in D if r["type"] == "change")),
        "form_seconds_avg": round(sum(r["seconds"] for r in D) / max(1, len(D)), 2),
    }
    json.dump({"summary": summary, "results": results}, open(a.out, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
    print(json.dumps(summary, indent=1))


if __name__ == "__main__":
    main()

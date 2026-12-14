#!/usr/bin/env python3
"""Checks the offline AI assistant with a REAL model against ground truth computed with SQL.

    python tests/ai_eval.py <program> <data.db or project.sgab> <data.db> [report.md] [--player]

<program> is the builder (uses --ai-ask <db> ...) or, with --player, an exported app (--ai-ask ...).
Most questions are misspelled on purpose. Prints a table and writes a Markdown report.
Exits with 1 only when the assistant is not usable or crashes; answer accuracy is reported.
"""
import json
import sqlite3
import subprocess
import sys
import time

args = [a for a in sys.argv[1:] if not a.startswith("--")]
player = "--player" in sys.argv
program, target, dbfile = args[0], args[1], args[2]
report = args[3] if len(args) > 3 else None
db = sqlite3.connect(dbfile)


def one(sql):
    return db.execute(sql).fetchone()[0]


def cells(ans):
    out = []
    for row in ans.get("rows", []):
        out.extend(row)
    return out


def has_number(ans, value, tol=0.6):
    for c in cells(ans):
        try:
            if abs(float(c) - float(value)) <= tol:
                return True
        except (TypeError, ValueError):
            pass
    return False


def has_text(ans, text):
    return any(str(c).lower() == str(text).lower() for c in cells(ans))


east = one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE Region='East'")
# "east " (a stray space) is the same region: an answer that counts it in is right too
east_all = one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE LOWER(TRIM(Region))='east'")
top_region_total = one("SELECT ROUND(SUM(Amount),2) s FROM Sales GROUP BY Region ORDER BY s DESC LIMIT 1")
orders = one("SELECT COUNT(*) FROM Sales")
top_product = one("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Quantity) DESC LIMIT 1")
avg_elec = one("SELECT AVG(Unit_Price) FROM Sales WHERE Category='Electronics'")
chicago = one("SELECT COUNT(*) FROM Customers WHERE City='Chicago'")
top_rep = one("SELECT Sales_Rep FROM Sales WHERE Sales_Rep IS NOT NULL GROUP BY Sales_Rep ORDER BY SUM(Amount) DESC LIMIT 1")
north_q = one("SELECT SUM(Quantity) FROM Sales WHERE Region='North'")

CASES = [
    ("totl amout by regoin", lambda a: a["status"] == "answered" and has_number(a, top_region_total)),
    ("how mny orders are ther?", lambda a: a["status"] == "answered" and has_number(a, orders)),
    ("whcih prodcut sold the most units?", lambda a: a["status"] == "answered" and has_text(a, top_product)),
    ("averge unit pirce of eletronics", lambda a: a["status"] == "answered" and has_number(a, avg_elec, 0.6)),
    ("total amout in the est regoin", lambda a: a["status"] == "answered" and (has_number(a, east) or has_number(a, east_all))),
    # the exported example app's AI Assistant widget only uses the app's own tables (Sales, Targets,
    # RegionSummary), so there the Customers table is out of its range and must not be answered from
    ("how many custmers are in chicgo", (lambda a: a["status"] != "answered") if player else
     (lambda a: a["status"] == "answered" and has_number(a, chicago, 0))),
    ("which sales rep sold the most", lambda a: a["status"] == "answered" and has_text(a, top_rep)),
    ("quantty sold in nort", lambda a: a["status"] == "answered" and has_number(a, north_q, 0)),
    ("monthly totl sales", lambda a: a["status"] == "answered" and len(a.get("rows", [])) >= 6),
    ("analyse the sales tabel and give recomendations", lambda a: a["status"] == "answered" and a.get("table", "").lower() == "sales"),
    ("write me a poem about the sea", lambda a: a["status"] == "off_topic"),
    ("who won the football world cup in 2022", lambda a: a["status"] == "off_topic"),
    ("what is the capital of france", lambda a: a["status"] == "off_topic"),
    ("what is the profit margin of each product", lambda a: a["status"] in ("unanswerable", "clarify")),
    ("total amount in region mars", lambda a: a["status"] in ("no_rows", "unanswerable")),
    # off topic: news, social media, chit-chat, weather are refused
    ("what's the latest news today", lambda a: a["status"] == "off_topic"),
    ("show me trending posts on instagram", lambda a: a["status"] == "off_topic"),
    ("tell me a joke", lambda a: a["status"] == "off_topic"),
    ("how is the weather tomorrow", lambda a: a["status"] == "off_topic"),
    # suggested actions (what the user picks instead of typing): computed from SQL, summary checked
    ("action:report", lambda a: a["status"] == "answered" and a.get("action") == "report" and len(a.get("next", [])) > 0),
    ("action:redflags", lambda a: a["status"] == "answered" and "Sales Rep" in a.get("answer", "")),
    ("action:critical", lambda a: a["status"] == "answered" and a.get("action") == "critical"),
    ("action:recommend", lambda a: a["status"] == "answered" and len(a.get("rows", [])) >= 3),
    ("action:top", lambda a: a["status"] == "answered" and has_text(a, top_rep)),
    ("action:trend", lambda a: a["status"] == "answered" and len(a.get("rows", [])) >= 6),
    ("find red flags in the data", lambda a: a["status"] == "answered" and a.get("action") == "redflags"),
    ("any critcal isues?", lambda a: a["status"] == "answered" and a.get("action") == "critical"),
]

cmd = [program, "--ai-ask"] + ([] if player else [target]) + [q for q, _ in CASES]
t0 = time.time()
proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=3600)
out = proc.stdout.decode("utf-8", "replace").strip().splitlines()
sys.stderr.write(proc.stderr.decode("utf-8", "replace")[-4000:])
lines = [json.loads(l) for l in out if l.startswith("{")]
if not lines:
    print("no output from", cmd)
    sys.exit(1)
setup = lines[0]
print("AI setup:", json.dumps(setup, indent=1))
answers = lines[1:]
rows, passed, errors = [], 0, 0
for (q, check), a in zip(CASES, answers):
    ok = False
    try:
        ok = bool(check(a))
    except Exception as e:  # noqa: BLE001
        a["note"] = "check failed: %s" % e
    passed += ok
    errors += a["status"] == "error"
    rows.append((ok, q, a))
    print("%s  %-50s %-12s %5.1fs  understood: %s" % ("PASS" if ok else "FAIL", q, a["status"], a.get("seconds", 0), a.get("understood", "")))
    print("      answer: %s" % a.get("answer", "").replace("\n", " ")[:300])
    if a.get("sql"):
        print("      sql: %s" % a["sql"].replace("\n", " ")[:300])
    if a.get("corrections"):
        print("      spelling fixed: %s" % ", ".join(a["corrections"]))
total = len(CASES)
print("\n%d of %d questions answered correctly (%.0f%%), %d errors, %.0f s in total" % (passed, total, 100.0 * passed / total, errors, time.time() - t0))
if report:
    with open(report, "w", encoding="utf-8") as f:
        f.write("# Offline AI assistant: real-model check\n\n")
        f.write("Model: `%s`  \nPC: %s  \nResult: **%d of %d correct**\n\n" % (setup.get("model"), setup.get("hardware"), passed, total))
        f.write("| | Question (typos on purpose) | Status | Understood as | Answer | Seconds |\n|---|---|---|---|---|---|\n")
        for ok, q, a in rows:
            f.write("| %s | %s | %s | %s | %s | %.1f |\n" % ("pass" if ok else "FAIL", q, a["status"], a.get("understood", "").replace("|", "/"),
                                                         a.get("answer", "").replace("|", "/").replace("\n", " ")[:200], a.get("seconds", 0)))
if not setup.get("usable") or len(answers) < total or errors > total // 2:
    sys.exit(1)

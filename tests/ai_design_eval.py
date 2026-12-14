#!/usr/bin/env python3
"""Checks the AI app designer with the real local model (CI): misspelled requests and chat changes.

usage: ai_design_eval.py <SuperGUIAppBuilder> <project.sgab> <report.md>
Every answer must be a working form (valid layout, code that compiles, queries that run) made by
the model itself, not by the built-in fallback. The report is uploaded with the screenshots.
"""
import json
import os
import subprocess
import sys

exe, project, report = sys.argv[1:4]
# request, then what the result must contain (widget types, or text of the plain-language summary)
cases = [
    ("form to add new custmers with name, city and credit limt, name is requird", ["LineEdit:", "Button:", "Please fill in|checks that"]),
    ("add a delete buton and a list of the customers below", ["DataGrid:", "deletes the"]),
    ("--new", []),
    ("sales dashbord with totl amount, number of orders and a chart of amount by regoin", ["KpiCard:", "Chart:", "Region"]),
    ("make the chart a pie chart", ["pie chart"]),
    ("--new", []),
    ("list of sales with a serch box and a filter by prodcut", ["SearchBox:", "ComboBox:", "DataGrid:"]),
    ("add an AI assistant below the list", ["AiAssistant:"]),
    # not about designing the app: refused, nothing built
    ("what's the latest news?", ["OFFTOPIC"]),
    ("tell me a joke about sales", ["OFFTOPIC"]),
]
requests = [c[0] for c in cases]
expect = [c[1] for c in cases if c[0] != "--new"]
env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
p = subprocess.run([exe, "--ai-design", project, "--require-model"] + requests, env=env,
                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=3000)
out = p.stdout.decode("utf-8", "replace")
lines = [json.loads(l) for l in out.splitlines() if l.startswith("{")]
md = ["# AI app designer with the real model", "", "exit code: %d" % p.returncode, ""]
if lines:
    md += ["Setup: %s (model: %s, %s)" % (lines[0].get("setup"), lines[0].get("model"), lines[0].get("hardware")), ""]
ok = p.returncode == 0 and len(lines) == 1 + len([r for r in requests if r != "--new"])
import re
for idx, r in enumerate(lines[1:]):
    text = " ".join(r.get("widgets", []) + r.get("summary", []) + (["OFFTOPIC"] if r.get("offTopic") else []))
    missing = [e for e in (expect[idx] if idx < len(expect) else []) if not re.search(e, text)]
    if missing:
        ok = False
    md += ["## %s" % r["request"], "",
           "- engine: **%s**, valid: **%s**, refused as off topic: **%s**, %.1f s" % (r.get("engine"), r.get("valid"), bool(r.get("offTopic")), r.get("seconds", 0)),
           "- reply: %s" % r.get("reply")]
    if r.get("note"):
        md.append("- note: %s" % r["note"])
    if r.get("understood"):
        md.append("- understood: %s" % ", ".join(r["understood"]))
    for f in r.get("fixes", []):
        md.append("- fixed: %s" % f)
    for s in r.get("summary", []):
        md.append("  - %s" % s)
    md += ["- widgets: %s" % ", ".join(r.get("widgets", []))]
    md += ["- **MISSING: %s**" % ", ".join(missing) if missing else "- has everything asked for", ""]
    if not r.get("valid") or (r.get("engine") != "ai" and not r.get("offTopic")):
        ok = False
md += ["", "stderr (last lines):", "```", "\n".join(p.stderr.decode("utf-8", "replace").splitlines()[-15:]), "```"]
with open(report, "w", encoding="utf-8") as f:
    f.write("\n".join(md) + "\n")
print("\n".join(md))
sys.exit(0 if ok else 1)

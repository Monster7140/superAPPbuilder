#!/usr/bin/env python3
"""Checks which model the app picks on this (possibly simulated) PC and, with questions, that it answers.

    python tests/check_model_choice.py <builder> <project.sgab> <expected model regex> [question ...]

SGAB_AI_DIR / SGAB_AI_FAKE_CORES / SGAB_AI_FAKE_RAM_MB in the environment simulate other PCs.
"""
import json
import re
import subprocess
import sys

program, project, expect = sys.argv[1:4]
questions = sys.argv[4:]
proc = subprocess.run([program, "--ai-ask", project] + questions, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=3600)
out = proc.stdout.decode("utf-8", "replace")
print(out)
lines = [l for l in out.splitlines() if l.startswith("{")]
if not lines:
    print(proc.stderr.decode("utf-8", "replace"))
    sys.exit("no output from " + program)
info = json.loads(lines[0])
model = info.get("model", "")
if not re.search(expect, model):
    sys.exit("expected a model matching %r, the app chose %r (%s)" % (expect, model, info.get("message")))
print("model chosen:", model)
answers = [json.loads(l) for l in lines[1:]]
if len(answers) < len(questions):
    sys.exit("only %d of %d questions answered" % (len(answers), len(questions)))
for a in answers:
    if a.get("status") != "answered" or not a.get("rows"):
        sys.exit("bad answer: %s" % json.dumps(a)[:500])
    print("answer:", json.dumps(a)[:300])

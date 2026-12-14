#!/usr/bin/env python3
"""A tiny stand-in for llama.cpp's llama-server, used by the unit tests (no model needed).

It accepts the same command line (-m, --host, --port, --api-key, ...), answers /health and
/v1/chat/completions, and returns scripted answers that exercise every path of the assistant:
spelling fixes, SQL retries, off-topic and unanswerable questions, empty results, analysis and
the number check.
"""
import json
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer


def arg(name, default=None):
    a = sys.argv
    return a[a.index(name) + 1] if name in a and a.index(name) + 1 < len(a) else default


PORT = int(arg("--port", "8080"))
KEY = arg("--api-key", "")


def plan(user):
    text = user.lower()
    q = text.splitlines()[0]
    for line in text.splitlines():
        if line.startswith("the question with spelling fixed may be:"):
            q = line.split(":", 1)[1]
    retry = "previous query failed" in text or "not accepted" in text

    def out(intent, sql="", table="Sales", reason="", understood=None):
        return {"understood": understood or q.strip().capitalize(), "intent": intent, "table": table, "sql": sql, "reason": reason}

    if "poem" in q or "weather" in q:
        return out("off_topic", table="", reason="Not about the data.")
    if "profit margin" in q:
        return out("unanswerable", reason="There is no cost column, so profit margin cannot be computed.")
    if "how many orders" in q and not retry:
        return out("analysis", table="Sales")   # a small model may do this: the app must insist on SQL
    if "analy" in q or "recommend" in q:
        return out("analysis", table="sales")
    if "broken" in q and not retry:
        return out("sql", 'SELECT "Nope" FROM "Sales"')  # SQLite would read "Nope" as text: the app must reject it
    if "mars" in q:
        return out("sql", "SELECT SUM(\"Amount\") AS Total FROM \"Sales\" WHERE \"Region\" = 'Mars'")
    if "drop" in q:
        return out("sql", 'DROP TABLE "Sales"')
    if "most units" in q:
        if "not an average" in text and retry:
            return out("sql", 'SELECT "Product", SUM("Quantity") AS Units FROM "Sales" GROUP BY "Product" ORDER BY Units DESC LIMIT 1')
        return out("sql", 'SELECT "Product", AVG("Quantity") AS Units FROM "Sales" GROUP BY "Product" ORDER BY Units DESC LIMIT 1')
    if "region" in q and "east" in q:
        # lower-case value on purpose: the app must fix it to 'East'
        return out("sql", "SELECT ROUND(SUM(\"Amount\"), 2) AS Total_Amount FROM \"Sales\" WHERE \"Region\" = 'est'")
    if "region" in q:
        return out("sql", 'SELECT "Region", ROUND(SUM("Amount"), 2) AS Total_Amount FROM "Sales" GROUP BY "Region" ORDER BY Total_Amount DESC')
    return out("sql", 'SELECT COUNT(*) AS Orders FROM "Sales"')


def explain(user):
    if user.startswith("Summarize:"):
        # summary of an action's findings: the first finding, copied (numbers stay grounded)
        lines = [l for l in user.splitlines() if l.startswith("- ")]
        if "Recommendations" in user.splitlines()[0]:
            return "Main point: the total is 999999999."   # an invented number: the app must drop it
        return "Main finding: " + (lines[0][2:] if lines else "nothing special.")
    if "lie" in user.lower().split("question:", 1)[-1].splitlines()[0]:
        return "The total is 123456789."
    lines = user.splitlines()
    for i, line in enumerate(lines):
        if line.startswith("Result (") and i + 2 < len(lines):
            return "The first result row is: %s." % lines[i + 2]
        if line.startswith("Findings of the analysis") and i + 1 < len(lines):
            return "Main finding: " + lines[i + 1].lstrip("- ")
    return "Done."


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def authorized(self):
        return not KEY or self.headers.get("Authorization", "") == "Bearer " + KEY

    def do_GET(self):
        if self.path == "/health" and self.authorized():
            self.send(200, {"status": "ok"})
        else:
            self.send(401, {"error": "unauthorized"})

    def do_POST(self):
        if not self.authorized():
            self.send(401, {"error": "unauthorized"})
            return
        req = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))) or b"{}")
        user = [m["content"] for m in req.get("messages", []) if m.get("role") == "user"][-1]
        if req.get("response_format"):
            content = json.dumps(plan(user))
        else:
            content = explain(user)
        self.send(200, {"choices": [{"message": {"role": "assistant", "content": content}}]})


HTTPServer(("127.0.0.1", PORT), Handler).serve_forever()

#!/usr/bin/env python3
"""A stand-in for llama-server in the AI app designer tests (no model needed).

Answers /health and /v1/chat/completions like llama-server. The answer depends on the last
user message:
  * "BROKEN"   -> the first answer is not JSON (the designer must ask again), the second is fine
  * "TYPOS"    -> a spec with misspelled table/column names and a widget of a made-up type
  * otherwise  -> a valid data-entry spec for Customers with a custom-code button
Every request body is appended (one JSON per line) to the file named by MOCK_DESIGNER_LOG.
"""
import json
import os
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

port = 8080
args = sys.argv[1:]
for i, a in enumerate(args):
    if a == "--port" and i + 1 < len(args):
        port = int(args[i + 1])

GOOD = {
    "message": "I made a form to add customers, with a list and a button that counts them.",
    "title": "Customer entry",
    "table": "Customers",
    "mode": "add",
    "items": [
        {"kind": "heading", "text": "Customer entry"},
        {"kind": "field", "column": "Customer", "required": True},
        {"kind": "field", "column": "City"},
        {"kind": "field", "column": "Credit_Limit", "label": "Credit limit"},
        {"kind": "button", "text": "Save", "action": "save"},
        {"kind": "button", "text": "How many?", "action": "custom",
         "code": "app.message('There are ' + db.scalar('SELECT COUNT(*) FROM Customers') + ' customers.');"},
        {"kind": "grid", "table": "Customers"},
    ],
}

TYPOS = {
    "message": "Here is a sales overview.",
    "title": "Sales overview",
    "table": "sale",
    "mode": "view",
    "items": [
        {"kind": "kpi", "title": "Revenue", "valueColumn": "amont", "aggregate": "sum"},
        {"kind": "chart", "labelColumn": "regon", "valueColumn": "Amount", "chartType": "pie"},
        {"kind": "widget", "type": "Hologram", "name": "holo1"},
        {"kind": "field", "column": "NoSuchColumn"},
        {"kind": "button", "text": "Broken code", "action": "custom", "code": "if (x > { oops"},
        {"kind": "grid"},
    ],
}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _send(self, code, obj):
        body = json.dumps(obj).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path.startswith("/health"):
            self._send(200, {"status": "ok"})
        else:
            self._send(404, {"error": "not found"})

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        req = json.loads(self.rfile.read(n).decode("utf-8") or "{}")
        log = os.environ.get("MOCK_DESIGNER_LOG")
        if log:
            with open(log, "a", encoding="utf-8") as f:
                f.write(json.dumps(req) + "\n")
        msgs = req.get("messages", [])
        users = [m.get("content", "") for m in msgs if m.get("role") == "user"]
        last = users[-1] if users else ""
        first = users[0] if users else ""
        if "BROKEN" in first and "problems" not in last:
            content = "Sure! Here is your form: {\"title\": \"oops\", \"items\": [ {\"kind\": "
        elif "TYPOS" in first:
            content = json.dumps(TYPOS)
        else:
            content = "```json\n" + json.dumps(GOOD, indent=1) + "\n```"
        self._send(200, {"choices": [{"message": {"role": "assistant", "content": content}}]})


HTTPServer(("127.0.0.1", port), Handler).serve_forever()

#!/usr/bin/env python3
"""Checks the no-LLM edition's built-in analysis engine against ground truth computed with SQL.

    python no-llm-edition/tests/smart_eval.py <program> <project.sgab | data.db> <data.db> [report.md] [--player]

<program> is the builder of the no-LLM edition (--ai-ask <project> ...) or, with --player, an app
exported by it. Many questions are misspelled on purpose. The engine is deterministic, so every
question must be answered correctly: the script exits with 1 when any check fails.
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


def cells(a):
    out = []
    for row in a.get("rows", []):
        out.extend(row)
    return out


def has_number(a, value, tol=0.6):
    for c in cells(a):
        try:
            if abs(float(c) - float(value)) <= tol:
                return True
        except (TypeError, ValueError):
            pass
    return False


def has_text(a, text):
    return any(str(c).strip().lower() == str(text).strip().lower() for c in cells(a))


def first_cell(a):
    rows = a.get("rows", [])
    return str(rows[0][0]).strip().lower() if rows and rows[0] else None


def answered(a):
    return a["status"] == "answered"


R = "LOWER(TRIM(Region))"
truth = {
    "east": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE %s='east'" % R),
    "orders": one("SELECT COUNT(*) FROM Sales"),
    "north_orders": one("SELECT COUNT(*) FROM Sales WHERE %s='north'" % R),
    "top_region": one("SELECT TRIM(Region) FROM Sales GROUP BY %s ORDER BY SUM(Amount) DESC LIMIT 1" % R),
    "low_region": one("SELECT TRIM(Region) FROM Sales GROUP BY %s ORDER BY SUM(Amount) ASC LIMIT 1" % R),
    "top_product_units": one("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Quantity) DESC LIMIT 1"),
    "top_product_amount": one("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Amount) DESC LIMIT 1"),
    "least_product_amount": one("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Amount) ASC LIMIT 1"),
    "avg_elec": one("SELECT AVG(Unit_Price) FROM Sales WHERE Category='Electronics'"),
    "avg_amount": one("SELECT AVG(Amount) FROM Sales"),
    "max_amount": one("SELECT MAX(Amount) FROM Sales"),
    "min_amount": one("SELECT MIN(Amount) FROM Sales"),
    "chicago": one("SELECT COUNT(*) FROM Customers WHERE City='Chicago'"),
    "top_rep": one("SELECT Sales_Rep FROM Sales WHERE Sales_Rep IS NOT NULL AND TRIM(Sales_Rep)<>'' GROUP BY Sales_Rep ORDER BY SUM(Amount) DESC LIMIT 1"),
    "rep_most_orders": one("SELECT Sales_Rep FROM Sales WHERE Sales_Rep IS NOT NULL AND TRIM(Sales_Rep)<>'' GROUP BY Sales_Rep ORDER BY COUNT(*) DESC LIMIT 1"),
    "north_q": one("SELECT SUM(Quantity) FROM Sales WHERE %s='north'" % R),
    "products": one("SELECT COUNT(DISTINCT LOWER(TRIM(Product))) FROM Sales"),
    "no_rep": one("SELECT COUNT(*) FROM Sales WHERE Sales_Rep IS NULL OR TRIM(Sales_Rep)=''"),
    "over_3000": one("SELECT COUNT(*) FROM Sales WHERE Amount > 3000"),
    "east_over_2000": one("SELECT COUNT(*) FROM Sales WHERE %s='east' AND Amount > 2000" % R),
    "march": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE strftime('%Y-%m',Date)='2024-03'"),
    "q2": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE strftime('%m',Date) IN ('04','05','06')"),
    "last_month": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE strftime('%Y-%m',Date)=(SELECT strftime('%Y-%m',MAX(Date)) FROM Sales)"),
    "not_north": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE %s<>'north'" % R),
    "east_west": one("SELECT COUNT(*) FROM Sales WHERE %s IN ('east','west')" % R),
    "furn_amount": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE Category='Furniture'"),
    "best_month": one("SELECT strftime('%Y-%m',Date) FROM Sales GROUP BY 1 ORDER BY SUM(Amount) DESC LIMIT 1"),
    "worst_month": one("SELECT strftime('%Y-%m',Date) FROM Sales GROUP BY 1 ORDER BY SUM(Amount) ASC LIMIT 1"),
    "credit_avg": one("SELECT AVG(Credit_Limit) FROM Customers"),
    "enterprise": one("SELECT COUNT(*) FROM Customers WHERE Segment='Enterprise'"),
    "north_q1_target": one("SELECT Q1 FROM Targets WHERE Region='North'"),
    "q3_target_total": one("SELECT SUM(Q3) FROM Targets"),
    "revenue_top": one("SELECT Region FROM RegionSummary ORDER BY Revenue DESC LIMIT 1"),
    "median_amount": None,
    "north_east_q": one("SELECT SUM(Quantity) FROM Sales WHERE %s='east'" % R),
    "units_over_10": one("SELECT COUNT(*) FROM Sales WHERE Quantity > 10"),
    "elec_north": one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE Category='Electronics' AND %s='north'" % R),
}
truth = {k: (v.strip().lower() if isinstance(v, str) else v) for k, v in truth.items()}
vals = sorted(r[0] for r in db.execute("SELECT Amount FROM Sales WHERE Amount IS NOT NULL"))
n = len(vals)
truth["median_amount"] = vals[n // 2] if n % 2 else (vals[n // 2 - 1] + vals[n // 2]) / 2
top3 = [r[0] for r in db.execute("SELECT Product FROM Sales GROUP BY LOWER(TRIM(Product)) ORDER BY SUM(Amount) DESC LIMIT 3")]

CASES = [
    # totals, averages, counts, with typos
    ("totl amout by regoin", lambda a: answered(a) and has_text(a, truth["top_region"])),
    ("how mny orders are ther?", lambda a: answered(a) and has_number(a, truth["orders"], 0)),
    ("how many orders in the north", lambda a: answered(a) and has_number(a, truth["north_orders"], 0)),
    ("whcih prodcut sold the most units?", lambda a: answered(a) and first_cell(a) == truth["top_product_units"]),
    ("which product brought the most revenue", lambda a: answered(a) and first_cell(a) == truth["top_product_amount"]),
    ("which product sold the least", lambda a: answered(a) and first_cell(a) == truth["least_product_amount"]),
    ("averge unit pirce of eletronics", lambda a: answered(a) and has_number(a, truth["avg_elec"])),
    ("what is the average order amount", lambda a: answered(a) and has_number(a, truth["avg_amount"])),
    ("total amout in the est regoin", lambda a: answered(a) and has_number(a, truth["east"])),
    ("which sales rep sold the most", lambda a: answered(a) and first_cell(a) == truth["top_rep"]),
    ("which rep has the most orders", lambda a: answered(a) and first_cell(a) == truth["rep_most_orders"]),
    ("quantty sold in nort", lambda a: answered(a) and has_number(a, truth["north_q"], 0)),
    ("units sold in the east", lambda a: answered(a) and has_number(a, truth["north_east_q"], 0)),
    ("which region has the lowest sales", lambda a: answered(a) and first_cell(a) == truth["low_region"]),
    ("biggest order", lambda a: answered(a) and has_number(a, truth["max_amount"])),
    ("what is the maximum amount", lambda a: answered(a) and has_number(a, truth["max_amount"])),
    ("smallest amount", lambda a: answered(a) and has_number(a, truth["min_amount"])),
    ("median amount", lambda a: answered(a) and has_number(a, truth["median_amount"])),
    ("top 3 products by amount", lambda a: answered(a) and [str(r[0]).lower() for r in a.get("rows", [])] == [t.lower() for t in top3]),
    ("how many different products are there", lambda a: answered(a) and has_number(a, truth["products"], 0)),
    ("how many orders have no sales rep", lambda a: answered(a) and has_number(a, truth["no_rep"], 0)),
    ("how many orders over 3000", lambda a: answered(a) and has_number(a, truth["over_3000"], 0)),
    ("orders in east with amount above 2000", lambda a: answered(a) and a.get("answer", "").startswith(str(truth["east_over_2000"]) + " ")),
    ("sales in march 2024", lambda a: answered(a) and has_number(a, truth["march"])),
    ("total amount in q2", lambda a: answered(a) and has_number(a, truth["q2"])),
    ("revenue last month", lambda a: answered(a) and has_number(a, truth["last_month"]) and len(a.get("rows", [])) == 1),
    ("total sales except north", lambda a: answered(a) and has_number(a, truth["not_north"])),
    ("how many orders in east and west", lambda a: answered(a) and has_number(a, truth["east_west"], 0)),
    ("furniture sales", lambda a: answered(a) and has_number(a, truth["furn_amount"])),
    ("electronics sales in the north", lambda a: answered(a) and has_number(a, truth["elec_north"])),
    ("how many orders with more than 10 units", lambda a: answered(a) and has_number(a, truth["units_over_10"], 0)),
    # time
    ("monthly totl sales", lambda a: answered(a) and len(a.get("rows", [])) >= 12),
    ("which month had the best sales", lambda a: answered(a) and first_cell(a) == truth["best_month"]),
    ("worst month for revenue", lambda a: answered(a) and first_cell(a) == truth["worst_month"]),
    ("sales per quarter", lambda a: answered(a) and len(a.get("rows", [])) == 4),
    ("orders by weekday", lambda a: answered(a) and len(a.get("rows", [])) == 7),
    ("forecast sales for the next 3 months", lambda a: answered(a) and sum(1 for r in a.get("rows", []) if "forecast" in r) == 3),
    ("predict next month revenue", lambda a: answered(a) and sum(1 for r in a.get("rows", []) if "forecast" in r) == 1),
    # statistics and machine-learning style analysis
    ("is there a correlation between quantity and amount", lambda a: answered(a) and "r =" in a.get("answer", "")),
    ("what affects the amount", lambda a: answered(a) and len(a.get("rows", [])) >= 2),
    ("find unusual amounts", lambda a: answered(a) and "IQR" in a.get("answer", "")),
    ("outliers in unit price", lambda a: answered(a) and "Unit Price" in a.get("answer", "")),
    ("statistics of amount", lambda a: answered(a) and has_number(a, truth["avg_amount"])),
    ("what share of sales does each region have", lambda a: answered(a) and "Share %" in a.get("columns", [])),
    ("compare east and west sales", lambda a: answered(a) and len(a.get("rows", [])) == 2),
    # other tables
    ("how many custmers are in chicgo", (lambda a: a["status"] != "answered") if player else (lambda a: answered(a) and has_number(a, truth["chicago"], 0))),
    ("average credit limit", (lambda a: a["status"] != "answered") if player else (lambda a: answered(a) and has_number(a, truth["credit_avg"]))),
    ("how many enterprise customers", (lambda a: a["status"] != "answered") if player else (lambda a: answered(a) and has_number(a, truth["enterprise"], 0))),
    ("q1 target for north", lambda a: answered(a) and has_number(a, truth["north_q1_target"], 0)),
    ("total q3 target", lambda a: answered(a) and has_number(a, truth["q3_target_total"], 0)),
    ("which region has the highest revenue in the region summary", lambda a: answered(a) and first_cell(a) == truth["revenue_top"]),
    ("list the products", lambda a: answered(a) and len(a.get("rows", [])) == truth["products"]),
    ("show orders over 4000 in the north", lambda a: answered(a) and "Amount" in a.get("columns", []) and all(float(x) > 4000 for r in a.get("rows", []) for i, x in enumerate(r) if a["columns"][i] == "Amount")),
    # follow-up questions (each uses the question before it)
    ("total amount in the north", lambda a: answered(a)),
    ("and in the south?", lambda a: answered(a) and has_number(a, one("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE %s='south'" % R))),
    ("what about by product", lambda a: answered(a) and "Product" in a.get("columns", [])),
    # analysis and actions
    ("analyse the sales tabel and give recomendations", lambda a: answered(a) and a.get("table", "").lower() == "sales"),
    ("give me insights on the sales data", lambda a: answered(a) and a.get("action") == "report"),
    ("find red flags in the data", lambda a: answered(a) and a.get("action") == "redflags"),
    ("any critcal isues?", lambda a: answered(a) and a.get("action") == "critical"),
    ("action:report", lambda a: answered(a) and a.get("action") == "report" and len(a.get("next", [])) > 0),
    ("action:redflags", lambda a: answered(a) and "Sales Rep" in a.get("answer", "")),
    ("action:recommend", lambda a: answered(a) and len(a.get("rows", [])) >= 3),
    ("action:top", lambda a: answered(a) and has_text(a, truth["top_rep"])),
    ("action:trend", lambda a: answered(a) and len(a.get("rows", [])) >= 6),
    # refusals and honest alerts
    ("write me a poem about the sea", lambda a: a["status"] == "off_topic"),
    ("who won the football world cup in 2022", lambda a: a["status"] == "off_topic"),
    ("what is the capital of france", lambda a: a["status"] == "off_topic"),
    ("tell me a joke", lambda a: a["status"] == "off_topic"),
    ("how is the weather tomorrow", lambda a: a["status"] == "off_topic"),
    ("what's the latest news today", lambda a: a["status"] == "off_topic"),
    ("what is the profit margin of each product", lambda a: a["status"] in ("unanswerable", "clarify")),
    ("total cost by region", lambda a: a["status"] in ("unanswerable", "clarify")),
    ("total amount in region mars", lambda a: a["status"] in ("no_rows", "unanswerable")),
]

cmd = [program, "--ai-ask"] + ([] if player else [target]) + [q for q, _ in CASES]
t0 = time.time()
proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=1800)
out = proc.stdout.decode("utf-8", "replace").strip().splitlines()
sys.stderr.write(proc.stderr.decode("utf-8", "replace")[-3000:])
lines = [json.loads(l) for l in out if l.startswith("{")]
if not lines:
    print("no output from", cmd)
    sys.exit(1)
setup = lines[0]
print("Engine:", setup.get("message"))
answers = lines[1:]
rows, passed = [], 0
for (q, check), a in zip(CASES, answers):
    ok = False
    try:
        ok = bool(check(a))
    except Exception as e:  # noqa: BLE001
        a["note"] = "check failed: %s" % e
    passed += ok
    rows.append((ok, q, a))
    print("%s  %-55s %-12s understood: %s" % ("PASS" if ok else "FAIL", q, a["status"], a.get("understood", "")))
    print("      answer: %s" % a.get("answer", "").replace("\n", " ")[:260])
    if not ok and a.get("sql"):
        print("      sql: %s" % a["sql"].replace("\n", " ")[:300])
total = len(CASES)
print("\n%d of %d questions answered correctly (%.0f%%) in %.1f s" % (passed, total, 100.0 * passed / total, time.time() - t0))
if report:
    with open(report, "w", encoding="utf-8") as f:
        f.write("# No-LLM edition: built-in analysis engine check\n\n")
        f.write("Engine: %s  \nPC: %s  \nResult: **%d of %d correct**\n\n" % (setup.get("message"), setup.get("hardware"), passed, total))
        f.write("| | Question (typos on purpose) | Status | Understood as | Answer |\n|---|---|---|---|---|\n")
        for ok, q, a in rows:
            f.write("| %s | %s | %s | %s | %s |\n" % ("pass" if ok else "FAIL", q, a["status"], a.get("understood", "").replace("|", "/"),
                                                    a.get("answer", "").replace("|", "/").replace("\n", " ")[:240]))
sys.exit(0 if passed == total and len(answers) == total else 1)

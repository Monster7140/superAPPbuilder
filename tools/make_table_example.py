#!/usr/bin/env python3
"""Generates examples/table_studio.sgab and its .db: tables that work like Excel (JavaScript).

    Orders   Data Grid with a filter menu in every heading, number formats, a calculated column,
             drop-down lists, validation, colour rules, data bars, totals, undo and export
    Budget   Spreadsheet with live formulas, formula bar and formatting toolbar
    Tables   Table Manager: users create and change tables themselves

    python3 tools/make_table_example.py

Only the Python standard library is needed. The data is made up and the same on every run.
"""
import datetime
import json
import os
import random
import sqlite3

OUT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples"))
PAGE = "#F4F6FA"
ACCENT = "#1D6F42"


def W(type_, name, x, y, w, h, **props):
    W.n += 1
    return {"id": "t%04d" % W.n, "type": type_, "name": name, "x": x, "y": y, "w": w, "h": h, "props": props}


W.n = 0


def form(name, title, widgets):
    return {"name": name, "title": title, "width": 1180, "height": 760, "background": PAGE, "widgets": widgets}


def data(path):
    if os.path.exists(path):
        os.remove(path)
    con = sqlite3.connect(path)
    con.execute("CREATE TABLE Orders (_id INTEGER PRIMARY KEY AUTOINCREMENT, Ordered DATE, Customer TEXT, Product TEXT, Status TEXT, "
                "Quantity INTEGER, Unit_Price REAL, Discount REAL, Amount REAL, Progress INTEGER, Rating INTEGER, Express BOOLEAN)")
    con.execute("CREATE TABLE Products (_id INTEGER PRIMARY KEY AUTOINCREMENT, Name TEXT, Category TEXT, Price REAL)")
    con.execute("CREATE TABLE Customers (_id INTEGER PRIMARY KEY AUTOINCREMENT, Name TEXT, City TEXT, Email TEXT)")
    products = [("Oak desk", "Furniture", 420.0), ("Office chair", "Furniture", 189.0), ("Bookshelf", "Furniture", 145.0), ("Desk lamp", "Lighting", 39.5),
                ("Floor lamp", "Lighting", 89.0), ("Monitor 27 inch", "Electronics", 279.0), ("Keyboard", "Electronics", 59.0), ("Headset", "Electronics", 99.0)]
    customers = [("Alder & Co", "Bristol"), ("Birch Studio", "Leeds"), ("Cedar Clinic", "York"), ("Dogwood Books", "Bath"), ("Elm Architects", "Oxford"),
                 ("Fern Travel", "Derby"), ("Ginkgo Labs", "Cambridge")]
    con.executemany("INSERT INTO Products (Name, Category, Price) VALUES (?, ?, ?)", products)
    con.executemany("INSERT INTO Customers (Name, City, Email) VALUES (?, ?, ?)",
                    [(n, c, "office@%s.example" % n.split()[0].lower()) for n, c in customers])
    rnd = random.Random(5)
    rows = []
    for i in range(120):
        p = rnd.choice(products)
        status = rnd.choice(["Open", "Paid", "Paid", "Paid", "Shipped", "Shipped", "Late"])
        q, disc = rnd.randint(1, 12), rnd.choice([0, 0, 0, 0.05, 0.1])
        done = {"Open": rnd.randint(0, 40), "Late": rnd.randint(10, 70), "Shipped": rnd.randint(70, 95), "Paid": 100}[status]
        rows.append(((datetime.date(2026, 1, 5) + datetime.timedelta(days=int(i * 1.45))).isoformat(), rnd.choice(customers)[0], p[0], status, q, p[2], disc,
                     round(q * p[2] * (1 - disc), 2), done, rnd.randint(2, 5) if status == "Paid" else None, int(rnd.random() < 0.25)))
    con.executemany("INSERT INTO Orders (Ordered, Customer, Product, Status, Quantity, Unit_Price, Discount, Amount, Progress, Rating, Express) "
                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", rows)
    con.commit()
    con.execute("VACUUM")
    con.close()


COLUMNS = """Ordered | format=d mmm yyyy | width=105
Customer | listFrom=Customers.Name | required | width=130
Product | listFrom=Products.Name | required | width=130
Status | list=Open, Shipped, Paid, Late | type=badge | width=90
Quantity | title=Qty | min=1 | max=500 | message=The quantity must be between 1 and 500 | total=sum | width=70
Unit_Price | title=Unit price | format=$#,##0.00 | min=0 | width=95
Discount | format=0% | min=0 | max=0.5 | width=80
Amount | format=$#,##0.00 | formula==ROUND([Quantity] * [Unit_Price] * (1 - [Discount]), 2) | total=sum | width=120
Progress | type=progress | total=avg | width=110
Rating | type=stars | width=95
Express | type=checkbox"""

RULES = """Status = Late : red
Status = Paid : green
Amount : bar #86C5A0
Quantity > 9 : bold blue"""

SCRIPT = r'''
// Orders: the grid does filtering, sorting, totals and undo by itself. The code only adds shortcuts.
function OrdersForm_load() { showCount(); }

function showCount() {
    lblCount.text = gridOrders.rowCount() + " orders, " + Number(gridOrders.total("Amount")).toFixed(2) + " in total";
}
function gridOrders_filtered(rows) { showCount(); }
function gridOrders_cellEdited(row, column, value, before) { showCount(); }
function gridOrders_rowAdded(id) { showCount(); }
function gridOrders_rowsDeleted(count) { showCount(); }

function btnLate_clicked() { gridOrders.clearFilters(); gridOrders.filterColumn("Status", ["Late"]); }
function btnBig_clicked() { gridOrders.clearFilters(); gridOrders.filterColumn("Amount", "top 10"); gridOrders.sortBy("Amount desc"); }
function btnAll_clicked() { gridOrders.clearFilters(); gridOrders.sortBy(""); }

// Budget: a workbook made in code. Every total is a formula, so it follows what is typed.
function BudgetForm_load() {
    if (sheetBudget.sheets().length > 0) return;
    var months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun"];
    var lines = [["Sales", [18200, 19400, 21150, 20800, 23300, 24100]], ["Services", [6400, 6100, 7050, 7600, 7300, 8200]],
                 ["Salaries", [-11800, -11800, -11800, -12400, -12400, -12400]], ["Rent", [-2400, -2400, -2400, -2400, -2400, -2400]],
                 ["Marketing", [-1500, -900, -2200, -1800, -1200, -2600]], ["Software", [-620, -620, -640, -640, -690, -690]]];
    sheetBudget.addSheet("Budget");
    sheetBudget.setCell("A1", "Budget");
    for (var m = 0; m < months.length; m++) sheetBudget.setCell(1, m + 2, months[m]);
    sheetBudget.setCell("H1", "Total");
    sheetBudget.setCell("I1", "Share");
    for (var i = 0; i < lines.length; i++) {
        var row = i + 2;
        sheetBudget.setCell(row, 1, lines[i][0]);
        for (m = 0; m < months.length; m++) sheetBudget.setCell(row, m + 2, lines[i][1][m]);
        sheetBudget.setCell(row, 8, "=SUM(B" + row + ":G" + row + ")");
        sheetBudget.setCell(row, 9, "=H" + row + "/SUMIF(H$2:H$7,IF(H" + row + ">0,\">0\",\"<0\"))");
    }
    sheetBudget.setCell("A9", "Result");
    sheetBudget.setCell("A10", "Running total");
    sheetBudget.setCell("A11", "Best month");
    var letters = "BCDEFGH";
    for (m = 0; m < letters.length; m++) sheetBudget.setCell(9, m + 2, "=SUM(" + letters[m] + "2:" + letters[m] + "7)");
    for (m = 0; m < 6; m++) sheetBudget.setCell(10, m + 2, "=SUM($B$9:" + letters[m] + "9)");
    sheetBudget.setCell("B11", "=INDEX(B1:G1,MATCH(MAX(B9:G9),B9:G9,0))");
    sheetBudget.setFormat("B2:H10", "$#,##0;[Red]-$#,##0");
    sheetBudget.setFormat("I2:I7", "0.0%");
    sheetBudget.setFormat("A1:I1", {bold: true, background: "#DDEFE3"});
    sheetBudget.setFormat("B1:I1", {align: "right"});
    sheetBudget.setFormat("A9:H9", {bold: true, background: "#F1F5F9"});
    sheetBudget.setFormat("B11", {bold: true, color: "#1D6F42", align: "right"});

    sheetBudget.addSheet("Loan");
    var loan = [["Amount", 25000], ["Interest per year", 0.049], ["Years", 5], ["Monthly payment", "=-PMT(B2/12,B3*12,B1)"],
                ["Paid in total", "=B4*B3*12"], ["Interest in total", "=B5-B1"], ["Last payment", "=EDATE(TODAY(),B3*12)"]];
    for (i = 0; i < loan.length; i++) { sheetBudget.setCell(i + 1, 1, loan[i][0]); sheetBudget.setCell(i + 1, 2, loan[i][1]); }
    sheetBudget.setFormat("B1:B6", "$#,##0.00");
    sheetBudget.setFormat("B2", "0.0%");
    sheetBudget.setFormat("B3", "0");
    sheetBudget.setFormat("B7", "d mmm yyyy");
    sheetBudget.setFormat("A4:B4", {bold: true, background: "#DDEFE3"});
    sheetBudget.selectSheet("Budget");
}
'''


def main():
    data(os.path.join(OUT, "table_studio.db"))
    forms = [
        form("OrdersForm", "Orders", [
            W("AppBar", "barOrders", 0, 0, 1180, 68, title="Table Studio", subtitle="Filter, sort, calculate and format tables like in Excel", icon="table", actions=[], accent=ACCENT),
            W("Button", "btnAll", 24, 84, 100, 32, text="All orders"),
            W("Button", "btnLate", 132, 84, 100, 32, text="Late only"),
            W("Button", "btnBig", 240, 84, 100, 32, text="Ten largest"),
            W("Label", "lblCount", 360, 84, 796, 32, text=""),
            W("DataGrid", "gridOrders", 24, 128, 1132, 616, bindTable="Orders", columnSettings=COLUMNS, conditionalFormats=RULES, frozenColumns=2,
              showToolbar=True, showTotals=True, showStatusBar=True, rowHeight=28),
        ]),
        form("BudgetForm", "Budget", [
            W("AppBar", "barBudget", 0, 0, 1180, 68, title="Budget", subtitle="A spreadsheet with live formulas. Change a number and watch the totals", icon="calculator", actions=[], accent=ACCENT),
            W("Spreadsheet", "sheetBudget", 24, 84, 1132, 660, showToolbar=True, showFormulaBar=True),
        ]),
        form("TablesForm", "Tables", [
            W("AppBar", "barTables", 0, 0, 1180, 68, title="Tables", subtitle="Make your own tables, add columns, import Excel files", icon="database", actions=[], accent=ACCENT),
            W("TableManager", "tables", 24, 84, 1132, 660),
        ]),
    ]
    project = {"format": "sgab-project", "formatVersion": 1, "name": "Table Studio", "version": "1.0", "author": "Super GUI App Builder", "database": "table_studio.db",
               "startForm": "OrdersForm", "showFormTabs": True, "showConsole": False, "aiAssistant": True, "forms": forms,
               "scripts": [{"name": "Main", "language": "javascript", "code": SCRIPT.strip("\n") + "\n"}]}
    with open(os.path.join(OUT, "table_studio.sgab"), "w", encoding="utf-8") as f:
        json.dump(project, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("wrote table_studio.sgab")


main()

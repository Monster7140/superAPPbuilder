#!/usr/bin/env python3
"""Generates five complete example apps in examples/ (each a .sgab project and its .db):

    stock_manager.sgab     products, suppliers, stock movements, reorder list (JavaScript + VBA)
    invoice_studio.sgab    customers, invoices with lines, printable invoices, payments (JavaScript + C#)
    project_tracker.sgab   task board, projects, team workload (JavaScript + Python)
    time_clock.sgab        clock in and out after signing in with face, fingerprint or password (JavaScript)
    event_checkin.sgab     QR tickets in black and white and color, three-layer badges, scanning (JavaScript + C#)

    python3 tools/make_example_apps.py [path/to/SuperGUIAppBuilder]

Only the Python standard library is needed. The data is made up and the same on every run. The
dates are moved up to today the first time an app starts (see DEMO_DATES), so nothing looks old.
"""
import datetime
import itertools
import json
import os
import random
import sqlite3
import subprocess
import sys

OUT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples"))
BASE = datetime.date(2026, 6, 30)   # "today" in the generated data
_ids = itertools.count(1)

INK = "#0F172A"
MUTED = "#64748B"
PAGE = "#F4F6FA"


def W(type_, name, x, y, w, h, **props):
    return {"id": "w%04d" % next(_ids), "type": type_, "name": name, "x": x, "y": y, "w": w, "h": h, "props": props}


def form(name, title, widgets, width=1180, height=760, **more):
    """more: opensAs ("window", "dialog"), icon, menuGroup, inMenu, acceptButton, cancelButton, resizable ..."""
    return dict({"name": name, "title": title, "width": width, "height": height, "background": PAGE, "widgets": widgets}, **more)


def fields(rows, x=24, y=20, label=110, width=300, step=42, size=32):
    """The fields of a dialog, one below the other: (label, widget type, name, properties)."""
    out = []
    for i, (text, type_, name, props) in enumerate(rows):
        out += [W("Label", "lbl" + name[3:4].upper() + name[4:], x, y + i * step, label, size, text=text, textColor=MUTED), W(type_, name, x + label, y + i * step, width, size, **props)]
    return out


def dialog(name, title, widgets, width, height, ok, cancel="Cancel", accent="#2563EB", icon="check"):
    """A pop-up dialog with the usual two buttons: Enter presses the first, Esc the second."""
    buttons = [W("Button", "btn%sOK" % name, width - 24 - 130 - 12 - 110, height - 56, 130, 36, text=ok, variant="primary", icon=icon, accent=accent, action="closeForm", actionArg="ok"),
               W("Button", "btn%sCancel" % name, width - 24 - 110, height - 56, 110, 36, text=cancel, variant="outline", accent=accent, action="closeForm", actionArg="")]
    return form(name, title, widgets + buttons, width, height, opensAs="dialog", resizable=False, acceptButton="btn%sOK" % name, cancelButton="btn%sCancel" % name, background="#FFFFFF")


def module(name, language, code):
    return {"name": name, "language": language, "code": code.strip("\n") + "\n"}


def day(offset):
    return (BASE + datetime.timedelta(days=offset)).isoformat()


def write(file_name, title, forms, scripts, tables, login=None, navigation="tabs", history=False, colour=""):
    """tables: {name: (columns with types, rows)}; navigation: tabs, sidebar, menu or none; history: Back and Forward"""
    db_path = os.path.join(OUT, file_name + ".db")
    if os.path.exists(db_path):
        os.remove(db_path)
    con = sqlite3.connect(db_path)
    for table, (columns, rows) in tables.items():
        names = [c.split()[0] for c in columns]
        con.execute('CREATE TABLE "%s" ("_id" INTEGER PRIMARY KEY AUTOINCREMENT, %s)' % (
            table, ", ".join('"%s" %s' % tuple(c.split()) for c in columns)))
        con.executemany('INSERT INTO "%s" (%s) VALUES (%s)' % (
            table, ", ".join('"%s"' % n for n in names), ", ".join("?" * len(names))), rows)
    con.commit()
    con.execute("VACUUM")
    con.close()
    project = {"format": "sgab-project", "formatVersion": 1, "name": title, "version": "1.0", "author": "Super GUI App Builder",
               "database": file_name + ".db", "startForm": forms[0]["name"], "navigation": navigation, "historyButtons": history, "navigationColor": colour, "showConsole": False,
               "aiAssistant": True, "forms": forms, "scripts": scripts}
    if login:
        project["login"] = login
        project["startForm"] = forms[1]["name"]
    with open(os.path.join(OUT, file_name + ".sgab"), "w", encoding="utf-8") as f:
        json.dump(project, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("wrote %s.sgab: %d forms, %d widgets, %s" % (
        file_name, len(forms), sum(len(x["widgets"]) for x in forms), ", ".join("%s %d" % (t, len(r)) for t, (_, r) in tables.items())))


# First start: the sample dates move so that the newest data is from today. It happens once: the
# setting is removed, so data entered later is never touched.
DEMO_DATES = r'''
function moveDemoDates(columns) {
    var base = db.scalar("SELECT Value FROM Settings WHERE Name = 'demo_date'");
    if (!base) return;
    var days = Number(db.scalar("SELECT CAST(julianday('now', 'localtime', 'start of day') - julianday(?) AS INTEGER)", [base]));
    db.begin();
    for (var i = 0; i < columns.length; i++) {
        var t = columns[i][0], c = columns[i][1];
        db.exec("UPDATE " + t + " SET " + c + " = date(" + c + ", ?) WHERE " + c + " IS NOT NULL", [days + " days"]);
    }
    db.exec("DELETE FROM Settings WHERE Name = 'demo_date'");
    db.commit();
}
'''
SETTINGS = (["Name TEXT", "Value TEXT"], [("demo_date", BASE.isoformat())])


# =================================================================== Stock Manager
def stock_manager():
    rnd = random.Random(11)
    suppliers = [("Northwind Parts", "Ida Berg", "orders@northwind.example", 5), ("Contoso Supply", "Omar Haddad", "sales@contoso.example", 9),
                 ("Fabrikam Tools", "Lena Novak", "hello@fabrikam.example", 7), ("Tailspin Paper", "Marco Rossi", "desk@tailspin.example", 3)]
    items = [
        ("Cordless drill 18V", "Tools", 2, 64.0, 119.0), ("Impact driver", "Tools", 2, 71.0, 129.0), ("Hammer 500 g", "Tools", 2, 8.2, 17.9),
        ("Screwdriver set", "Tools", 2, 11.5, 24.9), ("Spirit level 60 cm", "Tools", 2, 9.8, 21.5), ("Tape measure 5 m", "Tools", 2, 3.1, 8.9),
        ("LED panel 60x60", "Electrical", 0, 18.4, 39.0), ("Extension cable 10 m", "Electrical", 0, 7.9, 18.5), ("Wall socket, double", "Electrical", 0, 2.7, 7.5),
        ("Circuit breaker 16A", "Electrical", 0, 4.4, 11.9), ("Cable NYM 3x1.5, 50 m", "Electrical", 0, 29.0, 54.0), ("Motion sensor", "Electrical", 0, 9.6, 22.0),
        ("Safety glasses", "Safety", 1, 2.1, 6.5), ("Work gloves, pair", "Safety", 1, 1.8, 5.9), ("Ear defenders", "Safety", 1, 6.4, 15.0),
        ("Hard hat", "Safety", 1, 7.2, 16.9), ("First-aid kit", "Safety", 1, 14.0, 32.0), ("Hi-vis vest", "Safety", 1, 2.9, 8.5),
        ("Copy paper A4, box", "Office", 3, 13.5, 24.0), ("Label roll", "Office", 3, 3.3, 8.0), ("Marker, 10 pack", "Office", 3, 4.0, 9.9), ("Shipping box M", "Office", 3, 0.6, 1.6),
    ]
    products, moves = [], []
    for i, (name, cat, sup, cost, price) in enumerate(items):
        sku = "%s-%03d" % (cat[:2].upper(), 101 + i)
        level = rnd.choice([10, 15, 20, 25, 40])
        stock = rnd.choice([0, 4, 7]) if i in (1, 8, 13, 19) else level + rnd.randint(3, 90)
        products.append((sku, name, cat, suppliers[sup][0], stock, level, cost, price, "%s-%02d" % (rnd.choice("ABCD"), rnd.randint(1, 24))))
        for _ in range(rnd.randint(7, 13)):
            out = rnd.random() < 0.68
            moves.append((day(-rnd.randint(0, 178)), sku, name, "Out" if out else "In", rnd.randint(1, 12) if out else rnd.randint(10, 40),
                          rnd.choice(["Shop order", "Online order", "Project site"]) if out else "Delivery"))
    moves.sort()

    low = "Stock <= Reorder_Level"
    overview = form("Overview", "Overview", [
        W("AppBar", "barOverview", 0, 0, 1180, 68, title="Stock Manager", subtitle="What is in stock, what is moving and what to order", icon="package",
          actions=["Stock report|file-text", "Export|download"], accent="#0F766E"),
        W("KpiCard", "kpiValue", 24, 88, 268, 92, title="Stock value (cost)", prefix="$ ", accent="#0F766E", bindQuery="SELECT SUM(Stock * Unit_Cost) FROM Products"),
        W("KpiCard", "kpiItems", 312, 88, 268, 92, title="Products", accent="#2563EB", bindQuery="SELECT COUNT(*) FROM Products"),
        W("KpiCard", "kpiLow", 600, 88, 268, 92, title="To reorder", accent="#D97706", bindQuery="SELECT COUNT(*) FROM Products WHERE " + low),
        W("KpiCard", "kpiOut", 888, 88, 268, 92, title="Out of stock", accent="#DC2626", bindQuery="SELECT COUNT(*) FROM Products WHERE Stock <= 0"),
        W("Chart", "chartMoves", 24, 200, 744, 260, chartType="line", title="Units in and out per month", showValues=False,
          bindQuery="SELECT substr(Date, 1, 7), SUM(CASE WHEN Type = 'In' THEN Quantity ELSE 0 END) AS \"In\", SUM(CASE WHEN Type = 'Out' THEN Quantity ELSE 0 END) AS \"Out\" FROM Movements GROUP BY 1 ORDER BY 1"),
        W("Card", "cardLow", 788, 200, 368, 536, title="Reorder now", subtitle="Lowest stock first - click to open", icon="triangle-exclamation-point", accent="#D97706"),
        W("CardList", "listLow", 800, 276, 344, 448, leading="number", rowHeight=58, accent="#D97706",
          bindQuery="SELECT Name, 'Stock ' || Stock || ', reorder at ' || Reorder_Level, SKU FROM Products WHERE " + low + " ORDER BY 1.0 * Stock / Reorder_Level, Name"),
        W("Chart", "chartValue", 24, 476, 362, 260, chartType="pie", title="Stock value by category",
          bindQuery="SELECT Category, ROUND(SUM(Stock * Unit_Cost)) FROM Products GROUP BY 1 ORDER BY 2 DESC"),
        W("Chart", "chartTop", 406, 476, 362, 260, chartType="hbar", title="Most used products",
          bindQuery="SELECT Product, SUM(Quantity) FROM Movements WHERE Type = 'Out' GROUP BY 1 ORDER BY 2 DESC LIMIT 5"),
    ])

    def field(label, y, kind, name, col, **p):
        return [W("Label", "lbl" + name, 812, y, 110, 30, text=label, textColor=MUTED), W(kind, name, 926, y, 212, 30, bindTable="Products", bindColumn=col, **p)]
    products_form = form("Products", "Products", [
        W("AppBar", "barProducts", 0, 0, 1180, 68, title="Products", subtitle="Find a product, correct its details, book goods in and out", icon="boxes",
          actions=["New product|plus", "History|clock", "Import Excel|upload"], accent="#0F766E"),
        W("SearchBox", "txtFind", 24, 86, 260, 34, placeholder="Search name, SKU, shelf...", targetGrid="gridProducts"),
        W("Tags", "tagsCategory", 300, 88, 470, 32, items=["All", "Tools", "Electrical", "Safety", "Office"], selectable="single", selected=["All"], chipStyle="outline", accent="#0F766E"),
        W("DataGrid", "gridProducts", 24, 134, 750, 602, bindTable="Products", editable=True, frozenColumns=2, showTotals=True, showStatusBar=True,
          columnSettings="SKU | required | unique | width=70\nName | required | width=150\nCategory | list=Tools, Electrical, Safety, Office\n"
                         "Supplier | listFrom=Suppliers.Supplier | width=115\nStock | readonly | total=sum | width=64\nReorder_Level | title=Reorder at | min=0 | width=100\n"
                         "Unit_Cost | title=Unit cost | format=$#,##0.00 | min=0 | width=92\nPrice | format=$#,##0.00 | min=0 | width=80\nLocation | title=Shelf",
          conditionalFormats="Stock = 0 : red bold\n=[Stock] <= [Reorder_Level] : orange"),
        W("Card", "cardProduct", 792, 86, 364, 404, title="Product", subtitle="Changes are saved as you leave a field", icon="package", accent="#0F766E"),
    ] + field("Name", 164, "LineEdit", "txtName", "Name") + field("Category", 202, "ComboBox", "cboCategory", "Category", items=["Tools", "Electrical", "Safety", "Office"])
      + field("Supplier", 240, "ComboBox", "cboSupplier", "Supplier", itemsTable="Suppliers", itemsColumn="Supplier")
      + field("Unit cost", 278, "DoubleSpinBox", "spnCost", "Unit_Cost", prefix="$ ", minimum=0.0)
      + field("Price", 316, "DoubleSpinBox", "spnPrice", "Price", prefix="$ ", minimum=0.0)
      + field("Reorder at", 354, "SpinBox", "spnLevel", "Reorder_Level") + field("Shelf", 392, "LineEdit", "txtShelf", "Location") + [
        W("Badge", "badgeStock", 812, 442, 326, 28, text="In stock", variant="success", alignment="left"),
        W("Card", "cardBook", 792, 506, 364, 230, title="Book goods", subtitle="Updates the stock and the history", icon="arrow-left-right", accent="#2563EB"),
        W("Label", "lblQty", 812, 588, 80, 32, text="Quantity", textColor=MUTED),
        W("SpinBox", "spnQty", 926, 588, 212, 32, value=1, minimum=1, maximum=100000),
        W("Label", "lblNote", 812, 630, 80, 32, text="Note", textColor=MUTED),
        W("LineEdit", "txtNote", 926, 630, 212, 32, placeholder="Delivery, order no. ..."),
        W("Button", "btnReceive", 812, 682, 156, 36, text="Receive", variant="success", icon="plus", toolTip="Code: VBA module Booking"),
        W("Button", "btnIssue", 982, 682, 156, 36, text="Issue", variant="primary", icon="minus", toolTip="Code: VBA module Booking"),
    ], icon="boxes", menuGroup="Stock")

    order_sql = ("SELECT p.Supplier, p.SKU, p.Name, p.Stock, p.Reorder_Level AS \"Reorder at\", MAX(p.Reorder_Level * 2 - p.Stock, 1) AS \"Order qty\", "
                 "ROUND(MAX(p.Reorder_Level * 2 - p.Stock, 1) * p.Unit_Cost, 2) AS Cost, s.Lead_Days AS \"Lead days\" "
                 "FROM Products p LEFT JOIN Suppliers s ON s.Supplier = p.Supplier WHERE p.Stock <= p.Reorder_Level ORDER BY p.Supplier, p.Name")
    reorder = form("Reorder", "Reorder", [
        W("AppBar", "barReorder", 0, 0, 1180, 68, title="Reorder", subtitle="Fills every low product up to twice its reorder level", icon="truck",
          actions=["Order list to Excel|download"], accent="#0F766E"),
        W("KpiCard", "kpiOrderCost", 24, 88, 268, 92, title="Cost of this order", prefix="$ ", decimals=2, accent="#D97706",
          bindQuery="SELECT SUM(MAX(Reorder_Level * 2 - Stock, 1) * Unit_Cost) FROM Products WHERE " + low),
        W("Chart", "chartOrder", 312, 88, 556, 220, chartType="hbar", title="Order cost by supplier",
          bindQuery="SELECT Supplier, ROUND(SUM(MAX(Reorder_Level * 2 - Stock, 1) * Unit_Cost)) FROM Products WHERE " + low + " GROUP BY 1 ORDER BY 2 DESC"),
        W("Alert", "alertReorder", 888, 88, 268, 140, title="How it works", text="Delivered? Press the button below: all listed quantities are booked in.", variant="info"),
        W("Button", "btnReceiveAll", 888, 242, 268, 40, text="Book whole order in", variant="success", icon="check"),
        W("DataGrid", "gridOrder", 24, 324, 1132, 412, bindQuery=order_sql, editable=False, showTotals=True,
          columnSettings="Order qty | total=sum\nCost | format=$#,##0.00 | total=sum | width=110\nStock | width=80\nName | width=200", conditionalFormats="Stock = 0 : red bold\nCost : bar #5EEAD4"),
    ], icon="truck", menuGroup="Stock")

    history = form("History", "History", [
        W("AppBar", "barHistory", 0, 0, 1180, 68, title="Stock history", subtitle="Every booking, newest first", icon="clock", actions=[], accent="#0F766E"),
        W("SearchBox", "txtFindMove", 24, 86, 300, 34, placeholder="Search product, note...", targetGrid="gridMoves"),
        W("TabBar", "tabType", 344, 84, 300, 38, items=["All", "In", "Out"], tabStyle="segmented", accent="#0F766E"),
        W("DataGrid", "gridMoves", 24, 134, 744, 602, bindQuery="SELECT Date, Type, SKU, Product, Quantity, Note FROM Movements ORDER BY Date DESC, _id DESC", editable=False,
          showStatusBar=True, columnSettings="Date | format=d mmm yyyy | width=105\nType | type=badge | width=64\nProduct | width=150"),
        W("PivotTable", "pivotMoves", 788, 134, 368, 602, bindTable="Movements", rowField="Product", columnField="Type", valueField="Quantity", aggregate="sum"),
    ], icon="clock")

    # a pop-up dialog: the app waits until the product is saved or cancelled
    new_product = dialog("ProductDialog", "New product", fields([
        ("SKU", "LineEdit", "txtNewSku", {}), ("Name", "LineEdit", "txtNewName", {"placeholder": "What is it?"}),
        ("Category", "ComboBox", "cboNewCategory", {"items": ["Tools", "Electrical", "Safety", "Office"]}),
        ("Supplier", "ComboBox", "cboNewSupplier", {"itemsTable": "Suppliers", "itemsColumn": "Supplier"}),
        ("Unit cost", "DoubleSpinBox", "spnNewCost", {"prefix": "$ ", "minimum": 0.0}), ("Price", "DoubleSpinBox", "spnNewPrice", {"prefix": "$ ", "minimum": 0.0}),
        ("Reorder at", "SpinBox", "spnNewLevel", {"value": 10})]) + [W("Label", "lblNewError", 24, 318, 410, 24, text="", textColor="#DC2626")],
        458, 406, "Add product", accent="#0F766E", icon="plus")
    # a window of its own: it stays open next to the main window and follows the product that is selected there
    product_window = form("ProductWindow", "Product history", [
        W("Card", "cardMoves", 16, 16, 608, 84, title="", subtitle="", icon="package", accent="#0F766E"),
        W("Chart", "chartProduct", 16, 112, 608, 180, chartType="bar", title="Units per month"),
        W("DataGrid", "gridProductMoves", 16, 304, 608, 220, editable=False, columnSettings="Date | format=d mmm yyyy | width=120\nType | type=badge | width=80\nQuantity | width=90\nNote | width=200"),
        W("Button", "btnCloseWindow", 514, 536, 110, 34, text="Close", variant="outline", accent="#0F766E", action="closeForm", actionArg=""),
    ], 640, 582, opensAs="window")

    js = DEMO_DATES + r'''
// Stock Manager: navigation, filters, report and Excel files. Booking goods is in the VBA module Booking.
function app_start() {
    moveDemoDates([["Movements", "Date"]]);
}

function Overview_load() { showStock(); }

function barOverview_action(name) {
    if (name == "Stock report") stockReport();
    else exportTo("stock.xlsx", { "Products": "SELECT * FROM Products", "Movements": "SELECT * FROM Movements" });
}

function exportTo(fileName, sheets) {
    var path = app.saveFile("Excel workbook (*.xlsx)", fileName);
    if (!path) return;
    var data = {};
    for (var name in sheets) data[name] = db.table(sheets[name]);
    if (excel.writeSheets(path, data)) app.setStatus("Saved " + path);
}

// A click on a low product opens it on the Products form
function listLow_selected(name, index, row) {
    app.showForm("Products");
    openProduct(row[2]);
}

function openProduct(sku) {
    tagsCategory.value = "All";
    txtFind.text = "";
    gridProducts.setFilter("");
    var rows = gridProducts.rows();
    for (var i = 0; i < rows.length; i++) if (rows[i].SKU == sku) db.setCurrent("Products", i);
    showStock();
}

function tagsCategory_changed(category) {
    gridProducts.setFilter(category == "All" || !category ? "" : "Category = '" + category + "'");
    showStock();
}

function gridProducts_selected(row) { showStock(); if (app.isOpen("ProductWindow")) showProductWindow(); }
function gridProducts_edited() { showStock(); }
function gridProducts_doubleClicked() { app.openWindow("ProductWindow"); }

// ---- the window next to the main window
function ProductWindow_opened() { showProductWindow(); }
function showProductWindow() {
    var p = db.current("Products");
    if (!p || !p.SKU) return;
    var where = " WHERE SKU = '" + String(p.SKU).replace(/'/g, "''") + "'";
    ProductWindow.title = p.Name + " - history";
    cardMoves.title = p.Name;
    cardMoves.set("subtitle", p.SKU + ", " + p.Stock + " in stock, shelf " + (p.Location || "-"));
    chartProduct.set("bindQuery", "SELECT substr(Date, 1, 7), SUM(CASE WHEN Type = 'In' THEN Quantity ELSE 0 END) AS \"In\", SUM(CASE WHEN Type = 'Out' THEN Quantity ELSE 0 END) AS \"Out\" FROM Movements" + where + " GROUP BY 1 ORDER BY 1");
    gridProductMoves.set("bindQuery", "SELECT Date, Type, Quantity, Note FROM Movements" + where + " ORDER BY Date DESC, _id DESC");
}

// ---- the dialog for a new product
function ProductDialog_opened() {
    txtNewSku.text = "NEW-" + (100 + Number(db.scalar("SELECT IFNULL(MAX(_id), 0) + 1 FROM Products")));
    txtNewName.text = lblNewError.text = "";
    spnNewCost.value = spnNewPrice.value = 0;
    spnNewLevel.value = 10;
}
function btnProductDialogOK_clicked() {
    var sku = txtNewSku.text.trim(), title = txtNewName.text.trim();
    var error = !sku || !title ? "Type a SKU and a name." : db.scalar("SELECT COUNT(*) FROM Products WHERE SKU = ?", [sku]) > 0 ? "There is a product " + sku + " already." : "";
    lblNewError.text = error;
    if (error) { app.keepOpen(); return; }      // the dialog stays open
    db.insert("Products", { SKU: sku, Name: title, Category: cboNewCategory.value, Supplier: cboNewSupplier.value, Stock: 0,
                            Reorder_Level: spnNewLevel.value, Unit_Cost: spnNewCost.value, Price: spnNewPrice.value });
}

function showStock() {
    var p = db.current("Products");
    if (!p || !p.SKU) { badgeStock.text = "No product selected"; badgeStock.variant = "neutral"; return; }
    var stock = Number(p.Stock);
    badgeStock.text = stock <= 0 ? "Out of stock" : stock + " in stock" + (stock <= p.Reorder_Level ? " - reorder" : "");
    badgeStock.variant = stock <= 0 ? "danger" : stock <= p.Reorder_Level ? "warning" : "success";
}

function barProducts_action(name) {
    if (name == "New product") {
        if (app.openDialog("ProductDialog") === "ok") openProduct(txtNewSku.text.trim());
    } else if (name == "History") {
        app.openWindow("ProductWindow");
    } else {
        var path = app.openFile("Excel / CSV (*.xlsx *.xlsm *.csv)");
        if (path) app.message("Added to: " + excel.importFile(path, { mode: "append" }).join(", "));
    }
}

function tabType_changed(type) {
    gridMoves.setFilter(type == "All" ? "" : "Type = '" + type + "'");
    pivotMoves.set("filter", type == "All" ? "" : "Type = '" + type + "'");
}

function barReorder_action() {
    exportTo("order_list.xlsx", { "Order": gridOrderSql() });
}
function gridOrderSql() { return gridOrder.get("bindQuery"); }

function btnReceiveAll_clicked() {
    var rows = db.query(gridOrderSql());
    if (!rows.length) { app.message("Nothing to order: every product is above its reorder level."); return; }
    if (!app.confirm("Book in " + rows.length + " products?")) return;
    db.begin();
    for (var i = 0; i < rows.length; i++) BookGoods(rows[i].SKU, rows[i].Name, "In", rows[i]["Order qty"], "Reorder");
    db.commit();
    app.setStatus(rows.length + " products booked in");
    showStock();
}

function stockReport() {
    report.clear();
    report.title("Stock report");
    report.kpi("Stock value", "$ " + FormatNumber(db.scalar("SELECT SUM(Stock * Unit_Cost) FROM Products"), 0));
    report.kpi("Sales value", "$ " + FormatNumber(db.scalar("SELECT SUM(Stock * Price) FROM Products"), 0));
    report.kpi("To reorder", db.count("Products", "Stock <= Reorder_Level"));
    report.chart("SELECT Category, SUM(Stock * Unit_Cost) FROM Products GROUP BY 1 ORDER BY 2 DESC", "bar", "Stock value by category");
    report.table(gridOrderSql(), "Reorder list");
    report.table("SELECT SKU, Name, Category, Stock, Location, ROUND(Stock * Unit_Cost, 2) AS Value FROM Products ORDER BY Category, Name", "All products");
    report.show();
}
'''
    vba = r"""
' Booking goods in and out (VBA). BookGoods is also used by the Reorder form.
Sub btnReceive_Click()
    BookCurrent "In"
End Sub

Sub btnIssue_Click()
    BookCurrent "Out"
End Sub

Sub BookCurrent(direction)
    Dim p, qty
    Set p = db.Current("Products")
    If IsEmpty(p("SKU")) Then
        MsgBox "Select a product first.", vbExclamation
        Exit Sub
    End If
    qty = spnQty.Value
    If direction = "Out" And qty > p("Stock") Then
        MsgBox "Only " & p("Stock") & " of " & p("Name") & " in stock.", vbExclamation, "Not enough stock"
        Exit Sub
    End If
    db.Begin
    BookGoods p("SKU"), p("Name"), direction, qty, txtNote.Text
    db.Commit
    app.SetStatus p("Name") & ": " & IIf(direction = "In", "+", "-") & qty
    spnQty.Value = 1
    txtNote.Text = ""
    showStock
End Sub

Sub BookGoods(sku, product, direction, qty, note)
    Dim change
    change = IIf(direction = "In", qty, -qty)
    db.Exec "UPDATE Products SET Stock = Stock + ? WHERE SKU = ?", Array(change, sku)
    db.Exec "INSERT INTO Movements (Date, SKU, Product, Type, Quantity, Note) VALUES (?, ?, ?, ?, ?, ?)", Array(app.Today(), sku, product, direction, qty, note)
End Sub
"""
    overview["icon"] = "layout-dashboard"
    write("stock_manager", "Stock Manager", [overview, products_form, reorder, history, new_product, product_window],
          [module("Main", "javascript", js), module("Booking", "vba", vba)], {
              "Products": (["SKU TEXT", "Name TEXT", "Category TEXT", "Supplier TEXT", "Stock INTEGER", "Reorder_Level INTEGER", "Unit_Cost REAL", "Price REAL", "Location TEXT"], products),
              "Suppliers": (["Supplier TEXT", "Contact TEXT", "Email TEXT", "Lead_Days INTEGER"], suppliers),
              "Movements": (["Date DATE", "SKU TEXT", "Product TEXT", "Type TEXT", "Quantity INTEGER", "Note TEXT"], moves),
              "Settings": SETTINGS}, navigation="menu", history=True, colour="#0F766E")


# =================================================================== Invoice Studio
def invoice_studio():
    rnd = random.Random(23)
    customers = [("Adatum Hotels", "Nora Klein", "nora@adatum.example", "14 Harbour St, Hamburg", 30), ("Bellows College", "Sam Okafor", "sam@bellows.example", "2 Campus Rd, Leeds", 30),
                 ("City Power & Light", "Ana Silva", "ana@citypower.example", "88 Grid Ave, Porto", 14), ("Fourth Coffee", "Jo Chen", "jo@fourthcoffee.example", "5 Bean Ln, Seattle", 14),
                 ("Lamna Healthcare", "Dr. Iris Vogel", "iris@lamna.example", "31 Clinic Sq, Vienna", 30), ("Margie's Travel", "Margie Dow", "margie@travel.example", "7 Compass Way, Dublin", 14),
                 ("Trey Research", "Tariq Aziz", "tariq@trey.example", "60 Lab Park, Boston", 45), ("Wingtip Toys", "Mia Larsen", "mia@wingtip.example", "19 Play Rd, Aarhus", 30)]
    services = [("Design workshop", 640.0), ("App development, day", 780.0), ("Data import and clean-up", 420.0), ("Support plan, month", 190.0),
                ("Training session", 350.0), ("Dashboard setup", 560.0), ("Report template", 240.0)]
    invoices, lines = [], []
    for i in range(34):
        c = rnd.choice(customers)
        age = 172 - i * 5 - rnd.randint(0, 3)
        due = -age + c[4]
        number = "INV-%d" % (2041 + i)
        total = 0
        for s, price in rnd.sample(services, rnd.randint(1, 4)):
            q = rnd.randint(1, 5)
            lines.append((number, s, q, price))
            total += q * price
        paid = due < -25 or rnd.random() < 0.35
        paid_on = day(min(0, due - rnd.randint(-4, 9))) if paid and age > 6 else None
        invoices.append((number, c[0], day(-age), day(due), 20.0, round(total * 1.2, 2), paid_on))

    status = "CASE WHEN Paid_On IS NOT NULL THEN 'Paid' WHEN Due < date('now', 'localtime') THEN 'Overdue' ELSE 'Open' END"
    list_sql = "SELECT Number, Customer, Issued, Due, Total, %s AS Status FROM Invoices ORDER BY Issued DESC, Number DESC" % status
    dash = form("Home", "Home", [
        W("AppBar", "barHome", 0, 0, 1180, 68, title="Invoice Studio", subtitle="Money in, money due", icon="receipt", actions=["New invoice|plus", "Export|download"], accent="#4338CA"),
        W("KpiCard", "kpiOpen", 24, 88, 268, 92, title="Waiting for payment", prefix="$ ", accent="#4338CA", bindQuery="SELECT IFNULL(SUM(Total), 0) FROM Invoices WHERE Paid_On IS NULL"),
        W("KpiCard", "kpiOverdue", 312, 88, 268, 92, title="Overdue", prefix="$ ", accent="#DC2626",
          bindQuery="SELECT IFNULL(SUM(Total), 0) FROM Invoices WHERE Paid_On IS NULL AND Due < date('now', 'localtime')"),
        W("KpiCard", "kpiPaid", 600, 88, 268, 92, title="Paid in the last 30 days", prefix="$ ", accent="#059669",
          bindQuery="SELECT IFNULL(SUM(Total), 0) FROM Invoices WHERE Paid_On >= date('now', 'localtime', '-30 days')"),
        W("KpiCard", "kpiAvg", 888, 88, 268, 92, title="Average invoice", prefix="$ ", accent="#7C3AED", bindQuery="SELECT AVG(Total) FROM Invoices"),
        W("Chart", "chartMonths", 24, 200, 744, 268, chartType="bar", title="Invoiced per month",
          bindQuery="SELECT substr(Issued, 1, 7), ROUND(SUM(Total)) FROM Invoices GROUP BY 1 ORDER BY 1"),
        W("Card", "cardOverdue", 788, 200, 368, 536, title="Remind these customers", subtitle="Oldest due date first - click to open", icon="bell", accent="#DC2626"),
        W("CardList", "listOverdue", 800, 276, 344, 448, leading="avatar", rowHeight=60, prefix="$", accent="#DC2626",
          bindQuery="SELECT Customer, Number || ', due ' || Due, ROUND(Total) FROM Invoices WHERE Paid_On IS NULL AND Due < date('now', 'localtime') ORDER BY Due"),
        W("Chart", "chartCustomers", 24, 484, 480, 252, chartType="hbar", title="Best customers",
          bindQuery="SELECT Customer, ROUND(SUM(Total)) FROM Invoices GROUP BY 1 ORDER BY 2 DESC LIMIT 5"),
        W("Card", "cardRate", 524, 484, 244, 252, title="Paid so far", subtitle="Share of all invoiced money", icon="circle-check", accent="#059669"),
        W("ProgressRing", "ringPaid", 576, 566, 140, 140, title="paid", accent="#059669", thickness=12,
          bindQuery="SELECT 100.0 * SUM(CASE WHEN Paid_On IS NOT NULL THEN Total ELSE 0 END) / SUM(Total) FROM Invoices"),
    ])
    inv = form("Invoices", "Invoices", [
        W("AppBar", "barInvoices", 0, 0, 1180, 68, title="Invoices", subtitle="Pick an invoice to see, print or settle it", icon="files", actions=["New invoice|plus"], accent="#4338CA"),
        W("TabBar", "tabStatus", 24, 84, 330, 38, items=["All", "Open", "Overdue", "Paid"], tabStyle="segmented", accent="#4338CA"),
        W("SearchBox", "txtFindInvoice", 370, 86, 250, 34, placeholder="Search customer, number...", targetGrid="gridInvoices"),
        W("DataGrid", "gridInvoices", 24, 134, 596, 602, bindQuery=list_sql, editable=False, selectionMode="rows", showTotals=True,
          columnSettings="Issued | format=d mmm yyyy | width=100\nDue | format=d mmm yyyy | width=100\nTotal | format=$#,##0.00 | total=sum | width=100\nStatus | type=badge\nCustomer | width=125"),
        W("ReportView", "viewInvoice", 640, 134, 516, 546),
        W("Badge", "badgeStatus", 640, 90, 160, 28, text="", variant="neutral"),
        W("Button", "btnPaid", 640, 696, 160, 38, text="Mark as paid", variant="success", icon="check", toolTip="Code: C# module Billing"),
        W("Button", "btnBigInvoice", 996, 88, 160, 32, text="Own window", variant="outline", icon="maximize", accent="#4338CA", action="showForm", actionArg="InvoiceWindow", toolTip="Opens the invoice in a window next to this one"),
        W("Button", "btnPdf", 812, 696, 160, 38, text="Save as PDF", variant="primary", icon="download"),
        W("Button", "btnDeleteInvoice", 984, 696, 172, 38, text="Delete", variant="outline", icon="trash", accent="#DC2626"),
    ])
    new = form("NewInvoice", "New invoice", [
        W("AppBar", "barNew", 0, 0, 1180, 68, title="New invoice", subtitle="Choose a customer, add the lines, save", icon="file-plus", actions=[], accent="#4338CA"),
        W("Steps", "stepsNew", 24, 84, 1132, 60, items=["Customer", "Lines", "Save"], current=0, clickable=False, accent="#4338CA"),
        W("Card", "cardWho", 24, 160, 368, 330, title="Customer", subtitle="", icon="user", accent="#4338CA"),
        W("Label", "lblCustomer", 44, 232, 90, 32, text="Customer", textColor=MUTED),
        W("ComboBox", "cboCustomer", 140, 232, 232, 32, itemsQuery="SELECT '' UNION ALL SELECT * FROM (SELECT Customer FROM Customers ORDER BY 1)"),
        W("Label", "lblIssued", 44, 274, 90, 32, text="Date", textColor=MUTED), W("DateEdit", "dtIssued", 140, 274, 232, 32),
        W("Label", "lblDue", 44, 316, 90, 32, text="Due", textColor=MUTED), W("DateEdit", "dtDue", 140, 316, 232, 32),
        W("Label", "lblTax", 44, 358, 90, 32, text="Tax", textColor=MUTED), W("DoubleSpinBox", "spnTax", 140, 358, 232, 32, value=20.0, minimum=0.0, maximum=100.0, decimals=1, suffix=" %"),
        W("Label", "lblAddress", 44, 408, 328, 64, text="", textColor=MUTED, wordWrap=True),
        W("Card", "cardLine", 24, 506, 368, 230, title="Add a line", subtitle="", icon="list-plus", accent="#4338CA"),
        W("ComboBox", "cboService", 44, 576, 328, 32, editable=True, itemsTable="Services", itemsColumn="Service"),
        W("SpinBox", "spnLineQty", 44, 620, 100, 32, value=1, minimum=1, maximum=9999), W("DoubleSpinBox", "spnLinePrice", 156, 620, 216, 32, prefix="$ ", minimum=0.0),
        W("Button", "btnAddLine", 44, 676, 328, 38, text="Add line", variant="secondary", icon="plus", accent="#4338CA"),
        W("DataGrid", "gridDraft", 412, 160, 744, 420, bindQuery="SELECT _id, Service, Quantity, Price, ROUND(Quantity * Price, 2) AS Amount FROM Draft_Lines ORDER BY _id", editable=False,
          selectionMode="rows", columnSettings="Service | width=260\nPrice | format=$#,##0.00 | width=110\nAmount | format=$#,##0.00"),
        W("Button", "btnRemoveLine", 412, 596, 180, 36, text="Remove line", variant="outline", icon="trash", accent="#DC2626"),
        W("Label", "lblTotals", 760, 592, 396, 84, text="", alignment="right", fontSize=11, textColor=INK),
        W("Button", "btnSaveInvoice", 916, 688, 240, 44, text="Save invoice", variant="primary", icon="save", accent="#4338CA", toolTip="Code: C# module Billing"),
        W("Button", "btnClearDraft", 760, 688, 144, 44, text="Start again", variant="text", accent="#4338CA"),
    ], opensAs="window", inMenu="yes", icon="file-plus", menuGroup="Invoices")
    invoice_window = form("InvoiceWindow", "Invoice", [W("ReportView", "viewBigInvoice", 0, 0, 720, 780)], 720, 780, opensAs="window")
    payment = dialog("PaymentDialog", "Payment", [W("Label", "lblPayment", 24, 18, 372, 44, text="", wordWrap=True, textColor=INK)] + fields([
        ("Paid on", "DateEdit", "dtPaidOn", {})], y=74, width=262), 420, 184, "Mark as paid", accent="#059669")
    customer_dialog = dialog("CustomerDialog", "Customer", fields([
        ("Name", "LineEdit", "txtCustName", {}), ("Contact", "LineEdit", "txtCustContact", {}), ("Email", "LineEdit", "txtCustEmail", {"placeholder": "name@company.example"}),
        ("Address", "LineEdit", "txtCustAddress", {}), ("Days to pay", "SpinBox", "spnCustDays", {"value": 30, "maximum": 120})]) + [
        W("Label", "lblCustError", 24, 234, 410, 24, text="", textColor="#DC2626")], 458, 322, "Save", accent="#4338CA", icon="save")
    cust = form("Customers", "Customers", [
        W("AppBar", "barCustomers", 0, 0, 1180, 68, title="Customers", subtitle="Double-click a cell to change it, or edit the whole customer in a dialog", icon="users", actions=["New customer|user-plus", "Edit|pencil"], accent="#4338CA"),
        W("SearchBox", "txtFindCustomer", 24, 86, 300, 34, placeholder="Search customers...", targetGrid="gridCustomers"),
        W("DataGrid", "gridCustomers", 24, 134, 744, 602, bindTable="Customers", editable=True,
          columnSettings="Customer | required | unique | width=125\nEmail | pattern=.+@.+ | message=That is not an email address | width=165\nAddress | width=160\nTerms_Days | title=Days to pay | min=0 | max=120"),
        W("Card", "cardCustomer", 788, 86, 368, 200, title="", subtitle="", icon="user", accent="#4338CA"),
        W("Label", "lblCustomerInfo", 808, 160, 328, 110, text="", wordWrap=True, textColor=MUTED),
        W("Chart", "chartCustomer", 788, 302, 368, 200, chartType="bar", title="Invoiced per month"),
        W("Card", "cardHistory", 788, 518, 368, 218, title="Latest invoices", subtitle="", icon="clock", accent="#4338CA"),
        W("Timeline", "tlCustomer", 808, 572, 332, 152, accent="#4338CA"),
    ], icon="users")

    js = DEMO_DATES + r'''
// Invoice Studio: lists, filters and the printable invoice. Totals, saving and payments are in the C# module Billing.
var STATUS = "CASE WHEN Paid_On IS NOT NULL THEN 'Paid' WHEN Due < date('now', 'localtime') THEN 'Overdue' ELSE 'Open' END";
var currentNumber = "";

function app_start() {
    moveDemoDates([["Invoices", "Issued"], ["Invoices", "Due"], ["Invoices", "Paid_On"]]);
}
function Invoices_load() {
    showInvoice(db.scalar("SELECT Number FROM Invoices ORDER BY Issued DESC, Number DESC LIMIT 1"));
}
function PaymentDialog_opened() {
    lblPayment.text = "Invoice " + currentNumber + ", " + money(db.scalar("SELECT Total FROM Invoices WHERE Number = ?", [currentNumber]));
    dtPaidOn.value = app.today();
}
function InvoiceWindow_opened() { showBigInvoice(); }
function showBigInvoice() {
    InvoiceWindow.title = "Invoice " + currentNumber;
    if (currentNumber) report.showIn("viewBigInvoice"); else viewBigInvoice.html = "";
}
function NewInvoice_load() { dtDue.value = DateAdd("d", 30, app.today()); cboService_changed(cboService.value); ShowTotals(); }
function Customers_load() { showCustomer(); }

function sqlText(s) { return "'" + String(s).replace(/'/g, "''") + "'"; }
function money(x) { return "$ " + FormatNumber(x || 0, 2); }

function barHome_action(name) {
    if (name == "New invoice") { app.showForm("NewInvoice"); return; }
    var path = app.saveFile("Excel workbook (*.xlsx)", "invoices.xlsx");
    if (path && excel.writeSheets(path, {
        "Invoices": db.table("SELECT Number, Customer, Issued, Due, Tax_Percent, Total, Paid_On, " + STATUS + " AS Status FROM Invoices ORDER BY Number"),
        "Lines": db.table("SELECT Number, Service, Quantity, Price, Quantity * Price AS Amount FROM Invoice_Lines"),
        "Customers": db.table("SELECT * FROM Customers") })) app.setStatus("Saved " + path);
}
function barInvoices_action() { app.showForm("NewInvoice"); }

function listOverdue_selected(customer, index, row) {
    var number = String(row[1]).split(",")[0];
    app.showForm("Invoices");
    tabStatus.value = "All";
    gridInvoices.setFilter("");
    showInvoice(number);
}

function tabStatus_changed(status) {
    gridInvoices.setFilter(status == "All" ? "" : "Status = '" + status + "'");
}
function gridInvoices_selected(row) { if (row && row.Number) showInvoice(row.Number); }

function invoiceStatus(number) { return db.scalar("SELECT " + STATUS + " FROM Invoices WHERE Number = ?", [number]); }

function showInvoice(number) {
    currentNumber = number || "";
    var status = number ? invoiceStatus(number) : "";
    badgeStatus.text = status || "No invoice";
    badgeStatus.variant = status == "Paid" ? "success" : status == "Overdue" ? "danger" : status == "Open" ? "info" : "neutral";
    btnPaid.enabled = status == "Open" || status == "Overdue";
    btnPdf.enabled = btnDeleteInvoice.enabled = !!status;
    btnBigInvoice.enabled = !!status;
    if (!status) { viewInvoice.html = ""; return; }
    buildInvoice(number);
    report.showIn("viewInvoice");
    if (app.isOpen("InvoiceWindow")) showBigInvoice();      // the other window follows
}

function buildInvoice(number) {
    var inv = db.query("SELECT * FROM Invoices WHERE Number = ?", [number])[0];
    var who = db.query("SELECT * FROM Customers WHERE Customer = ?", [inv.Customer])[0] || {};
    var net = db.scalar("SELECT SUM(Quantity * Price) FROM Invoice_Lines WHERE Number = ?", [number]) || 0;
    var esc = function (s) { return String(s || "").replace(/&/g, "&amp;").replace(/</g, "&lt;"); };
    report.clear();
    report.title("Invoice " + number);
    report.html("<table width='100%'><tr><td><b>Bill to</b><br>" + esc(inv.Customer) + "<br>" + esc(who.Contact) + "<br>" + esc(who.Address) +
                "</td><td align='right'><b>Date</b> " + inv.Issued + "<br><b>Due</b> " + inv.Due + (inv.Paid_On ? "<br><b>Paid</b> " + inv.Paid_On : "") + "</td></tr></table>");
    report.table(db.query("SELECT Service, Quantity, printf('%.2f', Price) AS Price, printf('%.2f', Quantity * Price) AS Amount FROM Invoice_Lines WHERE Number = ? ORDER BY _id", [number]), "");
    report.html("<p align='right'>Net " + money(net) + "<br>Tax " + inv.Tax_Percent + "% " + money(inv.Total - net) + "<br><b style='font-size:large'>Total " + money(inv.Total) + "</b></p>");
}

function btnPdf_clicked() {
    var path = app.saveFile("PDF (*.pdf)", currentNumber + ".pdf");
    if (!path) return;
    buildInvoice(currentNumber);
    if (report.savePdf(path)) app.setStatus("Saved " + path);
}

function btnDeleteInvoice_clicked() {
    if (!app.confirm("Delete invoice " + currentNumber + "?")) return;
    db.begin();
    db.remove("Invoice_Lines", "Number = ?", [currentNumber]);
    db.remove("Invoices", "Number = ?", [currentNumber]);
    db.commit();
    Invoices_load();
}

// ---- new invoice
function cboCustomer_changed(name) {
    var c = db.query("SELECT * FROM Customers WHERE Customer = ?", [name])[0];
    lblAddress.text = c ? c.Contact + "\n" + c.Address + "\nPays within " + c.Terms_Days + " days" : "";
    if (c) dtDue.value = DateAdd("d", Number(c.Terms_Days), dtIssued.value);
    ShowTotals();
}
function dtIssued_changed() { cboCustomer_changed(cboCustomer.value); }
function cboService_changed(name) {
    var price = db.scalar("SELECT Price FROM Services WHERE Service = ?", [name]);
    if (price) spnLinePrice.value = price;
}
function spnTax_changed() { ShowTotals(); }
function btnRemoveLine_clicked() {
    var row = gridDraft.selectedRow();
    if (!row || !row._id) { app.message("Select a line first."); return; }
    db.remove("Draft_Lines", "_id = ?", [row._id]);
    ShowTotals();
}
function btnClearDraft_clicked() { clearDraft(); }
function clearDraft() {
    db.exec("DELETE FROM Draft_Lines");
    cboCustomer.value = "";
    dtIssued.value = app.today();
    ShowTotals();
}

// ---- customers
// One dialog for both: opened with a customer it edits, opened with nothing it adds
var editedCustomer = null;
function barCustomers_action(name) {
    var c = name == "Edit" ? db.current("Customers") : null;
    if (app.openDialog("CustomerDialog", c) !== "ok") return;
    if (!c) db.setCurrent("Customers", gridCustomers.count() - 1);
    showCustomer();
}
function CustomerDialog_opened(customer) {
    editedCustomer = customer && customer.Customer ? customer : null;
    var c = editedCustomer || {};
    CustomerDialog.title = editedCustomer ? "Edit " + c.Customer : "New customer";
    txtCustName.text = c.Customer || "";
    txtCustContact.text = c.Contact || "";
    txtCustEmail.text = c.Email || "";
    txtCustAddress.text = c.Address || "";
    spnCustDays.value = c.Terms_Days || 30;
    lblCustError.text = "";
}
function btnCustomerDialogOK_clicked() {
    var name = txtCustName.text.trim(), old = editedCustomer ? editedCustomer.Customer : "";
    var error = !name ? "Type a name." : name != old && db.scalar("SELECT COUNT(*) FROM Customers WHERE Customer = ?", [name]) > 0 ? name + " is already in the list." :
                txtCustEmail.text && !/.+@.+/.test(txtCustEmail.text) ? "That is not an email address." : "";
    lblCustError.text = error;
    if (error) { app.keepOpen(); return; }
    var values = { Customer: name, Contact: txtCustContact.text, Email: txtCustEmail.text, Address: txtCustAddress.text, Terms_Days: spnCustDays.value };
    if (!old) { db.insert("Customers", values); return; }
    db.begin();
    db.update("Customers", values, "Customer = ?", [old]);
    db.exec("UPDATE Invoices SET Customer = ? WHERE Customer = ?", [name, old]);
    db.commit();
}
function gridCustomers_selected() { showCustomer(); }
function gridCustomers_edited() { showCustomer(); }
function showCustomer() {
    var c = db.current("Customers");
    if (!c || !c.Customer) return;
    var sum = db.query("SELECT COUNT(*) AS n, IFNULL(SUM(Total), 0) AS total, IFNULL(SUM(CASE WHEN Paid_On IS NULL THEN Total END), 0) AS open FROM Invoices WHERE Customer = ?", [c.Customer])[0];
    cardCustomer.title = c.Customer;
    cardCustomer.set("subtitle", c.Contact || "No contact yet");
    lblCustomerInfo.text = (c.Email || "") + "\n" + (c.Address || "") + "\n" + sum.n + " invoices, " + money(sum.total) + "\nStill open: " + money(sum.open);
    chartCustomer.set("bindQuery", "SELECT substr(Issued, 1, 7), ROUND(SUM(Total)) FROM Invoices WHERE Customer = " + sqlText(c.Customer) + " GROUP BY 1 ORDER BY 1");
    tlCustomer.set("bindQuery", "SELECT Number || '  $' || CAST(ROUND(Total) AS INTEGER), Issued, " + STATUS + " FROM Invoices WHERE Customer = " + sqlText(c.Customer) + " ORDER BY Issued DESC LIMIT 3");
}
'''
    cs = r'''
// Billing (C#): invoice lines, totals, numbering and payments.
using System;
using System.Collections.Generic;

public class Billing
{
    double Net()
    {
        return Convert.ToDouble(db.Scalar("SELECT IFNULL(SUM(Quantity * Price), 0) FROM Draft_Lines"));
    }

    public void ShowTotals()
    {
        double net = Net();
        double tax = net * spnTax.Value / 100;
        lblTotals.Text = string.Format("Net  $ {0:N2}\nTax  $ {1:N2}\nTotal  $ {2:N2}", net, tax, net + tax);
        bool hasCustomer = !string.IsNullOrEmpty(cboCustomer.Text);
        stepsNew.Value = !hasCustomer ? 0 : net <= 0 ? 1 : 2;
        btnSaveInvoice.Enabled = hasCustomer && net > 0;
    }

    public void btnAddLine_Click(object sender, EventArgs e)
    {
        if (string.IsNullOrWhiteSpace(cboService.Text))
        {
            MessageBox.Show("Type or choose a service first.");
            return;
        }
        db.Exec("INSERT INTO Draft_Lines (Service, Quantity, Price) VALUES (?, ?, ?)", new List<object> { cboService.Text, spnLineQty.Value, spnLinePrice.Value });
        spnLineQty.Value = 1;
        ShowTotals();
    }

    public void btnSaveInvoice_Click(object sender, EventArgs e)
    {
        double total = Math.Round(Net() * (1 + spnTax.Value / 100), 2);
        int next = Convert.ToInt32(db.Scalar("SELECT IFNULL(MAX(CAST(SUBSTR(Number, 5) AS INTEGER)), 2040) + 1 FROM Invoices"));
        string number = "INV-" + next;
        db.Begin();
        db.Exec("INSERT INTO Invoices (Number, Customer, Issued, Due, Tax_Percent, Total) VALUES (?, ?, ?, ?, ?, ?)",
                new List<object> { number, cboCustomer.Text, dtIssued.Value, dtDue.Value, spnTax.Value, total });
        db.Exec("INSERT INTO Invoice_Lines (Number, Service, Quantity, Price) SELECT ?, Service, Quantity, Price FROM Draft_Lines ORDER BY _id", new List<object> { number });
        db.Commit();
        clearDraft();
        app.CloseForm("saved", "NewInvoice");
        app.ShowForm("Invoices");
        showInvoice(number);
        app.SetStatus(number + " saved");
    }

    public void btnPaid_Click(object sender, EventArgs e)
    {
        // a dialog asks for the day; Cancel and Esc return null
        if (app.OpenDialog("PaymentDialog") != "ok") return;
        db.Exec("UPDATE Invoices SET Paid_On = ? WHERE Number = ?", new List<object> { dtPaidOn.Value, currentNumber });
        showInvoice(currentNumber);
        app.SetStatus(currentNumber + " is paid");
    }
}
'''
    dash["icon"], inv["icon"], inv["menuGroup"] = "house", "files", "Invoices"
    write("invoice_studio", "Invoice Studio", [dash, inv, new, cust, invoice_window, payment, customer_dialog], [module("Main", "javascript", js), module("Billing", "csharp", cs)], {
        "Customers": (["Customer TEXT", "Contact TEXT", "Email TEXT", "Address TEXT", "Terms_Days INTEGER"], customers),
        "Services": (["Service TEXT", "Price REAL"], services),
        "Invoices": (["Number TEXT", "Customer TEXT", "Issued DATE", "Due DATE", "Tax_Percent REAL", "Total REAL", "Paid_On DATE"], invoices),
        "Invoice_Lines": (["Number TEXT", "Service TEXT", "Quantity INTEGER", "Price REAL"], lines),
        "Draft_Lines": (["Service TEXT", "Quantity INTEGER", "Price REAL"], []),
        "Settings": SETTINGS}, navigation="menu", history=True, colour="#4338CA")


# =================================================================== Project Tracker
def project_tracker():
    rnd = random.Random(5)
    people = [("Aisha Khan", "Product", 32), ("Ben Ortiz", "Development", 40), ("Clara Jung", "Design", 32), ("Dev Patel", "Development", 40), ("Elif Demir", "Quality", 36)]
    projects = [("Mobile app", "Fourth Coffee", day(-70), day(24), "#2563EB"), ("Web shop relaunch", "Wingtip Toys", day(-48), day(41), "#7C3AED"),
                ("Data warehouse", "Trey Research", day(-90), day(-3), "#0F766E"), ("Brand refresh", "Margie's Travel", day(-20), day(60), "#DB2777")]
    names = {
        "Mobile app": ["Sign-up flow", "Push messages", "Offline mode", "Order history", "App icon", "Beta test", "Store listing", "Crash reports"],
        "Web shop relaunch": ["Product import", "Search page", "Checkout", "Payment provider", "Speed check", "Gift cards", "Translations", "Cookie banner"],
        "Data warehouse": ["Source inventory", "Nightly load", "Sales cube", "Access rights", "Quality checks", "Handover"],
        "Brand refresh": ["Interviews", "Mood boards", "Logo drafts", "Colour system", "Photo style", "Brand guide"]}
    tasks = []
    for p, _, start, end, _ in projects:
        s, e = datetime.date.fromisoformat(start), datetime.date.fromisoformat(end)
        for i, t in enumerate(names[p]):
            due = s + (e - s) * (i + 1) / len(names[p])
            late = (due - BASE).days
            state = "Done" if late < -6 else ("Doing" if late < 14 else "To do")
            hours = rnd.choice([4, 8, 12, 16, 24])
            tasks.append((t, p, rnd.choice(people)[0], state, rnd.choice(["Low", "Normal", "Normal", "High"]), due.isoformat(), hours,
                          hours if state == "Done" else round(hours * rnd.choice([0, 0.25, 0.5])) if state == "Doing" else 0, due.isoformat() if state == "Done" else None))

    def column(state, title, x, icon, accent):
        return [W("Card", "card" + state.replace(" ", ""), x, 134, 272, 602, title=title, subtitle="", icon=icon, accent=accent),
                W("CardList", "list" + state.replace(" ", ""), x + 10, 196, 252, 530, leading="none", rowHeight=62, accent=accent)]
    board = form("Board", "Board", [
        W("AppBar", "barBoard", 0, 0, 1180, 68, title="Project Tracker", subtitle="Click a card, then move it on", icon="columns-2", actions=["New task|plus", "Status report|file-text"], accent="#1D4ED8"),
        W("ComboBox", "cboProject", 24, 86, 240, 34, addAllItem=True, itemsTable="Projects", itemsColumn="Project"),
        W("ComboBox", "cboPerson", 276, 86, 220, 34, addAllItem=True, itemsTable="People", itemsColumn="Person"),
        W("ToggleSwitch", "swLate", 516, 90, 200, 28, text="Only late tasks", accent="#DC2626"),
    ] + column("To do", "To do", 24, "circle", "#64748B") + column("Doing", "In progress", 308, "loader", "#2563EB") + column("Done", "Done", 592, "circle-check", "#059669") + [
        W("Card", "cardTask", 880, 86, 276, 650, title="Task", subtitle="", icon="square-check", accent="#1D4ED8"),
        W("Badge", "badgePriority", 896, 158, 116, 26, text="Normal", variant="info"), W("Badge", "badgeLate", 1020, 158, 120, 26, text="", variant="neutral"),
        W("Label", "lblWho", 896, 196, 244, 20, text="Who", textColor=MUTED), W("ComboBox", "cboWho", 896, 218, 244, 32, itemsTable="People", itemsColumn="Person"),
        W("Label", "lblDueTask", 896, 258, 244, 20, text="Due", textColor=MUTED), W("DateEdit", "dtTaskDue", 896, 280, 244, 32),
        W("Label", "lblPrio", 896, 320, 244, 20, text="Priority", textColor=MUTED), W("ComboBox", "cboPriority", 896, 342, 244, 32, items=["Low", "Normal", "High"]),
        W("Label", "lblSpent", 896, 382, 116, 20, text="Hours spent", textColor=MUTED), W("Label", "lblPlan", 1024, 382, 116, 20, text="Hours planned", textColor=MUTED),
        W("SpinBox", "spnSpent", 896, 404, 116, 32, maximum=999), W("SpinBox", "spnPlan", 1024, 404, 116, 32, maximum=999),
        W("ProgressBar", "prgTask", 896, 452, 244, 18, value=0),
        W("Button", "btnSaveTask", 896, 488, 244, 38, text="Save changes", variant="secondary", icon="save", accent="#1D4ED8"),
        W("Button", "btnBack", 896, 540, 116, 38, text="Back", variant="outline", icon="arrow-left", accent="#1D4ED8"),
        W("Button", "btnForward", 1024, 540, 116, 38, text="Next", variant="primary", icon="arrow-right", accent="#1D4ED8"),
        W("Button", "btnDeleteTask", 896, 682, 244, 36, text="Delete task", variant="text", icon="trash", accent="#DC2626"),
    ])
    progress = "100.0 * SUM(CASE WHEN Status = 'Done' THEN Hours_Planned ELSE MIN(Hours_Spent, Hours_Planned) END) / SUM(Hours_Planned)"
    cards = []
    for i, (p, client, start, end, colour) in enumerate(projects):
        x = 24 + i * 289
        safe = p.replace("'", "''")
        cards += [W("Card", "cardP%d" % (i + 1), x, 88, 265, 236, title=p, subtitle=client, icon="folder", accent=colour),
                  W("ProgressRing", "ringP%d" % (i + 1), x + 16, 170, 120, 120, accent=colour, title="done", bindQuery="SELECT %s FROM Tasks WHERE Project = '%s'" % (progress, safe)),
                  W("Label", "lblP%d" % (i + 1), x + 148, 180, 108, 60, wordWrap=True, textColor=MUTED,
                    bindQuery="SELECT SUM(Status = 'Done') || ' of ' || COUNT(*) || ' tasks' FROM Tasks WHERE Project = '%s'" % safe),
                  W("Label", "lblE%d" % (i + 1), x + 148, 246, 108, 40, wordWrap=True, textColor=MUTED, bindQuery="SELECT 'Ends ' || Ends FROM Projects WHERE Project = '%s'" % safe)]
    projects_form = form("Projects", "Projects", [
        W("AppBar", "barProjects", 0, 0, 1180, 68, title="Projects", subtitle="How far along is each project?", icon="folder-open", actions=["Export|download"], accent="#1D4ED8")] + cards + [
        W("Chart", "chartHours", 24, 344, 640, 392, chartType="bar", title="Hours planned and spent",
          bindQuery="SELECT Project, SUM(Hours_Planned) AS Planned, SUM(Hours_Spent) AS Spent FROM Tasks GROUP BY 1 ORDER BY 1"),
        W("Card", "cardNext", 684, 344, 472, 392, title="Next deadlines", subtitle="", icon="calendar", accent="#1D4ED8"),
        W("Timeline", "tlNext", 704, 404, 436, 320, accent="#1D4ED8",
          bindQuery="SELECT Task, Due, Project || ' - ' || Person FROM Tasks WHERE Status <> 'Done' ORDER BY Due LIMIT 6"),
    ])
    team = form("Team", "Team", [
        W("AppBar", "barTeam", 0, 0, 1180, 68, title="Team", subtitle="Who has time, who has too much?", icon="users", actions=["Balance check|scale"], accent="#1D4ED8"),
        W("Card", "cardTeam", 24, 88, 380, 648, title="People", subtitle="Open hours", icon="users", accent="#1D4ED8"),
        W("CardList", "listTeam", 36, 164, 356, 560, rowHeight=66, accent="#1D4ED8",
          bindQuery="SELECT p.Person, p.Role || ', ' || COUNT(t._id) || ' open tasks', IFNULL(SUM(t.Hours_Planned - t.Hours_Spent), 0) || ' h' FROM People p LEFT JOIN Tasks t ON t.Person = p.Person AND t.Status <> 'Done' GROUP BY p.Person, p.Role ORDER BY p.Person"),
        W("Chart", "chartLoad", 424, 88, 732, 300, chartType="hbar", title="Open hours per person",
          bindQuery="SELECT Person, SUM(Hours_Planned - Hours_Spent) FROM Tasks WHERE Status <> 'Done' GROUP BY 1 ORDER BY 2 DESC"),
        W("DataGrid", "gridTeamTasks", 424, 404, 732, 220, bindQuery="SELECT Task, Project, Status, Due, Hours_Planned AS Planned, Hours_Spent AS Spent, Person FROM Tasks WHERE Status <> 'Done' ORDER BY Due", editable=False, showTotals=True,
          columnSettings="Status | type=badge | width=76\nDue | format=d mmm yyyy | width=100\nPlanned | total=sum | width=76\nSpent | total=sum | width=70", conditionalFormats="Planned : bar #93C5FD"),
        W("Alert", "alertTeam", 424, 640, 732, 96, title="Balance check", text="Press Balance check at the top right: a Python module looks for people with more open work than a week holds.", variant="info"),
    ])

    task_dialog = dialog("TaskDialog", "New task", fields([
        ("Task", "LineEdit", "txtNewTask", {"placeholder": "What has to be done?"}), ("Project", "ComboBox", "cboNewProject", {"itemsTable": "Projects", "itemsColumn": "Project"}),
        ("Who", "ComboBox", "cboNewPerson", {"itemsTable": "People", "itemsColumn": "Person"}), ("Priority", "ComboBox", "cboNewPriority", {"items": ["Low", "Normal", "High"]}),
        ("Due", "DateEdit", "dtNewDue", {}), ("Hours", "SpinBox", "spnNewHours", {"value": 8, "minimum": 1, "maximum": 999})]) + [
        W("Label", "lblTaskError", 24, 276, 410, 24, text="", textColor="#DC2626")], 458, 364, "Add task", accent="#1D4ED8", icon="plus")

    js = DEMO_DATES + r'''
// Project Tracker: the board. The checks of the Team form are in the Python module Balance.
var COLUMNS = ["To do", "Doing", "Done"];
var taskId = 0;
var boardIds = {};

function app_start() {
    moveDemoDates([["Tasks", "Due"], ["Tasks", "Finished"], ["Projects", "Starts"], ["Projects", "Ends"]]);
}
function Board_load() { fillBoard(); }

function boardFilter() {
    var parts = [];
    if (cboProject.value != "(All)") parts.push("Project = '" + String(cboProject.value).replace(/'/g, "''") + "'");
    if (cboPerson.value != "(All)") parts.push("Person = '" + String(cboPerson.value).replace(/'/g, "''") + "'");
    if (swLate.checked) parts.push("Status <> 'Done' AND Due < date('now', 'localtime')");
    return parts.length ? " AND " + parts.join(" AND ") : "";
}

function fillBoard() {
    var lists = { "To do": listTodo, "Doing": listDoing, "Done": listDone };
    var cards = { "To do": cardTodo, "Doing": cardDoing, "Done": cardDone };
    var titles = { "To do": "To do", "Doing": "In progress", "Done": "Done" };
    var first = 0;
    COLUMNS.forEach(function (status) {
        var rows = db.query("SELECT _id, Task, Project, Person, Due FROM Tasks WHERE Status = ?" + boardFilter() + " ORDER BY Due" + (status == "Done" ? " DESC" : ""), [status]);
        lists[status].items = rows.map(function (r) { return r.Task + "|" + r.Project + ", " + String(r.Person).split(" ")[0] + "|" + String(r.Due).substring(5); });
        boardIds[status] = rows.map(function (r) { return r._id; });
        cards[status].title = titles[status] + " (" + rows.length + ")";
        if (!first && rows.length && status != "Done") first = rows[0]._id;
    });
    if (!db.scalar("SELECT COUNT(*) FROM Tasks WHERE _id = ?", [taskId])) taskId = first;
    showTask(taskId);
}
function cboProject_changed() { fillBoard(); }
function cboPerson_changed() { fillBoard(); }
function swLate_changed() { fillBoard(); }
function listTodo_selected(title, index) { showTask(boardIds["To do"][index]); }
function listDoing_selected(title, index) { showTask(boardIds["Doing"][index]); }
function listDone_selected(title, index) { showTask(boardIds["Done"][index]); }

function showTask(id) {
    taskId = id || 0;
    var t = db.query("SELECT *, Status <> 'Done' AND Due < date('now', 'localtime') AS Late FROM Tasks WHERE _id = ?", [taskId])[0];
    [btnSaveTask, btnBack, btnForward, btnDeleteTask].forEach(function (b) { b.enabled = !!t; });
    if (!t) { cardTask.title = "No task"; cardTask.set("subtitle", "Click a card on the board"); return; }
    cardTask.title = t.Task;
    cardTask.set("subtitle", t.Project);
    badgePriority.text = t.Priority;
    badgePriority.variant = t.Priority == "High" ? "danger" : t.Priority == "Low" ? "neutral" : "info";
    badgeLate.text = t.Status == "Done" ? "Finished" : t.Late ? "Late" : "On time";
    badgeLate.variant = t.Status == "Done" ? "success" : t.Late ? "warning" : "neutral";
    cboWho.value = t.Person;
    cboPriority.value = t.Priority;
    dtTaskDue.value = t.Due;
    spnSpent.value = t.Hours_Spent;
    spnPlan.value = t.Hours_Planned;
    prgTask.value = t.Hours_Planned > 0 ? Math.min(100, Math.round(100 * t.Hours_Spent / t.Hours_Planned)) : 0;
    btnBack.enabled = t.Status != "To do";
    btnForward.enabled = t.Status != "Done";
}

function btnSaveTask_clicked() {
    db.update("Tasks", { Person: cboWho.value, Priority: cboPriority.value, Due: dtTaskDue.value, Hours_Spent: spnSpent.value, Hours_Planned: spnPlan.value }, "_id = ?", [taskId]);
    app.setStatus("Saved");
    fillBoard();
}
function moveTask(step) {
    var status = COLUMNS[COLUMNS.indexOf(db.scalar("SELECT Status FROM Tasks WHERE _id = ?", [taskId])) + step];
    if (!status) return;
    db.update("Tasks", { Status: status, Finished: status == "Done" ? app.today() : null }, "_id = ?", [taskId]);
    app.setStatus(cardTask.title + ": " + status);
    fillBoard();
}
function btnBack_clicked() { moveTask(-1); }
function btnForward_clicked() { moveTask(1); }
function btnDeleteTask_clicked() {
    if (!app.confirm("Delete the task \"" + cardTask.title + "\"?")) return;
    db.remove("Tasks", "_id = ?", [taskId]);
    fillBoard();
}

function barBoard_action(name) {
    if (name == "New task") {
        if (app.openDialog("TaskDialog") === "ok") fillBoard();
    } else statusReport();
}
function TaskDialog_opened() {
    txtNewTask.text = lblTaskError.text = "";
    if (cboProject.value != "(All)") cboNewProject.value = cboProject.value;
    if (cboPerson.value != "(All)") cboNewPerson.value = cboPerson.value;
    cboNewPriority.value = "Normal";
    dtNewDue.value = DateAdd("d", 7, app.today());
    spnNewHours.value = 8;
}
function btnTaskDialogOK_clicked() {
    if (!txtNewTask.text.trim()) { lblTaskError.text = "Say what has to be done."; app.keepOpen(); return; }
    taskId = db.insert("Tasks", { Task: txtNewTask.text.trim(), Project: cboNewProject.value, Person: cboNewPerson.value, Status: "To do", Priority: cboNewPriority.value,
                                  Due: Format(dtNewDue.value, "yyyy-mm-dd"), Hours_Planned: spnNewHours.value, Hours_Spent: 0 });
}

function statusReport() {
    report.clear();
    report.title("Project status");
    report.kpi("Open tasks", db.count("Tasks", "Status <> 'Done'"));
    report.kpi("Late tasks", db.count("Tasks", "Status <> 'Done' AND Due < date('now', 'localtime')"));
    report.kpi("Hours left", db.scalar("SELECT SUM(Hours_Planned - Hours_Spent) FROM Tasks WHERE Status <> 'Done'"));
    report.chart("SELECT Project, SUM(Hours_Planned) AS Planned, SUM(Hours_Spent) AS Spent FROM Tasks GROUP BY 1", "bar", "Hours planned and spent");
    report.table("SELECT Project, Task, Person, Due, Priority FROM Tasks WHERE Status <> 'Done' AND Due < date('now', 'localtime') ORDER BY Due", "Late tasks");
    report.table("SELECT Project, Task, Person, Status, Due FROM Tasks WHERE Status <> 'Done' ORDER BY Project, Due", "Open tasks");
    report.show();
}

function barProjects_action() {
    var path = app.saveFile("Excel workbook (*.xlsx)", "projects.xlsx");
    if (path && excel.writeSheets(path, { "Projects": db.table("SELECT * FROM Projects"), "Tasks": db.table("SELECT * FROM Tasks"), "People": db.table("SELECT * FROM People") }))
        app.setStatus("Saved " + path);
}

function listTeam_selected(person) {
    gridTeamTasks.setFilter("Person = '" + String(person).replace(/'/g, "''") + "'");
}
'''
    py = r'''
# Balance check (Python): compares everyone's open hours with the hours they work in a week.

def barTeam_action(name):
    people = db.query("SELECT Person, Week_Hours FROM People ORDER BY Person")
    tasks = db.query("SELECT Person, Task, Hours_Planned - Hours_Spent AS Left FROM Tasks WHERE Status <> 'Done'")
    load = {p["Person"]: 0 for p in people}
    for t in tasks:
        load[t["Person"]] = load.get(t["Person"], 0) + max(0, t["Left"])
    free = {p["Person"]: p["Week_Hours"] - load[p["Person"]] for p in people}
    busy = sorted((who for who in free if free[who] < 0), key=free.get)
    if not busy:
        alertTeam.variant = "success"
        alertTeam.title = "Everyone fits into one week"
        alertTeam.text = "Most free time: " + max(free, key=free.get)
        return
    helper = max(free, key=free.get)
    alertTeam.variant = "warning"
    alertTeam.title = "Too much for one week: " + ", ".join(busy)
    first = busy[0]
    text = "%s has %d h more open work than a week holds." % (first, -free[first])
    movable = sorted((t for t in tasks if t["Person"] == first and 0 < t["Left"] <= max(free[helper], 0)), key=lambda t: -t["Left"])
    if movable:
        text += " Idea: give '%s' (%d h) to %s, who has %d h free." % (movable[0]["Task"], movable[0]["Left"], helper, free[helper])
    alertTeam.text = text
'''
    write("project_tracker", "Project Tracker", [board, projects_form, team, task_dialog], [module("Main", "javascript", js), module("Balance", "python", py)], {
        "Projects": (["Project TEXT", "Client TEXT", "Starts DATE", "Ends DATE", "Colour TEXT"], projects),
        "People": (["Person TEXT", "Role TEXT", "Week_Hours INTEGER"], people),
        "Tasks": (["Task TEXT", "Project TEXT", "Person TEXT", "Status TEXT", "Priority TEXT", "Due DATE", "Hours_Planned INTEGER", "Hours_Spent INTEGER", "Finished DATE"], tasks),
        "Settings": SETTINGS})


# =================================================================== Time Clock
WORKED = "((CAST(strftime('%s', '2000-01-01 ' || IFNULL(End, strftime('%H:%M', 'now', 'localtime'))) AS INTEGER) - CAST(strftime('%s', '2000-01-01 ' || Start) AS INTEGER) + 86400) % 86400) / 3600.0"
CLOCK_ACCOUNTS = [("admin", "Admin-2024!", "admin", "Alex Morgan"), ("sam", "Sam-2024!", "manager", "Sam Lee"), ("kim", "Kim-2024!", "user", "Kim Novak")]


def time_clock(builder):
    accent = "#C2410C"
    rnd = random.Random(11)
    people = [(u, n) for u, _, _, n in CLOCK_ACCOUNTS] + [("noor", "Noor Amin"), ("leo", "Leo Costa")]
    punches = []
    # four weeks up to the Sunday after BASE; what lies in the future is removed at the first start
    monday = BASE - datetime.timedelta(days=BASE.weekday())
    for d in range(-28, 5):
        when = monday + datetime.timedelta(days=d)
        if when.weekday() > 4:
            continue
        for user, person in people:
            if rnd.random() < 0.06:
                continue
            start = 7 * 60 + 30 + rnd.randint(0, 80)
            lunch = 12 * 60 + rnd.randint(-15, 30)
            back = lunch + rnd.randint(25, 55)
            end = back + rnd.randint(200, 290)
            hm = lambda m: "%02d:%02d" % divmod(m, 60)
            punches.append((user, person, when.isoformat(), hm(start), hm(lunch), rnd.choice(["", "", "", "Customer visit", "Home office"])))
            punches.append((user, person, when.isoformat(), hm(back), hm(end), ""))

    login = form("Login", "Sign in", [
        W("Icon", "icoBrand", 506, 24, 40, 40, icon="clock", accent=accent, tile="soft"),
        W("Label", "lblBrand", 552, 26, 300, 36, text="Time Clock", fontSize=18, bold=True, textColor=INK),
        W("LoginPanel", "loginPanel", 400, 88, 380, 520, title="Good to see you", subtitle="Look into the camera, touch the reader or type your password.",
          buttonText="Sign in", accent=accent, icon="lock", rememberUser=True, showPasswordToggle=True, faceSignIn=True, fingerprintSignIn=True),
        W("Label", "lblDemo", 330, 632, 520, 44, text="Demo accounts: admin / Admin-2024!  (administrator)   sam / Sam-2024!  (manager)   kim / Kim-2024!  (user)",
          alignment="center", wordWrap=True, textColor=MUTED),
        W("Label", "lblHint", 330, 682, 520, 56, alignment="center", wordWrap=True, textColor="#94A3B8",
          text="New here? Create an account, then set up your face or fingerprint. Nothing leaves this PC and no picture is saved."),
    ])
    clock = form("Clock", "My time", [
        W("AppBar", "barClock", 0, 0, 1180, 68, title="Time Clock", subtitle="Come, go, done", icon="clock", actions=[], accent=accent),
        W("UserMenu", "userMenu", 886, 11, 286, 46, accent=accent),
        W("Card", "cardNow", 24, 88, 368, 336, title="Now", subtitle="", icon="user", accent=accent),
        W("Label", "lblTime", 44, 168, 328, 64, text="00:00", fontSize=34, bold=True, alignment="center", textColor=INK),
        W("Label", "lblState", 44, 236, 328, 24, text="", alignment="center", textColor=MUTED),
        W("LineEdit", "txtNote", 44, 276, 328, 34, placeholder="Note (optional)"),
        W("Button", "btnClock", 44, 326, 328, 52, text="Clock in", variant="success", icon="play", fontSize=12),
        W("Label", "lblSignIn", 44, 386, 328, 24, text="", alignment="center", textColor=MUTED),
        W("KpiCard", "kpiToday", 412, 88, 236, 92, title="Today", suffix=" h", decimals=1, accent=accent),
        W("KpiCard", "kpiWeek", 666, 88, 236, 92, title="This week", suffix=" h", decimals=1, accent="#1D4ED8"),
        W("KpiCard", "kpiMonth", 920, 88, 236, 92, title="Last 30 days", suffix=" h", decimals=1, accent="#0F766E"),
        W("Chart", "chartMine", 412, 200, 744, 224, chartType="bar", title="My hours per day"),
        W("DataGrid", "gridMine", 24, 444, 1132, 292, editable=False, showTotals=True, showStatusBar=True,
          columnSettings="Date | format=ddd d mmm yyyy | width=130\nHours | format=0.00 | total=sum | width=90"),
        W("Timer", "tmrClock", 1100, 700, 40, 30, interval=5000, running=True),
    ])
    team = form("Team", "Team", [
        W("AppBar", "barTeam", 0, 0, 1180, 68, title="Team", subtitle="Who is in, who worked how long", icon="users", actions=["Correct a time|pencil", "Time sheet to Excel|download"], accent=accent),
        W("Card", "cardIn", 24, 88, 320, 648, title="In the house", subtitle="Clocked in right now", icon="house", accent="#0F766E"),
        W("CardList", "listIn", 36, 164, 296, 560, leading="avatar", accent="#0F766E",
          bindQuery="SELECT Person, 'since ' || Start || CASE WHEN Date < date('now', 'localtime') THEN ' (' || Date || ')' ELSE '' END, '' FROM Punches WHERE End IS NULL ORDER BY Person"),
        W("Chart", "chartTeam", 364, 88, 792, 260, chartType="hbar", title="Hours in the last 7 days",
          bindQuery="SELECT Person, ROUND(SUM(" + WORKED + "), 1) FROM Punches WHERE Date > date('now', 'localtime', '-7 days') GROUP BY 1 ORDER BY 2 DESC"),
        W("SearchBox", "txtFindPunch", 364, 364, 300, 34, placeholder="Search person, date, note...", targetGrid="gridAll"),
        W("Label", "lblFix", 684, 364, 472, 34, text="Forgotten to clock out? Select the row and press Correct a time.", textColor=MUTED),
        W("DataGrid", "gridAll", 364, 410, 792, 326, bindTable="Punches", editable=True, sort="Date desc, Person", showStatusBar=True,
          columnSettings="User | hidden\nPerson | width=120\nDate | format=ddd d mmm yyyy | width=130\nStart | pattern=[0-2][0-9]:[0-5][0-9] | message=Type a time like 08:30\nEnd | pattern=[0-2][0-9]:[0-5][0-9] | message=Type a time like 17:15", conditionalFormats="End is blank : row yellow"),
    ])
    team["roles"] = "admin, manager"
    users = form("Users", "Users", [
        W("AppBar", "barUsers", 0, 0, 1180, 68, title="Users", subtitle="Accounts, roles, faces and fingerprints", icon="shield", actions=[], accent=accent),
        W("UserManager", "userManager", 24, 88, 1132, 648, title="Accounts", roles=["admin", "manager", "user"], showHistory=True),
    ])
    users["roles"] = "admin"
    clock["icon"], team["icon"], users["icon"] = "clock", "users", "shield"
    punch = dialog("PunchDialog", "Correct a time", [W("Label", "lblPunch", 24, 16, 332, 24, text="", textColor=INK, bold=True)] + fields([
        ("Came", "LineEdit", "txtStart", {"placeholder": "08:30"}), ("Left", "LineEdit", "txtEnd", {"placeholder": "17:15, empty = still here"}),
        ("Note", "LineEdit", "txtPunchNote", {})], y=52, label=80, width=252) + [W("Label", "lblPunchError", 24, 180, 332, 24, text="", textColor="#DC2626")], 380, 268, "Save", accent=accent, icon="save")
    punch["roles"] = "admin, manager"

    js = r'''
// Time Clock: everyone sees their own hours after signing in; managers see the team.
var WORKED = "@WORKED@";

// First start: the sample weeks move by whole weeks (so weekends stay weekends) and end yesterday.
function app_start() {
    var base = db.scalar("SELECT Value FROM Settings WHERE Name = 'demo_date'");
    if (!base) return;
    var days = 7 * Math.ceil(Number(db.scalar("SELECT julianday('now', 'localtime', 'start of day') - julianday(?)", [base])) / 7);
    db.begin();
    db.exec("UPDATE Punches SET Date = date(Date, ?)", [days + " days"]);
    db.exec("DELETE FROM Punches WHERE Date >= date('now', 'localtime')");
    db.exec("DELETE FROM Settings WHERE Name = 'demo_date'");
    db.commit();
}

function app_login(user, role) {
    app.showForm("Clock");
    showMine();
}

function openPunch() {
    return db.query("SELECT * FROM Punches WHERE User = ? AND End IS NULL ORDER BY _id DESC LIMIT 1", [auth.user])[0];
}
function hours(where) {
    return db.scalar("SELECT IFNULL(SUM(" + WORKED + "), 0) FROM Punches WHERE User = ? AND " + where, [auth.user]);
}

function showMine() {
    if (!auth.signedIn) return;
    var open = openPunch(), me = "'" + String(auth.user).replace(/'/g, "''") + "'";
    cardNow.title = auth.fullName || auth.user;
    cardNow.set("subtitle", open ? "Clocked in" : "Not clocked in");
    btnClock.text = open ? "Clock out" : "Clock in";
    btnClock.set("variant", open ? "danger" : "success");
    btnClock.set("icon", open ? "log-out" : "play");
    lblSignIn.text = auth.hasFace() || auth.hasFingerprint() ? "" : "Tip: Account > Face and fingerprint signs you in faster";
    chartMine.set("bindQuery", "SELECT substr(Date, 6), ROUND(SUM(" + WORKED + "), 1) FROM Punches WHERE User = " + me + " AND Date > date('now', 'localtime', '-14 days') GROUP BY Date ORDER BY Date");
    gridMine.set("bindQuery", "SELECT Date, Start, IFNULL(End, '') AS End, ROUND(" + WORKED + ", 2) AS Hours, Note FROM Punches WHERE User = " + me + " ORDER BY Date DESC, Start DESC");
    showTime();
}

function showTime() {
    lblTime.text = db.scalar("SELECT strftime('%H:%M', 'now', 'localtime')");
    if (!auth.signedIn) return;
    var open = openPunch();
    lblState.text = open ? "In since " + open.Start + (open.Date < app.today() ? " (" + open.Date + ")" : "") : "Have a good day";
    kpiToday.value = hours("Date = date('now', 'localtime')");
    kpiWeek.value = hours("Date >= date('now', 'localtime', 'weekday 0', '-6 days')");
    kpiMonth.value = hours("Date > date('now', 'localtime', '-30 days')");
}
function tmrClock_timeout() { showTime(); }

function btnClock_clicked() {
    var open = openPunch(), now = db.scalar("SELECT strftime('%H:%M', 'now', 'localtime')");
    if (open) db.update("Punches", { End: now, Note: txtNote.text || open.Note }, "_id = ?", [open._id]);
    else db.insert("Punches", { User: auth.user, Person: auth.fullName || auth.user, Date: app.today(), Start: now, Note: txtNote.text });
    txtNote.text = "";
    app.setStatus(open ? "Clocked out at " + now : "Clocked in at " + now);
    showMine();
}

// A dialog, opened with the row that is selected in the grid
var punchId = 0;
function PunchDialog_opened(row) {
    punchId = row._id;
    lblPunch.text = row.Person + ", " + row.Date;
    txtStart.text = row.Start || "";
    txtEnd.text = row.End || "";
    txtPunchNote.text = row.Note || "";
    lblPunchError.text = "";
}
function btnPunchDialogOK_clicked() {
    var time = /^([01][0-9]|2[0-3]):[0-5][0-9]$/;
    if (!time.test(txtStart.text) || (txtEnd.text && !time.test(txtEnd.text))) { lblPunchError.text = "Type times like 08:30."; app.keepOpen(); return; }
    db.update("Punches", { Start: txtStart.text, End: txtEnd.text || null, Note: txtPunchNote.text }, "_id = ?", [punchId]);
}

function barTeam_action(name) {
    if (name == "Correct a time") {
        var row = db.current("Punches");
        if (!row || !row._id) { app.message("Select a row first."); return; }
        if (app.openDialog("PunchDialog", row) === "ok") app.setStatus("Corrected");
        return;
    }
    var path = app.saveFile("Excel workbook (*.xlsx)", "time_sheet.xlsx");
    if (path && excel.writeSheets(path, [
        ["Per day", db.table("SELECT Person, Date, ROUND(SUM(" + WORKED + "), 2) AS Hours FROM Punches GROUP BY 1, 2 ORDER BY 1, 2")],
        ["Entries", db.table("SELECT Person, Date, Start, End, Note FROM Punches ORDER BY Date, Person, Start")]])) app.setStatus("Saved " + path);
}
'''.replace("@WORKED@", WORKED)
    write("time_clock", "Time Clock", [login, clock, team, users, punch], [module("Main", "javascript", js)], {
        "Punches": (["User TEXT", "Person TEXT", "Date DATE", "Start TEXT", "End TEXT", "Note TEXT"], punches),
        "Settings": SETTINGS},
        login={"required": True, "form": "Login", "minPasswordLength": 8, "allowSignUp": True, "signUpRole": "user", "autoSignOutMinutes": 5},
        navigation="menu", colour=accent)
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
    for user, password, role, full in CLOCK_ACCOUNTS:
        subprocess.run([builder, "--add-user", os.path.join(OUT, "time_clock.sgab"), user, password, role, full], check=True, env=env)


# =================================================================== Event Check-in
def event_checkin():
    global _ids
    _ids = itertools.count(1)   # the same ids whether or not time_clock was built before
    rnd = random.Random(53)
    first = ["Amara", "Ben", "Chiara", "Diego", "Elif", "Finn", "Grace", "Hiro", "Ines", "Jonas", "Kaya", "Liam", "Mina", "Noah", "Olga", "Pavel",
             "Quinn", "Rosa", "Sven", "Tala", "Uma", "Victor", "Wren", "Yusuf", "Zoe", "Aiko", "Bruno", "Celine"]
    last = ["Okoye", "Turner", "Bianchi", "Ramos", "Demir", "Larsen", "Hall", "Tanaka", "Costa", "Weber", "Aydin", "Murphy", "Park", "Schmidt",
            "Ivanova", "Novak", "Reed", "Marin", "Lind", "Haddad", "Rao", "Petit", "Ellis", "Khan", "Brandt", "Sato", "Alves", "Moreau"]
    companies = ["Adatum", "Contoso", "Fabrikam", "Lamna", "Northwind", "Tailspin", "Trey Research", "Wingtip"]
    sessions = ["Keynote", "Data without code", "Forms that people like", "Offline AI", "Excel to app", "Security basics"]
    guests = []
    for i, (f, l) in enumerate(zip(first, last)):
        kind = "VIP" if i % 7 == 2 else "Speaker" if i % 9 == 4 else "Standard"
        code = "EV26-%04d-%04X" % (1001 + i, rnd.randint(0x1000, 0xFFFF))
        arrived = "09:%02d" % (2 + i * 3) if i < 9 else None
        guests.append((code, "%s %s" % (f, l), rnd.choice(companies), kind, "Table %d" % (1 + i % 6),
                       ", ".join(sorted(rnd.sample(sessions, 3))), arrived))
    violet = "#6D28D9"

    desk = form("CheckIn", "Check-in", [
        W("AppBar", "barDesk", 0, 0, 1180, 68, title="Event Check-in", subtitle="Scan a ticket or a name badge to let a guest in", icon="ticket", actions=["Welcome screen|monitor"], accent=violet),
        W("QrScanner", "scanTicket", 24, 88, 520, 520, accent=violet, placeholder="Start the camera and hold a ticket in front of it, or open a picture of one."),
        W("Button", "btnTry", 24, 622, 250, 40, text="Try it without a camera", variant="secondary", accent=violet, icon="sparkles",
          toolTip="Makes a picture of the next guest's ticket or badge and scans it"),
        W("LineEdit", "txtCode", 24, 676, 390, 38, placeholder="Or type the ticket code, e.g. EV26-1012-..."),
        W("Button", "btnCheckIn", 426, 676, 118, 38, text="Check in", variant="primary", accent=violet, icon="check"),
        W("Alert", "alertGuest", 564, 88, 592, 96, title="Ready", text="The guest shows up here after a scan.", variant="info"),
        W("KpiCard", "kpiHere", 564, 200, 188, 92, title="Checked in", accent="#16A34A", bindQuery="SELECT COUNT(*) FROM Guests WHERE Arrived IS NOT NULL"),
        W("KpiCard", "kpiOpen", 766, 200, 188, 92, title="Still to come", accent="#D97706", bindQuery="SELECT COUNT(*) FROM Guests WHERE Arrived IS NULL"),
        W("KpiCard", "kpiVip", 968, 200, 188, 92, title="VIPs here", accent=violet, bindQuery="SELECT COUNT(*) FROM Guests WHERE Arrived IS NOT NULL AND Type = 'VIP'"),
        W("DataGrid", "gridHere", 564, 308, 592, 428, bindQuery="SELECT Arrived, Name, Company, Type, Seat FROM Guests WHERE Arrived IS NOT NULL ORDER BY Arrived DESC, _id DESC", editable=False,
          showStatusBar=True, columnSettings="Arrived | width=88\nName | width=135\nCompany | width=110\nType | type=badge | width=88\nSeat | width=76"),
    ])

    tickets = form("Tickets", "Tickets", [
        W("AppBar", "barTickets", 0, 0, 1180, 68, title="Tickets", subtitle="Every guest has a QR ticket for the phone and a color badge that holds more", icon="qr-code",
          actions=["Save all tickets|download"], accent=violet),
        W("SearchBox", "txtFind", 24, 86, 260, 34, placeholder="Search name, company, code...", targetGrid="gridGuests"),
        W("Button", "btnFindQr", 296, 86, 150, 34, text="Find by QR", variant="outline", accent=violet, icon="scan"),
        W("DataGrid", "gridGuests", 24, 134, 580, 602, bindTable="Guests", editable=True, showStatusBar=True, frozenColumns=2,
          columnSettings="Ticket | required | unique | width=128\nName | required | width=130\nType | list=Standard, VIP, Speaker | type=badge | width=84\nSessions | width=220"),
        W("Card", "cardTicket", 624, 86, 532, 322, title="Ticket", subtitle="Holds the ticket code; every phone and scanner reads it", icon="ticket", accent=violet),
        W("QrCode", "qrTicket", 644, 164, 224, 224, bindTable="Guests", bindColumn="Ticket", caption="{0}"),
        W("TabBar", "tabLook", 884, 168, 252, 36, items=["Black and white", "Color"], tabStyle="segmented", accent=violet),
        W("Label", "lblGuest", 884, 216, 252, 28, bindTable="Guests", bindColumn="Name", bold=True, fontSize=13),
        W("Label", "lblCompany", 884, 244, 252, 24, bindTable="Guests", bindColumn="Company", textColor=MUTED),
        W("Button", "btnSaveTicket", 884, 344, 252, 38, text="Save this ticket", variant="primary", accent=violet, icon="download"),
        W("Card", "cardBadge", 624, 420, 532, 316, title="Name badge in three layers", subtitle="Cyan, magenta and yellow each carry a code", icon="layers", accent="#DB2777"),
        W("QrCode", "qrBadge", 644, 496, 224, 224, colorMode="layers", text=""),
        W("Label", "lblBadge", 884, 500, 252, 150, wordWrap=True, textColor=MUTED, text=""),
        W("Button", "btnSaveBadge", 884, 678, 252, 38, text="Save this badge", variant="primary", accent="#DB2777", icon="download"),
    ])

    # a window of its own for a second screen or projector: it greets every guest who is scanned at the desk
    welcome = form("WelcomeScreen", "Welcome", [
        W("Avatar", "avWelcome", 330, 60, 140, 140, text="Welcome", accent="#A78BFA"),
        W("Label", "lblWelcome", 40, 224, 720, 64, text="Welcome!", fontSize=34, bold=True, alignment="center", textColor="#FFFFFF"),
        W("Label", "lblSeat", 40, 296, 720, 40, text="Please hold your ticket in front of the camera", fontSize=16, alignment="center", textColor="#DDD6FE"),
        W("Label", "lblSessions", 40, 344, 720, 60, text="", fontSize=12, alignment="center", wordWrap=True, textColor="#C4B5FD"),
    ], 800, 450, opensAs="window", background="#4C1D95")

    def row(text, y, type_, name, w=300, h=32, **props):
        return [W("Label", "lbl" + name, 44, y, 110, 32, text=text, textColor=MUTED), W(type_, name, 164, y, w, h, **props)]

    maker = form("Maker", "Code maker", [
        W("AppBar", "barMaker", 0, 0, 1180, 68, title="Code maker", subtitle="Any text or link as a QR code, in black and white or in color", icon="palette", actions=[], accent=violet),
        W("Card", "cardMaker", 24, 86, 460, 650, title="Your code", subtitle="The preview follows every change", icon="pencil", accent=violet),
        W("TextEdit", "memoText", 44, 162, 420, 110, text="https://example.com/event/2026"),
    ] + row("Kind", 288, "ComboBox", "cboMode", items=["Black and white", "Color", "Three layers"])
      + row("Shape", 330, "ComboBox", "cboShape", items=["square", "rounded", "dots"])
      + row("Code", 372, "ColorPicker", "clrCode", value="#6D28D9") + row("Fades to", 414, "ColorPicker", "clrFade", value="#DB2777")
      + row("Corners", 456, "ColorPicker", "clrEyes", value="#0F172A") + row("Background", 498, "ColorPicker", "clrBack", value="#FFFFFF")
      + row("Logo", 540, "FilePicker", "fileLogo", filter="Pictures (*.png *.jpg *.jpeg *.bmp)", placeholder="No logo") + [
        W("Button", "btnSaveCode", 44, 680, 420, 38, text="Save as picture or PDF", variant="primary", accent=violet, icon="download", toolTip="Code: C# module Maker"),
        W("QrCode", "qrPreview", 504, 86, 652, 470, text="https://example.com/event/2026"),
        W("Alert", "alertPreview", 504, 572, 652, 72, title="Black and white", text="", variant="success"),
        W("Button", "btnReadBack", 504, 660, 200, 40, text="Read a picture", variant="outline", accent=violet, icon="image"),
        W("Label", "lblReadBack", 720, 660, 436, 76, wordWrap=True, textColor=MUTED, text="Reads any QR code, black and white or color, from a picture file."),
    ])

    js = r"""
// Event Check-in: scanning, tickets and badges. The Code maker form is in the C# module Maker.
var tries = 0;

function app_start() {
    showBadge();
    cboMode.value = "Color";
}

// ---------------------------------------------------------------- the check-in desk
// A ticket holds only its code; a three-layer badge holds everything about the guest.
function scanTicket_scanned(text) { checkIn(text); }
function scanTicket_failed(message) { show("Nothing scanned", message, "warning"); }

function btnCheckIn_clicked() {
    if (txtCode.text.trim() != "") checkIn(txtCode.text.trim());
    txtCode.text = "";
}
function txtCode_entered() { btnCheckIn_clicked(); }

function checkIn(text) {
    var code = text;
    if (text.charAt(0) == "{") {
        try { code = JSON.parse(text).ticket; } catch (e) { code = ""; }
    }
    var found = db.query("SELECT * FROM Guests WHERE Ticket = ?", [code]);
    if (!found.length) { show("Not a ticket of this event", text.substring(0, 80), "danger"); return; }
    var g = found[0];
    if (g.Arrived) { show(g.Name + " is already here", "Checked in at " + g.Arrived + ". Is this ticket used twice?", "warning"); return; }
    var now = new Date();
    db.exec("UPDATE Guests SET Arrived = ? WHERE Ticket = ?", [("0" + now.getHours()).slice(-2) + ":" + ("0" + now.getMinutes()).slice(-2), code]);
    show("Welcome, " + g.Name, g.Type + ", " + g.Company + ". " + g.Seat + ". Sessions: " + g.Sessions, "success");
    greet(g);
}

// The second screen: works whether its window is open or not
function barDesk_action() { app.openWindow("WelcomeScreen"); }
function greet(g) {
    avWelcome.text = g.Name;
    lblWelcome.text = "Welcome, " + g.Name.split(" ")[0] + "!";
    lblSeat.text = g.Seat + (g.Type == "Standard" ? "" : ", " + g.Type);
    lblSessions.text = "Your sessions: " + g.Sessions;
}

function show(title, text, variant) {
    alertGuest.title = title;
    alertGuest.text = text;
    alertGuest.variant = variant;
}

// Makes a picture of the next guest's code, first a ticket, then a badge, and scans it like a camera picture
function btnTry_clicked() {
    var next = db.query("SELECT * FROM Guests WHERE Arrived IS NULL ORDER BY _id LIMIT 1");
    if (!next.length) { show("Everybody is here", "All guests are checked in.", "info"); return; }
    var kinds = [[next[0].Ticket, "blackWhite"], [badgeText(next[0]), "layers"], [next[0].Ticket, ticketColors(next[0].Type)]];
    var k = kinds[tries++ % 3], path = app.tempDir() + "/event_checkin_sample.png";
    if (qr.save(k[0], path, k[1])) scanTicket.load(path);
}

// ---------------------------------------------------------------- tickets and badges
function gridGuests_selected(row) { showBadge(); }
function gridGuests_edited() { showBadge(); }

function badgeText(g) {
    return JSON.stringify({ ticket: g.Ticket, name: g.Name, company: g.Company, type: g.Type, seat: g.Seat, sessions: g.Sessions });
}

function showBadge() {
    var g = db.current("Guests");
    if (!g || !g.Ticket) { qrBadge.text = ""; lblBadge.text = ""; return; }
    var text = badgeText(g);
    qrBadge.text = text;
    lblBadge.text = "Holds the whole guest: name, company, seat and sessions, " + text.length + " characters. The check-in desk reads it without looking anything up. Phones cannot read this kind.";
    paintTicket(g.Type);
}

// Every ticket type has its own colors
function ticketColors(type) {
    if (type == "VIP") return { colorMode: "color", codeColor: "#92400E", codeColor2: "#B45309", eyeColor: "#0F172A", backColor: "#FFFBEB", shape: "rounded" };
    if (type == "Speaker") return { colorMode: "color", codeColor: "#0F766E", codeColor2: "#1D4ED8", eyeColor: "#0F172A", backColor: "#FFFFFF", shape: "dots" };
    return { colorMode: "color", codeColor: "#6D28D9", codeColor2: "#BE185D", eyeColor: "#4C1D95", backColor: "#FFFFFF", shape: "rounded" };
}

function tabLook_changed(look) { showBadge(); }

function paintTicket(type) {
    var style = tabLook.value == "Color" ? ticketColors(type) : { colorMode: "blackWhite", shape: "square" };
    for (var name in style) if (qrTicket.get(name) != style[name]) qrTicket.set(name, style[name]);
}

function btnSaveTicket_clicked() { saveCode(qrTicket, "ticket"); }
function btnSaveBadge_clicked() { saveCode(qrBadge, "badge"); }

function saveCode(code, kind) {
    var g = db.current("Guests");
    var path = app.saveFile("PNG picture (*.png);;PDF (*.pdf)", kind + " " + g.Name + ".png");
    if (path && code.save(path)) app.setStatus("Saved " + path);
}

function barTickets_action() {
    var path = app.saveFile("PNG pictures (*.png)", "ticket.png");
    if (!path) return;
    var guests = db.query("SELECT * FROM Guests ORDER BY _id"), base = path.replace(/\.png$/i, "");
    for (var i = 0; i < guests.length; i++)
        qr.save(guests[i].Ticket, base + " " + guests[i].Ticket + ".png", tabLook.value == "Color" ? ticketColors(guests[i].Type) : "blackWhite");
    app.message(guests.length + " tickets saved as " + base + " ...");
}

function btnFindQr_clicked() {
    var text = qr.scan("Find a guest");
    if (!text) return;
    if (text.charAt(0) == "{") text = JSON.parse(text).ticket;
    if (gridGuests.find(text)) showBadge(); else app.message("No guest has the ticket " + text);
}
"""
    cs = r"""
// Code maker (C#): the preview follows the fields
void memoText_changed(string text) { Preview(); }
void cboMode_changed(string mode) { Preview(); }
void cboShape_changed(string shape) { Preview(); }
void clrCode_changed(string color) { Preview(); }
void clrFade_changed(string color) { Preview(); }
void clrEyes_changed(string color) { Preview(); }
void clrBack_changed(string color) { Preview(); }
void fileLogo_changed(string path) { Preview(); }
void Maker_load() { Preview(); }

void Preview()
{
    string mode = cboMode.Text;
    qrPreview.Set("colorMode", mode == "Color" ? "color" : mode == "Three layers" ? "layers" : "blackWhite");
    qrPreview.Set("shape", cboShape.Text);
    qrPreview.Set("codeColor", clrCode.Value);
    qrPreview.Set("codeColor2", clrFade.Value);
    qrPreview.Set("eyeColor", clrEyes.Value);
    qrPreview.Set("backColor", clrBack.Value);
    qrPreview.Set("logo", fileLogo.Text);
    qrPreview.Text = memoText.Text;
    alertPreview.Title = mode + ", " + memoText.Text.Length + " characters";
    if (mode == "Three layers")
    {
        alertPreview.Text = "Three codes on top of each other: three times the text. Only the QR scanner of these apps reads it, not a phone.";
        alertPreview.Set("variant", "warning");
    }
    else
    {
        alertPreview.Text = mode == "Color" ? "Phones read it as long as the code is much darker than the background." : "Every phone reads it.";
        alertPreview.Set("variant", "success");
    }
}

void btnSaveCode_clicked()
{
    string path = App.SaveFile("PNG picture (*.png);;PDF (*.pdf)", "qrcode.png");
    if (path != "" && qrPreview.Save(path)) App.SetStatus("Saved " + path);
}

void btnReadBack_clicked()
{
    string path = App.OpenFile("Pictures (*.png *.jpg *.jpeg *.bmp)");
    if (path == "") return;
    string text = qr.Read(path);
    lblReadBack.Text = text != "" ? text : qr.LastError();
}
"""
    write("event_checkin", "Event Check-in", [desk, tickets, maker, welcome], [module("Main", "javascript", js), module("Maker", "csharp", cs)], {
        "Guests": (["Ticket TEXT", "Name TEXT", "Company TEXT", "Type TEXT", "Seat TEXT", "Sessions TEXT", "Arrived TEXT"], guests)})


if __name__ == "__main__":
    stock_manager()
    invoice_studio()
    project_tracker()
    if len(sys.argv) > 1:   # the builder writes the password hashes of the demo accounts
        time_clock(sys.argv[1])
    else:
        print("time_clock.sgab not rebuilt: pass the path of SuperGUIAppBuilder")
    event_checkin()

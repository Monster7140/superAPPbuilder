#!/usr/bin/env python3
"""Generates examples/sales_manager.sgab: a complete demo app built on examples/sales_data.xlsx.

The database (examples/sales_manager.db) is created by the builder itself:
    SuperGUIAppBuilder --import-excel examples/sales_data.xlsx examples/sales_manager.db
"""
import json, os, itertools

_ids = itertools.count(1)

def W(type_, name, x, y, w, h, **props):
    return {"id": "w%04d" % next(_ids), "type": type_, "name": name, "x": x, "y": y, "w": w, "h": h, "props": props}

dashboard = {
    "name": "Dashboard", "title": "Dashboard", "width": 1180, "height": 760, "background": "#F4F6FA",
    "widgets": [
        W("Panel", "pnlHeader", 0, 0, 1180, 64, background="#1F3A5F", frame="none"),
        W("Label", "lblTitle", 24, 12, 420, 40, text="Sales Manager", fontSize=18, bold=True, textColor="#FFFFFF"),
        W("ExcelImport", "btnImport", 680, 16, 150, 32, text="Import Excel...", mode="replace"),
        W("ExcelExport", "btnExport", 840, 16, 150, 32, text="Export to Excel..."),
        W("ReportButton", "btnReport", 1000, 16, 160, 32, text="Analysis Report", title="Sales analysis report"),

        W("KpiCard", "kpiRevenue", 24, 84, 260, 92, title="Revenue", bindQuery="SELECT SUM(Amount) FROM Sales", prefix="$ ", decimals=0, accent="#2E86DE"),
        W("KpiCard", "kpiOrders", 304, 84, 260, 92, title="Orders", bindQuery="SELECT COUNT(*) FROM Sales", accent="#27AE60"),
        W("KpiCard", "kpiAverage", 584, 84, 260, 92, title="Average order", bindQuery="SELECT AVG(Amount) FROM Sales", prefix="$ ", decimals=2, accent="#8E44AD"),
        W("KpiCard", "kpiMissing", 864, 84, 292, 92, title="Orders without sales rep", bindQuery="SELECT COUNT(*) FROM Sales WHERE Sales_Rep IS NULL OR Sales_Rep = ''", accent="#E67E22"),

        W("Label", "lblRegion", 24, 196, 60, 28, text="Region"),
        W("ComboBox", "cboRegion", 84, 196, 130, 28, items=["(All)"]),
        W("SearchBox", "txtSearch", 226, 196, 170, 28, placeholder="Search product, rep...", targetGrid="gridSales"),
        W("Button", "btnTopProducts", 408, 196, 180, 28, text="Top 5 products", variant="secondary", icon="trophy", toolTip="Lists the 5 best-selling products and charts them. Code: Python module TopProducts"),
        W("Button", "btnCheckData", 596, 196, 180, 28, text="Check && fix data", variant="secondary", icon="shield-check", toolTip="Finds missing sales reps, inconsistent region names and invalid amounts, and offers to fix them. Code: VBA module DataQuality"),
        W("Button", "btnTargets", 784, 196, 190, 28, text="Revenue vs target", variant="secondary", icon="target", toolTip="Compares each region's revenue with its yearly target. Code: C# module Targets"),
        W("Button", "btnInsights", 982, 196, 174, 28, text="Insights && tips", variant="secondary", icon="lightbulb", toolTip="Shows automatic findings and recommendations about the data. Code: C++ module Insights"),

        W("DataGrid", "gridSales", 24, 236, 660, 330, bindTable="Sales", editable=True, alternatingRows=True, sortable=True),
        W("Chart", "chartRegion", 700, 236, 456, 330, chartType="bar", title="Revenue by region",
          bindQuery="SELECT Region, SUM(Amount) FROM Sales GROUP BY Region ORDER BY 2 DESC"),
        W("Chart", "chartCategory", 24, 580, 330, 164, chartType="pie", title="Revenue by category",
          bindQuery="SELECT Category, SUM(Amount) FROM Sales GROUP BY Category"),
        W("Console", "console1", 370, 580, 786, 164),
    ],
}

editor = {
    "name": "Editor", "title": "Record editor", "width": 1180, "height": 760, "background": "",
    "widgets": [
        W("Label", "lblEditorTitle", 24, 16, 600, 32, text="Edit orders - every field is bound to the selected row", fontSize=13, bold=True),
        W("RecordNavigator", "navSales", 24, 56, 440, 34, bindTable="Sales", showEditButtons=True),
        W("GroupBox", "grpOrder", 24, 100, 440, 380, title="Order"),
        W("Label", "lblProduct", 40, 132, 110, 26, text="Product"),
        W("LineEdit", "txtProduct", 160, 132, 280, 26, bindTable="Sales", bindColumn="Product"),
        W("Label", "lblRegion2", 40, 168, 110, 26, text="Region"),
        W("LineEdit", "txtRegion", 160, 168, 280, 26, bindTable="Sales", bindColumn="Region"),
        W("Label", "lblDate", 40, 204, 110, 26, text="Date"),
        W("DateEdit", "dtDate", 160, 204, 160, 26, bindTable="Sales", bindColumn="Date"),
        W("Label", "lblQty", 40, 240, 110, 26, text="Quantity"),
        W("SpinBox", "spnQuantity", 160, 240, 120, 26, bindTable="Sales", bindColumn="Quantity", maximum=100000),
        W("Label", "lblPrice", 40, 276, 110, 26, text="Unit price"),
        W("DoubleSpinBox", "spnPrice", 160, 276, 120, 26, bindTable="Sales", bindColumn="Unit_Price", decimals=2),
        W("Label", "lblAmount", 40, 312, 110, 26, text="Amount"),
        W("DoubleSpinBox", "spnAmount", 160, 312, 120, 26, bindTable="Sales", bindColumn="Amount", decimals=2),
        W("Label", "lblRep", 40, 348, 110, 26, text="Sales rep"),
        W("LineEdit", "txtRep", 160, 348, 280, 26, bindTable="Sales", bindColumn="Sales_Rep", placeholder="(missing)"),
        W("Button", "btnRecalc", 160, 396, 280, 32, text="Recalculate amount", toolTip="Amount = Quantity x Unit price for this record. Code: Java module Editor"),
        W("Label", "lblEditStatus", 40, 440, 400, 26, text="", textColor="#555555"),
        W("DataGrid", "gridEditor", 484, 56, 672, 680, bindTable="Sales", editable=True),
    ],
}

reports = {
    "name": "Reports", "title": "Reports", "width": 1180, "height": 760, "background": "",
    "widgets": [
        W("Button", "btnBuildReport", 24, 16, 200, 32, text="Build report", toolTip="Builds the report with KPIs, charts, tables and analysis. Code: JavaScript module Main"),
        W("Button", "btnSavePdf", 236, 16, 140, 32, text="Save as PDF..."),
        W("Button", "btnExportSummary", 388, 16, 200, 32, text="Export summary workbook"),
        W("Button", "btnStatistics", 600, 16, 200, 32, text="Statistics", variant="secondary", icon="activity", toolTip="Spread, typical range, trend and correlation of the orders. Code: R module Statistics"),
        W("ListBox", "lstInsights", 24, 60, 360, 680),
        W("ReportView", "reportView1", 400, 60, 756, 680),
    ],
}

js = r'''// Main module (JavaScript). Widgets are available by name; app, db, excel, analysis, report are built in.

function Dashboard_load() {
    fillRegions();
    if (!db.hasTable("RegionSummary")) buildSummarySheet();
    print("Welcome! " + db.count("Sales") + " orders loaded from Excel into SQLite.");
}

// A custom sheet designed from the imported data (also possible in Data > Design custom sheet...).
// It is stored in the database and rebuilt automatically when the data changes.
function buildSummarySheet() {
    db.buildSheet({
        name: "RegionSummary", from: "Sales",
        joins: [{ table: "Targets", on: "Region = Region" }],
        columns: [
            { expr: "[Sales.Region]" },
            { title: "Orders", expr: "=COUNT()" },
            { title: "Revenue", expr: "=ROUND(SUM([Amount]), 0)" },
            { title: "Target", expr: "=MAX([Q1] + [Q2] + [Q3] + [Q4])" },
            { title: "Status", expr: "=\"-\"" }
        ],
        sort: "Revenue desc"
    });
}
function fillRegions() {
    var items = ["(All)"];
    var rows = db.query("SELECT DISTINCT Region FROM Sales WHERE Region IS NOT NULL ORDER BY Region");
    for (var i = 0; i < rows.length; i++) items.push(rows[i].Region);
    cboRegion.setItems(items);
}

// Filter the grid and the category chart by region
function cboRegion_changed(value) {
    var where = (value === "(All)" || value === "") ? "" : "Region = '" + value.replace(/'/g, "''") + "'";
    gridSales.setFilter(where);
    chartCategory.setQuery("SELECT Category, SUM(Amount) FROM Sales" + (where ? " WHERE " + where : "") + " GROUP BY Category");
    app.setStatus(value === "(All)" ? "All regions" : "Region: " + value + " (" + db.count("Sales", where) + " orders)");
}

function gridSales_selected(row) {
    if (row) app.setStatus("Order " + row.Order_ID + ": " + row.Product + " x " + row.Quantity + " = " + row.Amount);
}

function btnImport_imported(tables) {
    fillRegions();
    print("Imported: " + tables);
}

function btnBuildReport_clicked() {
    report.clear();
    report.title("Sales performance");
    report.kpi("Revenue", "$ " + Math.round(db.scalar("SELECT SUM(Amount) FROM Sales")).toLocaleString());
    report.kpi("Orders", db.count("Sales"));
    report.kpi("Regions", db.scalar("SELECT COUNT(DISTINCT Region) FROM Sales"));
    report.chart("SELECT Region, SUM(Amount) FROM Sales GROUP BY Region ORDER BY 2 DESC", "bar", "Revenue by region");
    report.chart("SELECT substr(Date, 1, 7) AS Month, SUM(Amount) FROM Sales GROUP BY Month ORDER BY Month", "line", "Revenue by month");
    report.table("SELECT Product, COUNT(*) AS Orders, ROUND(SUM(Amount), 2) AS Revenue FROM Sales GROUP BY Product ORDER BY Revenue DESC", "Products");
    report.analysis("Sales");
    report.showIn("reportView1");
    print("Report built.");
}

function btnSavePdf_clicked() {
    var path = app.saveFile("PDF (*.pdf)", "sales_report.pdf");
    if (path) {
        if (report.toHtml() === "") btnBuildReport_clicked();
        report.savePdf(path);
        app.message("Saved " + path);
    }
}

function btnExportSummary_clicked() {
    var path = app.saveFile("Excel (*.xlsx)", "sales_summary.xlsx");
    if (!path) return;
    excel.writeSheets(path, {
        "By region": db.table("SELECT Region, COUNT(*) AS Orders, SUM(Amount) AS Revenue FROM Sales GROUP BY Region"),
        "By product": db.table("SELECT Product, SUM(Quantity) AS Units, SUM(Amount) AS Revenue FROM Sales GROUP BY Product"),
        "Missing rep": db.table("SELECT * FROM Sales WHERE Sales_Rep IS NULL OR Sales_Rep = ''")
    });
    app.message("Summary workbook saved:\n" + path);
}
'''

py = r'''# Python module: runs in the local Python 3 interpreter (no internet needed).
from collections import defaultdict

def btnTopProducts_clicked():
    totals = defaultdict(float)
    for row in db.query('SELECT Product, Amount FROM Sales'):
        totals[row['Product']] += row['Amount'] or 0
    top = sorted(totals.items(), key=lambda kv: kv[1], reverse=True)[:5]
    console1.clear()
    console1.append('Top 5 products by revenue (computed in Python):')
    for i, (product, amount) in enumerate(top, 1):
        console1.append('  %d. %-12s %12.2f' % (i, product, amount))
    chartRegion.setData([[p, a] for p, a in top])
    chartRegion.title = 'Top products (Python)'
'''

vba = r'''' VBA module: data quality checks with familiar Excel VBA syntax.

Sub btnCheckData_Click()
    Dim missing As Long, badRegions As Long, invalid As Long, total As Long
    Dim r
    total = db.Count("Sales")
    missing = db.Count("Sales", "Sales_Rep IS NULL OR Sales_Rep = ''")
    badRegions = db.Scalar("SELECT COUNT(*) FROM Sales WHERE Region <> UPPER(SUBSTR(TRIM(Region), 1, 1)) || LOWER(SUBSTR(TRIM(Region), 2))")
    invalid = 0
    For Each r In db.Query("SELECT Amount, Quantity FROM Sales")
        If r("Amount") < 0 Or r("Quantity") <= 0 Then invalid = invalid + 1
    Next r
    console1.Clear
    console1.Append "Data check of " & total & " orders (VBA):"
    console1.Append "  missing sales rep: " & missing & " (" & Format(missing / total * 100, "0.0") & "%)"
    console1.Append "  inconsistent region names: " & badRegions
    console1.Append "  invalid amount/quantity: " & invalid
    If missing + badRegions = 0 Then
        MsgBox "No problems found.", vbInformation
        Exit Sub
    End If
    If app.Confirm("Fix " & missing & " missing sales reps and " & badRegions & " region names?") Then
        db.Begin
        db.Exec "UPDATE Sales SET Sales_Rep = 'Unassigned' WHERE Sales_Rep IS NULL OR Sales_Rep = ''"
        db.Exec "UPDATE Sales SET Region = UPPER(SUBSTR(TRIM(Region), 1, 1)) || LOWER(SUBSTR(TRIM(Region), 2))"
        db.Commit
        fillRegions
        console1.Append "  fixed. Regions now: " & Join(cboRegion.Items, ", ")
    End If
End Sub
'''

r_code = r'''# R module: statistics of the orders. R code runs inside the app, R does not have to be installed.

btnStatistics_clicked <- function() {
    sales <- as.data.frame(db$query("SELECT Region, Quantity, Amount, substr(Date, 1, 7) AS Month FROM Sales WHERE Amount IS NOT NULL ORDER BY Date"))
    amount <- sales$Amount

    # the typical order, and the orders far above it
    q <- quantile(amount)
    limit <- q[["75%"]] + 1.5 * IQR(amount)
    large <- sales[amount > limit, ]

    # one row per region: orders, average, spread
    count <- tapply(amount, sales$Region, length)
    average <- tapply(amount, sales$Region, mean)
    spread <- tapply(amount, sales$Region, sd)
    rows <- list(list("Region", "Orders", "Average", "Std. deviation"))
    for (region in names(sort(average, decreasing = TRUE)))
        rows[[length(rows) + 1]] <- list(region, count[[region]], round(average[[region]], 2), round(spread[[region]], 2))

    # revenue per month and its trend line
    months <- aggregate(Amount ~ Month, data = sales, FUN = sum)
    slope <- trend(months$Amount)

    report$clear()
    report$title("Statistics of the orders")
    report$kpi("Average order", money(mean(amount)))
    report$kpi("Median order", money(median(amount)))
    report$kpi("Unusually large orders", nrow(large))
    report$heading("Regions")
    report$table(rows)
    report$heading("Revenue per month")
    report$chart(lapply(seq_len(nrow(months)), function(i) list(months$Month[i], months$Amount[i])), "line", "Revenue by month")
    report$text(paste0("Half of the orders are between ", money(q[["25%"]]), " and ", money(q[["75%"]]), "."))
    report$text(paste0("Revenue ", if (slope >= 0) "grows" else "falls", " by about ", money(abs(slope)), " per month."))
    report$text(sprintf("Correlation of quantity and amount: %.2f.", cor(sales$Quantity, amount)))
    report$showIn("reportView1")
    app$setStatus(sprintf("Statistics of %d orders", nrow(sales)))
}

# the slope of the straight line through the values (least squares)
trend <- function(y) {
    x <- seq_along(y)
    if (length(y) < 2) return(0)
    sum((x - mean(x)) * (y - mean(y))) / sum((x - mean(x))^2)
}

money <- function(value) paste("$", format(round(value, 2), nsmall = 2, big.mark = ","))
'''

cs = r'''// C# module: compares revenue per region with the Targets sheet.
using System;
using System.Collections.Generic;

public class TargetsModule
{
    public void btnTargets_Click(object sender, EventArgs e)
    {
        console1.Clear();
        console1.Append("Revenue vs yearly target per region (C#):");
        foreach (var t in db.Query("SELECT Region, Q1 + Q2 + Q3 + Q4 AS Target FROM Targets ORDER BY Region"))
        {
            string region = t["Region"];
            double target = t["Target"];
            double actual = (double)db.Scalar("SELECT IFNULL(SUM(Amount), 0) FROM Sales WHERE Region = ?", new List<object> { region });
            double pct = target > 0 ? actual / target * 100 : 0;
            string flag = pct >= 100 ? "OK" : "BELOW";
            console1.Append(string.Format("  {0,-6} actual {1:N0} / target {2:N0} = {3:N1}% {4}", region, actual, target, pct, flag));
        }
    }
}
'''

java = r'''// Java module: recalculates the amount of the current record on the Editor form.
public class EditorModule {
    public static void btnRecalc_clicked() {
        double qty = spnQuantity.getValue();
        double price = spnPrice.getValue();
        double amount = Math.round(qty * price * 100) / 100.0;
        spnAmount.setValue(amount);
        lblEditStatus.setText(String.format("Amount set to %.2f (%d x %.2f)", amount, (int) qty, price));
        System.out.println("Recalculated " + txtProduct.getText() + ": " + amount);
    }

    public static void navSales_moved(int row) {
        lblEditStatus.setText("Record " + (row + 1) + " of " + db.count("Sales"));
    }
}
'''

cpp = r'''// C++ module: fills the insights list from the analysis engine.
#include <iostream>
#include <vector>
#include <string>
using namespace std;

void btnInsights_clicked() {
    app.showForm("Reports");
    lstInsights->clear();
    auto insights = analysis.insights("Sales");
    for (auto s : insights) lstInsights->addItem(s);
    auto recs = analysis.recommendations("Sales");
    for (auto r : recs) lstInsights->addItem(r);
    cout << "Insights: " << insights.size() << ", recommendations: " << recs.size() << endl;
}
'''

macros = r'''' VBA macros working on sheets like in Excel.
' Worksheets("name") is a tab of a Spreadsheet widget or a table (imported or custom sheet).
Sub MarkTargets()
    Dim ws, r, lastRow, ok
    Set ws = Worksheets("RegionSummary")
    lastRow = ws.Cells(ws.Rows.Count, 1).End(xlUp).Row
    ok = 0
    For r = 2 To lastRow
        If ws.Cells(r, 4).Value = "" Then
            ws.Cells(r, 5) = "no target"
        ElseIf ws.Cells(r, 3).Value >= ws.Cells(r, 4).Value Then
            ws.Cells(r, 5) = "OK"
            ok = ok + 1
        Else
            ws.Cells(r, 5) = "BELOW " & Format(ws.Cells(r, 3).Value / ws.Cells(r, 4).Value * 100, "0") & "%"
        End If
    Next r
    app.SetStatus ok & " of " & (lastRow - 1) & " regions reached their target"
End Sub
'''

sheets = {
    "name": "Sheets", "title": "Sheets and macros", "width": 1180, "height": 760, "background": "",
    "widgets": [
        W("Label", "lblSheetsTitle", 24, 12, 700, 28, text="The source workbook shown directly, a custom sheet built from it, and a VBA macro", fontSize=12, bold=True),
        W("Spreadsheet", "ssWorkbook", 24, 48, 560, 330, filePath="sales_data.xlsx", editable=True,
          toolTip="sales_data.xlsx as it is: every tab, merged cells, editable"),
        W("Label", "lblSummary", 600, 48, 556, 24, text="Custom sheet RegionSummary (Sales joined with Targets, built with formulas)", bold=True),
        W("Spreadsheet", "ssSummary", 600, 76, 556, 196, bindTable="RegionSummary", editable=False),
        W("Button", "btnMarkTargets", 600, 284, 200, 32, text="Mark targets (macro)", action="runMacro", actionArg="MarkTargets",
          toolTip="Runs the VBA macro MarkTargets: loops over the custom sheet with Cells()/Range() and writes the Status column"),
        W("Button", "btnRebuildSheets", 812, 284, 200, 32, text="Rebuild custom sheets", action="rebuildSheets",
          toolTip="Re-runs every custom sheet definition on the current data"),
        W("Gauge", "gaugeTarget", 1020, 270, 136, 116, title="% of target", maximum=150.0, suffix="%",
          bindQuery="SELECT ROUND(100.0 * (SELECT SUM(Amount) FROM Sales) / (SELECT SUM(Q1 + Q2 + Q3 + Q4) FROM Targets), 1)"),
        W("PivotTable", "pivotRegionCategory", 24, 392, 700, 348, bindTable="Sales", rowField="Region", columnField="Category",
          valueField="Amount", aggregate="sum", decimals=0, showTotals=True),
        W("TreeView", "treeRegions", 740, 392, 416, 348, bindTable="Sales", groupColumns="Region, Sales_Rep", valueField="Amount"),
    ],
}

insights = {
    "name": "AiInsights", "title": "AI insights", "width": 1180, "height": 760, "background": "#F4F6FA",
    "widgets": [
        W("Panel", "pnlInsightsHeader", 0, 0, 1180, 64, background="#1F3A5F", frame="none"),
        W("Label", "lblInsightsTitle", 24, 12, 600, 40, text="AI insights", fontSize=18, bold=True, textColor="#FFFFFF"),
        W("Label", "lblInsightsHint", 24, 76, 1132, 24, textColor="#5B6575",
          text="Pick an analysis of the sales data (report, red flags, critical issues, recommendations, top performers, trends) or ask in your own words. Offline, only this app's data."),
        W("AiAssistant", "aiAssistant", 24, 108, 1132, 636, title="Sales AI assistant", dataTables="Sales, Targets, RegionSummary"),
    ],
}

# ---- Team: the modern widgets (app bar, tabs, cards, card list, avatar, rating, badge, steps, chips, ring, timeline, alert)
REPS_SQL = ("SELECT COALESCE(NULLIF(Sales_Rep, ''), '(no sales rep)'), COUNT(*) || ' orders in ' || COUNT(DISTINCT LOWER(Region)) || ' regions', "
            "ROUND(SUM(Amount)) FROM Sales GROUP BY 1 ORDER BY SUM(Amount) DESC")
team = {
    "name": "Team", "title": "Sales team", "width": 1180, "height": 760, "background": "#F4F6FA",
    "widgets": [
        W("AppBar", "barTeam", 0, 0, 1180, 68, title="Sales team", subtitle="Who sells what, where - click a person to see the details",
          icon="users", actions=["|refresh-cw", "Team report|file-text"], barStyle="gradient", accent="#1E3A8A"),
        W("TabBar", "tabRegion", 24, 86, 430, 38, items=["All", "North", "South", "East", "West"], tabStyle="segmented"),
        W("Breadcrumb", "crumbTeam", 476, 93, 300, 24, items=["Sales Manager", "Team", "All regions"]),
        W("Tags", "tagsCategory", 780, 89, 376, 32, items=["Furniture", "Electronics", "Office"], selectable="multi",
          selected=["Furniture", "Electronics", "Office"], chipStyle="outline", toolTip="Categories counted in the chart and the ring"),

        W("Card", "cardPeople", 24, 140, 360, 486, title="People", subtitle="Ranked by revenue", icon="trophy", elevation=1),
        W("CardList", "listReps", 32, 216, 344, 400, bindQuery=REPS_SQL, leading="avatar", rowHeight=62, prefix="$"),

        W("Card", "cardRep", 400, 140, 380, 300, title="", subtitle="", elevation=1),
        W("Avatar", "avRep", 420, 160, 260, 52, text="Diana", subtitle="Sales rep", showName=True, status="online"),
        W("Badge", "badgeRep", 620, 172, 142, 26, text="Top performer", variant="success", alignment="right"),
        W("Label", "lblRepScore", 420, 230, 120, 22, text="Customer rating", textColor="#667185"),
        W("Rating", "rateRep", 420, 252, 170, 30, value=4.5, allowHalf=True, showValue=True, readOnly=True),
        W("ProgressRing", "ringRep", 640, 220, 120, 120, value=21.4, title="of team", showPercent=False, suffix="%", decimals=1, accent="#7C3AED", thickness=11),
        W("Label", "lblRepPipeline", 420, 300, 200, 22, text="Biggest open deal", textColor="#667185"),
        W("Steps", "stepsDeal", 412, 330, 360, 60, items=["Lead", "Offer", "Won", "Delivered"], current=2, clickable=True),
        W("Button", "btnRepOrders", 420, 396, 160, 32, text="Show orders", variant="primary", icon="list"),
        W("Button", "btnRepMail", 590, 396, 170, 32, text="Copy summary", variant="outline", icon="copy"),

        W("Chart", "chartRep", 796, 142, 360, 296, chartType="hbar", title="Revenue by category",
          bindQuery="SELECT Category, SUM(Amount) FROM Sales WHERE Sales_Rep = 'Diana' GROUP BY Category ORDER BY 2 DESC"),

        W("Card", "cardRecent", 400, 456, 380, 170, title="Latest orders", subtitle="", icon="clock", elevation=1),
        W("Timeline", "tlRecent", 420, 506, 344, 112,
          bindQuery="SELECT Product || '  $' || CAST(ROUND(Amount) AS INTEGER), Date, Region || ' - ' || Category FROM Sales WHERE Sales_Rep = 'Diana' ORDER BY Date DESC LIMIT 2"),
        W("Card", "cardTarget", 796, 456, 360, 170, title="Yearly target", subtitle="", icon="target", elevation=1),
        W("ProgressRing", "ringTeam", 990, 476, 140, 140, title="of target", showPercent=False, suffix="%", decimals=0, maximum=100.0, thickness=12,
          bindQuery="SELECT ROUND(100.0 * (SELECT SUM(Amount) FROM Sales) / (SELECT SUM(Q1 + Q2 + Q3 + Q4) FROM Targets), 1)"),
        W("Label", "lblTeamTotal", 816, 520, 170, 50, text="", fontSize=16, bold=True, textColor="#1D2433",
          bindQuery="SELECT CAST(ROUND(SUM(Amount)) AS INTEGER) FROM Sales", format="$ {0}"),
        W("Label", "lblTeamTotalHint", 816, 566, 170, 40, text="sold so far this year", textColor="#667185", wordWrap=True),

        W("Alert", "alertNoRep", 24, 642, 1132, 56, title="7 orders have no sales rep",
          text="Open the Dashboard and click 'Check & fix data' to assign them, or close this message.", variant="warning", closable=True),
        W("Accordion", "accHelp", 24, 706, 1132, 44, visible=False, items=["How it works|The list, cards and charts are normal widgets bound to SQL queries; the module Team (JavaScript) reacts to clicks."]),
    ],
}

team_js = r"""// Team module (JavaScript): the modern widgets reacting to each other.
// The list, chart, rings and timeline are bound to SQL queries; clicks change the queries.

function Team_load() {
    showRep('Diana');
}

function regionWhere(prefix) {
    var region = tabRegion.text;
    if (region == '' || region == 'All') return '';
    return prefix + "LOWER(Region) = '" + region.toLowerCase() + "'";
}

function categoryWhere(prefix) {
    var cats = tagsCategory.selected;
    if (!cats) return prefix + '1 = 0';
    var parts = String(cats).split(', ');
    for (var i = 0; i < parts.length; i++) parts[i] = "'" + parts[i].replace(/'/g, "''") + "'";
    return prefix + 'Category IN (' + parts.join(', ') + ')';
}

function tabRegion_changed(region, index) {
    crumbTeam.items = ['Sales Manager', 'Team', region == 'All' ? 'All regions' : region];
    listReps.set('bindQuery', "SELECT COALESCE(NULLIF(Sales_Rep, ''), '(no sales rep)'), COUNT(*) || ' orders in ' || COUNT(DISTINCT LOWER(Region)) || ' regions', " +
                 "ROUND(SUM(Amount)) FROM Sales" + regionWhere(' WHERE ') + " GROUP BY 1 ORDER BY SUM(Amount) DESC");
    showRep(avRep.text);
}

function tagsCategory_changed(value) {
    showRep(avRep.text);
}

function listReps_selected(title, index, row) {
    showRep(title);
}

function showRep(rep) {
    var who = rep == '(no sales rep)' ? "(Sales_Rep IS NULL OR Sales_Rep = '')" : "Sales_Rep = '" + String(rep).replace(/'/g, "''") + "'";
    var where = ' WHERE ' + who + regionWhere(' AND ') + categoryWhere(' AND ');
    var orders = db.scalar('SELECT COUNT(*) FROM Sales' + where) || 0;
    var total = db.scalar('SELECT SUM(Amount) FROM Sales' + where) || 0;
    var team = db.scalar('SELECT SUM(Amount) FROM Sales WHERE 1 = 1' + regionWhere(' AND ') + categoryWhere(' AND ')) || 0;
    avRep.text = rep;
    avRep.subtitle = orders + ' orders, $' + Math.round(total).toLocaleString();
    var stars = Math.round(total / 30000 * 2) / 2;
    if (stars < 1) stars = 1;
    if (stars > 5) stars = 5;
    rateRep.value = stars;
    ringRep.value = team > 0 ? Math.round(1000 * total / team) / 10 : 0;
    var top = total >= 120000;
    badgeRep.text = orders == 0 ? 'No orders' : top ? 'Top performer' : total >= 100000 ? 'On track' : 'Needs a push';
    badgeRep.variant = orders == 0 ? 'neutral' : top ? 'success' : total >= 100000 ? 'info' : 'warning';
    stepsDeal.value = top ? 3 : total >= 100000 ? 2 : 1;
    chartRep.set('bindQuery', 'SELECT Category, SUM(Amount) FROM Sales' + where + ' GROUP BY Category ORDER BY 2 DESC');
    chartRep.title = 'Revenue by category - ' + rep;
    tlRecent.set('bindQuery', "SELECT Product || '  $' || CAST(ROUND(Amount) AS INTEGER), Date, Region || ' - ' || Category FROM Sales" + where + ' ORDER BY Date DESC LIMIT 2');
}

function barTeam_action(action) {
    if (action == 'Team report') {
        report.clear();
        report.title('Sales team');
        report.table("SELECT COALESCE(NULLIF(Sales_Rep, ''), '(none)') AS Rep, COUNT(*) AS Orders, ROUND(SUM(Amount), 2) AS Revenue FROM Sales GROUP BY 1 ORDER BY 3 DESC", 'Revenue per person');
        report.chart("SELECT COALESCE(NULLIF(Sales_Rep, ''), '(none)'), SUM(Amount) FROM Sales GROUP BY 1 ORDER BY 2 DESC", 'bar', 'Revenue per person');
        report.show();
    } else {
        app.refresh();
        showRep(avRep.text);
    }
}

function btnRepOrders_clicked() {
    app.showForm('Editor');
    gridEditor.setFilter("Sales_Rep = '" + String(avRep.text).replace(/'/g, "''") + "'");
}

function btnRepMail_clicked() {
    app.message(avRep.text + ': ' + avRep.subtitle + '. Rating ' + rateRep.value + ' of 5, ' + ringRep.value + '% of the team revenue. ' + badgeRep.text + '.', 'Summary');
}

function alertNoRep_closed() {
    print('Alert closed');
}
"""

project = {
    "format": "sgab-project", "formatVersion": 1,
    "name": "Sales Manager", "version": "1.0", "author": "Super GUI App Builder example",
    "database": "sales_manager.db", "startForm": "Dashboard", "showFormTabs": True, "showConsole": False,
    "forms": [dashboard, team, editor, reports, sheets, insights],
    "scripts": [
        {"name": "Main", "language": "javascript", "code": js},
        {"name": "TopProducts", "language": "python", "code": py},
        {"name": "DataQuality", "language": "vba", "code": vba},
        {"name": "Targets", "language": "csharp", "code": cs},
        {"name": "Editor", "language": "java", "code": java},
        {"name": "Insights", "language": "cpp", "code": cpp},
        {"name": "Statistics", "language": "r", "code": r_code},
        {"name": "SheetMacros", "language": "vba", "code": macros},
        {"name": "Team", "language": "javascript", "code": team_js},
    ],
}

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples", "sales_manager.sgab")
with open(out, "w", encoding="utf-8") as f:
    json.dump(project, f, indent=2)
print("wrote", os.path.normpath(out))

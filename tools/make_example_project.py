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
        W("ComboBox", "cboRegion", 84, 196, 160, 28, items=["(All)"]),
        W("SearchBox", "txtSearch", 260, 196, 220, 28, placeholder="Search product, rep...", targetGrid="gridSales"),
        W("Button", "btnTopProducts", 496, 196, 160, 28, text="Top 5 products", toolTip="Lists the 5 best-selling products and charts them. Code: Python module TopProducts"),
        W("Button", "btnCheckData", 664, 196, 160, 28, text="Check && fix data", toolTip="Finds missing sales reps, inconsistent region names and invalid amounts, and offers to fix them. Code: VBA module DataQuality"),
        W("Button", "btnTargets", 832, 196, 160, 28, text="Revenue vs target", toolTip="Compares each region's revenue with its yearly target. Code: C# module Targets"),
        W("Button", "btnInsights", 1000, 196, 156, 28, text="Insights && tips", toolTip="Shows automatic findings and recommendations about the data. Code: C++ module Insights"),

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

project = {
    "format": "sgab-project", "formatVersion": 1,
    "name": "Sales Manager", "version": "1.0", "author": "Super GUI App Builder example",
    "database": "sales_manager.db", "startForm": "Dashboard", "showFormTabs": True, "showConsole": False,
    "forms": [dashboard, editor, reports, sheets, insights],
    "scripts": [
        {"name": "Main", "language": "javascript", "code": js},
        {"name": "TopProducts", "language": "python", "code": py},
        {"name": "DataQuality", "language": "vba", "code": vba},
        {"name": "Targets", "language": "csharp", "code": cs},
        {"name": "Editor", "language": "java", "code": java},
        {"name": "Insights", "language": "cpp", "code": cpp},
        {"name": "SheetMacros", "language": "vba", "code": macros},
    ],
}

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "examples", "sales_manager.sgab")
with open(out, "w", encoding="utf-8") as f:
    json.dump(project, f, indent=2)
print("wrote", os.path.normpath(out))

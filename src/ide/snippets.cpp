#include "snippets.h"
#include "transpiler.h"
#include <QStringList>

namespace Snippets {

static Snippet S(const char *title, const char *code)
{
    Snippet s;
    s.title = QString::fromUtf8(title);
    s.code = QString::fromUtf8(code);
    return s;
}

QList<Snippet> forLanguage(const QString &lang)
{
    QList<Snippet> l;
    if (lang == QLatin1String("python")) {
        l << S("Excel: import a workbook (all sheets)",
               "path = app.openFile('Excel (*.xlsx *.csv)')\n"
               "if path:\n"
               "    tables = excel.importFile(path, {'mode': 'replace'})\n"
               "    print('Imported tables:', tables)\n"
               "    app.refresh()\n")
          << S("Excel: read a sheet into Python lists",
               "rows = excel.read('C:/data/book.xlsx', 'Sheet1')   # list of rows\n"
               "header, data = rows[0], rows[1:]\n"
               "print(header, len(data), 'rows')\n")
          << S("Excel: export a query to a new workbook",
               "path = app.saveFile('Excel (*.xlsx)', 'summary.xlsx')\n"
               "if path:\n"
               "    excel.exportQuery('SELECT Region, SUM(Amount) AS Total FROM Sales GROUP BY Region', path, 'Summary')\n")
          << S("Excel: write several sheets",
               "excel.writeSheets('C:/data/out.xlsx', {\n"
               "    'Totals': db.rows('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region'),\n"
               "    'Top10': db.query('SELECT * FROM Sales ORDER BY Amount DESC LIMIT 10'),\n"
               "})\n")
          << S("Excel: write edits back to the original workbook layout",
               "for src in excel.sources():\n"
               "    print(src['file'], '->', src['table'])\n"
               "excel.exportSource('C:/data/book.xlsx', 'C:/data/book_updated.xlsx')\n")
          << S("Database: loop over rows",
               "for row in db.query('SELECT * FROM Sales WHERE Amount > ?', [1000]):\n"
               "    print(row['Product'], row['Amount'])\n")
          << S("Database: insert / update / delete",
               "new_id = db.insert('Sales', {'Product': 'Lamp', 'Amount': 25})\n"
               "db.update('Sales', {'Amount': 30}, '_id = ?', [new_id])\n"
               "db.remove('Sales', '_id = ?', [new_id])\n")
          << S("Widgets: fill a drop-down from a query",
               "cbo1.setItems([r['Region'] for r in db.query('SELECT DISTINCT Region FROM Sales ORDER BY 1')])\n")
          << S("Widgets: filter a grid by a drop-down",
               "def cbo1_changed(value):\n"
               "    grid1.setFilter('' if value in ('', '(All)') else \"Region = '%s'\" % value)\n")
          << S("Chart: show totals per category",
               "chart1.setData(db.rows('SELECT Category, SUM(Amount) FROM Sales GROUP BY Category'))\n")
          << S("Report: analysis with recommendations",
               "report.clear()\n"
               "report.title('Sales analysis')\n"
               "report.kpi('Orders', db.count('Sales'))\n"
               "report.kpi('Revenue', db.scalar('SELECT SUM(Amount) FROM Sales'))\n"
               "report.chart('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region', 'pie', 'Revenue by region')\n"
               "report.analysis('Sales')\n"
               "report.show()\n")
          << S("Statistics with the standard library",
               "import statistics\n"
               "amounts = [r['Amount'] for r in db.query('SELECT Amount FROM Sales')]\n"
               "print('mean', statistics.mean(amounts), 'stdev', statistics.pstdev(amounts))\n");
    } else if (lang == QLatin1String("vba")) {
        l << S("Excel: import a workbook (all sheets)",
               "Sub ImportWorkbook()\n"
               "    Dim path As String\n"
               "    path = app.OpenFile(\"Excel (*.xlsx *.csv)\")\n"
               "    If path <> \"\" Then\n"
               "        Dim tables\n"
               "        tables = excel.ImportFile(path)\n"
               "        MsgBox \"Imported: \" & Join(tables, \", \"), vbInformation\n"
               "        app.Refresh\n"
               "    End If\n"
               "End Sub\n")
          << S("Excel: export a query to a new workbook",
               "Sub ExportSummary()\n"
               "    Dim path As String\n"
               "    path = app.SaveFile(\"Excel (*.xlsx)\", \"summary.xlsx\")\n"
               "    If path <> \"\" Then excel.ExportQuery \"SELECT Region, SUM(Amount) AS Total FROM Sales GROUP BY Region\", path, \"Summary\"\n"
               "End Sub\n")
          << S("Excel: read cells of a sheet",
               "Sub ReadSheet()\n"
               "    Dim data, r\n"
               "    data = excel.Read(\"C:\\data\\book.xlsx\", \"Sheet1\")\n"
               "    For Each r In data\n"
               "        Debug.Print r(0), r(1)\n"
               "    Next r\n"
               "End Sub\n")
          << S("Database: loop over rows",
               "Sub ListBigOrders()\n"
               "    Dim rows, r\n"
               "    rows = db.Query(\"SELECT * FROM Sales WHERE Amount > ?\", 1000)\n"
               "    For Each r In rows\n"
               "        Debug.Print r(\"Product\"), r(\"Amount\")\n"
               "    Next r\n"
               "End Sub\n")
          << S("Database: insert / update / delete",
               "Sub EditData()\n"
               "    Dim newId\n"
               "    Set d = CreateObject(\"Scripting.Dictionary\")\n"
               "    newId = db.Exec(\"INSERT INTO Sales (Product, Amount) VALUES (?, ?)\", Array(\"Lamp\", 25))\n"
               "    db.Exec \"UPDATE Sales SET Amount = 30 WHERE Product = ?\", \"Lamp\"\n"
               "    db.Exec \"DELETE FROM Sales WHERE Product = ?\", \"Lamp\"\n"
               "End Sub\n")
          << S("Widgets: fill a drop-down from a query",
               "Sub FillRegions()\n"
               "    Dim r\n"
               "    cbo1.Clear\n"
               "    For Each r In db.Query(\"SELECT DISTINCT Region FROM Sales ORDER BY 1\")\n"
               "        cbo1.AddItem r(\"Region\")\n"
               "    Next r\n"
               "End Sub\n")
          << S("Widgets: totals with Select Case",
               "Sub ShowGrade(ByVal total As Double)\n"
               "    Select Case total\n"
               "        Case Is >= 100000: lblGrade.Caption = \"Excellent\"\n"
               "        Case 50000 To 99999: lblGrade.Caption = \"Good\"\n"
               "        Case Else: lblGrade.Caption = \"Needs attention\"\n"
               "    End Select\n"
               "End Sub\n")
          << S("Report: analysis with recommendations",
               "Sub MakeReport()\n"
               "    report.Clear\n"
               "    report.Title \"Sales analysis\"\n"
               "    report.Kpi \"Revenue\", db.Scalar(\"SELECT SUM(Amount) FROM Sales\")\n"
               "    report.Chart \"SELECT Region, SUM(Amount) FROM Sales GROUP BY Region\", \"bar\", \"Revenue by region\"\n"
               "    report.Analysis \"Sales\"\n"
               "    report.Show\n"
               "End Sub\n");
    } else if (lang == QLatin1String("csharp")) {
        l << S("Excel: import a workbook",
               "void ImportWorkbook()\n"
               "{\n"
               "    string path = app.OpenFile(\"Excel (*.xlsx *.csv)\");\n"
               "    if (!string.IsNullOrEmpty(path))\n"
               "    {\n"
               "        var tables = excel.ImportFile(path);\n"
               "        MessageBox.Show(\"Imported: \" + string.Join(\", \", tables));\n"
               "    }\n"
               "}\n")
          << S("Database: loop over rows",
               "void ListBigOrders()\n"
               "{\n"
               "    foreach (var row in db.Query(\"SELECT * FROM Sales WHERE Amount > ?\", 1000))\n"
               "        Console.WriteLine(\"{0}: {1:N2}\", row[\"Product\"], row[\"Amount\"]);\n"
               "}\n")
          << S("Totals into a Dictionary",
               "void Totals()\n"
               "{\n"
               "    var totals = new Dictionary<string, double>();\n"
               "    foreach (var r in db.Query(\"SELECT Region, Amount FROM Sales\"))\n"
               "    {\n"
               "        string key = r[\"Region\"];\n"
               "        totals[key] = (totals.ContainsKey(key) ? totals[key] : 0) + (double)r[\"Amount\"];\n"
               "    }\n"
               "    foreach (var k in totals.Keys) Console.WriteLine($\"{k}: {totals[k]:N0}\");\n"
               "}\n")
          << S("Report: analysis with recommendations",
               "void MakeReport()\n"
               "{\n"
               "    report.Clear();\n"
               "    report.Title(\"Sales analysis\");\n"
               "    report.Analysis(\"Sales\");\n"
               "    report.Show();\n"
               "}\n");
    } else if (lang == QLatin1String("java")) {
        l << S("Database: loop over rows",
               "void listBigOrders() {\n"
               "    for (Map<String, Object> row : db.query(\"SELECT * FROM Sales WHERE Amount > ?\", 1000)) {\n"
               "        System.out.printf(\"%s: %.2f%n\", row.get(\"Product\"), row.get(\"Amount\"));\n"
               "    }\n"
               "}\n")
          << S("Excel: export a table",
               "void exportSales() {\n"
               "    String path = app.saveFile(\"Excel (*.xlsx)\", \"sales.xlsx\");\n"
               "    if (path != null && !path.isEmpty()) excel.exportTable(\"Sales\", path);\n"
               "}\n")
          << S("Report: analysis",
               "void makeReport() {\n"
               "    report.clear();\n"
               "    report.analysis(\"Sales\");\n"
               "    report.show();\n"
               "}\n");
    } else if (lang == QLatin1String("cpp")) {
        l << S("Database: loop over rows",
               "void listBigOrders() {\n"
               "    for (auto row : db.query(\"SELECT * FROM Sales WHERE Amount > ?\", 1000)) {\n"
               "        std::cout << row[\"Product\"] << \": \" << row[\"Amount\"] << std::endl;\n"
               "    }\n"
               "}\n")
          << S("Vector statistics",
               "void stats() {\n"
               "    std::vector<double> v;\n"
               "    for (auto r : db.query(\"SELECT Amount FROM Sales\")) v.push_back(r[\"Amount\"]);\n"
               "    double sum = 0;\n"
               "    for (double x : v) sum += x;\n"
               "    printf(\"n=%d mean=%.2f\\n\", (int)v.size(), sum / v.size());\n"
               "}\n")
          << S("Excel: export a table",
               "void exportSales() {\n"
               "    std::string path = app.saveFile(\"Excel (*.xlsx)\", \"sales.xlsx\");\n"
               "    if (!path.empty()) excel.exportTable(\"Sales\", path);\n"
               "}\n");
    } else if (lang == QLatin1String("r")) {
        l << S("Excel: import a workbook (all sheets)",
               "import_workbook <- function() {\n"
               "    path <- app$openFile(\"Excel (*.xlsx *.csv)\")\n"
               "    if (nchar(path) == 0) return()\n"
               "    tables <- excel$importFile(path, list(mode = \"replace\"))\n"
               "    cat(\"Imported tables:\", paste(tables, collapse = \", \"), \"\\n\")\n"
               "    app$refresh()\n"
               "}\n")
          << S("Excel: read a sheet as a data frame",
               "book <- as.data.frame(excel$readObjects(\"C:/data/book.xlsx\", \"Sheet1\"))\n"
               "print(head(book))\n"
               "summary(book)\n")
          << S("Excel: export a query to a new workbook",
               "path <- app$saveFile(\"Excel (*.xlsx)\", \"summary.xlsx\")\n"
               "if (nchar(path) > 0) {\n"
               "    excel$exportQuery(\"SELECT Region, SUM(Amount) AS Total FROM Sales GROUP BY Region\", path, \"Summary\")\n"
               "}\n")
          << S("Excel: write several sheets",
               "excel$writeSheets(\"C:/data/out.xlsx\", list(\n"
               "    Totals = db$rows(\"SELECT Region, SUM(Amount) FROM Sales GROUP BY Region\"),\n"
               "    Top10 = db$query(\"SELECT * FROM Sales ORDER BY Amount DESC LIMIT 10\")\n"
               "))\n")
          << S("Database: loop over rows",
               "rows <- db$query(\"SELECT * FROM Sales WHERE Amount > ?\", 1000)\n"
               "for (row in rows) {\n"
               "    cat(row$Product, \":\", format(row$Amount, nsmall = 2), \"\\n\")\n"
               "}\n")
          << S("Database: insert / update / delete",
               "id <- db$insert(\"Sales\", list(Product = \"Lamp\", Amount = 25))\n"
               "db$update(\"Sales\", list(Amount = 30), \"_id = ?\", list(id))\n"
               "db$remove(\"Sales\", \"_id = ?\", list(id))\n")
          << S("Data frame: totals per group",
               "sales <- as.data.frame(db$query(\"SELECT Region, Amount FROM Sales\"))\n"
               "totals <- aggregate(Amount ~ Region, data = sales, FUN = sum)\n"
               "totals <- totals[order(totals$Amount, decreasing = TRUE), ]\n"
               "print(totals)\n")
          << S("Data frame: filter, new column, table in a grid",
               "sales <- as.data.frame(db$query(\"SELECT Product, Quantity, Amount FROM Sales\"))\n"
               "big <- sales[sales$Amount > mean(sales$Amount), ]\n"
               "big$Price <- round(big$Amount / big$Quantity, 2)\n"
               "grid1$setData(big)\n")
          << S("Statistics: mean, spread, quantiles, correlation",
               "x <- sapply(db$query(\"SELECT Amount FROM Sales WHERE Amount IS NOT NULL\"), function(r) r$Amount)\n"
               "cat(\"mean\", round(mean(x), 2), \"sd\", round(sd(x), 2), \"median\", median(x), \"\\n\")\n"
               "print(quantile(x))\n"
               "print(tapply(x, x > mean(x), length))\n")
          << S("Widgets: fill a drop-down from a query",
               "cbo1$setItems(sapply(db$query(\"SELECT DISTINCT Region FROM Sales ORDER BY 1\"), function(r) r$Region))\n")
          << S("Widgets: filter a grid by a drop-down",
               "cbo1_changed <- function(value) {\n"
               "    grid1$setFilter(if (value %in% c(\"\", \"(All)\")) \"\" else paste0(\"Region = '\", value, \"'\"))\n"
               "}\n")
          << S("Chart: show totals per category",
               "chart1$setData(db$rows(\"SELECT Category, SUM(Amount) FROM Sales GROUP BY Category\"))\n")
          << S("Report: analysis with recommendations",
               "make_report <- function() {\n"
               "    report$clear()\n"
               "    report$title(\"Sales analysis\")\n"
               "    report$kpi(\"Orders\", db$count(\"Sales\"))\n"
               "    report$kpi(\"Revenue\", db$scalar(\"SELECT SUM(Amount) FROM Sales\"))\n"
               "    report$chart(\"SELECT Region, SUM(Amount) FROM Sales GROUP BY Region\", \"pie\", \"Revenue by region\")\n"
               "    report$analysis(\"Sales\")\n"
               "    for (r in analysis$recommendations(\"Sales\")) print(r)\n"
               "    report$show()\n"
               "}\n");
    } else {
        l << S("Excel: import a workbook (all sheets)",
               "function importWorkbook() {\n"
               "    var path = app.openFile('Excel (*.xlsx *.csv)');\n"
               "    if (!path) return;\n"
               "    var tables = excel.importFile(path, { mode: 'replace' });\n"
               "    print('Imported tables: ' + tables.join(', '));\n"
               "    app.refresh();\n"
               "}\n")
          << S("Excel: import one sheet with a fixed header row",
               "excel.importSheet('C:/data/book.xlsx', 'Sheet1', 'MyTable', 3);   // header is on Excel row 3\n")
          << S("Excel: read a sheet as objects",
               "var rows = excel.readObjects('C:/data/book.xlsx', 'Sheet1');\n"
               "rows.forEach(function (r) { print(JSON.stringify(r)); });\n")
          << S("Excel: export a query to a new workbook",
               "var path = app.saveFile('Excel (*.xlsx)', 'summary.xlsx');\n"
               "if (path) excel.exportQuery('SELECT Region, SUM(Amount) AS Total FROM Sales GROUP BY Region', path, 'Summary');\n")
          << S("Excel: write several sheets",
               "excel.writeSheets('C:/data/out.xlsx', {\n"
               "    Totals: db.rows('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region'),\n"
               "    Top10: db.query('SELECT * FROM Sales ORDER BY Amount DESC LIMIT 10')\n"
               "});\n")
          << S("Excel: write edits back to the original workbook layout",
               "excel.sources().forEach(function (s) { print(s.file + ' / ' + s.sheet + ' -> ' + s.table); });\n"
               "excel.exportSource('C:/data/book.xlsx', 'C:/data/book_updated.xlsx');\n")
          << S("Database: loop over rows",
               "db.query('SELECT * FROM Sales WHERE Amount > ?', [1000]).forEach(function (row) {\n"
               "    print(row.Product + ': ' + row.Amount);\n"
               "});\n")
          << S("Database: insert / update / delete",
               "var id = db.insert('Sales', { Product: 'Lamp', Amount: 25 });\n"
               "db.update('Sales', { Amount: 30 }, '_id = ?', [id]);\n"
               "db.remove('Sales', '_id = ?', [id]);\n")
          << S("Widgets: fill a drop-down from a query",
               "cbo1.setItems(db.query('SELECT DISTINCT Region FROM Sales ORDER BY 1').map(function (r) { return r.Region; }));\n")
          << S("Widgets: filter a grid by a drop-down",
               "function cbo1_changed(value) {\n"
               "    grid1.setFilter(value === '' || value === '(All)' ? '' : \"Region = '\" + value + \"'\");\n"
               "}\n")
          << S("Widgets: react to the selected grid row",
               "function grid1_selected(row) {\n"
               "    lblInfo.text = 'Selected: ' + JSON.stringify(row);\n"
               "}\n")
          << S("Chart: show totals per category",
               "chart1.setData(db.rows('SELECT Category, SUM(Amount) FROM Sales GROUP BY Category'));\n")
          << S("Report: analysis with recommendations",
               "function makeReport() {\n"
               "    report.clear();\n"
               "    report.title('Sales analysis');\n"
               "    report.kpi('Orders', db.count('Sales'));\n"
               "    report.kpi('Revenue', db.scalar('SELECT SUM(Amount) FROM Sales'));\n"
               "    report.chart('SELECT Region, SUM(Amount) FROM Sales GROUP BY Region', 'pie', 'Revenue by region');\n"
               "    report.analysis('Sales');\n"
               "    analysis.recommendations('Sales').forEach(function (r) { print(r); });\n"
               "    report.show();\n"
               "}\n")
          << S("Timer: refresh every 5 seconds",
               "function timer1_timeout() {\n"
               "    app.refresh();\n"
               "}\n"
               "// timer1.start(5000);\n");
    }
    // ---- UI built by code, spreadsheets, custom sheets, macros
    if (lang == QLatin1String("python")) {
        l << S("Modern widgets: tags, tabs, card list, rating, badge, ring",
               "# tags / chips: the selected chips, comma separated\n"
               "def tags1_changed(value):\n"
               "    cats = \"', '\".join(value.split(', '))\n"
               "    grid1.setFilter('' if value == '' else \"Category IN ('%s')\" % cats)\n"
               "\n"
               "def tab1_changed(text, index):     # tab bar\n"
               "    print('tab', index, text)\n"
               "\n"
               "# card list from a query: title, subtitle, value [, icon]\n"
               "list1.set('bindQuery', \"SELECT Sales_Rep, COUNT(*) || ' orders', ROUND(SUM(Amount)) FROM Sales GROUP BY 1 ORDER BY 3 DESC\")\n"
               "\n"
               "def list1_selected(title, index, row):\n"
               "    av1.text = title                # avatar shows the initials\n"
               "    rate1.value = 4.5               # rating\n"
               "    ring1.value = 72                # progress ring\n"
               "    badge1.text = 'Top performer'\n"
               "    badge1.variant = 'success'      # primary, success, warning, danger, info, neutral, purple, pink\n"
               "    steps1.current = 2              # steps / wizard\n"
               "\n"
               "def bar1_action(text):             # app bar buttons\n"
               "    if text == 'Refresh':\n"
               "        app.refresh()\n")
          << S("UI by code: create, change, move and remove widgets",
               "b = app.createWidget('Button', 'btnNew', 20, 20, 140, 32, {'text': 'Created by code'})\n"
               "b.fontSize = 12\n"
               "b.x = 200                      # move\n"
               "k = app.createWidget('KpiCard', 'kpiRows', 20, 70, 180, 90, {'title': 'Rows', 'bindQuery': 'SELECT COUNT(*) FROM Sales'})\n"
               "app.removeWidget('btnOld')\n"
               "def btnNew_clicked():\n"
               "    print('the new button works')\n")
          << S("Spreadsheet: show Excel files (every tab) and edit cells",
               "ss = app.createWidget('Spreadsheet', 'ss1', 10, 10, 600, 320)\n"
               "ss.load(['C:/data/budget.xlsx', 'C:/data/staff.xlsx'])\n"
               "ss.selectSheet('Budget')\n"
               "print(ss.cell('B2'), ss.rowCount())\n"
               "ss.setCell(2, 4, 999)          # row 2, column D\n"
               "ss.toTable('Budget2026', 'Budget')   # sheet -> SQLite table\n"
               "ss.save('C:/data/budget_new.xlsx')\n")
          << S("Custom sheet: build a new sheet from imported data",
               "db.buildSheet({'name': 'RegionSummary', 'from': 'Sales',\n"
               "    'joins': [{'table': 'Targets', 'on': 'Region = Region'}],\n"
               "    'columns': [{'expr': '[Sales.Region]'}, {'title': 'Revenue', 'expr': '=ROUND(SUM([Amount]), 2)'},\n"
               "                {'title': 'Target', 'expr': '=MAX([Q1] + [Q2] + [Q3] + [Q4])'}],\n"
               "    'filter': '[Amount] > 0', 'sort': 'Revenue desc'})\n"
               "grid1.setTable('RegionSummary')\n");
    } else if (lang == QLatin1String("vba")) {
        l << S("Macro: fill a column on a sheet (Range / Cells / End(xlUp))",
               "Sub FillTotals()\n"
               "    Dim ws, r, lastRow\n"
               "    Set ws = Worksheets(\"Budget\")      ' a Spreadsheet tab or a table / custom sheet\n"
               "    lastRow = ws.Cells(ws.Rows.Count, 1).End(xlUp).Row\n"
               "    For r = 2 To lastRow\n"
               "        ws.Cells(r, 4) = ws.Cells(r, 2).Value + ws.Cells(r, 3).Value\n"
               "    Next r\n"
               "    ws.Range(\"A\" & (lastRow + 1)).Value = \"Total\"\n"
               "End Sub\n")
          << S("Macro: loop over a range with For Each",
               "Sub SumColumn()\n"
               "    Dim c, total\n"
               "    For Each c In ActiveSheet.Range(\"B2:B100\")\n"
               "        If c.Value <> \"\" Then total = total + c.Value\n"
               "    Next c\n"
               "    MsgBox \"Total: \" & total\n"
               "End Sub\n")
          << S("UI by code: create, change, move and remove widgets",
               "Sub btnBuild_Click()\n"
               "    Dim b\n"
               "    Set b = app.CreateWidget(\"Button\", \"btnNew\", 20, 20, 140, 32)\n"
               "    b.Text = \"Created by code\"\n"
               "    b.FontSize = 12\n"
               "    b.Left = 200\n"
               "    app.RemoveWidget \"btnOld\"\n"
               "End Sub\n"
               "Sub btnNew_Click()\n"
               "    MsgBox \"The new button works\"\n"
               "End Sub\n")
          << S("Custom sheet: rebuild after new Excel data",
               "Sub RefreshSheets()\n"
               "    db.RebuildSheets\n"
               "    app.Refresh\n"
               "End Sub\n")
          << S("Run another macro",
               "Sub RunAll()\n"
               "    Application.Run \"FillTotals\"\n"
               "End Sub\n");
    } else if (lang == QLatin1String("r")) {
        l << S("Modern widgets: tags, tabs, card list, rating, badge, ring",
               "# tags / chips: the selected chips, comma separated\n"
               "tags1_changed <- function(value) {\n"
               "    cats <- strsplit(value, \", \", fixed = TRUE)[[1]]\n"
               "    grid1$setFilter(if (value == \"\") \"\" else paste0(\"Category IN ('\", paste(cats, collapse = \"', '\"), \"')\"))\n"
               "}\n"
               "# tab bar: switch a view\n"
               "tab1_changed <- function(text, index) cat(\"tab\", index, text, \"\\n\")\n"
               "# card list from a query: title, subtitle, value [, icon]\n"
               "list1$set(\"bindQuery\", \"SELECT Sales_Rep, COUNT(*) || ' orders', ROUND(SUM(Amount)) FROM Sales GROUP BY 1 ORDER BY 3 DESC\")\n"
               "list1_selected <- function(title, index, row) {\n"
               "    av1$text <- title                # avatar shows the initials\n"
               "    rate1$value <- 4.5               # rating\n"
               "    ring1$value <- 72                # progress ring\n"
               "    badge1$text <- \"Top performer\"\n"
               "    badge1$variant <- \"success\"      # primary, success, warning, danger, info, neutral, purple, pink\n"
               "    steps1$current <- 2              # steps / wizard\n"
               "}\n"
               "# app bar buttons\n"
               "bar1_action <- function(text) if (text == \"Refresh\") app$refresh()\n")
          << S("UI by code: create, change, move and remove widgets",
               "b <- app$createWidget(\"Button\", \"btnNew\", 20, 20, 140, 32, list(text = \"Created by code\"))\n"
               "b$fontSize <- 12\n"
               "b$x <- 200                       # move\n"
               "app$createWidget(\"KpiCard\", \"kpiRows\", 20, 70, 180, 90, list(title = \"Rows\", bindQuery = \"SELECT COUNT(*) FROM Sales\"))\n"
               "app$removeWidget(\"btnOld\")\n"
               "btnNew_clicked <- function() print(\"the new button works\")\n")
          << S("Spreadsheet: show Excel files (every tab) and edit cells",
               "ss <- app$createWidget(\"Spreadsheet\", \"ss1\", 10, 10, 600, 320)\n"
               "ss$load(c(\"C:/data/budget.xlsx\", \"C:/data/staff.xlsx\"))\n"
               "ss$selectSheet(\"Budget\")\n"
               "cat(ss$cell(\"B2\"), ss$rowCount(), \"\\n\")\n"
               "ss$setCell(2, 4, 999)            # row 2, column D\n"
               "ss$toTable(\"Budget2026\", \"Budget\")\n"
               "ss$save(\"C:/data/budget_new.xlsx\")\n")
          << S("Custom sheet: build a new sheet from imported data",
               "db$buildSheet(list(name = \"RegionSummary\", from = \"Sales\",\n"
               "    joins = list(list(table = \"Targets\", on = \"Region = Region\")),\n"
               "    columns = list(list(expr = \"[Sales.Region]\"), list(title = \"Revenue\", expr = \"=ROUND(SUM([Amount]), 2)\"),\n"
               "                   list(title = \"Target\", expr = \"=MAX([Q1] + [Q2] + [Q3] + [Q4])\")),\n"
               "    filter = \"[Amount] > 0\", sort = \"Revenue desc\"))\n"
               "grid1$setTable(\"RegionSummary\")\n")
          << S("Excel object model: Range / Cells like VBA",
               "ws <- Worksheets(\"Budget\")\n"
               "last <- ws$Cells(ws$Rows$Count, 1)$End(xlUp)$Row\n"
               "for (r in 2:last) ws$Cells(r, 4)$Value <- ws$Cells(r, 2)$Value + ws$Cells(r, 3)$Value\n");
    } else if (lang == QLatin1String("javascript")) {
        l << S("Modern widgets: tags, tabs, card list, rating, badge, ring",
               "// tags / chips: the selected chips, comma separated\n"
               "function tags1_changed(value) {\n"
               "    grid1.setFilter(value == '' ? '' : \"Category IN ('\" + value.split(', ').join(\"', '\") + \"')\");\n"
               "}\n"
               "// tab bar: switch a view\n"
               "function tab1_changed(text, index) { print('tab ' + index + ': ' + text); }\n"
               "// card list from a query: title, subtitle, value [, icon]\n"
               "list1.set('bindQuery', \"SELECT Sales_Rep, COUNT(*) || ' orders', ROUND(SUM(Amount)) FROM Sales GROUP BY 1 ORDER BY 3 DESC\");\n"
               "function list1_selected(title, index, row) {\n"
               "    av1.text = title;                 // avatar shows the initials\n"
               "    rate1.value = 4.5;                // rating\n"
               "    ring1.value = 72;                 // progress ring\n"
               "    badge1.text = 'Top performer';\n"
               "    badge1.variant = 'success';       // primary, success, warning, danger, info, neutral, purple, pink\n"
               "    steps1.current = 2;               // steps / wizard\n"
               "}\n"
               "// app bar buttons and a closable alert\n"
               "function bar1_action(text) { if (text == 'Refresh') app.refresh(); }\n"
               "function alert1_closed() { print('alert closed'); }\n")
          << S("UI by code: create, change, move and remove widgets",
               "var b = app.createWidget('Button', 'btnNew', 20, 20, 140, 32, { text: 'Created by code' });\n"
               "b.fontSize = 12;\n"
               "b.x = 200;                       // move\n"
               "app.createWidget({ type: 'Gauge', name: 'gRate', x: 20, y: 70, width: 200, height: 140, title: 'Rate', bindQuery: 'SELECT 72' });\n"
               "app.removeWidget('btnOld');\n"
               "function btnNew_clicked() { print('the new button works'); }\n")
          << S("Spreadsheet: show Excel files (every tab) and edit cells",
               "var ss = app.createWidget('Spreadsheet', 'ss1', 10, 10, 600, 320);\n"
               "ss.load(['C:/data/budget.xlsx', 'C:/data/staff.xlsx']);\n"
               "ss.selectSheet('Budget');\n"
               "print(ss.cell('B2') + ' / ' + ss.rowCount());\n"
               "ss.setCell(2, 4, 999);          // row 2, column D\n"
               "ss.toTable('Budget2026', 'Budget');\n"
               "ss.save('C:/data/budget_new.xlsx');\n")
          << S("Custom sheet: build a new sheet from imported data",
               "db.buildSheet({ name: 'RegionSummary', from: 'Sales',\n"
               "  joins: [{ table: 'Targets', on: 'Region = Region' }],\n"
               "  columns: [{ expr: '[Sales.Region]' }, { title: 'Revenue', expr: '=ROUND(SUM([Amount]), 2)' },\n"
               "            { title: 'Target', expr: '=MAX([Q1] + [Q2] + [Q3] + [Q4])' }],\n"
               "  filter: '[Amount] > 0', sort: 'Revenue desc' });\n"
               "grid1.setTable('RegionSummary');\n")
          << S("Excel object model: Range / Cells like VBA",
               "var ws = Worksheets('Budget');\n"
               "var last = ws.Cells(ws.Rows.Count, 1).End(xlUp).Row;\n"
               "for (var r = 2; r <= last; r++) ws.Cells(r, 4).Value = ws.Cells(r, 2).Value + ws.Cells(r, 3).Value;\n");
    }
    // sign-in (every language)
    if (lang == QLatin1String("python"))
        l << S("Sign-in: react to who signs in",
               "def app_login(user, role):\n"
               "    app.setStatus('Welcome ' + auth.fullName)\n"
               "    if not auth.hasRole('manager'):\n"
               "        btnDelete.enabled = False\n"
               "\n"
               "def app_logout(user):\n"
               "    print(user, 'signed out')\n");
    else if (lang == QLatin1String("vba"))
        l << S("Sign-in: react to who signs in",
               "Sub App_Login(ByVal user, ByVal role)\n"
               "    App.SetStatus \"Welcome \" & Auth.FullName\n"
               "    If Not Auth.HasRole(\"manager\") Then btnDelete.Enabled = False\n"
               "End Sub\n");
    else if (lang == QLatin1String("csharp"))
        l << S("Sign-in: react to who signs in",
               "void app_login(string user, string role)\n"
               "{\n"
               "    app.SetStatus(\"Welcome \" + Auth.FullName);\n"
               "    if (!Auth.HasRole(\"manager\")) btnDelete.Enabled = false;\n"
               "}\n");
    else if (lang == QLatin1String("java"))
        l << S("Sign-in: react to who signs in",
               "void app_login(String user, String role) {\n"
               "    app.setStatus(\"Welcome \" + auth.fullName);\n"
               "    if (!auth.hasRole(\"manager\")) btnDelete.setEnabled(false);\n"
               "}\n");
    else if (lang == QLatin1String("cpp"))
        l << S("Sign-in: react to who signs in",
               "void app_login(std::string user, std::string role) {\n"
               "    app.setStatus(\"Welcome \" + auth.fullName);\n"
               "    if (!auth.hasRole(\"manager\")) btnDelete.enabled = false;\n"
               "}\n");
    else if (lang == QLatin1String("r"))
        l << S("Sign-in: react to who signs in",
               "app_login <- function(user, role) {\n"
               "    app$setStatus(paste(\"Welcome\", auth$fullName))\n"
               "    if (!auth$hasRole(\"manager\")) btnDelete$enabled <- FALSE\n"
               "}\n"
               "app_logout <- function(user) cat(user, \"signed out\\n\")\n");
    else
        l << S("Sign-in: react to who signs in",
               "function app_login(user, role) {\n"
               "    app.setStatus('Welcome ' + auth.fullName);\n"
               "    if (!auth.hasRole('manager')) btnDelete.enabled = false;\n"
               "}\n"
               "function app_logout(user) { print(user + ' signed out'); }\n")
          << S("Sign-in: a custom login form (Text Boxes + Button)",
               "function btnSignIn_clicked() {\n"
               "    // txtPassword: a Text Box with the password property on (typed text is hidden)\n"
               "    if (auth.login(txtUser.text, txtPassword.text)) txtPassword.text = '';\n"
               "    else { lblError.text = auth.lastError(); txtPassword.text = ''; }\n"
               "}\n");
    return l;
}

QString handlerStub(const QString &lang, const QString &widget, const QString &event)
{
    QString name = widget + '_' + event;
    QString arg = (event == QLatin1String("changed") || event == QLatin1String("selected") || event == QLatin1String("entered") ||
                   event == QLatin1String("imported") || event == QLatin1String("exported") || event == QLatin1String("moved") ||
                   event == QLatin1String("scanned") || event == QLatin1String("opened") || event == QLatin1String("closed"))
                      ? QStringLiteral("value") : QString();
    if (lang == QLatin1String("python"))
        return QStringLiteral("\ndef %1(%2):\n    print('%1', %3)\n").arg(name, arg.isEmpty() ? QString() : arg, arg.isEmpty() ? QStringLiteral("''") : arg);
    if (lang == QLatin1String("vba"))
        return QStringLiteral("\nSub %1(%2)\n    Debug.Print \"%1\"\nEnd Sub\n").arg(name, arg.isEmpty() ? QString() : QStringLiteral("ByVal value"));
    if (lang == QLatin1String("csharp"))
        return QStringLiteral("\nvoid %1(%2)\n{\n    Console.WriteLine(\"%1\");\n}\n").arg(name, arg.isEmpty() ? QString() : QStringLiteral("object value"));
    if (lang == QLatin1String("java"))
        return QStringLiteral("\nvoid %1(%2) {\n    System.out.println(\"%1\");\n}\n").arg(name, arg.isEmpty() ? QString() : QStringLiteral("Object value"));
    if (lang == QLatin1String("cpp"))
        return QStringLiteral("\nvoid %1(%2) {\n    std::cout << \"%1\" << std::endl;\n}\n").arg(name, arg.isEmpty() ? QString() : QStringLiteral("auto value"));
    if (lang == QLatin1String("r"))
        return QStringLiteral("\n%1 <- function(%2) {\n    print(%3)\n}\n").arg(name, arg, arg.isEmpty() ? QStringLiteral("\"%1\"").arg(name) : arg);
    return QStringLiteral("\nfunction %1(%2) {\n    print('%1' %3);\n}\n").arg(name, arg, arg.isEmpty() ? QString() : QStringLiteral("+ ': ' + value"));
}

QStringList keywords(const QString &lang)
{
    if (lang == QLatin1String("python"))
        return QStringList() << "False" << "None" << "True" << "and" << "as" << "assert" << "break" << "class" << "continue" << "def" << "del"
                             << "elif" << "else" << "except" << "finally" << "for" << "from" << "global" << "if" << "import" << "in" << "is"
                             << "lambda" << "nonlocal" << "not" << "or" << "pass" << "raise" << "return" << "try" << "while" << "with" << "yield";
    if (lang == QLatin1String("vba"))
        return QStringList() << "Sub" << "Function" << "End" << "Dim" << "As" << "If" << "Then" << "Else" << "ElseIf" << "For" << "Each" << "In"
                             << "To" << "Step" << "Next" << "Do" << "Loop" << "While" << "Wend" << "Until" << "Select" << "Case" << "With"
                             << "Set" << "Let" << "Call" << "Exit" << "And" << "Or" << "Not" << "Mod" << "True" << "False" << "Nothing"
                             << "Integer" << "Long" << "Double" << "String" << "Boolean" << "Variant" << "Object" << "Date" << "Const"
                             << "Private" << "Public" << "ByVal" << "ByRef" << "Optional" << "ReDim" << "Preserve" << "Is" << "New" << "On" << "Error" << "Resume";
    if (lang == QLatin1String("r"))
        return QStringList() << "if" << "else" << "for" << "while" << "repeat" << "function" << "break" << "next" << "return" << "in"
                             << "TRUE" << "FALSE" << "NULL" << "NA" << "NaN" << "Inf";
    QStringList common = QStringList() << "if" << "else" << "for" << "while" << "do" << "switch" << "case" << "break" << "continue" << "return"
                                       << "try" << "catch" << "finally" << "throw" << "new" << "true" << "false" << "null" << "default";
    if (lang == QLatin1String("csharp"))
        return common << "var" << "int" << "double" << "string" << "bool" << "void" << "foreach" << "in" << "class" << "public" << "private"
                      << "static" << "using" << "namespace" << "object" << "decimal" << "long" << "float" << "char" << "const" << "is" << "as";
    if (lang == QLatin1String("java"))
        return common << "int" << "double" << "String" << "boolean" << "void" << "class" << "public" << "private" << "static" << "final"
                      << "import" << "package" << "Object" << "long" << "float" << "char" << "instanceof" << "extends" << "implements";
    if (lang == QLatin1String("cpp"))
        return common << "int" << "double" << "auto" << "bool" << "void" << "const" << "std" << "string" << "vector" << "map" << "struct"
                      << "class" << "using" << "namespace" << "include" << "long" << "float" << "char" << "nullptr" << "static_cast";
    return common << "var" << "let" << "const" << "function" << "in" << "of" << "typeof" << "instanceof" << "this" << "undefined";
}

QStringList completionWords(const QString &lang)
{
    QStringList w = keywords(lang);
    w << "app.print" << "app.message" << "app.confirm" << "app.input" << "app.widget" << "app.showForm" << "app.openDialog" << "app.openWindow"
      << "app.closeForm" << "app.keepOpen" << "app.isOpen" << "app.goBack" << "app.goForward" << "app.openFile" << "app.saveFile"
      << "app.setStatus" << "app.refresh" << "app.quit" << "app.now" << "app.today"
      << "db.query" << "db.rows" << "db.table" << "db.scalar" << "db.exec" << "db.insert" << "db.update" << "db.remove" << "db.tables"
      << "db.columns" << "db.count" << "db.hasTable" << "db.createTable" << "db.dropTable" << "db.begin" << "db.commit" << "db.rollback"
      << "db.current" << "db.setCurrent"
      << "excel.sheets" << "excel.read" << "excel.readObjects" << "excel.importFile" << "excel.importSheet" << "excel.exportTable"
      << "excel.exportTables" << "excel.exportQuery" << "excel.exportSource" << "excel.write" << "excel.writeSheets" << "excel.sources"
      << "analysis.describe" << "analysis.column" << "analysis.recommendations" << "analysis.insights" << "analysis.correlation"
      << "analysis.groupBy" << "analysis.outliers" << "analysis.html"
      << "report.clear" << "report.title" << "report.heading" << "report.text" << "report.html" << "report.kpi" << "report.table"
      << "report.chart" << "report.analysis" << "report.overview" << "report.show" << "report.showIn" << "report.saveHtml" << "report.savePdf"
      << "auth.user" << "auth.role" << "auth.fullName" << "auth.signedIn" << "auth.isAdmin" << "auth.login" << "auth.logout"
      << "auth.hasRole" << "auth.canOpen" << "auth.changePassword" << "auth.addUser" << "auth.removeUser" << "auth.setPassword"
      << "auth.setRole" << "auth.setActive" << "auth.unlock" << "auth.users" << "auth.userInfo" << "auth.userCount" << "auth.history"
      << "auth.checkPassword" << "auth.lastError" << "qr.read" << "qr.readAll" << "qr.scan" << "qr.save" << "qr.lastError" << "app.currentUser" << "app.logout"
      << "text" << "value" << "checked" << "enabled" << "visible" << "items" << "setItems" << "addItem" << "clear" << "selectedRow"
      << "setQuery" << "setTable" << "setFilter" << "selectedRows" << "sortBy" << "filterColumn" << "clearFilters" << "setColumn" << "highlight" << "total" << "addRow" << "deleteSelected" << "undo" << "redo" << "exportTo" << "refresh" << "setData" << "setChartType" << "start" << "stop"
      << "title" << "subtitle" << "accent" << "variant" << "icon" << "current" << "selected" << "running" << "bindQuery" << "get" << "set";
    if (lang == QLatin1String("vba"))
        w << "MsgBox" << "InputBox" << "Debug.Print" << "Format" << "Len" << "Left" << "Right" << "Mid" << "InStr" << "Replace" << "Split"
          << "Join" << "UCase" << "LCase" << "Trim" << "CStr" << "CInt" << "CDbl" << "CDate" << "IsNumeric" << "Now" << "DateAdd" << "DateDiff";
    if (lang == QLatin1String("csharp")) w << "Console.WriteLine" << "MessageBox.Show" << "string.Format" << "string.Join" << "Math.Round" << "Convert.ToDouble";
    if (lang == QLatin1String("java")) w << "System.out.println" << "String.format" << "Integer.parseInt" << "Double.parseDouble" << "JOptionPane.showMessageDialog";
    if (lang == QLatin1String("cpp")) w << "std::cout" << "std::endl" << "std::to_string" << "std::vector" << "std::map" << "printf";
    if (lang == QLatin1String("python")) w << "print" << "len" << "range" << "sum" << "min" << "max" << "sorted" << "round";
    if (lang == QLatin1String("r")) {
        for (int i = 0; i < w.size(); ++i) if (!w.at(i)[0].isUpper()) w[i].replace(QLatin1Char('.'), QLatin1Char('$'));     // db$query
        foreach (const QString &f, Transpiler::rFunctionList()) w << f.left(f.indexOf('('));
    }
    w.removeDuplicates();
    w.sort(Qt::CaseInsensitive);
    return w;
}

} // namespace Snippets

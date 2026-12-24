#include "apicatalog.h"
#include "compat.h"
#include "scriptapi.h"
#include "transpiler.h"
#include "widgetregistry.h"

#include <QHash>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMetaProperty>
#include <QSet>


namespace ApiCatalog {

namespace {

struct Doc { const char *key; const char *returns; const char *text; };

// One line per member: "object.member" (widget members use "widget."), what it returns, what it does.
const Doc kDocs[] = {
    // app
    { "app.print", "", "Writes a line to the output panel (same as print)." },
    { "app.log", "", "Writes a line to the output panel." },
    { "app.message", "", "Shows a message box with an OK button." },
    { "app.confirm", "bool", "Asks a Yes/No question; true when the user chose Yes." },
    { "app.input", "text", "Asks the user to type a value; returns it (empty when cancelled)." },
    { "app.widget", "widget", "Returns the widget with that name (also reachable directly by its name)." },
    { "app.widgets", "list", "Names of all widgets of the app." },
    { "app.forms", "list", "Names of all forms." },
    { "app.showForm", "", "Turns to a page, or opens a form that is a window or a dialog. data goes to the form's opened event." },
    { "app.openDialog", "result", "Opens a form as a pop-up dialog and waits until it closes. Returns what app.closeForm(result) or its button gave; nothing when it was cancelled. data goes to the form's opened event." },
    { "app.openWindow", "bool", "Opens a form in a window of its own, next to the other windows. Does not wait. data goes to the form's opened event." },
    { "app.closeForm", "bool", "Closes the dialog or window whose code is running, or the one with that name. The result goes to app.openDialog and to the form's closed event." },
    { "app.keepOpen", "", "In a form's closing event, or in the click of a button that closes the form: keeps the window open, e.g. because a field is empty." },
    { "app.isOpen", "bool", "True while the page is shown, or the window or dialog is open." },
    { "app.openForms", "list", "Names of the open windows and dialogs, the newest last." },
    { "app.goBack", "bool", "Shows the page before this one, like the Back button of a web browser." },
    { "app.goForward", "bool", "Shows the page that goBack left." },
    { "app.canGoBack", "bool", "True when there is a page to go back to." },
    { "app.canGoForward", "bool", "True when there is a page to go forward to." },
    { "app.currentForm", "text", "Name of the form that is shown." },
    { "app.openFile", "path", "Shows an Open dialog; returns the chosen path or an empty string. filter e.g. 'Excel (*.xlsx *.csv)'." },
    { "app.saveFile", "path", "Shows a Save dialog; returns the chosen path or an empty string." },
    { "app.setStatus", "", "Shows a text in the status bar." },
    { "app.setTitle", "", "Changes the window title." },
    { "app.refresh", "", "Reloads every data-bound widget (grids, charts, KPIs) from the database." },
    { "app.quit", "", "Closes the app." },
    { "app.now", "date-time", "The current date and time." },
    { "app.today", "date", "Today's date." },
    { "app.appDir", "path", "Folder of the app's executable." },
    { "app.dataDir", "path", "Folder where the app keeps its data." },
    { "app.tempDir", "text", "Folder for files that are needed for a moment only." },
    { "app.name", "text", "Name of the app." },
    { "app.processEvents", "", "Lets the window repaint during a long loop." },
    { "app.createWidget", "widget", "Creates a widget at run time: type, name, x, y, width, height, {properties}, form." },
    { "app.removeWidget", "bool", "Removes a widget by name." },
    { "app.setProperty", "bool", "Sets any designer property of a widget by name." },
    { "app.getProperty", "value", "Reads any designer property of a widget by name." },
    { "app.widgetTypes", "list", "All widget types that createWidget accepts." },
    { "app.runMacro", "bool", "Runs a macro (a handler or Sub) by name." },
    { "app.properties", "list", "Property names of a widget or a widget type." },
    { "app.currentUser", "text", "Signed-in user name (empty when sign-in is off)." },
    { "app.currentRole", "text", "Role of the signed-in user." },
    { "app.isLoggedIn", "bool", "True when somebody is signed in." },
    { "app.logout", "", "Signs the user out and shows the login screen." },
    // forms
    { "form.name", "text", "Name of the form." },
    { "form.type", "text", "Form." },
    { "form.title", "text", "Title of the form: its tab, menu entry or window." },
    { "form.caption", "text", "The same as title." },
    { "form.text", "text", "The same as title." },
    { "form.visible", "bool", "True while the page is shown, or the window or dialog is open." },
    { "form.show", "result", "Shows the form the way its opensAs property says: page, window or dialog. A dialog waits and returns its result." },
    { "form.showDialog", "result", "Opens the form as a pop-up dialog, waits, and returns its result." },
    { "form.close", "bool", "Closes the window or dialog and hands over the result." },
    { "form.hide", "bool", "Closes the window or dialog without a result." },
    { "form.isOpen", "bool", "True while the page is shown, or the window or dialog is open." },
    // db
    { "db.query", "list of row objects", "Runs a SELECT and returns the rows as objects (row['Column']). Use ? for parameters." },
    { "db.rows", "list of lists", "Runs a SELECT and returns the rows as plain lists, header first (for charts and excel.write)." },
    { "db.table", "table", "Runs a SELECT and returns { columns, rows }." },
    { "db.queryColumns", "list", "Column names of the last db.query(), in the order of the SELECT." },
    { "db.scalar", "value", "Runs a query and returns the first value of the first row." },
    { "db.exec", "rows changed", "Runs INSERT / UPDATE / DELETE / CREATE statements." },
    { "db.insert", "new id", "Inserts a row from an object { Column: value }; returns the new _id." },
    { "db.update", "rows changed", "Updates rows: values object, WHERE clause, parameters." },
    { "db.remove", "rows changed", "Deletes the rows that match the WHERE clause." },
    { "db.tables", "list", "Names of all tables." },
    { "db.columns", "list", "Column names of a table." },
    { "db.count", "number", "Number of rows of a table, optionally with a WHERE clause." },
    { "db.hasTable", "bool", "True when the table exists." },
    { "db.createTable", "bool", "Creates a table from a list of column names (or name: type pairs)." },
    { "db.dropTable", "bool", "Deletes a table." },
    { "db.begin", "bool", "Starts a transaction." },
    { "db.commit", "bool", "Saves the transaction." },
    { "db.rollback", "bool", "Undoes the transaction." },
    { "db.current", "row object", "The current record of a table (what bound widgets show)." },
    { "db.setCurrent", "", "Moves the current record of a table." },
    { "db.lastError", "text", "Message of the last database error." },
    { "db.path", "path", "File of the database." },
    { "db.buildSheet", "table", "Builds a custom sheet from imported data: { name, from, joins, columns, filter, sort }." },
    { "db.previewSheet", "rows", "Previews a custom sheet definition without saving it." },
    { "db.rebuildSheet", "table", "Rebuilds one custom sheet from its sources." },
    { "db.rebuildSheets", "list", "Rebuilds all custom sheets." },
    { "db.customSheets", "list", "Definitions of all custom sheets." },
    { "db.removeSheet", "bool", "Removes a custom sheet (optionally its table)." },
    { "db.formulaSql", "text", "Translates an Excel-like formula to SQL." },
    // excel
    { "excel.sheets", "list", "Sheet names of a workbook." },
    { "excel.read", "list of rows", "Reads a sheet as a list of rows (first row = header)." },
    { "excel.readObjects", "list of objects", "Reads a sheet as objects keyed by the header row." },
    { "excel.importFile", "list of tables", "Imports every sheet of a workbook or CSV into tables. options: { mode: 'replace' | 'append' }." },
    { "excel.importSheet", "table", "Imports one sheet into a table." },
    { "excel.exportTable", "bool", "Writes a table to a new workbook." },
    { "excel.exportTables", "bool", "Writes several tables, one sheet each." },
    { "excel.exportQuery", "bool", "Writes the result of a query to a workbook." },
    { "excel.exportSource", "bool", "Writes edited data back into the layout of the original workbook." },
    { "excel.write", "bool", "Writes a list of rows to a workbook." },
    { "excel.writeSheets", "bool", "Writes several sheets: { 'Sheet name': rows, ... }, or [['Sheet name', rows], ...] for a fixed order of the sheets." },
    { "excel.sources", "list", "The workbooks the tables came from: { file, sheet, table }." },
    { "excel.lastError", "text", "Message of the last Excel error." },
    // analysis
    { "analysis.describe", "object", "Statistics of every column of a table (count, mean, min, max, ...)." },
    { "analysis.column", "object", "Statistics of one column." },
    { "analysis.recommendations", "list", "Suggestions about the data (missing values, outliers, trends)." },
    { "analysis.insights", "list", "Short findings about the data." },
    { "analysis.correlation", "number", "Correlation of two numeric columns (-1 .. 1)." },
    { "analysis.groupBy", "rows", "Groups a table by a column: count, or sum / avg / min / max of a value column." },
    { "analysis.outliers", "rows", "Rows with unusual values in a column." },
    { "analysis.html", "html", "The analysis of a table as an HTML report." },
    // report
    { "report.clear", "", "Starts a new report." },
    { "report.title", "", "Adds the report title." },
    { "report.heading", "", "Adds a heading (level 1-3)." },
    { "report.text", "", "Adds a paragraph." },
    { "report.html", "", "Adds raw HTML." },
    { "report.kpi", "", "Adds a KPI tile with a label and a value." },
    { "report.table", "", "Adds a table from rows or a SQL query." },
    { "report.chart", "", "Adds a chart from rows or a SQL query. type: bar, line, pie, area." },
    { "report.analysis", "", "Adds the automatic analysis of a table." },
    { "report.overview", "", "Adds an overview of every table." },
    { "report.show", "", "Opens the report window." },
    { "report.showIn", "", "Shows the report inside a widget (e.g. a Text Box or Panel)." },
    { "report.saveHtml", "bool", "Saves the report as HTML." },
    { "report.savePdf", "bool", "Saves the report as PDF." },
    { "report.toHtml", "html", "The report as HTML text." },
    // auth
    { "auth.user", "text", "Signed-in user name." },
    { "auth.role", "text", "Role of the signed-in user." },
    { "auth.fullName", "text", "Full name of the signed-in user." },
    { "auth.signedIn", "bool", "True when somebody is signed in." },
    { "auth.isAdmin", "bool", "True when the user is an administrator." },
    { "auth.required", "bool", "True when the app asks for sign-in." },
    { "auth.currentUser", "text", "Signed-in user name (same as auth.user)." },
    { "auth.currentRole", "text", "Role of the signed-in user (same as auth.role)." },
    { "auth.currentFullName", "text", "Full name of the signed-in user." },
    { "auth.isLoggedIn", "bool", "True when somebody is signed in." },
    { "auth.admin", "bool", "True when the user is an administrator." },
    { "auth.loginRequired", "bool", "True when the app asks for sign-in." },
    { "auth.hasRole", "bool", "True when the user has the role (or a higher one)." },
    { "auth.canOpen", "bool", "True when the user may open the form." },
    { "auth.login", "bool", "Signs in; false with auth.lastError() when the name or password is wrong." },
    { "auth.logout", "", "Signs the user out." },
    { "auth.changePassword", "bool", "Changes the password of the signed-in user." },
    { "auth.addUser", "bool", "Adds an account: user, password, role, full name." },
    { "auth.removeUser", "bool", "Deletes an account." },
    { "auth.setPassword", "bool", "Sets a user's password (administrators)." },
    { "auth.setRole", "bool", "Changes a user's role." },
    { "auth.setActive", "bool", "Enables or disables an account." },
    { "auth.unlock", "bool", "Unlocks an account after too many failed sign-ins." },
    { "auth.users", "list", "All accounts (no passwords)." },
    { "auth.userInfo", "object", "Details of one account." },
    { "auth.userCount", "number", "Number of accounts." },
    { "auth.history", "list", "Recent sign-in events." },
    { "auth.checkPassword", "text", "Empty when the password is strong enough, otherwise why not." },
    { "auth.loginWithFace", "bool", "Opens the camera and signs in the person who set up their face; false with auth.lastError()." },
    { "auth.loginWithFingerprint", "bool", "Signs in with the fingerprint reader (Windows Hello); false with auth.lastError()." },
    { "auth.setUpSignIn", "", "Shows the window where the signed-in user sets up or removes face and fingerprint sign-in." },
    { "auth.hasFace", "bool", "True when the user (empty = the signed-in one) set up face sign-in on this PC." },
    { "auth.hasFingerprint", "bool", "True when the user (empty = the signed-in one) set up fingerprint sign-in on this PC." },
    { "auth.lastError", "text", "Why the last call failed." },
    // qr
    { "qr.read", "text", "Text of the QR code in a picture file, black and white or coloured; '' when there is none." },
    { "qr.readAll", "list", "Texts of all QR codes in a picture file." },
    { "qr.scan", "text", "Opens a window that scans a QR code with the webcam or from a picture; '' when cancelled." },
    { "qr.save", "bool", "Saves a text as a QR code (.png, .jpg, .pdf): text, path, 'blackWhite' / 'color' / 'layers' or {colorMode, codeColor, codeColor2, eyeColor, backColor, shape, logo, level, size}." },
    { "qr.lastError", "text", "Why the last call failed." },
    // widgets
    { "widget.name", "text", "Name of the widget." },
    { "widget.type", "text", "Widget type, e.g. Button or DataGrid." },
    { "widget.text", "text", "Text of the widget (caption, typed text, label text)." },
    { "widget.value", "value", "Value of the widget (number boxes, sliders, check boxes, dates, KPIs)." },
    { "widget.checked", "bool", "Checked state of a check box, option or switch." },
    { "widget.enabled", "bool", "Whether the user can use the widget." },
    { "widget.visible", "bool", "Whether the widget is shown." },
    { "widget.items", "list", "Items of a drop-down, list or tab bar." },
    { "widget.currentIndex", "number", "Index of the selected item." },
    { "widget.currentText", "text", "Text of the selected item." },
    { "widget.title", "text", "Title of a chart, card or group box." },
    { "widget.html", "html", "Rich text content." },
    { "widget.x", "number", "Left position in pixels." },
    { "widget.y", "number", "Top position in pixels." },
    { "widget.width", "number", "Width in pixels." },
    { "widget.height", "number", "Height in pixels." },
    { "widget.fontSize", "number", "Font size in points." },
    { "widget.bold", "bool", "Bold text." },
    { "widget.textColor", "color", "Text color, e.g. '#D32F2F'." },
    { "widget.background", "color", "Background color." },
    { "widget.toolTip", "text", "Tip shown when the mouse rests on the widget." },
    { "widget.styleSheet", "text", "Qt style sheet of the widget." },
    { "widget.subtitle", "text", "Second line of a card or app bar." },
    { "widget.accent", "color", "Accent color of a modern widget." },
    { "widget.variant", "text", "Look of a modern widget (filled, outlined, ...)." },
    { "widget.icon", "text", "Icon name (Lucide), e.g. 'save'." },
    { "widget.current", "value", "Current step / tab / record." },
    { "widget.selected", "value", "Selected items of a chip group or list." },
    { "widget.running", "bool", "Whether a spinner is spinning." },
    { "widget.get", "value", "Reads any designer property, e.g. get('bindQuery')." },
    { "widget.set", "", "Sets any designer property, e.g. set('bindQuery', 'SELECT ...')." },
    { "widget.show", "", "Shows the widget." },
    { "widget.hide", "", "Hides the widget." },
    { "widget.addItem", "", "Adds an item to a drop-down or list." },
    { "widget.setItems", "", "Replaces all items of a drop-down or list." },
    { "widget.clear", "", "Removes all items or the text." },
    { "widget.count", "number", "Number of items or rows." },
    { "widget.append", "", "Appends a line of text." },
    { "widget.selectedRow", "row object", "The selected row of a grid as an object." },
    { "widget.selectedIndex", "number", "Index of the selected row." },
    { "widget.rows", "list", "All rows shown in a grid." },
    { "widget.setQuery", "", "Shows the result of a SQL query in a grid, chart or KPI." },
    { "widget.setTable", "", "Shows a whole table in a grid." },
    { "widget.setFilter", "", "Filters a grid with a WHERE clause; '' shows every row." },
    { "widget.refresh", "", "Reloads the widget's data." },
    { "widget.next", "", "Moves to the next record." },
    { "widget.previous", "", "Moves to the previous record." },
    { "widget.selectedRows", "list", "The selected rows of a grid as objects." },
    { "widget.sortBy", "", "Sorts a grid, e.g. 'Amount desc, Name'; '' = original order." },
    { "widget.filterColumn", "", "Filters one column: a list of values or a condition such as '> 100', 'contains north', 'top 10'; nothing = no filter." },
    { "widget.clearFilters", "", "Removes every column filter." },
    { "widget.column", "object", "Settings of a grid column: title, format, type, total, formula, hidden, width ..." },
    { "widget.setColumn", "", "Changes a grid column, e.g. setColumn('Amount', {format: '$#,##0.00', total: 'sum'})." },
    { "widget.highlight", "", "Adds a conditional format, e.g. 'Amount > 1000 : green bold' or 'Amount : bar blue'; '' removes all." },
    { "widget.total", "value", "Total of a column over the rows shown: sum, avg, count, min, max, distinct." },
    { "widget.addRow", "id", "Adds a row, e.g. addRow({Name: 'Ann'}); returns its id." },
    { "widget.deleteSelected", "number", "Deletes the selected rows (undo brings them back)." },
    { "widget.undo", "bool", "Undoes the last change made in the grid." },
    { "widget.redo", "bool", "Repeats the change that was undone." },
    { "widget.find", "bool", "Moves to the next cell that contains the text." },
    { "widget.replaceAll", "number", "Replaces a text in every cell shown; returns the number of cells." },
    { "widget.exportTo", "bool", "Saves what the grid shows as .xlsx or .csv, with titles, formats and totals." },
    { "widget.formula", "text", "Formula of a cell, e.g. formula('B3') is '=SUM(B1:B2)'." },
    { "widget.shiftFormula", "text", "The formula as it reads after copying it some rows down and columns right, e.g. shiftFormula('A1*2', 1, 0) is 'A2*2'." },
    { "widget.setFormat", "", "Format of cells, e.g. setFormat('B2:B9', '#,##0.00') or setFormat('A1:C1', {bold: true, background: '#FFF2B3'})." },
    { "widget.load", "bool", "Loads Excel / CSV files into a spreadsheet (every tab), or reads a picture in a QR Scanner." },
    { "widget.sheets", "list", "Sheet names of a spreadsheet." },
    { "widget.currentSheet", "text", "Name of the sheet that is shown." },
    { "widget.selectSheet", "", "Shows a sheet by name or index." },
    { "widget.cell", "value", "Value of a cell: (row, col) 1-based, or 'B3'." },
    { "widget.setCell", "", "Sets a cell: (row, col, value) or ('B3', value)." },
    { "widget.rowCount", "number", "Number of rows of a sheet." },
    { "widget.columnCount", "number", "Number of columns of a sheet." },
    { "widget.sheetRows", "list", "All rows of a sheet." },
    { "widget.addSheet", "", "Adds a sheet, optionally with rows." },
    { "widget.save", "bool", "Saves the spreadsheet as .xlsx, or a QR Code as .png, .jpg or .pdf." },
    { "widget.toTable", "table", "Copies a sheet into a database table." },
    { "widget.files", "list", "Files loaded into the spreadsheet." },
    { "widget.setData", "", "Sets chart data: rows like [['Label', value], ...] or db.rows(...)." },
    { "widget.setChartType", "", "bar, line, pie, area, scatter, ..." },
    { "widget.start", "", "Starts a timer (interval in ms) or the camera of a QR Scanner." },
    { "widget.stop", "", "Stops a timer or the camera of a QR Scanner." },
    { "widget.setStyle", "", "Sets a Qt style sheet." },
    { "widget.setColor", "", "Sets the text color." },
    { "widget.setBackground", "", "Sets the background color." },
    { "widget.move", "", "Moves the widget to x, y." },
    { "widget.resize", "", "Resizes the widget." },
    { "widget.focus", "", "Puts the keyboard focus on the widget." },
    { "widget.click", "", "Clicks the button from code." },
    { "widget.exists", "bool", "False after the widget was removed." },
    { "widget.remove", "", "Removes the widget." },
    { "widget.properties", "list", "Names of all properties of the widget." },
    { 0, 0, 0 }
};

const QHash<QString, const Doc *> &docIndex()
{
    static QHash<QString, const Doc *> idx;
    if (idx.isEmpty())
        for (const Doc *d = kDocs; d->key; ++d) idx.insert(QString::fromLatin1(d->key).toLower(), d);
    return idx;
}

const QMetaObject *metaOf(const QString &object)
{
    if (object == QLatin1String("app")) return &AppApi::staticMetaObject;
    if (object == QLatin1String("db")) return &DbApi::staticMetaObject;
    if (object == QLatin1String("excel")) return &ExcelApi::staticMetaObject;
    if (object == QLatin1String("analysis")) return &AnalysisApi::staticMetaObject;
    if (object == QLatin1String("report")) return &ReportApi::staticMetaObject;
    if (object == QLatin1String("auth")) return &AuthApi::staticMetaObject;
    if (object == QLatin1String("qr")) return &QrApi::staticMetaObject;
    if (object == QLatin1String("widget")) return &WidgetProxy::staticMetaObject;
    if (object == QLatin1String("form")) return &FormProxy::staticMetaObject;
    return 0;
}

bool pascalLanguage(const QString &lang) { return lang == QLatin1String("vba") || lang == QLatin1String("csharp"); }

// Raw (camelCase) members of a meta object, aliases and plain getters removed.
QList<Member> rawMembers(const QString &object, const QString &language)
{
    static QHash<QString, QList<Member> > cache;
    const bool javaStyle = language == QLatin1String("java");
    const QString key = object + QLatin1Char('/') + (javaStyle ? QStringLiteral("java") : QString());
    if (cache.contains(key)) return cache.value(key);
    QList<Member> out;
    const QMetaObject *mo = metaOf(object);
    if (!mo) return out;
    QSet<QString> props;
    for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
        QString n = QString::fromLatin1(mo->property(i).name());
        if (n.at(0).isUpper()) continue;   // PascalCase aliases
        props.insert(n.toLower());
        Member m;
        m.name = n;
        m.kind = Property;
        m.signature = n;
        out << m;
    }
    // methods: keep the longest overload; parameters missing in shorter clones are optional
    QMap<QString, int> longest;
    QHash<QString, int> fewest;
    QHash<QString, QStringList> params;
    for (int i = mo->methodOffset(); i < mo->methodCount(); ++i) {
        QMetaMethod mm = mo->method(i);
        if (mm.access() != QMetaMethod::Public || mm.methodType() != QMetaMethod::Method) continue;
        QString n = QString::fromLatin1(mm.name());
        if (n.at(0).isUpper()) continue;
        QStringList ps;
        foreach (const QByteArray &p, mm.parameterNames()) ps << QString::fromLatin1(p);
        if (!longest.contains(n) || ps.size() > longest.value(n)) { longest[n] = ps.size(); params[n] = ps; }
        if (!fewest.contains(n) || ps.size() < fewest.value(n)) fewest[n] = ps.size();
    }
    for (QMap<QString, int>::const_iterator it = longest.constBegin(); it != longest.constEnd(); ++it) {
        const QString &n = it.key();
        // getText / isChecked / setText duplicate the text / checked properties (kept for Java)
        if (!javaStyle) {
            QRegExp acc(QStringLiteral("^(get|is|set)([A-Z]\\w*)$"));
            if (acc.exactMatch(n) && props.contains(acc.cap(2).toLower())) continue;
            if (acc.exactMatch(n) && acc.cap(1) != QLatin1String("set") && object == QLatin1String("widget")) continue;
            if (object == QLatin1String("form") && (n == QLatin1String("get") || n == QLatin1String("set"))) continue;
        }
        if (props.contains(n.toLower()) && object == QLatin1String("auth")) continue;   // auth.currentUser() vs auth.user
        QStringList ps = params.value(n);
        for (int k = fewest.value(n); k < ps.size(); ++k) ps[k] += QLatin1Char('?');
        Member m;
        m.name = n;
        m.kind = Method;
        m.signature = n + QLatin1Char('(') + ps.join(QStringLiteral(", ")) + QLatin1Char(')');
        out << m;
    }
    for (int i = 0; i < out.size(); ++i) {
        const Doc *d = docIndex().value(object + QLatin1Char('.') + out.at(i).name.toLower());
        if (d) { out[i].returns = QString::fromLatin1(d->returns); out[i].doc = QString::fromLatin1(d->text); }
    }
    cache.insert(key, out);
    return out;
}

QList<Member> styledList(QList<Member> l, const QString &language)
{
    if (!pascalLanguage(language)) return l;
    for (int i = 0; i < l.size(); ++i) {
        const QString old = l.at(i).name;
        l[i].name = styled(old, language);
        l[i].signature = l[i].name + l.at(i).signature.mid(old.size());
    }
    return l;
}

// Which groups of widget members a widget type uses.
bool typeUses(const WidgetType *t, const QString &id, const QString &group)
{
    if (!t) return true;
    if (group == QLatin1String("list"))
        return t->prop(QStringLiteral("items")) || id.contains(QLatin1String("Combo")) || id.contains(QLatin1String("List"))
               || id == QLatin1String("TabBar") || id == QLatin1String("Steps") || id == QLatin1String("Chips");
    if (group == QLatin1String("grid"))
        return id.contains(QLatin1String("Grid")) || id.contains(QLatin1String("Pivot")) || id.contains(QLatin1String("Navigator"))
               || id.contains(QLatin1String("Tree")) || id == QLatin1String("CardList");
    if (group == QLatin1String("query")) return t->prop(QStringLiteral("bindQuery")) || typeUses(t, id, QStringLiteral("grid")) || id == QLatin1String("Chart");
    if (group == QLatin1String("datagrid")) return id == QLatin1String("DataGrid") || id == QLatin1String("TableManager");
    if (group == QLatin1String("cells")) return id == QLatin1String("DataGrid") || id == QLatin1String("TableManager") || id == QLatin1String("Spreadsheet");
    if (group == QLatin1String("sheet")) return id == QLatin1String("Spreadsheet");
    if (group == QLatin1String("chart")) return id == QLatin1String("Chart") || id.contains(QLatin1String("Spark"));
    if (group == QLatin1String("timer")) return id == QLatin1String("Timer") || id == QLatin1String("QrScanner");
    if (group == QLatin1String("load")) return id == QLatin1String("Spreadsheet") || id == QLatin1String("QrScanner");
    if (group == QLatin1String("save")) return id == QLatin1String("Spreadsheet") || id == QLatin1String("QrCode");
    if (group == QLatin1String("modern"))
        return t->prop(QStringLiteral("subtitle")) || t->prop(QStringLiteral("accent")) || t->prop(QStringLiteral("variant"))
               || t->prop(QStringLiteral("icon")) || t->prop(QStringLiteral("running"));
    if (group == QLatin1String("click")) return t->events.contains(QStringLiteral("clicked"));
    return true;
}

QString groupOf(const QString &member)
{
    static QHash<QString, QString> g;
    if (g.isEmpty()) {
        const char *list[] = { "items", "currentIndex", "currentText", "addItem", "setItems", "count", 0 };
        const char *grid[] = { "selectedRow", "selectedIndex", "rows", "setTable", "setFilter", "next", "previous", 0 };
        const char *query[] = { "setQuery", 0 };
        const char *sheet[] = { "sheets", "currentSheet", "selectSheet", "formula", "setFormat", "shiftFormula", "rowCount", "columnCount",
                                "sheetRows", "addSheet", "toTable", "files", 0 };
        const char *cells[] = { "cell", "setCell", 0 };
        const char *datagrid[] = { "selectedRows", "sortBy", "filterColumn", "clearFilters", "column", "setColumn", "highlight", "total", "addRow",
                                   "deleteSelected", "undo", "redo", "find", "replaceAll", "exportTo", 0 };
        const char *chart[] = { "setData", "setChartType", 0 };
        const char *timer[] = { "start", "stop", 0 };
        const char *modern[] = { "subtitle", "accent", "variant", "icon", "current", "selected", "running", 0 };
        const char *load[] = { "load", 0 };
        const char *save[] = { "save", 0 };
        const char *click[] = { "click", 0 };
        struct { const char *name; const char **m; } groups[] = { { "list", list }, { "grid", grid }, { "query", query }, { "sheet", sheet }, { "cells", cells }, { "datagrid", datagrid },
                                                                 { "chart", chart }, { "timer", timer }, { "modern", modern }, { "click", click }, { "load", load }, { "save", save } };
        for (unsigned i = 0; i < sizeof(groups) / sizeof(groups[0]); ++i)
            for (const char **m = groups[i].m; *m; ++m) g.insert(QString::fromLatin1(*m).toLower(), QString::fromLatin1(groups[i].name));
    }
    return g.value(member.toLower());
}

Member fn(const char *name, const char *sig, const char *ret, const char *doc)
{
    Member m;
    m.name = QString::fromLatin1(name);
    m.kind = Function;
    m.signature = QString::fromLatin1(sig);
    m.returns = QString::fromLatin1(ret);
    m.doc = QString::fromLatin1(doc);
    return m;
}

}   // namespace

QStringList objects()
{
    return QStringList() << "app" << "db" << "excel" << "analysis" << "report" << "auth" << "qr";
}

QString objectDoc(const QString &object)
{
    const QString o = object.toLower();
    if (o == QLatin1String("app")) return QStringLiteral("The running app: messages, dialogs, forms, widgets, status bar.");
    if (o == QLatin1String("db")) return QStringLiteral("The app's database (SQLite): queries, inserts, updates, tables.");
    if (o == QLatin1String("excel")) return QStringLiteral("Read, import and write Excel workbooks and CSV files (no Excel needed).");
    if (o == QLatin1String("analysis")) return QStringLiteral("Statistics, insights and recommendations about a table.");
    if (o == QLatin1String("report")) return QStringLiteral("Build a report with titles, KPIs, tables and charts; show, print or save it.");
    if (o == QLatin1String("auth")) return QStringLiteral("Sign-in and user accounts of the running app.");
    if (o == QLatin1String("qr")) return QStringLiteral("QR codes: read pictures, scan with the webcam, save codes in black and white or colour.");
    return QString();
}

QString styled(const QString &name, const QString &language)
{
    if (name.isEmpty() || !pascalLanguage(language)) return name;
    return name.left(1).toUpper() + name.mid(1);
}

QList<Member> members(const QString &object, const QString &language)
{
    return styledList(rawMembers(object.toLower(), language), language);
}

QList<Member> widgetMembers(const QString &widgetType, const QString &language)
{
    const WidgetType *t = widgetType.isEmpty() ? 0 : WidgetRegistry::instance().type(widgetType);
    QList<Member> out;
    foreach (const Member &m, rawMembers(QStringLiteral("widget"), language)) {
        QString name = m.name;
        if (language == QLatin1String("java")) {
            QRegExp acc(QStringLiteral("^(get|is|set)([A-Z]\\w*)$"));
            if (acc.exactMatch(name)) name = acc.cap(2).left(1).toLower() + acc.cap(2).mid(1);
        }
        QString g = groupOf(m.name);
        if (g.isEmpty()) g = groupOf(name);
        if (!g.isEmpty() && !typeUses(t, widgetType, g)) continue;
        out << m;
    }
    return styledList(out, language);
}

QList<Member> formMembers(const QString &language) { return styledList(rawMembers(QStringLiteral("form"), language), language); }

QList<Member> globals(const QString &language)
{
    QList<Member> l;
    if (language == QLatin1String("vba")) {
        l << fn("MsgBox", "MsgBox(prompt, buttons?, title?)", "button", "Shows a message box. buttons: vbInformation, vbYesNo, vbExclamation ...")
          << fn("InputBox", "InputBox(prompt, title?, default?)", "text", "Asks the user to type a value.")
          << fn("Debug.Print", "Debug.Print value", "", "Writes to the output panel.")
          << fn("Format", "Format(value, pattern)", "text", "Formats a number or date, e.g. Format(x, \"0.00\").")
          << fn("Worksheets", "Worksheets(name)", "sheet", "A table as an Excel-like worksheet: Cells, Range, Rows.")
          << fn("Range", "Range(address)", "range", "Cells of the active sheet, e.g. Range(\"A1:B10\").")
          << fn("Cells", "Cells(row, col)", "cell", "One cell of the active sheet.")
          << fn("Len", "Len(text)", "number", "Length of a text.")
          << fn("UCase", "UCase(text)", "text", "Upper case.")
          << fn("LCase", "LCase(text)", "text", "Lower case.")
          << fn("Trim", "Trim(text)", "text", "Removes spaces at both ends.")
          << fn("Join", "Join(list, separator)", "text", "Joins a list into one text.")
          << fn("Split", "Split(text, separator)", "list", "Splits a text into a list.")
          << fn("CStr", "CStr(value)", "text", "Converts to text.")
          << fn("CDbl", "CDbl(value)", "number", "Converts to a number.")
          << fn("Now", "Now()", "date", "Current date and time.");
    } else if (language == QLatin1String("python")) {
        l << fn("print", "print(*values)", "", "Writes to the output panel.")
          << fn("len", "len(x)", "number", "Number of items.")
          << fn("range", "range(start, stop?, step?)", "range", "A sequence of numbers.")
          << fn("Worksheets", "Worksheets(name)", "sheet", "A table as an Excel-like worksheet: Cells, Range, Rows.");
    } else if (language == QLatin1String("csharp")) {
        l << fn("Console.WriteLine", "Console.WriteLine(value)", "", "Writes to the output panel.")
          << fn("MessageBox.Show", "MessageBox.Show(text, title?)", "", "Shows a message box.")
          << fn("Convert.ToDouble", "Convert.ToDouble(value)", "double", "Converts to a number.")
          << fn("Convert.ToInt32", "Convert.ToInt32(value)", "int", "Converts to an integer.")
          << fn("string.Format", "string.Format(format, args)", "string", "Formats values into a text.");
    } else if (language == QLatin1String("java")) {
        l << fn("System.out.println", "System.out.println(value)", "", "Writes to the output panel.")
          << fn("JOptionPane.showMessageDialog", "JOptionPane.showMessageDialog(null, text)", "", "Shows a message box.")
          << fn("Integer.parseInt", "Integer.parseInt(text)", "int", "Converts a text to an integer.")
          << fn("Double.parseDouble", "Double.parseDouble(text)", "double", "Converts a text to a number.")
          << fn("String.format", "String.format(format, args)", "String", "Formats values into a text.");
    } else if (language == QLatin1String("cpp")) {
        l << fn("std::cout", "std::cout << value << std::endl", "", "Writes to the output panel.")
          << fn("std::to_string", "std::to_string(value)", "std::string", "Converts a number to text.")
          << fn("std::stod", "std::stod(text)", "double", "Converts a text to a number.")
          << fn("std::vector", "std::vector<T>", "", "A list.")
          << fn("std::map", "std::map<K, V>", "", "A dictionary.");
    } else if (language == QLatin1String("r")) {
        l << fn("print", "print(x)", "", "Writes a value to the output panel, as R prints it.")
          << fn("cat", "cat(..., sep?)", "", "Writes texts and numbers to the output panel, without quotes.")
          << fn("message", "message(...)", "", "Writes one line to the output panel.")
          << fn("paste", "paste(..., sep?, collapse?)", "text", "Joins values with spaces. collapse joins a vector into one text.")
          << fn("paste0", "paste0(..., collapse?)", "text", "Joins values without spaces.")
          << fn("sprintf", "sprintf(format, ...)", "text", "Puts values into a text: sprintf(\"%s: %.2f\", name, total).")
          << fn("format", "format(x, nsmall?, big.mark?)", "text", "A number or date as text: format(1234.5, nsmall = 2, big.mark = \",\"), format(Sys.Date(), \"%d/%m/%Y\").")
          << fn("formatC", "formatC(x, format?, digits?, big.mark?)", "text", "A number as text: formatC(x, format = \"f\", digits = 2, big.mark = \",\").")
          << fn("c", "c(...)", "vector", "Puts values into a vector.")
          << fn("list", "list(...)", "list", "A list, with names or without: list(name = \"Ann\", age = 30).")
          << fn("length", "length(x)", "number", "Number of items.")
          << fn("nchar", "nchar(x)", "number", "Number of characters of a text.")
          << fn("seq_len", "seq_len(n)", "vector", "1, 2, ... n (nothing when n is 0).")
          << fn("seq_along", "seq_along(x)", "vector", "The positions of x: 1, 2, ... length(x).")
          << fn("seq", "seq(from, to, by?, length.out?)", "vector", "A sequence of numbers: seq(0, 1, by = 0.25).")
          << fn("rep", "rep(x, times?, each?)", "vector", "Repeats values.")
          << fn("rev", "rev(x)", "vector", "The items from last to first.")
          << fn("sort", "sort(x, decreasing?)", "vector", "The sorted values.")
          << fn("order", "order(x, decreasing?)", "vector", "The positions that sort x: df[order(df$Amount), ].")
          << fn("unique", "unique(x)", "vector", "Every value once.")
          << fn("which", "which(x)", "vector", "The positions where a condition is TRUE.")
          << fn("which.max", "which.max(x)", "number", "The position of the largest value.")
          << fn("which.min", "which.min(x)", "number", "The position of the smallest value.")
          << fn("ifelse", "ifelse(test, yes, no)", "vector", "Chooses for every item: ifelse(x > 0, \"in\", \"out\").")
          << fn("sum", "sum(x, na.rm?)", "number", "The sum.")
          << fn("mean", "mean(x, na.rm?)", "number", "The average.")
          << fn("median", "median(x, na.rm?)", "number", "The middle value.")
          << fn("sd", "sd(x, na.rm?)", "number", "The standard deviation.")
          << fn("var", "var(x, na.rm?)", "number", "The variance.")
          << fn("min", "min(..., na.rm?)", "number", "The smallest value.")
          << fn("max", "max(..., na.rm?)", "number", "The largest value.")
          << fn("range", "range(x)", "vector", "The smallest and the largest value.")
          << fn("quantile", "quantile(x, probs?)", "vector", "Quantiles: 0%, 25%, 50%, 75% and 100%.")
          << fn("cor", "cor(x, y)", "number", "The correlation of two vectors, from -1 to 1.")
          << fn("round", "round(x, digits?)", "number", "Rounds to a number of decimals.")
          << fn("abs", "abs(x)", "number", "Without the sign.")
          << fn("sqrt", "sqrt(x)", "number", "The square root.")
          << fn("floor", "floor(x)", "number", "Rounds down.")
          << fn("ceiling", "ceiling(x)", "number", "Rounds up.")
          << fn("cumsum", "cumsum(x)", "vector", "Running totals.")
          << fn("diff", "diff(x)", "vector", "The differences between neighbours.")
          << fn("sapply", "sapply(x, fun)", "vector", "Calls a function for every item and collects the results in a vector.")
          << fn("lapply", "lapply(x, fun)", "list", "Calls a function for every item and collects the results in a list.")
          << fn("Filter", "Filter(f, x)", "list", "The items for which the function returns TRUE.")
          << fn("Reduce", "Reduce(f, x)", "value", "Combines the items one after another.")
          << fn("tapply", "tapply(x, index, fun)", "vector", "Calls a function for every group: tapply(df$Amount, df$Region, sum).")
          << fn("do.call", "do.call(fun, args)", "value", "Calls a function with a list of arguments.")
          << fn("data.frame", "data.frame(...)", "data frame", "A table: data.frame(name = c(\"a\", \"b\"), value = c(1, 2)).")
          << fn("as.data.frame", "as.data.frame(x)", "data frame", "Query rows as a data frame: as.data.frame(db$query(sql)).")
          << fn("head", "head(x, n?)", "same type", "The first items or rows (6).")
          << fn("tail", "tail(x, n?)", "same type", "The last items or rows (6).")
          << fn("nrow", "nrow(x)", "number", "Number of rows.")
          << fn("ncol", "ncol(x)", "number", "Number of columns.")
          << fn("names", "names(x)", "vector", "The names of a list, or the columns of a data frame.")
          << fn("colnames", "colnames(x)", "vector", "The columns of a data frame.")
          << fn("summary", "summary(x)", "summary", "Minimum, quartiles, mean and maximum.")
          << fn("aggregate", "aggregate(formula, data, FUN)", "data frame", "Totals per group: aggregate(Amount ~ Region, data = df, FUN = sum).")
          << fn("merge", "merge(x, y, by?)", "data frame", "Joins two data frames on a common column.")
          << fn("subset", "subset(x, condition, select?)", "data frame", "The rows that match: subset(df, Amount > 100).")
          << fn("table", "table(x)", "counts", "Counts how often every value occurs.")
          << fn("split", "split(x, f)", "list", "Splits a vector or data frame into groups.")
          << fn("rbind", "rbind(...)", "data frame", "Puts rows below each other.")
          << fn("cbind", "cbind(...)", "data frame", "Puts columns beside each other.")
          << fn("unlist", "unlist(x)", "vector", "A list as a plain vector.")
          << fn("toupper", "toupper(x)", "text", "Upper case.")
          << fn("tolower", "tolower(x)", "text", "Lower case.")
          << fn("trimws", "trimws(x)", "text", "Removes spaces at both ends.")
          << fn("substr", "substr(x, start, stop)", "text", "A part of a text, counted from 1.")
          << fn("strsplit", "strsplit(x, split, fixed?)", "list", "Splits a text: strsplit(\"a,b\", \",\")[[1]].")
          << fn("gsub", "gsub(pattern, replacement, x, fixed?)", "text", "Replaces every match.")
          << fn("sub", "sub(pattern, replacement, x, fixed?)", "text", "Replaces the first match.")
          << fn("grepl", "grepl(pattern, x, fixed?)", "TRUE / FALSE", "Does the text contain the pattern?")
          << fn("startsWith", "startsWith(x, prefix)", "TRUE / FALSE", "Does the text start with the prefix?")
          << fn("endsWith", "endsWith(x, suffix)", "TRUE / FALSE", "Does the text end with the suffix?")
          << fn("as.numeric", "as.numeric(x)", "number", "Converts to a number (NA when it is not one).")
          << fn("as.character", "as.character(x)", "text", "Converts to text.")
          << fn("as.integer", "as.integer(x)", "number", "Converts to a whole number.")
          << fn("as.Date", "as.Date(x, format?)", "date", "Converts a text to a date: as.Date(\"2026-01-31\").")
          << fn("Sys.Date", "Sys.Date()", "date", "Today.")
          << fn("Sys.time", "Sys.time()", "date and time", "Now.")
          << fn("is.null", "is.null(x)", "TRUE / FALSE", "Is there no value?")
          << fn("is.na", "is.na(x)", "TRUE / FALSE", "Is the value missing (NA)?")
          << fn("tryCatch", "tryCatch({ code }, error = function(e) ...)", "value", "Runs code and handles its errors.")
          << fn("conditionMessage", "conditionMessage(e)", "text", "The text of an error in tryCatch.")
          << fn("stop", "stop(message)", "", "Ends with an error.")
          << fn("switch", "switch(value, a = ..., b = ..., other)", "value", "Chooses by the value.")
          << fn("Worksheets", "Worksheets(name)", "sheet", "A table as an Excel-like worksheet: Cells, Range, Rows.");
        // the other functions of R that the app has
        QSet<QString> known;
        foreach (const Member &m, l) known.insert(m.name);
        foreach (const QString &f, Transpiler::rFunctionList()) {
            const int open = f.indexOf('('), close = f.indexOf(')');
            if (known.contains(f.left(open))) continue;
            QStringList args = f.mid(open + 1, close - open - 1).split(',', SGAB_SKIP_EMPTY);
            for (int i = 1; i < args.size(); ++i) if (args.at(i) != QLatin1String("...")) args[i] += '?';
            Member m;
            m.name = f.left(open);
            m.kind = Function;
            m.signature = m.name + '(' + args.join(QStringLiteral(", ")) + ')';
            m.doc = QStringLiteral("A function of R.");
            l << m;
        }
    } else {
        l << fn("print", "print(value)", "", "Writes to the output panel.")
          << fn("Worksheets", "Worksheets(name)", "sheet", "A table as an Excel-like worksheet: Cells, Range, Rows.")
          << fn("JSON.stringify", "JSON.stringify(value)", "text", "Converts a value to JSON text.")
          << fn("parseFloat", "parseFloat(text)", "number", "Converts a text to a number.")
          << fn("Math.round", "Math.round(x)", "number", "Rounds to the nearest integer.");
    }
    return l;
}

bool find(const QString &object, const QString &member, const QString &language, Member *out, const QString &widgetType)
{
    QList<Member> l;
    const QString o = object.toLower();
    if (objects().contains(o)) l = members(o, language);
    else if (o == QLatin1String("widget")) l = widgetMembers(widgetType, language);
    else if (o == QLatin1String("form")) l = formMembers(language);
    else if (o.isEmpty()) l = globals(language);
    foreach (const Member &m, l)
        if (m.name.compare(member, Qt::CaseInsensitive) == 0) { if (out) *out = m; return true; }
    // Java setters / getters: setEnabled -> enabled
    if (o == QLatin1String("widget") && language == QLatin1String("java")) {
        QRegExp acc(QStringLiteral("^(get|is|set)([A-Z]\\w*)$"));
        if (acc.exactMatch(member)) return find(object, acc.cap(2), QStringLiteral("javascript"), out, widgetType);
    }
    return false;
}

QString kindName(Kind k)
{
    switch (k) {
    case Keyword: return QStringLiteral("keyword");
    case Object: return QStringLiteral("object");
    case Method: return QStringLiteral("method");
    case Property: return QStringLiteral("property");
    case Widget: return QStringLiteral("widget");
    case Snippet: return QStringLiteral("snippet");
    case Function: return QStringLiteral("function");
    case Table: return QStringLiteral("table");
    case Form: return QStringLiteral("form");
    case Word: return QStringLiteral("text");
    }
    return QString();
}

}

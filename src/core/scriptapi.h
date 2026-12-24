#pragma once
#include <QObject>
#include <QPointer>
#include <QVariant>
#include <QWidget>

class AppRuntime;

// Script API objects. They are exposed to JavaScript (and every language translated to it)
// through QJSEngine::newQObject, and to Python through the JSON bridge (see ScriptApi::invoke).
// All parameters are QVariant so both paths can call them generically.

class AppApi : public QObject {
    Q_OBJECT
public:
    explicit AppApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE void print(const QVariant &text);
    Q_INVOKABLE void log(const QVariant &text) { print(text); }
    Q_INVOKABLE void message(const QVariant &text, const QVariant &title = QVariant());
    Q_INVOKABLE bool confirm(const QVariant &text, const QVariant &title = QVariant());
    Q_INVOKABLE QVariant input(const QVariant &prompt, const QVariant &def = QVariant(), const QVariant &title = QVariant());
    Q_INVOKABLE QObject *widget(const QVariant &name);
    Q_INVOKABLE QVariant widgets();
    Q_INVOKABLE QVariant forms();
    Q_INVOKABLE void showForm(const QVariant &name, const QVariant &data = QVariant());
    // windows, dialogs and the page history (AppRuntime has the details)
    Q_INVOKABLE QVariant openDialog(const QVariant &name, const QVariant &data = QVariant());
    Q_INVOKABLE bool openWindow(const QVariant &name, const QVariant &data = QVariant());
    Q_INVOKABLE bool closeForm(const QVariant &result = QVariant(), const QVariant &name = QVariant());
    Q_INVOKABLE void keepOpen();
    Q_INVOKABLE bool isOpen(const QVariant &name);
    Q_INVOKABLE QVariant openForms();
    Q_INVOKABLE bool goBack();
    Q_INVOKABLE bool goForward();
    Q_INVOKABLE bool canGoBack();
    Q_INVOKABLE bool canGoForward();
    Q_INVOKABLE QVariant currentForm();
    Q_INVOKABLE QVariant openFile(const QVariant &filter = QVariant(), const QVariant &title = QVariant());
    Q_INVOKABLE QVariant saveFile(const QVariant &filter = QVariant(), const QVariant &defaultName = QVariant());
    Q_INVOKABLE void setStatus(const QVariant &text);
    Q_INVOKABLE void setTitle(const QVariant &text);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void quit();
    Q_INVOKABLE QVariant now();
    Q_INVOKABLE QVariant today();
    Q_INVOKABLE QVariant appDir();
    Q_INVOKABLE QVariant dataDir();
    Q_INVOKABLE QVariant tempDir();
    Q_INVOKABLE QVariant name();
    Q_INVOKABLE void processEvents();
    // Build or change the UI from code (works in every language)
    Q_INVOKABLE QObject *createWidget(const QVariant &type, const QVariant &name = QVariant(), const QVariant &x = QVariant(),
                                      const QVariant &y = QVariant(), const QVariant &w = QVariant(), const QVariant &h = QVariant(),
                                      const QVariant &props = QVariant(), const QVariant &form = QVariant());
    Q_INVOKABLE bool removeWidget(const QVariant &name);
    Q_INVOKABLE bool setProperty(const QVariant &widget, const QVariant &property, const QVariant &value);
    Q_INVOKABLE QVariant getProperty(const QVariant &widget, const QVariant &property);
    Q_INVOKABLE QVariant widgetTypes();
    Q_INVOKABLE bool runMacro(const QVariant &name);
    Q_INVOKABLE bool RunMacro(const QVariant &name) { return runMacro(name); }
    Q_INVOKABLE bool Run(const QVariant &name) { return runMacro(name); }
    Q_INVOKABLE QVariant properties(const QVariant &widgetOrType);
    // sign-in shortcuts (the full API is the auth object)
    Q_INVOKABLE QVariant currentUser();
    Q_INVOKABLE QVariant currentRole();
    Q_INVOKABLE bool isLoggedIn();
    Q_INVOKABLE void logout();
    Q_INVOKABLE QVariant CurrentUser() { return currentUser(); }
    Q_INVOKABLE void Logout() { logout(); }
private:
    AppRuntime *m_rt;
};

// A form as an object, in every language: CustomerDialog.show(), CustomerDialog.close(result).
// VBA and .NET habits work too: CustomerDialog.Show, CustomerDialog.ShowDialog(), CustomerDialog.Hide.
class FormProxy : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name)
    Q_PROPERTY(QString type READ type)
    Q_PROPERTY(QVariant title READ getTitle WRITE setTitle)
    Q_PROPERTY(QVariant caption READ getTitle WRITE setTitle)
    Q_PROPERTY(QVariant text READ getTitle WRITE setTitle)
    Q_PROPERTY(QVariant visible READ isOpen)
public:
    FormProxy(AppRuntime *rt, const QString &name, QObject *parent = 0) : QObject(parent), m_rt(rt), m_name(name) {}
    QString name() const { return m_name; }
    QString type() const { return QStringLiteral("Form"); }
    Q_INVOKABLE QVariant show(const QVariant &data = QVariant());         // as the form's opensAs says; a dialog returns its result
    Q_INVOKABLE QVariant showDialog(const QVariant &data = QVariant());
    Q_INVOKABLE bool close(const QVariant &result = QVariant());
    Q_INVOKABLE bool hide() { return close(); }
    Q_INVOKABLE QVariant isOpen();
    Q_INVOKABLE QVariant getTitle();
    Q_INVOKABLE void setTitle(const QVariant &title);
    Q_INVOKABLE QVariant get(const QVariant &property);
    Q_INVOKABLE void set(const QVariant &property, const QVariant &value);
    Q_INVOKABLE QVariant Show(const QVariant &data = QVariant()) { return show(data); }
    Q_INVOKABLE QVariant ShowDialog(const QVariant &data = QVariant()) { return showDialog(data); }
    Q_INVOKABLE bool Close(const QVariant &result = QVariant()) { return close(result); }
    Q_INVOKABLE bool Hide() { return close(); }
private:
    AppRuntime *m_rt;
    QString m_name;
};

// Sign-in and user accounts of the running app (global "auth" in every language).
// Passwords are only ever compared with salted PBKDF2 hashes; no call returns a hash.
class AuthApi : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariant user READ currentUser)
    Q_PROPERTY(QVariant role READ currentRole)
    Q_PROPERTY(QVariant fullName READ currentFullName)
    Q_PROPERTY(QVariant signedIn READ isLoggedIn)
    Q_PROPERTY(QVariant isAdmin READ admin)
    Q_PROPERTY(QVariant required READ loginRequired)
public:
    explicit AuthApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant currentUser();
    Q_INVOKABLE QVariant currentRole();
    Q_INVOKABLE QVariant currentFullName();
    Q_INVOKABLE QVariant isLoggedIn();
    Q_INVOKABLE QVariant admin();
    Q_INVOKABLE QVariant loginRequired();
    Q_INVOKABLE bool hasRole(const QVariant &role);
    Q_INVOKABLE bool canOpen(const QVariant &form);
    Q_INVOKABLE bool login(const QVariant &user, const QVariant &password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE bool changePassword(const QVariant &current, const QVariant &password);
    // account management (what an administrator does in the User Manager)
    Q_INVOKABLE bool addUser(const QVariant &user, const QVariant &password, const QVariant &role = QVariant(), const QVariant &fullName = QVariant());
    Q_INVOKABLE bool removeUser(const QVariant &user);
    Q_INVOKABLE bool setPassword(const QVariant &user, const QVariant &password, const QVariant &mustChange = QVariant());
    Q_INVOKABLE bool setRole(const QVariant &user, const QVariant &role);
    Q_INVOKABLE bool setActive(const QVariant &user, const QVariant &active);
    Q_INVOKABLE bool unlock(const QVariant &user);
    Q_INVOKABLE QVariant users();
    Q_INVOKABLE QVariant userInfo(const QVariant &user);
    Q_INVOKABLE QVariant userCount();
    Q_INVOKABLE QVariant history(const QVariant &max = QVariant());
    Q_INVOKABLE QVariant checkPassword(const QVariant &password, const QVariant &user = QVariant());   // "" = good enough, else why not
    Q_INVOKABLE QVariant lastError() { return m_lastError; }
    // face and fingerprint (LLM edition; the Login Panel must offer them)
    Q_INVOKABLE bool loginWithFace();
    Q_INVOKABLE bool loginWithFingerprint();
    Q_INVOKABLE void setUpSignIn();                               // the "Face and fingerprint sign-in" window
    Q_INVOKABLE bool hasFace(const QVariant &user = QVariant());
    Q_INVOKABLE bool hasFingerprint(const QVariant &user = QVariant());
    // VB / C# style names
    Q_INVOKABLE bool Login(const QVariant &u, const QVariant &p) { return login(u, p); }
    Q_INVOKABLE void Logout() { logout(); }
    Q_INVOKABLE QVariant CurrentUser() { return currentUser(); }
    Q_INVOKABLE QVariant CurrentRole() { return currentRole(); }
    Q_INVOKABLE QVariant IsLoggedIn() { return isLoggedIn(); }
    Q_INVOKABLE bool LoginWithFace() { return loginWithFace(); }
    Q_INVOKABLE bool LoginWithFingerprint() { return loginWithFingerprint(); }
    Q_INVOKABLE void SetUpSignIn() { setUpSignIn(); }
    Q_INVOKABLE bool HasRole(const QVariant &r) { return hasRole(r); }
    Q_INVOKABLE bool AddUser(const QVariant &u, const QVariant &p, const QVariant &r = QVariant(), const QVariant &f = QVariant()) { return addUser(u, p, r, f); }
private:
    bool done(bool ok, const QString &err);
    AppRuntime *m_rt;
    QString m_lastError;
};

// QR codes in every language (global "qr"): reading pictures, scanning with the webcam, saving codes.
class QrApi : public QObject {
    Q_OBJECT
public:
    explicit QrApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant read(const QVariant &path);              // the text of the first code in a picture, "" = none
    Q_INVOKABLE QVariant readAll(const QVariant &path);           // the texts of all codes
    Q_INVOKABLE QVariant scan(const QVariant &title = QVariant());
    // options: "blackWhite" / "color" / "layers", or an object with the properties of the QR Code widget and size
    Q_INVOKABLE bool save(const QVariant &text, const QVariant &path, const QVariant &options = QVariant());
    Q_INVOKABLE QVariant lastError() { return m_lastError; }
    Q_INVOKABLE QVariant Read(const QVariant &p) { return read(p); }
    Q_INVOKABLE QVariant ReadAll(const QVariant &p) { return readAll(p); }
    Q_INVOKABLE QVariant Scan(const QVariant &t = QVariant()) { return scan(t); }
    Q_INVOKABLE bool Save(const QVariant &t, const QVariant &p, const QVariant &o = QVariant()) { return save(t, p, o); }
    Q_INVOKABLE QVariant LastError() { return m_lastError; }
private:
    AppRuntime *m_rt;
    QString m_lastError;
};

class DbApi : public QObject {
    Q_OBJECT
public:
    explicit DbApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant query(const QVariant &sql, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant queryColumns() { return m_queryColumns; }   // of the last query(), in the order of the SELECT
    Q_INVOKABLE QVariant rows(const QVariant &sql, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant table(const QVariant &sql, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant scalar(const QVariant &sql, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant exec(const QVariant &sql, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant insert(const QVariant &table, const QVariant &values);
    Q_INVOKABLE QVariant update(const QVariant &table, const QVariant &values, const QVariant &where, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant remove(const QVariant &table, const QVariant &where, const QVariant &params = QVariant());
    Q_INVOKABLE QVariant tables();
    Q_INVOKABLE QVariant columns(const QVariant &table);
    Q_INVOKABLE QVariant count(const QVariant &table, const QVariant &where = QVariant());
    Q_INVOKABLE bool hasTable(const QVariant &table);
    Q_INVOKABLE bool createTable(const QVariant &table, const QVariant &columns);
    Q_INVOKABLE bool dropTable(const QVariant &table);
    Q_INVOKABLE bool begin();
    Q_INVOKABLE bool commit();
    Q_INVOKABLE bool rollback();
    Q_INVOKABLE QVariant current(const QVariant &table);
    Q_INVOKABLE void setCurrent(const QVariant &table, const QVariant &row);
    Q_INVOKABLE QVariant lastError();
    Q_INVOKABLE QVariant path();
    // custom sheets designed from imported data (see SheetBuilder): definition object
    // { name, from, joins: [{table, on, type}], columns: [{title, expr}], filter, sort, limit, distinct }
    Q_INVOKABLE QVariant buildSheet(const QVariant &definition);
    Q_INVOKABLE QVariant previewSheet(const QVariant &definition, const QVariant &maxRows = QVariant());
    Q_INVOKABLE QVariant rebuildSheet(const QVariant &name);
    Q_INVOKABLE QVariant rebuildSheets();
    Q_INVOKABLE QVariant customSheets();
    Q_INVOKABLE bool removeSheet(const QVariant &name, const QVariant &dropTable = QVariant());
    Q_INVOKABLE QVariant formulaSql(const QVariant &formula);
    Q_INVOKABLE QVariant BuildSheet(const QVariant &d) { return buildSheet(d); }
    Q_INVOKABLE QVariant RebuildSheet(const QVariant &n) { return rebuildSheet(n); }
    Q_INVOKABLE QVariant RebuildSheets() { return rebuildSheets(); }
    Q_INVOKABLE QVariant PreviewSheet(const QVariant &d, const QVariant &m = QVariant()) { return previewSheet(d, m); }
private:
    AppRuntime *m_rt;
    QString m_lastError;
    QStringList m_queryColumns;
};

class ExcelApi : public QObject {
    Q_OBJECT
public:
    explicit ExcelApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant sheets(const QVariant &path);
    Q_INVOKABLE QVariant read(const QVariant &path, const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant readObjects(const QVariant &path, const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant importFile(const QVariant &path, const QVariant &options = QVariant());
    Q_INVOKABLE QVariant importSheet(const QVariant &path, const QVariant &sheet, const QVariant &table, const QVariant &headerRow = QVariant());
    Q_INVOKABLE bool exportTable(const QVariant &table, const QVariant &path);
    Q_INVOKABLE bool exportTables(const QVariant &tables, const QVariant &path);
    Q_INVOKABLE bool exportQuery(const QVariant &sql, const QVariant &path, const QVariant &sheetName = QVariant());
    Q_INVOKABLE bool exportSource(const QVariant &sourceFile, const QVariant &path);
    Q_INVOKABLE bool write(const QVariant &path, const QVariant &rows, const QVariant &sheetName = QVariant());
    Q_INVOKABLE bool writeSheets(const QVariant &path, const QVariant &sheets);
    Q_INVOKABLE QVariant sources();
    Q_INVOKABLE QVariant lastError() { return m_lastError; }
private:
    AppRuntime *m_rt;
    QString m_lastError;
};

class AnalysisApi : public QObject {
    Q_OBJECT
public:
    explicit AnalysisApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant describe(const QVariant &table);
    Q_INVOKABLE QVariant column(const QVariant &table, const QVariant &column);
    Q_INVOKABLE QVariant recommendations(const QVariant &table);
    Q_INVOKABLE QVariant insights(const QVariant &table);
    Q_INVOKABLE QVariant correlation(const QVariant &table, const QVariant &a, const QVariant &b);
    Q_INVOKABLE QVariant groupBy(const QVariant &table, const QVariant &column, const QVariant &valueColumn = QVariant(), const QVariant &func = QVariant());
    Q_INVOKABLE QVariant outliers(const QVariant &table, const QVariant &column);
    Q_INVOKABLE QVariant html(const QVariant &table);
private:
    AppRuntime *m_rt;
};

class ReportApi : public QObject {
    Q_OBJECT
public:
    explicit ReportApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE void clear();
    Q_INVOKABLE void title(const QVariant &text);
    Q_INVOKABLE void heading(const QVariant &text, const QVariant &level = QVariant());
    Q_INVOKABLE void text(const QVariant &text);
    Q_INVOKABLE void html(const QVariant &html);
    Q_INVOKABLE void kpi(const QVariant &label, const QVariant &value);
    Q_INVOKABLE void table(const QVariant &rowsOrSql, const QVariant &caption = QVariant());
    Q_INVOKABLE void chart(const QVariant &rowsOrSql, const QVariant &type = QVariant(), const QVariant &title = QVariant());
    Q_INVOKABLE void analysis(const QVariant &table = QVariant(), const QVariant &charts = QVariant());
    Q_INVOKABLE void overview();
    Q_INVOKABLE void show();
    Q_INVOKABLE void showIn(const QVariant &widgetName);
    Q_INVOKABLE bool saveHtml(const QVariant &path);
    Q_INVOKABLE bool savePdf(const QVariant &path);
    Q_INVOKABLE QVariant toHtml();
private:
    AppRuntime *m_rt;
};

class WidgetProxy : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name)
    Q_PROPERTY(QString type READ type)
    Q_PROPERTY(QVariant text READ getText WRITE setText)
    Q_PROPERTY(QVariant value READ getValue WRITE setValue)
    Q_PROPERTY(QVariant checked READ isChecked WRITE setChecked)
    Q_PROPERTY(QVariant enabled READ isEnabled WRITE setEnabled)
    Q_PROPERTY(QVariant visible READ isVisible WRITE setVisible)
    Q_PROPERTY(QVariant items READ getItems WRITE setItems)
    Q_PROPERTY(QVariant currentIndex READ getCurrentIndex WRITE setCurrentIndex)
    Q_PROPERTY(QVariant currentText READ getCurrentText)
    Q_PROPERTY(QVariant title READ getTitle WRITE setTitle)
    Q_PROPERTY(QVariant html READ getHtml WRITE setHtml)
    // PascalCase aliases so VB/C# style code (txtName.Text = ...) works everywhere.
    Q_PROPERTY(QVariant Text READ getText WRITE setText)
    Q_PROPERTY(QVariant Value READ getValue WRITE setValue)
    Q_PROPERTY(QVariant Checked READ isChecked WRITE setChecked)
    Q_PROPERTY(QVariant Enabled READ isEnabled WRITE setEnabled)
    Q_PROPERTY(QVariant Visible READ isVisible WRITE setVisible)
    Q_PROPERTY(QVariant Items READ getItems WRITE setItems)
    Q_PROPERTY(QVariant Title READ getTitle WRITE setTitle)
    Q_PROPERTY(QVariant Caption READ getText WRITE setText)
    Q_PROPERTY(QVariant caption READ getText WRITE setText)
    // Geometry and appearance as properties (any other designer property: w.set("name", value))
    Q_PROPERTY(QVariant x READ getX WRITE setX)
    Q_PROPERTY(QVariant y READ getY WRITE setY)
    Q_PROPERTY(QVariant width READ getWidth WRITE setWidth)
    Q_PROPERTY(QVariant height READ getHeight WRITE setHeight)
    Q_PROPERTY(QVariant fontSize READ getFontSize WRITE setFontSize)
    Q_PROPERTY(QVariant bold READ getBold WRITE setBold)
    Q_PROPERTY(QVariant textColor READ getTextColor WRITE setTextColor)
    Q_PROPERTY(QVariant background READ getBackgroundProp WRITE setBackground)
    Q_PROPERTY(QVariant toolTip READ getToolTip WRITE setToolTip)
    Q_PROPERTY(QVariant styleSheet READ getStyleSheet WRITE setStyle)
    Q_PROPERTY(QVariant FontSize READ getFontSize WRITE setFontSize)
    Q_PROPERTY(QVariant Bold READ getBold WRITE setBold)
    Q_PROPERTY(QVariant ToolTip READ getToolTip WRITE setToolTip)
    Q_PROPERTY(QVariant X READ getX WRITE setX)
    Q_PROPERTY(QVariant Y READ getY WRITE setY)
    Q_PROPERTY(QVariant Left READ getX WRITE setX)
    Q_PROPERTY(QVariant Top READ getY WRITE setY)
    Q_PROPERTY(QVariant Width READ getWidth WRITE setWidth)
    Q_PROPERTY(QVariant Height READ getHeight WRITE setHeight)
    Q_PROPERTY(QVariant BackColor READ getBackgroundProp WRITE setBackground)
    Q_PROPERTY(QVariant ForeColor READ getTextColor WRITE setTextColor)
    // properties of the modern widgets (also reachable with get / set)
    Q_PROPERTY(QVariant subtitle READ getSubtitle WRITE setSubtitle)
    Q_PROPERTY(QVariant accent READ getAccent WRITE setAccent)
    Q_PROPERTY(QVariant variant READ getVariant WRITE setVariant)
    Q_PROPERTY(QVariant icon READ getIcon WRITE setIcon)
    Q_PROPERTY(QVariant current READ getCurrent WRITE setCurrent)
    Q_PROPERTY(QVariant selected READ getSelected WRITE setSelected)
    Q_PROPERTY(QVariant running READ getRunning WRITE setRunning)
public:
    WidgetProxy(AppRuntime *rt, QWidget *w, const QString &name, const QString &type, QObject *parent = 0);
    QString name() const { return m_name; }
    QString type() const { return m_type; }

    QVariant getSubtitle() { return get(QStringLiteral("subtitle")); }
    void setSubtitle(const QVariant &v) { set(QStringLiteral("subtitle"), v); }
    QVariant getAccent() { return get(QStringLiteral("accent")); }
    void setAccent(const QVariant &v) { set(QStringLiteral("accent"), v); }
    QVariant getVariant() { return get(QStringLiteral("variant")); }
    void setVariant(const QVariant &v) { set(QStringLiteral("variant"), v); }
    QVariant getIcon() { return get(QStringLiteral("icon")); }
    void setIcon(const QVariant &v) { set(QStringLiteral("icon"), v); }
    QVariant getCurrent() { return get(QStringLiteral("current")); }
    void setCurrent(const QVariant &v) { set(QStringLiteral("currentIndex"), v); }
    QVariant getSelected() { return get(QStringLiteral("selected")); }
    void setSelected(const QVariant &v) { set(QStringLiteral("selected"), v); }
    QVariant getRunning() { return get(QStringLiteral("running")); }
    void setRunning(const QVariant &v) { set(QStringLiteral("running"), v); }
    Q_INVOKABLE QVariant get(const QVariant &property);
    Q_INVOKABLE void set(const QVariant &property, const QVariant &value);
    Q_INVOKABLE QVariant getText();
    Q_INVOKABLE void setText(const QVariant &v);
    Q_INVOKABLE QVariant getValue();
    Q_INVOKABLE void setValue(const QVariant &v);
    Q_INVOKABLE QVariant isChecked();
    Q_INVOKABLE void setChecked(const QVariant &v);
    Q_INVOKABLE QVariant isEnabled();
    Q_INVOKABLE void setEnabled(const QVariant &v);
    Q_INVOKABLE QVariant isVisible();
    Q_INVOKABLE void setVisible(const QVariant &v);
    Q_INVOKABLE void show() { setVisible(true); }
    Q_INVOKABLE void hide() { setVisible(false); }
    Q_INVOKABLE QVariant getItems();
    Q_INVOKABLE void setItems(const QVariant &items);
    Q_INVOKABLE void addItem(const QVariant &item);
    Q_INVOKABLE void clear();
    Q_INVOKABLE QVariant count();
    Q_INVOKABLE QVariant getCurrentIndex();
    Q_INVOKABLE void setCurrentIndex(const QVariant &i);
    Q_INVOKABLE QVariant getCurrentText();
    Q_INVOKABLE QVariant getTitle();
    Q_INVOKABLE void setTitle(const QVariant &t);
    Q_INVOKABLE QVariant getHtml();
    Q_INVOKABLE void setHtml(const QVariant &h);
    Q_INVOKABLE void append(const QVariant &text);
    // grids / data
    Q_INVOKABLE QVariant selectedRow();
    Q_INVOKABLE QVariant selectedIndex();
    Q_INVOKABLE QVariant rows();
    Q_INVOKABLE QVariant current();
    Q_INVOKABLE void setQuery(const QVariant &sql);
    Q_INVOKABLE void setTable(const QVariant &table);
    Q_INVOKABLE void setFilter(const QVariant &where);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // data grids: rows are 1-based, columns by name or number
    Q_INVOKABLE QVariant selectedRows();
    Q_INVOKABLE void sortBy(const QVariant &order);
    Q_INVOKABLE void filterColumn(const QVariant &column, const QVariant &valuesOrCondition = QVariant());
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE QVariant column(const QVariant &column);
    Q_INVOKABLE void setColumn(const QVariant &column, const QVariant &settings);
    Q_INVOKABLE void highlight(const QVariant &rule);
    Q_INVOKABLE QVariant total(const QVariant &column, const QVariant &function = QVariant());
    Q_INVOKABLE QVariant addRow(const QVariant &values = QVariant());
    Q_INVOKABLE QVariant deleteSelected();
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();
    Q_INVOKABLE bool find(const QVariant &text);
    Q_INVOKABLE QVariant replaceAll(const QVariant &text, const QVariant &with);
    Q_INVOKABLE bool exportTo(const QVariant &path);
    Q_INVOKABLE QVariant SelectedRows() { return selectedRows(); }
    Q_INVOKABLE void SortBy(const QVariant &o) { sortBy(o); }
    Q_INVOKABLE void FilterColumn(const QVariant &c, const QVariant &v = QVariant()) { filterColumn(c, v); }
    Q_INVOKABLE void ClearFilters() { clearFilters(); }
    Q_INVOKABLE QVariant Column(const QVariant &c) { return column(c); }
    Q_INVOKABLE void SetColumn(const QVariant &c, const QVariant &s) { setColumn(c, s); }
    Q_INVOKABLE void Highlight(const QVariant &r) { highlight(r); }
    Q_INVOKABLE QVariant Total(const QVariant &c, const QVariant &f = QVariant()) { return total(c, f); }
    Q_INVOKABLE QVariant AddRow(const QVariant &v = QVariant()) { return addRow(v); }
    Q_INVOKABLE QVariant DeleteSelected() { return deleteSelected(); }
    Q_INVOKABLE bool Undo() { return undo(); }
    Q_INVOKABLE bool Redo() { return redo(); }
    Q_INVOKABLE bool Find(const QVariant &t) { return find(t); }
    Q_INVOKABLE QVariant ReplaceAll(const QVariant &t, const QVariant &r) { return replaceAll(t, r); }
    Q_INVOKABLE bool ExportTo(const QVariant &p) { return exportTo(p); }
    // spreadsheets (Excel sheets shown directly); sheet = name or index, default = current tab.
    // Cells: (row, col) are 1-based like Excel, col can be a letter; or one "B3" reference.
    Q_INVOKABLE bool load(const QVariant &paths, const QVariant &sheets = QVariant());
    Q_INVOKABLE QVariant sheets();
    Q_INVOKABLE QVariant currentSheet();
    Q_INVOKABLE void selectSheet(const QVariant &sheet);
    Q_INVOKABLE QVariant formula(const QVariant &a, const QVariant &b = QVariant(), const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant shiftFormula(const QVariant &formula, const QVariant &rows, const QVariant &columns);
    Q_INVOKABLE void setFormat(const QVariant &range, const QVariant &format, const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant Formula(const QVariant &a, const QVariant &b = QVariant(), const QVariant &s = QVariant()) { return formula(a, b, s); }
    Q_INVOKABLE void SetFormat(const QVariant &r, const QVariant &f, const QVariant &s = QVariant()) { setFormat(r, f, s); }
    Q_INVOKABLE QVariant cell(const QVariant &a, const QVariant &b = QVariant(), const QVariant &sheet = QVariant());
    Q_INVOKABLE void setCell(const QVariant &a, const QVariant &b, const QVariant &c = QVariant(), const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant rowCount(const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant columnCount(const QVariant &sheet = QVariant());
    Q_INVOKABLE QVariant sheetRows(const QVariant &sheet = QVariant());
    Q_INVOKABLE void addSheet(const QVariant &name, const QVariant &rows = QVariant());
    Q_INVOKABLE bool save(const QVariant &path);
    Q_INVOKABLE QVariant toTable(const QVariant &table, const QVariant &sheet = QVariant(), const QVariant &headerRow = QVariant());
    Q_INVOKABLE QVariant files();
    Q_INVOKABLE bool Load(const QVariant &p, const QVariant &s = QVariant()) { return load(p, s); }
    Q_INVOKABLE QVariant Sheets() { return sheets(); }
    Q_INVOKABLE void SelectSheet(const QVariant &s) { selectSheet(s); }
    Q_INVOKABLE QVariant Cell(const QVariant &a, const QVariant &b = QVariant(), const QVariant &s = QVariant()) { return cell(a, b, s); }
    Q_INVOKABLE void SetCell(const QVariant &a, const QVariant &b, const QVariant &c = QVariant(), const QVariant &s = QVariant()) { setCell(a, b, c, s); }
    Q_INVOKABLE QVariant RowCount(const QVariant &s = QVariant()) { return rowCount(s); }
    Q_INVOKABLE QVariant ColumnCount(const QVariant &s = QVariant()) { return columnCount(s); }
    Q_INVOKABLE QVariant SheetRows(const QVariant &s = QVariant()) { return sheetRows(s); }
    Q_INVOKABLE void AddSheet(const QVariant &n, const QVariant &r = QVariant()) { addSheet(n, r); }
    Q_INVOKABLE bool Save(const QVariant &p) { return save(p); }
    Q_INVOKABLE QVariant ToTable(const QVariant &t, const QVariant &s = QVariant(), const QVariant &h = QVariant()) { return toTable(t, s, h); }
    // charts
    Q_INVOKABLE void setData(const QVariant &rows, const QVariant &seriesNames = QVariant());
    Q_INVOKABLE void setChartType(const QVariant &type);
    // timers and the camera of a QR Scanner
    Q_INVOKABLE void start(const QVariant &intervalMs = QVariant());
    Q_INVOKABLE void stop();
    // appearance
    Q_INVOKABLE void setStyle(const QVariant &css);
    Q_INVOKABLE void setColor(const QVariant &color);
    Q_INVOKABLE void setBackground(const QVariant &color);
    Q_INVOKABLE void move(const QVariant &x, const QVariant &y);
    Q_INVOKABLE void resize(const QVariant &w, const QVariant &h);
    Q_INVOKABLE void focus();
    Q_INVOKABLE void click();
    Q_INVOKABLE bool exists() { return !m_w.isNull(); }
    Q_INVOKABLE void remove();
    // PascalCase aliases for VB / C# style code on any widget object (b.SetText "x", k.Set("bindQuery", ...))
    Q_INVOKABLE QVariant Get(const QVariant &p) { return get(p); }
    Q_INVOKABLE void Set(const QVariant &p, const QVariant &v) { set(p, v); }
    Q_INVOKABLE QVariant GetText() { return getText(); }
    Q_INVOKABLE void SetText(const QVariant &v) { setText(v); }
    Q_INVOKABLE QVariant GetValue() { return getValue(); }
    Q_INVOKABLE void SetValue(const QVariant &v) { setValue(v); }
    Q_INVOKABLE void SetItems(const QVariant &v) { setItems(v); }
    Q_INVOKABLE void AddItem(const QVariant &v) { addItem(v); }
    Q_INVOKABLE void Clear() { clear(); }
    Q_INVOKABLE QVariant Count() { return count(); }
    Q_INVOKABLE void SetTitle(const QVariant &v) { setTitle(v); }
    Q_INVOKABLE void Append(const QVariant &v) { append(v); }
    Q_INVOKABLE void Move(const QVariant &x, const QVariant &y) { move(x, y); }
    Q_INVOKABLE void Resize(const QVariant &w, const QVariant &h) { resize(w, h); }
    Q_INVOKABLE void Remove() { remove(); }
    Q_INVOKABLE void Show() { show(); }
    Q_INVOKABLE void Hide() { hide(); }
    Q_INVOKABLE void Focus() { focus(); }
    Q_INVOKABLE void Click() { click(); }
    Q_INVOKABLE void SetFilter(const QVariant &v) { setFilter(v); }
    Q_INVOKABLE void SetQuery(const QVariant &v) { setQuery(v); }
    Q_INVOKABLE void SetTable(const QVariant &v) { setTable(v); }
    Q_INVOKABLE void Refresh() { refresh(); }
    Q_INVOKABLE void SetData(const QVariant &rows, const QVariant &series = QVariant()) { setData(rows, series); }
    Q_INVOKABLE void SetChartType(const QVariant &v) { setChartType(v); }
    Q_INVOKABLE void Start(const QVariant &ms = QVariant()) { start(ms); }
    Q_INVOKABLE void Stop() { stop(); }
    Q_INVOKABLE void SetStyle(const QVariant &v) { setStyle(v); }
    Q_INVOKABLE void SetColor(const QVariant &v) { setColor(v); }
    Q_INVOKABLE void SetBackground(const QVariant &v) { setBackground(v); }
    Q_INVOKABLE QVariant SelectedRow() { return selectedRow(); }
    Q_INVOKABLE QVariant Rows() { return rows(); }
    Q_INVOKABLE QVariant Properties() { return properties(); }
    Q_INVOKABLE QVariant properties();
    QVariant getX() { return get(QStringLiteral("x")); }
    void setX(const QVariant &v) { set(QStringLiteral("x"), v); }
    QVariant getY() { return get(QStringLiteral("y")); }
    void setY(const QVariant &v) { set(QStringLiteral("y"), v); }
    QVariant getWidth() { return get(QStringLiteral("width")); }
    void setWidth(const QVariant &v) { set(QStringLiteral("width"), v); }
    QVariant getHeight() { return get(QStringLiteral("height")); }
    void setHeight(const QVariant &v) { set(QStringLiteral("height"), v); }
    QVariant getFontSize() { return get(QStringLiteral("fontSize")); }
    void setFontSize(const QVariant &v) { set(QStringLiteral("fontSize"), v); }
    QVariant getBold() { return get(QStringLiteral("bold")); }
    void setBold(const QVariant &v) { set(QStringLiteral("bold"), v); }
    QVariant getTextColor() { return get(QStringLiteral("textColor")); }
    void setTextColor(const QVariant &v) { set(QStringLiteral("textColor"), v); }
    QVariant getBackgroundProp() { return get(QStringLiteral("background")); }
    QVariant getToolTip() { return get(QStringLiteral("toolTip")); }
    void setToolTip(const QVariant &v) { set(QStringLiteral("toolTip"), v); }
    QVariant getStyleSheet() { return get(QStringLiteral("styleSheet")); }

private:
    QWidget *w() const { return m_w.data(); }
    void writeBack();   // a script changed a data-bound field: save it to the current record
    void remember(const char *key, const QVariant &value);   // keep the runtime's widget model in step
    AppRuntime *m_rt;
    QPointer<QWidget> m_w;
    QString m_name;
    QString m_type;
};

namespace ScriptApi {
// Normalizes values coming from QJSEngine (QJSValue wrapped in QVariant) to plain QVariant.
QVariant normalize(const QVariant &v);
QVariantList toList(const QVariant &v);
void rememberColumns(const QStringList &columns);      // column order of a query whose rows go to a script
QStringList orderedKeys(const QVariantMap &row);
// Rows given by a script (objects, arrays or the result of db.table()); columns stays empty for plain arrays
void tabular(const QVariant &value, QStringList *columns, QList<QVariantList> *rows);
QVariantList chartRows(const QVariant &value, QStringList *series);
// Calls a Q_INVOKABLE method by name with QVariant arguments (used by the Python bridge).
bool invoke(QObject *target, const QString &method, const QVariantList &args, QVariant *result, QString *error);
}

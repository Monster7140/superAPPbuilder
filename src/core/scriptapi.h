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
    Q_INVOKABLE void showForm(const QVariant &name);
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
    Q_INVOKABLE QVariant name();
    Q_INVOKABLE void processEvents();
private:
    AppRuntime *m_rt;
};

class DbApi : public QObject {
    Q_OBJECT
public:
    explicit DbApi(AppRuntime *rt, QObject *parent = 0) : QObject(parent), m_rt(rt) {}
    Q_INVOKABLE QVariant query(const QVariant &sql, const QVariant &params = QVariant());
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
private:
    AppRuntime *m_rt;
    QString m_lastError;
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
public:
    WidgetProxy(AppRuntime *rt, QWidget *w, const QString &name, const QString &type, QObject *parent = 0);
    QString name() const { return m_name; }
    QString type() const { return m_type; }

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
    // charts
    Q_INVOKABLE void setData(const QVariant &rows, const QVariant &seriesNames = QVariant());
    Q_INVOKABLE void setChartType(const QVariant &type);
    // timers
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

private:
    QWidget *w() const { return m_w.data(); }
    void writeBack();   // a script changed a data-bound field: save it to the current record
    AppRuntime *m_rt;
    QPointer<QWidget> m_w;
    QString m_name;
    QString m_type;
};

namespace ScriptApi {
// Normalizes values coming from QJSEngine (QJSValue wrapped in QVariant) to plain QVariant.
QVariant normalize(const QVariant &v);
QVariantList toList(const QVariant &v);
// Calls a Q_INVOKABLE method by name with QVariant arguments (used by the Python bridge).
bool invoke(QObject *target, const QString &method, const QVariantList &args, QVariant *result, QString *error);
}

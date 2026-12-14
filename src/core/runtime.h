#pragma once
#include "database.h"
#include "project.h"
#include "report.h"

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QQueue>

class AiPanel;
class DataBinder;
class ScriptHost;
class QDockWidget;
class QPlainTextEdit;
class QStackedWidget;
class QTabBar;

// Runs a user-built app: opens its database, creates the real widgets of every form, wires
// data binding and script events, and offers the services used by scripts (dialogs, Excel
// import/export, reports). Used by the IDE "Run" command, by the exported player executable
// and (headless) by the unit tests.
class AppRuntime : public QObject {
    Q_OBJECT
public:
    explicit AppRuntime(const Project &project, QObject *parent = 0);
    ~AppRuntime();

    // databasePath overrides the project's database (the player uses a per-user copy).
    bool start(QString *error = 0, const QString &databasePath = QString(), bool runScripts = true);
    void stop();

    const Project &project() const { return m_project; }
    Database *database() { return m_db; }
    DataBinder *binder() { return m_binder; }
    ScriptHost *scripts() { return m_scripts; }

    QWidget *form(const QString &name) const;
    QStringList formNames() const;
    QString currentForm() const { return m_currentForm; }
    void showForm(const QString &name);
    QWidget *widget(const QString &name) const;
    const WidgetItem *item(const QString &name) const;
    QStringList widgetNames() const;

    // Code-driven UI: scripts can create, change and remove any widget at run time.
    QWidget *createWidget(const QString &type, const QString &name, const QRect &geometry, const QVariantMap &props = QVariantMap(),
                          const QString &form = QString(), QString *error = 0);
    bool removeWidget(const QString &name);
    bool setWidgetProperty(const QString &name, const QString &key, const QVariant &value);   // any designer property
    QVariant widgetProperty(const QString &name, const QString &key) const;
    void rememberProperty(const QString &name, const QString &key, const QVariant &value);  // store without re-applying

    // Interaction services (headless mode answers dialogs from a queue: tests, batch runs).
    void setHeadless(bool h) { m_headless = h; }
    bool isHeadless() const { return m_headless; }
    void queueAnswer(const QVariant &answer) { m_answers.enqueue(answer); }
    void setDialogParent(QWidget *w) { m_dialogParent = w; }
    QWidget *dialogParent() const { return m_dialogParent.data(); }

    void print(const QString &text);
    void reportError(const QString &text);
    bool runMacro(const QString &name);    // runs a Sub / function without parameters by name
    void message(const QString &text, const QString &title = QString());
    bool confirm(const QString &text, const QString &title = QString());
    QString input(const QString &prompt, const QString &def = QString(), const QString &title = QString(), bool *ok = 0);
    QString openFile(const QString &filter = QString(), const QString &title = QString());
    QString saveFile(const QString &filter = QString(), const QString &defaultName = QString());
    void setStatus(const QString &text);
    void quit();

    QStringList importExcel(const QString &path, const QStringList &sheets = QStringList(), const QString &prefix = QString(),
                            bool replace = true, QString *error = 0);
    bool exportExcel(const QStringList &tables, const QString &sql, const QString &path, QString *error = 0);
    void showReport(const ReportBuilder &report);
    QString lastReportHtml() const { return m_lastReportHtml; }
    ReportBuilder &report() { return m_report; }

    QStringList outputLog() const { return m_log; }

signals:
    void output(const QString &text, bool isError);
    void statusMessage(const QString &text);
    void formChanged(const QString &name);
    void quitRequested();
    void reportShown(const QString &html);

private:
    void buildForms();
    void connectEvents(QWidget *w, const WidgetItem &item);
    void connectModernEvents(QWidget *w, const QString &name);
    void dispatch(const QString &widget, const QString &event, const QVariantList &args = QVariantList());
    void runBuiltinAction(QWidget *w, const WidgetItem &item);

    Project m_project;
    Database *m_db;
    DataBinder *m_binder = 0;
    ScriptHost *m_scripts = 0;
    QHash<QString, QPointer<QWidget> > m_widgets;     // lower-case name -> widget
    QHash<QString, WidgetItem> m_items;               // lower-case name -> item
    QList<QPair<QString, QPointer<QWidget> > > m_forms;
    QString m_currentForm;
    bool m_headless = false;
    QQueue<QVariant> m_answers;
    QPointer<QWidget> m_dialogParent;
    ReportBuilder m_report;
    QString m_lastReportHtml;
    QStringList m_log;
    bool m_started = false;
};

// Main window of a running user app (IDE preview and exported executable).
class RuntimeWindow : public QMainWindow {
    Q_OBJECT
public:
    RuntimeWindow(AppRuntime *runtime, QWidget *parent = 0);
    AppRuntime *runtime() const { return m_runtime; }

protected:
    void closeEvent(QCloseEvent *e) override;

private slots:
    void onOutput(const QString &text, bool isError);
    void onFormChanged(const QString &name);
    void importExcel();
    void exportAll();
    void analysisReport();
    void about();

private:
    AppRuntime *m_runtime;
    QStackedWidget *m_stack;
    QTabBar *m_tabs;
    QPlainTextEdit *m_console;
    QDockWidget *m_consoleDock;
    QDockWidget *m_aiDock = 0;

public:
    // The AI assistant panel (created on first use); 0 when the app does not offer it.
    AiPanel *aiPanel(bool create = false);
};

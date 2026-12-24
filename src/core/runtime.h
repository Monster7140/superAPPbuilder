#pragma once
#include "auth.h"
#include "database.h"
#include "project.h"
#include "report.h"

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QQueue>
#include <functional>

class AiPanel;
namespace Face { class Session; struct State; }
class DataBinder;
class ScriptHost;
class QDockWidget;
class QPlainTextEdit;
class QStackedWidget;
class QTabBar;
class QMenu;
class QAction;
class QTimer;
class FormWindow;
class NavBar;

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
    // Turns to a page, or opens a window / dialog. The form's opened(data) event runs each time.
    void showForm(const QString &name, const QVariant &data = QVariant());
    // The pages seen so far, like the history of a web browser. steps: -1 = back, 1 = forward
    bool go(int steps);
    bool canGo(int steps) const { return historyIndex(steps) >= 0; }
    QString historyTitle(int steps) const;         // title of the page go(steps) would show

    // ---- Several windows (FormModel::opensAs). A page belongs to the main window. A "window" form opens in
    // a window of its own that stays open next to the others; a "dialog" form pops up and blocks the
    // rest of the app until it is closed. Events of such a form: opened(data), closing(), closed(result).
    bool isPage(const QString &name) const { return m_project.isPage(name); }
    // Opens the form as a dialog and waits. Returns what closeForm() was given, or an invalid
    // value when the person closed it with Esc, the X or a Cancel button. Headless: the next queued answer.
    QVariant openDialog(const QString &name, const QVariant &data = QVariant());
    // Opens the form next to the other windows, or brings it to the front; does not wait.
    bool openWindow(const QString &name, const QVariant &data = QVariant());
    // Closes a window or dialog; without a name the one whose code is running (else the top dialog).
    bool closeForm(const QVariant &result = QVariant(), const QString &name = QString());
    void keepOpen() { m_keepOpen = true; }       // in a closing handler (or the click of a closeForm button): do not close
    bool isFormOpen(const QString &name) const;
    QStringList openForms() const;               // names of the open windows and dialogs, in the order they were opened
    bool setFormTitle(const QString &name, const QString &title);
    QString formTitle(const QString &name) const;
    // Closes every window and dialog. ask = run the closing handlers; false when one of them wants to stay.
    bool closeWindows(bool ask = false);
    QWidget *formWindow(const QString &name) const;                // the window of an open window or dialog
    // Code or a dialog of the app is running: stop() must wait (quit() does that).
    bool isBusy() const;
    // Fits a form into a window larger than it was designed: columns widen, tables, charts and lists also
    // get taller; forms without any of those (a sign-in box...) are centred. Scripts keep seeing the designed
    // positions and sizes.
    void fitForm(const QString &name, const QSize &available);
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
    QWidget *dialogParent() const;        // the top dialog, the window in use, or the main window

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
    QString scanQr(const QString &title = QString());      // a window with the QR scanner; "" = cancelled
    bool exportExcel(const QStringList &tables, const QString &sql, const QString &path, QString *error = 0);
    void showReport(const ReportBuilder &report);
    QString lastReportHtml() const { return m_lastReportHtml; }
    ReportBuilder &report() { return m_report; }

    QStringList outputLog() const { return m_log; }

    // ---- Sign-in (see auth.h). With project().loginRequired only the login form opens until
    // someone signs in; forms can be limited to roles (FormModel::roles).
    bool loginRequired() const { return m_project.loginRequired; }
    QString loginForm() const { return m_loginForm; }
    bool isSignedIn() const { return m_user.isValid(); }
    bool isLocked() const { return m_project.loginRequired && !m_user.isValid(); }   // nothing but the login form
    Auth::User currentUser() const { return m_user; }
    bool hasRole(const QString &role) const;
    bool canOpenForm(const QString &name, QString *why = 0) const;
    QStringList openableForms() const;   // the forms the current user may open (login form excluded once signed in)
    bool login(const QString &user, const QString &password, QString *error = 0);
    // A new account from the login screen: the first administrator of an app without users, or
    // a self sign-up when the app allows it. Signs the new user in.
    bool createAccount(const QString &user, const QString &password, const QString &confirm, const QString &fullName, QString *error = 0);
    bool changePassword(const QString &current, const QString &password, const QString &confirm, QString *error = 0);
    void logout(const QString &reason = QString());
    bool promptChangePassword(bool forced = false);   // the Change password dialog (not in headless mode)
    int userCount();

    // Face and fingerprint (LLM edition; see facesession.h and winhello.h). Offered when a Login Panel
    // has faceSignIn / fingerprintSignIn turned on. A person sets them up after signing in with the
    // password; it works on the PC where it was set up.
    bool keyOffered(Auth::KeyKind kind) const;
    bool hasKey(Auth::KeyKind kind, const QString &user = QString());     // empty = the signed-in user
    QString keyProblem(Auth::KeyKind kind) const;                         // why this PC cannot do it, empty = it can
    bool loginWithKey(Auth::KeyKind kind, QString *error = 0);            // opens the camera or the Windows prompt
    bool setUpKey(Auth::KeyKind kind, QWidget *parent = 0, QString *error = 0);
    bool removeKey(Auth::KeyKind kind);
    // The "Face and fingerprint sign-in" window. passwordKnown: the person has just typed it (new account).
    void promptSignInKeys(bool passwordKnown = false);
    // Tests answer in place of the camera window.
    typedef std::function<Face::State(const Face::Session &session, const QString &title, QWidget *parent)> FaceAsker;
    void setFaceAsker(const FaceAsker &asker) { m_faceAsker = asker; }

signals:
    void authChanged();                     // signed in, signed out or changed user
    void passwordChangeRequired();          // the signed-in user must choose a new password
    void output(const QString &text, bool isError);
    void statusMessage(const QString &text);
    void formChanged(const QString &name);
    void quitRequested();
    void historyChanged();
    void pageTitleChanged(const QString &form);
    void reportShown(const QString &html);

private:
    void buildForms();
    void placeForm(const QString &name);
    void connectEvents(QWidget *w, const WidgetItem &item);
    void connectModernEvents(QWidget *w, const QString &name);
    void dispatch(const QString &widget, const QString &event, const QVariantList &args = QVariantList());
    void runBuiltinAction(QWidget *w, const WidgetItem &item);
    void prepareLogin();
    bool enter(const Auth::LoginResult &r, QString *error);
    void updateSecurityWidgets();
    QString homeForm() const;
    friend class FormWindow;
    FormWindow *windowOf(const QString &name) const;               // made when the form is opened for the first time
    FormWindow *prepareWindow(const QString &name, const char *what);
    void askToClose(FormWindow *w);                                // Esc, the X, a Cancel button
    void finishWindow(FormWindow *w, const QVariant &result);
    QString formOfWidget(const QString &widget) const;
    void tryQuit();
    void closeByButton(QWidget *button, const QString &name);

    Project m_project;
    Database *m_db;
    DataBinder *m_binder = 0;
    ScriptHost *m_scripts = 0;
    QHash<QString, QPointer<QWidget> > m_widgets;     // lower-case name -> widget
    QHash<QString, WidgetItem> m_items;               // lower-case name -> item
    QList<QPair<QString, QPointer<QWidget> > > m_forms;
    QHash<QString, QSize> m_formRoom;                 // lower-case form name -> size of the window area it is shown in
    QString m_currentForm;
    bool m_headless = false;
    QQueue<QVariant> m_answers;
    QPointer<QWidget> m_dialogParent;
    ReportBuilder m_report;
    QString m_lastReportHtml;
    QStringList m_log;
    bool m_started = false;
    Auth::User m_user;
    QString m_loginForm;
    FaceAsker m_faceAsker;
    bool m_askingKey = false;
    QHash<QString, QPointer<FormWindow> > m_windows;   // lower-case form name -> its window
    QStringList m_openForms;                           // open windows and dialogs, the newest last
    QStringList m_eventForms;                          // forms whose handlers are running, the newest last
    QString m_lastEventForm;
    bool m_keepOpen = false;
    struct Visit { QString form; QVariant data; };
    QList<Visit> m_history;
    int m_historyAt = -1;
    int historyIndex(int steps) const;
    bool m_quitting = false;
    int m_busy = 0;                                    // handlers and dialogs that are running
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
    void onAuthChanged();
    void changePassword(bool forced = false);
    void manageUsers();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    void rebuildTabs();
    NavBar *m_nav = 0;                   // sidebar, menu bar, or only Back and Forward
    void updateHistory();
    QStringList m_pages;                 // form of each page of m_stack
    AppRuntime *m_runtime;
    QStringList m_tabForms;              // form of each tab
    QList<QAction *> m_dataActions;      // need a signed-in user when the app requires sign-in
    QMenu *m_accountMenu = 0;
    QTimer *m_idle = 0;
    QStackedWidget *m_stack;
    QTabBar *m_tabs;
    QPlainTextEdit *m_console;
    QDockWidget *m_consoleDock;
    QDockWidget *m_aiDock = 0;

public:
    // The AI assistant panel (created on first use); 0 when the app does not offer it.
    AiPanel *aiPanel(bool create = false);
    NavBar *navigation() const { return m_nav; }
    // A picture of the main window with the app's open windows and dialogs in front of it (screenshots, checks).
    QImage picture();
};

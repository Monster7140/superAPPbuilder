#pragma once
#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QString>
#include <QVariantMap>

struct WidgetItem {
    QString id;             // stable unique id
    QString type;           // registry type id, e.g. "DataGrid"
    QString name;           // unique object name used by scripts
    QRect geometry;
    QVariantMap props;
    QVariant prop(const QString &key, const QVariant &def = QVariant()) const;
    QJsonObject toJson() const;
    static WidgetItem fromJson(const QJsonObject &o);
};

struct FormModel {
    QString name = QStringLiteral("MainForm");
    QString title = QStringLiteral("Main");
    int width = 900;
    int height = 600;
    QString background;
    // Sign-in: comma-separated roles that may open this form ("admin, manager"); empty = every
    // signed-in user (or everybody when the app does not require sign-in). Admins open every form.
    QString roles;
    // How the form opens: "page" (a page of the main window), "window" (a window of its own that stays
    // open next to the others) or "dialog" (a pop-up window that must be answered first).
    QString opensAs = QStringLiteral("page");
    bool resizable = true;         // windows and dialogs: the user may change the size
    QString acceptButton;          // windows and dialogs: the button that Enter presses
    QString cancelButton;          // windows and dialogs: the button that Esc presses; empty = Esc closes a dialog
    // Guide lines of the designer (pixels from the left / top edge); not shown in the running app.
    QList<int> guidesX, guidesY;
    QList<WidgetItem> widgets;     // z-order = list order (last is on top)
    int indexOf(const QString &id) const;
    WidgetItem *find(const QString &id);
    WidgetItem *findByName(const QString &name);   // case-insensitive
    QJsonObject toJson() const;
    static FormModel fromJson(const QJsonObject &o);
    bool isPage() const { return opensAs != QLatin1String("window") && opensAs != QLatin1String("dialog"); }
    static QStringList openModes();                        // page, window, dialog
    static QString openMode(const QString &text);          // any spelling -> one of openModes()
    // The entry of the form in the sidebar / menu of the app
    QString icon;
    QString menuGroup;             // heading in the sidebar, drop-down menu in the menu; empty = top level
    QString inMenu;                // "" = pages yes, windows and dialogs no; "yes"; "no"
    bool isInMenu() const { return inMenu.isEmpty() ? isPage() : inMenu == QLatin1String("yes"); }
};

struct ScriptModule {
    QString name = QStringLiteral("Main");
    QString language = QStringLiteral("javascript");   // javascript, python, vba, csharp, java, cpp, r
    QString code;
    QJsonObject toJson() const;
    static ScriptModule fromJson(const QJsonObject &o);
};

class Project {
public:
    QString name = QStringLiteral("My App");
    QString version = QStringLiteral("1.0");
    QString author;
    QString database;          // path of the SQLite file, relative to the project file when possible
    QString startForm;
    // How people move between the pages: "tabs", "sidebar", "menu" (a bar at the top whose groups are
    // drop-down menus) or "none" (only the app's own buttons and code).
    QString navigation = QStringLiteral("tabs");
    bool historyButtons = false;       // Back and Forward next to the navigation
    QString navigationColor;           // accent of the sidebar / menu; empty = the theme's
    bool stretchForms = true;    // forms fill a window larger than their designed size
    bool showConsole = false;
    bool aiAssistant = true;     // offer the offline AI data assistant when the AI pack is available
    // Sign-in (see auth.h): when required, only the login form can be seen until someone signs in.
    bool loginRequired = false;
    QString loginForm;           // the form with the Login Panel; empty = a built-in sign-in screen
    int minPasswordLength = 8;
    bool allowSignUp = false;    // people may create their own account on the login screen
    QString signUpRole = QStringLiteral("user");
    int autoSignOutMinutes = 0;  // sign out after this many minutes without input; 0 = never
    QList<FormModel> forms;
    QList<ScriptModule> scripts;

    QString filePath;          // not serialized

    Project();
    static Project createDefault();

    QJsonObject toJson() const;
    QByteArray toBytes() const;
    static Project fromJson(const QJsonObject &o);
    static bool fromBytes(const QByteArray &bytes, Project &out, QString *error = 0);
    bool save(const QString &path, QString *error = 0);
    static bool load(const QString &path, Project &out, QString *error = 0);

    QString databasePath() const;              // absolute
    void setDatabasePath(const QString &abs);  // stores relative when possible

    FormModel *form(const QString &name);
    // The form opens in the main window: a page, the login form, or the start form when there is no page at all.
    bool isPage(const QString &formName) const;
    QString firstPage() const;                 // the start form, or the first page when the start form is not one
    const WidgetItem *findWidgetByName(const QString &name, QString *formName = 0) const;
    QStringList widgetNames() const;
    bool hasWidget(const QString &type) const;   // a widget of this type on any form
    // The offline AI pack is needed: the AI setting is on, or a form has an AI Assistant widget.
    bool usesAi() const { return aiAssistant || hasWidget(QStringLiteral("AiAssistant")); }
    // The tables of `all` that the app's forms and scripts use (bindings, queries, code); all when none is named.
    QStringList dataTables(const QStringList &all) const;
    // The roles named by the forms' access lists (plus admin and user).
    QStringList roles() const;
    QString uniqueWidgetName(const QString &type) const;
    QString uniqueFormName(const QString &base = QStringLiteral("Form")) const;
    static QString newId();
    static QStringList navigations();          // tabs, sidebar, menu, none
    static QStringList languages();            // ids
    static QString languageLabel(const QString &id);
};

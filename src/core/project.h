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
    QList<WidgetItem> widgets;     // z-order = list order (last is on top)
    int indexOf(const QString &id) const;
    WidgetItem *find(const QString &id);
    WidgetItem *findByName(const QString &name);   // case-insensitive
    QJsonObject toJson() const;
    static FormModel fromJson(const QJsonObject &o);
};

struct ScriptModule {
    QString name = QStringLiteral("Main");
    QString language = QStringLiteral("javascript");   // javascript, python, vba, csharp, java, cpp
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
    bool showFormTabs = true;
    bool showConsole = false;
    bool aiAssistant = true;     // offer the offline AI data assistant when the AI pack is available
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
    const WidgetItem *findWidgetByName(const QString &name, QString *formName = 0) const;
    QStringList widgetNames() const;
    bool hasWidget(const QString &type) const;   // a widget of this type on any form
    // The offline AI pack is needed: the AI setting is on, or a form has an AI Assistant widget.
    bool usesAi() const { return aiAssistant || hasWidget(QStringLiteral("AiAssistant")); }
    // The tables of `all` that the app's forms and scripts use (bindings, queries, code); all when none is named.
    QStringList dataTables(const QStringList &all) const;
    QString uniqueWidgetName(const QString &type) const;
    QString uniqueFormName(const QString &base = QStringLiteral("Form")) const;
    static QString newId();
    static QStringList languages();            // ids
    static QString languageLabel(const QString &id);
};

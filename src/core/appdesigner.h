#pragma once
// AI app designer: builds and changes forms from plain-language requests ("a form to add new
// customers with name and city, and a list of them below"), for people who do not program.
//
// With the offline AI pack (see aiassistant.h; the same llama-server engine and settings as the
// data assistant) a local model writes an app spec (appspec.h), forced into the spec's JSON schema
// by a grammar. Without a model (weak PC, AI turned off, no AI pack) the built-in planner below
// understands the common requests itself. Either way the spec is checked and repaired against the
// real widgets, tables and columns by AppSpec::compile(), so the result always works.
#include "appspec.h"
#include "aiassistant.h"

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>

class Database;

struct DesignResult {
    bool ok = false;
    QString request;
    QString reply;                 // what the designer says to the user
    QStringList understood;        // spelling it fixed: "custmer -> Customers"
    AppSpec::Compiled compiled;    // the form, its code and the repaired spec
    QString engine;                // "ai" (local model) or "builtin" (planner)
    QString note;                  // e.g. why the built-in planner was used instead of the model
    double seconds = 0;
    bool offTopic = false;         // the request was not about designing the app, so it was refused
};

namespace AppPlanner {
// The reason a request is not about designing this app's forms ("what's the news", "tell me a joke"),
// or empty when it is. vocabulary: the data's names (see AiCatalog). Needs no model.
QString offTopicReason(const QString &request, const QHash<QString, AiText::Correction> &vocabulary);
// Builds a new spec from a request, or changes `current` when it is not empty.
// reply: one friendly sentence; understood: spelling fixes. Needs no model.
QJsonObject plan(const QString &request, const QJsonObject &current, Database *db, const Project &project,
                 QString *reply, QStringList *understood);
// Example requests that fit the data (shown as buttons for people who do not know what to ask).
QStringList examples(Database *db);
}

// Command line ("--ai-design project.sgab request [request ...]"): one conversation, each argument is
// the next message ("--new" starts a new form). Prints one JSON line per answer. Exit code 0 when every
// request gave a working form; with requireModel, also when the local model (not the planner) made them.
int aiDesignCommandLine(Database &db, const Project &project, const QStringList &requests, bool requireModel);
// "--ai-dataset data.db|project.sgab requests.jsonl": the exact prompts of the specialized models (training data).
int aiDatasetCommandLine(Database &db, const Project &project, const QString &inFile);

class AppDesigner : public QObject {
    Q_OBJECT
public:
    explicit AppDesigner(Database *db, QObject *parent = 0);

    void setDatabase(Database *db) { m_db = db; m_catalogValid = false; }
    void setProject(const Project *p) { m_project = p; }
    // Start a conversation: about a new form (empty spec) or about an existing form.
    void start(const QJsonObject &spec = QJsonObject(), const QString &formName = QString());
    QJsonObject currentSpec() const { return m_spec; }
    QString formName() const { return m_formName; }
    const QList<DesignResult> &history() const { return m_history; }
    bool undoLast();               // back to the spec before the last request

    // Which engine: the local model when the AI pack is usable and allowed, else the built-in planner.
    void setSetup(const AiSetup &s) { m_setup = s; }
    const AiSetup &setup() const { return m_setup; }
    void setUseModel(bool on) { m_useModel = on; }
    bool modelAvailable() const { return m_useModel && runSetup().usable(); }
    // The setup the designer runs: the specialized designer model when installed, else the general model.
    AiSetup runSetup() const { return m_setup.forRole(QStringLiteral("designer")); }
    // Short prompts in the format the specialized designer model was trained on.
    bool specializedPrompts() const { return m_forceSpecialized || runSetup().model.role == QLatin1String("designer"); }
    void setForceSpecializedPrompts(bool on) { m_forceSpecialized = on; }
    // Sets the form the next request changes, as if it came from an earlier answer ("--ai-dataset").
    void setCurrentSpec(const QJsonObject &spec, const QString &formName) { m_spec = spec; m_formName = formName; }
    void setEngine(AiEngine *e) { m_engine = e; }

    DesignResult request(const QString &text);

    // The messages sent to the model (for tests and the "how it works" view).
    QJsonArray modelMessages(const QString &text, const QJsonObject &draft = QJsonObject());
    // Adds to the model's spec the parts the request asked for that the model left out (taken from
    // the built-in planner's draft). Returns what was added, in plain words.
    // previous: the form before the request, so changes the rules made to it are carried over too.
    static QStringList complete(QJsonObject &spec, const QJsonObject &draft, const QJsonObject &previous = QJsonObject());

signals:
    void progress(const QString &text);

private:
    DesignResult viaModel(const QString &text, QString *error);
    const AiCatalog &catalog();

    QPointer<Database> m_db;
    const Project *m_project = 0;
    Project m_emptyProject;
    QJsonObject m_spec;
    QString m_formName;
    QList<QJsonObject> m_specHistory;
    QList<DesignResult> m_history;
    AiSetup m_setup;
    bool m_useModel = true;
    bool m_forceSpecialized = false;
    AiEngine *m_engine = 0;
    AiCatalog m_catalog;
    bool m_catalogValid = false;
};

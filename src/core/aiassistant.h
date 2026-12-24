#pragma once
// Offline AI data assistant.
//
// Users ask questions about their imported Excel / SQLite data in plain (even misspelled) words.
// A small local language model, run by llama.cpp's llama-server on this PC (127.0.0.1 only, no
// internet), turns the question into ONE read-only SQL query or picks a table to analyze. The app
// runs the query itself, so every number shown comes from SQLite; the model only explains the
// result, and every number in its explanation is checked against the result before it is shown.
// Questions that are not about the data are refused, and questions the data cannot answer get a
// clear alert. The assistant is optional: on PCs that are too weak, or when the AI pack (engine +
// model) is missing, the rest of the app works as before.
#include "analyzer.h"
#include "database.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariant>

class QProcess;
class QNetworkAccessManager;

struct AiHardware {
    qint64 totalRamMB = 0;
    qint64 freeRamMB = 0;
    int cores = 1;
    bool avx2 = false;
    QString cpu;
    static AiHardware detect();   // SGAB_AI_FAKE_RAM_MB / SGAB_AI_FAKE_CORES override (tests, demos)
    QString describe() const;
};

struct AiModelInfo {
    QString path;
    QString name;          // friendly name from the file name
    qint64 sizeMB = 0;
    qint64 needRamMB = 0;  // RAM this PC should have to run it comfortably
    int needCores = 1;     // CPU threads it needs to answer in reasonable time (bigger models need more)
    bool needAvx2 = false;
    QStringList files;     // every file of the model: just path, or all parts of a split model (-00001-of-0000N.gguf)
    // "designer" or "analyst": a small model trained for that one job (sgab-designer-*.gguf, sgab-analyst-*.gguf);
    // empty for a general model. The app writes shorter prompts for them, in the format they were trained on.
    QString role;
    bool isValid() const { return !path.isEmpty(); }
};

// What the assistant can use on this PC: hardware, engine program, models, and the verdict.
struct AiSetup {
    enum Support { Ready, Slow, TooWeak, NoEngine, NoModel, Disabled };
    AiHardware hw;
    QString serverProgram;          // llama-server executable
    QString unrunnableServer;       // a llama-server that this PC cannot start (64-bit engine on 32-bit Windows)
    QStringList serverPrefixArgs;   // arguments put before the normal ones (tests run a mock server via python)
    QList<AiModelInfo> models;      // every model found, smallest first
    QStringList incomplete;         // split models with parts missing (named in the message)
    AiModelInfo model;              // the one chosen for this PC
    AiModelInfo designerModel;      // the specialized model of the AI app designer, if installed
    AiModelInfo analystModel;       // the specialized model of the AI data assistant, if installed
    Support support = NoEngine;
    QString message;                // plain-language explanation for the user
    bool usable() const { return support == Ready || support == Slow; }
    bool specialized() const { return !model.role.isEmpty(); }
    // The setup for one job ("designer" or "analyst"): its specialized model when one is installed, fits the
    // PC and is not turned off; otherwise this setup (the general model) unchanged.
    AiSetup forRole(const QString &role) const;

    static QStringList searchDirs();          // where the AI pack is looked for
    static AiSetup detect();                  // full detection, honours the user's settings
    static void choose(AiSetup &s);           // picks the model + verdict from hw/models (unit tested)
    static AiModelInfo modelInfo(const QString &ggufPath);
    static qint64 neededRamMB(qint64 modelSizeMB);
    static int neededCores(qint64 modelSizeMB);   // 4B-class models want 6 threads, 9B-class 8 (and AVX2)
    static bool fitsHardware(const AiModelInfo &m, const AiHardware &hw);
    static bool userEnabled();                // QSettings ai/enabled (default on)
    static void setUserEnabled(bool on);
    static QString preferredModel();          // QSettings ai/model (empty = automatic)
    static void setPreferredModel(const QString &path);
    static bool specializedEnabled();         // QSettings ai/specialized (default on); SGAB_AI_GENERAL=1 turns it off
    static void setSpecializedEnabled(bool on);
    static QString roleOfFile(const QString &fileName);   // "designer", "analyst" or empty
    static QString aiPackDir();               // the folder that holds the AI pack (first found), or empty
};

// Runs llama-server as a child process bound to 127.0.0.1 and talks to its OpenAI-style API.
class AiEngine : public QObject {
    Q_OBJECT
public:
    explicit AiEngine(QObject *parent = 0);
    ~AiEngine();
    static AiEngine *shared();     // one engine per process, stopped at exit

    bool isRunning() const;
    QString modelPath() const { return m_model; }
    // Starts (or reuses) the server for this setup; waits until the model is loaded.
    bool ensureStarted(const AiSetup &setup, QString *error, int timeoutMs = 180000);
    void stop();
    // One chat completion. schema: JSON schema the answer must follow (empty = free text).
    // Returns the message content, or an empty string and *error.
    QString chat(const QJsonArray &messages, const QJsonObject &schema, int maxTokens, QString *error, int timeoutMs = 240000);
    // The same with the schema as JSON text: its key order is kept, and the grammar makes the model write
    // the keys in that order (QJsonObject would sort them).
    QString chat(const QJsonArray &messages, const QByteArray &schemaJson, int maxTokens, QString *error, int timeoutMs = 240000);
    QString log() const { return m_log; }

signals:
    void status(const QString &text);

private:
    QByteArray httpGet(const QString &path, int *code, int timeoutMs);
    QByteArray httpPost(const QString &path, const QByteArray &body, int *code, int timeoutMs, QString *netError);

    QProcess *m_proc = 0;
    QNetworkAccessManager *m_net = 0;
    QString m_model;
    QString m_program;
    int m_port = 0;
    QString m_key;
    QString m_log;
};

// Small text helpers, kept separate so they can be unit tested without a model.
namespace AiText {
int editDistance(const QString &a, const QString &b);   // optimal string alignment (transpositions count 1)
QStringList words(const QString &text);                 // lower-case words of letters/digits

struct Correction {
    QString from;       // what the user typed
    QString to;         // the name or value in the data
    QString kind;       // "table", "column", "value", "word"
    QString where;      // "Sales.Region" for values and columns
};
// Maps misspelled words of the question to table, column and value names of the data.
QList<Correction> corrections(const QString &question, const QHash<QString, Correction> &vocabulary);
QString applyCorrections(const QString &question, const QList<Correction> &fixes);

// True when the question shares nothing with the data and has no data-question words
// ("write a poem", "who is the president"). The model makes the final call otherwise.
bool clearlyOffTopic(const QString &question, const QHash<QString, Correction> &vocabulary);

// The subject of a question that is outside the app's field ("news", "weather", "poem", "football"),
// or empty. Words the data itself uses (a column or a value) never count.
QString offLimitsSubject(const QString &text, const QHash<QString, Correction> &vocabulary);

// Cleans the model's SQL: strips code fences and trailing ';'. Returns empty + error when it is not
// exactly one read-only SELECT / WITH statement.
QString safeSql(const QString &sql, QString *error);

// Numbers written in a text ("1,234.5", "12%", "3.2k", "-7").
QList<double> numbersIn(const QString &text, QStringList *raw = 0);
// True when every number in text matches one of the allowed values (within the rounding the text uses).
bool numbersGrounded(const QString &text, const QList<double> &allowed, QStringList *unsupported = 0);
QString formatValue(const QVariant &v);
}

// What the data looks like, written for the model (tables, columns, types, ranges, sample values).
struct AiCatalog {
    QString text;                                   // compact description for the prompt
    QHash<QString, AiText::Correction> vocabulary;  // lower-case word/name -> canonical name
    QStringList tables;
    QHash<QString, QStringList> textValues;         // "Table.Column" -> distinct values (small sets only)
    static AiCatalog build(Database &db, int maxTables = 30, const QStringList &only = QStringList());
};

// A ready-made analysis the user can pick instead of typing a question ("Find red flags").
// Every number in its result comes from SQL queries and the analyzer; the model only writes the summary.
struct AiAction {
    // report, redflags, critical, recommend, top, bottom, trend, issues
    QString kind;
    QString table;
    QString column;   // issues: the column checked; top/bottom: the group column; trend: the date column
    QString value;    // top/bottom/trend: the number column
    QString label;    // chip text
    QString hint;     // tooltip
    bool isValid() const { return !kind.isEmpty(); }
    QString key() const;                        // "redflags|Sales||" (for links in the chat)
    static AiAction fromKey(const QString &key);
};

// One finding of the red-flag check: level 3 = critical, 2 = warning, 1 = worth knowing.
struct AiFinding {
    int level = 1;
    QString area;      // "Data quality", "Performance", "Trend", "Targets"
    QString column;
    QString text;      // what was found, with the numbers from the data
    QString action;    // what to do about it
};

struct AiAnswer {
    enum Status { Answered, NoRows, OffTopic, Unanswerable, Clarify, NoData, Error };
    Status status = Error;
    QString question;
    QString understood;      // the question as the assistant understood it (spelling fixed)
    QStringList corrections; // "regoin -> Region"
    QString text;            // the answer, or the reason of the alert
    QString sql;
    QString table;           // analysis answers: the table analyzed
    QueryResult result;      // the rows behind the answer
    bool verified = false;   // every number in text was found in the result
    QString note;            // extra information (e.g. why the explanation was replaced)
    double seconds = 0;
    QString action;          // the action kind when the answer came from an action
    QString title;           // action answers: a title for the report
    QString html;            // action answers: the report as HTML (the text holds the same as plain text)
    QList<AiAction> next;    // actions worth doing next
    bool isAlert() const { return status != Answered; }
    QString statusName() const;
    QVariantMap toMap() const;
};

// Command line: prints the AI setup of this PC and the answers to questions as JSON (one per line).
// Used by "--ai-ask" in the builder and in exported apps (CI tests on clean PCs). Returns the exit code.
int aiCommandLine(Database &db, const QStringList &questions, const QStringList &scope = QStringList());

#ifdef SGAB_NO_LLM
#include <QSharedPointer>
struct SmPlan;   // no-llm-edition/src/smartengine.h
#endif

class AiAssistant : public QObject {
    Q_OBJECT
public:
    explicit AiAssistant(Database *db, QObject *parent = 0);
    void setDatabase(Database *db) { m_db = db; m_catalogValid = false; m_analyses.clear(); m_findings.clear(); }
    void setSetup(const AiSetup &s) { m_setup = s; }
    const AiSetup &setup() const { return m_setup; }
    void setEngine(AiEngine *e) { m_engine = e; }
    // Limits the assistant to these tables (an AI Assistant widget uses the tables of its app); empty = all.
    void setScope(const QStringList &tables) { m_scope = tables; invalidateCatalog(); }
    QStringList scope() const { return m_scope; }
    void invalidateCatalog() { m_catalogValid = false; m_analyses.clear(); m_findings.clear(); }
    const AiCatalog &catalog();

    // Answers one question (blocks with a local event loop, so the UI stays responsive).
    AiAnswer ask(const QString &question);
    // Questions suggested to the user, built from the data (no model needed).
    QStringList suggestions();

    // Ready-made analyses for the loaded data, best first (no model needed).
    QList<AiAction> actions(int max = 12);
    // Runs an action: the findings come from SQL and the analyzer, so it works without the model;
    // with the model, a short summary is added (its numbers checked against the findings).
    AiAnswer runAction(const AiAction &action);
    // A typed request that means an action ("find red flags", "critical issues in sales"), or none.
    AiAction actionFor(const QString &question);

    // The prompts, as sent to the model (public for "--ai-dataset", which writes training data in exactly
    // the format the app uses). specialized = the short format of the analyst model.
    bool specializedPrompts() const;
    void setForceSpecializedPrompts(bool on) { m_forceSpecialized = on; }
    QJsonArray planMessages(const QString &question, const QString &understood, const QList<AiText::Correction> &fixes,
                            const QString &previousSql, const QString &previousError);
    QJsonArray explainMessages(const QString &question, const QString &context) const;
    QJsonArray summarizeMessages(const QString &what, const QStringList &facts) const;
    static QString resultContext(const QString &sql, const QueryResult &r);
    QStringList analysisFacts(const QString &table);
    QueryResult runQuery(const QString &sql) { return runSql(sql); }
    // what the last action asked the model to summarize (also without a model)
    QString lastSummaryWhat() const { return m_lastSummaryWhat; }
    QStringList lastSummaryFacts() const { return m_lastSummaryFacts; }
    AiSetup runSetup() const { return m_setup.forRole(QStringLiteral("analyst")); }

    // Corrects misspelled names and text values of a query; names the read tables do not have go to unknown.
    QString fixSqlValues(const QString &sql, const QList<AiText::Correction> &questionFixes, QStringList *fixes, QStringList *unknown);
signals:
    void progress(const QString &text);

private:
    AiAnswer askInner(const QString &question);
    QJsonObject plan(const QString &question, const QString &understood, const QList<AiText::Correction> &fixes,
                     const QString &previousSql, const QString &previousError, QString *error);
    QString explain(const QString &question, const QString &context, QString *error);
    QueryResult runSql(const QString &sql);
    AiAnswer runActionInner(const AiAction &action);
    const TableAnalysis &analysis(const QString &table);
    QString summarize(const QString &what, const QStringList &facts, QString *error);
#ifdef SGAB_NO_LLM
    // the no-LLM edition: questions are answered by the built-in analysis engine (no model)
    AiAnswer askBuiltIn(AiAnswer a);
    QSharedPointer<SmPlan> m_lastPlan;   // for follow-up questions ("and in the west?")
#endif

    QPointer<Database> m_db;
    AiSetup m_setup;
    AiEngine *m_engine = 0;
    AiCatalog m_catalog;
    bool m_catalogValid = false;
    QStringList m_scope;
    QHash<QString, TableAnalysis> m_analyses;
    QHash<QString, QList<AiFinding> > m_findings;
    bool m_forceSpecialized = false;
    QString m_lastSummaryWhat;
    QStringList m_lastSummaryFacts;
public:
    const QList<AiFinding> &findings(const QString &table);   // the red-flag check of a table (cached)
};

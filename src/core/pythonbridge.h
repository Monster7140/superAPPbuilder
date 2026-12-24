#pragma once
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QQueue>
#include <QStringList>
#include <QVariant>

class QObject;

// Runs Python modules in a local Python 3 interpreter (no network, no pip packages needed).
// Protocol: JSON lines over stdin/stdout. Python calls the app API synchronously through
// {"type":"call"} messages that the host answers; the host sends {"type":"event"} messages
// to run handlers and receives {"type":"done"}.
class PythonBridge : public QObject {
    Q_OBJECT
public:
    // resolver maps a target ("app", "db", "excel", "analysis", "report", "auth", "qr", "w:<name>") to the API object.
    typedef QObject *(*Resolver)(void *ctx, const QString &target);

    explicit PythonBridge(QObject *parent = 0);
    ~PythonBridge();

    static QString findPython();
    static bool isAvailable() { return !findPython().isEmpty(); }

    void setResolver(Resolver r, void *ctx) { m_resolver = r; m_ctx = ctx; }
    // Calls into the JavaScript runtime for Python's js.<name>(...) (functions of the runtime
    // that VBA/C#/Java/C++ code uses, and the Excel sheet model).
    typedef bool (*JsCaller)(void *ctx, const QString &path, const QVariantList &args, QVariant *result, QString *error);
    void setJsCaller(JsCaller c) { m_jsCaller = c; }
    // modules: [{name, code}]; returns false when Python could not be started.
    bool start(const QVariantList &modules, const QStringList &widgetNames, QString *error = 0);
    void stop();
    bool isRunning() const;
    bool isReady() const { return m_ready; }
    QStringList handlers() const { return m_handlers; }

    void callHandler(const QString &name, const QVariantList &args);
    void execute(const QString &code);          // run code in the module namespace
    bool waitForIdle(int timeoutMs = 30000);   // processes events until the queue is drained
    bool waitForReady(int timeoutMs = 15000);

signals:
    void output(const QString &text, bool isError);
    void ready();

private slots:
    void onReadyRead();
    void onStdErr();
    void onFinished(int code, QProcess::ExitStatus status);

private:
    void send(const QVariantMap &msg);
    void handle(const QVariantMap &msg);
    void pump();

    QProcess *m_proc = 0;
    QByteArray m_buffer;
    Resolver m_resolver = 0;
    JsCaller m_jsCaller = 0;
    void *m_ctx = 0;
    bool m_ready = false;
    bool m_busy = false;
    QStringList m_handlers;
    QQueue<QVariantMap> m_queue;
    QString m_scriptPath;
};

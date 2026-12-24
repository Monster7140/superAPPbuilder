#include "pythonbridge.h"
#include "scriptapi.h"
#include "winarch.h"
#include "compat.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QThread>

PythonBridge::PythonBridge(QObject *parent) : QObject(parent) {}

PythonBridge::~PythonBridge()
{
    stop();
    if (!m_scriptPath.isEmpty()) QFile::remove(m_scriptPath);
}

// True if the program is a Python 3 (answer cached per path). PATH can hold an old Python 2 that
// should not be used: for example the MinGW kit of the Qt 5.9 installer ships one for its debugger,
// and Qt Creator puts that folder on PATH when it runs the app.
static bool isPython3(const QString &program)
{
    static QHash<QString, bool> cache;
    QHash<QString, bool>::const_iterator it = cache.constFind(program);
    if (it != cache.constEnd()) return it.value();
    QProcess p;
    p.start(program, QStringList() << QStringLiteral("-c") << QStringLiteral("import sys; print(sys.version_info[0])"));
    bool ok = false;
    if (p.waitForStarted(5000) && p.waitForFinished(10000))
        ok = p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0 && p.readAllStandardOutput().trimmed() == "3";
    else
        p.kill();
    cache.insert(program, ok);
    return ok;
}

QString PythonBridge::findPython()
{
    QString env = QProcessEnvironment::systemEnvironment().value(QStringLiteral("SGAB_PYTHON"));
    if (!env.isEmpty() && QFile::exists(env)) return env;
    // A Python shipped next to the app (e.g. python\python.exe from the embeddable package) wins.
    // A 64-bit Python (e.g. the portable one shipped with the 64-bit build) cannot start on 32-bit
    // Windows: such a copy is skipped and the next Python found is used.
    QDir appDir(QCoreApplication::applicationDirPath());
    const char *bundled[] = {"python/python.exe", "python/python3", "python/bin/python3", "python3.exe", 0};
    for (int i = 0; bundled[i]; ++i)
        if (QFile::exists(appDir.filePath(QLatin1String(bundled[i]))) && WinArch::canRun(appDir.filePath(QLatin1String(bundled[i]))))
            return appDir.filePath(QLatin1String(bundled[i]));
    // every folder on PATH, in order: the first Python 3 this PC can start
    const QStringList path = QString::fromLocal8Bit(qgetenv("PATH")).split(QDir::listSeparator(), SGAB_SKIP_EMPTY);
    const char *names[] = {"python3", "python", "py", 0};
    for (int i = 0; names[i]; ++i) {
        foreach (const QString &dir, path) {
            const QString p = QStandardPaths::findExecutable(QLatin1String(names[i]), QStringList() << dir);
            if (p.isEmpty() || p.contains(QLatin1String("WindowsApps"), Qt::CaseInsensitive)) continue;
            if (WinArch::canRun(p) && isPython3(p)) return p;
        }
    }
    return QString();
}

bool PythonBridge::start(const QVariantList &modules, const QStringList &widgetNames, QString *error, const QStringList &formNames)
{
    stop();
    QString python = findPython();
    if (python.isEmpty()) {
        if (error) *error = QStringLiteral("Python 3 was not found. Install Python 3 (offline installer is fine), put it on PATH, "
                                           "set SGAB_PYTHON, or place an embeddable Python in a 'python' folder next to the app.");
        return false;
    }
    QFile res(QStringLiteral(":/sgab/sgab_bridge.py"));
    if (!res.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("Bridge script missing"); return false; }
    if (m_scriptPath.isEmpty()) {
        QTemporaryFile tmp(QDir::temp().filePath(QStringLiteral("sgab_bridge_XXXXXX.py")));
        tmp.setAutoRemove(false);
        if (!tmp.open()) { if (error) *error = QStringLiteral("Cannot write temporary bridge script"); return false; }
        tmp.write(res.readAll());
        m_scriptPath = tmp.fileName();
        tmp.close();
    }
    m_proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
    m_proc->setProcessEnvironment(env);
    connect(m_proc, SIGNAL(readyReadStandardOutput()), this, SLOT(onReadyRead()));
    connect(m_proc, SIGNAL(readyReadStandardError()), this, SLOT(onStdErr()));
    connect(m_proc, SIGNAL(finished(int,QProcess::ExitStatus)), this, SLOT(onFinished(int,QProcess::ExitStatus)));
    QStringList args;
    if (python.endsWith(QLatin1String("py")) || python.endsWith(QLatin1String("py.exe"))) args << QStringLiteral("-3");
    args << QStringLiteral("-u") << m_scriptPath;
    m_proc->start(python, args);
    if (!m_proc->waitForStarted(10000)) {
        if (error) *error = QStringLiteral("Could not start Python (%1): %2").arg(python, m_proc->errorString());
        delete m_proc;
        m_proc = 0;
        return false;
    }
    m_ready = false;   // until "ready"
    m_running = m_suspended = 0;
    QVariantMap init;
    init["type"] = QStringLiteral("init");
    init["modules"] = modules;
    init["widgets"] = widgetNames;
    init["forms"] = formNames;
    send(init);
    return true;
}

void PythonBridge::stop()
{
    if (!m_proc) return;
    if (m_proc->state() != QProcess::NotRunning) {
        QVariantMap msg;
        msg["type"] = QStringLiteral("stop");
        send(msg);
        if (!m_proc->waitForFinished(1500)) m_proc->kill();
        m_proc->waitForFinished(1000);
    }
    m_proc->deleteLater();
    m_proc = 0;
    m_ready = false;
    m_running = m_suspended = 0;
    m_queue.clear();
    m_calls.clear();
}

bool PythonBridge::isRunning() const
{
    return m_proc && m_proc->state() == QProcess::Running;
}

void PythonBridge::send(const QVariantMap &msg)
{
    if (!m_proc) return;
    QByteArray line = QJsonDocument(QJsonObject::fromVariantMap(msg)).toJson(QJsonDocument::Compact);
    line.append('\n');
    m_proc->write(line);
}

void PythonBridge::callHandler(const QString &name, const QVariantList &args)
{
    QVariantMap msg;
    msg["type"] = QStringLiteral("event");
    msg["handler"] = name;
    QVariantList clean;
    foreach (const QVariant &a, args) clean << ScriptApi::normalize(a);
    msg["args"] = clean;
    m_queue.enqueue(msg);
    pump();
}

void PythonBridge::execute(const QString &code)
{
    QVariantMap msg;
    msg["type"] = QStringLiteral("exec");
    msg["code"] = code;
    m_queue.enqueue(msg);
    pump();
}

void PythonBridge::pump()
{
    if (m_running > m_suspended || !m_ready || m_queue.isEmpty() || !isRunning()) return;
    ++m_running;
    send(m_queue.dequeue());
}

bool PythonBridge::suspend()
{
    if (m_inCall <= m_suspended) return false;
    ++m_suspended;
    pump();
    return true;
}

void PythonBridge::resume()
{
    if (m_suspended > 0) --m_suspended;
}

bool PythonBridge::waitForIdle(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while ((m_running > m_suspended || !m_queue.isEmpty()) && isRunning() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_proc) m_proc->waitForReadyRead(20);
    }
    return m_running <= m_suspended && m_queue.isEmpty();
}

bool PythonBridge::waitForReady(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (!m_ready && isRunning() && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_proc) m_proc->waitForReadyRead(20);
    }
    return m_ready;
}

void PythonBridge::onReadyRead()
{
    if (!m_proc) return;
    m_buffer += m_proc->readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (line.isEmpty()) continue;
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (doc.isObject()) handle(doc.object().toVariantMap());
        else emit output(QString::fromUtf8(line), false);
        if (!m_proc) return;
    }
}

void PythonBridge::handle(const QVariantMap &msg)
{
    const QString type = msg.value("type").toString();
    if (type == QLatin1String("print")) {
        emit output(msg.value("text").toString(), false);
    } else if (type == QLatin1String("error")) {
        QString text = QStringLiteral("Python error: ") + msg.value("message").toString();
        QString tb = msg.value("traceback").toString().trimmed();
        if (!tb.isEmpty()) text += '\n' + tb;
        emit output(text, true);
    } else if (type == QLatin1String("ready")) {
        m_handlers = msg.value("handlers").toStringList();
        m_ready = true;
        emit ready();
        pump();
    } else if (type == QLatin1String("done")) {
        if (m_running > 0) --m_running;
        pump();
    } else if (type == QLatin1String("call")) {
        // Not here: the process does not report new output while this slot runs, and a call can open a dialog
        m_calls.enqueue(msg);
        QMetaObject::invokeMethod(this, "answerCall", Qt::QueuedConnection);
    }
}

void PythonBridge::answerCall()
{
    if (m_calls.isEmpty() || !m_proc) return;
    const QVariantMap msg = m_calls.dequeue();
    const QPointer<PythonBridge> self(this);
    const QPointer<QProcess> process(m_proc);
    ++m_inCall;
    {
        QVariantMap reply;
        reply["type"] = QStringLiteral("result");
        reply["id"] = msg.value("id");
        QString target = msg.value("target").toString();
        QVariant result;
        QString error;
        QObject *obj = 0;
        if (target == QLatin1String("js")) {
            if (!m_jsCaller || !m_jsCaller(m_ctx, msg.value("method").toString(), msg.value("args").toList(), &result, &error)) {
                if (error.isEmpty()) error = QStringLiteral("The JavaScript runtime is not available");
            }
        } else if (!(obj = m_resolver ? m_resolver(m_ctx, target) : 0)) error = QStringLiteral("Unknown object '%1'").arg(target.startsWith(QLatin1String("w:")) ? target.mid(2) : target);
        else ScriptApi::invoke(obj, msg.value("method").toString(), msg.value("args").toList(), &result, &error);
        if (!error.isEmpty()) reply["error"] = error;
        else {
            // QJsonValue cannot hold every QVariant type; convert the odd ones.
            if (result.type() == QVariant::Date) result = result.toDate().toString(Qt::ISODate);
            else if (result.type() == QVariant::DateTime) result = result.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            else if (result.type() == QVariant::StringList) {
                QVariantList l;
                foreach (const QString &s, result.toStringList()) l << s;
                result = l;
            }
            reply["value"] = result;
        }
        if (!self) return;
        --m_inCall;
        if (process && process == m_proc) send(reply);
    }
}

void PythonBridge::onStdErr()
{
    if (!m_proc) return;
    QString text = QString::fromUtf8(m_proc->readAllStandardError()).trimmed();
    if (!text.isEmpty()) emit output(text, true);
}

void PythonBridge::onFinished(int code, QProcess::ExitStatus status)
{
    if (status == QProcess::CrashExit || code != 0) emit output(QStringLiteral("Python process ended (exit code %1)").arg(code), true);
    m_ready = false;
    m_running = m_suspended = 0;
}

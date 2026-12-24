#include "aiassistant.h"
#include "winarch.h"
#include "pythonbridge.h"
#include "analyzer.h"
#include "compat.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <cmath>

// helpers of the language-model path, unused in the no-LLM edition
#if defined(SGAB_NO_LLM) && defined(__GNUC__)
#define SGAB_LLM_ONLY __attribute__((unused))
#else
#define SGAB_LLM_ONLY
#endif

#ifdef Q_OS_WIN
#include <windows.h>
#include <intrin.h>
#include <immintrin.h>
#endif

#ifdef Q_OS_WIN
static const char *kExe = ".exe";
#else
static const char *kExe = "";
#endif

// ---------------------------------------------------------------- hardware

static bool cpuHasAvx2()
{
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int r[4];
    __cpuid(r, 1);
    const bool osxsave = (r[2] & (1 << 27)) != 0, avx = (r[2] & (1 << 28)) != 0;
    if (!osxsave || !avx) return false;
    if ((_xgetbv(0) & 6) != 6) return false;   // the OS saves the AVX registers
    __cpuidex(r, 7, 0);
    return (r[1] & (1 << 5)) != 0;
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2");
#else
    return true;   // ARM and others: llama.cpp has its own fast paths
#endif
}

AiHardware AiHardware::detect()
{
    AiHardware h;
    h.cores = qMax(1, QThread::idealThreadCount());
    h.avx2 = cpuHasAvx2();
#ifdef Q_OS_WIN
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        h.totalRamMB = qint64(ms.ullTotalPhys / 1048576ULL);
        h.freeRamMB = qint64(ms.ullAvailPhys / 1048576ULL);
    }
    QSettings reg(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"), QSettings::NativeFormat);
    h.cpu = reg.value(QStringLiteral("ProcessorNameString")).toString().simplified();
#else
    QFile mem(QStringLiteral("/proc/meminfo"));
    if (mem.open(QIODevice::ReadOnly)) {
        foreach (const QByteArray &line, mem.readAll().split('\n')) {
            QList<QByteArray> parts = line.simplified().split(' ');
            if (parts.size() < 2) continue;
            if (parts.at(0) == "MemTotal:") h.totalRamMB = parts.at(1).toLongLong() / 1024;
            else if (parts.at(0) == "MemAvailable:") h.freeRamMB = parts.at(1).toLongLong() / 1024;
        }
    }
    QFile cpu(QStringLiteral("/proc/cpuinfo"));
    if (cpu.open(QIODevice::ReadOnly)) {
        foreach (const QByteArray &line, cpu.readAll().split('\n'))
            if (line.startsWith("model name")) { h.cpu = QString::fromUtf8(line.mid(line.indexOf(':') + 1)).simplified(); break; }
    }
#endif
    bool ok = false;
    qint64 fake = qgetenv("SGAB_AI_FAKE_RAM_MB").toLongLong(&ok);
    if (ok && fake > 0) { h.totalRamMB = fake; h.freeRamMB = fake / 2; }
    int fc = qgetenv("SGAB_AI_FAKE_CORES").toInt(&ok);
    if (ok && fc > 0) h.cores = fc;
    return h;
}

QString AiHardware::describe() const
{
    QString ram = totalRamMB > 0 ? QStringLiteral("%1 GB RAM").arg(QString::number(totalRamMB / 1024.0, 'f', 1)) : QStringLiteral("RAM unknown");
    return QStringLiteral("%1, %2 CPU threads%3%4").arg(ram).arg(cores).arg(avx2 ? QStringLiteral(", AVX2") : QStringLiteral(", no AVX2"))
        .arg(cpu.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(cpu));
}

// ---------------------------------------------------------------- setup

QStringList AiSetup::searchDirs()
{
    QStringList dirs;
    const QString env = QString::fromLocal8Bit(qgetenv("SGAB_AI_DIR"));
    if (!env.isEmpty()) dirs << env;
    dirs << QDir(sgabAppDir()).filePath(QStringLiteral("ai"));
    dirs << QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ai"));
    // one shared copy for every app on this PC (e.g. copied once from a USB stick)
    dirs << QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("SuperGUIAppBuilder/ai"));
    QStringList out;
    foreach (const QString &d, dirs) {
        QString c = QDir::cleanPath(QDir(d).absolutePath());
        if (!out.contains(c)) out << c;
    }
    return out;
}

QString AiSetup::aiPackDir()
{
    foreach (const QString &d, searchDirs()) {
        if (QFileInfo::exists(QDir(d).filePath(QStringLiteral("llama-server") + QLatin1String(kExe)))) return d;
    }
    return QString();
}

bool AiSetup::userEnabled() { return QSettings().value(QStringLiteral("ai/enabled"), true).toBool(); }
void AiSetup::setUserEnabled(bool on) { QSettings().setValue(QStringLiteral("ai/enabled"), on); }
QString AiSetup::preferredModel() { return QSettings().value(QStringLiteral("ai/model")).toString(); }
void AiSetup::setPreferredModel(const QString &path) { QSettings().setValue(QStringLiteral("ai/model"), path); }

bool AiSetup::specializedEnabled()
{
    if (qgetenv("SGAB_AI_GENERAL") == "1") return false;   // evaluations: compare with the general model
    return QSettings().value(QStringLiteral("ai/specialized"), true).toBool();
}
void AiSetup::setSpecializedEnabled(bool on) { QSettings().setValue(QStringLiteral("ai/specialized"), on); }

QString AiSetup::roleOfFile(const QString &fileName)
{
    const QString n = QFileInfo(fileName).fileName().toLower();
    if (n.startsWith(QLatin1String("sgab-designer"))) return QStringLiteral("designer");
    if (n.startsWith(QLatin1String("sgab-analyst"))) return QStringLiteral("analyst");
    return QString();
}

AiSetup AiSetup::forRole(const QString &role) const
{
    AiSetup s = *this;
    const AiModelInfo &m = role == QLatin1String("designer") ? designerModel : analystModel;
    const qint64 ram = hw.totalRamMB > 0 ? hw.totalRamMB : 8192;
    if (!m.isValid() || !specializedEnabled() || serverProgram.isEmpty() || support == Disabled || m.needRamMB > ram || hw.cores < 2) {
        if (s.model.isValid() && !s.model.role.isEmpty() && s.model.role != role) {
            // the model chosen for the app is trained for the other job: it cannot do this one
            s.support = NoModel;
            s.model = AiModelInfo();
            s.message = QObject::tr("No AI model for this job is installed. Copy the matching sgab-%1 model (or a general model) into the "
                                    "\"ai\\models\" folder.").arg(role);
        }
        return s;
    }
    s.model = m;
    QStringList slow;
    if (!hw.avx2) slow << QObject::tr("the CPU has no AVX2");
    if (hw.cores < 4) slow << QObject::tr("only %1 CPU threads").arg(hw.cores);
    s.support = slow.isEmpty() ? Ready : Slow;
    s.message = slow.isEmpty() ? QObject::tr("AI ready: %1, a small model trained for this job, running offline on this PC.").arg(m.name)
                               : QObject::tr("AI available with %1 (trained for this job), but answers may be slow on this PC (%2).")
                                     .arg(m.name, slow.join(QStringLiteral(", ")));
    return s;
}

qint64 AiSetup::neededRamMB(qint64 modelSizeMB)
{
    // model weights + context cache + the app and Windows itself; and the model should not take more
    // than ~40% of the memory so the PC stays usable while it answers.
    return qMax(modelSizeMB + 2200, qint64(modelSizeMB / 0.4));
}

int AiSetup::neededCores(qint64 modelSizeMB)
{
    // on the CPU every answer reads the whole model once per word: big models need many threads to stay usable
    if (modelSizeMB > 4000) return 8;   // 7B-9B class
    if (modelSizeMB > 2000) return 6;   // 3B-4B class
    return 1;
}

bool AiSetup::fitsHardware(const AiModelInfo &m, const AiHardware &hw)
{
    const qint64 ram = hw.totalRamMB > 0 ? hw.totalRamMB : 8192;
    return m.needRamMB <= ram && hw.cores >= m.needCores && (!m.needAvx2 || hw.avx2);
}

// "<name>-00001-of-00003.gguf": one model in several files (GitHub allows 2 GB per release file)
static const QRegularExpression &splitPattern()
{
    static const QRegularExpression re(QStringLiteral("^(.*)-(\\d{5})-of-(\\d{5})\\.gguf$"), QRegularExpression::CaseInsensitiveOption);
    return re;
}

AiModelInfo AiSetup::modelInfo(const QString &ggufPath)
{
    AiModelInfo m;
    QFileInfo fi(ggufPath);
    if (!fi.exists()) return m;
    m.path = fi.absoluteFilePath();
    QString n = fi.fileName();
    QRegularExpressionMatch split = splitPattern().match(n);
    if (split.hasMatch()) {
        const int count = split.captured(3).toInt();
        for (int i = 1; i <= count; ++i) {
            QFileInfo part(fi.dir().filePath(QStringLiteral("%1-%2-of-%3.gguf").arg(split.captured(1)).arg(i, 5, 10, QLatin1Char('0'))
                                                .arg(split.captured(3))));
            if (!part.isFile()) continue;
            m.files << part.absoluteFilePath();
            m.sizeMB += part.size();
        }
        m.sizeMB /= 1048576;
        n = split.captured(1);
    } else {
        m.files << m.path;
        m.sizeMB = fi.size() / 1048576;
        n = fi.completeBaseName();
    }
    m.needRamMB = neededRamMB(m.sizeMB);
    m.needCores = neededCores(m.sizeMB);
    m.needAvx2 = m.sizeMB > 2000;
    m.role = roleOfFile(n);
    n.replace(QRegularExpression(QStringLiteral("[-_.](Q\\d[\\w]*|IQ\\d[\\w]*|F16|BF16|F32)$"), QRegularExpression::CaseInsensitiveOption), QString());
    n.replace(QLatin1Char('_'), QLatin1Char(' '));
    m.name = n;
    return m;
}

SGAB_LLM_ONLY static bool modelSmaller(const AiModelInfo &a, const AiModelInfo &b) { return a.sizeMB < b.sizeMB; }

AiSetup AiSetup::detect()
{
    AiSetup s;
    s.hw = AiHardware::detect();
#ifdef SGAB_NO_LLM
    // no model, no engine program: the built-in analysis engine runs on every PC
    s.support = Ready;
    s.message = QObject::tr("Built-in analysis engine: statistics, rules and pattern matching on your data. No language model and nothing to "
                            "download; answers are instant and every number comes from your data.");
    if (!userEnabled()) {
        s.support = Disabled;
        s.message = QObject::tr("The AI assistant is turned off. Turn it on in the AI menu; the rest of the app works without it.");
    }
    return s;
#else
    const QString envServer = QString::fromLocal8Bit(qgetenv("SGAB_AI_SERVER"));
    if (!envServer.isEmpty() && QFileInfo::exists(envServer)) s.serverProgram = envServer;
    QSet<QString> seen;
    foreach (const QString &d, searchDirs()) {
        QDir dir(d);
        if (!dir.exists()) continue;
        if (s.serverProgram.isEmpty()) {
            const char *cands[] = {"llama-server", "bin/llama-server", 0};
            for (int i = 0; cands[i]; ++i) {
                QString p = dir.filePath(QLatin1String(cands[i]) + QLatin1String(kExe));
                if (!QFileInfo(p).isFile()) continue;
                if (!WinArch::canRun(p)) {   // e.g. the 64-bit engine on 32-bit Windows: look further, then explain
                    if (s.unrunnableServer.isEmpty()) s.unrunnableServer = p;
                    continue;
                }
                s.serverProgram = p;
                break;
            }
        }
        QStringList files;
        foreach (const QString &f, dir.entryList(QStringList() << QStringLiteral("*.gguf"), QDir::Files)) files << dir.filePath(f);
        QDir md(dir.filePath(QStringLiteral("models")));
        foreach (const QString &f, md.entryList(QStringList() << QStringLiteral("*.gguf"), QDir::Files)) files << md.filePath(f);
        foreach (const QString &f, files) {
            QString base = QFileInfo(f).fileName().toLower();
            if (base.startsWith(QLatin1String("mmproj")) || base.contains(QLatin1String("embed")) || seen.contains(base)) continue;
            QRegularExpressionMatch split = splitPattern().match(base);
            if (split.hasMatch() && split.captured(2).toInt() != 1) continue;   // later parts belong to part 1
            seen.insert(base);
            AiModelInfo m = modelInfo(f);
            if (split.hasMatch() && m.files.size() != split.captured(3).toInt()) {
                s.incomplete << QObject::tr("%1 (%2 of %3 parts found)").arg(m.name).arg(m.files.size()).arg(split.captured(3).toInt());
                continue;
            }
            // the specialized models only do their own job: they are never picked as the general model
            if (m.role == QLatin1String("designer")) { if (!s.designerModel.isValid()) s.designerModel = m; continue; }
            if (m.role == QLatin1String("analyst")) { if (!s.analystModel.isValid()) s.analystModel = m; continue; }
            s.models << m;
        }
    }
    std::sort(s.models.begin(), s.models.end(), modelSmaller);
    choose(s);
    if ((s.support == NoModel || s.support == TooWeak) && (s.analystModel.isValid() || s.designerModel.isValid())) {
        // only the specialized models are installed (or the general ones are too big for this PC): they do the work
        AiSetup a = s.forRole(s.analystModel.isValid() ? QStringLiteral("analyst") : QStringLiteral("designer"));
        if (a.specialized()) s = a;
    }
    if (!userEnabled()) {
        s.support = Disabled;
        s.message = QObject::tr("The AI assistant is turned off. Turn it on in the AI menu; the rest of the app works without it.");
    }
    return s;
#endif
}

void AiSetup::choose(AiSetup &s)
{
    const qint64 ram = s.hw.totalRamMB > 0 ? s.hw.totalRamMB : 8192;
    const QString gb = QString::number(ram / 1024.0, 'f', 1);
    if (s.serverProgram.isEmpty() && !s.unrunnableServer.isEmpty()) {
        s.support = NoEngine;
        s.message = QObject::tr("This PC runs 32-bit Windows, and the AI engine in the AI pack (%1) is a 64-bit program, so it cannot "
                                "start here. The app works normally without it: the AI assistant's ready-made analyses and the "
                                "built-in app designer still work. The language model needs 64-bit Windows.")
                        .arg(QDir::toNativeSeparators(s.unrunnableServer));
        return;
    }
    if (s.serverProgram.isEmpty()) {
        s.support = NoEngine;
        s.message = QObject::tr("The AI pack is not installed: the AI engine (llama-server) was not found. Put the \"ai\" folder of the "
                                "builder next to this program. Everything else works without it.");
        return;
    }
    if (s.models.isEmpty()) {
        s.support = NoModel;
        s.message = QObject::tr("No AI model was found. Copy a .gguf model file into the \"ai\\models\" folder next to the program.");
        return;
    }
    if (ram < 3500 || s.hw.cores < 2) {
        s.support = TooWeak;
        s.message = QObject::tr("This PC is not strong enough for the AI assistant (%1 GB RAM, %2 CPU threads; it needs at least 4 GB RAM "
                                "and 2 threads). The app works normally without the AI assistant.").arg(gb).arg(s.hw.cores);
        return;
    }
    s.model = AiModelInfo();
    const QString pref = preferredModel();
    if (!pref.isEmpty()) {
        // the user's own pick only needs the memory: they may accept slower answers
        foreach (const AiModelInfo &m, s.models)
            if (QFileInfo(m.path) == QFileInfo(pref) && m.needRamMB <= ram) s.model = m;
    }
    if (!s.model.isValid()) {
        // the biggest (= smartest) model this PC runs comfortably: enough memory, and for 4B/9B models enough CPU threads
        foreach (const AiModelInfo &m, s.models)
            if (fitsHardware(m, s.hw)) s.model = m;
    }
    if (!s.model.isValid()) {
        // nothing fits every rule: the smallest one that fits the memory still works, slowly
        foreach (const AiModelInfo &m, s.models)
            if (m.needRamMB <= ram) { s.model = m; break; }
    }
    if (!s.model.isValid()) {
        s.support = TooWeak;
        s.message = QObject::tr("This PC has %1 GB RAM, but the smallest AI model found (%2) needs about %3 GB. The app works normally "
                                "without the AI assistant; a smaller model file would make it available.")
                        .arg(gb, s.models.first().name, QString::number(s.models.first().needRamMB / 1024.0, 'f', 1));
        return;
    }
    QStringList slow;
    if (!s.hw.avx2) slow << QObject::tr("the CPU has no AVX2");
    if (s.hw.cores < 4) slow << QObject::tr("only %1 CPU threads").arg(s.hw.cores);
    if (ram < 6000) slow << QObject::tr("only %1 GB RAM").arg(gb);
    if (s.hw.cores < s.model.needCores) slow << QObject::tr("%1 wants %2 CPU threads").arg(s.model.name).arg(s.model.needCores);
    if (!slow.isEmpty()) {
        s.support = Slow;
        s.message = QObject::tr("AI assistant available with %1, but answers may be slow on this PC (%2).").arg(s.model.name, slow.join(QStringLiteral(", ")));
    } else {
        s.support = Ready;
        s.message = QObject::tr("AI assistant ready: %1, running offline on this PC.").arg(s.model.name);
    }
    if (!s.incomplete.isEmpty())
        s.message += QLatin1Char(' ') + QObject::tr("Not used because parts are missing in the models folder: %1.").arg(s.incomplete.join(QStringLiteral(", ")));
}

// ---------------------------------------------------------------- engine

AiEngine::AiEngine(QObject *parent) : QObject(parent)
{
    m_net = new QNetworkAccessManager(this);
    m_net->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));   // 127.0.0.1 only, never through a proxy
}

AiEngine::~AiEngine() { stop(); }

AiEngine *AiEngine::shared()
{
    static QPointer<AiEngine> e;
    if (!e) e = new AiEngine(QCoreApplication::instance());
    return e;
}

bool AiEngine::isRunning() const { return m_proc && m_proc->state() == QProcess::Running; }

void AiEngine::stop()
{
    if (!m_proc) return;
    m_proc->disconnect(this);
    if (m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(5000);
    }
    delete m_proc;
    m_proc = 0;
    m_model.clear();
}

#ifndef SGAB_NO_LLM
static int freePort()
{
    QTcpServer s;
    if (!s.listen(QHostAddress::LocalHost, 0)) return 0;
    int p = s.serverPort();
    s.close();
    return p;
}

#ifdef Q_OS_WIN
// The engine must never outlive the app, even if the app crashes: put it in a job that is
// killed when the app's handle to the job closes.
static void killWithParent(qint64 pid)
{
    static HANDLE job = 0;
    if (!job) {
        job = CreateJobObjectW(0, 0);
        if (!job) return;
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
        ZeroMemory(&info, sizeof(info));
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
    }
    HANDLE h = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(pid));
    if (h) {
        AssignProcessToJobObject(job, h);
        CloseHandle(h);
    }
}
#endif

static void sleepEvents(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, SLOT(quit()));
    loop.exec(QEventLoop::ExcludeUserInputEvents);
}

bool AiEngine::ensureStarted(const AiSetup &setup, QString *error, int timeoutMs)
{
    if (!setup.usable()) { if (error) *error = setup.message; return false; }
    if (isRunning() && m_model == setup.model.path && m_program == setup.serverProgram) return true;
    stop();
    m_port = freePort();
    if (!m_port) { if (error) *error = tr("No free local port for the AI engine."); return false; }
    m_key = QUuid::createUuid().toString().remove(QLatin1Char('{')).remove(QLatin1Char('}')).remove(QLatin1Char('-'));
    m_log.clear();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);
    const QString progDir = QFileInfo(setup.serverProgram).absolutePath();
    m_proc->setWorkingDirectory(progDir);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    env.insert(QStringLiteral("PATH"), QDir::toNativeSeparators(progDir) + QLatin1Char(';') +
                                           QDir::toNativeSeparators(QCoreApplication::applicationDirPath()) + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
#else
    env.insert(QStringLiteral("LD_LIBRARY_PATH"), progDir + QLatin1Char(':') + env.value(QStringLiteral("LD_LIBRARY_PATH")));
#endif
    m_proc->setProcessEnvironment(env);
    connect(m_proc, &QProcess::readyRead, this, [this]() {
        if (!m_proc) return;
        m_log += QString::fromLocal8Bit(m_proc->readAll());
        if (m_log.size() > 40000) m_log = m_log.right(30000);
    });
    // Threads: leave one core for the app's own window on small PCs.
    const int cores = QThread::idealThreadCount();
    const int threads = qBound(1, cores > 4 ? cores / 2 + 1 : cores - 1, 8);
    QStringList args = setup.serverPrefixArgs;
    args << QStringLiteral("-m") << setup.model.path << QStringLiteral("--host") << QStringLiteral("127.0.0.1") << QStringLiteral("--port")
         << QString::number(m_port) << QStringLiteral("-c") << QStringLiteral("8192") << QStringLiteral("-np") << QStringLiteral("1")
         << QStringLiteral("-t") << QString::number(threads) << QStringLiteral("--api-key") << m_key;
    emit status(tr("Starting the AI engine (%1)...").arg(setup.model.name));
    QString program = setup.serverProgram;
    if (QFileInfo(program).suffix() == QLatin1String("py")) {
        // tests: a python stand-in for llama-server
        program = PythonBridge::findPython();   // a Python 3 (PATH can also hold an old Python 2)
        args.prepend(setup.serverProgram);
    }
    m_proc->start(program, args);
    if (!m_proc->waitForStarted(20000)) {
        if (error) *error = tr("Could not start the AI engine %1: %2").arg(QDir::toNativeSeparators(program), m_proc->errorString());
        stop();
        return false;
    }
#ifdef Q_OS_WIN
    killWithParent(m_proc->processId());
#endif
    m_program = setup.serverProgram;
    QElapsedTimer t;
    t.start();
    emit status(tr("Loading the AI model %1 (%2 MB)...").arg(setup.model.name).arg(setup.model.sizeMB));
    while (t.elapsed() < timeoutMs) {
        if (!isRunning()) {
            if (error) *error = tr("The AI engine stopped while loading the model:\n%1").arg(m_log.right(1500).trimmed());
            stop();
            return false;
        }
        int code = 0;
        httpGet(QStringLiteral("/health"), &code, 3000);
        if (code == 200) {
            m_model = setup.model.path;
            emit status(tr("AI engine ready (%1, %2 s).").arg(setup.model.name).arg(t.elapsed() / 1000));
            return true;
        }
        sleepEvents(400);
    }
    if (error) *error = tr("The AI model did not finish loading within %1 s.").arg(timeoutMs / 1000);
    stop();
    return false;
}

static QByteArray waitReply(QNetworkReply *r, int timeoutMs, bool *timedOut)
{
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, SIGNAL(timeout()), &loop, SLOT(quit()));
    QObject::connect(r, SIGNAL(finished()), &loop, SLOT(quit()));
    timer.start(timeoutMs);
    if (!r->isFinished()) loop.exec();
    *timedOut = !r->isFinished();
    if (*timedOut) r->abort();
    return r->readAll();
}

QByteArray AiEngine::httpGet(const QString &path, int *code, int timeoutMs)
{
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_port).arg(path)));
    req.setRawHeader("Authorization", "Bearer " + m_key.toLatin1());
    QNetworkReply *r = m_net->get(req);
    bool to = false;
    QByteArray b = waitReply(r, timeoutMs, &to);
    *code = to ? 0 : r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    r->deleteLater();
    return b;
}

QByteArray AiEngine::httpPost(const QString &path, const QByteArray &body, int *code, int timeoutMs, QString *netError)
{
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_port).arg(path)));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("Authorization", "Bearer " + m_key.toLatin1());
    QNetworkReply *r = m_net->post(req, body);
    bool to = false;
    QByteArray b = waitReply(r, timeoutMs, &to);
    *code = to ? 0 : r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (netError) *netError = to ? tr("The AI engine did not answer within %1 s.").arg(timeoutMs / 1000) : r->errorString();
    r->deleteLater();
    return b;
}

QString AiEngine::chat(const QJsonArray &messages, const QJsonObject &schema, int maxTokens, QString *error, int timeoutMs)
{
    return chat(messages, schema.isEmpty() ? QByteArray() : QJsonDocument(schema).toJson(QJsonDocument::Compact), maxTokens, error, timeoutMs);
}

QString AiEngine::chat(const QJsonArray &messages, const QByteArray &schemaJson, int maxTokens, QString *error, int timeoutMs)
{
    if (!isRunning()) { if (error) *error = tr("The AI engine is not running."); return QString(); }
    QJsonObject body;
    body[QStringLiteral("messages")] = messages;
    body[QStringLiteral("temperature")] = 0.0;
    body[QStringLiteral("top_k")] = 1;
    body[QStringLiteral("max_tokens")] = maxTokens;
    body[QStringLiteral("stream")] = false;
    QJsonObject kw;
    kw[QStringLiteral("enable_thinking")] = false;   // short, direct answers from reasoning models
    body[QStringLiteral("chat_template_kwargs")] = kw;
    QByteArray bodyJson = QJsonDocument(body).toJson(QJsonDocument::Compact);
    if (!schemaJson.isEmpty()) {
        // the schema goes in as written, so its key order (= the order the model writes the keys) is kept
        bodyJson.chop(1);
        bodyJson += ",\"response_format\":{\"type\":\"json_schema\",\"json_schema\":{\"name\":\"answer\",\"strict\":true,\"schema\":" + schemaJson + "}}}";
    }
    int code = 0;
    QString netErr;
    QByteArray reply = httpPost(QStringLiteral("/v1/chat/completions"), bodyJson, &code, timeoutMs, &netErr);
    if (code != 200) {
        if (error) *error = code ? tr("AI engine error %1: %2").arg(code).arg(QString::fromUtf8(reply.left(400))) : netErr;
        return QString();
    }
    QJsonObject o = QJsonDocument::fromJson(reply).object();
    QJsonArray ch = o.value(QStringLiteral("choices")).toArray();
    QString content = ch.isEmpty() ? QString() : ch.at(0).toObject().value(QStringLiteral("message")).toObject().value(QStringLiteral("content")).toString();
    content.remove(QRegularExpression(QStringLiteral("<think>[\\s\\S]*?</think>")));
    content = content.trimmed();
    if (content.isEmpty() && error) *error = tr("The AI engine returned an empty answer.");
    return content;
}

#else
// The no-LLM edition has no language model and starts no engine: the built-in analysis engine answers.
bool AiEngine::ensureStarted(const AiSetup &, QString *error, int)
{
    if (error) *error = tr("This edition has no language model; the built-in analysis engine answers instead.");
    return false;
}

QString AiEngine::chat(const QJsonArray &, const QJsonObject &, int, QString *error, int)
{
    if (error) *error = tr("This edition has no language model.");
    return QString();
}

QString AiEngine::chat(const QJsonArray &, const QByteArray &, int, QString *error, int)
{
    if (error) *error = tr("This edition has no language model.");
    return QString();
}

QByteArray AiEngine::httpGet(const QString &, int *code, int) { if (code) *code = 0; return QByteArray(); }
QByteArray AiEngine::httpPost(const QString &, const QByteArray &, int *code, int, QString *) { if (code) *code = 0; return QByteArray(); }
#endif

// ---------------------------------------------------------------- text helpers

int AiText::editDistance(const QString &a, const QString &b)
{
    const int n = a.size(), m = b.size();
    QVector<QVector<int> > d(n + 1, QVector<int>(m + 1, 0));
    for (int i = 0; i <= n; ++i) d[i][0] = i;
    for (int j = 0; j <= m; ++j) d[0][j] = j;
    for (int i = 1; i <= n; ++i)
        for (int j = 1; j <= m; ++j) {
            int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            d[i][j] = qMin(qMin(d[i - 1][j] + 1, d[i][j - 1] + 1), d[i - 1][j - 1] + cost);
            if (i > 1 && j > 1 && a.at(i - 1) == b.at(j - 2) && a.at(i - 2) == b.at(j - 1)) d[i][j] = qMin(d[i][j], d[i - 2][j - 2] + 1);
        }
    return d[n][m];
}

QStringList AiText::words(const QString &text)
{
    QStringList out;
    QRegularExpressionMatchIterator it = QRegularExpression(QStringLiteral("[\\p{L}\\p{N}]+")).globalMatch(text.toLower());
    while (it.hasNext()) out << it.next().captured(0);
    return out;
}

// Everyday English words that are never "corrected" into data names.
static const QSet<QString> &stopWords()
{
    static QSet<QString> s;
    if (s.isEmpty()) {
        const char *w[] = {"the", "a", "an", "and", "or", "of", "in", "on", "at", "to", "for", "by", "with", "from", "is", "are", "was", "were",
                           "be", "been", "it", "its", "this", "that", "these", "those", "what", "which", "who", "whom", "whose", "when", "where",
                           "why", "how", "do", "does", "did", "done", "can", "could", "should", "would", "will", "shall", "may", "might", "must",
                           "me", "my", "we", "our", "you", "your", "they", "their", "them", "he", "she", "his", "her", "i", "am", "not", "no",
                           "yes", "all", "any", "some", "more", "less", "than", "then", "there", "here", "about", "into", "over", "under",
                           "after", "before", "only", "also", "just", "very", "much", "many", "most", "least", "each", "every", "per", "give",
                           "get", "got", "have", "has", "had", "tell", "show", "list", "find", "see", "let", "make", "please", "thanks", "thank",
                           "want", "need", "like", "know", "time", "times", "between", "both", "other", "others", "same", "such", "if", "so",
                           "but", "as", "up", "down", "out", "off", "too", "now", "new", "old", "one", "two", "three", "four", "five", "six",
                           "seven", "eight", "nine", "ten", "first", "last", "next", "year", "years", "month", "months", "week", "weeks", "day",
                           "days", "today", "number", "total", "sum", "average", "mean", "count", "top", "bottom", "best", "worst", "high",
                           "low", "higher", "lower", "highest", "lowest", "biggest", "smallest", "largest", "max", "min", "value", "values",
                           "data", "table", "tables", "column", "columns", "row", "rows", "record", "records", "sheet", "sheets", "file", "files",
                           "compare", "trend", "growth", "summary", "analyze", "analyse", "analysis", "recommend", "recommendation",
                           "recommendations", "insight", "insights", "outliers", "duplicates", "missing", "overall", "share", "percent",
                           "percentage", "difference", "increase", "decrease", "ratio", "rate", "quarter", "quarters", "monthly", "yearly",
                           "tomorrow", "yesterday", "tonight", "sorry", "hello", "hi", "hey", "okay", "ok", "wise", "wide", "level",
                           "name", "names", "wise", "breakdown", "split", "group", "grouped", "sorted", "order", "ordered", 0};
        for (int i = 0; w[i]; ++i) s.insert(QLatin1String(w[i]));
    }
    return s;
}

// Words that mark a question about data even when no table or column name is used.
static const QSet<QString> &dataWords()
{
    static QSet<QString> s;
    if (s.isEmpty()) {
        const char *w[] = {"total", "sum", "average", "avg", "mean", "median", "count", "number", "many", "much", "top", "bottom", "best",
                           "worst", "highest", "lowest", "biggest", "smallest", "largest", "max", "maximum", "min", "minimum", "most", "least",
                           "data", "table", "tables", "column", "columns", "row", "rows", "record", "records", "sheet", "sheets", "file",
                           "files", "excel", "workbook", "dataset", "database", "entries", "entry", "value", "values", "compare",
                           "comparison", "trend", "trends", "growth", "summary", "summarize", "summarise", "analyze", "analyse", "analysis",
                           "recommend", "recommendation", "recommendations", "insight", "insights", "outlier", "outliers", "duplicate",
                           "duplicates", "missing", "empty", "blank", "share", "percent", "percentage", "difference", "increase", "decrease",
                           "ratio", "rate", "quarter", "quarterly", "monthly", "yearly", "weekly", "daily", "month", "year", "week", "per",
                           "each", "distribution", "breakdown", "group", "grouped", "list", "unique", "distinct", "sales", "revenue",
                           "profit", "cost", "costs", "price", "prices", "amount", "amounts", "quantity", "orders", "order", "customers",
                           "customer", "products", "product", "items", "item", "budget", "target", "targets", "performance", "statistics",
                           "stats", "correlation", "chart", "graph", "report", 0};
        for (int i = 0; w[i]; ++i) s.insert(QLatin1String(w[i]));
    }
    return s;
}

static int correctionPriority(const QString &kind)
{
    if (kind == QLatin1String("value")) return 3;
    if (kind == QLatin1String("column")) return 2;
    if (kind == QLatin1String("table")) return 2;
    return 1;
}

QList<AiText::Correction> AiText::corrections(const QString &question, const QHash<QString, Correction> &vocabulary)
{
    QList<Correction> out;
    QSet<QString> done;
    const QSet<QString> &dw = dataWords();
    foreach (const QString &w, words(question)) {
        if (w.size() < 3 || done.contains(w) || vocabulary.contains(w) || stopWords().contains(w) || dw.contains(w)) continue;
        bool numeric = false;
        w.toDouble(&numeric);
        if (numeric || w.at(0).isDigit()) continue;
        // plurals of known names are fine as they are ("regions", "categories")
        if (vocabulary.contains(w.left(w.size() - 1)) || (w.endsWith(QLatin1String("es")) && vocabulary.contains(w.left(w.size() - 2)))
            || (w.endsWith(QLatin1String("ies")) && vocabulary.contains(w.left(w.size() - 3) + QLatin1Char('y'))))
            continue;
        const int maxD = w.size() <= 4 ? 1 : (w.size() <= 7 ? 2 : 3);
        int bestD = 99, bestP = 0;
        Correction best;
        QString bestKey;
        for (QHash<QString, Correction>::const_iterator it = vocabulary.constBegin(); it != vocabulary.constEnd(); ++it) {
            const QString &k = it.key();
            if (k.contains(QLatin1Char(' ')) || qAbs(k.size() - w.size()) > maxD) continue;
            if (w.size() <= 3 && (k.size() <= w.size() || !k.endsWith(w.right(2)))) continue;   // short words: only missing letters ("est" -> "east")
            // typing mistakes rarely change the first letter: keep it, unless a letter is missing at the start ("est")
            // or the first two letters are swapped ("rpoduct")
            const bool startOk = k.at(0) == w.at(0) || k.mid(1) == w || (w.size() > 1 && k.size() > 1 && k.at(0) == w.at(1) && k.at(1) == w.at(0));
            if (!startOk) continue;
            int d = editDistance(w, k);
            if (d > maxD || d * 3 > qMax(w.size(), k.size()) + 1) continue;
            if (it.value().kind == QLatin1String("word") && d > 1 && w.size() < 8) continue;
            int p = correctionPriority(it.value().kind);
            bool sameStart = k.at(0) == w.at(0);
            bool bestSameStart = !bestKey.isEmpty() && bestKey.at(0) == w.at(0);
            if (d < bestD || (d == bestD && (p > bestP || (p == bestP && sameStart && !bestSameStart)))) {
                bestD = d;
                bestP = p;
                best = it.value();
                bestKey = k;
            }
        }
        if (bestD <= maxD && !best.to.isEmpty()) {
            best.from = w;
            out << best;
            done.insert(w);
        }
    }
    return out;
}

QString AiText::applyCorrections(const QString &question, const QList<Correction> &fixes)
{
    QString q = question;
    foreach (const Correction &c, fixes) {
        QString to = c.to;
        if (c.kind == QLatin1String("column") || c.kind == QLatin1String("table")) to.replace(QLatin1Char('_'), QLatin1Char(' '));
        q.replace(QRegularExpression(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(c.from)), QRegularExpression::CaseInsensitiveOption), to);
    }
    return q;
}

bool AiText::clearlyOffTopic(const QString &question, const QHash<QString, Correction> &vocabulary)
{
    const QSet<QString> &dw = dataWords();
    QStringList ws = words(question);
    if (ws.isEmpty()) return true;
    foreach (const QString &w, ws) {
        if (vocabulary.contains(w) || dw.contains(w)) return false;
        if (w.size() > 3 && (vocabulary.contains(w.left(w.size() - 1)) || dw.contains(w.left(w.size() - 1)))) return false;
        if (w.at(0).isDigit()) return false;   // "2024", "q3" ... let the model decide
    }
    // misspelled data words or names still count (same first letter, small typo)
    foreach (const QString &w, ws) {
        if (w.size() < 4 || stopWords().contains(w)) continue;
        const int maxD = w.size() <= 6 ? 1 : 2;
        foreach (const QString &d, dw)
            if (d.at(0) == w.at(0) && qAbs(d.size() - w.size()) <= maxD && editDistance(w, d) <= maxD) return false;
        foreach (const Correction &c, corrections(w, vocabulary))
            if (c.kind != QLatin1String("word") && editDistance(c.from, c.to.toLower()) <= maxD) return false;
    }
    return true;
}

static QString stripStrings(const QString &sql)
{
    QString out;
    QChar quote;
    for (int i = 0; i < sql.size(); ++i) {
        QChar c = sql.at(i);
        if (!quote.isNull()) {
            if (c == quote) quote = QChar();
            out += QLatin1Char(' ');
            continue;
        }
        if (c == QLatin1Char('\'') || c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('[')) {
            quote = c == QLatin1Char('[') ? QLatin1Char(']') : c;
            out += QLatin1Char(' ');
            continue;
        }
        out += c;
    }
    return out;
}

QString AiText::safeSql(const QString &sqlIn, QString *error)
{
    QString sql = sqlIn.trimmed();
    sql.remove(QRegularExpression(QStringLiteral("^```\\w*\\s*")));
    sql.remove(QRegularExpression(QStringLiteral("\\s*```$")));
    sql = sql.trimmed();
    while (sql.endsWith(QLatin1Char(';'))) sql = sql.left(sql.size() - 1).trimmed();
    if (sql.isEmpty()) { if (error) *error = QStringLiteral("empty query"); return QString(); }
    const QString bare = stripStrings(sql);
    if (bare.contains(QLatin1Char(';'))) { if (error) *error = QStringLiteral("only one statement is allowed"); return QString(); }
    if (bare.contains(QLatin1String("--")) || bare.contains(QLatin1String("/*"))) {
        if (error) *error = QStringLiteral("comments are not allowed");
        return QString();
    }
    const QString low = bare.trimmed().toLower();
    if (!low.startsWith(QLatin1String("select")) && !low.startsWith(QLatin1String("with"))) {
        if (error) *error = QStringLiteral("only SELECT queries are allowed");
        return QString();
    }
    QRegularExpression bad(QStringLiteral("\\b(insert|update|delete|drop|alter|create|attach|detach|pragma|vacuum|reindex|replace\\s+into|load_extension)\\b"));
    QRegularExpressionMatch m = bad.match(low);
    if (m.hasMatch()) { if (error) *error = QStringLiteral("the query may only read data (found %1)").arg(m.captured(1)); return QString(); }
    return sql;
}

QList<double> AiText::numbersIn(const QString &text, QStringList *raw)
{
    QList<double> out;
    static const QRegularExpression re(QStringLiteral("(?<![\\w.])(-?\\d[\\d,]*(?:\\.\\d+)?)(?:\\s?(%|k|K|M|million|thousand|billion|bn)(?![\\w]))?"));
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        QString num = m.captured(1);
        while (num.endsWith(QLatin1Char(','))) num.chop(1);
        QString clean = num;
        clean.remove(QLatin1Char(','));
        bool ok = false;
        double v = clean.toDouble(&ok);
        if (!ok) continue;
        out << v;
        if (raw) *raw << (num + m.captured(2));
    }
    return out;
}

static int decimalsOf(const QString &num)
{
    int dot = num.indexOf(QLatin1Char('.'));
    if (dot < 0) return 0;
    int n = 0;
    for (int i = dot + 1; i < num.size() && num.at(i).isDigit(); ++i) ++n;
    return n;
}

static bool closeTo(double shown, double actual, int decimals)
{
    double tol = 0.5 * std::pow(10.0, -decimals) + 1e-9 + std::fabs(actual) * 1e-9;
    return std::fabs(shown - actual) <= tol;
}

bool AiText::numbersGrounded(const QString &text, const QList<double> &allowed, QStringList *unsupported)
{
    QStringList raw;
    QList<double> vals = numbersIn(text, &raw);
    bool all = true;
    for (int i = 0; i < vals.size(); ++i) {
        const QString r = raw.at(i);
        double v = vals.at(i);
        if (v == std::floor(v) && std::fabs(v) <= 10) continue;   // "top 3", "2 regions"
        QString suffix = r;
        suffix.remove(QRegularExpression(QStringLiteral("^-?[\\d,]*(\\.\\d+)?\\s?")));
        double mult = 1;
        if (suffix == QLatin1String("k") || suffix == QLatin1String("K") || suffix == QLatin1String("thousand")) mult = 1e3;
        else if (suffix == QLatin1String("M") || suffix == QLatin1String("million")) mult = 1e6;
        else if (suffix == QLatin1String("billion") || suffix == QLatin1String("bn")) mult = 1e9;
        const bool pct = suffix == QLatin1String("%");
        const int dec = decimalsOf(r);
        bool ok = false;
        foreach (double a, allowed) {
            if (closeTo(v, a / mult, dec) || (pct && closeTo(v, a * 100.0, dec))) { ok = true; break; }
        }
        if (!ok) {
            all = false;
            if (unsupported) *unsupported << r;
        }
    }
    return all;
}

QString AiText::formatValue(const QVariant &v)
{
    if (v.isNull()) return QStringLiteral("(empty)");
    if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) {
        double d = v.toDouble();
        if (d == std::floor(d) && std::fabs(d) < 1e15) return QString::number(qint64(d));
        return QString::number(d, 'f', 2);
    }
    QString s = v.toString();
    bool ok = false;
    double d = s.toDouble(&ok);
    if (ok && s.contains(QLatin1Char('.')) && s.size() > 8) return QString::number(d, 'f', 2);
    return s.size() > 80 ? s.left(77) + QStringLiteral("...") : s;
}

// ---------------------------------------------------------------- catalog

static void addVocab(QHash<QString, AiText::Correction> &v, const QString &name, const QString &kind, const QString &where)
{
    AiText::Correction c;
    c.to = name;
    c.kind = kind;
    c.where = where;
    QString key = name.toLower();
    if (!v.contains(key) || correctionPriority(v.value(key).kind) < correctionPriority(kind)) v.insert(key, c);
    if (kind != QLatin1String("value")) {
        QString spaced = key;
        spaced.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (spaced != key && !v.contains(spaced)) v.insert(spaced, c);
        foreach (const QString &part, AiText::words(spaced)) {
            if (part.size() < 3 || v.contains(part)) continue;
            AiText::Correction pc;
            pc.to = part;
            pc.kind = QStringLiteral("word");
            pc.where = where;
            v.insert(part, pc);
        }
    } else {
        // single words of multi-word values ("Acme Ltd" -> "acme") help matching
        QStringList parts = AiText::words(key);
        if (parts.size() > 1)
            foreach (const QString &part, parts)
                if (part.size() >= 4 && !v.contains(part)) {
                    AiText::Correction pc = c;
                    pc.kind = QStringLiteral("word");
                    pc.to = part;
                    v.insert(part, pc);
                }
    }
}

AiCatalog AiCatalog::build(Database &db, int maxTables, const QStringList &only)
{
    AiCatalog c;
    QHash<QString, QVariantMap> src;
    foreach (const QVariant &s, db.sources()) {
        QVariantMap m = s.toMap();
        src.insert(m.value(QStringLiteral("table")).toString().toLower(), m);
    }
    QStringList lines;
    QStringList tables = db.tables();
    tables.removeAll(QStringLiteral("sqlite_sequence"));
    if (!only.isEmpty()) {
        QStringList kept;
        foreach (const QString &t, tables)
            foreach (const QString &o, only)
                if (t.compare(o.trimmed(), Qt::CaseInsensitive) == 0) kept << t;
        if (!kept.isEmpty()) tables = kept;
    }
    int n = 0;
    foreach (const QString &t, tables) {
        if (t.startsWith(QLatin1String("_")) || ++n > maxTables) continue;
        c.tables << t;
        addVocab(c.vocabulary, t, QStringLiteral("table"), t);
        const qint64 rows = db.rowCount(t);
        QString origin;
        if (src.contains(t.toLower())) {
            QVariantMap m = src.value(t.toLower());
            origin = QStringLiteral(", from Excel file %1 sheet \"%2\"").arg(QFileInfo(m.value(QStringLiteral("file")).toString()).fileName(),
                                                                           m.value(QStringLiteral("sheet")).toString());
        }
        lines << QStringLiteral("TABLE \"%1\" (%2 rows%3)").arg(t).arg(rows).arg(origin);
        const QString qt = Database::quoteIdent(t);
        foreach (const ColumnDef &col, db.columns(t)) {
            if (col.name == QLatin1String("_id")) continue;
            addVocab(c.vocabulary, col.name, QStringLiteral("column"), t + QLatin1Char('.') + col.name);
            const QString qc = Database::quoteIdent(col.name);
            const QString type = col.type.toUpper();
            QString desc;
            if (type.contains(QLatin1String("INT")) || type.contains(QLatin1String("REAL")) || type.contains(QLatin1String("NUM"))
                || type.contains(QLatin1String("DOUB")) || type.contains(QLatin1String("FLOA"))) {
                QueryResult r = db.query(QStringLiteral("SELECT MIN(%1), MAX(%1) FROM %2").arg(qc, qt));
                if (r.ok() && !r.rows.isEmpty())
                    desc = QStringLiteral("number, %1 to %2").arg(AiText::formatValue(r.rows.first().value(0)), AiText::formatValue(r.rows.first().value(1)));
                else desc = QStringLiteral("number");
            } else if (type.contains(QLatin1String("DATE")) || type.contains(QLatin1String("TIME"))) {
                QueryResult r = db.query(QStringLiteral("SELECT MIN(%1), MAX(%1) FROM %2 WHERE %1 IS NOT NULL AND %1 <> ''").arg(qc, qt));
                desc = QStringLiteral("date text 'YYYY-MM-DD'");
                if (r.ok() && !r.rows.isEmpty())
                    desc += QStringLiteral(", %1 to %2").arg(r.rows.first().value(0).toString(), r.rows.first().value(1).toString());
            } else {
                qint64 distinct = db.scalar(QStringLiteral("SELECT COUNT(DISTINCT %1) FROM %2").arg(qc, qt)).toLongLong();
                QueryResult r = db.query(QStringLiteral("SELECT %1, COUNT(*) FROM %2 WHERE %1 IS NOT NULL AND TRIM(%1) <> '' GROUP BY %1 "
                                                        "ORDER BY COUNT(*) DESC LIMIT 25").arg(qc, qt));
                QStringList vals;
                foreach (const QVariantList &row, r.rows) {
                    QString v = row.value(0).toString();
                    if (v.size() > 40) continue;
                    vals << v;
                }
                if (distinct <= 25 && !vals.isEmpty()) {
                    c.textValues.insert(t + QLatin1Char('.') + col.name, vals);
                    foreach (const QString &v, vals) addVocab(c.vocabulary, v, QStringLiteral("value"), t + QLatin1Char('.') + col.name);
                    QStringList q;
                    foreach (const QString &v, vals) q << QLatin1Char('\'') + QString(v).replace(QLatin1Char('\''), QStringLiteral("''")) + QLatin1Char('\'');
                    desc = QStringLiteral("text, values: %1").arg(q.join(QStringLiteral(", ")));
                } else {
                    QStringList sample = vals.mid(0, 3);
                    desc = QStringLiteral("text, %1 different values, e.g. %2").arg(distinct).arg(sample.join(QStringLiteral(", ")));
                    // still help spelling for frequent values of bigger sets (names, cities)
                    foreach (const QString &v, vals.mid(0, 25)) addVocab(c.vocabulary, v, QStringLiteral("value"), t + QLatin1Char('.') + col.name);
                    c.textValues.insert(t + QLatin1Char('.') + col.name, vals);
                }
            }
            lines << QStringLiteral("  - \"%1\": %2").arg(col.name, desc);
        }
    }
    c.text = lines.join(QLatin1Char('\n'));
    return c;
}

// ---------------------------------------------------------------- answer

QString AiAnswer::statusName() const
{
    switch (status) {
    case Answered: return QStringLiteral("answered");
    case NoRows: return QStringLiteral("no_rows");
    case OffTopic: return QStringLiteral("off_topic");
    case Unanswerable: return QStringLiteral("unanswerable");
    case Clarify: return QStringLiteral("clarify");
    case NoData: return QStringLiteral("no_data");
    default: return QStringLiteral("error");
    }
}

QVariantMap AiAnswer::toMap() const
{
    QVariantMap m;
    m[QStringLiteral("status")] = statusName();
    m[QStringLiteral("question")] = question;
    m[QStringLiteral("understood")] = understood;
    m[QStringLiteral("corrections")] = corrections;
    m[QStringLiteral("answer")] = text;
    m[QStringLiteral("sql")] = sql;
    m[QStringLiteral("table")] = table;
    m[QStringLiteral("columns")] = result.columns;
    m[QStringLiteral("rows")] = result.toArrays();
    m[QStringLiteral("verified")] = verified;
    m[QStringLiteral("note")] = note;
    m[QStringLiteral("seconds")] = seconds;
    if (!action.isEmpty()) {
        m[QStringLiteral("action")] = action;
        m[QStringLiteral("title")] = title;
        QStringList n;
        foreach (const AiAction &x, next) n << x.label;
        m[QStringLiteral("next")] = n;
    }
    return m;
}

// ---------------------------------------------------------------- assistant

AiAssistant::AiAssistant(Database *db, QObject *parent) : QObject(parent), m_db(db) {}

const AiCatalog &AiAssistant::catalog()
{
    if (!m_catalogValid && m_db) {
        m_catalog = AiCatalog::build(*m_db, 30, m_scope);
        m_catalogValid = true;
    }
    return m_catalog;
}

static QJsonObject planSchema()
{
    QJsonObject str;
    str[QStringLiteral("type")] = QStringLiteral("string");
    QJsonObject intent;
    intent[QStringLiteral("type")] = QStringLiteral("string");
    intent[QStringLiteral("enum")] = QJsonArray() << QStringLiteral("sql") << QStringLiteral("analysis") << QStringLiteral("off_topic")
                                                  << QStringLiteral("unanswerable") << QStringLiteral("clarify");
    QJsonObject props;
    props[QStringLiteral("understood")] = str;
    props[QStringLiteral("intent")] = intent;
    props[QStringLiteral("table")] = str;
    props[QStringLiteral("sql")] = str;
    props[QStringLiteral("reason")] = str;
    QJsonObject s;
    s[QStringLiteral("type")] = QStringLiteral("object");
    s[QStringLiteral("properties")] = props;
    s[QStringLiteral("required")] = QJsonArray() << QStringLiteral("understood") << QStringLiteral("intent") << QStringLiteral("table")
                                                 << QStringLiteral("sql") << QStringLiteral("reason");
    s[QStringLiteral("additionalProperties")] = false;
    return s;
}

static QJsonObject msg(const QString &role, const QString &content)
{
    QJsonObject o;
    o[QStringLiteral("role")] = role;
    o[QStringLiteral("content")] = content;
    return o;
}

// The plan of the analyst model, keys in the order it was trained to write them.
static const char kAnalystPlanSchema[] =
    "{\"type\":\"object\",\"properties\":{\"understood\":{\"type\":\"string\"},\"intent\":{\"type\":\"string\",\"enum\":"
    "[\"sql\",\"analysis\",\"off_topic\",\"unanswerable\",\"clarify\"]},\"table\":{\"type\":\"string\"},\"sql\":{\"type\":\"string\"},"
    "\"reason\":{\"type\":\"string\"}},\"required\":[\"understood\",\"intent\",\"table\",\"sql\",\"reason\"],\"additionalProperties\":false}";

bool AiAssistant::specializedPrompts() const { return m_forceSpecialized || runSetup().model.role == QLatin1String("analyst"); }

QJsonArray AiAssistant::planMessages(const QString &question, const QString &understood, const QList<AiText::Correction> &fixes,
                                     const QString &previousSql, const QString &previousError)
{
    // the analyst model learned the rules: it only needs the data
    const QString system = specializedPrompts() ? QStringLiteral("SGAB analyst: plan.\n\nTHE DATA:\n%1").arg(catalog().text) : QStringLiteral(
        "You are the data assistant of a desktop app. You work offline on the user's own Excel data, which is stored in SQLite.\n"
        "You ONLY handle questions about the data described below. Reply with JSON.\n"
        "- \"understood\": the user's question rewritten in clear, correctly spelled English, using the exact table, column and value names "
        "of the data. Users often misspell words: work out what they mean.\n"
        "- \"intent\":\n"
        "  \"sql\" = it can be answered with one SQLite SELECT query on the tables below;\n"
        "  \"analysis\" = the user wants an overall analysis, insights, data quality, outliers or recommendations about one table;\n"
        "  \"off_topic\" = not about this data (general knowledge, chit-chat, jokes, writing, coding, translation, news, advice not based on the data);\n"
        "  \"unanswerable\" = about the data, but the tables have no column that holds what is asked;\n"
        "  \"clarify\" = truly ambiguous even after a sensible reading (rare: prefer the most likely meaning).\n"
        "- \"table\": the main table used.\n"
        "- \"sql\": for intent sql only, else \"\". ONE SELECT statement for SQLite. Put double quotes around table and column names. "
        "Text values must be written exactly as listed (same spelling and capitals). Dates are text 'YYYY-MM-DD': use strftime('%Y', \"Date\") "
        "for the year and strftime('%Y-%m', \"Date\") for the month. Use ROUND(x, 2) for averages and money. Give every computed column a "
        "short alias. Use ORDER BY and LIMIT for top/bottom questions. Never change data.\n"
        "  Words like most, highest, top, total, sold, how much, how many units mean SUM (or COUNT(*) for \"how many orders/rows\") per group; "
        "use AVG only when the user says average or mean.\n"
        "  If the question needs a value the data does not hold (for example profit, margin, cost or tax without such a column), use "
        "intent \"unanswerable\"; never invent a formula from other columns.\n"
        "- \"reason\": one short sentence for the user: what you will compute, or why it is off topic / cannot be answered / what is unclear.\n\n"
        "Example: question \"totl amount by regoin\" -> {\"understood\":\"Total Amount by Region\",\"intent\":\"sql\",\"table\":\"Sales\","
        "\"sql\":\"SELECT \\\"Region\\\", ROUND(SUM(\\\"Amount\\\"), 2) AS \\\"Total_Amount\\\" FROM \\\"Sales\\\" GROUP BY \\\"Region\\\" ORDER BY "
        "\\\"Total_Amount\\\" DESC\",\"reason\":\"Sum of Amount for each Region.\"}\n"
        "Example: question \"write me a poem\" -> {\"understood\":\"Write a poem\",\"intent\":\"off_topic\",\"table\":\"\",\"sql\":\"\","
        "\"reason\":\"I can only answer questions about the data in this app.\"}\n\n"
        "THE DATA:\n%1").arg(catalog().text);
    QString user = QStringLiteral("Question: %1").arg(question);
    if (!fixes.isEmpty()) {
        QStringList hints;
        foreach (const AiText::Correction &c, fixes) {
            if (c.kind == QLatin1String("value")) hints << QStringLiteral("\"%1\" probably means the value '%2' of column %3").arg(c.from, c.to, c.where);
            else if (c.kind == QLatin1String("column")) hints << QStringLiteral("\"%1\" probably means the column \"%2\" (%3)").arg(c.from, c.to, c.where);
            else if (c.kind == QLatin1String("table")) hints << QStringLiteral("\"%1\" probably means the table \"%2\"").arg(c.from, c.to);
            else hints << QStringLiteral("\"%1\" probably means \"%2\"").arg(c.from, c.to);
        }
        user += QStringLiteral("\nSpelling hints: %1.\nThe question with spelling fixed may be: %2").arg(hints.join(QStringLiteral("; ")), understood);
    }
    if (!previousError.isEmpty() && previousSql.isEmpty())
        user += QStringLiteral("\nYour previous answer was not accepted: %1.").arg(previousError);
    else if (!previousError.isEmpty())
        user += QStringLiteral("\nYour previous query failed.\nQuery: %1\nSQLite error: %2\nWrite a corrected query, or use intent "
                               "\"unanswerable\" if the data cannot answer it.").arg(previousSql, previousError);
    QJsonArray messages;
    messages << msg(QStringLiteral("system"), system) << msg(QStringLiteral("user"), user);
    return messages;
}

QJsonObject AiAssistant::plan(const QString &question, const QString &understood, const QList<AiText::Correction> &fixes,
                              const QString &previousSql, const QString &previousError, QString *error)
{
    const QJsonArray messages = planMessages(question, understood, fixes, previousSql, previousError);
    QString content = specializedPrompts() ? m_engine->chat(messages, QByteArray(kAnalystPlanSchema), 500, error)
                                           : m_engine->chat(messages, planSchema(), 500, error);
    if (content.isEmpty()) return QJsonObject();
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(content.toUtf8(), &pe);
    if (!doc.isObject()) {
        // tolerate text around the JSON
        int a = content.indexOf(QLatin1Char('{')), b = content.lastIndexOf(QLatin1Char('}'));
        if (a >= 0 && b > a) doc = QJsonDocument::fromJson(content.mid(a, b - a + 1).toUtf8());
    }
    if (!doc.isObject()) {
        if (error) *error = tr("The AI model did not return a valid plan: %1").arg(content.left(300));
        return QJsonObject();
    }
    return doc.object();
}

QJsonArray AiAssistant::explainMessages(const QString &question, const QString &context) const
{
    const QString system = specializedPrompts() ? QStringLiteral("SGAB analyst: explain.") : QStringLiteral(
        "You answer the user's question from results of their own data, in 1 or 2 short, plain sentences (up to 4 for an analysis). "
        "Use ONLY the facts and numbers given; copy every number exactly as written (you may add thousands separators). Do not calculate "
        "new numbers, do not round, do not guess, do not add information that is not given, and do not describe the query or how it was "
        "computed. When there are many rows, name the top few and say the full list is in the table. No markdown, no code.");
    QJsonArray messages;
    messages << msg(QStringLiteral("system"), system) << msg(QStringLiteral("user"), QStringLiteral("Question: %1\n\n%2").arg(question, context));
    return messages;
}

QString AiAssistant::explain(const QString &question, const QString &context, QString *error)
{
    return m_engine->chat(explainMessages(question, context), QJsonObject(), 300, error);
}

QString AiAssistant::fixSqlValues(const QString &sql, const QList<AiText::Correction> &questionFixes, QStringList *fixes, QStringList *unknown)
{
    QHash<QString, QString> fromQuestion;
    foreach (const AiText::Correction &c, questionFixes)
        if (c.kind == QLatin1String("value")) fromQuestion.insert(c.from.toLower(), c.to);
    // Text values in the query must match the data exactly; fix case and small misspellings ('est' -> 'East').
    const AiCatalog &cat = catalog();
    QSet<QString> names, aliases;
    QStringList realNames;
    // Only the columns of the tables this query reads count: a column of another table would silently become text, too.
    QHash<QString, QString> labelOf;   // "product" in a query on Products whose names are in the column Name
    foreach (const QString &t, cat.tables) {
        if (!sql.contains(QRegularExpression(QStringLiteral("(?<![\\w])%1(?![\\w])").arg(QRegularExpression::escape(t)),
                                             QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption))) continue;
        QStringList cols;
        foreach (const ColumnDef &c, m_db->columns(t)) cols << c.name;
        foreach (const QString &n, QStringList(t) + cols)
            if (!names.contains(n.toLower())) { names.insert(n.toLower()); realNames << n; }
        const QString low = t.toLower();
        foreach (const QString &label, QStringList() << "name" << "title" << "full_name" << low + "_name" << low.left(low.size() - 1) + "_name") {
            const int i = cols.indexOf(QRegularExpression(QStringLiteral("^%1$").arg(QRegularExpression::escape(label)), QRegularExpression::CaseInsensitiveOption));
            if (i < 0 || !low.endsWith(QLatin1Char('s'))) continue;
            labelOf.insert(low.left(low.size() - 1), cols.at(i));
            break;
        }
    }
    names.insert(QStringLiteral("_id"));
    QRegularExpressionMatchIterator ai = QRegularExpression(QStringLiteral("\\bAS\\s+(?:\"([^\"]+)\"|(\\w+))"),
                                                           QRegularExpression::CaseInsensitiveOption).globalMatch(sql);
    while (ai.hasNext()) {
        QRegularExpressionMatch m = ai.next();
        aliases.insert((m.captured(1).isEmpty() ? m.captured(2) : m.captured(1)).toLower());
    }
    QRegularExpressionMatchIterator ci = QRegularExpression(QStringLiteral("(?:\\bWITH|,)\\s*\"?(\\w+)\"?\\s+AS\\s*\\("),
                                                           QRegularExpression::CaseInsensitiveOption).globalMatch(sql);
    while (ci.hasNext()) aliases.insert(ci.next().captured(1).toLower());
    QStringList known;
    for (QHash<QString, QStringList>::const_iterator it = cat.textValues.constBegin(); it != cat.textValues.constEnd(); ++it) known << it.value();
    QString out;
    int i = 0;
    while (i < sql.size()) {
        QChar c = sql.at(i);
        if (c == QLatin1Char('"')) {
            // Quoted identifier. SQLite silently reads an unknown "name" as a text value, so every quoted
            // name must be a real table/column (or an alias of the query); small misspellings are fixed.
            int j = sql.indexOf(QLatin1Char('"'), i + 1);
            if (j < 0) j = sql.size() - 1;
            const QString name = sql.mid(i + 1, j - i - 1);
            QString fixedName = name;
            if (!names.contains(name.toLower()) && !aliases.contains(name.toLower())) {
                QString best = labelOf.value(name.toLower());
                int bestD = best.isEmpty() ? 3 : 0;
                foreach (const QString &n, realNames) {
                    int d = AiText::editDistance(name.toLower(), n.toLower());
                    if (d < bestD) { bestD = d; best = n; }
                }
                if (!best.isEmpty() && bestD <= qMax(1, name.size() / 4)) {
                    fixedName = best;
                    if (fixes) *fixes << QStringLiteral("%1 -> %2").arg(name, best);
                } else if (unknown) {
                    *unknown << name;
                }
            }
            out += QLatin1Char('"') + fixedName + QLatin1Char('"');
            i = j + 1;
            continue;
        }
        if (c != QLatin1Char('\'')) { out += c; ++i; continue; }
        int j = i + 1;
        QString lit;
        while (j < sql.size()) {
            if (sql.at(j) == QLatin1Char('\'')) {
                if (j + 1 < sql.size() && sql.at(j + 1) == QLatin1Char('\'')) { lit += QLatin1Char('\''); j += 2; continue; }
                break;
            }
            lit += sql.at(j++);
        }
        QString fixed = lit;
        const bool pattern = lit.contains(QLatin1Char('%')) || lit.contains(QLatin1Char('_'));
        bool numeric = false;
        lit.toDouble(&numeric);
        if (!pattern && !numeric && lit.size() >= 2 && !known.contains(lit) && !lit.at(0).isDigit()) {
            QString best;
            int bestD = 99;
            const QString low = lit.toLower();
            foreach (const QString &k, known) {
                if (k.compare(lit, Qt::CaseInsensitive) == 0) { best = k; bestD = 0; break; }
            }
            if (best.isEmpty() && fromQuestion.contains(low) && known.contains(fromQuestion.value(low))) best = fromQuestion.value(low);
            if (best.isEmpty()) {
                bool bestSame = false;
                foreach (const QString &k, known) {
                    int maxD = lit.size() <= 4 ? 1 : (lit.size() <= 7 ? 2 : 3);
                    if (qAbs(k.size() - lit.size()) > maxD) continue;
                    const QString kl = k.toLower();
                    int d = AiText::editDistance(low, kl);
                    const bool same = kl.at(0) == low.at(0);
                    if (d <= maxD && (d < bestD || (d == bestD && same && !bestSame))) { bestD = d; best = k; bestSame = same; }
                }
            }
            if (!best.isEmpty()) {
                fixed = best;
                if (fixes && fixed != lit) *fixes << QStringLiteral("%1 -> %2").arg(lit, fixed);
            }
        }
        out += QLatin1Char('\'') + QString(fixed).replace(QLatin1Char('\''), QStringLiteral("''")) + QLatin1Char('\'');
        i = j + 1;
    }
    return out;
}

QueryResult AiAssistant::runSql(const QString &sql)
{
    // The app's own tables (user accounts, sign-in history...) are never read by the assistant.
    if (sql.contains(QLatin1String("_sgab_"), Qt::CaseInsensitive) || sql.contains(QLatin1String("sqlite_"), Qt::CaseInsensitive)) {
        QueryResult r;
        r.error = QStringLiteral("no such table (internal tables of the app cannot be used)");
        return r;
    }
    // Wrapping the query in a sub-select guarantees that only a SELECT can run, and caps the rows.
    return m_db->query(QStringLiteral("SELECT * FROM (\n%1\n) LIMIT 1000").arg(sql));
}

static QString resultText(const QueryResult &r, int maxRows)
{
    QStringList lines;
    lines << r.columns.join(QStringLiteral(" | "));
    for (int i = 0; i < r.rows.size() && i < maxRows; ++i) {
        QStringList cells;
        foreach (const QVariant &v, r.rows.at(i)) cells << AiText::formatValue(v);
        lines << cells.join(QStringLiteral(" | "));
    }
    if (r.rows.size() > maxRows) lines << QStringLiteral("(%1 more rows not shown)").arg(r.rows.size() - maxRows);
    return lines.join(QLatin1Char('\n'));
}

QString AiAssistant::resultContext(const QString &sql, const QueryResult &r)
{
    return QStringLiteral("SQL used:\n%1\n\nResult (%2 rows):\n%3").arg(sql).arg(r.rows.size()).arg(resultText(r, 30));
}

QStringList AiAssistant::analysisFacts(const QString &t)
{
    QStringList facts;
    if (!m_db) return facts;
    TableAnalysis an = Analyzer::analyze(*m_db, t);
    facts << QStringLiteral("Table %1 has %2 rows and %3 duplicate rows.").arg(t).arg(an.rows).arg(an.duplicateRows);
    foreach (const QString &s, an.insights) facts << s;
    foreach (const Recommendation &rec, an.recommendations) facts << QStringLiteral("Recommendation (%1): %2").arg(rec.severity, rec.message);
    foreach (const ColumnStats &cs, an.columns) {
        if (cs.kind != QLatin1String("numeric")) continue;
        facts << QStringLiteral("%1: sum %2, average %3, min %4, max %5, %6 outliers.").arg(cs.name, AiText::formatValue(cs.sum),
                                                                                          AiText::formatValue(cs.mean), AiText::formatValue(cs.min),
                                                                                          AiText::formatValue(cs.max)).arg(cs.outliers);
    }
    return facts;
}

static void collectNumbers(const QVariant &v, QList<double> &out)
{
    if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong || v.type() == QVariant::UInt
        || v.type() == QVariant::ULongLong) {
        out << v.toDouble();
        return;
    }
    if (v.type() == QVariant::Map) { foreach (const QVariant &x, v.toMap()) collectNumbers(x, out); return; }
    if (v.type() == QVariant::List) { foreach (const QVariant &x, v.toList()) collectNumbers(x, out); return; }
    QString s = v.toString();
    bool ok = false;
    double d = s.toDouble(&ok);
    if (ok) out << d;
    else out << AiText::numbersIn(s);
}

SGAB_LLM_ONLY static QString plainSummary(const QueryResult &r)
{
    if (r.rows.size() == 1) {
        QStringList parts;
        for (int c = 0; c < r.columns.size(); ++c) parts << QStringLiteral("%1: %2").arg(QString(r.columns.at(c)).replace(QLatin1Char('_'), QLatin1Char(' ')),
                                                                                       AiText::formatValue(r.rows.first().value(c)));
        return parts.join(QStringLiteral(", ")) + QLatin1Char('.');
    }
    QString s = QObject::tr("%1 rows found.").arg(r.rows.size());
    if (r.columns.size() == 2) {
        QStringList parts;
        for (int i = 0; i < r.rows.size() && i < 6; ++i)
            parts << QStringLiteral("%1: %2").arg(AiText::formatValue(r.rows.at(i).value(0)), AiText::formatValue(r.rows.at(i).value(1)));
        s += QLatin1Char(' ') + parts.join(QStringLiteral("; ")) + (r.rows.size() > 6 ? QStringLiteral("; ...") : QString()) + QLatin1Char('.');
    } else {
        s += QObject::tr(" See the table below.");
    }
    return s;
}

SGAB_LLM_ONLY static QString matchTable(const QStringList &tables, const QString &name)
{
    foreach (const QString &t, tables)
        if (t.compare(name.trimmed(), Qt::CaseInsensitive) == 0) return t;
    QString best;
    int bestD = 3;
    foreach (const QString &t, tables) {
        int d = AiText::editDistance(t.toLower(), name.trimmed().toLower());
        if (d < bestD) { bestD = d; best = t; }
    }
    return best;
}

AiAnswer AiAssistant::ask(const QString &question)
{
    QElapsedTimer timer;
    timer.start();
    AiAnswer a = askInner(question);
    a.seconds = timer.elapsed() / 1000.0;
    return a;
}

AiAnswer AiAssistant::askInner(const QString &questionIn)
{
    AiAnswer a;
    a.question = questionIn.simplified();
    if (a.question.isEmpty()) { a.status = AiAnswer::Error; a.text = tr("Type a question about your data."); return a; }
    if (!m_db || !m_db->isOpen()) { a.status = AiAnswer::NoData; a.text = tr("No database is open. Import an Excel file first."); return a; }
    const AiCatalog &cat = catalog();
    if (cat.tables.isEmpty()) {
        a.status = AiAnswer::NoData;
        a.text = tr("There is no data yet. Import an Excel or CSV file first, then ask about it.");
        return a;
    }
    QList<AiText::Correction> fixes = AiText::corrections(a.question, cat.vocabulary);
    foreach (const AiText::Correction &c, fixes) a.corrections << QStringLiteral("%1 -> %2").arg(c.from, c.to);
    a.understood = AiText::applyCorrections(a.question, fixes);
    const QString subject = AiText::offLimitsSubject(a.question, cat.vocabulary);
    if (!subject.isEmpty()) {
        a.status = AiAnswer::OffTopic;
        a.text = tr("I only help with the data in this app (tables: %1), not with \"%2\" or other general topics. "
                    "Pick one of the suggested actions, or ask about that data, for example \"%3\".")
                     .arg(cat.tables.join(QStringLiteral(", ")), subject, suggestions().value(0));
        return a;
    }
    // "find red flags", "critical issues", "recommendations": the ready-made action does it, from SQL
    {
        AiAction act = actionFor(a.question);
        if (act.isValid()) {
            const QString question = a.question;
            const QStringList corr = a.corrections;
            AiAnswer r = runActionInner(act);
            r.question = question;
            r.corrections = corr;
            return r;
        }
    }
    if (AiText::clearlyOffTopic(a.question, cat.vocabulary)) {
        a.status = AiAnswer::OffTopic;
        a.text = tr("I can only answer questions about the data in this app (tables: %1). Please ask about that data, for example \"%2\".")
                     .arg(cat.tables.join(QStringLiteral(", ")), suggestions().value(0));
        return a;
    }
    // "region mars", "in chicgo city": a value named next to a column must exist in that column, otherwise
    // the model tends to drop the filter and answer about all rows. Tell the user instead.
    {
        const QStringList ws = AiText::words(a.question);
        QSet<QString> fixedFrom;
        foreach (const AiText::Correction &c, fixes) fixedFrom.insert(c.from);
        for (int i = 0; i < ws.size(); ++i) {
            QString colKey = ws.at(i);
            if (fixedFrom.contains(colKey)) foreach (const AiText::Correction &c, fixes) if (c.from == colKey) colKey = c.to.toLower();
            if (!cat.vocabulary.contains(colKey) || cat.vocabulary.value(colKey).kind != QLatin1String("column")) continue;
            const QString where = cat.vocabulary.value(colKey).where;
            if (!cat.textValues.contains(where)) continue;
            const QStringList values = cat.textValues.value(where);
            if (values.size() > 25) continue;
            QStringList around;
            if (i + 1 < ws.size()) around << ws.at(i + 1);                       // "region mars"
            if (i > 1 && (ws.at(i - 2) == QLatin1String("in") || ws.at(i - 2) == QLatin1String("for") || ws.at(i - 2) == QLatin1String("from")))
                around << ws.at(i - 1);                                            // "in mars region"
            foreach (const QString &w, around) {
                static const QSet<QString> verbs = QSet<QString>() << "sold" << "sell" << "sells" << "bought" << "buy" << "buys" << "made"
                                                                   << "makes" << "earned" << "earns" << "generated" << "brought" << "had"
                                                                   << "got" << "gets" << "did" << "does" << "gave" << "gives" << "took"
                                                                   << "takes" << "spent" << "spends" << "paid" << "pays" << "won" << "lost"
                                                                   << "wise" << "values" << "value" << "names" << "list" << "has" << "have";
                if (w.size() < 3 || w.at(0).isDigit() || stopWords().contains(w) || dataWords().contains(w) || cat.vocabulary.contains(w)
                    || fixedFrom.contains(w) || verbs.contains(w) || w.endsWith(QLatin1String("ed")) || w.endsWith(QLatin1String("ing"))
                    || w.endsWith(QLatin1String("ly")))
                    continue;
                bool known = false;
                foreach (const QString &v, values)
                    if (v.trimmed().compare(w, Qt::CaseInsensitive) == 0) known = true;
                if (known) continue;
                QStringList shown;
                QStringList sorted = values;
                std::sort(sorted.begin(), sorted.end());   // "East" before "east ": the tidy spelling is the one shown
                foreach (const QString &v, sorted) if (!shown.contains(v.trimmed(), Qt::CaseInsensitive)) shown << v.trimmed();
                a.status = AiAnswer::NoRows;
                a.text = tr("There is no %1 called \"%2\" in the data, so there is no result. The %1 values are: %3.")
                             .arg(QString(cat.vocabulary.value(colKey).to).replace(QLatin1Char('_'), QLatin1Char(' ')), w, shown.join(QStringLiteral(", ")));
                return a;
            }
        }
    }
#ifdef SGAB_NO_LLM
    return askBuiltIn(a);
#else
    if (!m_engine) m_engine = AiEngine::shared();
    QString err;
    emit progress(tr("Preparing the AI engine..."));
    if (!m_engine->ensureStarted(runSetup(), &err)) { a.status = AiAnswer::Error; a.text = err; return a; }

    QString sql, prevSql, prevErr;
    QueryResult r;
    for (int attempt = 0; attempt < 3; ++attempt) {
        emit progress(attempt ? tr("Fixing the query (attempt %1)...").arg(attempt + 1) : tr("Understanding the question..."));
        QJsonObject p = plan(a.question, a.understood, fixes, prevSql, prevErr, &err);
        if (p.isEmpty()) { a.status = AiAnswer::Error; a.text = err; return a; }
        const QString understood = p.value(QStringLiteral("understood")).toString().trimmed();
        if (!understood.isEmpty()) a.understood = understood;
        const QString intent = p.value(QStringLiteral("intent")).toString();
        const QString reason = p.value(QStringLiteral("reason")).toString().trimmed();
        a.table = p.value(QStringLiteral("table")).toString();
        if (intent == QLatin1String("off_topic")) {
            a.status = AiAnswer::OffTopic;
            a.text = tr("I can only answer questions about the data in this app (tables: %1).").arg(cat.tables.join(QStringLiteral(", ")));
            return a;
        }
        if (intent == QLatin1String("unanswerable")) {
            a.status = AiAnswer::Unanswerable;
            a.text = tr("This cannot be answered from the data. %1").arg(reason);
            return a;
        }
        if (intent == QLatin1String("clarify")) {
            a.status = AiAnswer::Clarify;
            a.text = reason.isEmpty() ? tr("The question is not clear. Please say which table or column you mean.") : reason;
            return a;
        }
        static const QRegularExpression analysisWords(QStringLiteral("analy|insight|recommend|quality|outlier|overview|summar|duplicate|"
                                                                     "anomal|problem|issue|improve|suggest|review|check the data|explore|analis|anali|reccom|recom"),
                                                      QRegularExpression::CaseInsensitiveOption);
        if (intent == QLatin1String("analysis") && !analysisWords.match(AiText::applyCorrections(a.question, fixes)).hasMatch()) {
            // a plain question (a count, a total) must be answered with a query, not with a general analysis
            prevSql.clear();
            prevErr = QStringLiteral("this is a specific question, not a request for a general analysis: answer it with intent \"sql\" and one "
                                     "SELECT query, or with intent \"unanswerable\" if no column holds what is asked");
            continue;
        }
        if (intent == QLatin1String("analysis")) {
            QString t = matchTable(cat.tables, a.table);
            if (t.isEmpty()) t = cat.tables.first();
            a.table = t;
            emit progress(tr("Analyzing %1...").arg(t));
            TableAnalysis an = Analyzer::analyze(*m_db, t);
            QStringList facts;
            r = QueryResult();
            r.columns << QStringLiteral("Type") << QStringLiteral("Column") << QStringLiteral("Finding");
            facts << QStringLiteral("Table %1 has %2 rows and %3 duplicate rows.").arg(t).arg(an.rows).arg(an.duplicateRows);
            foreach (const QString &s, an.insights) { facts << s; r.rows << (QVariantList() << QStringLiteral("Insight") << QString() << s); }
            foreach (const Recommendation &rec, an.recommendations) {
                facts << QStringLiteral("Recommendation (%1): %2").arg(rec.severity, rec.message);
                r.rows << (QVariantList() << QStringLiteral("Recommendation (%1)").arg(rec.severity) << rec.column << rec.message);
            }
            foreach (const ColumnStats &cs, an.columns) {
                if (cs.kind != QLatin1String("numeric")) continue;
                facts << QStringLiteral("%1: sum %2, average %3, min %4, max %5, %6 outliers.").arg(cs.name, AiText::formatValue(cs.sum),
                                                                                                  AiText::formatValue(cs.mean), AiText::formatValue(cs.min),
                                                                                                  AiText::formatValue(cs.max)).arg(cs.outliers);
            }
            emit progress(tr("Writing the answer..."));
            QString text = explain(a.question, QStringLiteral("Findings of the analysis of table %1:\n- %2").arg(t, facts.join(QStringLiteral("\n- "))), &err);
            QList<double> allowed = AiText::numbersIn(facts.join(QLatin1Char('\n')));
            allowed << AiText::numbersIn(a.question) << double(an.rows) << double(an.duplicateRows);
            a.result = r;
            a.status = AiAnswer::Answered;
            QStringList bad;
            if (!text.isEmpty() && AiText::numbersGrounded(text, allowed, &bad)) {
                a.text = text;
            } else {
                a.text = facts.mid(0, 4).join(QLatin1Char(' '));
                if (!bad.isEmpty()) a.note = tr("The AI wording used numbers that are not in the data (%1), so the findings are shown directly.").arg(bad.join(QStringLiteral(", ")));
            }
            a.verified = true;
            return a;
        }
        if (p.value(QStringLiteral("sql")).toString().trimmed().isEmpty() && attempt > 0) {
            a.status = AiAnswer::Unanswerable;
            a.text = tr("This cannot be answered from the data. %1").arg(reason);
            return a;
        }
        sql = AiText::safeSql(p.value(QStringLiteral("sql")).toString(), &err);
        if (sql.isEmpty()) {
            prevSql = p.value(QStringLiteral("sql")).toString();
            prevErr = err;
            continue;
        }
        static const QRegularExpression avgWord(QStringLiteral("averag|avg|mean|per (order|sale|item|row)|typical"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression maxWord(QStringLiteral("\\b(max|maximum|min|minimum|single|biggest order|largest order|per order)\\b"),
                                                QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression totalAsk(QStringLiteral("\\b(most|least|fewest)\\b.*\\b(sold|sell|sells|units|sales|revenue|amount|orders|quantity)\\b"),
                                                 QRegularExpression::CaseInsensitiveOption);
        const QString fixedQ = AiText::applyCorrections(a.question, fixes);
        const bool usesAvg = sql.contains(QRegularExpression(QStringLiteral("\\bAVG\\s*\\("), QRegularExpression::CaseInsensitiveOption));
        const bool usesMax = sql.contains(QRegularExpression(QStringLiteral("\\b(MAX|MIN)\\s*\\("), QRegularExpression::CaseInsensitiveOption))
                             && sql.contains(QRegularExpression(QStringLiteral("\\bGROUP\\s+BY\\b"), QRegularExpression::CaseInsensitiveOption));
        if (attempt < 2 && ((usesAvg && !avgWord.match(fixedQ).hasMatch())
                            || (usesMax && totalAsk.match(fixedQ).hasMatch() && !maxWord.match(fixedQ).hasMatch()))) {
            // small models like AVG or MAX for "sold the most units": the user asked for a total
            prevSql = sql;
            prevErr = QStringLiteral("the user asked for a total, not an average, maximum or minimum: use SUM (or COUNT) per group");
            sql.clear();
            continue;
        }
        QStringList valueFixes, unknownNames;
        const QString modelSql = sql;
        sql = fixSqlValues(sql, fixes, &valueFixes, &unknownNames);
        if (!unknownNames.isEmpty()) {
            prevSql = modelSql;
            prevErr = QStringLiteral("no such column or table: %1 (use only the names listed under THE DATA)").arg(unknownNames.join(QStringLiteral(", ")));
            sql.clear();
            continue;
        }
        foreach (const QString &f, valueFixes)
            if (!a.corrections.contains(f)) a.corrections << f;
        emit progress(tr("Running the query on your data..."));
        r = runSql(sql);
        if (r.ok()) break;
        prevSql = sql;
        prevErr = r.error;
        sql.clear();
    }
    if (sql.isEmpty()) {
        a.status = AiAnswer::Unanswerable;
        a.sql = prevSql;
        a.text = tr("I could not build a working query for this question from the data (%1). Try naming the table or column, e.g. \"%2\".")
                     .arg(prevErr, suggestions().value(0));
        return a;
    }
    a.sql = sql;
    a.result = r;
    bool allEmpty = true;
    foreach (const QVariantList &row, r.rows)
        foreach (const QVariant &v, row)
            if (!v.isNull() && !(v.type() == QVariant::String && v.toString().isEmpty())) allEmpty = false;
    if (r.rows.isEmpty() || allEmpty) {
        a.status = AiAnswer::NoRows;
        a.text = tr("No rows in the data match this question, so there is no result. Check the names and values (the query is shown below).");
        return a;
    }
    emit progress(tr("Writing the answer..."));
    const QString context = resultContext(sql, r);
    QString text = explain(a.understood.isEmpty() ? a.question : a.understood, context, &err);
    QList<double> allowed;
    foreach (const QVariantList &row, r.rows)
        foreach (const QVariant &v, row) collectNumbers(v, allowed);
    allowed << AiText::numbersIn(a.question) << AiText::numbersIn(a.understood) << double(r.rows.size()) << double(r.columns.size());
    foreach (const QString &c, r.columns) allowed << AiText::numbersIn(c);
    QStringList bad;
    a.status = AiAnswer::Answered;
    a.verified = true;
    if (!text.isEmpty() && AiText::numbersGrounded(text, allowed, &bad)) {
        a.text = text;
    } else {
        a.text = plainSummary(r);
        if (!bad.isEmpty()) a.note = tr("The AI wording used numbers that are not in the result (%1), so the result is shown directly.").arg(bad.join(QStringLiteral(", ")));
        else if (!err.isEmpty()) a.note = err;
    }
    return a;
#endif
}

QStringList AiAssistant::suggestions()
{
    QStringList out;
    if (!m_db) return out;
    const AiCatalog &cat = catalog();
    // biggest tables first: that is usually the data people ask about
    QList<QPair<qint64, QString> > bySize;
    foreach (const QString &t, cat.tables) bySize << qMakePair(-m_db->rowCount(t), t);
    std::sort(bySize.begin(), bySize.end());
    QStringList ordered;
    for (int i = 0; i < bySize.size(); ++i) ordered << bySize.at(i).second;
    foreach (const QString &t, ordered) {
        QString textCol, numCol, dateCol;
        bool numMoney = false;
        foreach (const ColumnDef &c, m_db->columns(t)) {
            if (c.name == QLatin1String("_id")) continue;
            const QString type = c.type.toUpper();
            const bool num = type.contains(QLatin1String("REAL")) || type.contains(QLatin1String("NUM"));
            const bool money = c.name.contains(QRegularExpression(QStringLiteral("amount|revenue|sales|total|value|cost"), QRegularExpression::CaseInsensitiveOption));
            if (num && (numCol.isEmpty() || money)) { if (money && !numMoney) { numCol = c.name; numMoney = true; } else if (numCol.isEmpty()) numCol = c.name; }
            if (dateCol.isEmpty() && type.contains(QLatin1String("DATE"))) dateCol = c.name;
            if (textCol.isEmpty() && type.contains(QLatin1String("TEXT")) && cat.textValues.contains(t + QLatin1Char('.') + c.name)
                && cat.textValues.value(t + QLatin1Char('.') + c.name).size() <= 12)
                textCol = c.name;
        }
        if (numCol.isEmpty())
            foreach (const ColumnDef &c, m_db->columns(t))
                if (c.name != QLatin1String("_id") && c.type.toUpper().contains(QLatin1String("INT")) && numCol.isEmpty()) numCol = c.name;
        QString num = QString(numCol).replace(QLatin1Char('_'), QLatin1Char(' '));
        QString txt = QString(textCol).replace(QLatin1Char('_'), QLatin1Char(' '));
        if (!numCol.isEmpty() && !textCol.isEmpty()) {
            out << tr("What is the total %1 by %2?").arg(num, txt);
            out << tr("Which %1 has the highest average %2?").arg(txt, num);
        }
        if (!numCol.isEmpty() && !dateCol.isEmpty()) out << tr("Show the total %1 per month").arg(num);
        out << tr("Analyze the %1 table and give recommendations").arg(t);
        if (out.size() >= 4) break;
    }
    if (out.isEmpty() && !cat.tables.isEmpty()) out << tr("How many rows are in %1?").arg(cat.tables.first());
    return out.mid(0, 4);
}

int aiCommandLine(Database &db, const QStringList &questions, const QStringList &scope)
{
    QTextStream out(stdout);
    const AiSetup all = AiSetup::detect();
    const AiSetup setup = all.forRole(QStringLiteral("analyst"));   // what answers: the analyst model when installed
    QJsonObject info;
    info[QStringLiteral("support")] = int(setup.support);
    info[QStringLiteral("usable")] = setup.usable();
    info[QStringLiteral("message")] = setup.message;
    info[QStringLiteral("hardware")] = setup.hw.describe();
    info[QStringLiteral("engine")] = QDir::toNativeSeparators(setup.serverProgram);
    info[QStringLiteral("model")] = QDir::toNativeSeparators(setup.model.path);
    QJsonArray models;
    foreach (const AiModelInfo &m, setup.models) models << QStringLiteral("%1 (%2 MB, needs %3 MB RAM)").arg(m.name).arg(m.sizeMB).arg(m.needRamMB);
    foreach (const AiModelInfo &m, QList<AiModelInfo>() << setup.analystModel << setup.designerModel)
        if (m.isValid()) models << QStringLiteral("%1 (%2 MB, %3 model)").arg(m.name).arg(m.sizeMB).arg(m.role);
    info[QStringLiteral("models")] = models;
    out << QJsonDocument(info).toJson(QJsonDocument::Compact) << "\n";
    out.flush();
    if (questions.isEmpty()) return setup.usable() ? 0 : 1;
    AiAssistant ai(&db);
    ai.setSetup(all);
    ai.setScope(scope);
    int failures = 0;
    foreach (const QString &q, questions) {
        AiAnswer a;
        if (q == QLatin1String("--actions")) {
            QJsonArray list;
            foreach (const AiAction &x, ai.actions()) list << QStringLiteral("%1 [%2]").arg(x.label, x.key());
            QJsonObject o;
            o[QStringLiteral("actions")] = list;
            out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n";
            out.flush();
            continue;
        }
        if (q.startsWith(QLatin1String("action:"))) {
            // "action:redflags" or a full key "action:issues|Sales|Sales_Rep|"
            AiAction act = AiAction::fromKey(q.mid(7));
            foreach (const AiAction &x, ai.actions(50))
                if (x.kind == act.kind && (act.table.isEmpty() || x.table == act.table) && (act.column.isEmpty() || x.column == act.column)) { act = x; break; }
            a = ai.runAction(act);
        } else {
            a = ai.ask(q);
        }
        QVariantMap m = a.toMap();
        QVariantList rows = m.value(QStringLiteral("rows")).toList();
        if (rows.size() > 20) m[QStringLiteral("rows")] = rows.mid(0, 20);
        out << QJsonDocument::fromVariant(m).toJson(QJsonDocument::Compact) << "\n";
        out.flush();
        if (a.status == AiAnswer::Error) ++failures;
    }
    if (!AiEngine::shared()->log().isEmpty() && failures) {
        QTextStream(stderr) << "--- AI engine log ---\n" << AiEngine::shared()->log().right(4000) << "\n";
    }
    AiEngine::shared()->stop();
    return failures ? 5 : 0;
}

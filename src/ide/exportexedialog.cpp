#include "exportexedialog.h"
#include "onefile.h"
#include "payload.h"
#include "aiassistant.h"
#include "auth.h"
#include "widgetregistry.h"

#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
static const char *kExeSuffix = ".exe";
#else
static const char *kExeSuffix = "";
#endif

QString ExportExeDialog::playerPath()
{
    QDir d(QCoreApplication::applicationDirPath());
    QString p = d.filePath(QStringLiteral("sgab_player") + QLatin1String(kExeSuffix));
    return QFileInfo::exists(p) ? p : QString();
}

QString ExportExeDialog::launcherPath()
{
    QDir d(QCoreApplication::applicationDirPath());
    QString p = d.filePath(QStringLiteral("sgab_launcher") + QLatin1String(kExeSuffix));
    return QFileInfo::exists(p) ? p : QString();
}

static const QStringList &runtimeSubdirs()
{
    static const QStringList dirs = QStringList() << "platforms" << "sqldrivers" << "imageformats" << "styles" << "printsupport"
                                                  << "iconengines" << "mediaservice" << "translations" << "lib" << "plugins";
    return dirs;
}

static QStringList runtimeLibraries(const QDir &ad)
{
    return ad.entryList(QStringList() << QStringLiteral("*.dll") << QStringLiteral("*.so*") << QStringLiteral("*.dylib")
                                      << QStringLiteral("qt.conf"), QDir::Files);
}

// The face model (face.sgm) goes along with apps whose Login Panel has the Face button.
static QString faceModel(const Project &project)
{
#ifndef SGAB_NO_LLM
    foreach (const FormModel &f, project.forms) foreach (const WidgetItem &w, f.widgets)
        if (w.type == QLatin1String("LoginPanel") && w.props.value(QStringLiteral("faceSignIn")).toBool()) {
            const QString file = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("face.sgm"));
            return QFileInfo::exists(file) ? file : QString();
        }
#else
    Q_UNUSED(project);
#endif
    return QString();
}

static bool usesPython(const Project &project)
{
    foreach (const ScriptModule &m, project.scripts)
        if (m.language == QLatin1String("python") && !m.code.trimmed().isEmpty()) return true;
    return false;
}

static bool copyRecursively(const QString &src, const QString &dst, QStringList *log)
{
    QDir().mkpath(dst);
    QDirIterator it(src, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    int n = 0;
    while (it.hasNext()) {
        QString f = it.next();
        QString rel = QDir(src).relativeFilePath(f);
        QString target = QDir(dst).filePath(rel);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::remove(target);
        if (QFile::copy(f, target)) ++n;
    }
    if (log) *log << QObject::tr("Copied %1 file(s) from %2").arg(n).arg(QDir::toNativeSeparators(src));
    return true;
}

// What an exported app gets: the engine and the specialized analyst model (sgab-analyst-*.gguf) when it is installed;
// otherwise the smallest general model (runs on any PC that can run AI at all) and the model this PC uses, if bigger.
// Other big models stay out, so an export is not many gigabytes bigger than needed.
static QStringList aiPackFiles(QString *srcDir)
{
    QStringList out;
    const QString src = AiSetup::aiPackDir();
    if (srcDir) *srcDir = src;
    if (src.isEmpty()) return out;
    QDirIterator it(src, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        if (!f.endsWith(QLatin1String(".gguf"), Qt::CaseInsensitive)) out << f;
    }
    AiSetup s = AiSetup::detect();
    QList<AiModelInfo> take;
    const AiSetup analyst = s.forRole(QStringLiteral("analyst"));
    if (analyst.specialized()) {
        // the small model trained for the data assistant does the exported app's AI on its own
        take << analyst.model;
    } else {
        if (!s.models.isEmpty()) take << s.models.first();
        if (s.model.isValid() && s.model.path != s.models.value(0).path && s.model.role.isEmpty()) take << s.model;
    }
    foreach (const AiModelInfo &m, take) out << m.files;
    return out;
}

qint64 ExportExeDialog::aiPackSizeMB()
{
#ifdef SGAB_NO_LLM
    return 0;
#endif
    qint64 total = 0;
    foreach (const QString &f, aiPackFiles(0)) total += QFileInfo(f).size();
    return total / 1048576;
}

bool ExportExeDialog::copyAiPack(const QString &outDir, QStringList *log)
{
#ifdef SGAB_NO_LLM
    // the built-in analysis engine is part of the program: nothing to copy
    Q_UNUSED(outDir);
    if (log) *log << QObject::tr("The AI data assistant is built into the program (no-LLM edition): no extra files.");
    return true;
#endif
    QString src;
    const QStringList files = aiPackFiles(&src);
    if (src.isEmpty()) {
        if (log) *log << QObject::tr("AI assistant not included: no AI pack (ai\\llama-server and ai\\models\\*.gguf) next to the builder.");
        return false;
    }
    const QString dst = QDir(outDir).filePath(QStringLiteral("ai"));
    if (QDir(src) == QDir(dst)) return true;
    int n = 0;
    QStringList models;
    foreach (const QString &f, files) {
        const bool model = f.endsWith(QLatin1String(".gguf"), Qt::CaseInsensitive);
        // models always go to ai/models (the chosen one may come from the shared folder of this PC)
        const QString target = model ? QDir(dst).filePath(QStringLiteral("models/") + QFileInfo(f).fileName()) : QDir(dst).filePath(QDir(src).relativeFilePath(f));
        QDir().mkpath(QFileInfo(target).absolutePath());
        if (QFileInfo(target).size() != QFileInfo(f).size() || !QFileInfo::exists(target)) {
            QFile::remove(target);
            if (!QFile::copy(f, target)) continue;
        }
        ++n;
        if (model) models << QFileInfo(f).fileName();
    }
    if (log) *log << QObject::tr("Copied %1 file(s) from %2 (models: %3)").arg(n).arg(QDir::toNativeSeparators(src), models.join(QStringLiteral(", ")));
#ifdef Q_OS_WIN
    // kept out of sight: users see just the program, the AI files sit in a hidden folder beside it
    SetFileAttributesW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(dst).utf16()), FILE_ATTRIBUTE_HIDDEN);
#endif
    if (log) *log << QObject::tr("Included the offline AI assistant (%1 MB) in the hidden folder %2: copy it together with the program.")
                         .arg(aiPackSizeMB()).arg(QDir::toNativeSeparators(dst));
    return true;
}

bool ExportExeDialog::exportApp(const Project &project, const QString &databasePathIn, const QString &outPath, bool includeDb, bool copyRuntime,
                                bool copyPython, QStringList *log, QString *error, bool singleFile, bool includeAi)
{
    if (includeAi && project.usesAi()) copyAiPack(QFileInfo(outPath).absolutePath(), log);
    QString player = playerPath();
    if (player.isEmpty()) {
        if (error) *error = QObject::tr("The runtime player (sgab_player%1) was not found next to the IDE in %2.")
                                .arg(QLatin1String(kExeSuffix), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
        return false;
    }
    QFileInfo out(outPath);
    QDir().mkpath(out.absolutePath());
    // faces and fingerprint keys set up while testing in the builder stay on this PC
    QString databasePath = databasePathIn;
    QTemporaryDir clean;
    if (includeDb && QFileInfo::exists(databasePathIn)) {
        const QString copy = QDir(clean.path()).filePath(QStringLiteral("data.db"));
        if (!clean.isValid() || !QFile::copy(databasePathIn, copy) || !Auth::UserStore::stripKeys(copy)) {
            if (error) *error = QObject::tr("The database could not be prepared for the export.");
            return false;
        }
        databasePath = copy;
    }
    const QString face = faceModel(project);
    if (singleFile) {
        const QString launcher = launcherPath();
        if (launcher.isEmpty()) {
            if (error) *error = QObject::tr("The single-file launcher (sgab_launcher%1) was not found next to the builder in %2.")
                                    .arg(QLatin1String(kExeSuffix), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
            return false;
        }
        QTemporaryDir tmp;
        if (!tmp.isValid()) {
            if (error) *error = QObject::tr("Cannot create a temporary folder.");
            return false;
        }
        // The program inside the bundle keeps the exported file's name (shown in the task manager).
        const QString mainName = out.fileName();
        const QString inner = QDir(tmp.path()).filePath(mainName);
        if (!Payload::appendToExecutable(player, inner, project, includeDb ? databasePath : QString(), error)) return false;
        QList<OneFile::Entry> entries;
        OneFile::Entry m;
        m.path = mainName;
        m.source = inner;
        m.flags = OneFile::MainProgram | OneFile::Executable;
        entries << m;
        const QDir ad(QCoreApplication::applicationDirPath());
        int libs = 0;
        if (copyRuntime) {
            foreach (const QString &l, runtimeLibraries(ad)) {
                OneFile::Entry e;
                e.path = l;
                e.source = ad.filePath(l);
                entries << e;
                ++libs;
            }
            foreach (const QString &sub, runtimeSubdirs())
                if (QDir(ad.filePath(sub)).exists()) OneFile::addDirectory(entries, ad.filePath(sub), sub + QLatin1Char('/'));
        }
        if (!face.isEmpty()) {
            OneFile::Entry e;
            e.path = QStringLiteral("face.sgm");
            e.source = face;
            entries << e;
        }
        bool withPython = false;
        if (copyPython && usesPython(project) && QDir(ad.filePath(QStringLiteral("python"))).exists()) {
            OneFile::addDirectory(entries, ad.filePath(QStringLiteral("python")), QStringLiteral("python/"));
            withPython = true;
        }
        QString stamp;
        QString name = project.name.trimmed().isEmpty() ? out.completeBaseName() : project.name;
        if (!OneFile::build(launcher, outPath, name, entries, &stamp, error)) return false;
        if (log) {
            *log << QObject::tr("Created the single-file app %1 (%2 MB, %3 files inside: the app, %4 runtime librar(ies), plugins%5)")
                        .arg(QDir::toNativeSeparators(outPath))
                        .arg(QString::number(QFileInfo(outPath).size() / 1048576.0, 'f', 1))
                        .arg(entries.size())
                        .arg(libs)
                        .arg(withPython ? QObject::tr(", portable Python") : QString());
            if (copyRuntime && libs == 0)
                *log << QObject::tr("Note: no Qt runtime files were found next to the builder, so this file needs Qt installed on the PC. "
                                    "Export from the packaged (release) builder to get a file that runs anywhere.");
            *log << QObject::tr("No DLLs or folders are needed next to it. On the first start it unpacks itself once into the "
                                "user's local app-data folder (a few seconds), later starts are immediate.");
        }
        return true;
    }
    if (!Payload::appendToExecutable(player, outPath, project, includeDb ? databasePath : QString(), error)) return false;
    if (log) *log << QObject::tr("Created %1 (%2 KB)").arg(QDir::toNativeSeparators(outPath)).arg(QFileInfo(outPath).size() / 1024);

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString outDir = out.absolutePath();
    if (copyRuntime && QDir(appDir) != QDir(outDir)) {
        // Qt libraries and plugins deployed next to the IDE (windeployqt layout on Windows).
        QDir ad(appDir);
        QStringList libs = runtimeLibraries(ad);
        int n = 0;
        foreach (const QString &l, libs) {
            QString target = QDir(outDir).filePath(l);
            QFile::remove(target);
            if (QFile::copy(ad.filePath(l), target)) ++n;
        }
        if (log) *log << QObject::tr("Copied %1 runtime librar(ies)").arg(n);
        foreach (const QString &sub, runtimeSubdirs()) {
            if (QDir(ad.filePath(sub)).exists()) copyRecursively(ad.filePath(sub), QDir(outDir).filePath(sub), log);
        }
        if (libs.isEmpty() && log) {
#ifdef Q_OS_WIN
            // Development build: fall back to windeployqt if it is on PATH (works offline).
            QString wdq = QStandardPaths::findExecutable(QStringLiteral("windeployqt"));
            if (!wdq.isEmpty()) {
                QProcess p;
                p.start(wdq, QStringList() << QStringLiteral("--no-translations") << QStringLiteral("--no-compiler-runtime") << outPath);
                p.waitForFinished(180000);
                *log << QObject::tr("windeployqt: %1").arg(QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed().right(400));
            } else
#endif
            *log << QObject::tr("No Qt runtime files found next to the IDE. On PCs without Qt, run windeployqt on the exported .exe "
                                "or export from a deployed (release) copy of the builder.");
        }
    }
    if (!face.isEmpty() && QDir(appDir) != QDir(outDir)) {
        const QString target = QDir(outDir).filePath(QStringLiteral("face.sgm"));
        QFile::remove(target);
        if (QFile::copy(face, target) && log) *log << QObject::tr("Included the face model for face sign-in (face.sgm)");
    }
    if (copyPython) {
        QString py = QDir(appDir).filePath(QStringLiteral("python"));
        if (QDir(py).exists() && QDir(appDir) != QDir(outDir)) copyRecursively(py, QDir(outDir).filePath(QStringLiteral("python")), log);
    }
    return true;
}

ExportExeDialog::ExportExeDialog(const Project &project, const QString &databasePath, QWidget *parent)
    : QDialog(parent), m_project(project), m_dbPath(databasePath)
{
    setWindowTitle(tr("Export app as executable"));
    resize(640, 460);
    QVBoxLayout *l = new QVBoxLayout(this);
    QLabel *intro = new QLabel(tr("Creates a stand-alone program from this project. The program contains the forms, the scripts and "
                                  "(optionally) a copy of the database, and runs without the builder and without internet. On first start "
                                  "the database is copied to the user's data folder, so every user keeps their own data."), this);
    intro->setWordWrap(true);
    l->addWidget(intro);

    QFormLayout *f = new QFormLayout;
    m_name = new QLineEdit(project.name, this);
    f->addRow(tr("App name"), m_name);
    QHBoxLayout *oh = new QHBoxLayout;
    m_out = new QLineEdit(this);
    QString base = QString(project.name).replace(QRegExp(QStringLiteral("[^A-Za-z0-9_\\-]+")), QStringLiteral("_"));
    QString dir = project.filePath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                             : QFileInfo(project.filePath).absolutePath();
    m_out->setText(QDir::toNativeSeparators(QDir(dir).filePath((launcherPath().isEmpty() ? base + QStringLiteral("_app/") : QString()) + base +
                                                                QLatin1String(kExeSuffix))));
    QToolButton *br = new QToolButton(this);
    br->setText(QStringLiteral("..."));
    oh->addWidget(m_out, 1);
    oh->addWidget(br);
    f->addRow(tr("Output file"), oh);
    l->addLayout(f);

    m_includeDb = new QCheckBox(tr("Include the current database (all imported Excel data)"), this);
    m_includeDb->setChecked(true);
    m_includeDb->setEnabled(!databasePath.isEmpty());
    m_runtime = new QCheckBox(tr("Copy the Qt runtime files (needed on PCs without Qt)"), this);
    m_runtime->setChecked(true);
    bool hasPython = QDir(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("python"))).exists();
    m_python = new QCheckBox(tr("Copy the bundled Python (for Python modules on PCs without Python)"), this);
    m_python->setChecked(hasPython);
    m_python->setEnabled(hasPython);
    if (usesPython(project) && !hasPython)
        m_python->setText(tr("This app has Python modules: the target PC needs Python 3 (or put a portable Python in a \"python\" folder next to the builder)"));
    l->addWidget(m_includeDb);
    m_single = new QCheckBox(tr("One single .exe file: no DLLs or folders next to it (Qt, the C++ runtime and Python are packed inside)"), this);
    m_single->setChecked(!launcherPath().isEmpty());
    m_single->setEnabled(!launcherPath().isEmpty());
    m_single->setToolTip(tr("The file unpacks itself once into the user's local app-data folder on its first start. "
                            "Untick to get the program plus its runtime files in a folder instead."));
    l->addWidget(m_single);
    l->addWidget(m_runtime);
    l->addWidget(m_python);
    const qint64 aiMB = aiPackSizeMB();
    m_ai = new QCheckBox(this);
#ifdef SGAB_NO_LLM
    m_ai->setText(project.usesAi() ? tr("AI data assistant: built into the program (no language model, no extra files)")
                                   : tr("AI data assistant: not used (no AI Assistant widget on a form, and the AI menu is turned off in Project settings)"));
    m_ai->setChecked(false);
    m_ai->setEnabled(false);
    l->addWidget(m_ai);
    Q_UNUSED(aiMB);
#else
    if (!project.usesAi()) m_ai->setText(tr("Offline AI assistant: not used (no AI Assistant widget on a form, and the AI menu is turned off in Project settings)"));
    else if (aiMB <= 0) m_ai->setText(tr("Offline AI assistant: no AI pack found next to the builder"));
    else m_ai->setText(tr("Include the offline AI data assistant (engine + model, %1 MB, in a hidden \"ai\" folder next to the program)").arg(aiMB));
    m_ai->setEnabled(project.usesAi() && aiMB > 0);
    m_ai->setChecked(project.usesAi() && aiMB > 0);
    m_ai->setToolTip(tr("Users of the app can ask questions about its data in plain words, fully offline. PCs that are too weak are told so, "
                        "and the app works normally without it. Copy the \"ai\" folder together with the program."));
    l->addWidget(m_ai);
#endif

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setPlaceholderText(tr("Export log"));
    l->addWidget(m_log, 1);
    if (playerPath().isEmpty())
        m_log->appendPlainText(tr("Warning: sgab_player was not found next to the builder; build the 'sgab_player' target first."));

    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Close, this);
    bb->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    connect(bb, SIGNAL(accepted()), this, SLOT(accept()));
    connect(bb, SIGNAL(rejected()), this, SLOT(reject()));
    connect(br, SIGNAL(clicked()), this, SLOT(browse()));
    l->addWidget(bb);
}

void ExportExeDialog::browse()
{
    QString p = QFileDialog::getSaveFileName(this, tr("Export app"), m_out->text(),
#ifdef Q_OS_WIN
                                             tr("Program (*.exe)")
#else
                                             tr("Program (*)")
#endif
    );
    if (!p.isEmpty()) m_out->setText(QDir::toNativeSeparators(p));
}

void ExportExeDialog::accept()
{
    QString out = QDir::fromNativeSeparators(m_out->text().trimmed());
    if (out.isEmpty()) return;
#ifdef Q_OS_WIN
    if (!out.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive)) out += QLatin1String(".exe");
#endif
    Project p = m_project;
    p.name = m_name->text().trimmed().isEmpty() ? m_project.name : m_name->text().trimmed();
    QStringList log;
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool ok = exportApp(p, m_dbPath, out, m_includeDb->isChecked(), m_runtime->isChecked(), m_python->isChecked(), &log, &err,
                        m_single->isChecked(), m_ai->isChecked());
    QApplication::restoreOverrideCursor();
    foreach (const QString &s, log) m_log->appendPlainText(s);
    if (!ok) {
        m_log->appendPlainText(tr("FAILED: %1").arg(err));
        QMessageBox::warning(this, tr("Export"), err);
        return;
    }
    if (m_single->isChecked() && m_ai->isChecked())
        m_log->appendPlainText(tr("Done. Copy %1 and its hidden \"ai\" folder to any PC and start it.").arg(QFileInfo(out).fileName()));
    else if (m_single->isChecked())
        m_log->appendPlainText(tr("Done. Copy just %1 to any PC and start it. Nothing else is needed.").arg(QFileInfo(out).fileName()));
    else
    m_log->appendPlainText(tr("Done. Copy the whole folder %1 to any PC and start %2.")
                               .arg(QDir::toNativeSeparators(QFileInfo(out).absolutePath()), QFileInfo(out).fileName()));
    if (QMessageBox::question(this, tr("Export"), tr("The app was exported.\nOpen the output folder?")) == QMessageBox::Yes)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(out).absolutePath()));
}

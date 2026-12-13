#include "exportexedialog.h"
#include "payload.h"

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
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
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

bool ExportExeDialog::exportApp(const Project &project, const QString &databasePath, const QString &outPath, bool includeDb, bool copyRuntime,
                                bool copyPython, QStringList *log, QString *error)
{
    QString player = playerPath();
    if (player.isEmpty()) {
        if (error) *error = QObject::tr("The runtime player (sgab_player%1) was not found next to the IDE in %2.")
                                .arg(QLatin1String(kExeSuffix), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()));
        return false;
    }
    QFileInfo out(outPath);
    QDir().mkpath(out.absolutePath());
    if (!Payload::appendToExecutable(player, outPath, project, includeDb ? databasePath : QString(), error)) return false;
    if (log) *log << QObject::tr("Created %1 (%2 KB)").arg(QDir::toNativeSeparators(outPath)).arg(QFileInfo(outPath).size() / 1024);

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString outDir = out.absolutePath();
    if (copyRuntime && QDir(appDir) != QDir(outDir)) {
        // Qt libraries and plugins deployed next to the IDE (windeployqt layout on Windows).
        QDir ad(appDir);
        QStringList libs = ad.entryList(QStringList() << QStringLiteral("*.dll") << QStringLiteral("*.so*") << QStringLiteral("*.dylib")
                                                      << QStringLiteral("qt.conf"), QDir::Files);
        int n = 0;
        foreach (const QString &l, libs) {
            QString target = QDir(outDir).filePath(l);
            QFile::remove(target);
            if (QFile::copy(ad.filePath(l), target)) ++n;
        }
        if (log) *log << QObject::tr("Copied %1 runtime librar(ies)").arg(n);
        foreach (const QString &sub, QStringList() << "platforms" << "sqldrivers" << "imageformats" << "styles" << "printsupport"
                                                   << "iconengines" << "translations" << "lib" << "plugins") {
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
    m_out->setText(QDir::toNativeSeparators(QDir(dir).filePath(base + QStringLiteral("_app/") + base + QLatin1String(kExeSuffix))));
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
    bool usesPython = false;
    foreach (const ScriptModule &m, project.scripts) if (m.language == QLatin1String("python") && !m.code.trimmed().isEmpty()) usesPython = true;
    if (usesPython && !hasPython)
        m_python->setText(tr("This app has Python modules: the target PC needs Python 3 (or put a portable Python in a \"python\" folder next to the builder)"));
    l->addWidget(m_includeDb);
    l->addWidget(m_runtime);
    l->addWidget(m_python);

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
    bool ok = exportApp(p, m_dbPath, out, m_includeDb->isChecked(), m_runtime->isChecked(), m_python->isChecked(), &log, &err);
    QApplication::restoreOverrideCursor();
    foreach (const QString &s, log) m_log->appendPlainText(s);
    if (!ok) {
        m_log->appendPlainText(tr("FAILED: %1").arg(err));
        QMessageBox::warning(this, tr("Export"), err);
        return;
    }
    m_log->appendPlainText(tr("Done. Copy the whole folder %1 to any PC and start %2.")
                               .arg(QDir::toNativeSeparators(QFileInfo(out).absolutePath()), QFileInfo(out).fileName()));
    if (QMessageBox::question(this, tr("Export"), tr("The app was exported.\nOpen the output folder?")) == QMessageBox::Yes)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(out).absolutePath()));
}

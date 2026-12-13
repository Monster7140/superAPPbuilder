#include "widgetfactory.h"
// Runtime player: the executable that runs an exported app.
// The app (project + database) is appended to this binary as a payload. On first start the
// database is copied to the user's data folder so the data persists between runs and can be
// written even when the program is installed in a read-only location. Works fully offline.
#include "compat.h"
#include "payload.h"
#include "runtime.h"
#include "aiassistant.h"
#include "aipanel.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QRegExp>
#include <QStandardPaths>
#include <QStyleFactory>
#include "theme.h"
#include <QTextStream>

static QString safeName(const QString &s)
{
    QString n = s;
    n.replace(QRegExp(QStringLiteral("[^A-Za-z0-9_\\- ]+")), QStringLiteral("_"));
    return n.trimmed().isEmpty() ? QStringLiteral("App") : n.trimmed();
}

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    WidgetFactory::setBaseDir(sgabAppDir());   // relative Excel paths are next to the exe
    Theme::apply(Theme::System);   // window chrome follows the Windows light/dark setting; forms keep their design

    QStringList args = app.arguments();
    const QString exe = QCoreApplication::applicationFilePath();
    Payload::Content content;
    QString err;
    QString projectFile;
    foreach (const QString &a, args.mid(1)) if (a.endsWith(QLatin1String(".sgab"), Qt::CaseInsensitive)) projectFile = a;

    QString dbPath;
    if (!projectFile.isEmpty()) {
        // development use: sgab_player project.sgab
        if (!Project::load(projectFile, content.project, &err)) { QMessageBox::critical(0, QStringLiteral("App"), err); return 2; }
        content.valid = true;
        dbPath = content.project.databasePath();
    } else if (!Payload::readFromExecutable(exe, content, &err)) {
        // payload next to the executable: MyApp.exe + MyApp.sgab
        QFileInfo fi(exe);
        QString side = fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".sgab"));
        if (!QFileInfo::exists(side) || !Project::load(side, content.project, &err)) {
            QMessageBox::critical(0, QStringLiteral("App"), QStringLiteral("This program does not contain an app.\n%1").arg(err));
            return 2;
        }
        content.valid = true;
        dbPath = content.project.databasePath();
    }

    const QString appName = content.project.name;
    QApplication::setApplicationName(appName);
    QApplication::setApplicationVersion(content.project.version);
    QApplication::setOrganizationName(QStringLiteral("SuperGUIAppBuilder Apps"));

    if (dbPath.isEmpty()) {
        QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (dataDir.isEmpty()) dataDir = QDir::home().filePath(QStringLiteral(".sgab_apps/") + safeName(appName));
        QDir().mkpath(dataDir);
        dbPath = QDir(dataDir).filePath(QStringLiteral("data.db"));
        const bool reset = args.contains(QStringLiteral("--reset-data"));
        if (reset) QFile::remove(dbPath);
        if (!QFileInfo::exists(dbPath) && !content.database.isEmpty()) {
            QFile f(dbPath);
            if (f.open(QIODevice::WriteOnly)) { f.write(content.database); f.close(); }
        }
        if (args.contains(QStringLiteral("--data-path"))) { QTextStream(stdout) << dbPath << "\n"; return 0; }
    }

    // --ai-ask [question ...]: check the AI assistant of this exported app (CI test on a clean PC)
    int ai = args.indexOf(QStringLiteral("--ai-ask"));
    if (ai >= 0) {
        Database db;
        if (!db.open(dbPath)) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        return aiCommandLine(db, args.mid(ai + 1));
    }
    AppRuntime *rt = new AppRuntime(content.project);
    if (!rt->start(&err, dbPath)) {
        QMessageBox::critical(0, appName, QStringLiteral("The app could not start:\n%1").arg(err));
        return 3;
    }
    RuntimeWindow *w = new RuntimeWindow(rt);
    w->show();
    // --screenshot out.png: start, render, save and exit (used by CI as a smoke test)
    int si = args.indexOf(QStringLiteral("--screenshot"));
    if (si >= 0 && si + 1 < args.size()) {
        w->resize(1240, 860);
        // --ai-question "..." (repeatable): open the AI assistant and ask before the screenshot
        QStringList qs;
        for (int k = 0; k + 1 < args.size(); ++k)
            if (args.at(k) == QLatin1String("--ai-question")) qs << args.at(k + 1);
        if (!qs.isEmpty()) {
            w->resize(1500, 900);
            if (AiPanel *p = w->aiPanel(true)) {
                p->setAlertPopups(false);
                QApplication::processEvents();
                foreach (const QString &q, qs) p->askNow(q);
            }
        }
        QApplication::processEvents();
        bool ok = w->grab().toImage().save(args.at(si + 1));
        QTextStream(stdout) << (ok ? "saved " : "could not save ") << args.at(si + 1) << "\n";
        w->close();
        return ok ? 0 : 4;
    }
    return app.exec();
}

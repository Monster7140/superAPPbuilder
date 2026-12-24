#include "widgetfactory.h"
// Runtime player: the executable that runs an exported app.
// The app (project + database) is appended to this binary as a payload. On first start the
// database is copied to the user's data folder so the data persists between runs and can be
// written even when the program is installed in a read-only location. Works fully offline.
#include "compat.h"
#include "payload.h"
#include "qrwidgets.h"
#include "runtime.h"
#include "aiassistant.h"
#include "aipanel.h"
#include "auth.h"
#include "winhello.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#include <QElapsedTimer>
#endif

#include <QAbstractButton>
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
#include <QTimer>
#include <cstdio>
#include <cstdlib>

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

    // --check-qr picture: the text of the QR codes in a picture, one per line (support, CI)
    const int qi = args.indexOf(QStringLiteral("--check-qr"));
    if (qi >= 0) {
        QTextStream o(stdout);
        o.setCodec("UTF-8");
        QString why;
        const QImage picture = QrTools::loadPicture(args.value(qi + 1), &why);
        const QVector<Qr::Found> found = Qr::read(picture);
        foreach (const Qr::Found &f, found) o << (f.layered ? "three layers: " : "qr code: ") << f.text << "\n";
        if (found.isEmpty()) o << (picture.isNull() ? why : QStringLiteral("no QR code in the picture")) << "\n";
        return found.isEmpty() ? 6 : 0;
    }

#ifndef SGAB_NO_LLM
    // --check-signin [picture]: what face and fingerprint sign-in find on this PC (support, CI). Opens no
    // camera and signs nobody in; with a picture it also tries the face model on it.
    const int ci = args.indexOf(QStringLiteral("--check-signin"));
    if (ci >= 0) {
        QTextStream o(stdout);
        Face::Engine engine;
        QString why;
        const bool model = engine.load(QString(), &why);
        const Hello::Status hello = Hello::status();
        o << "face model: " << (model ? QStringLiteral("ok") : why) << "\n"
          << "cameras: " << Face::WebCamera::count() << "\n"
          << "windows hello: " << (hello.available ? QStringLiteral("ready") : hello.reason) << "\n"
          << "fingerprint reader: " << (hello.fingerprintReader ? "yes" : "no") << "\n";
        if (model && ci + 1 < args.size()) {
            const QImage picture(args.at(ci + 1));
            QElapsedTimer t;
            t.start();
            const QVector<Face::Detection> faces = engine.detect(picture);
            const qint64 found = t.restart();
            const int numbers = faces.isEmpty() ? 0 : engine.describe(picture, faces.first()).size();
            o << "faces in the picture: " << faces.size() << " (" << numbers << " numbers, " << found << " + " << t.elapsed() << " ms)\n";
        }
        return model ? 0 : 6;
    }
#endif

    // --login user password: sign in before anything else (apps that require sign-in; CI checks)
    QString loginUser, loginPassword;
    const int li = args.indexOf(QStringLiteral("--login"));
    if (li >= 0) {
        if (li + 2 >= args.size()) { QTextStream(stderr) << "--login needs a user name and a password\n"; return 1; }
        loginUser = args.at(li + 1);
        loginPassword = args.at(li + 2);
        args.erase(args.begin() + li, args.begin() + li + 3);
    }

    // --ai-ask [question ...]: check the AI assistant of this exported app (CI test on a clean PC)
    int ai = args.indexOf(QStringLiteral("--ai-ask"));
    if (ai >= 0) {
        Database db;
        if (!db.open(dbPath)) { QTextStream(stderr) << db.lastError() << "\n"; return 2; }
        if (content.project.loginRequired) {
            // the app's data is only for signed-in users, on the command line too
            Auth::LoginResult lr = Auth::UserStore(&db).login(loginUser, loginPassword);
            if (!lr.ok) {
                QTextStream(stdout) << "This app requires sign-in: --login <user> <password>." << (loginUser.isEmpty() ? QString() : QStringLiteral(" ") + lr.error) << "\n";
                return 5;
            }
        }
        // an app with an AI Assistant widget answers only from the tables the widget may use
        QStringList scope;
        foreach (const FormModel &f, content.project.forms)
            foreach (const WidgetItem &w, f.widgets)
                if (w.type == QLatin1String("AiAssistant") && scope.isEmpty()) {
                    foreach (const QString &t, w.props.value(QStringLiteral("dataTables")).toString().split(QLatin1Char(',')))
                        if (!t.trimmed().isEmpty()) scope << t.trimmed();
                    if (scope.isEmpty()) scope = content.project.dataTables(db.tables());
                }
        return aiCommandLine(db, args.mid(ai + 1), scope);
    }
    AppRuntime *rt = new AppRuntime(content.project);
    if (!rt->start(&err, dbPath)) {
        QMessageBox::critical(0, appName, QStringLiteral("The app could not start:\n%1").arg(err));
        return 3;
    }
    RuntimeWindow *w = new RuntimeWindow(rt);
    w->show();
    if (li >= 0) {
        QString lerr;
        if (!rt->login(loginUser, loginPassword, &lerr)) {
            QTextStream(stdout) << "Sign-in failed: " << lerr << "\n";
            if (args.indexOf(QStringLiteral("--screenshot")) < 0) return 5;
        } else {
            QTextStream(stdout) << "signed in as " << rt->currentUser().name << " (" << rt->currentUser().role << ")\n";
        }
    }
    // --screenshot out.png: start, render, save and exit (used by CI as a smoke test)
    int si = args.indexOf(QStringLiteral("--screenshot"));
    if (si >= 0 && si + 1 < args.size()) {
        w->resize(1240, 860);
        // --size 1920x1040: the size of the window
        const int zi = args.indexOf(QStringLiteral("--size"));
        if (zi >= 0 && zi + 1 < args.size()) {
            const QStringList wh = args.at(zi + 1).toLower().split(QLatin1Char('x'));
            if (wh.size() == 2 && wh.at(0).toInt() > 0 && wh.at(1).toInt() > 0) w->resize(wh.at(0).toInt(), wh.at(1).toInt());
        }
        // --form name: show that form first
        int fi = args.indexOf(QStringLiteral("--form"));
        // a pop-up dialog waits until it is closed: the picture is taken while it is open
        const QString file = args.at(si + 1);
        bool taken = false;
        QTimer whileOpen;
        QObject::connect(&whileOpen, &QTimer::timeout, [&]() {
            if (taken || !QApplication::activeModalWidget()) return;
            taken = w->picture().save(file);
            QTextStream(stdout) << (taken ? "saved " : "could not save ") << file << "\n";
            std::fflush(stdout);
            std::_Exit(taken ? 0 : 4);      // the dialog still waits in showForm()
        });
        whileOpen.start(700);
        if (fi >= 0 && fi + 1 < args.size()) rt->showForm(args.at(fi + 1));
        // --click button (repeatable): press buttons of the app before the picture is taken
        for (int k = 0; k + 1 < args.size(); ++k)
            if (args.at(k) == QLatin1String("--click"))
                if (QAbstractButton *b = qobject_cast<QAbstractButton *>(rt->widget(args.at(k + 1)))) { QApplication::processEvents(); b->click(); }
        // the AI assistant: the AI Assistant widget of the shown form, else of another form (shown), else the dock
        auto assistant = [&]() -> AiPanel * {
            if (QWidget *f = rt->form(rt->currentForm())) if (AiPanel *p = f->findChild<AiPanel *>()) return p;
            foreach (const QString &name, rt->formNames())
                if (QWidget *f = rt->form(name)) if (AiPanel *p = f->findChild<AiPanel *>()) { rt->showForm(name); return p; }
            w->resize(1500, 900);
            return w->aiPanel(true);
        };
        // --ai-action kind: run a suggested action (report, redflags, critical, recommend, top, bottom, trend)
        int ai2 = args.indexOf(QStringLiteral("--ai-action"));
        // --ai-question "..." (repeatable): ask before the screenshot
        QStringList qs;
        for (int k = 0; k + 1 < args.size(); ++k)
            if (args.at(k) == QLatin1String("--ai-question")) qs << args.at(k + 1);
        if ((ai2 >= 0 && ai2 + 1 < args.size()) || !qs.isEmpty()) {
            QApplication::processEvents();
            if (AiPanel *p = assistant()) {
                p->setAlertPopups(false);
                QApplication::processEvents();
                if (ai2 >= 0 && ai2 + 1 < args.size())
                    foreach (const AiAction &a, p->assistant()->actions(50))
                        if (a.kind == args.at(ai2 + 1)) { p->runActionNow(a); break; }
                foreach (const QString &q, qs) p->askNow(q);
            }
        }
        QApplication::processEvents();
        bool ok = w->picture().save(file);
        QTextStream(stdout) << (ok ? "saved " : "could not save ") << file << "\n";
        w->close();
        return ok ? 0 : 4;
    }
    return app.exec();
}

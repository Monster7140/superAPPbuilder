// Sign-in for user apps: password hashing, accounts, lockout, locked forms and roles, the
// script API in every language, the login widgets. Runs headless (QT_QPA_PLATFORM=offscreen).

#include "auth.h"
#include "appspec.h"
#include "database.h"
#include "loginwidgets.h"
#include "project.h"
#include "pythonbridge.h"
#include "runtime.h"
#include "scripthost.h"
#include "widgetfactory.h"
#include "widgetregistry.h"
#include "winhello.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif

#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

static WidgetItem item(const QString &type, const QString &name, const QRect &geo, const QVariantMap &props = QVariantMap())
{
    WidgetItem w;
    w.id = Project::newId();
    w.type = type;
    w.name = name;
    w.geometry = geo;
    if (const WidgetType *t = WidgetRegistry::instance().type(type)) w.props = t->defaults();
    for (QVariantMap::const_iterator it = props.constBegin(); it != props.constEnd(); ++it) w.props.insert(it.key(), it.value());
    return w;
}

#ifndef SGAB_NO_LLM
// A made-up face: who it is (one axis of the 128) and how far the head is turned.
static Face::Detection madeUpFace(double turn)
{
    Face::Detection d;
    d.score = 0.95f;
    d.box = QRectF(220, 120, 200, 250);
    d.points[0] = QPointF(270, 200);
    d.points[1] = QPointF(370, 200);
    d.points[2] = QPointF(320 + 100 * turn, 250);
    d.points[3] = QPointF(285, 310);
    d.points[4] = QPointF(355, 310);
    return d;
}

static Face::Template madeUpTemplate(int who)
{
    Face::Template t(128, 0.f);
    t[who] = 1.f;
    return t;
}

class ScriptedEyes : public Face::Eyes {
public:
    int who = 0;                          // -1 = nobody in the picture
    double turn = 0;
    QVector<Face::Detection> detect(const QImage &) override { return who < 0 ? QVector<Face::Detection>() : QVector<Face::Detection>() << madeUpFace(turn); }
    Face::Template describe(const QImage &, const Face::Detection &) override { return madeUpTemplate(who); }
};

// Feeds turns to a session, 100 ms apart, starting at *now.
static Face::State feed(Face::Session &s, ScriptedEyes &eyes, qint64 *now, const QList<double> &turns)
{
    QImage img(640, 480, QImage::Format_RGB32);
    img.fill(QColor(150, 140, 130));
    Face::State st = s.state();
    foreach (double t, turns) { eyes.turn = t; st = s.add(img, *now += 100, &eyes); }
    return st;
}

static Face::Person person(const QString &user, int who)
{
    Face::Person p;
    p.user = user;
    p.faces << madeUpTemplate(who);
    return p;
}
#endif

// Windows Hello without Windows: gives keys and "signs" by hashing.
class FakeHello : public Hello::Provider {
public:
    bool available = true, cancel = false, wrongKey = false, noPersonCheck = false;
    int made = 0;
    QByteArray lastId;
    static QByteArray authData(int flags) { return Auth::sha256(Hello::relyingParty().toLatin1()) + char(flags) + QByteArray(4, '\0'); }
    static QByteArray coseKey(char fill)
    {
        return QByteArray::fromHex("a5010203262001215820") + QByteArray(32, fill) + QByteArray::fromHex("225820") + QByteArray(32, char(fill + 1));
    }
    Hello::Status status() override { Hello::Status s; s.available = available; s.reason = available ? QString() : QStringLiteral("not set up"); return s; }
    bool create(QWidget *, const QString &, const QString &, const QByteArray &, QByteArray *a, QString *error) override
    {
        if (cancel) { *error = QStringLiteral("Cancelled."); return false; }
        lastId = QByteArray(16, char('A' + made));
        *a = authData(0x45) + QByteArray(16, '\0') + QByteArray::fromHex("0010") + lastId + coseKey(char(1 + 10 * made));
        ++made;
        return true;
    }
    bool sign(QWidget *, const QByteArray &clientData, const QList<QByteArray> &ids, Hello::Signature *out, QString *error) override
    {
        if (cancel) { *error = QStringLiteral("Cancelled."); return false; }
        out->keyId = ids.contains(lastId) ? lastId : ids.first();
        out->authData = authData(noPersonCheck ? 0x01 : 0x05);
        out->signature = Auth::sha256((wrongKey ? QByteArray("x") : QByteArray()) + out->authData + Auth::sha256(clientData));
        return true;
    }
    bool checkSignature(const QByteArray &, const QByteArray &data, const QByteArray &signature) override { return Auth::sha256(data) == signature; }
};

class TestAuth : public QObject {
    Q_OBJECT
private:
    QTemporaryDir m_tmp;

    QString newDb()
    {
        static int n = 0;
        return m_tmp.filePath(QStringLiteral("auth%1.db").arg(++n));
    }

    // Login form + Main (everyone) + Admin (admins only) + Edit (admin, editor); sign-in required.
    Project secureProject(const QString &dbPath, bool withLoginForm = true)
    {
        Project p;
        p.name = QStringLiteral("Secure test");
        p.database = dbPath;
        p.loginRequired = true;
        FormModel login;
        login.name = QStringLiteral("Login");
        if (withLoginForm) login.widgets << item("LoginPanel", "loginPanel", QRect(100, 50, 380, 430));
        FormModel main;
        main.name = QStringLiteral("Main");
        main.widgets << item("Label", "lblResult", QRect(10, 10, 300, 24)) << item("UserMenu", "userMenu", QRect(400, 10, 260, 46))
                     << item("Button", "btnOut", QRect(10, 50, 100, 30), QVariantMap{{"action", "signOut"}});
        FormModel admin;
        admin.name = QStringLiteral("Admin");
        admin.roles = QStringLiteral("admin");
        admin.widgets << item("UserManager", "userManager", QRect(10, 10, 600, 300));
        FormModel edit;
        edit.name = QStringLiteral("Edit");
        edit.roles = QStringLiteral("admin, editor");
        if (withLoginForm) p.forms << login;
        p.forms << main << admin << edit;
        p.startForm = QStringLiteral("Main");
        if (withLoginForm) p.loginForm = QStringLiteral("Login");
        return p;
    }

    void addUsers(const QString &dbPath)
    {
        Database db;
        QVERIFY(db.open(dbPath));
        Auth::UserStore st(&db);
        QString err;
        QVERIFY2(st.addUser("boss", "Boss-pass-1", "admin", "Big Boss", 8, &err), qPrintable(err));
        QVERIFY2(st.addUser("sam", "Sam-pass-1", "user", "Sam Lee", 8, &err), qPrintable(err));
        QVERIFY2(st.addUser("eve", "Eve-pass-1", "editor", QString(), 8, &err), qPrintable(err));
    }

    AppRuntime *start(const Project &p, const QList<ScriptModule> &scripts = QList<ScriptModule>())
    {
        Project q = p;
        q.scripts = scripts;
        AppRuntime *rt = new AppRuntime(q);
        rt->setHeadless(true);
        QString err;
        if (!rt->start(&err)) qWarning("start failed: %s", qPrintable(err));
        return rt;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        Auth::setDefaultIterations(2000);   // fast tests; real apps use 600,000
    }

    void cryptoMatchesTestVectors()
    {
        QCOMPARE(Auth::sha256("abc").toHex(), QByteArray("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        QCOMPARE(Auth::sha256(QByteArray()).toHex(), QByteArray("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        QByteArray million(1000000, 'a');
        QCOMPARE(Auth::sha256(million).toHex(), QByteArray("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
        // RFC 4231 test case 2
        QCOMPARE(Auth::hmacSha256("Jefe", "what do ya want for nothing?").toHex(),
                 QByteArray("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
        // RFC 4231 test case 6 (key longer than a block)
        QCOMPARE(Auth::hmacSha256(QByteArray(131, char(0xaa)), "Test Using Larger Than Block-Size Key - Hash Key First").toHex(),
                 QByteArray("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
        // RFC 7914 section 11
        QCOMPARE(Auth::pbkdf2Sha256("passwd", "salt", 1, 64).toHex(),
                 QByteArray("55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783"));
        QCOMPARE(Auth::pbkdf2Sha256("Password", "NaCl", 80000, 64).toHex(),
                 QByteArray("4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d"));
    }

    void secureRandomAndHashes()
    {
        const QByteArray a = Auth::secureRandom(32), b = Auth::secureRandom(32);
        QCOMPARE(a.size(), 32);
        QVERIFY(a != b);
        const QString h1 = Auth::hashPassword("Correct horse 1"), h2 = Auth::hashPassword("Correct horse 1");
        QVERIFY(h1.startsWith("pbkdf2_sha256$2000$"));
        QVERIFY(h1 != h2);                       // a new salt every time
        QVERIFY(!h1.contains("Correct horse"));
        QVERIFY(Auth::verifyPassword("Correct horse 1", h1));
        QVERIFY(!Auth::verifyPassword("Correct horse 2", h1));
        QVERIFY(!Auth::verifyPassword("correct horse 1", h1));
        QVERIFY(!Auth::verifyPassword("Correct horse 1", "plain text"));
        QVERIFY(!Auth::verifyPassword("Correct horse 1", "pbkdf2_sha256$1$AAAA$AAAA"));   // too few iterations: refused
        QString tampered = h1;
        tampered[tampered.size() - 3] = tampered.at(tampered.size() - 3) == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
        QVERIFY(!Auth::verifyPassword("Correct horse 1", tampered));
        // an old, weaker hash asks to be upgraded after a good sign-in
        bool rehash = false;
        QVERIFY(Auth::verifyPassword("x-pass-word", Auth::hashPassword("x-pass-word", 1000), &rehash));
        QVERIFY(rehash);
        QVERIFY(Auth::constantTimeEquals("abc", "abc"));
        QVERIFY(!Auth::constantTimeEquals("abc", "abd"));
        QVERIFY(!Auth::constantTimeEquals("abc", "abcd"));
    }

    void passwordRules()
    {
        QVERIFY(!Auth::passwordProblem("short", QString(), 8).isEmpty());
        QVERIFY(!Auth::passwordProblem("password", QString(), 8).isEmpty());
        QVERIFY(!Auth::passwordProblem("aaaaaaaaaa", QString(), 8).isEmpty());
        QVERIFY(!Auth::passwordProblem("samantha99", "Samantha99", 8).isEmpty());
        QVERIFY(Auth::passwordProblem("Blue-river-7", "sam", 8).isEmpty());
        QVERIFY(!Auth::userNameProblem("").isEmpty());
        QVERIFY(!Auth::userNameProblem("bad name").isEmpty());
        QVERIFY(!Auth::userNameProblem("x'; DROP TABLE x;--").isEmpty());
        QVERIFY(Auth::userNameProblem("sam.lee@example").isEmpty());
    }

    void accountsAndLockout()
    {
        const QString path = newDb();
        Database db;
        QVERIFY(db.open(path));
        Auth::UserStore st(&db);
        QCOMPARE(st.count(), 0);
        QString err;
        QVERIFY(st.addUser("Alice", "Wonder-land-1", "admin", "Alice A", 8, &err));
        QVERIFY(!st.addUser("alice", "Other-pass-9", "user", QString(), 8, &err));   // names are case-insensitive
        QVERIFY(!st.addUser("bob", "short", "user", QString(), 8, &err));
        QVERIFY(err.contains("8"));
        QVERIFY(st.addUser("bob", "Builder-99", "", QString(), 8, &err));
        QCOMPARE(st.user("BOB").role, QStringLiteral("user"));
        QCOMPARE(db.tables().contains("_sgab_users"), false);   // internal: hidden from data views and exports

        Auth::LoginResult ok = st.login(" ALICE ", "Wonder-land-1");
        QVERIFY2(ok.ok, qPrintable(ok.error));
        QCOMPARE(ok.user.name, QStringLiteral("Alice"));
        QVERIFY(ok.user.isAdmin());
        Auth::LoginResult unknown = st.login("nobody", "Wonder-land-1");
        Auth::LoginResult wrong = st.login("bob", "Builder-98");
        QVERIFY(!unknown.ok && !wrong.ok);
        QCOMPARE(unknown.error, wrong.error);   // the same message: no hint which user names exist

        // 5 wrong passwords lock the account, even for the right password, until the time is over
        const QDateTime t0 = QDateTime::currentDateTimeUtc();
        for (int i = 0; i < 4; ++i) QVERIFY(!st.login("bob", "nope-nope-1", t0).ok);   // 1 failure above + 4
        Auth::LoginResult locked = st.login("bob", "Builder-99", t0.addSecs(1));
        QVERIFY(!locked.ok);
        QVERIFY(locked.lockedSeconds > 0);
        QVERIFY(locked.error.contains("Try again"));
        QVERIFY(st.login("bob", "Builder-99", t0.addSecs(31)).ok);   // 30 s later
        QCOMPARE(st.user("bob").failed, 0);
        // admins can unlock
        for (int i = 0; i < 5; ++i) st.login("bob", "nope-nope-1", t0.addSecs(40));
        QVERIFY(!st.login("bob", "Builder-99", t0.addSecs(41)).ok);
        QVERIFY(st.unlock("bob"));
        QVERIFY(st.login("bob", "Builder-99", t0.addSecs(42)).ok);

        // disabled accounts: refused (said only after the right password)
        QVERIFY(st.setActive("bob", false, &err));
        Auth::LoginResult dis = st.login("bob", "Builder-99");
        QVERIFY(!dis.ok);
        QVERIFY(dis.error.contains("disabled"));
        QVERIFY(st.login("bob", "bad-bad-bad").error.contains("Wrong"));
        QVERIFY(st.setActive("bob", true, &err));

        // the last administrator stays
        QVERIFY(!st.removeUser("alice", &err));
        QVERIFY(!st.setRole("alice", "user", &err));
        QVERIFY(!st.setActive("alice", false, &err));
        QVERIFY(st.setRole("bob", "admin", &err));
        QVERIFY(st.setRole("alice", "user", &err));
        QCOMPARE(st.adminCount(), 1);

        // passwords: reset, change (needs the current one)
        QVERIFY(st.setPassword("bob", "New-builder-1", 8, &err, true));
        QVERIFY(st.user("bob").mustChange);
        QVERIFY(!st.changePassword("bob", "wrong-current", "Newer-builder-2", 8, &err));
        QVERIFY(st.changePassword("bob", "New-builder-1", "Newer-builder-2", 8, &err));
        QVERIFY(!st.user("bob").mustChange);
        QVERIFY(st.login("bob", "Newer-builder-2").ok);
        QVERIFY(!st.login("bob", "New-builder-1").ok);

        // the history has the events, the users list never has hashes
        QVariantList h = st.history(500);
        QVERIFY(h.size() > 10);
        foreach (const Auth::User &u, st.users()) QVERIFY(!u.toMap().contains("password_hash"));
        db.close();
        // no password is anywhere in the database file
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        const char *pws[] = {"Wonder-land-1", "Builder-99", "Newer-builder-2", "New-builder-1"};
        for (int i = 0; i < 4; ++i) QVERIFY2(!bytes.contains(pws[i]), pws[i]);
        QVERIFY(bytes.contains("pbkdf2_sha256$"));
    }

    void formsLockedUntilSignIn()
    {
        const QString path = newDb();
        addUsers(path);
        ScriptModule m;
        m.code = "var events = [];\n"
                 "function app_login(user, role) { events.push('in:' + user + ':' + role); lblResult.text = auth.fullName + '|' + auth.role + '|' + auth.signedIn; }\n"
                 "function app_logout(user) { events.push('out:' + user); }\n";
        AppRuntime *rt = start(secureProject(path), QList<ScriptModule>() << m);
        QVERIFY(rt->isLocked());
        QCOMPARE(rt->currentForm(), QStringLiteral("Login"));
        QVERIFY(!rt->canOpenForm("Main"));
        rt->showForm("Main");
        QCOMPARE(rt->currentForm(), QStringLiteral("Login"));   // refused
        QString err;
        QVERIFY(!rt->login("sam", "Sam-pass-2", &err));
        QVERIFY(err.contains("Wrong"));
        QVERIFY(rt->isLocked());

        QVERIFY2(rt->login("Sam", "Sam-pass-1", &err), qPrintable(err));
        QVERIFY(!rt->isLocked());
        QCOMPARE(rt->currentForm(), QStringLiteral("Main"));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("Sam Lee|user|true"));
        // roles per form
        QVERIFY(!rt->canOpenForm("Admin"));
        QVERIFY(!rt->canOpenForm("Edit"));
        rt->showForm("Admin");
        QCOMPARE(rt->currentForm(), QStringLiteral("Main"));
        QCOMPARE(rt->openableForms(), QStringList() << "Main");
        bool ok = false;
        QCOMPARE(rt->scripts()->evaluate("auth.hasRole('admin') + ',' + auth.canOpen('Admin') + ',' + app.currentUser()", "javascript", &ok),
                 QStringLiteral("false,false,sam"));

        // the Sign out button (built-in action)
        qobject_cast<QPushButton *>(rt->widget("btnOut"))->click();
        QVERIFY(rt->isLocked());
        QCOMPARE(rt->currentForm(), QStringLiteral("Login"));
        QCOMPARE(rt->scripts()->evaluate("events.join(' ')", "javascript", &ok), QStringLiteral("in:sam:user out:sam"));

        // an editor opens Edit, not Admin; an admin opens everything
        QVERIFY(rt->login("eve", "Eve-pass-1", &err));
        QVERIFY(rt->canOpenForm("Edit"));
        QVERIFY(!rt->canOpenForm("Admin"));
        QVERIFY(rt->login("boss", "Boss-pass-1", &err));   // switching user signs the first one out
        QVERIFY(rt->canOpenForm("Admin") && rt->canOpenForm("Edit"));
        QCOMPARE(rt->openableForms(), QStringList() << "Main" << "Admin" << "Edit");
        rt->showForm("Admin");
        QCOMPARE(rt->currentForm(), QStringLiteral("Admin"));
        QCOMPARE(rt->scripts()->evaluate("auth.isAdmin + ',' + auth.users().length + ',' + auth.userCount()", "javascript", &ok),
                 QStringLiteral("true,3,3"));
        delete rt;
    }

    void loginPanelSignsIn()
    {
        const QString path = newDb();
        addUsers(path);
        AppRuntime *rt = start(secureProject(path));
        LoginPanel *lp = qobject_cast<LoginPanel *>(rt->widget("loginPanel"));
        QVERIFY(lp);
        QCOMPARE(lp->mode(), LoginPanel::SignIn);
        QLineEdit *user = lp->findChild<QLineEdit *>("loginUser");
        QLineEdit *pass = lp->findChild<QLineEdit *>("loginPassword");
        QPushButton *go = lp->findChild<QPushButton *>("loginButton");
        QVERIFY(user && pass && go);
        QCOMPARE(pass->echoMode(), QLineEdit::Password);
        user->setText("sam");
        pass->setText("wrong-pass-1");
        go->click();
        QVERIFY(rt->isLocked());
        QVERIFY(pass->text().isEmpty());   // never left in the box
        QLabel *msg = lp->findChild<QLabel *>("loginMessage");
        QVERIFY(msg && msg->text().contains("Wrong"));
        pass->setText("Sam-pass-1");
        go->click();
        QVERIFY(rt->isSignedIn());
        QCOMPARE(rt->currentUser().name, QStringLiteral("sam"));
        QVERIFY(pass->text().isEmpty());
        UserMenuWidget *menu = qobject_cast<UserMenuWidget *>(rt->widget("userMenu"));
        QVERIFY(menu);
        QCOMPARE(menu->findChild<QLabel *>("umName")->text(), QStringLiteral("Sam Lee"));
        // the User Manager works only for administrators
        UserManagerWidget *um = qobject_cast<UserManagerWidget *>(rt->widget("userManager"));
        QVERIFY(um);
        QVERIFY(!um->findChildren<QPushButton *>().first()->isEnabled());
        rt->logout();
        QCOMPARE(menu->findChild<QLabel *>("umName")->text(), QStringLiteral("Not signed in"));
        QString err;
        QVERIFY(rt->login("boss", "Boss-pass-1", &err));
        QVERIFY(um->findChildren<QPushButton *>().first()->isEnabled());
        delete rt;
    }

    void builtInScreenAndFirstAdmin()
    {
        // sign-in required, but no login form and no users yet
        Project p = secureProject(newDb(), false);
        p.allowSignUp = false;
        AppRuntime *rt = start(p);
        QVERIFY(rt->isLocked());
        const QString lf = rt->loginForm();
        QVERIFY(!lf.isEmpty());
        QCOMPARE(rt->currentForm(), lf);
        LoginPanel *lp = rt->form(lf)->findChild<LoginPanel *>();
        QVERIFY(lp);
        QCOMPARE(lp->mode(), LoginPanel::FirstAdmin);
        QString err;
        QVERIFY(!rt->createAccount("first", "Strong-pass-1", "Strong-pass-2", QString(), &err));   // confirmation differs
        QVERIFY2(rt->createAccount("first", "Strong-pass-1", "Strong-pass-1", "First Admin", &err), qPrintable(err));
        QVERIFY(rt->currentUser().isAdmin());
        QCOMPARE(lp->mode(), LoginPanel::SignIn);
        rt->logout();
        // no self sign-up unless the app allows it
        QVERIFY(!rt->createAccount("mallory", "Strong-pass-1", "Strong-pass-1", QString(), &err));
        delete rt;

        Project p2 = p;
        p2.allowSignUp = true;
        p2.signUpRole = "admin";   // ignored: sign-up never makes administrators
        rt = start(p2);
        QVERIFY2(rt->createAccount("newbie", "Strong-pass-3", "Strong-pass-3", QString(), &err), qPrintable(err));
        QCOMPARE(rt->currentUser().role, QStringLiteral("user"));
        delete rt;
    }

    void optionalSignInAndRoleForms()
    {
        // sign-in not required: forms without roles are open, a form with roles needs the role
        const QString path = newDb();
        addUsers(path);
        Project p = secureProject(path);
        p.loginRequired = false;
        AppRuntime *rt = start(p);
        QVERIFY(!rt->isLocked());
        QCOMPARE(rt->currentForm(), QStringLiteral("Main"));
        QVERIFY(rt->canOpenForm("Main"));
        QVERIFY(!rt->canOpenForm("Admin"));
        QString err;
        QVERIFY(rt->login("boss", "Boss-pass-1", &err));
        QVERIFY(rt->canOpenForm("Admin"));
        rt->logout();
        QVERIFY(!rt->canOpenForm("Admin"));
        delete rt;
    }

    void scriptApiInEveryLanguage_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("code");
        QTest::newRow("javascript") << "javascript" << "function check() { lblResult.text = auth.user + '/' + auth.role + '/' + auth.hasRole('admin'); }\n";
        QTest::newRow("vba") << "vba" << "Sub Check()\n    lblResult.Text = Auth.User & \"/\" & Auth.Role & \"/\" & Auth.HasRole(\"admin\")\nEnd Sub\n";
        QTest::newRow("csharp") << "csharp" << "public class Sec {\n    public static void check() {\n        lblResult.Text = Auth.User + \"/\" + Auth.Role + \"/\" + Auth.HasRole(\"admin\");\n    }\n}\n";
        QTest::newRow("java") << "java" << "public class Sec {\n    public static void check() {\n        lblResult.setText(auth.user + \"/\" + auth.role + \"/\" + auth.hasRole(\"admin\"));\n    }\n}\n";
        QTest::newRow("cpp") << "cpp" << "void check() {\n    lblResult.text = auth.user + \"/\" + auth.role + \"/\" + auth.hasRole(\"admin\");\n}\n";
        QTest::newRow("r") << "r" << "check <- function() {\n    lblResult$text <- paste(auth$user, auth$role, tolower(auth$hasRole(\"admin\")), sep = \"/\")\n}\n";
        QTest::newRow("python") << "python" << "def check():\n    lblResult.text = '%s/%s/%s' % (auth.user, auth.role, str(auth.hasRole('admin')).lower())\n";
    }

    void scriptApiInEveryLanguage()
    {
        QFETCH(QString, language);
        QFETCH(QString, code);
        if (language == QLatin1String("python") && !PythonBridge::isAvailable()) QSKIP("Python 3 is not installed");
        const QString path = newDb();
        addUsers(path);
        ScriptModule m;
        m.language = language;
        m.name = "Sec";
        m.code = code;
        AppRuntime *rt = start(secureProject(path), QList<ScriptModule>() << m);
        QString err;
        QVERIFY(rt->login("eve", "Eve-pass-1", &err));
        QVERIFY2(rt->scripts()->callFunction("check"), qPrintable(rt->outputLog().join("\n")));
        if (language == QLatin1String("python")) QVERIFY(rt->scripts()->waitForPython(20000));
        QCOMPARE(qobject_cast<QLabel *>(rt->widget("lblResult"))->text(), QStringLiteral("eve/editor/false"));
        delete rt;
    }

    void scriptsManageAccounts()
    {
        const QString path = newDb();
        addUsers(path);
        AppRuntime *rt = start(secureProject(path));
        QString err;
        QVERIFY(rt->login("boss", "Boss-pass-1", &err));
        bool ok = false;
        QCOMPARE(rt->scripts()->evaluate("auth.addUser('kim', 'Kim-pass-77', 'editor', 'Kim N')", "javascript", &ok), QStringLiteral("true"));
        QCOMPARE(rt->scripts()->evaluate("auth.addUser('kim2', 'short')", "javascript", &ok), QStringLiteral("false"));
        QVERIFY(rt->scripts()->evaluate("auth.lastError()", "javascript", &ok).contains("8"));
        QCOMPARE(rt->scripts()->evaluate("auth.userInfo('kim').role + ',' + auth.userInfo('kim').fullName", "javascript", &ok), QStringLiteral("editor,Kim N"));
        QCOMPARE(rt->scripts()->evaluate("auth.removeUser('boss')", "javascript", &ok), QStringLiteral("false"));   // not the signed-in account
        QCOMPARE(rt->scripts()->evaluate("auth.checkPassword('password')", "javascript", &ok).isEmpty(), false);
        // the hash never reaches scripts
        QVERIFY(!rt->scripts()->evaluate("JSON.stringify(auth.users())", "javascript", &ok).contains("pbkdf2"));
        delete rt;
    }

    void projectSettingsRoundTrip()
    {
        Project p = secureProject(newDb());
        p.minPasswordLength = 12;
        p.allowSignUp = true;
        p.signUpRole = "viewer";
        p.autoSignOutMinutes = 15;
        Project q;
        QVERIFY(Project::fromBytes(p.toBytes(), q));
        QVERIFY(q.loginRequired);
        QCOMPARE(q.loginForm, QStringLiteral("Login"));
        QCOMPARE(q.minPasswordLength, 12);
        QVERIFY(q.allowSignUp);
        QCOMPARE(q.signUpRole, QStringLiteral("viewer"));
        QCOMPARE(q.autoSignOutMinutes, 15);
        QCOMPARE(q.form("Admin")->roles, QStringLiteral("admin"));
        QVERIFY(q.roles().contains("editor") && q.roles().contains("viewer"));
        // a project without sign-in writes no login section (older builders read it unchanged)
        Project plain = Project::createDefault();
        QVERIFY(!plain.toJson().contains("login"));
    }

    void aiDesignerMakesLoginScreen()
    {
        Database db;
        QVERIFY(db.open(newDb()));
        db.exec("CREATE TABLE Sales (Region TEXT, Amount REAL)");
        Project p = Project::createDefault();
        QString err;
        // misspelled kinds are understood too
        QJsonObject spec = AppSpec::parse("{\"title\":\"Sign in\",\"items\":[{\"kind\":\"heading\",\"text\":\"Welcome\"},"
                                          "{\"kind\":\"loggin\",\"title\":\"Sales\"},{\"kind\":\"usermenu\"}]}", &err);
        AppSpec::Compiled c = AppSpec::compile(spec, &db, p);
        QVERIFY2(c.ok, qPrintable(c.errors.join("; ")));
        QStringList types;
        foreach (const WidgetItem &w, c.form.widgets) types << w.type;
        QVERIFY2(types.contains("LoginPanel"), qPrintable(types.join(",")));
        QVERIFY(types.contains("UserMenu"));
        QVERIFY(AppSpec::guide().contains("\"kind\":\"login\""));
    }

    // ---------------------------------------------------------------- face and fingerprint
    void signInKeysAreStored()
    {
        const QString path = newDb();
        addUsers(path);
        Database db;
        QVERIFY(db.open(path));
        Auth::UserStore st(&db);
        const QByteArray secret("very recognisable data");
        QVERIFY(st.keys(Auth::FaceKey).isEmpty());
        QString err;
        QVERIFY(!st.setKey("nobody", Auth::FaceKey, secret, &err));
        QVERIFY2(st.setKey("SAM", Auth::FaceKey, "first", &err), qPrintable(err));
        QVERIFY(st.setKey("sam", Auth::FaceKey, secret, &err));                 // replaces the first
        QVERIFY(st.setKey("eve", Auth::FaceKey, "eve", &err));
        QVERIFY(st.setKey("sam", Auth::FingerprintKey, "finger", &err));
        QCOMPARE(st.keys(Auth::FaceKey).size(), 2);
        QCOMPARE(st.keys(Auth::FaceKey, "Sam").first().data, secret);
        QCOMPARE(st.keys(Auth::FingerprintKey).first().user, QStringLiteral("sam"));
        QVERIFY(!db.tables().contains("_sgab_signin_keys"));
        // a row given to another account in the file does not open that account
        db.query("UPDATE _sgab_signin_keys SET username = 'boss' WHERE username = 'eve'");
        QCOMPARE(st.keys(Auth::FaceKey).size(), 1);
        db.query("DELETE FROM _sgab_signin_keys WHERE username = 'boss'");

        // changing your own password keeps them; a reset by the administrator and removal do not
        QVERIFY(st.changePassword("sam", "Sam-pass-1", "Sam-pass-2", 8, &err));
        QCOMPARE(st.keys(Auth::FaceKey, "sam").size(), 1);
        QVERIFY(st.setPassword("sam", "Sam-pass-3", 8, &err));
        QVERIFY(st.keys(Auth::FaceKey, "sam").isEmpty() && st.keys(Auth::FingerprintKey, "sam").isEmpty());
        QVERIFY(st.setKey("eve", Auth::FaceKey, secret, &err));
        QVERIFY(st.removeUser("eve", &err));
        QCOMPARE(db.query("SELECT COUNT(*) FROM _sgab_signin_keys").rows.first().value(0).toInt(), 0);

        // disabled and locked accounts stay out
        QVERIFY(st.loginWithKey("sam", Auth::FaceKey).ok);
        QVERIFY(st.setActive("sam", false, &err));
        QVERIFY(!st.loginWithKey("sam", Auth::FaceKey).ok);
        QVERIFY(st.setActive("sam", true, &err));
        for (int i = 0; i < 5; ++i) st.login("sam", "wrong-pass-9");
        QVERIFY(!st.loginWithKey("sam", Auth::FaceKey).ok);
        QVERIFY(st.unlock("sam"));

        // an exported database has none
        QVERIFY(st.setKey("sam", Auth::FaceKey, secret, &err));
        db.close();
        QVERIFY(Auth::UserStore::stripKeys(path));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(!bytes.contains("_sgab_signin_keys"));
        QVERIFY(!bytes.contains(QByteArray("face\nsam\n" + secret).toBase64()));
        f.close();
        QVERIFY(db.open(path));
        QVERIFY(st.login("sam", "Sam-pass-3").ok);
    }

    void helloFormats()
    {
        Hello::Key k;
        const QByteArray good = FakeHello::authData(0x45) + QByteArray(16, '\0') + QByteArray::fromHex("0004") + "abcd" + FakeHello::coseKey(7);
        QVERIFY(Hello::readNewKey(good, &k));
        QCOMPARE(k.id, QByteArray("abcd"));
        Hello::PublicKey p;
        QVERIFY(Hello::readPublicKey(k.publicKey, &p));
        QCOMPARE(p.algorithm, -7);
        QCOMPARE(p.x, QByteArray(32, 7));
        QCOMPARE(p.y, QByteArray(32, 8));
        for (int n = 0; n < good.size(); ++n) QVERIFY(!Hello::readNewKey(good.left(n), &k));       // cut anywhere: refused
        QByteArray other = good;
        other[0] = char(other.at(0) ^ 1);
        QVERIFY(!Hello::readNewKey(other, &k));                       // made for another app
        QVERIFY(Hello::checkAuthData(FakeHello::authData(0x05)));
        QVERIFY(!Hello::checkAuthData(FakeHello::authData(0x01)));    // nobody checked who it was
        const QByteArray rsa = QByteArray::fromHex("a401030339010020590100") + QByteArray(256, 9) + QByteArray::fromHex("2143010001");
        QVERIFY(Hello::readPublicKey(rsa, &p));
        QCOMPARE(p.algorithm, -257);
        QCOMPARE(p.e, QByteArray::fromHex("010001"));
        QCOMPARE(Hello::rawEcdsa(QByteArray::fromHex("3007020100020200ff")), QByteArray(63, '\0') + char(0xff));
        QVERIFY(Hello::rawEcdsa(QByteArray::fromHex("3006020101020101") + "x").isEmpty());
        QVERIFY(Hello::rawEcdsa("nonsense").isEmpty());
    }

#ifdef Q_OS_WIN
    void helloSignatureOnWindows()
    {
        // a real key pair from Windows: the check used for Windows Hello takes its signature, and no other
        BCRYPT_ALG_HANDLE alg = 0;
        BCRYPT_KEY_HANDLE key = 0;
        QCOMPARE(int(BCryptOpenAlgorithmProvider(&alg, L"ECDSA_P256", 0, 0)), 0);
        QCOMPARE(int(BCryptGenerateKeyPair(alg, &key, 256, 0)), 0);
        QCOMPARE(int(BCryptFinalizeKeyPair(key, 0)), 0);
        QByteArray blob(200, '\0');
        ULONG n = 0;
        QCOMPARE(int(BCryptExportKey(key, 0, L"ECCPUBLICBLOB", reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), &n, 0)), 0);
        const QByteArray x = blob.mid(8, 32), y = blob.mid(40, 32);
        const QByteArray cose = QByteArray::fromHex("a5010203262001215820") + x + QByteArray::fromHex("225820") + y;
        QByteArray hash = Auth::sha256("message"), sig(64, '\0');
        QCOMPARE(int(BCryptSignHash(key, 0, reinterpret_cast<PUCHAR>(hash.data()), 32, reinterpret_cast<PUCHAR>(sig.data()), 64, &n, 0)), 0);
        BCryptDestroyKey(key);
        BCryptCloseAlgorithmProvider(alg, 0);
        auto integer = [](QByteArray v) {
            while (v.size() > 1 && v.at(0) == 0 && !(uchar(v.at(1)) & 0x80)) v.remove(0, 1);
            if (uchar(v.at(0)) & 0x80) v.prepend('\0');
            return QByteArray("\x02") + char(v.size()) + v;
        };
        const QByteArray body = integer(sig.left(32)) + integer(sig.mid(32));
        const QByteArray der = QByteArray("\x30") + char(body.size()) + body;
        QVERIFY(Hello::checkWindowsSignature(cose, "message", der));
        QVERIFY(!Hello::checkWindowsSignature(cose, "massage", der));
        QByteArray bad = der;
        bad[bad.size() - 1] = char(bad.at(bad.size() - 1) ^ 1);
        QVERIFY(!Hello::checkWindowsSignature(cose, "message", bad));
        // the real provider answers without a fingerprint reader too
        const Hello::Status s = Hello::status();
        QVERIFY(s.available || !s.reason.isEmpty());
        // sign-in data is encrypted for this Windows user
        const QByteArray safe = Auth::protect("secret face");
        QVERIFY(safe.startsWith("dpapi:") && !QByteArray::fromBase64(safe.mid(6)).contains("secret face"));
        QCOMPARE(Auth::unprotect(safe), QByteArray("secret face"));
    }
#endif

#ifndef SGAB_NO_LLM
    void faceModelReadsAPicture()
    {
        const QString data = QStringLiteral(SGAB_TEST_DATA);
        Face::Engine e;
        QString err;
        QVERIFY(!e.load(data + "/face_astronaut.jpg", &err));         // not a model
        QVERIFY2(e.load(QStringLiteral(SGAB_FACE_MODEL), &err), qPrintable(err));
        const QImage photo(data + "/face_astronaut.jpg");             // NASA portrait, public domain
        QVERIFY(!photo.isNull());
        const QVector<Face::Detection> found = e.detect(photo);
        QCOMPARE(found.size(), 1);
        const Face::Detection f = found.first();
        QVERIFY(f.points[0].x() < f.points[2].x() && f.points[2].x() < f.points[1].x());     // eye, nose, eye
        QVERIFY(f.points[2].y() < f.points[3].y());
        const Face::Template t = e.describe(photo, f);
        QCOMPARE(t.size(), 128);
        QVERIFY(qAbs(Face::similarity(t, t) - 1) < 1e-4);
        // the same face bigger, darker, tilted and off centre
        QImage other(640, 480, QImage::Format_RGB32);
        other.fill(QColor(90, 90, 100));
        QPainter p(&other);
        p.translate(330, 250);
        p.rotate(12);
        p.scale(1.5, 1.5);
        p.drawImage(QPointF(-128, -128), photo);
        p.resetTransform();
        p.fillRect(other.rect(), QColor(0, 0, 0, 90));
        p.end();
        const QVector<Face::Detection> again = e.detect(other);
        QCOMPARE(again.size(), 1);
        QVERIFY(Face::similarity(t, e.describe(other, again.first())) > 0.75);
        // a flat picture seen from the side: narrower, but the nose does not move between eyes and mouth
        QImage flat(640, 480, QImage::Format_RGB32);
        flat.fill(QColor(90, 90, 100));
        QPainter q(&flat);
        q.setRenderHint(QPainter::SmoothPixmapTransform);
        q.setTransform(QTransform(1.2, 0.1, 0, 1.7, 150, 20));
        q.drawImage(QPointF(0, 0), photo);
        q.end();
        const QVector<Face::Detection> side = e.detect(flat);
        QCOMPARE(side.size(), 1);
        QVERIFY2(qAbs(side.first().turn() - f.turn()) < 0.08, qPrintable(QString("%1 %2").arg(side.first().turn()).arg(f.turn())));
        // no face
        QImage empty(320, 240, QImage::Format_RGB32);
        empty.fill(Qt::gray);
        QVERIFY(e.detect(empty).isEmpty());
    }

    void faceSessionSignsIn()
    {
        const QList<Face::Person> people = QList<Face::Person>() << person("sam", 1) << person("eve", 2);
        const QList<double> look = QList<double>() << 0 << 0 << 0, toLeft = QList<double>() << 0.1 << 0.18 << 0.3, back = QList<double>() << 0.2 << 0.05;
        const QList<double> toRight = QList<double>() << -0.1 << -0.18 << -0.3;
        qint64 now = 0;
        {
            Face::Session s(Face::Session::SignIn, people, 1);
            ScriptedEyes eyes;
            eyes.who = 1;
            QCOMPARE(int(feed(s, eyes, &now, look).step), int(Face::State::TurnLeft));
            QCOMPARE(int(feed(s, eyes, &now, toRight).step), int(Face::State::TurnLeft));    // the wrong way
            QCOMPARE(int(feed(s, eyes, &now, toLeft).step), int(Face::State::Back));
            const Face::State st = feed(s, eyes, &now, back);
            QCOMPARE(int(st.step), int(Face::State::Done));
            QCOMPARE(st.user, QStringLiteral("sam"));
        }
        {   // a photo: it never turns
            Face::Session s(Face::Session::SignIn, people, -1);
            ScriptedEyes eyes;
            eyes.who = 2;
            QList<double> still;
            for (int i = 0; i < 200; ++i) still << 0.02 * (i % 3);
            const Face::State st = feed(s, eyes, &now, still);
            QCOMPARE(int(st.step), int(Face::State::Failed));
            QVERIFY(st.user.isEmpty() && !st.stranger);
        }
        {   // two photos, one from the front and one from the side: no movement in between
            Face::Session s(Face::Session::SignIn, people, 1);
            ScriptedEyes eyes;
            eyes.who = 1;
            feed(s, eyes, &now, look);
            QCOMPARE(int(feed(s, eyes, &now, QList<double>() << 0 << 0.35 << 0.35 << 0.35).step), int(Face::State::TurnLeft));
        }
        {   // somebody else takes over for the turn, or for the last look
            Face::Session s(Face::Session::SignIn, people, 1);
            ScriptedEyes eyes;
            eyes.who = 1;
            feed(s, eyes, &now, look);
            eyes.who = 2;
            QCOMPARE(int(feed(s, eyes, &now, toLeft).step), int(Face::State::TurnLeft));
            eyes.who = 1;
            feed(s, eyes, &now, toLeft);
            eyes.who = 2;
            QCOMPARE(int(feed(s, eyes, &now, back).step), int(Face::State::Back));
        }
        {   // a stranger
            Face::Session s(Face::Session::SignIn, people);
            ScriptedEyes eyes;
            eyes.who = 9;
            const Face::State st = feed(s, eyes, &now, look + look + look);
            QCOMPARE(int(st.step), int(Face::State::Failed));
            QVERIFY(st.stranger);
        }
        {   // nobody there
            Face::Session s(Face::Session::SignIn, people);
            ScriptedEyes eyes;
            eyes.who = -1;
            const Face::State st = feed(s, eyes, &now, look);
            QVERIFY(!st.over() && !st.hint.isEmpty());
            now += 40000;
            QCOMPARE(int(feed(s, eyes, &now, look).step), int(Face::State::Failed));
        }
    }

    void faceAndFingerprintInTheApp()
    {
        const QString path = newDb();
        addUsers(path);
        Project p = secureProject(path);
        FakeHello hello;
        Hello::setProvider(&hello);
        QString err;
        {   // not offered unless the Login Panel says so
            AppRuntime *rt = start(p);
            QVERIFY(!rt->keyOffered(Auth::FaceKey));
            QVERIFY(!rt->loginWithKey(Auth::FingerprintKey, &err));
            QVERIFY(rt->isLocked());
            delete rt;
        }
        p.forms[0].widgets[0].props["faceSignIn"] = true;
        p.forms[0].widgets[0].props["fingerprintSignIn"] = true;
        AppRuntime *rt = start(p);
        LoginPanel *lp = qobject_cast<LoginPanel *>(rt->widget("loginPanel"));
        QPushButton *face = lp->findChild<QPushButton *>("loginFace"), *finger = lp->findChild<QPushButton *>("loginFingerprint");
        QVERIFY(face && finger && !face->isHidden() && !finger->isHidden());
        QLabel *msg = lp->findChild<QLabel *>("loginMessage");

        // the "camera": plays the steps of a person through the real session
        int who = 5;
        rt->setFaceAsker([&who](const Face::Session &session, const QString &, QWidget *) {
            Face::Session s = session;
            ScriptedEyes eyes;
            eyes.who = who;
            qint64 now = 0;
            const QList<double> all = QList<double>() << 0 << 0 << 0 << 0 << 0 << 0 << 0 << 0 << 0 << 0 << 0.1 << 0.18 << 0.3 << 0.1 << 0 << -0.1 << -0.18 << -0.3
                                                      << -0.1 << 0 << 0.1 << 0.18 << 0.3 << 0.1 << 0 << 0;
            return feed(s, eyes, &now, all);
        });
        face->click();                                           // nobody has set up a face yet
        QVERIFY(rt->isLocked());
        QVERIFY(msg->text().contains("No face is set up"));
        finger->click();
        QVERIFY(msg->text().contains("No fingerprint is set up"));
        QVERIFY(!rt->setUpKey(Auth::FaceKey, 0, &err));          // sign in first

        QVERIFY(rt->login("sam", "Sam-pass-1", &err));
        QVERIFY2(rt->setUpKey(Auth::FaceKey, 0, &err), qPrintable(err));
        QVERIFY2(rt->setUpKey(Auth::FingerprintKey, 0, &err), qPrintable(err));
        QVERIFY(rt->hasKey(Auth::FaceKey) && rt->hasKey(Auth::FingerprintKey) && !rt->hasKey(Auth::FaceKey, "eve"));
        bool ok = false;
        QCOMPARE(rt->scripts()->evaluate("auth.hasFace() + ',' + auth.hasFingerprint() + ',' + auth.hasFace('eve')", "javascript", &ok), QStringLiteral("true,true,false"));
        rt->logout();

        face->click();
        QCOMPARE(rt->currentUser().name, QStringLiteral("sam"));
        QCOMPARE(rt->currentForm(), QStringLiteral("Main"));
        rt->logout();
        finger->click();
        QCOMPARE(rt->currentUser().name, QStringLiteral("sam"));
        QVERIFY(!rt->canOpenForm("Admin"));                      // the person's own role, as with the password
        rt->logout();
        QCOMPARE(rt->scripts()->evaluate("auth.loginWithFace() + ',' + auth.user", "javascript", &ok), QStringLiteral("true,sam"));
        rt->logout();

        // the same face cannot open a second account
        QVERIFY(rt->login("eve", "Eve-pass-1", &err));
        QVERIFY(!rt->setUpKey(Auth::FaceKey, 0, &err));
        QVERIFY(err.contains("another account"));
        rt->logout();

        // wrong answers from Windows Hello
        hello.wrongKey = true;
        QVERIFY(!rt->loginWithKey(Auth::FingerprintKey, &err));
        hello.wrongKey = false;
        hello.noPersonCheck = true;
        QVERIFY(!rt->loginWithKey(Auth::FingerprintKey, &err));
        hello.noPersonCheck = false;
        hello.cancel = true;
        QVERIFY(!rt->loginWithKey(Auth::FingerprintKey, &err));
        hello.cancel = false;
        hello.available = false;
        finger->click();
        QVERIFY(msg->text().contains("not set up"));
        hello.available = true;
        QVERIFY(rt->isLocked());

        // strangers: refused, and after five the camera is closed for a while, for everybody
        who = 77;
        for (int i = 0; i < 5; ++i) { QVERIFY(!rt->loginWithKey(Auth::FaceKey, &err)); QVERIFY2(err.contains("not recognised"), qPrintable(err)); }
        who = 5;
        QVERIFY(!rt->loginWithKey(Auth::FaceKey, &err));
        QVERIFY(err.contains("paused"));
        QVERIFY(rt->isLocked());
        QVERIFY(rt->login("sam", "Sam-pass-1", &err));           // the password still works
        QVERIFY(rt->removeKey(Auth::FingerprintKey));
        rt->logout();
        QVERIFY(!rt->loginWithKey(Auth::FingerprintKey, &err));
        delete rt;
        Hello::setProvider(0);
    }

    void faceDialogShowsTheSteps()
    {
        struct Film : Face::PictureSource {
            QTimer t;
            Film() { connect(&t, &QTimer::timeout, this, [this]() { QImage i(640, 480, QImage::Format_RGB32); i.fill(QColor(150, 140, 130)); emit picture(i); }); }
            void start(int) override { t.start(5); }
            void stop() override { t.stop(); }
        };
        struct Actor : ScriptedEyes {
            int n = 0;
            QVector<Face::Detection> detect(const QImage &i) override
            {
                static const double turns[] = {0, 0, 0, 0.1, 0.18, 0.3, 0.1, 0};
                turn = turns[qMin(n++, 7)];
                return ScriptedEyes::detect(i);
            }
        };
        Actor *actor = new Actor;
        actor->who = 1;
        Face::FaceDialog d(Face::Session(Face::Session::SignIn, QList<Face::Person>() << person("sam", 1), 1), "Test", 0, new Film, actor);
        QTimer::singleShot(15000, &d, SLOT(reject()));
        QCOMPARE(d.exec(), int(QDialog::Accepted));
        QCOMPARE(d.result().user, QStringLiteral("sam"));
        // a PC without a camera says so
        if (Face::WebCamera::count() == 0) {
            Face::FaceDialog none(Face::Session(Face::Session::SignIn, QList<Face::Person>()), "Test");
            QTimer::singleShot(500, &none, SLOT(reject()));
            none.exec();
            QCOMPARE(int(none.result().step), int(Face::State::Failed));
            QVERIFY(none.result().instruction.contains("camera"));
        }
    }

    void setUpWindowNeedsThePassword()
    {
        int asked = 0, made = 0;
        SignInKeysDialog::Handlers h;
        h.confirm = [&asked](const QString &p, QString *e) { ++asked; if (p != QLatin1String("right")) *e = "wrong"; return p == QLatin1String("right"); };
        h.isSetUp = [&made](Auth::KeyKind) { return made > 0; };
        h.problem = [](Auth::KeyKind k) { return k == Auth::FingerprintKey ? QStringLiteral("no reader") : QString(); };
        h.setUp = [&made](Auth::KeyKind, QWidget *, QString *) { ++made; return true; };
        h.remove = [&made](Auth::KeyKind) { made = 0; };
        SignInKeysDialog d(0, "Sam", QList<Auth::KeyKind>() << Auth::FaceKey << Auth::FingerprintKey, h);
        QPushButton *set = d.findChild<QPushButton *>("setUpFace"), *del = d.findChild<QPushButton *>("removeFace");
        QLineEdit *pw = d.findChild<QLineEdit *>("keysPassword");
        QVERIFY(!d.findChild<QPushButton *>("setUpFingerprint")->isEnabled());
        set->click();
        pw->setText("bad");
        set->click();
        QCOMPARE(made, 0);
        pw->setText("right");
        set->click();
        QCOMPARE(made, 1);
        QCOMPARE(asked, 2);
        QVERIFY(!del->isHidden());
        del->click();                // the password is asked once per window
        QCOMPARE(made, 0);
        QVERIFY(del->isHidden());
    }
#endif

    void widgetsCreateInDesigner()
    {
        foreach (const QString &t, QStringList() << "LoginPanel" << "UserManager" << "UserMenu") {
            const WidgetType *wt = WidgetRegistry::instance().type(t);
            QVERIFY(wt);
            QCOMPARE(wt->category, QStringLiteral("Security"));
            QWidget parent;
            QWidget *w = WidgetFactory::create(item(t, "w1", QRect(0, 0, wt->defaultSize.width(), wt->defaultSize.height())), &parent, true);
            QVERIFY(w);
            QCOMPARE(WidgetFactory::typeOf(w), t);
        }
    }
};

QTEST_MAIN(TestAuth)
#include "test_auth.moc"

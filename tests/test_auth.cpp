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

#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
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

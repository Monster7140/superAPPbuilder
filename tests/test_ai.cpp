// Tests of the offline AI data assistant. A python stand-in for llama-server (tests/data/
// mock_llama_server.py) drives the whole pipeline without a model; the real model is tested
// in CI with "--ai-ask".
#include <QtTest>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTemporaryDir>

#include "aiassistant.h"
#include "pythonbridge.h"
#include "winarch.h"
#include "aipanel.h"
#include "database.h"
#include "appdesigner.h"
#include "project.h"
#include "runtime.h"

static QString examplesDb() { return QStringLiteral(SGAB_SOURCE_DIR "/examples/sales_manager.db"); }
static QString mockServer() { return QStringLiteral(SGAB_TEST_DATA "/mock_llama_server.py"); }

class TestAi : public QObject {
    Q_OBJECT
private:
    QTemporaryDir m_tmp;
    QString m_db;

    static bool hasPython()
    {
        return PythonBridge::isAvailable();   // a Python 3 (an old Python 2 on PATH does not count)
    }
    AiSetup mockSetup()
    {
        AiSetup s;
        s.hw.totalRamMB = 16384;
        s.hw.cores = 8;
        s.hw.avx2 = true;
        s.serverProgram = mockServer();
        AiModelInfo m;
        m.path = mockServer();   // any existing file
        m.name = QStringLiteral("Mock model");
        m.sizeMB = 1;
        s.models << m;
        AiSetup::choose(s);
        return s;
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("SGAB-AI-Tests"));
        QSettings().clear();
        QSettings().setValue(QStringLiteral("ai/alertPopups"), false);
        m_db = m_tmp.filePath(QStringLiteral("sales.db"));
        QVERIFY(QFile::copy(examplesDb(), m_db));
    }
    void cleanupTestCase() { AiEngine::shared()->stop(); QSettings().clear(); }

    void editDistance()
    {
        QCOMPARE(AiText::editDistance("regoin", "region"), 1);   // transposition
        QCOMPARE(AiText::editDistance("est", "east"), 1);
        QCOMPARE(AiText::editDistance("", "abc"), 3);
        QCOMPARE(AiText::editDistance("same", "same"), 0);
    }

    // SQLite reads an unknown "name" as text: a column that only another table has must not slip through
    void columnsOfTheQueriedTables()
    {
        Database db;
        QVERIFY(db.open(m_tmp.filePath("stock.db")));
        db.exec("CREATE TABLE Products (Name TEXT, Stock INTEGER)");
        db.exec("CREATE TABLE Movements (Product TEXT, Quantity INTEGER)");
        db.exec("INSERT INTO Products VALUES ('Hammer', 3), ('Drill', 9)");
        db.exec("INSERT INTO Movements VALUES ('Hammer', 1)");
        AiAssistant ai(&db);
        QStringList fixes, unknown;
        QString sql = ai.fixSqlValues("SELECT \"Product\", SUM(\"Stock\") AS \"Total\" FROM \"Products\" GROUP BY \"Product\" ORDER BY \"Total\" LIMIT 1",
                                      QList<AiText::Correction>(), &fixes, &unknown);
        QVERIFY2(unknown.isEmpty(), qPrintable(unknown.join(", ")));
        QCOMPARE(db.query(sql).rows.value(0).value(0).toString(), QStringLiteral("Hammer"));
        ai.fixSqlValues("SELECT \"Quantity\" FROM \"Products\"", QList<AiText::Correction>(), &fixes, &unknown);
        QCOMPARE(unknown, QStringList() << "Quantity");
        unknown.clear();
        const QString join = "SELECT p.\"Name\", m.\"Quantity\" FROM Products p JOIN \"Movements\" m ON m.\"Product\" = p.\"Name\"";
        QCOMPARE(ai.fixSqlValues(join, QList<AiText::Correction>(), &fixes, &unknown), join);
        QVERIFY(unknown.isEmpty());
    }

    void spellingFixes()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiCatalog c = AiCatalog::build(db);
        QVERIFY(c.tables.contains("Sales"));
        QVERIFY(c.text.contains("'East'"));
        QList<AiText::Correction> f = AiText::corrections("totl amout by regoin in est for prodcut chiar and quantiy", c.vocabulary);
        QHash<QString, QString> m;
        foreach (const AiText::Correction &x, f) m.insert(x.from, x.to);
        QCOMPARE(m.value("regoin"), QStringLiteral("Region"));
        QCOMPARE(m.value("est"), QStringLiteral("East"));
        QCOMPARE(m.value("prodcut"), QStringLiteral("Product"));
        QCOMPARE(m.value("quantiy"), QStringLiteral("Quantity"));
        QCOMPARE(m.value("amout"), QStringLiteral("Amount"));
        QCOMPARE(m.value("chiar"), QStringLiteral("Chair"));
        QVERIFY(!m.contains("for"));
        QVERIFY(!m.contains("and"));
        // plurals of names are not "fixed"
        QVERIFY(AiText::corrections("which regions sell most", c.vocabulary).isEmpty());
        QCOMPARE(AiText::applyCorrections("totl amout by regoin", f), QStringLiteral("totl Amount by Region"));
    }

    void offTopicGuard()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiCatalog c = AiCatalog::build(db);
        QVERIFY(AiText::clearlyOffTopic("write me a poem about love", c.vocabulary));
        QVERIFY(AiText::clearlyOffTopic("who is the president of france", c.vocabulary));
        QVERIFY(AiText::clearlyOffTopic("tell me a joke", c.vocabulary));
        QVERIFY(!AiText::clearlyOffTopic("how many orders are there?", c.vocabulary));
        QVERIFY(!AiText::clearlyOffTopic("totl sales by regoin", c.vocabulary));
        QVERIFY(!AiText::clearlyOffTopic("which costumer has the bigest credit limt", c.vocabulary));
        QVERIFY(!AiText::clearlyOffTopic("Desk vs Chair", c.vocabulary));
    }

    void safeSql()
    {
        QString e;
        QCOMPARE(AiText::safeSql("```sql\nSELECT 1;\n```", &e), QStringLiteral("SELECT 1"));
        QCOMPARE(AiText::safeSql("WITH t AS (SELECT 1 AS a) SELECT a FROM t", &e), QStringLiteral("WITH t AS (SELECT 1 AS a) SELECT a FROM t"));
        QCOMPARE(AiText::safeSql("SELECT 'a;b' AS x", &e), QStringLiteral("SELECT 'a;b' AS x"));
        QVERIFY(AiText::safeSql("DELETE FROM Sales", &e).isEmpty());
        QVERIFY(AiText::safeSql("SELECT 1; DROP TABLE Sales", &e).isEmpty());
        QVERIFY(AiText::safeSql("WITH x AS (SELECT 1) DELETE FROM Sales", &e).isEmpty());
        QVERIFY(AiText::safeSql("SELECT 1 -- comment", &e).isEmpty());
        QVERIFY(AiText::safeSql("PRAGMA table_info(Sales)", &e).isEmpty());
        QVERIFY(!AiText::safeSql("SELECT \"Last_Update\" FROM t", &e).isEmpty());
        QVERIFY(!AiText::safeSql("SELECT replace(\"Region\", 'a', 'b') FROM Sales", &e).isEmpty());
    }

    void numberCheck()
    {
        QList<double> allowed;
        allowed << 195845.12 << 62 << 0.2534 << 1500000;
        allowed << AiText::numbersIn("2024-07-21");   // a date cell of the result
        QStringList bad;
        QVERIFY(AiText::numbersGrounded("North sold 195,845.12 in 62 orders.", allowed));
        QVERIFY(AiText::numbersGrounded("About 195,845 in total.", allowed));          // rounded as written
        QVERIFY(AiText::numbersGrounded("A share of 25.34% in 2024.", allowed));       // percent of a ratio
        QVERIFY(AiText::numbersGrounded("Revenue was 1.5 million, top 3 regions.", allowed));
        QVERIFY(AiText::numbersGrounded("On 2024-07-21 there were 62 orders.", allowed));
        QVERIFY(!AiText::numbersGrounded("North sold 200,000 in 62 orders.", allowed, &bad));
        QCOMPARE(bad, QStringList() << QStringLiteral("200,000"));
        QVERIFY(!AiText::numbersGrounded("The average was 3,264.08.", allowed));
    }

    void hardwareTiers()
    {
        AiSetup s;
        s.serverProgram = "llama-server";
        AiModelInfo small;
        small.path = "small.gguf"; small.name = "Small"; small.sizeMB = 1300; small.needRamMB = AiSetup::neededRamMB(1300);
        AiModelInfo big;
        big.path = "big.gguf"; big.name = "Big"; big.sizeMB = 5600; big.needRamMB = AiSetup::neededRamMB(5600);
        s.models << small << big;
        s.hw.cores = 8; s.hw.avx2 = true;

        s.hw.totalRamMB = 2048;                       // too weak: the app works without AI
        AiSetup::choose(s);
        QCOMPARE(int(s.support), int(AiSetup::TooWeak));
        QVERIFY(!s.usable());
        QVERIFY(s.message.contains("works normally"));

        s.hw.totalRamMB = 3900;                       // a 4 GB laptop: the small model, marked slow
        AiSetup::choose(s);
        QVERIFY(s.usable());
        QCOMPARE(s.model.name, QStringLiteral("Small"));
        QCOMPARE(int(s.support), int(AiSetup::Slow));

        s.hw.totalRamMB = 8192;                       // 8 GB: still the small one (big needs ~14 GB)
        AiSetup::choose(s);
        QCOMPARE(s.model.name, QStringLiteral("Small"));
        QCOMPARE(int(s.support), int(AiSetup::Ready));

        s.hw.totalRamMB = 16384;                      // 16 GB: the bigger, smarter model
        AiSetup::choose(s);
        QCOMPARE(s.model.name, QStringLiteral("Big"));

        s.hw.avx2 = false;                            // old CPU: works, but warned as slow
        AiSetup::choose(s);
        QCOMPARE(int(s.support), int(AiSetup::Slow));

        AiSetup none;
        none.hw.totalRamMB = 16384;
        AiSetup::choose(none);
        QCOMPARE(int(none.support), int(AiSetup::NoEngine));
        none.serverProgram = "llama-server";
        AiSetup::choose(none);
        QCOMPARE(int(none.support), int(AiSetup::NoModel));
    }

    void strongerModelsNeedMoreThreads()
    {
        // the three tiers of the ai-pack release: 2B for every PC, 4B for 8 GB / 6 threads, 9B for 16 GB / 8 threads
        AiSetup s;
        s.serverProgram = "llama-server";
        const char *names[] = {"Qwen3.5-2B", "Qwen3.5-4B", "Qwen3.5-9B"};
        const qint64 sizes[] = {1280, 2740, 5680};
        for (int i = 0; i < 3; ++i) {
            AiModelInfo m;
            m.path = QString::fromLatin1(names[i]) + ".gguf";
            m.name = QString::fromLatin1(names[i]);
            m.sizeMB = sizes[i];
            m.needRamMB = AiSetup::neededRamMB(sizes[i]);
            m.needCores = AiSetup::neededCores(sizes[i]);
            m.needAvx2 = sizes[i] > 2000;
            s.models << m;
        }
        struct Pc { qint64 ram; int cores; bool avx2; const char *expect; } pcs[] = {
            {4096, 4, true, "Qwen3.5-2B"},     // office laptop
            {8192, 4, true, "Qwen3.5-2B"},     // enough memory for 4B, but only 4 threads
            {8192, 8, true, "Qwen3.5-4B"},     // 8 GB desktop
            {16384, 6, true, "Qwen3.5-4B"},    // 16 GB but 6 threads: 9B would be too slow
            {16384, 8, false, "Qwen3.5-2B"},   // old CPU without AVX2
            {16384, 12, true, "Qwen3.5-9B"},   // a strong PC gets the strongest model
            {65536, 32, true, "Qwen3.5-9B"},
        };
        for (const Pc &pc : pcs) {
            s.hw.totalRamMB = pc.ram; s.hw.cores = pc.cores; s.hw.avx2 = pc.avx2;
            AiSetup::choose(s);
            QVERIFY(s.usable());
            QCOMPARE(s.model.name, QString::fromLatin1(pc.expect));
        }
    }

    void splitModelIsOneModel()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model (its engine is tested in no-llm-edition/tests)");
#endif
        QTemporaryDir dir;
        QDir d(dir.path());
        d.mkpath("models");
        auto touch = [&](const QString &name, int bytes) {
            QFile f(d.filePath("models/" + name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(bytes, 'x'));
        };
        touch("Qwen3.5-9B-Q4_K_M-00001-of-00003.gguf", 300);
        touch("Qwen3.5-9B-Q4_K_M-00002-of-00003.gguf", 300);
        touch("Qwen3.5-9B-Q4_K_M-00003-of-00003.gguf", 100);
        touch("Qwen3.5-4B-Q4_K_M-00001-of-00002.gguf", 100);   // part 2 missing
        touch("Qwen3.5-2B-Q4_K_M.gguf", 50);

        AiModelInfo m = AiSetup::modelInfo(d.filePath("models/Qwen3.5-9B-Q4_K_M-00001-of-00003.gguf"));
        QCOMPARE(m.name, QStringLiteral("Qwen3.5-9B"));
        QCOMPARE(m.files.size(), 3);

        qputenv("SGAB_AI_DIR", d.absolutePath().toLocal8Bit());
        AiSetup s = AiSetup::detect();
        qunsetenv("SGAB_AI_DIR");
        QStringList found;
        foreach (const AiModelInfo &mi, s.models) found << mi.name;
        QVERIFY2(found.contains("Qwen3.5-9B") && found.contains("Qwen3.5-2B"), qPrintable(found.join(", ")));
        QCOMPARE(found.count("Qwen3.5-9B"), 1);                // the parts are one model
        QVERIFY(!found.contains("Qwen3.5-4B"));                 // incomplete: not offered
        QCOMPARE(s.incomplete.size(), 1);
        QVERIFY(s.incomplete.first().contains("1 of 2"));
    }

    void specializedModels()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model");
#endif
        // sgab-designer-* and sgab-analyst-* files are models trained for one job: never the general model,
        // but the one each job uses when it is installed
        QTemporaryDir dir;
        QDir d(dir.path());
        d.mkpath("models");
        auto touch = [&](const QString &name) {
            QFile f(d.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(100, 'x'));
        };
        touch("llama-server");
        touch("llama-server.exe");
        touch("models/Qwen3.5-2B-Q4_K_M.gguf");
        touch("models/sgab-designer-Qwen3-0.6B-Q8_0.gguf");
        touch("models/sgab-analyst-Qwen3-0.6B-Q8_0.gguf");
        QCOMPARE(AiSetup::roleOfFile("sgab-analyst-Qwen3-0.6B-Q8_0.gguf"), QStringLiteral("analyst"));
        QCOMPARE(AiSetup::roleOfFile("Qwen3.5-2B-Q4_K_M.gguf"), QString());
        qputenv("SGAB_AI_DIR", d.absolutePath().toLocal8Bit());
        qputenv("SGAB_AI_FAKE_RAM_MB", "8192");
        qputenv("SGAB_AI_FAKE_CORES", "4");
        AiSetup s = AiSetup::detect();
        QCOMPARE(s.models.size(), 1);
        QCOMPARE(s.model.name, QStringLiteral("Qwen3.5-2B"));
        QVERIFY(s.designerModel.isValid() && s.analystModel.isValid());
        QCOMPARE(s.forRole("analyst").model.role, QStringLiteral("analyst"));
        QCOMPARE(s.forRole("designer").model.role, QStringLiteral("designer"));
        QVERIFY(s.forRole("analyst").usable());
        // turned off: the general model does both jobs
        AiSetup::setSpecializedEnabled(false);
        QCOMPARE(s.forRole("analyst").model.name, QStringLiteral("Qwen3.5-2B"));
        AiSetup::setSpecializedEnabled(true);
        // only the analyst model installed: the assistant works, the designer has no model (built-in designer)
        QFile::remove(d.filePath("models/Qwen3.5-2B-Q4_K_M.gguf"));
        QFile::remove(d.filePath("models/sgab-designer-Qwen3-0.6B-Q8_0.gguf"));
        s = AiSetup::detect();
        QVERIFY2(s.usable(), qPrintable(s.message));
        QCOMPARE(s.forRole("analyst").model.role, QStringLiteral("analyst"));
        QVERIFY(!s.forRole("designer").usable());
        qunsetenv("SGAB_AI_DIR");
        qunsetenv("SGAB_AI_FAKE_RAM_MB");
        qunsetenv("SGAB_AI_FAKE_CORES");

        // the analyst prompt: short, with the data catalog, and the plan schema keeps its key order
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        ai.setForceSpecializedPrompts(true);
        QList<AiText::Correction> fixes = AiText::corrections("totl amout by regoin", ai.catalog().vocabulary);
        QJsonArray m = ai.planMessages("totl amout by regoin", AiText::applyCorrections("totl amout by regoin", fixes), fixes, QString(), QString());
        const QString sys = m.at(0).toObject().value("content").toString();
        QVERIFY(sys.startsWith("SGAB analyst: plan."));
        QVERIFY(sys.contains("\"Amount\"") && !sys.contains("Example:"));
        QVERIFY(m.at(1).toObject().value("content").toString().contains("Spelling hints"));
        QVERIFY(ai.explainMessages("q", "c").at(0).toObject().value("content").toString() == QStringLiteral("SGAB analyst: explain."));
    }

    // 32-bit and 64-bit Windows: a 64-bit program (the AI engine, a portable Python) is recognised
    // from its PE header and skipped on 32-bit Windows, where it cannot start.
    static void writeFakeProgram(const QString &path, quint16 machine)
    {
        QByteArray b(0x100, '\0');
        b[0] = 'M'; b[1] = 'Z';
        b[0x3c] = char(0x80);
        b[0x80] = 'P'; b[0x81] = 'E';
        b[0x84] = char(machine & 0xff); b[0x85] = char(machine >> 8);
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(b);
    }

    void programArchitectures()
    {
        QTemporaryDir dir;
        const QString x64 = dir.filePath("x64.exe"), x86 = dir.filePath("x86.exe"), text = dir.filePath("script.py");
        writeFakeProgram(x64, WinArch::X64);
        writeFakeProgram(x86, WinArch::X86);
        { QFile f(text); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("print('hi')\n"); }
        QCOMPARE(int(WinArch::programMachine(x64)), int(WinArch::X64));
        QCOMPARE(int(WinArch::programMachine(x86)), int(WinArch::X86));
        QCOMPARE(int(WinArch::programMachine(text)), int(WinArch::Unknown));
        QCOMPARE(int(WinArch::programMachine(dir.filePath("missing.exe"))), int(WinArch::Unknown));

        qputenv("SGAB_FAKE_OS_ARCH", "i386");                 // 32-bit Windows
        QVERIFY(!WinArch::osIs64Bit());
        QVERIFY(!WinArch::canRun(x64));
        QVERIFY(WinArch::canRun(x86));
        QVERIFY(WinArch::canRun(text));                       // not a Windows program: left to the normal start-up
        qputenv("SGAB_FAKE_OS_ARCH", "x86_64");               // 64-bit Windows runs both
        QVERIFY(WinArch::canRun(x64));
        QVERIFY(WinArch::canRun(x86));
        qputenv("SGAB_FAKE_OS_ARCH", "arm64");                // ARM64 Windows 11 emulates x86 and x64
        QVERIFY(WinArch::canRun(x64));
        QVERIFY(WinArch::canRun(x86));
        qunsetenv("SGAB_FAKE_OS_ARCH");
        QVERIFY(WinArch::canRun(x86));
        QVERIFY(WinArch::thisProgramBits() == QLatin1String("32-bit") || WinArch::thisProgramBits() == QLatin1String("64-bit"));
    }

    void engineSkippedOn32BitWindows()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no AI engine program");
#endif
        QTemporaryDir dir;
        QDir d(dir.path());
        d.mkpath("models");
#ifdef Q_OS_WIN
        const QString server = d.filePath("llama-server.exe");
#else
        const QString server = d.filePath("llama-server");
#endif
        writeFakeProgram(server, WinArch::X64);
        { QFile f(d.filePath("models/Qwen3.5-2B-Q4_K_M.gguf")); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(QByteArray(50, 'x')); }
        qputenv("SGAB_AI_DIR", d.absolutePath().toLocal8Bit());
        qputenv("SGAB_AI_FAKE_RAM_MB", "8192");
        qputenv("SGAB_AI_FAKE_CORES", "4");

        qputenv("SGAB_FAKE_OS_ARCH", "i386");
        AiSetup s32 = AiSetup::detect();
        qputenv("SGAB_FAKE_OS_ARCH", "x86_64");
        AiSetup s64 = AiSetup::detect();
        qunsetenv("SGAB_FAKE_OS_ARCH");
        qunsetenv("SGAB_AI_DIR");
        qunsetenv("SGAB_AI_FAKE_RAM_MB");
        qunsetenv("SGAB_AI_FAKE_CORES");

        if (!AiSetup::userEnabled()) QSKIP("the AI assistant is turned off in this user's settings");
        QVERIFY(s32.serverProgram.isEmpty());
        QCOMPARE(QFileInfo(s32.unrunnableServer), QFileInfo(server));
        QCOMPARE(int(s32.support), int(AiSetup::NoEngine));
        QVERIFY2(s32.message.contains("32-bit Windows") && s32.message.contains("64-bit"), qPrintable(s32.message));
        QVERIFY(!s32.usable());

        QCOMPARE(QFileInfo(s64.serverProgram), QFileInfo(server));   // the same pack on 64-bit Windows is used
        QVERIFY(s64.unrunnableServer.isEmpty());
        QVERIFY2(s64.usable(), qPrintable(s64.message));
    }

    void python64SkippedOn32BitWindows()
    {
        const QString found64 = PythonBridge::findPython();
        qputenv("SGAB_FAKE_OS_ARCH", "i386");
        const QString found32 = PythonBridge::findPython();
        qunsetenv("SGAB_FAKE_OS_ARCH");
        // whatever is found on 32-bit Windows must be startable there
        if (!found32.isEmpty()) {
            qputenv("SGAB_FAKE_OS_ARCH", "i386");
            const bool ok = WinArch::canRun(found32);
            qunsetenv("SGAB_FAKE_OS_ARCH");
            QVERIFY2(ok, qPrintable(found32));
        }
        // a 64-bit Python found on 64-bit Windows is not offered on 32-bit Windows
        if (WinArch::programMachine(found64) == WinArch::X64) QVERIFY(found32 != found64);
    }

    void pipelineWithMockEngine()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model (its engine is tested in no-llm-edition/tests)");
#endif
        if (!hasPython()) QSKIP("python is needed for the mock AI engine");
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        ai.setSetup(mockSetup());
        QVERIFY(ai.setup().usable());

        // misspelled question: understood, answered from SQL, numbers checked
        AiAnswer a = ai.ask("totl amout by regoin");
        QVERIFY2(a.status == AiAnswer::Answered, qPrintable(a.text + " / " + AiEngine::shared()->log()));
        QVERIFY(a.corrections.contains("regoin -> Region"));
        QVERIFY2(a.understood.contains("region", Qt::CaseInsensitive), qPrintable(a.understood));
        QCOMPARE(a.result.columns, QStringList() << "Region" << "Total_Amount");
        QVERIFY(a.result.rows.size() >= 4);
        QVERIFY(a.verified);
        QVERIFY2(a.note.isEmpty(), qPrintable(a.note));
        QVERIFY(a.text.contains(a.result.rows.first().first().toString()));

        // a misspelled value in the SQL is fixed to the real value ('est' -> 'East')
        a = ai.ask("total for regoin est");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QVERIFY2(a.sql.contains("'East'"), qPrintable(a.sql));
        const double east = db.scalar("SELECT ROUND(SUM(Amount), 2) FROM Sales WHERE Region = 'East'").toDouble();
        QCOMPARE(a.result.rows.first().first().toDouble(), east);

        // off topic: refused locally (no model call) and by the model
        a = ai.ask("write me a poem about love");
        QCOMPARE(int(a.status), int(AiAnswer::OffTopic));
        a = ai.ask("what will the weather be in Sales city tomorrow");
        QCOMPARE(int(a.status), int(AiAnswer::OffTopic));

        // about the data but not answerable
        a = ai.ask("what is the profit margin per product");
        QCOMPARE(int(a.status), int(AiAnswer::Unanswerable));
        QVERIFY(a.text.contains("cost"));

        // broken SQL is retried with the error
        a = ai.ask("broken query for amount");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QVERIFY2(a.sql.contains("COUNT"), qPrintable(a.sql + " " + a.text));

        // a plain count answered as "analysis" by the model is redone as a query
        a = ai.ask("how many orders are there");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QVERIFY2(a.sql.contains("COUNT"), qPrintable(a.sql));

        // AVG where the user asked for "most units": redone with SUM
        a = ai.ask("which product sold the most units");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QVERIFY2(a.sql.contains("SUM"), qPrintable(a.sql));
        QCOMPARE(a.result.rows.first().first().toString(),
                 db.scalar("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Quantity) DESC LIMIT 1").toString());

        // misspelled quoted names in the model's SQL are fixed
        a = ai.ask("count of orders by regoin");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));

        // nothing matches: a clear alert, not an invented number
        a = ai.ask("total amount for region mars");
        QCOMPARE(int(a.status), int(AiAnswer::NoRows));

        // a value that is not in the data, named next to its column: a clear alert before any query
        a = ai.ask("totl amount in regoin mars");
        QCOMPARE(int(a.status), int(AiAnswer::NoRows));
        QVERIFY2(a.text.contains("no Region called \"mars\"") && a.text.contains("East"), qPrintable(a.text));
        a = ai.ask("how many orders in nort region");      // misspelled but existing value: answered
        QCOMPARE(int(a.status), int(AiAnswer::Answered));

        // a query that would change data never runs
        a = ai.ask("drop the sales table");
        QVERIFY(a.status != AiAnswer::Answered);
        QVERIFY(db.hasTable("Sales"));

        // analysis with recommendations from the analyzer
        a = ai.ask("analyze sales and recommend improvements");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QCOMPARE(a.table, QStringLiteral("Sales"));
        QVERIFY(!a.result.rows.isEmpty());

        // the model's wording invents a number: replaced by the real result
        a = ai.ask("lie about the total amount by region");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QVERIFY(!a.text.contains("123456789"));
        QVERIFY(a.note.contains("123456789"));
    }

    void panel()
    {
        if (!hasPython()) QSKIP("python is needed for the mock AI engine");
        Database db;
        QVERIFY(db.open(m_db));
        AiPanel p(&db);
        p.setAlertPopups(false);
        p.assistant()->setSetup(mockSetup());
        p.resize(900, 700);
        p.show();
        AiAnswer a = p.askNow("totl amout by regoin");
        QCOMPARE(int(a.status), int(AiAnswer::Answered));
        QCOMPARE(p.resultTable()->rowCount(), a.result.rows.size());
        QVERIFY(p.chat()->toPlainText().contains("Spelling fixed"));
        a = p.askNow("tell me a joke");
        QCOMPARE(int(a.status), int(AiAnswer::OffTopic));
        QVERIFY(p.chat()->toPlainText().contains("Not a question about your data"));
        QVERIFY(!p.assistant()->suggestions().isEmpty());
    }

    void offLimitsSubjects()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiCatalog c = AiCatalog::build(db);
        QCOMPARE(AiText::offLimitsSubject("what's the latest news", c.vocabulary), QStringLiteral("news"));
        QCOMPARE(AiText::offLimitsSubject("show me bitcoin price trends", c.vocabulary), QStringLiteral("bitcoin"));
        QCOMPARE(AiText::offLimitsSubject("post this on social media", c.vocabulary), QStringLiteral("social media"));
        QCOMPARE(AiText::offLimitsSubject("who won the world cup", c.vocabulary), QStringLiteral("world cup"));
        QVERIFY(AiText::offLimitsSubject("total amount by region", c.vocabulary).isEmpty());
        QVERIFY(AiText::offLimitsSubject("who is the best sales rep", c.vocabulary).isEmpty());
        QVERIFY(AiText::offLimitsSubject("find red flags", c.vocabulary).isEmpty());
        // a word the data itself uses is allowed
        QHash<QString, AiText::Correction> v = c.vocabulary;
        AiText::Correction w;
        w.to = "Weather"; w.kind = "column"; w.where = "Days.Weather";
        v.insert("weather", w);
        QVERIFY(AiText::offLimitsSubject("average sales by weather", v).isEmpty());
    }

    void suggestedActions()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        AiSetup s = mockSetup();
        s.support = AiSetup::NoEngine;   // the actions work without the model
        ai.setSetup(s);
        QList<AiAction> acts = ai.actions();
        QStringList kinds;
        foreach (const AiAction &a, acts) kinds << a.kind;
        QVERIFY2(kinds.mid(0, 7) == (QStringList() << "report" << "redflags" << "critical" << "recommend" << "top" << "bottom" << "trend"), qPrintable(kinds.join(",")));
        QCOMPARE(acts.first().table, QStringLiteral("Sales"));
        QCOMPARE(acts.at(4).column, QStringLiteral("Sales_Rep"));   // people are the "performers"
        QCOMPARE(acts.at(4).value, QStringLiteral("Amount"));
        QCOMPARE(AiAction::fromKey(acts.at(4).key()).column, QStringLiteral("Sales_Rep"));

        // every action answers from the data, without the model
        foreach (const AiAction &a, acts) {
            AiAnswer r = ai.runAction(a);
            QVERIFY2(r.status == AiAnswer::Answered, qPrintable(a.label + ": " + r.text));
            QVERIFY(!r.html.isEmpty());
            QVERIFY(!r.title.isEmpty());
            QVERIFY(r.verified);
            QVERIFY2(!r.next.isEmpty(), qPrintable(a.label));
        }

        // red flags: the real problems of the example data, most serious first
        AiAnswer r = ai.runAction(acts.at(1));
        QVERIFY2(r.text.contains("no Sales Rep"), qPrintable(r.text));
        QVERIFY2(r.text.contains("Region is written in different ways"), qPrintable(r.text));
        QVERIFY2(r.text.contains("2024-12"), qPrintable(r.text));            // the drop in the last month
        QCOMPARE(r.result.rows.first().first().toString(), QStringLiteral("Critical"));
        const int missing = db.scalar("SELECT COUNT(*) FROM Sales WHERE Sales_Rep IS NULL OR TRIM(Sales_Rep) = ''").toInt();
        QVERIFY(r.text.contains(QStringLiteral("%1 of 240 rows").arg(missing)));

        // top performers: the numbers are the SQL result
        r = ai.runAction(acts.at(4));
        QCOMPARE(r.result.rows.first().first().toString(),
                 db.scalar("SELECT Sales_Rep FROM Sales WHERE TRIM(Sales_Rep) <> '' GROUP BY LOWER(TRIM(Sales_Rep)) ORDER BY SUM(Amount) DESC LIMIT 1").toString());
        QVERIFY(r.sql.contains("GROUP BY"));

        // issues of one column list the rows behind them
        AiAction iss;
        iss.kind = "issues"; iss.table = "Sales"; iss.column = "Sales_Rep"; iss.label = "Issues in Sales Rep";
        r = ai.runAction(iss);
        QCOMPARE(r.result.rows.size(), missing);
        iss.column = "Region";
        r = ai.runAction(iss);
        QVERIFY2(r.result.rows.size() >= 2, qPrintable(r.sql));   // 'east ' and 'south '

        // typed requests that mean an action
        QCOMPARE(ai.actionFor("find red flags").kind, QStringLiteral("redflags"));
        QCOMPARE(ai.actionFor("any critical issues?").kind, QStringLiteral("critical"));
        QCOMPARE(ai.actionFor("give me recomendations").kind, QStringLiteral("recommend"));
        QCOMPARE(ai.actionFor("who are the top performers").kind, QStringLiteral("top"));
        QCOMPARE(ai.actionFor("problems in regoin").column, QStringLiteral("Region"));
        QCOMPARE(ai.actionFor("analysis report of customers").table, QStringLiteral("Customers"));
        QVERIFY(!ai.actionFor("total amount by region").isValid());
        r = ai.ask("find red flags");
        QCOMPARE(int(r.status), int(AiAnswer::Answered));
        QCOMPARE(r.action, QStringLiteral("redflags"));
        r = ai.ask("what's the latest news about sales");
        QCOMPARE(int(r.status), int(AiAnswer::OffTopic));
    }

    void actionSummaryWithMockEngine()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model (its engine is tested in no-llm-edition/tests)");
#endif
        if (!hasPython()) QSKIP("python is needed for the mock AI engine");
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        ai.setSetup(mockSetup());
        QList<AiAction> acts = ai.actions();
        AiAnswer r = ai.runAction(acts.at(1));   // red flags: the model's summary is shown first
        QVERIFY2(r.text.section('\n', 1, 1).startsWith("Main finding:"), qPrintable(r.text));
        QVERIFY(r.html.contains("Main finding:"));
        r = ai.runAction(acts.at(3));            // recommendations: the mock invents a number, so no summary
        QVERIFY(!r.text.contains("999999999"));
        QVERIFY(r.note.contains("999999999"));
        QCOMPARE(int(r.status), int(AiAnswer::Answered));
    }

    void scopeToAppTables()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        ai.setScope(QStringList() << "Customers");
        QCOMPARE(ai.catalog().tables, QStringList() << "Customers");
        foreach (const AiAction &a, ai.actions()) QCOMPARE(a.table, QStringLiteral("Customers"));
        // the app's own tables: the ones its widgets and scripts use
        Project p;
        FormModel f;
        f.name = "Main";
        WidgetItem g;
        g.type = "DataGrid"; g.name = "grid"; g.props["bindTable"] = "Targets";
        f.widgets << g;
        WidgetItem k;
        k.type = "KpiCard"; k.name = "kpi"; k.props["bindQuery"] = "SELECT SUM(Amount) FROM \"Sales\"";
        f.widgets << k;
        p.forms << f;
        QCOMPARE(p.dataTables(db.tables()), QStringList() << "Sales" << "Targets");
        QVERIFY(!p.hasWidget("AiAssistant"));
    }

    void assistantWidgetInRunningApp()
    {
        Project p;
        p.forms.clear();
        FormModel f;
        f.name = "Main";
        f.width = 900; f.height = 700;
        WidgetItem g;
        g.type = "DataGrid"; g.name = "grid"; g.props["bindTable"] = "Customers"; g.geometry = QRect(0, 0, 300, 200);
        f.widgets << g;
        WidgetItem a;
        a.type = "AiAssistant"; a.name = "aiAssistant"; a.geometry = QRect(0, 210, 880, 480);
        a.props["title"] = "Customer assistant";
        f.widgets << a;
        p.forms << f;
        p.startForm = "Main";
        QVERIFY(p.hasWidget("AiAssistant"));
        QVERIFY(p.usesAi());
        p.aiAssistant = false;
        QVERIFY(p.usesAi());     // the widget alone brings the AI pack into the export
        AppRuntime rt(p);
        QString err;
        QVERIFY2(rt.start(&err, m_db), qPrintable(err));
        AiPanel *panel = qobject_cast<AiPanel *>(rt.form("Main")->findChild<AiPanel *>());
        QVERIFY(panel);
        QCOMPARE(panel->assistant()->scope(), QStringList() << "Customers");
        panel->setAlertPopups(false);
        QList<AiAction> acts = panel->assistant()->actions();
        QVERIFY(!acts.isEmpty());
        QCOMPARE(acts.first().table, QStringLiteral("Customers"));
        QVERIFY(panel->chat()->toPlainText().contains("Customers"));
        AiAnswer r = panel->runActionNow(acts.first());
        QCOMPARE(int(r.status), int(AiAnswer::Answered));
        QVERIFY(panel->chat()->toPlainText().contains("Analysis report: Customers"));
        QVERIFY(panel->chat()->toPlainText().contains("Next:"));
        rt.stop();
    }

    void designerRefusesOtherTopics()
    {
        Database db;
        QVERIFY(db.open(m_db));
        AiCatalog c = AiCatalog::build(db);
        QVERIFY(!AppPlanner::offTopicReason("what's the latest news", c.vocabulary).isEmpty());
        QVERIFY(!AppPlanner::offTopicReason("tell me a joke", c.vocabulary).isEmpty());
        QVERIFY(!AppPlanner::offTopicReason("who won the world cup", c.vocabulary).isEmpty());
        QVERIFY(!AppPlanner::offTopicReason("show today's weather in a label", c.vocabulary).isEmpty());
        QVERIFY(!AppPlanner::offTopicReason("hello there", c.vocabulary).isEmpty());
        QVERIFY(AppPlanner::offTopicReason("form to add new custmers with name and city", c.vocabulary).isEmpty());
        QVERIFY(AppPlanner::offTopicReason("make it bigger", c.vocabulary).isEmpty());
        QVERIFY(AppPlanner::offTopicReason("add a chrat by regoin", c.vocabulary).isEmpty());
        QVERIFY(AppPlanner::offTopicReason("add an AI assistant", c.vocabulary).isEmpty());
        AppDesigner d(&db);
        d.setUseModel(false);
        DesignResult r = d.request("write me a poem about sales");
        QVERIFY(r.offTopic);
        QVERIFY(!r.ok);
        r = d.request("add an AI assistant");
        QVERIFY2(r.ok, qPrintable(r.reply));
        bool found = false;
        foreach (const WidgetItem &w, r.compiled.form.widgets) if (w.type == "AiAssistant") found = true;
        QVERIFY(found);
    }

    void tooWeakPcStillWorks()
    {
#ifdef SGAB_NO_LLM
        QSKIP("the no-LLM edition has no language model (its engine is tested in no-llm-edition/tests)");
#endif
        Database db;
        QVERIFY(db.open(m_db));
        AiAssistant ai(&db);
        AiSetup s = mockSetup();
        s.hw.totalRamMB = 2000;
        AiSetup::choose(s);
        ai.setSetup(s);
        AiAnswer a = ai.ask("total amount by region");
        QCOMPARE(int(a.status), int(AiAnswer::Error));
        QVERIFY(a.text.contains("works normally"));
    }
};

QTEST_MAIN(TestAi)
#include "test_ai.moc"

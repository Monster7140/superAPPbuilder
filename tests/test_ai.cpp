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
#include "aipanel.h"
#include "database.h"

static QString examplesDb() { return QStringLiteral(SGAB_SOURCE_DIR "/examples/sales_manager.db"); }
static QString mockServer() { return QStringLiteral(SGAB_TEST_DATA "/mock_llama_server.py"); }

class TestAi : public QObject {
    Q_OBJECT
private:
    QTemporaryDir m_tmp;
    QString m_db;

    static bool hasPython()
    {
        return !QStandardPaths::findExecutable(QStringLiteral("python3")).isEmpty()
            || !QStandardPaths::findExecutable(QStringLiteral("python")).isEmpty();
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

    void pipelineWithMockEngine()
    {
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

    void tooWeakPcStillWorks()
    {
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

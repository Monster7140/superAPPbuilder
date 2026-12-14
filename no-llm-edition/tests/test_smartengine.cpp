// Unit tests of the no-LLM edition's built-in analysis engine (built with -DSGAB_NO_LLM=ON).
#include <QtTest>
#include <QTemporaryDir>

#include "aiassistant.h"
#include "database.h"
#include "smartengine.h"

class TestSmartEngine : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    Database m_db;

    double scalar(const QString &sql) { return m_db.scalar(sql).toDouble(); }
    static bool hasNumber(const AiAnswer &a, double v, double tol = 0.01)
    {
        foreach (const QVariantList &row, a.result.rows)
            foreach (const QVariant &c, row) {
                bool ok = false;
                const double d = c.toDouble(&ok);
                if (ok && qAbs(d - v) <= tol) return true;
            }
        return false;
    }

private slots:
    void initTestCase()
    {
        QSettings().setValue(QStringLiteral("ai/enabled"), true);
        const QString db = m_dir.filePath(QStringLiteral("sales.db"));
        QVERIFY(QFile::copy(QStringLiteral(SGAB_SOURCE_DIR "/examples/sales_manager.db"), db));
        QFile::setPermissions(db, QFile::ReadOwner | QFile::WriteOwner);
        QVERIFY(m_db.open(db));
    }

    void setupNeedsNoModel()
    {
        AiSetup s = AiSetup::detect();
        QVERIFY(s.usable());
        QVERIFY(s.models.isEmpty());
        QVERIFY(s.serverProgram.isEmpty());
        QString err;
        QVERIFY(!AiEngine::shared()->ensureStarted(s, &err));   // no engine program is ever started
    }

    void statistics()
    {
        SmartEngine::Fit f = SmartEngine::linearFit(QVector<double>() << 1 << 3 << 5 << 7);
        QCOMPARE(f.slope, 2.0);
        QCOMPARE(f.intercept, 1.0);
        QCOMPARE(f.r2, 1.0);
        QCOMPARE(SmartEngine::median(QVector<double>() << 5 << 1 << 3), 3.0);
        QCOMPARE(SmartEngine::median(QVector<double>() << 4 << 1 << 3 << 2), 2.5);
        QCOMPARE(SmartEngine::number(1234567.891), QStringLiteral("1,234,567.89"));
        QCOMPARE(SmartEngine::number(42), QStringLiteral("42"));
    }

    void keywordSpelling()
    {
        QCOMPARE(SmartEngine::fixKeywords(QStringLiteral("averge price")), QStringLiteral("average price"));
        QCOMPARE(SmartEngine::fixKeywords(QStringLiteral("whcih product")), QStringLiteral("which product"));
        QCOMPARE(SmartEngine::fixKeywords(QStringLiteral("how mny orders")), QStringLiteral("how many orders"));
        // ordinary words stay as they are
        QCOMPARE(SmartEngine::fixKeywords(QStringLiteral("revenue last month in the west")), QStringLiteral("revenue last month in the west"));
    }

    void answersFromTheData()
    {
        AiAssistant ai(&m_db);
        ai.setSetup(AiSetup::detect());
        AiAnswer a = ai.ask(QStringLiteral("totl amout by regoin"));
        QCOMPARE(a.status, AiAnswer::Answered);
        QVERIFY(hasNumber(a, scalar("SELECT ROUND(SUM(Amount),2) FROM Sales WHERE LOWER(TRIM(Region))='north'")));
        QVERIFY(a.corrections.contains(QStringLiteral("regoin -> Region")));

        a = ai.ask(QStringLiteral("how mny orders in nort"));
        QCOMPARE(a.status, AiAnswer::Answered);
        QVERIFY(hasNumber(a, scalar("SELECT COUNT(*) FROM Sales WHERE LOWER(TRIM(Region))='north'")));

        a = ai.ask(QStringLiteral("and in the south?"));   // follow-up keeps "how many orders"
        QCOMPARE(a.status, AiAnswer::Answered);
        QVERIFY(hasNumber(a, scalar("SELECT COUNT(*) FROM Sales WHERE LOWER(TRIM(Region))='south'")));

        a = ai.ask(QStringLiteral("top 3 products by amount"));
        QCOMPARE(a.result.rows.size(), 3);
        QCOMPARE(a.result.rows.first().value(0).toString(), m_db.scalar("SELECT Product FROM Sales GROUP BY Product ORDER BY SUM(Amount) DESC LIMIT 1").toString());

        a = ai.ask(QStringLiteral("forecast sales for the next 2 months"));
        QCOMPARE(a.status, AiAnswer::Answered);
        int forecasts = 0;
        foreach (const QVariantList &row, a.result.rows) if (row.value(2).toString() == QLatin1String("forecast")) ++forecasts;
        QCOMPARE(forecasts, 2);

        a = ai.ask(QStringLiteral("correlation between quantity and amount"));
        QCOMPARE(a.status, AiAnswer::Answered);
        QVERIFY(a.text.contains(QStringLiteral("r = ")));

        a = ai.ask(QStringLiteral("what is the profit margin of each product"));
        QCOMPARE(a.status, AiAnswer::Unanswerable);
        a = ai.ask(QStringLiteral("write me a poem"));
        QCOMPARE(a.status, AiAnswer::OffTopic);
        a = ai.ask(QStringLiteral("sales in 2019"));
        QCOMPARE(a.status, AiAnswer::NoRows);
    }

    void onlyReadOnlySql()
    {
        AiAssistant ai(&m_db);
        ai.setSetup(AiSetup::detect());
        const qint64 before = m_db.rowCount(QStringLiteral("Sales"));
        foreach (const QString &q, QStringList() << "delete all orders in the east" << "drop table sales" << "update amount to 0"
                                                 << "show orders'; DROP TABLE Sales; --") {
            AiAnswer a = ai.ask(q);
            QVERIFY(a.sql.isEmpty() || Database::isReadOnlySql(a.sql));
        }
        QCOMPARE(m_db.rowCount(QStringLiteral("Sales")), before);
    }

    void actionSummaryWithoutModel()
    {
        AiAssistant ai(&m_db);
        ai.setSetup(AiSetup::detect());
        AiAction act;
        act.kind = QStringLiteral("redflags");
        act.table = QStringLiteral("Sales");
        AiAnswer a = ai.runAction(act);
        QCOMPARE(a.status, AiAnswer::Answered);
        QVERIFY(a.html.contains(QStringLiteral("<i>")));   // the built-in summary at the top
    }
};

QTEST_MAIN(TestSmartEngine)
#include "test_smartengine.moc"

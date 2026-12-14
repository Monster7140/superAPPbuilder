#pragma once
// The built-in analysis engine of the no-LLM edition.
//
// It answers questions about the user's data without any language model: no download, no
// external program, instant answers on any PC. A question goes through these steps:
//   1. spelling: misspelled table, column and value names are fixed against the data
//      (AiText::corrections) and misspelled question words against a keyword list;
//   2. understanding: tables, columns and values named in the question (also several words long,
//      plural or by a synonym such as "revenue" for an Amount column), the aggregation ("total",
//      "average", "how many"), grouping ("by region", "per month"), ranking ("which ... the most",
//      "top 5"), filters ("in the east", "over 500", "in March 2024", "last quarter", "not north")
//      and special requests (forecast, correlation, outliers, statistics, share, comparison) are
//      found with rules, fuzzy matching and a small scoring model that picks the table;
//   3. one read-only SQL query is built from that plan and run on SQLite, so every number comes
//      from the data;
//   4. the answer is written from templates, with context worked out from the data (share of the
//      total, runner-up, gap to the average, trend direction, fit quality of a forecast).
// Classic statistics do the "AI" work: least-squares trend lines with R^2 for forecasts, Pearson
// correlation, IQR / z-score outlier detection, medians and percentiles.
#include "aiassistant.h"

#include <QSet>
#include <QSharedPointer>

struct SmFilter {
    QString column;      // column name ("" for a date filter on the plan's date column)
    QString sql;         // the SQL condition
    QString text;        // the condition in words ("Region is East")
    bool isValue = false;
    bool isDate = false;  // date filters read "in March 2024", "since ..."
    QStringList values;  // value filters: the values as written in the data
};

struct SmPlan {
    // value, group, series, toprow, list, distinct, count, forecast, correlation, outliers, stats,
    // unanswerable, clarify, offtopic
    QString kind;
    QString table;
    QString agg;          // SUM AVG MIN MAX COUNT COUNTD MEDIAN
    QString measure;      // number column (empty for COUNT)
    QString measure2;     // correlation: the second column
    QString group;        // text column to group by
    QString dateCol;      // date column of the table
    QString grain;        // month year quarter week day weekday
    bool desc = true;
    bool ranked = false;  // the user asked for the most / least
    bool share = false;
    int limit = 0;
    int horizon = 3;      // forecast: periods ahead
    QString entity;       // "orders", "rows": what a COUNT(*) counts
    QList<SmFilter> filters;
    QString reason;       // unanswerable / clarify: why
    QString countTarget;  // COUNTD: the text column counted
    bool followUp = false;
    QStringList explicitParts;   // what the question itself said: measure agg group grain table rank special
    bool valid() const { return !kind.isEmpty(); }
};

class SmartEngine {
public:
    SmartEngine(Database *db, const AiCatalog &catalog);
    // Turns a (spelling-fixed) question into a plan. previous: the plan of the last question, for
    // follow-ups such as "and in the west?" or "now by product".
    SmPlan plan(const QString &question, const SmPlan *previous = 0);
    // Runs the plan and fills the answer (status, text, sql, rows, understood).
    void answer(const SmPlan &plan, AiAnswer &a);

    // Fuzzy fix of question words against the engine's keyword list ("averge" -> "average").
    static QString fixKeywords(const QString &text, QStringList *fixes = 0, const QSet<QString> &protect = QSet<QString>());
    static bool isKeyword(const QString &word);   // a word the engine understands (never "corrected" into a data name)
    // A short summary of the findings of a ready-made action, written from templates.
    static QString summarize(const QString &what, const QStringList &facts);
    // Plain-language description of a plan ("Total Amount per Region in Sales, Region is East").
    QString describe(const SmPlan &p) const;

    // Statistics helpers (also unit tested)
    struct Fit { double slope = 0, intercept = 0, r2 = 0; int n = 0; };
    static Fit linearFit(const QVector<double> &y);
    static double median(QVector<double> v);
    static QString number(double v);

private:
    struct Col { QString table, name, kind; QString phrase; bool money = false, qty = false, price = false, id = false; };
    struct Val { QString table, column, value; };
    struct Mention {
        int start = 0, len = 0;
        QString text;
        QList<Col> cols;
        QStringList tables;
        QList<Val> vals;
        QString synonym;   // money, qty, price, rowentity
    };
    SmPlan planOne(const QString &question);
    void load();
    QList<Col> colsOf(const QString &table) const;
    Col col(const QString &table, const QString &name) const;
    QString moneyCol(const QString &table) const;
    QString qtyCol(const QString &table) const;
    QString priceCol(const QString &table) const;
    QString firstNumCol(const QString &table) const;
    QString dateColOf(const QString &table) const;
    QString groupExpr(const SmPlan &p) const;
    QString whereSql(const SmPlan &p, const QString &extra = QString()) const;
    QString aggExpr(const SmPlan &p) const;
    QString measureLabel(const SmPlan &p) const;
    QString filterWords(const SmPlan &p) const;
    QString variantNote(const SmPlan &p) const;
    QString maxDate(const QString &table, const QString &col) const;

    Database *m_db;
    const AiCatalog &m_cat;
    QList<Col> m_cols;
    QHash<QString, QList<Val> > m_values;   // lower-case value -> where it is
    QHash<QString, QString> m_tableKeys;
    QSet<QString> m_protect;                // words of the data's names and values (kept as typed)    // lower-case table name / singular -> table
};

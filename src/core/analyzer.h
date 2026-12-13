#pragma once
#include "database.h"
#include <QPair>

struct ColumnStats {
    QString name;
    QString declaredType;
    QString kind;          // "numeric", "date", "text", "empty"
    int count = 0;         // non-null values
    int nulls = 0;
    int distinct = 0;
    double sum = 0, mean = 0, median = 0, stddev = 0, min = 0, max = 0, q1 = 0, q3 = 0;
    int outliers = 0;      // IQR rule (1.5 x IQR)
    QString minText, maxText;
    QList<QPair<QString, int> > top;   // most frequent values
    int numericAsText = 0; // values stored as text that look numeric
    QVariantMap toMap() const;
};

struct Correlation {
    QString a, b;
    double r = 0;
};

struct Recommendation {
    QString severity;      // "high", "medium", "info"
    QString column;        // may be empty
    QString message;
    QVariantMap toMap() const;
};

struct TableAnalysis {
    QString table;
    qint64 rows = 0;
    int duplicateRows = 0;
    QVector<ColumnStats> columns;
    QList<Correlation> correlations;      // |r| >= 0.5
    QList<Recommendation> recommendations;
    QStringList insights;                 // plain-language findings
    QVariantMap toMap() const;
};

namespace Analyzer {
TableAnalysis analyze(Database &db, const QString &table);
double pearson(const QVector<double> &x, const QVector<double> &y);
double percentile(QVector<double> sorted, double p);
QString htmlForTable(const TableAnalysis &a);
QString htmlEscape(const QString &s);
QString formatNumber(double v, int decimals = 2);
QueryResult groupBy(Database &db, const QString &table, const QString &groupColumn, const QString &valueColumn,
                    const QString &func = QStringLiteral("SUM"), int limit = 50);
}

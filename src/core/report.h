#pragma once
#include "database.h"
#include <QDialog>
#include <QImage>
#include <QMap>
#include <QStringList>

class QTextBrowser;

// Builds HTML reports (headings, text, KPI tiles, tables, charts, analysis + recommendations).
// Charts are rendered to images: shown in the report window via document resources and
// embedded as base64 PNG when saved as HTML, so saved reports are single self-contained files.
class ReportBuilder {
public:
    explicit ReportBuilder(Database *db = 0) : m_db(db) {}
    void setDatabase(Database *db) { m_db = db; }

    void clear();
    void setTitle(const QString &title) { m_title = title; }
    QString title() const { return m_title; }
    void heading(const QString &text, int level = 2);
    void text(const QString &text);
    void html(const QString &rawHtml);
    void kpi(const QString &label, const QString &value);
    void table(const QStringList &columns, const QVector<QVariantList> &rows, const QString &caption = QString(), int maxRows = 500);
    bool tableFromSql(const QString &sql, const QString &caption = QString(), QString *error = 0);
    void tableFromVariant(const QVariant &rows, const QString &caption = QString());
    void chart(const QVariantList &rows, const QString &type = QStringLiteral("bar"), const QString &title = QString(), const QStringList &series = QStringList());
    bool chartFromSql(const QString &sql, const QString &type = QStringLiteral("bar"), const QString &title = QString(), QString *error = 0);
    void analysis(const QString &table, bool charts = true);
    void overview();                         // all tables: row counts + sources
    void fullAnalysis(const QStringList &tables = QStringList(), bool charts = true);

    QString toHtml(bool embedImages) const;   // complete HTML document
    QMap<QString, QImage> images() const { return m_images; }
    bool saveHtml(const QString &path, QString *error = 0) const;
    bool savePdf(const QString &path, QString *error = 0) const;
    bool isEmpty() const { return m_body.isEmpty(); }

    static QString css();

private:
    QString addImage(const QImage &img);
    void flushKpis();
    Database *m_db;
    QString m_title = QStringLiteral("Report");
    QString m_body;
    QStringList m_pendingKpis;
    QMap<QString, QImage> m_images;
};

class ReportWindow : public QDialog {
    Q_OBJECT
public:
    ReportWindow(const ReportBuilder &report, QWidget *parent = 0);
    static void loadInto(QTextBrowser *browser, const ReportBuilder &report);
private slots:
    void saveHtml();
    void savePdf();
    void print();
private:
    ReportBuilder m_report;
    QTextBrowser *m_view;
};

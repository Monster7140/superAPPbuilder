#include "theme.h"
#include "report.h"
#include "analyzer.h"
#include "chartwidget.h"

#include <QBuffer>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSaveFile>
#include <QTextBrowser>
#include <QTextDocument>
#include <QVBoxLayout>

using Analyzer::htmlEscape;

void ReportBuilder::clear()
{
    m_body.clear();
    m_pendingKpis.clear();
    m_images.clear();
}

void ReportBuilder::flushKpis()
{
    if (m_pendingKpis.isEmpty()) return;
    m_body += QStringLiteral("<table class='kpis' cellspacing='8'><tr>");
    foreach (const QString &k, m_pendingKpis) m_body += k;
    m_body += QStringLiteral("</tr></table>");
    m_pendingKpis.clear();
}

void ReportBuilder::heading(const QString &text, int level)
{
    flushKpis();
    level = qBound(1, level, 4);
    m_body += QStringLiteral("<h%1>%2</h%1>").arg(level).arg(htmlEscape(text));
}

void ReportBuilder::text(const QString &text)
{
    flushKpis();
    QString t = htmlEscape(text);
    t.replace('\n', QStringLiteral("<br/>"));
    m_body += QStringLiteral("<p>%1</p>").arg(t);
}

void ReportBuilder::html(const QString &rawHtml)
{
    flushKpis();
    m_body += rawHtml;
}

void ReportBuilder::kpi(const QString &label, const QString &value)
{
    m_pendingKpis << QStringLiteral("<td class='kpi'><div class='kpilabel'>%1</div><div class='kpivalue'>%2</div></td>").arg(htmlEscape(label), htmlEscape(value));
    if (m_pendingKpis.size() >= 4) flushKpis();
}

static QString cellText(const QVariant &v)
{
    if (v.isNull()) return QString();
    if (v.type() == QVariant::Double) return Analyzer::formatNumber(v.toDouble());
    if (v.type() == QVariant::LongLong || v.type() == QVariant::Int) return QString::number(v.toLongLong());
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    return v.toString();
}

void ReportBuilder::table(const QStringList &columns, const QVector<QVariantList> &rows, const QString &caption, int maxRows)
{
    flushKpis();
    if (!caption.isEmpty()) m_body += QStringLiteral("<h3>%1</h3>").arg(htmlEscape(caption));
    m_body += QStringLiteral("<table class='grid'><tr>");
    QList<int> keep;
    for (int c = 0; c < columns.size(); ++c) {
        if (columns.at(c) == QLatin1String("_id")) continue;
        keep << c;
        m_body += QStringLiteral("<th>%1</th>").arg(htmlEscape(columns.at(c)));
    }
    m_body += QStringLiteral("</tr>");
    for (int r = 0; r < rows.size() && r < maxRows; ++r) {
        m_body += QStringLiteral("<tr>");
        foreach (int c, keep) {
            QVariant v = c < rows.at(r).size() ? rows.at(r).at(c) : QVariant();
            bool num = v.type() == QVariant::Double || v.type() == QVariant::LongLong || v.type() == QVariant::Int;
            m_body += num ? QStringLiteral("<td align='right'>%1</td>").arg(htmlEscape(cellText(v))) : QStringLiteral("<td>%1</td>").arg(htmlEscape(cellText(v)));
        }
        m_body += QStringLiteral("</tr>");
    }
    m_body += QStringLiteral("</table>");
    if (rows.size() > maxRows) m_body += QStringLiteral("<p class='note'>Showing %1 of %2 rows.</p>").arg(maxRows).arg(rows.size());
}

bool ReportBuilder::tableFromSql(const QString &sql, const QString &caption, QString *error)
{
    if (!m_db) return false;
    QueryResult r = m_db->query(sql);
    if (!r.ok()) {
        if (error) *error = r.error;
        text(QStringLiteral("Query failed: ") + r.error);
        return false;
    }
    table(r.columns, r.rows, caption);
    return true;
}

void ReportBuilder::tableFromVariant(const QVariant &rowsV, const QString &caption)
{
    QVariantList rows = rowsV.toList();
    QStringList columns;
    QVector<QVariantList> data;
    foreach (const QVariant &rv, rows) {
        if (rv.type() == QVariant::Map) {
            QVariantMap m = rv.toMap();
            if (columns.isEmpty()) columns = m.keys();
            QVariantList row;
            foreach (const QString &c, columns) row << m.value(c);
            data << row;
        } else {
            QVariantList row = rv.toList();
            if (columns.isEmpty()) {
                // first row of a 2D array is the header
                foreach (const QVariant &h, row) columns << h.toString();
                continue;
            }
            data << row;
        }
    }
    table(columns, data, caption);
}

QString ReportBuilder::addImage(const QImage &img)
{
    QString name = QStringLiteral("sgab-chart-%1.png").arg(m_images.size() + 1);
    m_images.insert(name, img);
    return name;
}

void ReportBuilder::chart(const QVariantList &rows, const QString &type, const QString &title, const QStringList &series)
{
    flushKpis();
    ChartWidget c;
    c.setChartType(type);
    c.setTitle(title);
    c.setRows(rows, series);
    QString name = addImage(c.toImage(QSize(680, 320)));
    m_body += QStringLiteral("<p><img src='%1' width='680' height='320'/></p>").arg(name);
}

bool ReportBuilder::chartFromSql(const QString &sql, const QString &type, const QString &title, QString *error)
{
    if (!m_db) return false;
    QueryResult r = m_db->query(sql);
    if (!r.ok()) {
        if (error) *error = r.error;
        text(QStringLiteral("Chart query failed: ") + r.error);
        return false;
    }
    QVariantList rows;
    foreach (const QVariantList &row, r.rows) rows << QVariant(row);
    chart(rows, type, title, r.columns.mid(1));
    return true;
}

void ReportBuilder::analysis(const QString &table, bool charts)
{
    if (!m_db) return;
    flushKpis();
    TableAnalysis a = Analyzer::analyze(*m_db, table);
    m_body += Analyzer::htmlForTable(a);
    if (!charts || a.rows == 0) return;
    // Up to two charts: best categorical column vs. first numeric column, and a date trend.
    QString category, numeric, dateCol;
    foreach (const ColumnStats &s, a.columns) {
        if (numeric.isEmpty() && s.kind == QLatin1String("numeric") && !s.name.toLower().endsWith(QLatin1String("id"))) numeric = s.name;
        if (category.isEmpty() && s.kind == QLatin1String("text") && s.distinct >= 2 && s.distinct <= 25) category = s.name;
        if (dateCol.isEmpty() && s.kind == QLatin1String("date")) dateCol = s.name;
    }
    if (!category.isEmpty()) {
        QueryResult r = Analyzer::groupBy(*m_db, table, category, numeric.isEmpty() ? QStringLiteral("*") : numeric, QStringLiteral("SUM"), 12);
        QVariantList rows;
        foreach (const QVariantList &row, r.rows) rows << QVariant(row);
        chart(rows, rows.size() <= 6 ? QStringLiteral("pie") : QStringLiteral("bar"),
              numeric.isEmpty() ? QStringLiteral("Rows by %1").arg(category) : QStringLiteral("%1 by %2").arg(numeric, category));
    }
    if (!dateCol.isEmpty() && !numeric.isEmpty()) {
        QueryResult r = m_db->query(QStringLiteral("SELECT substr(%1, 1, 7) AS period, SUM(%2) FROM %3 WHERE %1 IS NOT NULL GROUP BY period ORDER BY period LIMIT 36")
                                        .arg(Database::quoteIdent(dateCol), Database::quoteIdent(numeric), Database::quoteIdent(table)));
        if (r.ok() && r.rows.size() > 1) {
            QVariantList rows;
            foreach (const QVariantList &row, r.rows) rows << QVariant(row);
            chart(rows, QStringLiteral("line"), QStringLiteral("%1 per month").arg(numeric));
            double first = r.rows.first().value(1).toDouble(), last = r.rows.last().value(1).toDouble();
            if (first != 0) {
                double change = 100.0 * (last - first) / qAbs(first);
                text(QStringLiteral("Trend: %1 went from %2 (%3) to %4 (%5), a change of %6%.")
                         .arg(numeric, Analyzer::formatNumber(first), r.rows.first().value(0).toString(), Analyzer::formatNumber(last),
                              r.rows.last().value(0).toString(), QString::number(change, 'f', 1)));
            }
        }
    }
}

void ReportBuilder::overview()
{
    if (!m_db) return;
    flushKpis();
    QStringList tables = m_db->tables();
    qint64 totalRows = 0;
    QVector<QVariantList> rows;
    QVariantList sources = m_db->sources();
    foreach (const QString &t, tables) {
        qint64 n = m_db->rowCount(t);
        totalRows += n;
        QString src;
        foreach (const QVariant &s, sources) {
            QVariantMap m = s.toMap();
            if (m.value("table").toString() == t) src = QFileInfo(m.value("file").toString()).fileName() + QStringLiteral(" / ") + m.value("sheet").toString();
        }
        rows << (QVariantList() << t << n << m_db->columnNames(t).size() << src);
    }
    kpi(QStringLiteral("Tables"), QString::number(tables.size()));
    kpi(QStringLiteral("Total rows"), Analyzer::formatNumber(double(totalRows)));
    kpi(QStringLiteral("Excel sources"), QString::number(sources.size()));
    flushKpis();
    table(QStringList() << "Table" << "Rows" << "Columns" << "Source (file / sheet)", rows, QStringLiteral("Data overview"));
}

void ReportBuilder::fullAnalysis(const QStringList &tablesIn, bool charts)
{
    if (!m_db) return;
    QStringList tables = tablesIn.isEmpty() ? m_db->tables() : tablesIn;
    overview();
    // Executive summary of recommendations
    QStringList high;
    QList<TableAnalysis> analyses;
    foreach (const QString &t, tables) {
        if (!m_db->hasTable(t)) continue;
        TableAnalysis a = Analyzer::analyze(*m_db, t);
        analyses << a;
        foreach (const Recommendation &r, a.recommendations)
            if (r.severity != QLatin1String("info"))
                high << QStringLiteral("<li><b>%1%2</b>: %3</li>").arg(htmlEscape(t), r.column.isEmpty() ? QString() : '.' + htmlEscape(r.column), htmlEscape(r.message));
    }
    heading(QStringLiteral("Executive summary"));
    if (high.isEmpty()) text(QStringLiteral("No significant data-quality issues were found. The data is ready for analysis."));
    else html(QStringLiteral("<p>%1 issue(s) need attention:</p><ul>%2</ul>").arg(high.size()).arg(high.join(QString())));
    foreach (const TableAnalysis &a, analyses) analysis(a.table, charts);
}

QString ReportBuilder::css()
{
    return QStringLiteral(
        "body { font-family: 'Segoe UI', Arial, sans-serif; color: #2c3e50; margin: 18px; }"
        "h1 { color: #1a5276; border-bottom: 3px solid #2e86de; padding-bottom: 6px; }"
        "h2 { color: #1f618d; margin-top: 24px; border-bottom: 1px solid #d6dbdf; }"
        "h3 { color: #2874a6; }"
        "table.grid { border-collapse: collapse; margin: 8px 0; }"
        "table.grid th { background: #2e86de; color: white; padding: 5px 8px; text-align: left; }"
        "table.grid td { border: 1px solid #d6dbdf; padding: 4px 8px; }"
        "table.grid tr:nth-child(even) td { background: #f4f6f7; }"
        "td.kpi { background: #eaf2fb; border-left: 5px solid #2e86de; padding: 8px 16px; }"
        ".kpilabel { color: #5d6d7e; font-size: small; }"
        ".kpivalue { font-size: x-large; font-weight: bold; color: #1a5276; }"
        ".note, .meta { color: #7f8c8d; font-size: small; }");
}

QString ReportBuilder::toHtml(bool embedImages) const
{
    QString body = m_body;
    if (!m_pendingKpis.isEmpty()) {
        body += QStringLiteral("<table class='kpis' cellspacing='8'><tr>") + m_pendingKpis.join(QString()) + QStringLiteral("</tr></table>");
    }
    if (embedImages) {
        for (QMap<QString, QImage>::const_iterator it = m_images.constBegin(); it != m_images.constEnd(); ++it) {
            QByteArray png;
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            it.value().save(&buf, "PNG");
            body.replace(it.key(), QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64()));
        }
    }
    return QStringLiteral("<!DOCTYPE html><html><head><meta charset='utf-8'><title>%1</title><style>%2</style></head><body>"
                          "<h1>%1</h1><p class='meta'>Generated %3</p>%4</body></html>")
        .arg(htmlEscape(m_title), css(), QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), body);
}

bool ReportBuilder::saveHtml(const QString &path, QString *error) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
    f.write(toHtml(true).toUtf8());
    if (!f.commit()) { if (error) *error = f.errorString(); return false; }
    return true;
}

bool ReportBuilder::savePdf(const QString &path, QString *error) const
{
    QTextDocument doc;
    for (QMap<QString, QImage>::const_iterator it = m_images.constBegin(); it != m_images.constEnd(); ++it)
        doc.addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    doc.setDefaultStyleSheet(css());
    doc.setHtml(toHtml(false));
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    doc.print(&printer);
    if (!QFileInfo(path).exists()) { if (error) *error = QStringLiteral("Could not write %1").arg(path); return false; }
    return true;
}

// ---------------------------------------------------------------- window
ReportWindow::ReportWindow(const ReportBuilder &report, QWidget *parent) : QDialog(parent), m_report(report)
{
    setWindowTitle(report.title());
    resize(900, 700);
    setAttribute(Qt::WA_DeleteOnClose);
    QVBoxLayout *l = new QVBoxLayout(this);
    m_view = new QTextBrowser(this);
    Theme::markFormRoot(m_view, Qt::white);   // the report is a printable page: white paper in both themes
    l->addWidget(m_view);
    loadInto(m_view, m_report);
    QDialogButtonBox *bb = new QDialogButtonBox(this);
    QPushButton *html = bb->addButton(QStringLiteral("Save HTML..."), QDialogButtonBox::ActionRole);
    QPushButton *pdf = bb->addButton(QStringLiteral("Save PDF..."), QDialogButtonBox::ActionRole);
    QPushButton *prn = bb->addButton(QStringLiteral("Print..."), QDialogButtonBox::ActionRole);
    bb->addButton(QDialogButtonBox::Close);
    connect(html, SIGNAL(clicked()), this, SLOT(saveHtml()));
    connect(pdf, SIGNAL(clicked()), this, SLOT(savePdf()));
    connect(prn, SIGNAL(clicked()), this, SLOT(print()));
    connect(bb, SIGNAL(rejected()), this, SLOT(reject()));
    l->addWidget(bb);
}

void ReportWindow::loadInto(QTextBrowser *browser, const ReportBuilder &report)
{
    QMap<QString, QImage> imgs = report.images();
    for (QMap<QString, QImage>::const_iterator it = imgs.constBegin(); it != imgs.constEnd(); ++it)
        browser->document()->addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    browser->document()->setDefaultStyleSheet(ReportBuilder::css());
    browser->setHtml(report.toHtml(false));
}

void ReportWindow::saveHtml()
{
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save report"), m_report.title() + ".html", QStringLiteral("HTML (*.html)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_report.saveHtml(path, &err)) QMessageBox::warning(this, QStringLiteral("Save failed"), err);
}

void ReportWindow::savePdf()
{
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save report"), m_report.title() + ".pdf", QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_report.savePdf(path, &err)) QMessageBox::warning(this, QStringLiteral("Save failed"), err);
}

void ReportWindow::print()
{
    QPrinter printer;
    QPrintDialog dlg(&printer, this);
    if (dlg.exec() == QDialog::Accepted) m_view->document()->print(&printer);
}

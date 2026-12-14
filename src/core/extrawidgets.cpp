#include "extrawidgets.h"
#include "compat.h"
#include "importer.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

// ---------------------------------------------------------------- Spreadsheet

static QString displayText(const QVariant &v)
{
    if (!v.isValid() || v.isNull()) return QString();
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    if (v.type() == QVariant::DateTime) {
        QDateTime dt = v.toDateTime();
        return dt.time() == QTime(0, 0) ? dt.date().toString(Qt::ISODate) : dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    if (v.type() == QVariant::Double) {
        double d = v.toDouble();
        if (d == qRound64(d) && qAbs(d) < 1e15) return QString::number(qRound64(d));
        return QString::number(d, 'g', 12);
    }
    if (v.type() == QVariant::Bool) return v.toBool() ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    return v.toString();
}

SpreadsheetWidget::SpreadsheetWidget(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_tabs = new QTabWidget(this);
    m_tabs->setTabPosition(QTabWidget::South);
    m_tabs->setDocumentMode(true);
    m_placeholder = new QLabel(this);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    m_placeholder->setStyleSheet(QStringLiteral("color: #777; border: 1px dashed #aaa; background: #fafafa;"));
    v->addWidget(m_tabs, 1);
    v->addWidget(m_placeholder, 1);
    m_tabs->hide();
    setPlaceholder(tr("Spreadsheet\nSet filePath to one or more .xlsx / .csv files (separate with ;)\nor call load() from code"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) { if (i >= 0) emit sheetChanged(i, sheetName(i)); });
}

void SpreadsheetWidget::setPlaceholder(const QString &text)
{
    m_placeholder->setText(text);
}

void SpreadsheetWidget::clearSheets()
{
    while (m_tabs->count()) { QWidget *w = m_tabs->widget(0); m_tabs->removeTab(0); delete w; }
    m_meta.clear();
    m_files.clear();
    m_tabs->hide();
    m_placeholder->show();
}

QTableWidget *SpreadsheetWidget::newTable(const SheetData &s)
{
    QTableWidget *t = new QTableWidget(m_tabs);
    int cols = qMax(1, s.columnCount());
    int rows = qMax(1, s.rows.size());
    t->setColumnCount(cols);
    t->setRowCount(rows);
    QStringList headers;
    for (int c = 0; c < cols; ++c) headers << Xlsx::columnName(c);
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->setDefaultSectionSize(22);
    t->horizontalHeader()->setDefaultSectionSize(90);
    for (int r = 0; r < s.rows.size(); ++r) {
        const QVariantList &row = s.rows.at(r);
        for (int c = 0; c < row.size(); ++c) {
            const QVariant &v = row.at(c);
            if (!v.isValid() || v.isNull() || (v.type() == QVariant::String && v.toString().isEmpty())) continue;
            QTableWidgetItem *it = new QTableWidgetItem;
            if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) {
                it->setData(Qt::EditRole, v.toDouble());
                it->setData(Qt::DisplayRole, displayText(v));
                it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            } else {
                it->setText(displayText(v));
            }
            it->setData(Qt::UserRole, v);
            t->setItem(r, c, it);
        }
    }
    foreach (const QRect &m, s.merges) {
        if (m.width() * m.height() <= 1 || m.y() >= rows || m.x() >= cols) continue;
        t->setSpan(m.y(), m.x(), qMin(m.height(), rows - m.y()), qMin(m.width(), cols - m.x()));
        if (QTableWidgetItem *it = t->item(m.y(), m.x())) it->setTextAlignment(Qt::AlignCenter);
    }
    t->setEditTriggers(m_editable ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed
                                  : QAbstractItemView::NoEditTriggers);
    connect(t, &QTableWidget::itemChanged, this, [this, t](QTableWidgetItem *it) {
        if (m_filling) return;
        int idx = m_tabs->indexOf(t);
        // keep the typed value: numbers stay numbers
        bool ok = false;
        double d = it->text().toDouble(&ok);
        QVariant v = ok ? QVariant(d) : QVariant(it->text());
        m_filling = true;
        it->setData(Qt::UserRole, v);
        m_filling = false;
        emit cellEdited(idx, it->row(), it->column(), v);
    });
    connect(t, &QTableWidget::currentCellChanged, this, [this, t](int r, int c) {
        if (m_filling || r < 0 || c < 0) return;
        int idx = m_tabs->indexOf(t);
        emit cellSelected(idx, r, c, cell(idx, r, c));
    });
    return t;
}

void SpreadsheetWidget::loadWorkbook(const WorkbookData &wb, const QString &fileLabel)
{
    m_filling = true;
    foreach (const SheetData &s, wb.sheets) {
        QTableWidget *t = newTable(s);
        Meta m;
        m.file = fileLabel;
        m.sheet = s.name;
        m_meta << m;
        m_tabs->addTab(t, s.name);
    }
    m_filling = false;
    // label tabs with the file name only when several files are shown
    QSet<QString> fileSet;
    foreach (const Meta &m, m_meta) fileSet.insert(m.file);
    for (int i = 0; i < m_meta.size(); ++i) {
        QString label = fileSet.size() > 1 && !m_meta.at(i).file.isEmpty()
            ? QFileInfo(m_meta.at(i).file).fileName() + QStringLiteral(" / ") + m_meta.at(i).sheet : m_meta.at(i).sheet;
        m_tabs->setTabText(i, label);
        m_tabs->setTabToolTip(i, m_meta.at(i).file.isEmpty() ? m_meta.at(i).sheet : m_meta.at(i).file + QStringLiteral(" : ") + m_meta.at(i).sheet);
    }
    bool any = m_tabs->count() > 0;
    m_tabs->setVisible(any);
    m_placeholder->setVisible(!any);
}

bool SpreadsheetWidget::load(const QStringList &paths, const QStringList &onlySheets, QString *error)
{
    clearSheets();
    QStringList errors;
    foreach (const QString &raw, paths) {
        QString p = raw.trimmed();
        if (p.isEmpty()) continue;
        WorkbookData wb;
        QString err;
        if (!Importer::readAny(p, wb, &err)) { errors << QStringLiteral("%1: %2").arg(QFileInfo(p).fileName(), err); continue; }
        if (!onlySheets.isEmpty()) {
            WorkbookData f;
            foreach (const SheetData &s, wb.sheets)
                foreach (const QString &o, onlySheets)
                    if (s.name.compare(o.trimmed(), Qt::CaseInsensitive) == 0) f.sheets << s;
            wb = f;
        }
        loadWorkbook(wb, p);
        m_files << p;
    }
    if (!errors.isEmpty()) {
        if (error) *error = errors.join(QStringLiteral("\n"));
        if (!m_tabs->count()) setPlaceholder(tr("Could not open:\n%1").arg(errors.join(QStringLiteral("\n"))));
        return false;
    }
    return true;
}

QTableWidget *SpreadsheetWidget::table(int sheet) const
{
    return qobject_cast<QTableWidget *>(m_tabs->widget(sheet));
}

int SpreadsheetWidget::sheetCount() const { return m_tabs->count(); }

QStringList SpreadsheetWidget::sheetNames() const
{
    QStringList s;
    for (int i = 0; i < m_tabs->count(); ++i) s << m_tabs->tabText(i);
    return s;
}

int SpreadsheetWidget::currentSheet() const { return m_tabs->currentIndex(); }
void SpreadsheetWidget::setCurrentSheet(int index) { if (index >= 0 && index < m_tabs->count()) m_tabs->setCurrentIndex(index); }

int SpreadsheetWidget::sheetIndex(const QVariant &nameOrIndex) const
{
    if (!nameOrIndex.isValid() || nameOrIndex.isNull()) return currentSheet();
    bool ok = false;
    int i = nameOrIndex.toInt(&ok);
    if (ok && nameOrIndex.type() != QVariant::String) return i >= 0 && i < m_tabs->count() ? i : -1;
    QString n = nameOrIndex.toString();
    if (n.isEmpty()) return currentSheet();
    for (int k = 0; k < m_tabs->count(); ++k)
        if (m_tabs->tabText(k).compare(n, Qt::CaseInsensitive) == 0) return k;
    for (int k = 0; k < m_meta.size(); ++k)
        if (m_meta.at(k).sheet.compare(n, Qt::CaseInsensitive) == 0) return k;
    if (ok) return i >= 0 && i < m_tabs->count() ? i : -1;
    return -1;
}

QString SpreadsheetWidget::sheetFile(int index) const { return index >= 0 && index < m_meta.size() ? m_meta.at(index).file : QString(); }
QString SpreadsheetWidget::sheetName(int index) const { return index >= 0 && index < m_meta.size() ? m_meta.at(index).sheet : QString(); }

int SpreadsheetWidget::rowCount(int sheet) const
{
    QTableWidget *t = table(sheet);
    if (!t) return 0;
    int last = -1;
    for (int r = 0; r < t->rowCount(); ++r)
        for (int c = 0; c < t->columnCount(); ++c)
            if (t->item(r, c) && !t->item(r, c)->text().isEmpty()) { last = r; break; }
    return last + 1;
}

int SpreadsheetWidget::columnCount(int sheet) const
{
    QTableWidget *t = table(sheet);
    if (!t) return 0;
    int last = -1;
    for (int r = 0; r < t->rowCount(); ++r)
        for (int c = t->columnCount() - 1; c > last; --c)
            if (t->item(r, c) && !t->item(r, c)->text().isEmpty()) { last = c; break; }
    return last + 1;
}

QVariant SpreadsheetWidget::cell(int sheet, int row, int col) const
{
    QTableWidget *t = table(sheet);
    if (!t || row < 0 || col < 0 || row >= t->rowCount() || col >= t->columnCount()) return QVariant();
    QTableWidgetItem *it = t->item(row, col);
    if (!it) return QVariant();
    QVariant v = it->data(Qt::UserRole);
    return v.isValid() ? v : QVariant(it->text());
}

void SpreadsheetWidget::setCell(int sheet, int row, int col, const QVariant &value)
{
    QTableWidget *t = table(sheet);
    if (!t || row < 0 || col < 0) return;
    if (row >= t->rowCount()) t->setRowCount(row + 1);
    if (col >= t->columnCount()) {
        int old = t->columnCount();
        t->setColumnCount(col + 1);
        for (int c = old; c <= col; ++c) t->setHorizontalHeaderItem(c, new QTableWidgetItem(Xlsx::columnName(c)));
    }
    m_filling = true;
    QTableWidgetItem *it = t->item(row, col);
    if (!it) { it = new QTableWidgetItem; t->setItem(row, col, it); }
    it->setText(displayText(value));
    it->setData(Qt::UserRole, value);
    if (value.type() == QVariant::Double || value.type() == QVariant::Int || value.type() == QVariant::LongLong)
        it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_filling = false;
}

void SpreadsheetWidget::addSheet(const QString &name, const QVector<QVariantList> &rows)
{
    WorkbookData wb;
    SheetData s;
    s.name = name;
    s.rows = rows;
    if (s.rows.isEmpty()) s.rows.resize(20);
    wb.sheets << s;
    loadWorkbook(wb, QString());
    m_tabs->setCurrentIndex(m_tabs->count() - 1);
}

SheetData SpreadsheetWidget::sheetData(int sheet) const
{
    SheetData s;
    QTableWidget *t = table(sheet);
    if (!t) return s;
    s.name = sheetName(sheet);
    if (s.name.isEmpty()) s.name = m_tabs->tabText(sheet);
    int rows = rowCount(sheet), cols = columnCount(sheet);
    for (int r = 0; r < rows; ++r) {
        QVariantList row;
        for (int c = 0; c < cols; ++c) row << cell(sheet, r, c);
        s.rows << row;
    }
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            int rs = t->rowSpan(r, c), cs = t->columnSpan(r, c);
            if (rs <= 1 && cs <= 1) continue;
            bool inside = false;   // only the top-left cell of a span starts a merge
            foreach (const QRect &m, s.merges) if (m.contains(c, r)) inside = true;
            if (!inside) s.merges << QRect(c, r, cs, rs);
        }
    return s;
}

WorkbookData SpreadsheetWidget::workbook() const
{
    WorkbookData wb;
    QStringList used;
    for (int i = 0; i < sheetCount(); ++i) {
        SheetData s = sheetData(i);
        // sheet names must be unique inside one workbook
        QString base = s.name.left(28), n = base;
        int k = 2;
        while (used.contains(n, Qt::CaseInsensitive)) n = base + QString::number(k++);
        s.name = n;
        used << n;
        wb.sheets << s;
    }
    return wb;
}

bool SpreadsheetWidget::save(const QString &path, QString *error) const
{
    return Xlsx::write(path, workbook(), false, error);
}

void SpreadsheetWidget::setEditable(bool e)
{
    m_editable = e;
    for (int i = 0; i < m_tabs->count(); ++i)
        if (QTableWidget *t = table(i))
            t->setEditTriggers(e ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed
                                 : QAbstractItemView::NoEditTriggers);
}

void SpreadsheetWidget::setShowTabs(bool s)
{
    if (QTabBar *b = m_tabs->findChild<QTabBar *>()) b->setVisible(s);
}

// ---------------------------------------------------------------- Pivot table

PivotTableWidget::PivotTableWidget(QWidget *parent) : QTableWidget(parent)
{
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setAlternatingRowColors(true);
    verticalHeader()->setDefaultSectionSize(22);
    connect(this, &QTableWidget::cellClicked, this, [this](int r, int c) {
        if (c == 0) return;
        QString rk = item(r, 0) ? item(r, 0)->text() : QString();
        QString ck = horizontalHeaderItem(c) ? horizontalHeaderItem(c)->text() : QString();
        emit cellPicked(rk, ck, item(r, c) ? item(r, c)->data(Qt::UserRole) : QVariant());
    });
}

void PivotTableWidget::setPivot(const QList<QVariantList> &triples, int decimals, bool totals, const QString &rowTitle)
{
    QStringList rowKeys, colKeys;
    QMap<QString, double> cells;
    foreach (const QVariantList &t, triples) {
        if (t.size() < 3) continue;
        QString rk = t.at(0).isNull() ? QStringLiteral("(blank)") : t.at(0).toString();
        QString ck = t.at(1).isNull() ? QStringLiteral("(blank)") : t.at(1).toString();
        if (!rowKeys.contains(rk)) rowKeys << rk;
        if (!colKeys.contains(ck)) colKeys << ck;
        cells[rk + QChar(0x1F) + ck] += t.at(2).toDouble();
    }
    clear();
    setRowCount(rowKeys.size() + (totals && !rowKeys.isEmpty() ? 1 : 0));
    setColumnCount(colKeys.size() + 1 + (totals && !colKeys.isEmpty() ? 1 : 0));
    QStringList headers;
    headers << (rowTitle.isEmpty() ? tr("Row") : rowTitle) << colKeys;
    if (totals && !colKeys.isEmpty()) headers << tr("Total");
    setHorizontalHeaderLabels(headers);
    auto num = [decimals](double v) {
        QTableWidgetItem *it = new QTableWidgetItem(QLocale::c().toString(v, 'f', decimals));
        it->setData(Qt::UserRole, v);
        it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        return it;
    };
    QVector<double> colTotals(colKeys.size(), 0.0);
    double grand = 0;
    for (int r = 0; r < rowKeys.size(); ++r) {
        setItem(r, 0, new QTableWidgetItem(rowKeys.at(r)));
        double rowTotal = 0;
        for (int c = 0; c < colKeys.size(); ++c) {
            QString k = rowKeys.at(r) + QChar(0x1F) + colKeys.at(c);
            if (!cells.contains(k)) continue;
            double v = cells.value(k);
            setItem(r, c + 1, num(v));
            rowTotal += v;
            colTotals[c] += v;
        }
        grand += rowTotal;
        if (totals && !colKeys.isEmpty()) { QTableWidgetItem *it = num(rowTotal); QFont f = it->font(); f.setBold(true); it->setFont(f); setItem(r, colKeys.size() + 1, it); }
    }
    if (totals && !rowKeys.isEmpty()) {
        int r = rowKeys.size();
        QTableWidgetItem *lbl = new QTableWidgetItem(tr("Total"));
        QFont f = lbl->font(); f.setBold(true); lbl->setFont(f);
        setItem(r, 0, lbl);
        for (int c = 0; c < colKeys.size(); ++c) { QTableWidgetItem *it = num(colTotals.at(c)); it->setFont(f); setItem(r, c + 1, it); }
        if (!colKeys.isEmpty()) { QTableWidgetItem *it = num(grand); it->setFont(f); setItem(r, colKeys.size() + 1, it); }
    }
    resizeColumnsToContents();
}

QVariantList PivotTableWidget::pivotRows() const
{
    QVariantList out;
    for (int r = 0; r < rowCount(); ++r) {
        QVariantMap m;
        for (int c = 0; c < columnCount(); ++c) {
            QString h = horizontalHeaderItem(c) ? horizontalHeaderItem(c)->text() : QString::number(c);
            QTableWidgetItem *it = item(r, c);
            m.insert(h, !it ? QVariant() : c == 0 ? QVariant(it->text()) : it->data(Qt::UserRole));
        }
        out << m;
    }
    return out;
}

// ---------------------------------------------------------------- Tree view

TreeViewWidget::TreeViewWidget(QWidget *parent) : QTreeWidget(parent)
{
    setHeaderLabels(QStringList() << tr("Item"));
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *) { emit pathSelected(selectedPath()); });
}

void TreeViewWidget::setPaths(const QStringList &paths)
{
    clear();
    setColumnCount(1);
    setHeaderLabels(QStringList() << tr("Item"));
    foreach (const QString &p, paths) {
        QStringList parts = p.split(QLatin1Char('/'), SGAB_SKIP_EMPTY);
        QTreeWidgetItem *parent = 0;
        foreach (const QString &raw, parts) {
            QString part = raw.trimmed();
            QTreeWidgetItem *found = 0;
            int n = parent ? parent->childCount() : topLevelItemCount();
            for (int i = 0; i < n && !found; ++i) {
                QTreeWidgetItem *c = parent ? parent->child(i) : topLevelItem(i);
                if (c->text(0) == part) found = c;
            }
            if (!found) {
                found = parent ? new QTreeWidgetItem(parent, QStringList() << part) : new QTreeWidgetItem(this, QStringList() << part);
            }
            parent = found;
        }
    }
    expandAll();
}

void TreeViewWidget::setGroups(const QList<QVariantList> &rows, int levels, bool showCounts, const QString &valueTitle)
{
    clear();
    setColumnCount(showCounts ? 2 : 1);
    setHeaderLabels(showCounts ? QStringList() << tr("Group") << valueTitle : QStringList() << tr("Group"));
    QMap<QTreeWidgetItem *, double> sums;
    foreach (const QVariantList &row, rows) {
        QTreeWidgetItem *parent = 0;
        double v = row.size() > levels ? row.at(levels).toDouble() : 1.0;
        for (int l = 0; l < levels && l < row.size(); ++l) {
            QString part = row.at(l).isNull() || row.at(l).toString().isEmpty() ? QStringLiteral("(blank)") : row.at(l).toString();
            QTreeWidgetItem *found = 0;
            int n = parent ? parent->childCount() : topLevelItemCount();
            for (int i = 0; i < n && !found; ++i) {
                QTreeWidgetItem *c = parent ? parent->child(i) : topLevelItem(i);
                if (c->text(0) == part) found = c;
            }
            if (!found) found = parent ? new QTreeWidgetItem(parent, QStringList() << part) : new QTreeWidgetItem(this, QStringList() << part);
            sums[found] += v;
            parent = found;
        }
    }
    if (showCounts)
        for (QMap<QTreeWidgetItem *, double>::const_iterator it = sums.constBegin(); it != sums.constEnd(); ++it) {
            double d = it.value();
            it.key()->setText(1, d == qRound64(d) ? QString::number(qRound64(d)) : QLocale::c().toString(d, 'f', 2));
            it.key()->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        }
    if (topLevelItemCount() <= 12) expandToDepth(0);
    resizeColumnToContents(0);
}

QString TreeViewWidget::selectedPath() const
{
    QStringList parts;
    for (QTreeWidgetItem *i = currentItem(); i; i = i->parent()) parts.prepend(i->text(0));
    return parts.join(QLatin1Char('/'));
}

// ---------------------------------------------------------------- Gauge

GaugeWidget::GaugeWidget(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(60, 50);
}

void GaugeWidget::setRange(double minimum, double maximum)
{
    m_min = minimum;
    m_max = maximum > minimum ? maximum : minimum + 1;
    update();
}

void GaugeWidget::setValue(double v)
{
    m_value = v;
    update();
}

void GaugeWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r = rect().adjusted(6, 4, -6, -4);
    double titleH = m_title.isEmpty() ? 0 : qMin(20.0, r.height() * 0.2);
    double textH = qMax(14.0, qMin(26.0, r.height() * 0.2));
    double side = qMin(r.width(), (r.height() - titleH - textH) * 2.0);
    if (side < 20) side = 20;
    double thick = qMax(5.0, side * 0.11);
    QRectF arc(r.center().x() - side / 2 + thick / 2, r.top() + titleH + thick / 2, side - thick, side - thick);
    double frac = qBound(0.0, (m_value - m_min) / (m_max - m_min), 1.0);
    QPen bg(QColor(0xE5, 0xE8, 0xEB), thick, Qt::SolidLine, Qt::FlatCap);
    p.setPen(bg);
    p.drawArc(arc, 180 * 16, -180 * 16);
    QColor c = m_accent;
    QPen fg(c, thick, Qt::SolidLine, Qt::FlatCap);
    p.setPen(fg);
    p.drawArc(arc, 180 * 16, int(-180 * 16 * frac));
    // needle
    double ang = M_PI * (1.0 - frac);
    QPointF centre(arc.center());
    double len = arc.width() / 2 - thick;
    p.setPen(QPen(QColor(0x34, 0x49, 0x5E), qMax(2.0, thick / 5), Qt::SolidLine, Qt::RoundCap));
    p.drawLine(centre, centre + QPointF(qCos(ang) * len, -qSin(ang) * len));
    p.setBrush(QColor(0x34, 0x49, 0x5E));
    p.drawEllipse(centre, thick / 3, thick / 3);
    // texts
    QFont f = font();
    if (!m_title.isEmpty()) {
        f.setBold(true);
        p.setFont(f);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF(r.left(), r.top(), r.width(), titleH), Qt::AlignCenter, m_title);
    }
    f.setBold(true);
    f.setPixelSize(int(qMax(10.0, textH * 0.8)));
    p.setFont(f);
    p.setPen(c.darker(120));
    QString txt = QLocale::c().toString(m_value, 'f', m_decimals) + m_suffix;
    p.drawText(QRectF(r.left(), centre.y() + thick / 3, r.width(), textH), Qt::AlignHCenter | Qt::AlignVCenter, txt);
    QFont sf = font();
    sf.setPointSizeF(qMax(6.5, sf.pointSizeF() - 1));
    p.setFont(sf);
    p.setPen(QColor(0x7F, 0x8C, 0x8D));
    p.drawText(QRectF(arc.left() - thick / 2, centre.y() + 2, thick * 2.5, 14), Qt::AlignLeft | Qt::AlignTop, QLocale::c().toString(m_min, 'g', 6));
    p.drawText(QRectF(arc.right() - thick * 2, centre.y() + 2, thick * 2.5, 14), Qt::AlignRight | Qt::AlignTop, QLocale::c().toString(m_max, 'g', 6));
}

// ---------------------------------------------------------------- Toggle switch

ToggleSwitch::ToggleSwitch(QWidget *parent) : QCheckBox(parent)
{
    setCursor(Qt::PointingHandCursor);
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(50 + sgabTextWidth(fontMetrics(), text()), qMax(22, fontMetrics().height() + 6));
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    double h = qMin(height() - 4.0, 22.0);
    double w = h * 1.75;
    QRectF track(2, (height() - h) / 2, w, h);
    QColor on = m_accent, off(0xCB, 0xD2, 0xDC);
    p.setPen(Qt::NoPen);
    p.setBrush(isEnabled() ? (isChecked() ? on : off) : off.lighter(112));
    p.drawRoundedRect(track, h / 2, h / 2);
    double d = h - 5;
    QPointF knob(isChecked() ? track.right() - 2.5 - d : track.left() + 2.5, track.top() + 2.5);
    p.setBrush(QColor(15, 23, 42, 40));
    p.drawEllipse(QRectF(knob + QPointF(0, 1), QSizeF(d, d)));
    p.setBrush(Qt::white);
    p.drawEllipse(QRectF(knob, QSizeF(d, d)));
    p.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
    p.drawText(QRectF(track.right() + 8, 0, width() - track.right() - 8, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
}

// ---------------------------------------------------------------- File picker

FilePicker::FilePicker(QWidget *parent) : QWidget(parent)
{
    QHBoxLayout *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    m_edit = new QLineEdit(this);
    m_button = new QToolButton(this);
    m_button->setText(QStringLiteral("..."));
    m_button->setToolTip(tr("Browse"));
    h->addWidget(m_edit, 1);
    h->addWidget(m_button);
    connect(m_button, SIGNAL(clicked()), this, SLOT(browse()));
    connect(m_edit, &QLineEdit::textChanged, this, &FilePicker::pathChanged);
}

QString FilePicker::path() const { return m_edit->text(); }
void FilePicker::setPath(const QString &p) { m_edit->setText(p); }
void FilePicker::setPlaceholder(const QString &p) { m_edit->setPlaceholderText(p); }
void FilePicker::setButtonText(const QString &t) { m_button->setText(t.isEmpty() ? QStringLiteral("...") : t); }

void FilePicker::browse()
{
    QString start = m_edit->text().split(QLatin1Char(';')).value(0);
    QString filter = m_filter.isEmpty() ? tr("Excel and CSV files (*.xlsx *.xlsm *.csv *.tsv *.txt);;All files (*)") : m_filter;
    QString result;
    if (m_mode == QLatin1String("folder")) result = QFileDialog::getExistingDirectory(this, tr("Choose folder"), start);
    else if (m_mode == QLatin1String("save")) result = QFileDialog::getSaveFileName(this, tr("Save as"), start, filter);
    else if (m_mode == QLatin1String("openMany")) result = QFileDialog::getOpenFileNames(this, tr("Choose files"), start, filter).join(QLatin1Char(';'));
    else result = QFileDialog::getOpenFileName(this, tr("Choose file"), start, filter);
    if (result.isEmpty()) return;
    m_edit->setText(result);
    emit picked(result);
}

// ---------------------------------------------------------------- Hyperlink

HyperlinkLabel::HyperlinkLabel(QWidget *parent) : QLabel(parent)
{
    setCursor(Qt::PointingHandCursor);
    setTextFormat(Qt::RichText);
}

void HyperlinkLabel::setLink(const QString &text, const QString &url)
{
    m_text = text;
    m_url = url;
    setText(QStringLiteral("<a href=\"#\" style=\"color:#2E86DE\">%1</a>").arg((text.isEmpty() ? url : text).toHtmlEscaped()));
    setToolTip(url);
}

void HyperlinkLabel::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    emit clicked(m_url);
    if (m_open && !m_url.isEmpty()) {
        QUrl u = QUrl::fromUserInput(m_url);
        QDesktopServices::openUrl(u);
    }
}

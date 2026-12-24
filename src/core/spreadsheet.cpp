// The Spreadsheet widget: Excel sheets with live formulas (formulaengine.h).
#include "compat.h"
#include "datagrid.h"
#include "extrawidgets.h"
#include "formulaengine.h"
#include "iconset.h"
#include "importer.h"
#include "numberformat.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QStringListModel>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

enum { ValueRole = Qt::UserRole, StyleRole = Qt::UserRole + 1 };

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

static bool isBlank(const QVariant &v) { return !v.isValid() || v.isNull() || (v.type() == QVariant::String && v.toString().isEmpty()); }
static QString cellName(int row, int col) { return Xlsx::columnName(col) + QString::number(row + 1); }

// ---------------------------------------------------------------- one sheet

class SheetTable : public QTableWidget {
public:
    SheetTable(SpreadsheetWidget *owner, QWidget *parent);

protected:
    void paintEvent(QPaintEvent *e) override
    {
        QTableWidget::paintEvent(e);
        QPainter p(viewport());
        const QRect h = handle();
        if (h.isValid()) {
            p.fillRect(h, qApp->palette().color(QPalette::Highlight));
            p.setPen(palette().color(QPalette::Base));
            p.drawRect(h.adjusted(0, 0, -1, -1));
        }
        if (m_fillTo.isValid()) { p.setPen(QPen(qApp->palette().color(QPalette::Highlight), 1, Qt::DashLine)); p.drawRect(area(m_fillTo).adjusted(0, 0, -1, -1)); }
        // the cells a formula refers to, while it is typed
        if (m_owner->m_edit && m_owner->table(m_owner->m_editSheet) == this && m_owner->m_edit->text().startsWith('=')) {
            static const char *colors[] = { "#1D6FE0", "#D1495B", "#7B3FC4", "#1E8E4E", "#C77700" };
            int k = 0;
            foreach (const QRect &r, FormulaEngine::references(m_owner->m_edit->text())) {
                p.setPen(QPen(QColor(QLatin1String(colors[k++ % 5])), 2));
                p.drawRect(area(r).adjusted(0, 0, -1, -1));
            }
        }
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        const QModelIndex i = indexAt(e->pos());
        if (e->button() == Qt::LeftButton && i.isValid() && m_owner->takesReference()) {
            m_anchor = QPoint(i.column(), i.row());
            m_pointing = true;
            m_owner->insertReference(QRect(m_anchor, QSize(1, 1)));
            return;
        }
        if (e->button() == Qt::LeftButton && handle().adjusted(-2, -2, 2, 2).contains(e->pos())) {
            m_fillFrom = m_fillTo = m_owner->selection();
            return;
        }
        if (e->button() == Qt::RightButton && selectionModel()->isSelected(i)) return;
        QTableWidget::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int col = columnAt(e->x()), row = rowAt(e->y());
        if (m_pointing) {
            if (col >= 0 && row >= 0) m_owner->insertReference(QRect(QPoint(qMin(col, m_anchor.x()), qMin(row, m_anchor.y())), QPoint(qMax(col, m_anchor.x()), qMax(row, m_anchor.y()))));
            return;
        }
        if (m_fillFrom.isValid()) {
            if (col < 0 || row < 0) return;
            QRect to = m_fillFrom;
            const int down = qMax(row - m_fillFrom.bottom(), m_fillFrom.top() - row), right = qMax(col - m_fillFrom.right(), m_fillFrom.left() - col);
            if (down >= right && down > 0) { to.setTop(qMin(to.top(), row)); to.setBottom(qMax(to.bottom(), row)); }
            else if (right > 0) { to.setLeft(qMin(to.left(), col)); to.setRight(qMax(to.right(), col)); }
            if (to != m_fillTo) { m_fillTo = to; viewport()->update(); }
            return;
        }
        viewport()->setCursor(handle().adjusted(-2, -2, 2, 2).contains(e->pos()) ? Qt::CrossCursor : Qt::ArrowCursor);
        QTableWidget::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (m_pointing) { m_pointing = false; return; }
        if (m_fillFrom.isValid()) {
            const QRect from = m_fillFrom, to = m_fillTo;
            m_fillFrom = m_fillTo = QRect();
            viewport()->update();
            m_owner->fillTo(from, to);
            return;
        }
        QTableWidget::mouseReleaseEvent(e);
    }
    void contextMenuEvent(QContextMenuEvent *e) override { m_owner->contextMenu(e->globalPos()); }
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override
    {
        QTableWidget::closeEditor(editor, hint);
        m_owner->stopEditing();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        const bool ctrl = e->modifiers() & Qt::ControlModifier, edit = m_owner->isEditable();
        const int k = e->key();
        if (e->matches(QKeySequence::Copy)) m_owner->copy();
        else if (e->matches(QKeySequence::SelectAll)) QTableWidget::keyPressEvent(e);
        else if (ctrl && k == Qt::Key_F) {
            bool ok = false;
            const QString t = QInputDialog::getText(this, SpreadsheetWidget::tr("Find"), SpreadsheetWidget::tr("Find (F3 = next):"), QLineEdit::Normal, m_owner->m_search, &ok);
            if (ok && !t.isEmpty()) m_owner->findNext(t);
        }
        else if (k == Qt::Key_F3) m_owner->findNext(m_owner->m_search);
        else if ((k == Qt::Key_Return || k == Qt::Key_Enter) && !ctrl) step(e->modifiers() & Qt::ShiftModifier ? -1 : 1);
        else if (!edit) QTableWidget::keyPressEvent(e);
        else if (e->matches(QKeySequence::Cut)) m_owner->copy(true);
        else if (e->matches(QKeySequence::Paste)) m_owner->paste();
        else if (e->matches(QKeySequence::Undo)) m_owner->undo();
        else if (e->matches(QKeySequence::Redo) || (ctrl && k == Qt::Key_Y)) m_owner->redo();
        else if (k == Qt::Key_Delete || k == Qt::Key_Backspace) m_owner->clearCells();
        else if (ctrl && k == Qt::Key_B) toggle(SpreadsheetWidget::Bold);
        else if (ctrl && k == Qt::Key_I) toggle(SpreadsheetWidget::Italic);
        else if (ctrl && k == Qt::Key_U) toggle(SpreadsheetWidget::Underline);
        else if (ctrl && k == Qt::Key_D) m_owner->fill(true);
        else if (ctrl && k == Qt::Key_R) m_owner->fill(false);
        else if (ctrl && k == Qt::Key_Semicolon) m_owner->edit(currentRow(), currentColumn(), QDate::currentDate().toString(Qt::ISODate));
        else if ((e->modifiers() & Qt::AltModifier) && k == Qt::Key_Equal) m_owner->autoSum();
        else QTableWidget::keyPressEvent(e);
    }

public:
    void step(int down, int right = 0)
    {
        const int r = currentRow() + down, c = currentColumn() + right;
        if (r < 0 || c < 0) return;
        if ((r >= rowCount() || c >= columnCount()) && !m_owner->isEditable()) return;
        if (r >= rowCount()) m_owner->growTable(this, r + 20, 0);
        if (c >= columnCount()) m_owner->growTable(this, 0, c + 1);
        setCurrentCell(r, c);
    }

private:
    void toggle(SpreadsheetWidget::StyleKey key)
    {
        const CellStyle s = m_owner->cellStyle(m_owner->currentSheet(), currentRow(), currentColumn());
        m_owner->setStyle(key, !(key == SpreadsheetWidget::Bold ? s.bold : key == SpreadsheetWidget::Italic ? s.italic : s.underline));
    }
    QRect area(const QRect &r) const
    {
        const int right = qMin(r.right(), columnCount() - 1), bottom = qMin(r.bottom(), rowCount() - 1);
        if (r.x() > right || r.y() > bottom) return QRect();
        const int x = columnViewportPosition(r.x()), y = rowViewportPosition(r.y());
        return QRect(QPoint(x, y), QPoint(columnViewportPosition(right) + columnWidth(right) - 1, rowViewportPosition(bottom) + rowHeight(bottom) - 1));
    }
    QRect handle() const
    {
        if (!m_owner->isEditable() || m_owner->m_edit || !currentIndex().isValid()) return QRect();
        const QRect a = area(m_owner->selection());
        return a.isValid() ? QRect(a.right() - 4, a.bottom() - 4, 7, 7) : QRect();
    }

    friend class SpreadsheetWidget;
    SpreadsheetWidget *m_owner;
    QPoint m_anchor;
    bool m_pointing;
    QRect m_fillFrom, m_fillTo;
};

class SheetDelegate : public QStyledItemDelegate {
public:
    SheetDelegate(QObject *parent, std::function<void(QLineEdit *, const QModelIndex &)> started, std::function<QString(const QModelIndex &)> text,
                  std::function<void(const QModelIndex &, const QString &)> done)
        : QStyledItemDelegate(parent), m_started(started), m_text(text), m_done(done) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &i) const override
    {
        QLineEdit *l = new QLineEdit(parent);
        l->setFrame(false);
        l->setAutoFillBackground(true);
        m_started(l, i);
        return l;
    }
    void setEditorData(QWidget *editor, const QModelIndex &i) const override
    {
        QLineEdit *l = static_cast<QLineEdit *>(editor);
        if (l->property("sgabLoaded").toBool()) return;       // a recalculation must not reset what is being typed
        l->setProperty("sgabLoaded", true);
        l->setText(m_text(i));
    }
    void setModelData(QWidget *editor, QAbstractItemModel *, const QModelIndex &i) const override
    {
        const QString t = static_cast<QLineEdit *>(editor)->text();
        if (t != m_text(i)) m_done(i, t);
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &o, const QModelIndex &) const override
    {
        // formulas are longer than cells
        QRect r = o.rect;
        const QLineEdit *l = static_cast<QLineEdit *>(editor);
        const int want = sgabTextWidth(l->fontMetrics(), l->text()) + 28;
        if (want > r.width() && editor->parentWidget()) r.setWidth(qMin(want, qMax(r.width(), editor->parentWidget()->width() - r.x())));
        editor->setGeometry(r);
    }
protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        // Enter and Tab end the editing and move on, like in Excel
        if (e->type() == QEvent::KeyPress) {
            const QKeyEvent *k = static_cast<QKeyEvent *>(e);
            const bool enter = k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter, tab = k->key() == Qt::Key_Tab, back = k->key() == Qt::Key_Backtab;
            if (enter || tab || back) {
                QWidget *w = static_cast<QWidget *>(o);
                SheetTable *t = static_cast<SheetTable *>(parent());
                emit commitData(w);
                emit closeEditor(w, NoHint);
                t->step(enter ? (k->modifiers() & Qt::ShiftModifier ? -1 : 1) : 0, tab ? 1 : back ? -1 : 0);
                return true;
            }
        }
        return QStyledItemDelegate::eventFilter(o, e);
    }
private:
    std::function<void(QLineEdit *, const QModelIndex &)> m_started;
    std::function<QString(const QModelIndex &)> m_text;
    std::function<void(const QModelIndex &, const QString &)> m_done;
};

SheetTable::SheetTable(SpreadsheetWidget *owner, QWidget *parent) : QTableWidget(parent), m_owner(owner), m_pointing(false)
{
    setMouseTracking(true);
    setSelectionMode(ContiguousSelection);
}

// What the formula engine sees of the sheets
class SheetCells : public FormulaEngine::Sheets {
public:
    explicit SheetCells(SpreadsheetWidget *w) : m_w(w) {}
    int sheetIndex(const QString &name, int from) const override
    {
        const QString file = m_w->sheetFile(from);
        int other = -1;
        for (int i = 0; i < m_w->m_meta.size(); ++i) {
            if (m_w->m_meta.at(i).sheet.compare(name, Qt::CaseInsensitive) != 0) continue;
            if (m_w->m_meta.at(i).file == file) return i;      // each file's formulas mean its own sheets first
            if (other < 0) other = i;
        }
        return other;
    }
    QSize usedSize(int sheet) const override { const SheetTable *t = m_w->table(sheet); return t ? QSize(t->columnCount(), t->rowCount()) : QSize(0, 0); }
    QVariant constant(int sheet, int row, int col) const override
    {
        const SheetTable *t = m_w->table(sheet);
        if (!t) return QVariant();
        const QTableWidgetItem *it = t->item(row, col);
        if (!it) return QVariant();
        const QVariant v = it->data(ValueRole);
        return isBlank(v) ? QVariant() : v;
    }
private:
    const SpreadsheetWidget *m_w;
};

// ---------------------------------------------------------------- set up

SpreadsheetWidget::Clip SpreadsheetWidget::s_clip;

SpreadsheetWidget::SpreadsheetWidget(QWidget *parent) : QWidget(parent)
{
    m_cells = new SheetCells(this);
    m_engine = new FormulaEngine(m_cells);
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    m_bar = new QWidget(this);
    QHBoxLayout *b = new QHBoxLayout(m_bar);
    b->setContentsMargins(0, 0, 0, 4);
    b->setSpacing(6);
    m_name = new QLineEdit(m_bar);
    m_name->setFixedWidth(84);
    m_name->setAlignment(Qt::AlignCenter);
    m_name->setToolTip(tr("Type a cell or range, e.g. C12 or A1:D20, to go there"));
    QLabel *fx = new QLabel(QStringLiteral("<i>fx</i>"), m_bar);
    m_formula = new QLineEdit(m_bar);
    m_formula->setAccessibleName(tr("Formula"));
    m_formula->installEventFilter(this);
    m_hint = new QLabel(m_bar);
    m_hint->hide();
    b->addWidget(m_name);
    b->addWidget(fx);
    b->addWidget(m_formula, 1);
    b->addWidget(m_hint);
    v->addWidget(m_bar);
    m_bar->hide();

    m_tabs = new QTabWidget(this);
    m_tabs->setTabPosition(QTabWidget::South);
    m_tabs->setDocumentMode(true);
    m_tabs->tabBar()->setDrawBase(false);
    m_stats = new QLabel(m_tabs);
    m_stats->setContentsMargins(8, 2, 8, 2);
    m_tabs->installEventFilter(this);
    m_tabs->tabBar()->installEventFilter(this);
    m_placeholder = new QLabel(this);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    m_placeholder->setStyleSheet(QStringLiteral("color: #777; border: 1px dashed #aaa; background: #fafafa;"));
    v->addWidget(m_tabs, 1);
    v->addWidget(m_placeholder, 1);
    m_tabs->hide();
    setPlaceholder(tr("Spreadsheet\nSet filePath to one or more .xlsx / .csv files (separate with ;)\nor call load() from code"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) {
        if (i < 0 || m_filling) return;
        syncBar();
        emit sheetChanged(i, sheetName(i));
    });
    connect(m_formula, &QLineEdit::returnPressed, this, [this]() {
        commitBar();
        if (SheetTable *t = table(currentSheet())) { t->setFocus(); t->step(1); }
    });
    connect(m_name, &QLineEdit::returnPressed, this, [this]() {
        const QList<QRect> r = FormulaEngine::references(m_name->text().trimmed().toUpper());
        if (!r.isEmpty()) select(r.first());
        syncBar();
    });

    // function names while a formula is typed
    QCompleter *c = new QCompleter(FormulaEngine::functions(), this);
    c->setCaseSensitivity(Qt::CaseInsensitive);
    c->setWidget(m_formula);
    connect(m_formula, &QLineEdit::textEdited, this, [this, c](const QString &text) {
        const QString left = text.left(m_formula->cursorPosition());
        int i = left.size();
        while (i > 0 && (left.at(i - 1).isLetter() || (left.at(i - 1) == '.' && i > 1))) --i;
        const QString word = left.mid(i);
        if (!text.startsWith('=') || word.size() < 2) { c->popup()->hide(); return; }
        c->setCompletionPrefix(word);
        if (c->completionCount() == 0 || (c->completionCount() == 1 && c->currentCompletion() == word.toUpper())) { c->popup()->hide(); return; }
        c->complete(QRect(qMin(sgabTextWidth(m_formula->fontMetrics(), left), qMax(0, m_formula->width() - 190)), m_formula->height() - 2, 180, 1));
    });
    connect(c, static_cast<void (QCompleter::*)(const QString &)>(&QCompleter::activated), this, [this, c](const QString &name) {
        const int pos = m_formula->cursorPosition(), start = pos - c->completionPrefix().size();
        QString t = m_formula->text();
        t.replace(start, pos - start, name + '(');
        m_formula->setText(t);
        m_formula->setCursorPosition(start + name.size() + 1);
        editingChanged();
    });
}

SpreadsheetWidget::~SpreadsheetWidget()
{
    m_filling = true;
    delete m_engine;
    delete m_cells;
}

void SpreadsheetWidget::setPlaceholder(const QString &text)
{
    m_placeholder->setText(text);
}

void SpreadsheetWidget::updateParts()
{
    const bool any = m_tabs->count() > 0;
    m_tabs->setVisible(any);
    m_placeholder->setVisible(!any);
    m_bar->setVisible(any && m_showBar);
    if (m_toolbar) m_toolbar->setVisible(any && m_showToolbar);
}

void SpreadsheetWidget::clearSheets()
{
    stopEditing();
    m_filling = true;
    while (m_tabs->count()) { QWidget *w = m_tabs->widget(0); m_tabs->removeTab(0); delete w; }
    m_filling = false;
    m_meta.clear();
    m_files.clear();
    m_engine->clear();
    m_undo.clear();
    m_redo.clear();
    updateParts();
}

SheetTable *SpreadsheetWidget::table(int sheet) const { return static_cast<SheetTable *>(m_tabs->widget(sheet)); }

SheetTable *SpreadsheetWidget::newTable()
{
    SheetTable *t = new SheetTable(this, m_tabs);
    t->verticalHeader()->setDefaultSectionSize(22);
    t->horizontalHeader()->setDefaultSectionSize(90);
    t->setItemDelegate(new SheetDelegate(t,
        [this, t](QLineEdit *l, const QModelIndex &i) { startEditing(l, m_tabs->indexOf(t), QPoint(i.column(), i.row())); },
        [this, t](const QModelIndex &i) { return editText(m_tabs->indexOf(t), i.row(), i.column()); },
        [this, t](const QModelIndex &i, const QString &text) { edit(i.row(), i.column(), text); }));
    t->setEditTriggers(m_editable ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed
                                  : QAbstractItemView::NoEditTriggers);
    connect(t, &QTableWidget::itemChanged, this, [this, t](QTableWidgetItem *it) {
        if (m_filling) return;
        // changed from outside this class: keep numbers as numbers
        const int sheet = m_tabs->indexOf(t), r = it->row(), c = it->column();
        const QString text = it->text();
        CellState s = typed(sheet, r, c, text);
        applyState(sheet, r, c, s);
        later();
        emit cellEdited(sheet, r, c, cell(sheet, r, c));
    });
    connect(t, &QTableWidget::currentCellChanged, this, [this, t](int r, int c) {
        if (m_filling || r < 0 || c < 0) return;
        const int sheet = m_tabs->indexOf(t);
        emit cellSelected(sheet, r, c, cell(sheet, r, c));
    });
    connect(t->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this, t]() { if (!m_filling) { syncBar(); t->viewport()->update(); } });
    return t;
}

void SpreadsheetWidget::growTable(SheetTable *t, int rows, int cols)
{
    if (rows > t->rowCount()) t->setRowCount(qMin(rows, 1048576));
    const int old = t->columnCount();
    if (cols > old) {
        t->setColumnCount(qMin(cols, 16384));
        for (int c = old; c < t->columnCount(); ++c) t->setHorizontalHeaderItem(c, new QTableWidgetItem(Xlsx::columnName(c)));
    }
}

// Shows the values, styles, merges and widths of s; formulas are set separately
void SpreadsheetWidget::fillTable(int sheet, const SheetData &s)
{
    SheetTable *t = table(sheet);
    if (!t) return;
    const bool was = m_filling;
    m_filling = true;
    t->setUpdatesEnabled(false);
    t->clearSpans();
    t->clearContents();
    int cols = qMax(1, s.columnCount()), rows = qMax(1, s.rows.size());
    foreach (const CellPos &p, s.formulas.keys()) { rows = qMax(rows, p.first + 1); cols = qMax(cols, p.second + 1); }
    foreach (const CellPos &p, s.styles.keys()) { rows = qMax(rows, p.first + 1); cols = qMax(cols, p.second + 1); }
    // empty room to type in, like in Excel
    if (m_editable) { rows = qMax(rows + 20, 40); cols = qMax(cols + 3, 12); }
    t->setRowCount(rows);
    t->setColumnCount(cols);
    QStringList headers;
    for (int c = 0; c < cols; ++c) headers << Xlsx::columnName(c);
    t->setHorizontalHeaderLabels(headers);
    for (int r = 0; r < s.rows.size(); ++r) {
        const QVariantList &row = s.rows.at(r);
        for (int c = 0; c < row.size(); ++c) {
            if (isBlank(row.at(c))) continue;
            QTableWidgetItem *it = new QTableWidgetItem;
            it->setData(ValueRole, row.at(c));
            t->setItem(r, c, it);
        }
    }
    for (QHash<CellPos, CellStyle>::const_iterator i = s.styles.constBegin(); i != s.styles.constEnd(); ++i) {
        if (i.value().isDefault()) continue;
        QTableWidgetItem *it = t->item(i.key().first, i.key().second);
        if (!it) { it = new QTableWidgetItem; t->setItem(i.key().first, i.key().second, it); }
        it->setData(StyleRole, QVariant::fromValue(i.value()));
    }
    foreach (const QRect &m, s.merges) {
        if (m.width() * m.height() <= 1 || m.y() >= rows || m.x() >= cols) continue;
        t->setSpan(m.y(), m.x(), qMin(m.height(), rows - m.y()), qMin(m.width(), cols - m.x()));
        if (QTableWidgetItem *it = t->item(m.y(), m.x())) {
            CellStyle st = it->data(StyleRole).value<CellStyle>();
            if (st.align.isEmpty()) { st.align = QStringLiteral("center"); it->setData(StyleRole, QVariant::fromValue(st)); }
        }
    }
    for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) if (t->item(r, c)) render(sheet, r, c);
    for (int c = 0; c < cols; ++c) t->setColumnWidth(c, s.columnWidths.contains(c) ? qBound(8, int(s.columnWidths.value(c) + 0.5), 800) : t->horizontalHeader()->defaultSectionSize());
    t->setUpdatesEnabled(true);
    m_filling = was;
}

void SpreadsheetWidget::labelTabs()
{
    // label tabs with the file name only when several files are shown
    QSet<QString> fileSet;
    foreach (const Meta &m, m_meta) fileSet.insert(m.file);
    for (int i = 0; i < m_meta.size(); ++i) {
        QString label = fileSet.size() > 1 && !m_meta.at(i).file.isEmpty()
            ? QFileInfo(m_meta.at(i).file).fileName() + QStringLiteral(" / ") + m_meta.at(i).sheet : m_meta.at(i).sheet;
        m_tabs->setTabText(i, label);
        m_tabs->setTabToolTip(i, m_meta.at(i).file.isEmpty() ? m_meta.at(i).sheet : m_meta.at(i).file + QStringLiteral(" : ") + m_meta.at(i).sheet);
    }
}

void SpreadsheetWidget::loadWorkbook(const WorkbookData &wb, const QString &fileLabel)
{
    m_filling = true;
    const int first = m_tabs->count();
    foreach (const SheetData &s, wb.sheets) {
        Meta m;
        m.file = fileLabel;
        m.sheet = s.name;
        m_meta << m;
        m_tabs->addTab(newTable(), s.name);
        fillTable(m_tabs->count() - 1, s);
    }
    for (int i = 0; i < wb.sheets.size(); ++i) {
        const QHash<CellPos, QString> &f = wb.sheets.at(i).formulas;
        for (QHash<CellPos, QString>::const_iterator it = f.constBegin(); it != f.constEnd(); ++it)
            m_engine->setFormula(first + i, it.key().first, it.key().second, it.value(), wb.sheets.at(i).cell(it.key().first, it.key().second));
        if (!f.isEmpty()) m_dirty = true;
    }
    for (int i = first; i < m_tabs->count(); ++i) table(i)->setCurrentCell(0, 0);
    m_filling = false;
    labelTabs();
    updateParts();
    calculate();
    syncBar();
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
            // formulas that look at a sheet that is not shown keep the results from the file
            for (int i = 0; i < f.sheets.size(); ++i) {
                QHash<CellPos, QString> &all = f.sheets[i].formulas;
                foreach (const CellPos &pos, all.keys())
                    foreach (const SheetData &s, wb.sheets)
                        if (!f.sheet(s.name) && (all.value(pos).contains(s.name + '!', Qt::CaseInsensitive) || all.value(pos).contains(s.name + QStringLiteral("'!"), Qt::CaseInsensitive))) { all.remove(pos); break; }
            }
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

// ---------------------------------------------------------------- sheets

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

void SpreadsheetWidget::addSheet(const QString &name, const QVector<QVariantList> &rows)
{
    WorkbookData wb;
    SheetData s;
    s.name = name;
    s.rows = rows;
    if (s.rows.isEmpty()) s.rows.resize(20);
    wb.sheets << s;
    loadWorkbook(wb, sheetFile(currentSheet()));
    m_tabs->setCurrentIndex(m_tabs->count() - 1);
}

void SpreadsheetWidget::removeSheet(int sheet)
{
    if (!table(sheet)) return;
    stopEditing();
    QWidget *t = table(sheet);
    m_meta.removeAt(sheet);
    m_engine->removeSheet(sheet);
    m_undo.clear();      // the sheet cannot come back
    m_redo.clear();
    m_tabs->removeTab(sheet);
    delete t;
    m_dirty = true;
    labelTabs();
    updateParts();
    later();
    syncBar();
}

bool SpreadsheetWidget::renameSheet(int sheet, const QString &nameIn)
{
    const QString name = nameIn.trimmed().left(31);
    if (!table(sheet) || name.isEmpty()) return false;
    foreach (const QChar &c, name) if (QStringLiteral("[]:*?/\\").contains(c)) return false;
    for (int i = 0; i < m_meta.size(); ++i)
        if (i != sheet && m_meta.at(i).file == m_meta.at(sheet).file && m_meta.at(i).sheet.compare(name, Qt::CaseInsensitive) == 0) return false;
    m_engine->renameSheet(sheet, m_meta.at(sheet).sheet, name);
    m_meta[sheet].sheet = name;
    m_undo.clear();
    m_redo.clear();
    m_dirty = true;
    labelTabs();
    later();
    syncBar();
    return true;
}

void SpreadsheetWidget::rename(int sheet)
{
    bool ok = false;
    const QString n = QInputDialog::getText(this, tr("Rename sheet"), tr("Sheet name:"), QLineEdit::Normal, sheetName(sheet), &ok);
    if (ok && n != sheetName(sheet) && !renameSheet(sheet, n))
        QMessageBox::information(this, tr("Rename sheet"), tr("Another sheet has this name, or it contains one of [ ] : * ? / \\"));
}

// ---------------------------------------------------------------- cells

int SpreadsheetWidget::rowCount(int sheet) const
{
    calculate();
    const SheetTable *t = table(sheet);
    if (!t) return 0;
    for (int r = t->rowCount() - 1; r >= 0; --r)
        for (int c = 0; c < t->columnCount(); ++c)
            if (t->item(r, c) && !t->item(r, c)->text().isEmpty()) return r + 1;
    return 0;
}

int SpreadsheetWidget::columnCount(int sheet) const
{
    calculate();
    const SheetTable *t = table(sheet);
    if (!t) return 0;
    int last = -1;
    for (int r = 0; r < t->rowCount(); ++r)
        for (int c = t->columnCount() - 1; c > last; --c)
            if (t->item(r, c) && !t->item(r, c)->text().isEmpty()) { last = c; break; }
    return last + 1;
}

QVariant SpreadsheetWidget::cell(int sheet, int row, int col) const
{
    calculate();
    const SheetTable *t = table(sheet);
    if (!t || row < 0 || col < 0 || row >= t->rowCount() || col >= t->columnCount()) return QVariant();
    const QTableWidgetItem *it = t->item(row, col);
    if (!it) return QVariant();
    const QVariant v = it->data(ValueRole);
    return v.isValid() ? v : it->text().isEmpty() ? QVariant() : QVariant(it->text());
}

QString SpreadsheetWidget::formula(int sheet, int row, int col) const
{
    const QString f = m_engine->formula(sheet, row, col);
    return f.isEmpty() ? QString() : '=' + f;
}

CellStyle SpreadsheetWidget::cellStyle(int sheet, int row, int col) const
{
    const SheetTable *t = table(sheet);
    const QTableWidgetItem *it = t ? t->item(row, col) : 0;
    return it ? it->data(StyleRole).value<CellStyle>() : CellStyle();
}

void SpreadsheetWidget::setCellStyle(int sheet, const QRect &range, const CellStyle &style)
{
    // from code, like setCell(): not a step the user could undo
    if (!table(sheet)) return;
    for (int r = range.top(); r <= range.bottom(); ++r) for (int c = range.left(); c <= range.right(); ++c) {
        CellState s = state(sheet, r, c);
        s.style = style;
        applyState(sheet, r, c, s);
    }
    later();
}

void SpreadsheetWidget::setCell(int sheet, int row, int col, const QVariant &value)
{
    SheetTable *t = table(sheet);
    if (!t || row < 0 || col < 0 || row >= 1048576 || col >= 16384) return;
    CellState s;
    s.style = cellStyle(sheet, row, col);
    if (value.type() == QVariant::String && value.toString().startsWith('=') && value.toString().size() > 1) s.formula = value.toString().mid(1);
    else s.value = value;
    applyState(sheet, row, col, s);
    later();
}

SpreadsheetWidget::CellState SpreadsheetWidget::state(int sheet, int row, int col) const
{
    CellState s;
    s.formula = m_engine->formula(sheet, row, col);
    s.style = cellStyle(sheet, row, col);
    const SheetTable *t = table(sheet);
    if (t && t->item(row, col)) s.value = t->item(row, col)->data(ValueRole);
    return s;
}

void SpreadsheetWidget::applyState(int sheet, int row, int col, const CellState &s)
{
    SheetTable *t = table(sheet);
    if (!t) return;
    const bool was = m_filling;
    m_filling = true;
    growTable(t, row + 1, col + 1);
    if (s.formula.isEmpty()) m_engine->removeFormula(sheet, row, col);
    else m_engine->setFormula(sheet, row, col, s.formula, s.value);
    if (isBlank(s.value) && s.formula.isEmpty() && s.style.isDefault()) delete t->takeItem(row, col);
    else {
        QTableWidgetItem *it = t->item(row, col);
        if (!it) { it = new QTableWidgetItem; t->setItem(row, col, it); }
        it->setData(ValueRole, s.value);
        it->setData(StyleRole, s.style.isDefault() ? QVariant() : QVariant::fromValue(s.style));
        render(sheet, row, col);
    }
    m_filling = was;
    m_dirty = true;
}

void SpreadsheetWidget::render(int sheet, int row, int col)
{
    SheetTable *t = table(sheet);
    QTableWidgetItem *it = t->item(row, col);
    if (!it) return;
    const QVariant v = it->data(ValueRole);
    const CellStyle s = it->data(StyleRole).value<CellStyle>();
    QColor color;
    QString text;
    if (s.format.isEmpty()) text = displayText(v);
    else if (v.type() == QVariant::String || v.type() == QVariant::Bool) text = displayText(v);
    else text = NumberFormat::format(v, s.format, &color);
    if (it->text() != text) it->setText(text);
    const bool error = FormulaEngine::isError(v), number = NumberFormat::isNumber(v) && v.type() != QVariant::String;
    Qt::Alignment a = s.align == QLatin1String("center") || (s.align.isEmpty() && (error || v.type() == QVariant::Bool)) ? Qt::AlignHCenter
                    : s.align == QLatin1String("right") || (s.align.isEmpty() && number) ? Qt::AlignRight : Qt::AlignLeft;
    it->setTextAlignment(int(a | Qt::AlignVCenter));
    if (!s.color.isEmpty()) color = QColor(s.color);
    if (error) color = QColor(QStringLiteral("#C62828"));
    // a light fill from a workbook stays readable in a dark theme
    if (!color.isValid() && !s.background.isEmpty()) color = qGray(QColor(s.background).rgb()) > 140 ? QColor(Qt::black) : QColor(Qt::white);
    it->setData(Qt::ForegroundRole, color.isValid() ? QVariant(QBrush(color)) : QVariant());
    it->setData(Qt::BackgroundRole, s.background.isEmpty() ? QVariant() : QVariant(QBrush(QColor(s.background))));
    if (s.bold || s.italic || s.underline) {
        QFont f = t->font();
        f.setBold(s.bold);
        f.setItalic(s.italic);
        f.setUnderline(s.underline);
        it->setData(Qt::FontRole, f);
    } else if (it->data(Qt::FontRole).isValid()) it->setData(Qt::FontRole, QVariant());
}

void SpreadsheetWidget::calculate() const
{
    if (!m_dirty) return;
    m_dirty = false;
    SpreadsheetWidget *self = const_cast<SpreadsheetWidget *>(this);
    const QList<FormulaEngine::Change> changes = m_engine->recalculate();
    self->m_filling = true;
    foreach (const FormulaEngine::Change &c, changes) {
        SheetTable *t = table(c.sheet);
        if (!t) continue;
        QTableWidgetItem *it = t->item(c.row, c.col);
        if (!it) { self->growTable(t, c.row + 1, c.col + 1); it = new QTableWidgetItem; t->setItem(c.row, c.col, it); }
        it->setData(ValueRole, c.value);
        self->render(c.sheet, c.row, c.col);
    }
    self->m_filling = false;
}

// Many setCell() calls in a row calculate once
void SpreadsheetWidget::later()
{
    QTimer::singleShot(0, this, [this]() { calculate(); syncBar(); });
}

SheetData SpreadsheetWidget::sheetData(int sheet) const
{
    SheetData s;
    const SheetTable *t = table(sheet);
    if (!t) return s;
    s.name = sheetName(sheet);
    if (s.name.isEmpty()) s.name = m_tabs->tabText(sheet);
    const int rows = rowCount(sheet), cols = columnCount(sheet);
    s.formulas = m_engine->formulas(sheet);
    for (int r = 0; r < rows; ++r) {
        QVariantList row;
        for (int c = 0; c < cols; ++c) row << cell(sheet, r, c);
        s.rows << row;
    }
    for (int r = 0; r < t->rowCount(); ++r)
        for (int c = 0; c < t->columnCount(); ++c) {
            if (const QTableWidgetItem *it = t->item(r, c)) {
                const CellStyle st = it->data(StyleRole).value<CellStyle>();
                if (!st.isDefault()) s.styles.insert(CellPos(r, c), st);
            }
            int rs = t->rowSpan(r, c), cs = t->columnSpan(r, c);
            if (rs <= 1 && cs <= 1) continue;
            bool inside = false;   // only the top-left cell of a span starts a merge
            foreach (const QRect &m, s.merges) if (m.contains(c, r)) inside = true;
            if (!inside) s.merges << QRect(c, r, cs, rs);
        }
    const int normal = t->horizontalHeader()->defaultSectionSize();
    for (int c = 0; c < t->columnCount(); ++c) if (t->columnWidth(c) != normal && !t->isColumnHidden(c)) s.columnWidths.insert(c, t->columnWidth(c));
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
        if (!used.contains(s.name, Qt::CaseInsensitive)) n = s.name;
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
    return Importer::writeWorkbook(path, workbook(), error);
}

// ---------------------------------------------------------------- undo steps

void SpreadsheetWidget::run(int sheet, const QList<CellChange> &all)
{
    QList<CellChange> cells;
    foreach (const CellChange &c, all)
        if (c.before.formula != c.after.formula || c.before.style.key() != c.after.style.key()
            || (c.after.formula.isEmpty() && (c.before.value != c.after.value || c.before.value.type() != c.after.value.type()))) cells << c;
    if (cells.isEmpty()) return;
    Command cmd;
    cmd.sheet = sheet;
    cmd.cells = cells;
    cmd.whole = false;
    m_undo << cmd;
    while (m_undo.size() > 100) m_undo.removeFirst();
    m_redo.clear();
    foreach (const CellChange &c, cells) applyState(sheet, c.row, c.col, c.after);
    calculate();
    syncBar();
    foreach (const CellChange &c, cells)
        if (c.before.formula != c.after.formula || c.before.value != c.after.value) emit cellEdited(sheet, c.row, c.col, cell(sheet, c.row, c.col));
}

QHash<int, QHash<CellPos, QString> > SpreadsheetWidget::allFormulas() const
{
    QHash<int, QHash<CellPos, QString> > f;
    for (int i = 0; i < sheetCount(); ++i) f.insert(i, m_engine->formulas(i));
    return f;
}

void SpreadsheetWidget::setFormulas(const QHash<int, QHash<CellPos, QString> > &f)
{
    m_engine->clear();
    for (QHash<int, QHash<CellPos, QString> >::const_iterator s = f.constBegin(); s != f.constEnd(); ++s)
        for (QHash<CellPos, QString>::const_iterator it = s.value().constBegin(); it != s.value().constEnd(); ++it) {
            const QTableWidgetItem *i = table(s.key()) ? table(s.key())->item(it.key().first, it.key().second) : 0;
            m_engine->setFormula(s.key(), it.key().first, it.key().second, it.value(), i ? i->data(ValueRole) : QVariant());
        }
    m_dirty = true;
}

void SpreadsheetWidget::restore(const Command &c, bool before)
{
    if (c.whole) {
        fillTable(c.sheet, before ? c.before : c.after);
        setFormulas(before ? c.formulasBefore : c.formulasAfter);
    } else {
        for (int i = 0; i < c.cells.size(); ++i) {
            const CellChange &x = c.cells.at(before ? c.cells.size() - 1 - i : i);
            applyState(c.sheet, x.row, x.col, before ? x.before : x.after);
        }
    }
    calculate();
    m_tabs->setCurrentIndex(c.sheet);
    syncBar();
    if (c.whole) { emit cellEdited(c.sheet, 0, 0, cell(c.sheet, 0, 0)); return; }
    foreach (const CellChange &x, c.cells) if (x.before.formula != x.after.formula || x.before.value != x.after.value) emit cellEdited(c.sheet, x.row, x.col, cell(c.sheet, x.row, x.col));
}

bool SpreadsheetWidget::undo()
{
    if (m_undo.isEmpty()) return false;
    const Command c = m_undo.takeLast();
    m_redo << c;
    restore(c, true);
    return true;
}

bool SpreadsheetWidget::redo()
{
    if (m_redo.isEmpty()) return false;
    const Command c = m_redo.takeLast();
    m_undo << c;
    restore(c, false);
    return true;
}

// ---------------------------------------------------------------- typing

QString SpreadsheetWidget::editText(int sheet, int row, int col) const
{
    const QString f = formula(sheet, row, col);
    if (!f.isEmpty()) return f;
    const QVariant v = cell(sheet, row, col);
    if (v.type() == QVariant::Double && NumberFormat::resolve(cellStyle(sheet, row, col).format).contains('%')) return QString::number(v.toDouble() * 100, 'g', 13) + '%';
    if (v.type() == QVariant::Double) return QString::number(v.toDouble(), 'g', qAbs(v.toDouble()) < 1e15 ? 15 : 17);
    const QString s = displayText(v);
    // text that would turn into a number or formula when typed again
    double d;
    if (v.type() == QVariant::String && (s.startsWith('=') || NumberFormat::parseNumber(s, &d))) return '\'' + s;
    return s;
}

SpreadsheetWidget::CellState SpreadsheetWidget::typed(int sheet, int row, int col, const QString &text) const
{
    CellState s;
    s.style = cellStyle(sheet, row, col);
    const QString t = text.trimmed();
    if (t.isEmpty()) return s;
    if (t.startsWith('=') && t.size() > 1) { s.formula = t.mid(1); return s; }
    if (text.startsWith('\'')) { s.value = text.mid(1); return s; }
    if (s.style.format == QLatin1String("@")) { s.value = text; return s; }
    if (!t.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) || !t.compare(QLatin1String("FALSE"), Qt::CaseInsensitive)) {
        s.value = !t.compare(QLatin1String("TRUE"), Qt::CaseInsensitive);
        return s;
    }
    double d;
    if (NumberFormat::parseNumber(t, &d)) {
        s.value = d;
        if (s.style.format.isEmpty()) {
            if (t.endsWith('%')) s.style.format = t.contains('.') ? QStringLiteral("0.00%") : QStringLiteral("0%");
            else if (t.startsWith('$')) s.style.format = t.contains('.') ? QStringLiteral("$#,##0.00") : QStringLiteral("$#,##0");
        }
        return s;
    }
    QDateTime dt;
    if (t.at(0).isDigit() && NumberFormat::parseDate(t, &dt)) { s.value = dt.time() == QTime(0, 0) ? QVariant(dt.date()) : QVariant(dt); return s; }
    s.value = text;
    return s;
}

void SpreadsheetWidget::edit(int row, int col, const QString &text)
{
    const int sheet = currentSheet();
    if (!m_editable || !table(sheet) || row < 0 || col < 0) return;
    run(sheet, QList<CellChange>() << CellChange{ row, col, state(sheet, row, col), typed(sheet, row, col, text) });
    if (text.startsWith('=')) {
        const QString wrong = FormulaEngine::check(text);
        if (QTableWidgetItem *it = table(sheet)->item(row, col)) { m_filling = true; it->setToolTip(wrong); m_filling = false; }
    } else if (QTableWidgetItem *it = table(sheet)->item(row, col)) { if (!it->toolTip().isEmpty()) { m_filling = true; it->setToolTip(QString()); m_filling = false; } }
}

void SpreadsheetWidget::startEditing(QLineEdit *line, int sheet, const QPoint &cell)
{
    m_edit = line;
    m_editSheet = sheet;
    m_editCell = cell;
    m_refStart = -1;
    connect(line, &QLineEdit::textChanged, this, &SpreadsheetWidget::editingChanged, Qt::UniqueConnection);
    connect(line, &QLineEdit::cursorPositionChanged, this, &SpreadsheetWidget::editingChanged, Qt::UniqueConnection);
    editingChanged();
}

void SpreadsheetWidget::stopEditing()
{
    if (!m_edit) return;
    disconnect(m_edit.data(), &QLineEdit::textChanged, this, &SpreadsheetWidget::editingChanged);
    disconnect(m_edit.data(), &QLineEdit::cursorPositionChanged, this, &SpreadsheetWidget::editingChanged);
    m_edit = 0;
    m_editSheet = -1;
    m_hint->hide();
    for (int i = 0; i < m_tabs->count(); ++i) { table(i)->setFocusPolicy(Qt::StrongFocus); table(i)->viewport()->update(); }
    syncBar();
}

void SpreadsheetWidget::commitBar()
{
    if (m_edit != m_formula) return;
    const int sheet = m_editSheet;
    const QPoint c = m_editCell;
    const QString text = m_formula->text();
    m_edit = 0;
    m_hint->hide();
    for (int i = 0; i < m_tabs->count(); ++i) table(i)->setFocusPolicy(Qt::StrongFocus);
    if (table(sheet) && text != editText(sheet, c.y(), c.x())) {
        m_tabs->setCurrentIndex(sheet);
        table(sheet)->setCurrentCell(c.y(), c.x());
        edit(c.y(), c.x(), text);
    } else if (sheet != currentSheet()) m_tabs->setCurrentIndex(sheet);
    syncBar();
    if (table(currentSheet())) table(currentSheet())->viewport()->update();
}

// A click on the sheet adds a reference when the formula waits for one: after an operator, ( or ,
bool SpreadsheetWidget::takesReference() const
{
    if (!m_edit || !m_editable || !m_edit->text().startsWith('=')) return false;
    const int pos = m_edit->cursorPosition();
    if (m_refStart >= 0 && pos == m_refStart + m_refLength) return true;
    const QString left = m_edit->text().left(pos).trimmed();
    return !left.isEmpty() && QStringLiteral("=(,;+-*/^&<>").contains(left.at(left.size() - 1)) && left.count('"') % 2 == 0;
}

void SpreadsheetWidget::insertReference(const QRect &r)
{
    if (!m_edit) return;
    QString ref = cellName(r.y(), r.x());
    if (r.width() > 1 || r.height() > 1) ref += ':' + cellName(r.bottom(), r.right());
    if (currentSheet() != m_editSheet) { QString n = sheetName(currentSheet()); ref = '\'' + n.replace('\'', QLatin1String("''")) + QStringLiteral("'!") + ref; }
    QString t = m_edit->text();
    const bool again = m_refStart >= 0 && m_edit->cursorPosition() == m_refStart + m_refLength;
    const int start = again ? m_refStart : m_edit->cursorPosition();
    t.replace(start, again ? m_refLength : 0, ref);
    m_refStart = start;
    m_refLength = ref.size();
    m_edit->setText(t);
    m_edit->setCursorPosition(start + ref.size());
    m_edit->setFocus();
}

void SpreadsheetWidget::editingChanged()
{
    if (!m_edit) return;
    // a click must not take the focus (and end the editing) while it means "this cell"
    const Qt::FocusPolicy p = takesReference() ? Qt::NoFocus : Qt::StrongFocus;
    for (int i = 0; i < m_tabs->count(); ++i) if (table(i)->focusPolicy() != p) table(i)->setFocusPolicy(p);
    if (table(m_editSheet)) table(m_editSheet)->viewport()->update();
    // what the function under the cursor expects
    const QString left = m_edit->text().left(m_edit->cursorPosition());
    QString hint;
    if (left.startsWith('=')) {
        int depth = 0;
        for (int i = left.size() - 1; i > 0 && hint.isEmpty(); --i) {
            if (left.at(i) == ')') ++depth;
            else if (left.at(i) == '(' && depth-- == 0) {
                int j = i;
                while (j > 0 && (left.at(j - 1).isLetterOrNumber() || left.at(j - 1) == '.')) --j;
                hint = FormulaEngine::signature(left.mid(j, i - j));
                depth = 0;
            }
        }
    }
    m_hint->setText(hint);
    m_hint->setVisible(!hint.isEmpty());
    if (m_edit != m_formula) {
        m_formula->setText(m_edit->text());
        m_edit->resize(qMax(m_edit->width(), qMin(sgabTextWidth(m_edit->fontMetrics(), m_edit->text()) + 28, m_edit->parentWidget() ? m_edit->parentWidget()->width() - m_edit->x() : 9999)), m_edit->height());
    }
}

// Average, count and sum of the selection: at the right, beside the sheet tabs
void SpreadsheetWidget::placeStats()
{
    const QSize s = m_stats->sizeHint();
    const QTabBar *bar = m_tabs->tabBar();
    const int free = m_tabs->width() - bar->x() - (bar->count() ? bar->tabRect(bar->count() - 1).right() : 0) - 8;
    m_stats->setGeometry(m_tabs->width() - s.width(), m_tabs->height() - s.height() - 4, s.width(), s.height());
    m_stats->setVisible(!m_stats->text().isEmpty() && s.width() <= free && !m_tabs->tabBar()->isHidden());
    m_stats->raise();
}

void SpreadsheetWidget::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (m_toolbar && (e->type() == QEvent::StyleChange || e->type() == QEvent::PaletteChange)) IconSet::tint(m_toolbar, m_name->palette().color(QPalette::Text));
}

void SpreadsheetWidget::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    if (m_toolbar) IconSet::tint(m_toolbar, m_name->palette().color(QPalette::Text));
}

bool SpreadsheetWidget::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_tabs && e->type() == QEvent::Resize) QTimer::singleShot(0, this, [this]() { placeStats(); });
    if (o == m_formula) {
        SheetTable *t = table(currentSheet());
        if (e->type() == QEvent::FocusIn && m_editable && t && !m_edit && t->currentRow() >= 0)
            startEditing(m_formula, currentSheet(), QPoint(t->currentColumn(), t->currentRow()));
        else if (e->type() == QEvent::FocusOut && static_cast<QFocusEvent *>(e)->reason() != Qt::PopupFocusReason && static_cast<QFocusEvent *>(e)->reason() != Qt::ActiveWindowFocusReason) commitBar();
        else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape && m_edit == m_formula) {
            stopEditing();
            if (t) t->setFocus();
            return true;
        }
    } else if (o == m_tabs->tabBar() && m_editable) {
        if (e->type() == QEvent::MouseButtonDblClick) {
            const int i = m_tabs->tabBar()->tabAt(static_cast<QMouseEvent *>(e)->pos());
            if (i >= 0) { rename(i); return true; }
        } else if (e->type() == QEvent::ContextMenu) {
            const int i = m_tabs->tabBar()->tabAt(static_cast<QContextMenuEvent *>(e)->pos());
            QMenu m(this);
            connect(m.addAction(tr("New sheet")), &QAction::triggered, this, [this]() {
                int n = sheetCount() + 1;
                while (sheetIndex(QStringLiteral("Sheet%1").arg(n)) >= 0) ++n;
                addSheet(QStringLiteral("Sheet%1").arg(n));
            });
            if (i >= 0) {
                connect(m.addAction(tr("Rename...")), &QAction::triggered, this, [this, i]() { rename(i); });
                QAction *d = m.addAction(tr("Delete sheet"));
                d->setEnabled(sheetCount() > 1);
                connect(d, &QAction::triggered, this, [this, i]() {
                    if (QMessageBox::question(this, tr("Delete sheet"), tr("Delete the sheet '%1'? This cannot be undone.").arg(sheetName(i))) == QMessageBox::Yes) removeSheet(i);
                });
            }
            m.exec(static_cast<QContextMenuEvent *>(e)->globalPos());
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

void SpreadsheetWidget::syncBar()
{
    const int sheet = currentSheet();
    SheetTable *t = table(sheet);
    const QRect r = selection();
    m_stats->hide();
    if (!t || !r.isValid()) { m_stats->clear(); if (!m_edit) { m_name->clear(); m_formula->clear(); } return; }
    if (!m_edit) {
        m_name->setText(r.width() * r.height() > 1 ? cellName(r.y(), r.x()) + ':' + cellName(r.bottom(), r.right()) : cellName(r.y(), r.x()));
        m_formula->setText(editText(sheet, t->currentRow(), t->currentColumn()));
        m_formula->setCursorPosition(0);
        m_formula->setReadOnly(!m_editable);
    }
    double sum = 0;
    int count = 0, numbers = 0;
    if (r.width() * r.height() > 1 && qint64(r.width()) * r.height() <= 500000)
        for (int row = r.top(); row <= r.bottom(); ++row) for (int c = r.left(); c <= r.right(); ++c) {
            const QTableWidgetItem *it = t->item(row, c);
            if (!it || it->text().isEmpty()) continue;
            ++count;
            const QVariant v = it->data(ValueRole);
            if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) { ++numbers; sum += v.toDouble(); }
        }
    const QString f = QStringLiteral("#,##0.##");
    auto plain = [&f](double d) { QString s = NumberFormat::format(d, f); if (s.endsWith('.')) s.chop(1); return s; };
    m_stats->setText(numbers > 1 ? tr("Average: %1    Count: %2    Sum: %3").arg(plain(sum / numbers)).arg(count).arg(plain(sum)) : count > 1 ? tr("Count: %1").arg(count) : QString());
    placeStats();
    if (m_toolbar) {
        const CellStyle s = cellStyle(sheet, t->currentRow(), t->currentColumn());
        m_buttons.value(QStringLiteral("bold"))->setChecked(s.bold);
        m_buttons.value(QStringLiteral("italic"))->setChecked(s.italic);
        m_buttons.value(QStringLiteral("underline"))->setChecked(s.underline);
        m_buttons.value(QStringLiteral("left"))->setChecked(s.align == QLatin1String("left"));
        m_buttons.value(QStringLiteral("center"))->setChecked(s.align == QLatin1String("center"));
        m_buttons.value(QStringLiteral("right"))->setChecked(s.align == QLatin1String("right"));
        m_buttons.value(QStringLiteral("undo"))->setEnabled(canUndo() && m_editable);
        m_buttons.value(QStringLiteral("redo"))->setEnabled(canRedo() && m_editable);
        int k = m_format->findData(s.format);
        if (k < 0) k = m_format->count() - 1;    // Custom
        const bool was = m_format->blockSignals(true);
        m_format->setCurrentIndex(k);
        m_format->blockSignals(was);
    }
}

// ---------------------------------------------------------------- what the user can do

QRect SpreadsheetWidget::selection() const
{
    const SheetTable *t = table(currentSheet());
    if (!t) return QRect();
    const QList<QTableWidgetSelectionRange> r = t->selectedRanges();
    if (!r.isEmpty()) return QRect(QPoint(r.first().leftColumn(), r.first().topRow()), QPoint(r.first().rightColumn(), r.first().bottomRow()));
    return t->currentRow() >= 0 && t->currentColumn() >= 0 ? QRect(t->currentColumn(), t->currentRow(), 1, 1) : QRect();
}

void SpreadsheetWidget::select(const QRect &r)
{
    SheetTable *t = table(currentSheet());
    if (!t || !r.isValid() || r.x() < 0 || r.y() < 0) return;
    // A:A and 1:1 reach to the end of the sheet that is there
    const int bottom = r.bottom() >= 1048575 ? t->rowCount() - 1 : r.bottom(), right = r.right() >= 16383 ? t->columnCount() - 1 : r.right();
    if (m_editable && bottom < 100000 && right < 1000) growTable(t, bottom + 1, right + 1);
    if (r.y() >= t->rowCount() || r.x() >= t->columnCount()) return;
    t->clearSelection();
    t->setCurrentCell(r.y(), r.x());
    t->setRangeSelected(QTableWidgetSelectionRange(r.y(), r.x(), qMin(bottom, t->rowCount() - 1), qMin(right, t->columnCount() - 1)), true);
    t->scrollTo(t->currentIndex());
}

void SpreadsheetWidget::setStyle(StyleKey key, const QVariant &value)
{
    const QRect r = selection();
    const int sheet = currentSheet();
    if (!m_editable || !r.isValid()) return;
    QList<CellChange> cells;
    for (int row = r.top(); row <= r.bottom(); ++row) for (int c = r.left(); c <= r.right(); ++c) {
        CellChange x;
        x.row = row;
        x.col = c;
        x.before = x.after = state(sheet, row, c);
        CellStyle &s = x.after.style;
        switch (key) {
        case Bold: s.bold = value.toBool(); break;
        case Italic: s.italic = value.toBool(); break;
        case Underline: s.underline = value.toBool(); break;
        case Color: s.color = value.toString(); break;
        case Background: s.background = value.toString(); break;
        case Align: s.align = s.align == value.toString() ? QString() : value.toString(); break;
        case Format: s.format = NumberFormat::resolve(value.toString()); break;
        case Wrap: s.wrap = value.toBool(); break;
        case Border: s.border = value.toBool(); break;
        case AllStyles: s = CellStyle(); break;
        }
        cells << x;
    }
    run(sheet, cells);
}

void SpreadsheetWidget::insertCells(bool rows)
{
    const QRect r = selection();
    SheetTable *t = table(currentSheet());
    if (!m_editable || !t || !r.isValid()) return;
    Command c;
    c.sheet = currentSheet();
    c.whole = true;
    c.before = sheetData(c.sheet);
    c.formulasBefore = allFormulas();
    const int at = rows ? r.y() : r.x(), n = rows ? r.height() : r.width();
    m_filling = true;
    for (int i = 0; i < n; ++i) { if (rows) t->insertRow(at); else t->insertColumn(at); }
    m_engine->moveCells(c.sheet, sheetName(c.sheet), rows, at, n);
    if (!rows) for (int i = 0; i < t->columnCount(); ++i) t->setHorizontalHeaderItem(i, new QTableWidgetItem(Xlsx::columnName(i)));
    m_filling = false;
    m_dirty = true;
    calculate();
    c.after = sheetData(c.sheet);
    c.formulasAfter = allFormulas();
    m_undo << c;
    m_redo.clear();
    select(r);
    syncBar();
    emit cellEdited(c.sheet, r.y(), r.x(), QVariant());
}

void SpreadsheetWidget::removeCells(bool rows)
{
    const QRect r = selection();
    SheetTable *t = table(currentSheet());
    if (!m_editable || !t || !r.isValid()) return;
    Command c;
    c.sheet = currentSheet();
    c.whole = true;
    c.before = sheetData(c.sheet);
    c.formulasBefore = allFormulas();
    const int at = rows ? r.y() : r.x(), n = rows ? r.height() : r.width();
    m_filling = true;
    for (int i = 0; i < n; ++i) { if (rows) t->removeRow(at); else t->removeColumn(at); }
    m_engine->moveCells(c.sheet, sheetName(c.sheet), rows, at, -n);
    growTable(t, 20, 5);
    if (!rows) for (int i = 0; i < t->columnCount(); ++i) t->setHorizontalHeaderItem(i, new QTableWidgetItem(Xlsx::columnName(i)));
    m_filling = false;
    m_dirty = true;
    calculate();
    c.after = sheetData(c.sheet);
    c.formulasAfter = allFormulas();
    m_undo << c;
    m_redo.clear();
    select(QRect(r.topLeft(), QSize(1, 1)));
    syncBar();
    emit cellEdited(c.sheet, r.y(), r.x(), cell(c.sheet, r.y(), r.x()));
}

void SpreadsheetWidget::sortRows(bool descending)
{
    const int sheet = currentSheet();
    SheetTable *t = table(sheet);
    if (!m_editable || !t || t->currentColumn() < 0) return;
    QRect r = selection();
    const int key = t->currentColumn();
    if (r.height() < 2) {
        // the block of rows around the current cell, without its heading
        auto filled = [&](int row) { for (int c = 0; c < t->columnCount(); ++c) if (t->item(row, c) && !t->item(row, c)->text().isEmpty()) return true; return false; };
        int top = t->currentRow(), bottom = top;
        if (!filled(top)) return;
        while (top > 0 && filled(top - 1)) --top;
        while (bottom + 1 < t->rowCount() && filled(bottom + 1)) ++bottom;
        bool heading = bottom > top, otherwise = false;
        for (int c = 0; c < t->columnCount() && heading; ++c) {
            const QVariant a = cell(sheet, top, c), b = cell(sheet, top + 1, c);
            if (!isBlank(a) && a.type() != QVariant::String) heading = false;
            if (!isBlank(b) && b.type() != QVariant::String) otherwise = true;
        }
        if (heading && (otherwise || cellStyle(sheet, top, key).bold)) ++top;
        r = QRect(QPoint(0, top), QPoint(columnCount(sheet) - 1, bottom));
    }
    if (r.height() < 2) return;
    QVector<int> order;
    QVector<QVariant> keys;
    for (int i = 0; i < r.height(); ++i) { order << i; keys << cell(sheet, r.y() + i, key); }
    auto rank = [](const QVariant &v) { return v.type() == QVariant::String ? 1 : v.type() == QVariant::Bool ? 2 : 0; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const QVariant &x = keys.at(a), &y = keys.at(b);
        if (isBlank(x) || isBlank(y)) return !isBlank(x) && isBlank(y);       // blanks always last
        int c;
        if (rank(x) != rank(y)) c = rank(x) - rank(y);
        else if (rank(x) == 1) c = QString::localeAwareCompare(x.toString(), y.toString());
        else {
            const double p = x.type() == QVariant::Date || x.type() == QVariant::DateTime ? Xlsx::toSerial(x.toDateTime()) : x.toDouble(),
                         q = y.type() == QVariant::Date || y.type() == QVariant::DateTime ? Xlsx::toSerial(y.toDateTime()) : y.toDouble();
            c = p < q ? -1 : p > q ? 1 : 0;
        }
        return descending ? c > 0 : c < 0;
    });
    QList<CellChange> cells;
    for (int i = 0; i < order.size(); ++i) for (int c = r.left(); c <= r.right(); ++c) {
        CellState from = state(sheet, r.y() + order.at(i), c);
        if (!from.formula.isEmpty()) from.formula = FormulaEngine::shifted(from.formula, i - order.at(i), 0);
        cells << CellChange{ r.y() + i, c, state(sheet, r.y() + i, c), from };
    }
    run(sheet, cells);
}

void SpreadsheetWidget::autoSum()
{
    const int sheet = currentSheet();
    SheetTable *t = table(sheet);
    const QRect r = selection();
    if (!m_editable || !t || !r.isValid()) return;
    auto number = [&](int row, int c) { const QVariant v = cell(sheet, row, c); return v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong; };
    QList<CellChange> cells;
    auto put = [&](int row, int c, const QRect &range) {
        CellState s;
        s.formula = QStringLiteral("SUM(%1:%2)").arg(cellName(range.y(), range.x()), cellName(range.bottom(), range.right()));
        s.style = cellStyle(sheet, row, c);
        if (s.style.format.isEmpty()) s.style.format = cellStyle(sheet, range.bottom(), range.right()).format;
        cells << CellChange{ row, c, state(sheet, row, c), s };
    };
    if (r.height() > 1) {
        // below every selected column; the last selected row is used when it is empty
        bool free = true;
        for (int c = r.left(); c <= r.right(); ++c) if (!isBlank(cell(sheet, r.bottom(), c))) free = false;
        for (int c = r.left(); c <= r.right(); ++c) put(free ? r.bottom() : r.bottom() + 1, c, QRect(c, r.y(), 1, r.height() - (free ? 1 : 0)));
    } else if (r.width() > 1) {
        const bool free = isBlank(cell(sheet, r.y(), r.right()));
        put(r.y(), free ? r.right() : r.right() + 1, QRect(r.x(), r.y(), r.width() - (free ? 1 : 0), 1));
    } else {
        int top = r.y(), left = r.x();
        while (top > 0 && number(top - 1, r.x())) --top;
        while (left > 0 && number(r.y(), left - 1)) --left;
        if (top < r.y()) put(r.y(), r.x(), QRect(r.x(), top, 1, r.y() - top));
        else if (left < r.x()) put(r.y(), r.x(), QRect(left, r.y(), r.x() - left, 1));
    }
    run(sheet, cells);
}

void SpreadsheetWidget::fill(bool down)
{
    const QRect r = selection();
    const int sheet = currentSheet();
    if (!m_editable || !r.isValid()) return;
    // one cell: copy the one above (or to the left), a range: copy its first row (or column)
    const bool one = down ? r.height() == 1 : r.width() == 1;
    if (one && (down ? r.y() : r.x()) == 0) return;
    QList<CellChange> cells;
    for (int row = r.top(); row <= r.bottom(); ++row) for (int c = r.left(); c <= r.right(); ++c) {
        const int fr = down ? (one ? r.y() - 1 : r.y()) : row, fc = down ? c : (one ? r.x() - 1 : r.x());
        if (fr == row && fc == c) continue;
        CellState s = state(sheet, fr, fc);
        if (!s.formula.isEmpty()) s.formula = FormulaEngine::shifted(s.formula, row - fr, c - fc);
        cells << CellChange{ row, c, state(sheet, row, c), s };
    }
    run(sheet, cells);
}

void SpreadsheetWidget::fillTo(const QRect &from, const QRect &to)
{
    const int sheet = currentSheet();
    if (!m_editable || !from.isValid() || !to.isValid() || from == to) return;
    QList<CellChange> cells;
    const bool down = to.height() != from.height();
    const int lanes = down ? from.width() : from.height(), len = down ? from.height() : from.width();
    for (int k = 0; k < lanes; ++k) {
        QList<CellState> src;
        QList<QVariant> values;
        bool plain = true;
        for (int i = 0; i < len; ++i) {
            const CellState s = down ? state(sheet, from.y() + i, from.x() + k) : state(sheet, from.y() + k, from.x() + i);
            src << s;
            QVariant v = s.value;
            if (v.type() == QVariant::Date) v = v.toDate().toString(Qt::ISODate);
            values << v;
            if (!s.formula.isEmpty() || isBlank(s.value) || s.value.type() == QVariant::Bool) plain = false;
        }
        const int first = down ? to.top() : to.left(), last = down ? to.bottom() : to.right(), base = down ? from.top() : from.left();
        for (int p = first; p <= last; ++p) {
            const int i = p - base;
            if (i >= 0 && i < len) continue;
            const int m = ((i % len) + len) % len;
            CellState s = src.at(m);
            if (!s.formula.isEmpty()) s.formula = FormulaEngine::shifted(s.formula, down ? i - m : 0, down ? 0 : i - m);
            else if (plain) {
                QVariant v = DataGridView::seriesValue(values, i);
                if (s.value.type() == QVariant::Date) v = QDate::fromString(v.toString(), Qt::ISODate);
                else if (s.value.type() == QVariant::DateTime) v = s.value;
                else if (v.type() == QVariant::LongLong || v.type() == QVariant::Int) v = v.toDouble();
                s.value = v;
            }
            const int row = down ? p : from.y() + k, c = down ? from.x() + k : p;
            cells << CellChange{ row, c, state(sheet, row, c), s };
        }
    }
    run(sheet, cells);
    select(to);
}

QString SpreadsheetWidget::copyText() const
{
    const QRect r = selection();
    const SheetTable *t = table(currentSheet());
    if (!t || !r.isValid()) return QString();
    QStringList lines;
    for (int row = r.top(); row <= r.bottom(); ++row) {
        QStringList l;
        for (int c = r.left(); c <= r.right(); ++c) l << DataGridView::quotedCell(t->item(row, c) ? t->item(row, c)->text() : QString());
        lines << l.join('\t');
    }
    return lines.join('\n') + (lines.size() > 1 ? QStringLiteral("\n") : QString());
}

void SpreadsheetWidget::copy(bool cut)
{
    const QRect r = selection();
    if (!r.isValid()) return;
    calculate();
    s_clip.text = copyText();
    s_clip.range = r;
    s_clip.cells.clear();
    for (int row = r.top(); row <= r.bottom(); ++row) {
        QList<CellState> l;
        for (int c = r.left(); c <= r.right(); ++c) l << state(currentSheet(), row, c);
        s_clip.cells << l;
    }
    QApplication::clipboard()->setText(s_clip.text);
    if (cut) clearCells();
}

void SpreadsheetWidget::paste()
{
    QString text = QApplication::clipboard()->text();
    const QRect sel = selection();
    const int sheet = currentSheet();
    if (!m_editable || text.isEmpty() || !sel.isValid()) return;
    if (s_clip.cells.isEmpty() || QString(text).remove('\r') != s_clip.text) { pasteText(text); return; }
    // copied from a sheet of this app: with formulas and formats
    const int h = s_clip.cells.size(), w = s_clip.cells.first().size();
    const int rows = sel.height() % h == 0 && sel.width() % w == 0 ? sel.height() : h, cols = sel.height() % h == 0 && sel.width() % w == 0 ? sel.width() : w;
    QList<CellChange> cells;
    for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) {
        CellState s = s_clip.cells.at(r % h).at(c % w);
        const int row = sel.y() + r, col = sel.x() + c;
        if (!s.formula.isEmpty()) s.formula = FormulaEngine::shifted(s.formula, row - (s_clip.range.y() + r % h), col - (s_clip.range.x() + c % w));
        cells << CellChange{ row, col, state(sheet, row, col), s };
    }
    run(sheet, cells);
    select(QRect(sel.topLeft(), QSize(cols, rows)));
}

void SpreadsheetWidget::pasteText(const QString &text)
{
    const QRect sel = selection();
    const int sheet = currentSheet();
    if (!m_editable || !sel.isValid()) return;
    const QList<QStringList> in = DataGridView::splitCells(text);
    int w = 1;
    foreach (const QStringList &l, in) w = qMax(w, l.size());
    const int h = in.size();
    const bool tile = sel.height() % h == 0 && sel.width() % w == 0;
    const int rows = tile ? sel.height() : h, cols = tile ? sel.width() : w;
    QList<CellChange> cells;
    for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c)
        cells << CellChange{ sel.y() + r, sel.x() + c, state(sheet, sel.y() + r, sel.x() + c), typed(sheet, sel.y() + r, sel.x() + c, in.at(r % h).value(c % w)) };
    run(sheet, cells);
    select(QRect(sel.topLeft(), QSize(cols, rows)));
}

void SpreadsheetWidget::clearCells()
{
    const QRect r = selection();
    const int sheet = currentSheet();
    if (!m_editable || !r.isValid()) return;
    QList<CellChange> cells;
    for (int row = r.top(); row <= r.bottom(); ++row) for (int c = r.left(); c <= r.right(); ++c) {
        CellState a;
        a.style = cellStyle(sheet, row, c);
        cells << CellChange{ row, c, state(sheet, row, c), a };
    }
    run(sheet, cells);
}

void SpreadsheetWidget::toggleMerge()
{
    const QRect r = selection();
    SheetTable *t = table(currentSheet());
    if (!m_editable || !t || !r.isValid()) return;
    Command c;
    c.sheet = currentSheet();
    c.whole = true;
    c.before = sheetData(c.sheet);
    c.formulasBefore = c.formulasAfter = allFormulas();
    c.after = c.before;
    bool merged = false;
    for (int i = c.after.merges.size() - 1; i >= 0; --i) if (c.after.merges.at(i).intersects(r)) { c.after.merges.removeAt(i); merged = true; }
    if (!merged) { if (r.width() * r.height() < 2) return; c.after.merges << r; }
    m_undo << c;
    m_redo.clear();
    fillTable(c.sheet, c.after);
    select(r);
    syncBar();
}

bool SpreadsheetWidget::findNext(const QString &text)
{
    m_search = text;
    SheetTable *t = table(currentSheet());
    if (!t || text.isEmpty()) return false;
    calculate();
    const int cols = t->columnCount(), all = t->rowCount() * cols;
    const int start = t->currentRow() < 0 ? 0 : t->currentRow() * cols + t->currentColumn() + 1;
    for (int k = 0; k < all; ++k) {
        const int i = (start + k) % all;
        const QTableWidgetItem *it = t->item(i / cols, i % cols);
        if (it && it->text().contains(text, Qt::CaseInsensitive)) { select(QRect(i % cols, i / cols, 1, 1)); return true; }
    }
    return false;
}

// ---------------------------------------------------------------- toolbar and menu

static const char *kFormats[][2] = { { "General", "" }, { "1,234", "#,##0" }, { "1,234.50", "#,##0.00" }, { "$1,234.50", "$#,##0.00" }, { "12%", "0%" }, { "12.5%", "0.0%" },
                                     { "2024-12-31", "yyyy-mm-dd" }, { "31 Dec 2024", "d mmm yyyy" }, { "14:30", "hh:mm" }, { "1.2E+03", "0.00E+00" }, { "Text", "@" } };

void SpreadsheetWidget::buildToolbar()
{
    m_toolbar = new QWidget(this);
    QHBoxLayout *l = new QHBoxLayout(m_toolbar);
    l->setContentsMargins(0, 0, 0, 4);
    l->setSpacing(2);
    auto add = [this, l](const char *key, const char *icon, const QString &tip, bool check, std::function<void(bool)> f) {
        QToolButton *b = new QToolButton(m_toolbar);
        b->setProperty("sgabIcon", QLatin1String(icon));
        b->setIconSize(QSize(16, 16));
        b->setFixedSize(28, 26);
        b->setAutoRaise(true);
        b->setCheckable(check);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, [f](bool on) { f(on); });
        l->addWidget(b);
        m_buttons.insert(QLatin1String(key), b);
        return b;
    };
    add("undo", "undo-2", tr("Undo (Ctrl+Z)"), false, [this](bool) { undo(); });
    add("redo", "redo-2", tr("Redo (Ctrl+Y)"), false, [this](bool) { redo(); });
    l->addSpacing(8);
    QToolButton *bold = add("bold", "type", tr("Bold (Ctrl+B)"), true, [this](bool on) { setStyle(Bold, on); });
    bold->setProperty("sgabIcon", QVariant());
    bold->setText(QStringLiteral("B"));
    QFont f = bold->font();
    f.setBold(true);
    bold->setFont(f);
    add("italic", "italic", tr("Italic (Ctrl+I)"), true, [this](bool on) { setStyle(Italic, on); });
    add("underline", "underline", tr("Underline (Ctrl+U)"), true, [this](bool on) { setStyle(Underline, on); });
    auto colors = [this, add](const char *key, const char *icon, const QString &tip, StyleKey style, const QStringList &list) {
        QToolButton *b = add(key, icon, tip, false, [](bool) {});
        QMenu *m = new QMenu(b);
        connect(m->addAction(style == Color ? tr("Automatic") : tr("No fill")), &QAction::triggered, this, [this, style]() { setStyle(style, QString()); });
        foreach (const QString &c, list) {
            QPixmap p(16, 16);
            p.fill(QColor(c.section('|', 0, 0)));
            connect(m->addAction(QIcon(p), c.section('|', 1)), &QAction::triggered, this, [this, style, c]() { setStyle(style, c.section('|', 0, 0)); });
        }
        connect(m->addAction(tr("More colours...")), &QAction::triggered, this, [this, style]() {
            const QColor c = QColorDialog::getColor(Qt::white, this);
            if (c.isValid()) setStyle(style, c.name().toUpper());
        });
        b->setMenu(m);
        b->setPopupMode(QToolButton::InstantPopup);
        b->setFixedWidth(36);
    };
    colors("color", "palette", tr("Text colour"), Color, QStringList() << "#C62828|" + tr("Red") << "#B26A00|" + tr("Orange") << "#1E7B34|" + tr("Green") << "#1455B0|" + tr("Blue") << "#6A2FB5|" + tr("Purple") << "#666666|" + tr("Grey"));
    colors("fill", "brush", tr("Fill colour"), Background, QStringList() << "#FFF2B3|" + tr("Yellow") << "#FAD9D5|" + tr("Red") << "#FCE4C4|" + tr("Orange") << "#D8F0DC|" + tr("Green") << "#D9E8FB|" + tr("Blue") << "#E8DDF7|" + tr("Purple") << "#E8E8E8|" + tr("Grey"));
    l->addSpacing(8);
    add("left", "text-align-start", tr("Align left"), true, [this](bool) { setStyle(Align, QStringLiteral("left")); });
    add("center", "text-align-center", tr("Centre"), true, [this](bool) { setStyle(Align, QStringLiteral("center")); });
    add("right", "text-align-end", tr("Align right"), true, [this](bool) { setStyle(Align, QStringLiteral("right")); });
    l->addSpacing(8);
    m_format = new QComboBox(m_toolbar);
    m_format->setToolTip(tr("Number format"));
    m_format->setFocusPolicy(Qt::ClickFocus);
    for (size_t i = 0; i < sizeof(kFormats) / sizeof(kFormats[0]); ++i) m_format->addItem(tr(kFormats[i][0]), QLatin1String(kFormats[i][1]));
    m_format->addItem(tr("Custom..."), QStringLiteral("custom"));
    connect(m_format, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this](int i) {
        QString p = m_format->itemData(i).toString();
        if (p == QLatin1String("custom")) {
            bool ok = false;
            const SheetTable *t = table(currentSheet());
            p = QInputDialog::getText(this, tr("Number format"), tr("Excel number format, e.g. #,##0.00 \"kg\" or dd.mm.yyyy:"), QLineEdit::Normal, t ? cellStyle(currentSheet(), t->currentRow(), t->currentColumn()).format : QString(), &ok);
            if (!ok) { syncBar(); return; }
        }
        setStyle(Format, p);
        if (table(currentSheet())) table(currentSheet())->setFocus();
    });
    l->addWidget(m_format);
    l->addSpacing(8);
    add("sum", "plus", tr("Sum (Alt+=)"), false, [this](bool) { autoSum(); })->setProperty("sgabIcon", QVariant());
    m_buttons.value(QStringLiteral("sum"))->setText(QString(QChar(0x03A3)));
    add("ascending", "list-sort-ascending", tr("Sort by this column, smallest first"), false, [this](bool) { sortRows(false); });
    add("descending", "list-sort-descending", tr("Sort by this column, largest first"), false, [this](bool) { sortRows(true); });
    add("merge", "table-2", tr("Merge or split cells"), false, [this](bool) { toggleMerge(); });
    l->addSpacing(8);
    add("save", "save", tr("Save as Excel or CSV"), false, [this](bool) {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save"), m_files.isEmpty() ? QStringLiteral("Workbook.xlsx") : m_files.first(), tr("Excel (*.xlsx);;CSV (*.csv)"));
        QString err;
        if (!path.isEmpty() && !save(path, &err)) QMessageBox::warning(this, tr("Save"), err);
    });
    l->addStretch(1);
    static_cast<QVBoxLayout *>(layout())->insertWidget(0, m_toolbar);
    foreach (const QString &k, m_buttons.keys()) if (k != QLatin1String("save")) m_buttons.value(k)->setEnabled(m_editable);
    m_format->setEnabled(m_editable);
    IconSet::tint(m_toolbar, m_name->palette().color(QPalette::Text));
}

void SpreadsheetWidget::contextMenu(const QPoint &pos)
{
    SheetTable *t = table(currentSheet());
    if (!t || m_edit) return;
    QMenu m(this);
    const QRect r = selection();
    auto add = [&](QMenu *to, const QString &text, const QString &key, std::function<void()> f, bool on = true) {
        QAction *a = to->addAction(key.isEmpty() ? text : text + '\t' + key);
        a->setEnabled(on);
        connect(a, &QAction::triggered, this, [f]() { f(); });
    };
    const bool e = m_editable && r.isValid();
    add(&m, tr("Cut"), QStringLiteral("Ctrl+X"), [this]() { copy(true); }, e);
    add(&m, tr("Copy"), QStringLiteral("Ctrl+C"), [this]() { copy(); }, r.isValid());
    add(&m, tr("Paste"), QStringLiteral("Ctrl+V"), [this]() { paste(); }, e);
    add(&m, tr("Clear"), QStringLiteral("Del"), [this]() { clearCells(); }, e);
    if (m_editable) {
        m.addSeparator();
        add(&m, r.height() > 1 ? tr("Insert %1 rows above").arg(r.height()) : tr("Insert row above"), QString(), [this]() { insertCells(true); }, e);
        add(&m, r.width() > 1 ? tr("Insert %1 columns left").arg(r.width()) : tr("Insert column left"), QString(), [this]() { insertCells(false); }, e);
        add(&m, r.height() > 1 ? tr("Delete %1 rows").arg(r.height()) : tr("Delete row"), QString(), [this]() { removeCells(true); }, e);
        add(&m, r.width() > 1 ? tr("Delete %1 columns").arg(r.width()) : tr("Delete column"), QString(), [this]() { removeCells(false); }, e);
        m.addSeparator();
        QMenu *f = m.addMenu(tr("Number format"));
        for (size_t i = 0; i < sizeof(kFormats) / sizeof(kFormats[0]); ++i) {
            const QString p = QLatin1String(kFormats[i][1]);
            add(f, tr(kFormats[i][0]), QString(), [this, p]() { setStyle(Format, p); }, e);
        }
        add(&m, tr("Remove all formats"), QString(), [this]() { setStyle(AllStyles, QVariant()); }, e);
        add(&m, tr("Merge or split cells"), QString(), [this]() { toggleMerge(); }, e);
        m.addSeparator();
        add(&m, tr("Sum"), QStringLiteral("Alt+="), [this]() { autoSum(); }, e);
        add(&m, tr("Sort smallest first"), QString(), [this]() { sortRows(false); }, e);
        add(&m, tr("Sort largest first"), QString(), [this]() { sortRows(true); }, e);
        m.addSeparator();
        add(&m, tr("Undo"), QStringLiteral("Ctrl+Z"), [this]() { undo(); }, canUndo());
        add(&m, tr("Redo"), QStringLiteral("Ctrl+Y"), [this]() { redo(); }, canRedo());
    }
    m.exec(pos);
}

void SpreadsheetWidget::setEditable(bool e)
{
    if (m_editable == e) return;
    m_editable = e;
    for (int i = 0; i < m_tabs->count(); ++i) {
        SheetTable *t = table(i);
        t->setEditTriggers(e ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed
                             : QAbstractItemView::NoEditTriggers);
        if (e) growTable(t, qMax(t->rowCount() + 20, 40), qMax(t->columnCount() + 3, 12));
    }
    foreach (const QString &k, m_buttons.keys()) if (k != QLatin1String("save")) m_buttons.value(k)->setEnabled(e);
    if (m_format) m_format->setEnabled(e);
    syncBar();
}

void SpreadsheetWidget::setShowTabs(bool s) { m_tabs->tabBar()->setVisible(s); }

void SpreadsheetWidget::setShowFormulaBar(bool s) { m_showBar = s; updateParts(); }

void SpreadsheetWidget::setShowToolbar(bool s)
{
    m_showToolbar = s;
    if (s && !m_toolbar) buildToolbar();
    updateParts();
    syncBar();
}

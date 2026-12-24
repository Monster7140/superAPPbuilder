#include "griddialogs.h"
#include "compat.h"
#include "datagrid.h"
#include "numberformat.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QTableWidget>
#include <QVBoxLayout>

// ---------------------------------------------------------------- header filter

GridFilterPopup::GridFilterPopup(DataGridView *grid, const QString &column, QWidget *parent)
    : QFrame(parent, Qt::Popup), m_grid(grid), m_column(column)
{
    setFrameShape(QFrame::StyledPanel);
    setMinimumWidth(270);
    const int l = grid->columnIndex(column);
    const GridFilter now = grid->columnFilter(column);
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(6);
    QLabel *title = new QLabel(tr("Filter %1").arg(grid->columnTitle(l)), this);
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    v->addWidget(title);

    m_op = new QComboBox(this);
    typedef QPair<QString, QString> Op;
    foreach (const Op &o, GridCondition::operators(grid->isNumericColumn(l))) m_op->addItem(o.second, o.first);
    m_op->setCurrentIndex(qMax(0, m_op->findData(now.condition.op)));
    v->addWidget(m_op);
    QHBoxLayout *ab = new QHBoxLayout;
    m_a = new QLineEdit(now.condition.a, this);
    m_b = new QLineEdit(now.condition.b, this);
    m_a->setPlaceholderText(grid->isDateColumn(l) ? tr("2024-12-31 or today-30") : tr("Value"));
    m_b->setPlaceholderText(tr("and"));
    ab->addWidget(m_a);
    ab->addWidget(m_b);
    v->addLayout(ab);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search the values..."));
    m_search->setClearButtonEnabled(true);
    v->addWidget(m_search);
    m_all = new QCheckBox(tr("(Select all)"), this);
    m_all->setTristate(true);
    v->addWidget(m_all);
    m_values = new QListWidget(this);
    m_values->setMinimumHeight(170);
    int blanks = 0;
    const int limit = 1000;
    const QList<QPair<QString, int> > values = grid->distinctValues(column, &blanks, limit);
    const QString format = grid->column(l).format;
    typedef QPair<QString, int> Value;
    foreach (const Value &x, values) {
        double d = 0;
        const QString text = format.isEmpty() ? x.first : grid->isNumericColumn(l) && NumberFormat::parseNumber(x.first, &d) ? NumberFormat::format(d, format) : NumberFormat::format(x.first, format);
        QListWidgetItem *i = new QListWidgetItem(QStringLiteral("%1   (%2)").arg(text).arg(x.second), m_values);
        i->setData(Qt::UserRole, x.first);
        i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        i->setCheckState(!now.useValues || now.values.contains(x.first) ? Qt::Checked : Qt::Unchecked);
    }
    if (blanks > 0 || now.blanks) {
        QListWidgetItem *i = new QListWidgetItem(tr("(Blanks)   (%1)").arg(blanks), m_values);
        i->setData(Qt::UserRole + 1, true);
        i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        i->setCheckState(!now.useValues || now.blanks ? Qt::Checked : Qt::Unchecked);
    }
    v->addWidget(m_values, 1);
    if (values.size() > limit) {
        // too many to tick: the condition above works on all of them
        m_values->hide();
        m_all->hide();
        m_search->hide();
        QLabel *many = new QLabel(tr("More than %1 different values. Use a condition.").arg(limit), this);
        many->setWordWrap(true);
        v->addWidget(many);
        m_values->clear();
    }
    QHBoxLayout *b = new QHBoxLayout;
    QPushButton *clear = new QPushButton(tr("Clear"), this), *ok = new QPushButton(tr("Apply"), this);
    clear->setEnabled(now.active());
    ok->setDefault(true);
    b->addWidget(clear);
    b->addStretch(1);
    b->addWidget(ok);
    v->addLayout(b);

    auto syncAll = [this]() {
        int on = 0, n = 0;
        for (int i = 0; i < m_values->count(); ++i) if (!m_values->item(i)->isHidden()) { ++n; on += m_values->item(i)->checkState() == Qt::Checked; }
        m_all->blockSignals(true);
        m_all->setCheckState(on == 0 ? Qt::Unchecked : on == n ? Qt::Checked : Qt::PartiallyChecked);
        m_all->blockSignals(false);
    };
    syncAll();
    connect(m_values, &QListWidget::itemChanged, this, syncAll);
    connect(m_all, &QCheckBox::clicked, this, [this](bool) {
        const Qt::CheckState to = m_all->checkState() == Qt::Unchecked ? Qt::Unchecked : Qt::Checked;
        m_values->blockSignals(true);
        for (int i = 0; i < m_values->count(); ++i) if (!m_values->item(i)->isHidden()) m_values->item(i)->setCheckState(to);
        m_values->blockSignals(false);
        m_values->viewport()->update();
        m_all->blockSignals(true);
        m_all->setCheckState(to);
        m_all->blockSignals(false);
    });
    connect(m_search, &QLineEdit::textChanged, this, [this, syncAll](const QString &t) { searchValues(t); syncAll(); });
    connect(m_op, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this, [this](int) { updateOperands(); });
    connect(ok, &QPushButton::clicked, this, &GridFilterPopup::applyFilter);
    foreach (QLineEdit *e, QList<QLineEdit *>() << m_a << m_b << m_search) connect(e, &QLineEdit::returnPressed, this, &GridFilterPopup::applyFilter);
    connect(clear, &QPushButton::clicked, this, [this]() { DataGridView *g = m_grid; const QString c = m_column; close(); g->setColumnFilter(c, GridFilter()); });
    updateOperands();
    (m_search->isHidden() ? m_a : m_search)->setFocus();
}

void GridFilterPopup::updateOperands()
{
    const int n = GridCondition::operands(m_op->currentData().toString());
    m_a->setVisible(n >= 1);
    m_b->setVisible(n >= 2);
}

void GridFilterPopup::searchValues(const QString &text)
{
    for (int i = 0; i < m_values->count(); ++i) m_values->item(i)->setHidden(!m_values->item(i)->text().contains(text.trimmed(), Qt::CaseInsensitive));
}

GridFilter GridFilterPopup::filter() const
{
    GridFilter f;
    f.condition.op = m_op->currentData().toString();
    const int n = GridCondition::operands(f.condition.op);
    if (n >= 1) f.condition.a = m_a->text().trimmed();
    if (n >= 2) f.condition.b = m_b->text().trimmed();
    if (n >= 1 && f.condition.a.isEmpty()) f.condition = GridCondition();
    const bool searching = !m_search->text().trimmed().isEmpty();
    for (int i = 0; i < m_values->count(); ++i) {
        const QListWidgetItem *it = m_values->item(i);
        // like Excel: with a search text only the values found count
        if (it->checkState() != Qt::Checked || (searching && it->isHidden())) { f.useValues = true; continue; }
        if (it->data(Qt::UserRole + 1).toBool()) f.blanks = true;
        else f.values << it->data(Qt::UserRole).toString();
    }
    if (!f.useValues) { f.values.clear(); f.blanks = false; }
    return f;
}

void GridFilterPopup::applyFilter()
{
    const GridFilter f = filter();
    DataGridView *g = m_grid;
    const QString c = m_column;
    close();
    g->setColumnFilter(c, f);
}

// ---------------------------------------------------------------- find and replace

GridFindDialog::GridFindDialog(DataGridView *grid, bool replace) : QDialog(grid), m_grid(grid)
{
    setWindowTitle(tr("Find and replace"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setAttribute(Qt::WA_DeleteOnClose);
    QVBoxLayout *v = new QVBoxLayout(this);
    v->addWidget(new QLabel(tr("Find"), this));
    m_find = new QLineEdit(this);
    v->addWidget(m_find);
    m_replaceLabel = new QLabel(tr("Replace with"), this);
    m_replace = new QLineEdit(this);
    v->addWidget(m_replaceLabel);
    v->addWidget(m_replace);
    m_case = new QCheckBox(tr("Match case"), this);
    m_whole = new QCheckBox(tr("Whole cell only"), this);
    QHBoxLayout *o = new QHBoxLayout;
    o->addWidget(m_case);
    o->addWidget(m_whole);
    o->addStretch(1);
    v->addLayout(o);
    m_status = new QLabel(this);
    v->addWidget(m_status);
    QHBoxLayout *b = new QHBoxLayout;
    QPushButton *prev = new QPushButton(tr("Previous"), this), *nextB = new QPushButton(tr("Next"), this), *all = new QPushButton(tr("Replace all"), this);
    nextB->setDefault(true);
    b->addWidget(all);
    b->addStretch(1);
    b->addWidget(prev);
    b->addWidget(nextB);
    v->addLayout(b);
    m_replaceParts << m_replaceLabel << m_replace << all;
    connect(nextB, &QPushButton::clicked, this, [this]() { next(true); });
    connect(prev, &QPushButton::clicked, this, [this]() { next(false); });
    connect(all, &QPushButton::clicked, this, [this]() {
        const int n = m_grid->replaceAll(m_find->text(), m_replace->text(), m_whole->isChecked(), m_case->isChecked());
        m_status->setText(n == 1 ? tr("1 cell changed") : tr("%1 cells changed").arg(n));
    });
    setReplaceVisible(replace);
    m_find->setFocus();
}

void GridFindDialog::setReplaceVisible(bool on)
{
    foreach (QWidget *w, m_replaceParts) w->setVisible(on);
    adjustSize();
}

void GridFindDialog::next(bool forward)
{
    m_status->setText(m_grid->find(m_find->text(), forward, m_whole->isChecked(), m_case->isChecked()) ? QString() : tr("Nothing found"));
}

// ---------------------------------------------------------------- column settings

namespace {
enum { ColName, ColShow, ColTitle, ColType, ColFormat, ColTotal, ColAlign, ColWidth, ColFormula, ColList, ColMin, ColMax, ColRequired, ColUnique, ColReadOnly, ColCount };
}

GridColumnsDialog::GridColumnsDialog(const QStringList &names, const QStringList &types, const QString &columnSettings, const QString &conditionalFormats, QWidget *parent)
    : QDialog(parent), m_names(names)
{
    setWindowTitle(tr("Columns, formats and rules"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    resize(1120, 640);
    QVBoxLayout *v = new QVBoxLayout(this);
    QLabel *intro = new QLabel(tr("One line per column. The order here is the order in the table. A calculated column takes a formula such as [Quantity] * [Unit_Price]; its result is saved in the table."), this);
    intro->setWordWrap(true);
    v->addWidget(intro);
    m_table = new QTableWidget(0, ColCount, this);
    m_table->setHorizontalHeaderLabels(QStringList() << tr("Column") << tr("Show") << tr("Title") << tr("Type") << tr("Format") << tr("Total") << tr("Align") << tr("Width")
                                                     << tr("Formula") << tr("Drop-down list") << tr("Min") << tr("Max") << tr("Required") << tr("Unique") << tr("Read-only"));
    static const char *tips[] = {"", "", "Heading shown instead of the column name", "How the cells look", "Excel number format, e.g. #,##0.00 or dd mmm yyyy", "Shown in the totals row", "", "Pixels, 0 = automatic",
                                 "e.g. [Quantity] * [Unit_Price], IF([Amount] > 100, \"Big\", \"Small\")", "Open, Paid, Late  or  Table.Column to take the choices from the database",
                                 "Smallest value allowed (number, date or today)", "Largest value allowed", "", "", ""};
    for (int c = 0; c < ColCount; ++c) if (*tips[c]) m_table->horizontalHeaderItem(c)->setToolTip(tr(tips[c]));
    m_table->verticalHeader()->setDefaultSectionSize(32);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    v->addWidget(m_table, 3);

    QStringList used;
    foreach (const GridColumn &c, GridColumn::parse(columnSettings)) {
        int k = -1;
        for (int i = 0; i < names.size(); ++i) if (names.at(i).compare(c.name, Qt::CaseInsensitive) == 0) k = i;
        addRow(c, types.value(k), k >= 0);
        used << c.name.toLower();
    }
    for (int i = 0; i < names.size(); ++i) {
        if (used.contains(names.at(i).toLower())) continue;
        GridColumn c;
        c.name = names.at(i);
        addRow(c, types.value(i), true);
    }
    const int widths[] = {120, 50, 120, 96, 130, 90, 80, 64, 190, 150, 60, 60, 66, 60, 74};
    for (int c = 0; c < ColCount; ++c) m_table->setColumnWidth(c, widths[c]);

    QHBoxLayout *b = new QHBoxLayout;
    QPushButton *up = new QPushButton(tr("Move up"), this), *down = new QPushButton(tr("Move down"), this), *calc = new QPushButton(tr("Add calculated column"), this);
    b->addWidget(up);
    b->addWidget(down);
    b->addWidget(calc);
    b->addStretch(1);
    v->addLayout(b);
    connect(up, &QPushButton::clicked, this, [this]() { moveRow(-1); });
    connect(down, &QPushButton::clicked, this, [this]() { moveRow(1); });
    connect(calc, &QPushButton::clicked, this, [this]() {
        GridColumn c;
        c.name = QStringLiteral("Calculated%1").arg(m_table->rowCount() + 1);
        addRow(c, QStringLiteral("REAL"), false);
        m_table->setCurrentCell(m_table->rowCount() - 1, ColName);
        m_table->editItem(m_table->item(m_table->rowCount() - 1, ColName));
    });

    QLabel *rl = new QLabel(tr("Conditional formatting, one rule per line:   Amount > 1000 : green bold      Amount : bar blue      Amount : scale red yellow green      Status = Late : red row      =[Amount] < [Target] : text=#C8372D"), this);
    rl->setWordWrap(true);
    v->addWidget(rl);
    m_rules = new QPlainTextEdit(conditionalFormats, this);
    v->addWidget(m_rules, 1);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    connect(m_rules, &QPlainTextEdit::textChanged, this, [this]() { checkRules(); });
    checkRules();
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
}

void GridColumnsDialog::addRow(const GridColumn &c, const QString &type, bool fixedName)
{
    const int r = m_table->rowCount();
    m_table->insertRow(r);
    auto text = [this, r](int col, const QString &t) { QTableWidgetItem *i = new QTableWidgetItem(t); m_table->setItem(r, col, i); return i; };
    auto check = [&](int col, bool on) { QTableWidgetItem *i = text(col, QString()); i->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable); i->setCheckState(on ? Qt::Checked : Qt::Unchecked); };
    auto combo = [this, r](int col, const QStringList &items, const QString &now, bool editable) {
        QComboBox *b = new QComboBox(m_table);
        b->setEditable(editable);
        b->setFrame(false);
        b->addItems(items);
        if (b->findText(now) < 0) b->addItem(now);
        b->setCurrentIndex(b->findText(now));
        m_table->setCellWidget(r, col, b);
    };
    QTableWidgetItem *n = text(ColName, c.name);
    if (fixedName) n->setFlags(n->flags() & ~Qt::ItemIsEditable);
    n->setToolTip(type);
    n->setData(Qt::UserRole, c.toText());   // settings without an editor here stay
    n->setData(Qt::UserRole + 1, type);
    check(ColShow, !c.hidden);
    text(ColTitle, c.title);
    combo(ColType, QStringList() << "" << "text" << "number" << "date" << "checkbox" << "progress" << "stars" << "badge" << "link", c.type, false);
    combo(ColFormat, type.startsWith(QLatin1String("DATE")) ? QStringList() << "" << "yyyy-mm-dd" << "dd mmm yyyy" << "mm/dd/yyyy" << "dd.mm.yyyy" << "mmm yyyy"
                                                            : QStringList() << "" << "#,##0" << "#,##0.00" << "$#,##0.00" << "$#,##0.00;[Red]-$#,##0.00" << "0%" << "0.0%", c.format, true);
    combo(ColTotal, QStringList() << "" << "sum" << "avg" << "count" << "min" << "max" << "distinct", c.total, false);
    combo(ColAlign, QStringList() << "" << "left" << "center" << "right", c.align, false);
    text(ColWidth, c.width > 0 ? QString::number(c.width) : QString());
    text(ColFormula, c.formula);
    text(ColList, c.list.isEmpty() ? c.listFrom : c.list);
    text(ColMin, c.minimum);
    text(ColMax, c.maximum);
    check(ColRequired, c.required);
    check(ColUnique, c.unique);
    check(ColReadOnly, c.readOnly);
}

void GridColumnsDialog::moveRow(int by)
{
    const int r = m_table->currentRow(), to = r + by;
    if (r < 0 || to < 0 || to >= m_table->rowCount()) return;
    // rebuild from the texts: cell widgets cannot be moved between rows
    const QList<GridColumn> cols = GridColumn::parse(columnSettings());
    if (cols.size() != m_table->rowCount()) return;
    QStringList types;
    QList<bool> fixed;
    for (int i = 0; i < m_table->rowCount(); ++i) { types << m_table->item(i, ColName)->data(Qt::UserRole + 1).toString(); fixed << !(m_table->item(i, ColName)->flags() & Qt::ItemIsEditable); }
    QList<GridColumn> c = cols;
    c.move(r, to);
    types.move(r, to);
    fixed.move(r, to);
    m_table->setRowCount(0);
    for (int i = 0; i < c.size(); ++i) addRow(c.at(i), types.at(i), fixed.at(i));
    m_table->setCurrentCell(to, ColTitle);
}

QString GridColumnsDialog::columnSettings() const
{
    QList<GridColumn> out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        GridColumn c = GridColumn::fromText(m_table->item(r, ColName)->data(Qt::UserRole).toString());
        auto text = [this, r](int col) { return m_table->item(r, col) ? m_table->item(r, col)->text().trimmed() : QString(); };
        auto combo = [this, r](int col) { return static_cast<QComboBox *>(m_table->cellWidget(r, col))->currentText().trimmed(); };
        auto on = [this, r](int col) { return m_table->item(r, col)->checkState() == Qt::Checked; };
        c.name = text(ColName);
        if (c.name.isEmpty()) continue;
        c.hidden = !on(ColShow);
        c.title = text(ColTitle);
        c.type = combo(ColType);
        c.format = combo(ColFormat);
        c.total = combo(ColTotal);
        c.align = combo(ColAlign);
        c.width = qMax(0, text(ColWidth).toInt());
        c.set(QStringLiteral("formula"), text(ColFormula));
        const QString list = text(ColList);
        const bool from = !list.contains(',') && QRegExp(QStringLiteral("\\w+\\.\\w+")).exactMatch(list);
        c.list = from ? QString() : list;
        c.listFrom = from ? list : QString();
        c.minimum = text(ColMin);
        c.maximum = text(ColMax);
        c.required = on(ColRequired);
        c.unique = on(ColUnique);
        c.readOnly = on(ColReadOnly);
        out << c;
    }
    return GridColumn::join(out);
}

QString GridColumnsDialog::conditionalFormats() const { return m_rules->toPlainText().trimmed(); }

void GridColumnsDialog::checkRules()
{
    QStringList bad;
    foreach (const GridRule &r, GridRule::parseAll(m_rules->toPlainText(), m_names)) if (!r.error.isEmpty()) bad << r.text + QStringLiteral(":  ") + r.error;
    m_note->setText(bad.join('\n'));
}

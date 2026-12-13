#include "sheetbuilderdialog.h"
#include "database.h"
#include "importer.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

static QPushButton *btn(const QString &text, QWidget *parent, const QString &tip = QString())
{
    QPushButton *b = new QPushButton(text, parent);
    b->setToolTip(tip);
    b->setAutoDefault(false);
    return b;
}

SheetBuilderDialog::SheetBuilderDialog(Database *db, QWidget *parent, const QString &editName) : QDialog(parent), m_db(db)
{
    setWindowTitle(tr("Design a custom sheet"));
    resize(1180, 760);
    QVBoxLayout *v = new QVBoxLayout(this);

    QHBoxLayout *top = new QHBoxLayout;
    m_existing = new QComboBox(this);
    m_existing->setMinimumWidth(200);
    QPushButton *del = btn(tr("Delete sheet"), this, tr("Delete the selected custom sheet and its table"));
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(tr("Name of the new sheet (table), e.g. RegionSummary"));
    top->addWidget(new QLabel(tr("<b>Custom sheet</b>"), this));
    top->addWidget(m_existing);
    top->addWidget(del);
    top->addSpacing(16);
    top->addWidget(new QLabel(tr("Name"), this));
    top->addWidget(m_name, 1);
    v->addLayout(top);

    QSplitter *split = new QSplitter(Qt::Horizontal, this);
    // ---- left: sources
    QWidget *left = new QWidget(split);
    QVBoxLayout *lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    QFormLayout *ff = new QFormLayout;
    m_from = new QComboBox(left);
    m_from->setToolTip(tr("Main table: every imported Excel sheet (from any file) is a table"));
    ff->addRow(tr("Main table"), m_from);
    lv->addLayout(ff);
    QGroupBox *jg = new QGroupBox(tr("Combine with other tables (join)"), left);
    QVBoxLayout *jv = new QVBoxLayout(jg);
    m_joins = new QTableWidget(0, 3, jg);
    m_joins->setHorizontalHeaderLabels(QStringList() << tr("Table") << tr("Match (main column = its column)") << tr("Keep"));
    m_joins->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_joins->verticalHeader()->hide();
    m_joins->setMaximumHeight(120);
    QHBoxLayout *jb = new QHBoxLayout;
    QPushButton *addJ = btn(tr("+ Join"), jg), *remJ = btn(tr("Remove"), jg);
    jb->addWidget(addJ);
    jb->addWidget(remJ);
    jb->addStretch(1);
    jv->addWidget(m_joins);
    jv->addLayout(jb);
    lv->addWidget(jg);
    m_tree = new QTreeWidget(left);
    m_tree->setHeaderLabels(QStringList() << tr("Available columns (double-click to add)") << tr("Source"));
    m_tree->setColumnWidth(0, 200);
    lv->addWidget(m_tree, 1);
    QPushButton *addCol = btn(tr("Add selected columns  >>"), left);
    lv->addWidget(addCol);
    split->addWidget(left);

    // ---- right: columns, filter, preview
    QWidget *right = new QWidget(split);
    QVBoxLayout *rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    QLabel *help = new QLabel(tr("Columns of the new sheet, in order. A column is [Column], [Table.Column] or an Excel-style formula such as "
                                 "<code>=ROUND([Amount]*1.1, 2)</code>, <code>=IF([Qty]&gt;10, \"Big\", \"Small\")</code>, <code>=[First] &amp; \" \" &amp; [Last]</code>, "
                                 "<code>=YEAR([Date])</code>. Totals <code>=SUM([Amount])</code>, <code>=AVERAGE()</code>, <code>=COUNT()</code>, <code>=MIN()</code>, <code>=MAX()</code> "
                                 "group the sheet by the other columns."), right);
    help->setWordWrap(true);
    rv->addWidget(help);
    m_columns = new QTableWidget(0, 2, right);
    m_columns->setHorizontalHeaderLabels(QStringList() << tr("Title") << tr("Column or formula"));
    m_columns->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_columns->setColumnWidth(0, 160);
    m_columns->verticalHeader()->setDefaultSectionSize(24);
    rv->addWidget(m_columns, 2);
    QHBoxLayout *cb = new QHBoxLayout;
    QPushButton *addF = btn(tr("+ Formula column"), right), *remC = btn(tr("Remove"), right), *up = btn(tr("Up"), right), *down = btn(tr("Down"), right);
    cb->addWidget(addF);
    cb->addWidget(remC);
    cb->addWidget(up);
    cb->addWidget(down);
    cb->addStretch(1);
    rv->addLayout(cb);
    QFormLayout *opt = new QFormLayout;
    m_filter = new QLineEdit(right);
    m_filter->setPlaceholderText(tr("e.g. [Region] = \"North\" AND [Amount] > 100   (a total such as SUM([Amount]) > 1000 filters groups)"));
    m_sort = new QLineEdit(right);
    m_sort->setPlaceholderText(tr("e.g. Revenue desc, Region"));
    QHBoxLayout *lim = new QHBoxLayout;
    m_limit = new QSpinBox(right);
    m_limit->setRange(0, 100000000);
    m_limit->setSpecialValueText(tr("all rows"));
    m_distinct = new QCheckBox(tr("Remove duplicate rows"), right);
    lim->addWidget(m_limit);
    lim->addWidget(m_distinct);
    lim->addStretch(1);
    opt->addRow(tr("Filter rows"), m_filter);
    opt->addRow(tr("Sort by"), m_sort);
    opt->addRow(tr("Limit"), lim);
    rv->addLayout(opt);
    m_preview = new QTableWidget(right);
    m_preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_preview->setAlternatingRowColors(true);
    m_preview->verticalHeader()->setDefaultSectionSize(22);
    rv->addWidget(m_preview, 3);
    m_sql = new QPlainTextEdit(right);
    m_sql->setReadOnly(true);
    m_sql->setMaximumHeight(56);
    m_sql->setToolTip(tr("The SQL this sheet runs (for reference)"));
    rv->addWidget(m_sql);
    m_status = new QLabel(right);
    m_status->setWordWrap(true);
    rv->addWidget(m_status);
    split->addWidget(right);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 5);
    v->addWidget(split, 1);

    QDialogButtonBox *bb = new QDialogButtonBox(this);
    QPushButton *pv = bb->addButton(tr("Preview"), QDialogButtonBox::ActionRole);
    QPushButton *sv = bb->addButton(tr("Save as table"), QDialogButtonBox::ActionRole);
    QPushButton *ex = bb->addButton(tr("Export to Excel..."), QDialogButtonBox::ActionRole);
    bb->addButton(QDialogButtonBox::Close);
    sv->setToolTip(tr("Creates (or rebuilds) the table. Widgets and code can use it like any other table; it is rebuilt automatically when the source data changes."));
    v->addWidget(bb);

    connect(bb, SIGNAL(rejected()), this, SLOT(reject()));
    connect(pv, SIGNAL(clicked()), this, SLOT(preview()));
    connect(sv, SIGNAL(clicked()), this, SLOT(save()));
    connect(ex, SIGNAL(clicked()), this, SLOT(exportExcel()));
    connect(del, SIGNAL(clicked()), this, SLOT(deleteExisting()));
    connect(addJ, SIGNAL(clicked()), this, SLOT(addJoin()));
    connect(remJ, SIGNAL(clicked()), this, SLOT(removeJoin()));
    connect(addCol, SIGNAL(clicked()), this, SLOT(addColumnFromTree()));
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this]() { addColumnFromTree(); });
    connect(addF, SIGNAL(clicked()), this, SLOT(addFormula()));
    connect(remC, SIGNAL(clicked()), this, SLOT(removeColumn()));
    connect(up, &QPushButton::clicked, this, [this]() { moveColumn(-1); });
    connect(down, &QPushButton::clicked, this, [this]() { moveColumn(1); });
    connect(m_from, SIGNAL(currentIndexChanged(int)), this, SLOT(sourcesChanged()));
    connect(m_existing, SIGNAL(activated(int)), this, SLOT(loadExisting(int)));

    // fill
    m_loading = true;
    m_from->addItems(tableList());
    m_existing->addItem(tr("(new sheet)"));
    foreach (const SheetDefinition &d, SheetBuilder::definitions(*m_db)) m_existing->addItem(d.name);
    m_loading = false;
    fillTree();
    if (!editName.isEmpty()) {
        int i = m_existing->findText(editName, Qt::MatchFixedString);
        if (i > 0) { m_existing->setCurrentIndex(i); loadExisting(i); }
    }
}

QStringList SheetBuilderDialog::tableList() const
{
    return m_db ? m_db->tables() : QStringList();
}

void SheetBuilderDialog::fillTree()
{
    m_tree->clear();
    QStringList used;
    used << m_from->currentText();
    for (int r = 0; r < m_joins->rowCount(); ++r)
        if (QComboBox *c = qobject_cast<QComboBox *>(m_joins->cellWidget(r, 0))) used << c->currentText();
    QMap<QString, QString> src;
    foreach (const QVariant &v, m_db->sources()) {
        QVariantMap m = v.toMap();
        src.insert(m.value("table").toString().toLower(), QFileInfo(m.value("file").toString()).fileName() + QStringLiteral(" / ") + m.value("sheet").toString());
    }
    foreach (const QString &t, used) {
        if (t.isEmpty()) continue;
        QTreeWidgetItem *ti = new QTreeWidgetItem(m_tree, QStringList() << t << src.value(t.toLower(), tr("table")));
        QFont f = ti->font(0);
        f.setBold(true);
        ti->setFont(0, f);
        foreach (const QString &c, m_db->columnNames(t)) {
            QTreeWidgetItem *ci = new QTreeWidgetItem(ti, QStringList() << c);
            ci->setData(0, Qt::UserRole, QStringLiteral("[%1.%2]").arg(t, c));
        }
        ti->setExpanded(true);
    }
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
}

void SheetBuilderDialog::sourcesChanged()
{
    if (m_loading) return;
    fillTree();
}

void SheetBuilderDialog::addJoin()
{
    int r = m_joins->rowCount();
    m_joins->insertRow(r);
    QComboBox *t = new QComboBox(m_joins);
    t->addItems(tableList());
    QComboBox *k = new QComboBox(m_joins);
    k->addItem(tr("all main rows"), "left");
    k->addItem(tr("only matches"), "inner");
    m_joins->setCellWidget(r, 0, t);
    m_joins->setCellWidget(r, 2, k);
    // guess the match: a column name that both tables share
    QString guess;
    QStringList a = m_db->columnNames(m_from->currentText());
    foreach (const QString &c, m_db->columnNames(t->currentText())) if (!c.startsWith('_') && a.contains(c, Qt::CaseInsensitive)) { guess = c + " = " + c; break; }
    m_joins->setItem(r, 1, new QTableWidgetItem(guess));
    connect(t, &QComboBox::currentTextChanged, this, [this, t]() {
        for (int i = 0; i < m_joins->rowCount(); ++i)
            if (m_joins->cellWidget(i, 0) == t) {
                QString g;
                QStringList a = m_db->columnNames(m_from->currentText());
                foreach (const QString &c, m_db->columnNames(t->currentText())) if (!c.startsWith('_') && a.contains(c, Qt::CaseInsensitive)) { g = c + " = " + c; break; }
                if (m_joins->item(i, 1)) m_joins->item(i, 1)->setText(g);
            }
        fillTree();
    });
    fillTree();
}

void SheetBuilderDialog::removeJoin()
{
    int r = m_joins->currentRow();
    if (r < 0) r = m_joins->rowCount() - 1;
    if (r >= 0) m_joins->removeRow(r);
    fillTree();
}

void SheetBuilderDialog::addColumnRow(const QString &title, const QString &expr)
{
    int r = m_columns->rowCount();
    m_columns->insertRow(r);
    m_columns->setItem(r, 0, new QTableWidgetItem(title));
    m_columns->setItem(r, 1, new QTableWidgetItem(expr));
}

void SheetBuilderDialog::addColumnFromTree()
{
    QList<QTreeWidgetItem *> sel = m_tree->selectedItems();
    foreach (QTreeWidgetItem *it, sel) {
        if (it->parent()) addColumnRow(it->text(0), it->data(0, Qt::UserRole).toString());
        else for (int i = 0; i < it->childCount(); ++i)
            if (!it->child(i)->text(0).startsWith('_')) addColumnRow(it->child(i)->text(0), it->child(i)->data(0, Qt::UserRole).toString());
    }
}

void SheetBuilderDialog::addFormula()
{
    addColumnRow(tr("Column%1").arg(m_columns->rowCount() + 1), QStringLiteral("="));
    m_columns->setCurrentCell(m_columns->rowCount() - 1, 1);
    m_columns->editItem(m_columns->item(m_columns->rowCount() - 1, 1));
}

void SheetBuilderDialog::removeColumn()
{
    QList<int> rows;
    foreach (QTableWidgetItem *it, m_columns->selectedItems()) if (!rows.contains(it->row())) rows << it->row();
    std::sort(rows.begin(), rows.end());
    for (int i = rows.size() - 1; i >= 0; --i) m_columns->removeRow(rows.at(i));
}

void SheetBuilderDialog::moveColumn(int delta)
{
    int r = m_columns->currentRow();
    int to = r + delta;
    if (r < 0 || to < 0 || to >= m_columns->rowCount()) return;
    for (int c = 0; c < 2; ++c) {
        QTableWidgetItem *a = m_columns->takeItem(r, c), *b = m_columns->takeItem(to, c);
        m_columns->setItem(r, c, b);
        m_columns->setItem(to, c, a);
    }
    m_columns->setCurrentCell(to, m_columns->currentColumn());
}

SheetDefinition SheetBuilderDialog::definition() const
{
    SheetDefinition d;
    d.name = m_name->text().trimmed();
    d.from = m_from->currentText();
    for (int r = 0; r < m_joins->rowCount(); ++r) {
        SheetJoin j;
        if (QComboBox *c = qobject_cast<QComboBox *>(m_joins->cellWidget(r, 0))) j.table = c->currentText();
        if (QComboBox *c = qobject_cast<QComboBox *>(m_joins->cellWidget(r, 2))) j.type = c->currentData().toString();
        j.on = m_joins->item(r, 1) ? m_joins->item(r, 1)->text() : QString();
        d.joins << j;
    }
    for (int r = 0; r < m_columns->rowCount(); ++r) {
        SheetColumn c;
        c.title = m_columns->item(r, 0) ? m_columns->item(r, 0)->text().trimmed() : QString();
        c.expr = m_columns->item(r, 1) ? m_columns->item(r, 1)->text().trimmed() : QString();
        if (!c.expr.isEmpty() && c.expr != QLatin1String("=")) d.columns << c;
    }
    d.filter = m_filter->text();
    d.sort = m_sort->text();
    d.limit = m_limit->value();
    d.distinct = m_distinct->isChecked();
    return d;
}

void SheetBuilderDialog::setDefinition(const SheetDefinition &d)
{
    m_loading = true;
    m_name->setText(d.name);
    int i = m_from->findText(d.from, Qt::MatchFixedString);
    if (i >= 0) m_from->setCurrentIndex(i);
    m_joins->setRowCount(0);
    m_loading = false;
    foreach (const SheetJoin &j, d.joins) {
        addJoin();
        int r = m_joins->rowCount() - 1;
        if (QComboBox *c = qobject_cast<QComboBox *>(m_joins->cellWidget(r, 0))) c->setCurrentIndex(qMax(0, c->findText(j.table, Qt::MatchFixedString)));
        if (QComboBox *c = qobject_cast<QComboBox *>(m_joins->cellWidget(r, 2))) c->setCurrentIndex(qMax(0, c->findData(j.type)));
        m_joins->item(r, 1)->setText(j.on);
    }
    m_columns->setRowCount(0);
    foreach (const SheetColumn &c, d.columns) addColumnRow(c.title, c.expr);
    m_filter->setText(d.filter);
    m_sort->setText(d.sort);
    m_limit->setValue(d.limit);
    m_distinct->setChecked(d.distinct);
    fillTree();
}

void SheetBuilderDialog::loadExisting(int index)
{
    if (index <= 0) { setDefinition(SheetDefinition()); m_name->clear(); return; }
    bool found = false;
    SheetDefinition d = SheetBuilder::definition(*m_db, m_existing->itemText(index), &found);
    if (found) { setDefinition(d); preview(); }
}

void SheetBuilderDialog::deleteExisting()
{
    int i = m_existing->currentIndex();
    if (i <= 0) return;
    QString n = m_existing->itemText(i);
    if (QMessageBox::question(this, tr("Delete custom sheet"), tr("Delete custom sheet '%1' and its table?").arg(n)) != QMessageBox::Yes) return;
    SheetBuilder::removeDefinition(*m_db, n, true);
    m_existing->removeItem(i);
    m_existing->setCurrentIndex(0);
    loadExisting(0);
}

bool SheetBuilderDialog::preview()
{
    SheetDefinition d = definition();
    QString err;
    m_sql->setPlainText(SheetBuilder::toSql(*m_db, d, &err));
    QueryResult r = SheetBuilder::preview(*m_db, d, 500, &err);
    m_preview->clear();
    if (!r.ok()) {
        m_preview->setRowCount(0);
        m_preview->setColumnCount(0);
        m_status->setStyleSheet(QStringLiteral("color: #C0392B;"));
        m_status->setText(r.error.isEmpty() ? err : r.error);
        return false;
    }
    m_preview->setColumnCount(r.columns.size());
    m_preview->setHorizontalHeaderLabels(r.columns);
    m_preview->setRowCount(r.rows.size());
    for (int i = 0; i < r.rows.size(); ++i)
        for (int c = 0; c < r.columns.size(); ++c) {
            QVariant v = r.rows.at(i).value(c);
            QTableWidgetItem *it = new QTableWidgetItem(v.type() == QVariant::Double ? QLocale::c().toString(v.toDouble(), 'f', v.toDouble() == qRound64(v.toDouble()) ? 0 : 2) : v.toString());
            if (v.type() == QVariant::Double || v.type() == QVariant::LongLong || v.type() == QVariant::Int) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_preview->setItem(i, c, it);
        }
    m_preview->resizeColumnsToContents();
    m_status->setStyleSheet(QStringLiteral("color: #1E8449;"));
    m_status->setText(tr("Preview: %1 row(s)%2").arg(r.rows.size()).arg(r.rows.size() >= 500 ? tr(" (first 500 shown)") : QString()));
    return true;
}

bool SheetBuilderDialog::save()
{
    if (m_name->text().trimmed().isEmpty()) {
        bool ok = false;
        QString n = QInputDialog::getText(this, tr("Save custom sheet"), tr("Name of the new sheet (table):"), QLineEdit::Normal, QStringLiteral("CustomSheet"), &ok);
        if (!ok || n.trimmed().isEmpty()) return false;
        m_name->setText(n.trimmed());
    }
    if (!preview()) return false;
    QString err;
    SheetDefinition d = definition();
    int n = SheetBuilder::build(*m_db, d, &err);
    if (n < 0) {
        m_status->setStyleSheet(QStringLiteral("color: #C0392B;"));
        m_status->setText(err);
        return false;
    }
    m_built = Importer::sanitizeName(d.name, QStringLiteral("CustomSheet"));
    m_name->setText(m_built);
    if (m_existing->findText(m_built, Qt::MatchFixedString) < 0) m_existing->addItem(m_built);
    m_existing->setCurrentIndex(m_existing->findText(m_built, Qt::MatchFixedString));
    m_status->setStyleSheet(QStringLiteral("color: #1E8449;"));
    m_status->setText(tr("Saved table '%1' with %2 row(s). Bind any widget to it (bindTable = %1) or use it in code; it is rebuilt when the source data changes.").arg(m_built).arg(n));
    return true;
}

void SheetBuilderDialog::exportExcel()
{
    if (!save()) return;
    QString path = QFileDialog::getSaveFileName(this, tr("Export custom sheet"), m_built + QStringLiteral(".xlsx"), tr("Excel workbook (*.xlsx)"));
    if (path.isEmpty()) return;
    QString err;
    if (!Importer::exportTables(*m_db, QStringList() << m_built, path, &err)) QMessageBox::warning(this, tr("Export"), err);
    else m_status->setText(tr("Exported to %1").arg(path));
}

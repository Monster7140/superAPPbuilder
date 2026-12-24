#include "tablemanager.h"
#include "compat.h"
#include "databinder.h"
#include "datagrid.h"
#include "iconset.h"
#include "numberformat.h"
#include "tabletools.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

bool TableManagerWidget::event(QEvent *e)
{
    const bool r = QWidget::event(e);
    if (m_search && (e->type() == QEvent::Show || e->type() == QEvent::StyleChange || e->type() == QEvent::PaletteChange)) IconSet::tint(this, m_search->palette().color(QPalette::Text));
    return r;
}

TableManagerWidget::TableManagerWidget(QWidget *parent) : QWidget(parent)
{
    QHBoxLayout *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(10);
    QVBoxLayout *left = new QVBoxLayout;
    left->setSpacing(6);
    auto button = [this](const char *icon, const QString &text) {
        QToolButton *b = new QToolButton(this);
        b->setProperty("sgabIcon", QLatin1String(icon));
        b->setText(text);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoRaise(true);
        return b;
    };
    m_new = button("plus", tr("New table"));
    m_import = button("file-down", tr("Import"));
    QHBoxLayout *lb = new QHBoxLayout;
    lb->setSpacing(4);
    lb->addWidget(m_new);
    lb->addWidget(m_import);
    lb->addStretch(1);
    left->addLayout(lb);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Find a table..."));
    m_search->setClearButtonEnabled(true);
    left->addWidget(m_search);
    m_list = new QListWidget(this);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setSpacing(1);
    left->addWidget(m_list, 1);
    QWidget *lw = new QWidget(this);
    lw->setLayout(left);
    left->setContentsMargins(0, 0, 0, 0);
    lw->setFixedWidth(210);
    h->addWidget(lw);

    QVBoxLayout *right = new QVBoxLayout;
    right->setSpacing(6);
    QHBoxLayout *head = new QHBoxLayout;
    m_title = new QLabel(this);
    QFont f = m_title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() + 2);
    m_title->setFont(f);
    head->addWidget(m_title, 1);
    m_columns = button("columns-2", tr("Columns"));
    m_table = button("table", tr("Table"));
    head->addWidget(m_columns);
    head->addWidget(m_table);
    right->addLayout(head);
    m_grid = new DataGridView(this);
    right->addWidget(m_grid, 1);
    h->addLayout(right, 1);

    connect(m_new, &QToolButton::clicked, this, [this]() { newTable(); });
    connect(m_import, &QToolButton::clicked, this, &TableManagerWidget::importRequested);
    connect(m_table, &QToolButton::clicked, this, [this]() { tableMenu(m_table->mapToGlobal(QPoint(0, m_table->height()))); });
    connect(m_columns, &QToolButton::clicked, this, [this]() { columnMenu(m_columns->mapToGlobal(QPoint(0, m_columns->height()))); });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &t) {
        for (int i = 0; i < m_list->count(); ++i) m_list->item(i)->setHidden(!m_list->item(i)->data(Qt::UserRole).toString().contains(t.trimmed(), Qt::CaseInsensitive));
    });
    connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *i, QListWidgetItem *) {
        if (!m_filling && i) setCurrentTable(i->data(Qt::UserRole).toString());
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, [this](const QPoint &p) { if (m_list->itemAt(p)) tableMenu(m_list->viewport()->mapToGlobal(p)); });
}

QVariantMap TableManagerWidget::gridProperties() const
{
    QVariantMap p;
    p.insert(QStringLiteral("editable"), m_editable);
    p.insert(QStringLiteral("allowAdd"), m_editable);
    p.insert(QStringLiteral("allowDelete"), m_editable);
    p.insert(QStringLiteral("showToolbar"), true);
    p.insert(QStringLiteral("showStatusBar"), true);
    p.insert(QStringLiteral("rowHeight"), 26);
    return p;
}

void TableManagerWidget::configure(const QVariantMap &p, bool design)
{
    m_design = design;
    m_editable = p.value(QStringLiteral("editable"), true).toBool();
    m_structure = p.value(QStringLiteral("allowStructure"), true).toBool();
    m_only.clear();
    foreach (const QString &t, p.value(QStringLiteral("tables")).toString().split(',', SGAB_SKIP_EMPTY)) if (!t.trimmed().isEmpty()) m_only << t.trimmed();
    m_new->setVisible(m_structure);
    m_import->setVisible(p.value(QStringLiteral("allowImport"), true).toBool());
    m_table->setVisible(m_structure);
    m_columns->setVisible(m_structure);
    foreach (QToolButton *b, QList<QToolButton *>() << m_new << m_import << m_table << m_columns) b->setAttribute(Qt::WA_TransparentForMouseEvents, design);
    m_list->setAttribute(Qt::WA_TransparentForMouseEvents, design);
    m_grid->configure(gridProperties(), design);
    if (m_db) refresh();
}

void TableManagerWidget::setSource(Database *db, DataBinder *binder)
{
    m_db = db;
    m_binder = binder;
    refresh();
}

QStringList TableManagerWidget::tables() const
{
    if (!m_db || !m_db->isOpen()) return QStringList();
    if (m_only.isEmpty()) return m_db->tables();
    QStringList out;
    foreach (const QString &t, m_db->tables()) if (m_only.contains(t, Qt::CaseInsensitive)) out << t;
    return out;
}

void TableManagerWidget::refresh()
{
    if (!m_db) return;
    m_filling = true;
    const QStringList all = tables();
    // keep the list as it is while only the row counts change, so it does not jump while someone types
    QStringList shown;
    for (int i = 0; i < m_list->count(); ++i) shown << m_list->item(i)->data(Qt::UserRole).toString();
    if (shown != all) {
        m_list->clear();
        foreach (const QString &t, all) {
            QListWidgetItem *i = new QListWidgetItem(IconSet::icon(QStringLiteral("table"), palette().color(QPalette::Highlight)), t, m_list);
            i->setData(Qt::UserRole, t);
            i->setHidden(!t.contains(m_search->text().trimmed(), Qt::CaseInsensitive));
        }
    }
    for (int i = 0; i < m_list->count(); ++i)
        m_list->item(i)->setText(m_list->item(i)->data(Qt::UserRole).toString() + QStringLiteral("  (%1)").arg(NumberFormat::format(m_db->rowCount(m_list->item(i)->data(Qt::UserRole).toString()), QStringLiteral("#,##0"))));
    m_filling = false;
    if (all.contains(m_current, Qt::CaseInsensitive)) m_list->setCurrentRow(all.indexOf(m_current));
    else { m_current.clear(); setCurrentTable(all.value(0)); }
}

void TableManagerWidget::setCurrentTable(const QString &nameIn)
{
    QString name;
    foreach (const QString &t, tables()) if (t.compare(nameIn, Qt::CaseInsensitive) == 0) name = t;
    m_table->setEnabled(!name.isEmpty());
    m_columns->setEnabled(!name.isEmpty());
    if (name == m_current && !name.isEmpty()) return;
    m_current = name;
    m_title->setText(name.isEmpty() ? tr("No tables yet") : name);
    m_filling = true;
    m_list->setCurrentRow(tables().indexOf(name));
    m_filling = false;
    m_grid->clearFilters();
    m_grid->sortBy(QString());
    m_grid->setColumns(QList<GridColumn>());
    if (m_binder && !name.isEmpty()) m_binder->setGridTable(m_grid, name);
    else m_grid->setModel(0);
    m_grid->clearHistory();
    emit tableSelected(name);
}

QString TableManagerWidget::askName(const QString &title, const QString &label, const QString &text)
{
    bool ok = false;
    const QString t = QInputDialog::getText(this, title, label, QLineEdit::Normal, text, &ok).trimmed();
    return ok ? t : QString();
}

void TableManagerWidget::report(bool ok, const QString &error)
{
    if (!ok) { QMessageBox::warning(this, tr("Tables"), error); return; }
    refresh();
    emit tablesChanged();
}

void TableManagerWidget::newTable()
{
    if (!m_db) return;
    QDialog d(this);
    d.setWindowTitle(tr("New table"));
    d.resize(440, 420);
    QVBoxLayout *l = new QVBoxLayout(&d);
    l->addWidget(new QLabel(tr("Name of the table"), &d));
    QLineEdit *name = new QLineEdit(TableTools::cleanName(QStringLiteral("Table1"), m_db->tables()), &d);
    l->addWidget(name);
    l->addWidget(new QLabel(tr("Columns"), &d));
    QTableWidget *t = new QTableWidget(0, 2, &d);
    t->setHorizontalHeaderLabels(QStringList() << tr("Name") << tr("Type"));
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    t->verticalHeader()->hide();
    auto addRow = [t](const QString &n, const QString &type) {
        const int r = t->rowCount();
        t->insertRow(r);
        t->setItem(r, 0, new QTableWidgetItem(n));
        QComboBox *c = new QComboBox(t);
        c->addItems(TableTools::typeNames());
        c->setCurrentText(TableTools::typeName(type));
        t->setCellWidget(r, 1, c);
        t->setRowHeight(r, 32);
    };
    t->setColumnWidth(1, 150);
    addRow(QStringLiteral("Name"), QStringLiteral("TEXT"));
    addRow(QStringLiteral("Amount"), QStringLiteral("REAL"));
    addRow(QStringLiteral("Date"), QStringLiteral("DATE"));
    l->addWidget(t, 1);
    QHBoxLayout *b = new QHBoxLayout;
    QPushButton *add = new QPushButton(tr("Add column"), &d), *del = new QPushButton(tr("Remove column"), &d);
    b->addWidget(add);
    b->addWidget(del);
    b->addStretch(1);
    l->addLayout(b);
    connect(add, &QPushButton::clicked, &d, [t, addRow]() { addRow(QStringLiteral("Column%1").arg(t->rowCount() + 1), QStringLiteral("TEXT")); t->editItem(t->item(t->rowCount() - 1, 0)); });
    connect(del, &QPushButton::clicked, &d, [t]() { if (t->currentRow() >= 0) t->removeRow(t->currentRow()); });
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &d, [&]() {
        QList<ColumnDef> cols;
        for (int r = 0; r < t->rowCount(); ++r) {
            ColumnDef c;
            c.name = t->item(r, 0) ? t->item(r, 0)->text().trimmed() : QString();
            c.type = static_cast<QComboBox *>(t->cellWidget(r, 1))->currentText();
            if (!c.name.isEmpty()) cols << c;
        }
        QString err;
        const QString n = TableTools::cleanName(name->text());
        if (name->text().trimmed().isEmpty() || !TableTools::createTable(*m_db, n, cols, &err)) { QMessageBox::warning(&d, tr("New table"), err.isEmpty() ? tr("Give the table a name.") : err); return; }
        d.accept();
        refresh();
        setCurrentTable(n);
        emit tablesChanged();
    });
    l->addWidget(bb);
    name->selectAll();
    d.exec();
}

void TableManagerWidget::tableMenu(const QPoint &pos)
{
    if (!canChangeStructure() || m_current.isEmpty()) return;
    QMenu *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    const QString t = m_current;
    connect(m->addAction(tr("Rename...")), &QAction::triggered, this, [this, t]() {
        const QString n = askName(tr("Rename table"), tr("New name of %1:").arg(t), t);
        if (n.isEmpty() || n == t) return;
        const QString c = TableTools::cleanName(n);
        if (c.compare(t, Qt::CaseInsensitive) != 0 && m_db->hasTable(c)) { report(false, tr("A table named '%1' already exists").arg(c)); return; }
        const bool ok = m_db->renameTable(t, c);
        report(ok, m_db->lastError());
        if (ok) setCurrentTable(c);
    });
    connect(m->addAction(tr("Copy...")), &QAction::triggered, this, [this, t]() {
        const QString n = askName(tr("Copy table"), tr("Name of the copy:"), TableTools::cleanName(t + QStringLiteral("_copy"), m_db->tables()));
        if (n.isEmpty()) return;
        QString err;
        const bool ok = TableTools::copyTable(*m_db, t, TableTools::cleanName(n), &err);
        report(ok, err);
        if (ok) setCurrentTable(TableTools::cleanName(n));
    });
    m->addSeparator();
    connect(m->addAction(tr("Remove all rows...")), &QAction::triggered, this, [this, t]() {
        if (QMessageBox::question(this, tr("Remove all rows"), tr("Remove all %1 rows of %2? This cannot be undone.").arg(m_db->rowCount(t)).arg(t)) != QMessageBox::Yes) return;
        report(m_db->deleteRows(t, QString()) >= 0, m_db->lastError());
    });
    connect(m->addAction(tr("Delete table...")), &QAction::triggered, this, [this, t]() {
        if (QMessageBox::question(this, tr("Delete table"), tr("Delete the table %1 with its %2 rows? This cannot be undone.").arg(t).arg(m_db->rowCount(t))) != QMessageBox::Yes) return;
        m_grid->setModel(0);
        report(m_db->dropTable(t), m_db->lastError());
    });
    m->popup(pos);
}

void TableManagerWidget::columnMenu(const QPoint &pos)
{
    if (!canChangeStructure() || m_current.isEmpty()) return;
    QMenu *m = new QMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    const QString t = m_current;
    const QString col = m_grid->currentIndex().isValid() ? m_grid->columnNames().value(m_grid->currentIndex().column()) : QString();
    connect(m->addAction(tr("Add column...")), &QAction::triggered, this, [this, t]() {
        const QString n = askName(tr("Add column"), tr("Name of the new column:"), TableTools::cleanName(QStringLiteral("Column"), m_db->columnNames(t, true)));
        if (n.isEmpty()) return;
        bool ok = false;
        const QString type = QInputDialog::getItem(this, tr("Add column"), tr("Type of %1:").arg(n), TableTools::typeNames(), 0, false, &ok);
        if (!ok) return;
        QString err;
        ok = TableTools::addColumn(*m_db, t, TableTools::cleanName(n), type, &err);
        report(ok, err);
    });
    if (!col.isEmpty() && col != QLatin1String("_id")) {
        connect(m->addAction(tr("Rename %1...").arg(col)), &QAction::triggered, this, [this, t, col]() {
            const QString n = askName(tr("Rename column"), tr("New name of %1:").arg(col), col);
            if (n.isEmpty() || n == col) return;
            QString err;
            const bool ok = TableTools::renameColumn(*m_db, t, col, TableTools::cleanName(n), &err);
            if (ok) m_grid->clearHistory();
            report(ok, err);
        });
        QMenu *types = m->addMenu(tr("Type of %1").arg(col));
        foreach (const QString &n, TableTools::typeNames())
            connect(types->addAction(n), &QAction::triggered, this, [this, t, col, n]() {
                QString err;
                const bool ok = TableTools::changeType(*m_db, t, col, n, &err);
                if (ok) m_grid->clearHistory();
                report(ok, err);
            });
        m->addSeparator();
        connect(m->addAction(tr("Delete %1...").arg(col)), &QAction::triggered, this, [this, t, col]() {
            if (QMessageBox::question(this, tr("Delete column"), tr("Delete the column %1 with all its values? This cannot be undone.").arg(col)) != QMessageBox::Yes) return;
            QString err;
            const bool ok = TableTools::removeColumn(*m_db, t, col, &err);
            if (ok) m_grid->clearHistory();
            report(ok, err);
        });
    }
    m->popup(pos);
}

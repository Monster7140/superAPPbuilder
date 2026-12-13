#include "importdialog.h"
#include "database.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

enum { ColSheet = 0, ColTable, ColHeader, ColRows };

ImportDialog::ImportDialog(Database *db, QWidget *parent) : QDialog(parent), m_db(db)
{
    setWindowTitle(tr("Import Excel data into SQLite"));
    resize(1000, 640);
    QVBoxLayout *l = new QVBoxLayout(this);

    QHBoxLayout *top = new QHBoxLayout;
    QPushButton *add = new QPushButton(tr("Add workbooks..."), this);
    add->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    top->addWidget(add);
    QLabel *hint = new QLabel(tr("Tick the sheets to import. Double-click a table name or header row to change it "
                                 "(header row 0 = auto-detect; rows are 1-based like Excel)."), this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #555;"));
    top->addWidget(hint, 1);
    l->addLayout(top);

    QSplitter *split = new QSplitter(Qt::Vertical, this);
    m_tree = new QTreeWidget(split);
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels(QStringList() << tr("Workbook / sheet") << tr("Target table") << tr("Header row") << tr("Rows x columns"));
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    QWidget *pv = new QWidget(split);
    QVBoxLayout *pl = new QVBoxLayout(pv);
    pl->setContentsMargins(0, 0, 0, 0);
    m_info = new QLabel(tr("Preview"), pv);
    pl->addWidget(m_info);
    m_preview = new QTableWidget(pv);
    m_preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
    pl->addWidget(m_preview, 1);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 2);
    l->addWidget(split, 1);

    QGroupBox *opts = new QGroupBox(tr("Options"), this);
    QHBoxLayout *ol = new QHBoxLayout(opts);
    m_replace = new QRadioButton(tr("Replace existing tables"), opts);
    m_append = new QRadioButton(tr("Append rows (adds new columns)"), opts);
    m_replace->setChecked(true);
    m_prefix = new QLineEdit(opts);
    m_prefix->setPlaceholderText(tr("optional prefix"));
    m_prefix->setMaximumWidth(140);
    ol->addWidget(m_replace);
    ol->addWidget(m_append);
    ol->addSpacing(20);
    ol->addWidget(new QLabel(tr("Table name prefix:"), opts));
    ol->addWidget(m_prefix);
    ol->addStretch(1);
    l->addWidget(opts);

    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    bb->button(QDialogButtonBox::Ok)->setText(tr("Import"));
    connect(bb, SIGNAL(accepted()), this, SLOT(accept()));
    connect(bb, SIGNAL(rejected()), this, SLOT(reject()));
    l->addWidget(bb);

    connect(add, SIGNAL(clicked()), this, SLOT(browse()));
    connect(m_tree, SIGNAL(currentItemChanged(QTreeWidgetItem*,QTreeWidgetItem*)), this, SLOT(onCurrentChanged()));
    connect(m_tree, SIGNAL(itemChanged(QTreeWidgetItem*,int)), this, SLOT(onItemChanged(QTreeWidgetItem*,int)));
}

void ImportDialog::browse()
{
    QSettings s;
    QStringList files = QFileDialog::getOpenFileNames(this, tr("Choose workbooks"), s.value(QStringLiteral("lastImportDir")).toString(),
                                                      tr("Spreadsheets (*.xlsx *.xlsm *.csv *.tsv *.txt);;All files (*)"));
    if (files.isEmpty()) return;
    s.setValue(QStringLiteral("lastImportDir"), QFileInfo(files.first()).absolutePath());
    addFiles(files);
}

void ImportDialog::addFiles(const QStringList &paths)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList errors;
    m_updating = true;
    foreach (const QString &path, paths) {
        if (m_books.contains(path)) continue;
        WorkbookData wb;
        QString err;
        if (!Importer::readAny(path, wb, &err)) { errors << QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), err); continue; }
        m_books.insert(path, wb);
        QTreeWidgetItem *f = new QTreeWidgetItem(m_tree, QStringList() << QFileInfo(path).fileName());
        f->setData(0, Qt::UserRole, path);
        f->setToolTip(0, path);
        f->setIcon(0, style()->standardIcon(QStyle::SP_FileIcon));
        f->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        f->setCheckState(0, Qt::Checked);
        for (int i = 0; i < wb.sheets.size(); ++i) {
            const SheetData &sh = wb.sheets.at(i);
            int hr = Importer::detectHeaderRow(sh);
            QString table = Importer::sanitizeName(wb.sheets.size() == 1 && sh.name.startsWith(QLatin1String("Sheet"))
                                                       ? QFileInfo(path).completeBaseName() : sh.name, QStringLiteral("sheet"));
            QTreeWidgetItem *it = new QTreeWidgetItem(f, QStringList() << sh.name << table << QString::number(hr + 1)
                                                      << QStringLiteral("%1 x %2").arg(sh.rows.size()).arg(sh.columnCount()));
            it->setData(0, Qt::UserRole, i);
            it->setData(ColHeader, Qt::UserRole, hr);
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
            const bool empty = sh.rows.isEmpty();
            it->setCheckState(0, empty ? Qt::Unchecked : Qt::Checked);
            if (empty) it->setText(ColRows, tr("empty"));
            if (m_db && m_db->hasTable(table)) it->setToolTip(ColTable, tr("Table exists: it will be replaced or appended to"));
        }
        f->setExpanded(true);
    }
    m_updating = false;
    QApplication::restoreOverrideCursor();
    if (m_tree->topLevelItemCount() && !m_tree->currentItem() && m_tree->topLevelItem(0)->childCount())
        m_tree->setCurrentItem(m_tree->topLevelItem(0)->child(0));
    if (!errors.isEmpty()) QMessageBox::warning(this, tr("Import"), errors.join('\n'));
}

const SheetData *ImportDialog::sheetFor(QTreeWidgetItem *item) const
{
    if (!item || !item->parent()) return 0;
    QString path = item->parent()->data(0, Qt::UserRole).toString();
    QMap<QString, WorkbookData>::const_iterator it = m_books.constFind(path);
    if (it == m_books.constEnd()) return 0;
    int i = item->data(0, Qt::UserRole).toInt();
    return i >= 0 && i < it.value().sheets.size() ? &it.value().sheets.at(i) : 0;
}

void ImportDialog::onCurrentChanged()
{
    QTreeWidgetItem *it = m_tree->currentItem();
    if (it && !it->parent() && it->childCount()) it = it->child(0);
    const SheetData *sh = sheetFor(it);
    showPreview(sh, it ? it->data(ColHeader, Qt::UserRole).toInt() : 0);
}

void ImportDialog::onItemChanged(QTreeWidgetItem *item, int column)
{
    if (m_updating) return;
    m_updating = true;
    if (!item->parent() && column == 0) {
        for (int i = 0; i < item->childCount(); ++i) item->child(i)->setCheckState(0, item->checkState(0));
    }
    if (item->parent() && column == ColHeader) {
        bool ok = false;
        int v = item->text(ColHeader).toInt(&ok);
        const SheetData *sh = sheetFor(item);
        int hr = (!ok || v <= 0) && sh ? Importer::detectHeaderRow(*sh) : v - 1;
        item->setData(ColHeader, Qt::UserRole, hr);
        item->setText(ColHeader, QString::number(hr + 1));
        if (item == m_tree->currentItem()) showPreview(sh, hr);
    }
    if (item->parent() && column == ColTable) item->setText(ColTable, Importer::sanitizeName(item->text(ColTable), QStringLiteral("sheet")));
    m_updating = false;
}

void ImportDialog::showPreview(const SheetData *sheet, int headerRow)
{
    m_preview->clear();
    if (!sheet) { m_preview->setRowCount(0); m_preview->setColumnCount(0); m_info->setText(tr("Preview")); return; }
    const int rows = qMin(sheet->rows.size(), 200);
    const int cols = sheet->columnCount();
    m_preview->setRowCount(rows);
    m_preview->setColumnCount(cols);
    QStringList h;
    for (int c = 0; c < cols; ++c) h << Xlsx::columnName(c);
    m_preview->setHorizontalHeaderLabels(h);
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            QVariant v = sheet->cell(r, c);
            QString t = v.type() == QVariant::Date ? v.toDate().toString(Qt::ISODate) : v.toString();
            QTableWidgetItem *it = new QTableWidgetItem(t);
            if (r == headerRow) { it->setBackground(QColor(0xD6, 0xEA, 0xF8)); QFont f = it->font(); f.setBold(true); it->setFont(f); }
            else if (r < headerRow) it->setForeground(QColor(0xA0, 0xA0, 0xA0));
            m_preview->setItem(r, c, it);
        }
    }
    m_preview->resizeColumnsToContents();
    QStringList names = headerRow < sheet->rows.size() ? Importer::makeColumnNames(sheet->rows.at(headerRow), cols) : QStringList();
    m_info->setText(tr("<b>%1</b>: header row %2 (highlighted). Columns: %3").arg(sheet->name.toHtmlEscaped()).arg(headerRow + 1)
                        .arg(names.join(QStringLiteral(", ")).toHtmlEscaped()));
}

void ImportDialog::accept()
{
    if (!m_db || !m_db->isOpen()) { QMessageBox::warning(this, tr("Import"), tr("No database is open.")); return; }
    m_results.clear();
    QStringList report, errors;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *f = m_tree->topLevelItem(i);
        QString path = f->data(0, Qt::UserRole).toString();
        for (int j = 0; j < f->childCount(); ++j) {
            QTreeWidgetItem *it = f->child(j);
            if (it->checkState(0) != Qt::Checked) continue;
            const SheetData *sh = sheetFor(it);
            if (!sh) continue;
            ImportOptions o;
            o.headerRow = it->data(ColHeader, Qt::UserRole).toInt();
            o.tableName = m_prefix->text().trimmed() + it->text(ColTable);
            o.replace = m_replace->isChecked();
            ImportResult r = Importer::importSheet(*m_db, *sh, o, path);
            m_results << r;
            if (r.ok()) report << tr("%1 / %2  ->  %3  (%4 rows, %5 columns)").arg(QFileInfo(path).fileName(), sh->name, r.table).arg(r.rows).arg(r.columns.size());
            else errors << QStringLiteral("%1 / %2: %3").arg(QFileInfo(path).fileName(), sh->name, r.error);
        }
    }
    QApplication::restoreOverrideCursor();
    if (m_results.isEmpty()) { QMessageBox::information(this, tr("Import"), tr("Nothing selected.")); return; }
    m_db->notifyChanged();
    if (!errors.isEmpty())
        QMessageBox::warning(this, tr("Import finished with errors"), (report + QStringList(QString()) + errors).join('\n'));
    QDialog::accept();
}

QStringList ImportDialog::importedTables() const
{
    QStringList l;
    foreach (const ImportResult &r, m_results) if (r.ok()) l << r.table;
    return l;
}

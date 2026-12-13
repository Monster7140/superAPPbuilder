#include "theme.h"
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
#include <QGridLayout>
#include <QSpinBox>
#include <QCheckBox>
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
    Theme::setRole(hint, QStringLiteral("muted"));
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

    // layouts that are not a plain table: titles, merged cells, multi-row headers, notes, many files
    QGroupBox *lay = new QGroupBox(tr("Sheet layout"), this);
    QGridLayout *gl = new QGridLayout(lay);
    m_range = new QLineEdit(lay);
    m_range->setPlaceholderText(tr("e.g. B4:H200 or B4 (empty = whole sheet)"));
    m_range->setToolTip(tr("Only read this block of cells; the header is detected inside it"));
    m_headerRows = new QSpinBox(lay);
    m_headerRows->setRange(0, 4);
    m_headerRows->setValue(1);
    m_headerRows->setToolTip(tr("Rows that form the header. 2 joins e.g. '2024' above 'Q1' into 2024_Q1; 0 = no header (columns A, B, C...)"));
    m_fillMerged = new QCheckBox(tr("Fill merged cells"), lay);
    m_fillMerged->setChecked(true);
    m_fillMerged->setToolTip(tr("A merged cell's value is copied into every cell it covers (e.g. a region merged over 5 rows)"));
    m_skipEmptyCols = new QCheckBox(tr("Skip empty columns"), lay);
    m_skipEmptyCols->setChecked(true);
    m_stopBlank = new QCheckBox(tr("Stop at first blank row"), lay);
    m_stopBlank->setToolTip(tr("Ignore notes or a second table below the first blank row"));
    m_sourceCols = new QCheckBox(tr("Add _file and _sheet columns"), lay);
    m_combine = new QCheckBox(tr("Combine all ticked sheets (any files) into one table:"), lay);
    m_combine->setToolTip(tr("Rows of every ticked sheet are appended into one table; new columns are added as needed"));
    m_combineTable = new QLineEdit(QStringLiteral("Combined"), lay);
    m_combineTable->setMaximumWidth(180);
    gl->addWidget(new QLabel(tr("Cell range"), lay), 0, 0);
    gl->addWidget(m_range, 0, 1);
    gl->addWidget(new QLabel(tr("Header rows"), lay), 0, 2);
    gl->addWidget(m_headerRows, 0, 3);
    gl->addWidget(m_fillMerged, 0, 4);
    gl->addWidget(m_skipEmptyCols, 0, 5);
    gl->addWidget(m_stopBlank, 1, 0, 1, 2);
    gl->addWidget(m_sourceCols, 1, 2, 1, 2);
    QHBoxLayout *cl = new QHBoxLayout;
    cl->addWidget(m_combine);
    cl->addWidget(m_combineTable);
    cl->addStretch(1);
    gl->addLayout(cl, 1, 4, 1, 2);
    l->addWidget(lay);
    connect(m_range, SIGNAL(editingFinished()), this, SLOT(optionsChanged()));
    connect(m_headerRows, SIGNAL(valueChanged(int)), this, SLOT(optionsChanged()));
    connect(m_fillMerged, SIGNAL(toggled(bool)), this, SLOT(optionsChanged()));
    connect(m_skipEmptyCols, SIGNAL(toggled(bool)), this, SLOT(optionsChanged()));
    connect(m_stopBlank, SIGNAL(toggled(bool)), this, SLOT(optionsChanged()));
    connect(m_combine, &QCheckBox::toggled, this, [this](bool on) { m_combineTable->setEnabled(on); m_sourceCols->setChecked(on || m_sourceCols->isChecked()); });
    m_combineTable->setEnabled(false);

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

ImportOptions ImportDialog::options() const
{
    ImportOptions o;
    o.range = m_range->text().trimmed();
    o.headerRows = m_headerRows->value();
    o.fillMerged = m_fillMerged->isChecked();
    o.skipEmptyColumns = m_skipEmptyCols->isChecked();
    o.stopAtBlankRow = m_stopBlank->isChecked();
    o.addSourceColumns = m_sourceCols->isChecked();
    o.replace = m_replace->isChecked();
    return o;
}

void ImportDialog::optionsChanged()
{
    onCurrentChanged();
}

void ImportDialog::showPreview(const SheetData *original, int headerRow)
{
    m_preview->clear();
    SheetData prepared;
    const SheetData *sheet = original;
    if (original) {
        prepared = Importer::prepareSheet(*original, options());
        sheet = &prepared;
        if (!m_range->text().trimmed().isEmpty()) headerRow = Importer::detectHeaderRow(prepared);
    }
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
            if (r == headerRow) { it->setBackground(Theme::color(QStringLiteral("accentSoft"))); QFont f = it->font(); f.setBold(true); it->setFont(f); }
            else if (r < headerRow) it->setForeground(Theme::color(QStringLiteral("muted")));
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
    if (m_combine->isChecked()) {
        QList<Importer::SheetRef> refs;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *f = m_tree->topLevelItem(i);
            for (int j = 0; j < f->childCount(); ++j)
                if (f->child(j)->checkState(0) == Qt::Checked && sheetFor(f->child(j))) {
                    Importer::SheetRef r;
                    r.file = f->data(0, Qt::UserRole).toString();
                    r.sheet = sheetFor(f->child(j))->name;
                    refs << r;
                }
        }
        QString err;
        ImportOptions o = options();
        QString table = m_prefix->text().trimmed() + Importer::sanitizeName(m_combineTable->text(), QStringLiteral("Combined"));
        m_results = Importer::importCombined(*m_db, refs, table, o, &err);
        QApplication::restoreOverrideCursor();
        if (refs.isEmpty()) { QMessageBox::information(this, tr("Import"), tr("Nothing selected.")); return; }
        foreach (const ImportResult &r, m_results) if (!r.ok()) errors << r.sheet + ": " + r.error;
        if (!err.isEmpty()) errors << err;
        m_db->notifyChanged();
        if (!errors.isEmpty()) QMessageBox::warning(this, tr("Import finished with errors"), errors.join('\n'));
        QDialog::accept();
        return;
    }
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *f = m_tree->topLevelItem(i);
        QString path = f->data(0, Qt::UserRole).toString();
        for (int j = 0; j < f->childCount(); ++j) {
            QTreeWidgetItem *it = f->child(j);
            if (it->checkState(0) != Qt::Checked) continue;
            const SheetData *sh = sheetFor(it);
            if (!sh) continue;
            ImportOptions o = options();
            o.headerRow = m_range->text().trimmed().isEmpty() ? it->data(ColHeader, Qt::UserRole).toInt() : -1;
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

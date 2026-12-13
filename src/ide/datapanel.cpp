#include "theme.h"
#include "datapanel.h"
#include "sheetbuilderdialog.h"
#include "analyzer.h"
#include "database.h"
#include "importdialog.h"
#include "importer.h"
#include "report.h"

#include <algorithm>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QSqlError>
#include <QSqlTableModel>
#include <QStyle>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTextBrowser>
#include <QToolBar>
#include <QVBoxLayout>

DataPanel::DataPanel(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    QToolBar *tb = new QToolBar(this);
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    tb->setIconSize(QSize(16, 16));
    tb->addAction(style()->standardIcon(QStyle::SP_DialogOpenButton), tr("Import Excel..."), this, SLOT(importExcel()));
    tb->addAction(style()->standardIcon(QStyle::SP_DialogSaveButton), tr("Export to Excel..."), this, SLOT(exportTables()));
    tb->addAction(style()->standardIcon(QStyle::SP_FileDialogBack), tr("Export back to source workbook..."), this, SLOT(exportSource()));
    tb->addSeparator();
    tb->addAction(style()->standardIcon(QStyle::SP_FileDialogNewFolder), tr("Design custom sheet..."), this, SLOT(designSheet()));
    tb->addSeparator();
    tb->addAction(style()->standardIcon(QStyle::SP_FileDialogDetailedView), tr("Analysis report"), this, SLOT(fullReport()));
    tb->addSeparator();
    tb->addAction(tr("Rename table"), this, SLOT(renameTable()));
    tb->addAction(style()->standardIcon(QStyle::SP_TrashIcon), tr("Drop table"), this, SLOT(dropTable()));
    tb->addAction(style()->standardIcon(QStyle::SP_BrowserReload), tr("Refresh"), this, SLOT(refresh()));
    v->addWidget(tb);

    QSplitter *split = new QSplitter(Qt::Horizontal, this);
    v->addWidget(split, 1);
    m_tables = new QListWidget(split);
    m_tables->setMinimumWidth(170);
    m_tables->setIconSize(QSize(16, 16));
    split->addWidget(m_tables);

    m_tabs = new QTabWidget(split);
    split->addWidget(m_tabs);
    split->setStretchFactor(1, 1);
    split->setSizes(QList<int>() << 200 << 800);

    // Browse
    QWidget *browse = new QWidget(m_tabs);
    QVBoxLayout *bl = new QVBoxLayout(browse);
    bl->setContentsMargins(4, 4, 4, 4);
    QHBoxLayout *fl = new QHBoxLayout;
    m_filter = new QLineEdit(browse);
    m_filter->setPlaceholderText(tr("Filter (SQL WHERE clause), e.g. Amount > 1000 AND Region = 'North'"));
    m_filter->setClearButtonEnabled(true);
    QPushButton *apply = new QPushButton(tr("Apply"), browse);
    QPushButton *add = new QPushButton(tr("Add row"), browse);
    QPushButton *del = new QPushButton(tr("Delete rows"), browse);
    fl->addWidget(m_filter, 1);
    fl->addWidget(apply);
    fl->addWidget(add);
    fl->addWidget(del);
    bl->addLayout(fl);
    m_view = new QTableView(browse);
    m_view->setAlternatingRowColors(true);
    m_view->setSortingEnabled(true);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->verticalHeader()->setDefaultSectionSize(22);
    bl->addWidget(m_view, 1);
    m_status = new QLabel(browse);
    Theme::setRole(m_status, QStringLiteral("muted"));
    bl->addWidget(m_status);
    m_tabs->addTab(browse, style()->standardIcon(QStyle::SP_FileDialogListView), tr("Browse / edit"));

    // SQL
    QWidget *sqlw = new QWidget(m_tabs);
    QVBoxLayout *sl = new QVBoxLayout(sqlw);
    sl->setContentsMargins(4, 4, 4, 4);
    QSplitter *ss = new QSplitter(Qt::Vertical, sqlw);
    m_sql = new QPlainTextEdit(ss);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::TypeWriter);
    m_sql->setFont(mono);
    m_sql->setPlaceholderText(tr("SELECT Region, SUM(Amount) AS Total FROM Sales GROUP BY Region ORDER BY Total DESC\n\nCtrl+Enter runs the query. "
                                 "UPDATE / INSERT / DELETE / CREATE are allowed too."));
    QWidget *rw = new QWidget(ss);
    QVBoxLayout *rl = new QVBoxLayout(rw);
    rl->setContentsMargins(0, 0, 0, 0);
    QHBoxLayout *rh = new QHBoxLayout;
    QPushButton *run = new QPushButton(style()->standardIcon(QStyle::SP_MediaPlay), tr("Run (Ctrl+Enter)"), rw);
    m_sqlStatus = new QLabel(rw);
    rh->addWidget(run);
    rh->addWidget(m_sqlStatus, 1);
    rl->addLayout(rh);
    m_result = new QTableWidget(rw);
    m_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_result->setAlternatingRowColors(true);
    rl->addWidget(m_result, 1);
    ss->addWidget(m_sql);
    ss->addWidget(rw);
    ss->setSizes(QList<int>() << 140 << 400);
    sl->addWidget(ss);
    m_tabs->addTab(sqlw, style()->standardIcon(QStyle::SP_ComputerIcon), tr("SQL console"));

    // Analysis
    m_analysis = new QTextBrowser(m_tabs);
    m_analysis->setOpenExternalLinks(false);
    m_tabs->addTab(m_analysis, style()->standardIcon(QStyle::SP_FileDialogDetailedView), tr("Analysis"));

    // Sources
    m_sources = new QTableWidget(m_tabs);
    m_sources->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tabs->addTab(m_sources, style()->standardIcon(QStyle::SP_DirIcon), tr("Excel sources"));

    connect(m_tables, SIGNAL(currentRowChanged(int)), this, SLOT(tableChosen()));
    connect(apply, SIGNAL(clicked()), this, SLOT(applyFilter()));
    connect(m_filter, SIGNAL(returnPressed()), this, SLOT(applyFilter()));
    connect(add, SIGNAL(clicked()), this, SLOT(addRow()));
    connect(del, SIGNAL(clicked()), this, SLOT(deleteRows()));
    connect(run, SIGNAL(clicked()), this, SLOT(runSql()));
    QShortcut *sc = new QShortcut(QKeySequence(Qt::CTRL + Qt::Key_Return), m_sql);
    sc->setContext(Qt::WidgetShortcut);
    connect(sc, SIGNAL(activated()), this, SLOT(runSql()));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) { if (m_tabs->widget(i) == m_analysis) showAnalysis(); });
}

void DataPanel::setDatabase(Database *db)
{
    m_db = db;
    refresh();
}

QString DataPanel::currentTable() const
{
    QListWidgetItem *it = m_tables->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

void DataPanel::selectTable(const QString &table)
{
    for (int i = 0; i < m_tables->count(); ++i)
        if (m_tables->item(i)->data(Qt::UserRole).toString().compare(table, Qt::CaseInsensitive) == 0) { m_tables->setCurrentRow(i); return; }
}

void DataPanel::refresh()
{
    QString cur = currentTable();
    m_tables->blockSignals(true);
    m_tables->clear();
    if (m_db && m_db->isOpen()) {
        foreach (const QString &t, m_db->tables()) {
            QListWidgetItem *it = new QListWidgetItem(style()->standardIcon(QStyle::SP_FileDialogListView),
                                                      QStringLiteral("%1  (%2)").arg(t).arg(m_db->rowCount(t)), m_tables);
            it->setData(Qt::UserRole, t);
            it->setToolTip(m_db->columnNames(t).join(QStringLiteral(", ")));
        }
    }
    m_tables->blockSignals(false);
    if (m_tables->count()) {
        int idx = 0;
        for (int i = 0; i < m_tables->count(); ++i) if (m_tables->item(i)->data(Qt::UserRole).toString() == cur) idx = i;
        m_tables->setCurrentRow(idx);
        tableChosen();
    } else {
        m_view->setModel(0);
        delete m_model;
        m_model = 0;
        m_status->setText(m_db && m_db->isOpen() ? tr("No tables yet. Use \"Import Excel...\" to load workbooks into the database.") : tr("No database"));
        m_analysis->setHtml(QString());
    }
    // sources
    QVariantList src = m_db && m_db->isOpen() ? m_db->sources() : QVariantList();
    QStringList cols = QStringList() << QStringLiteral("table") << QStringLiteral("file") << QStringLiteral("sheet") << QStringLiteral("header_row")
                                     << QStringLiteral("rows") << QStringLiteral("imported_at");
    m_sources->clear();
    m_sources->setColumnCount(cols.size());
    m_sources->setHorizontalHeaderLabels(cols);
    m_sources->setRowCount(src.size());
    for (int i = 0; i < src.size(); ++i) {
        QVariantMap m = src.at(i).toMap();
        for (int c = 0; c < cols.size(); ++c) m_sources->setItem(i, c, new QTableWidgetItem(m.value(cols.at(c)).toString()));
    }
    m_sources->resizeColumnsToContents();
}

void DataPanel::tableChosen()
{
    QString t = currentTable();
    if (!m_db || t.isEmpty()) return;
    QSqlTableModel *old = m_model;
    m_model = new QSqlTableModel(this, m_db->connection());
    m_model->setTable(t);
    m_model->setEditStrategy(QSqlTableModel::OnFieldChange);
    m_model->setFilter(m_filter->text().trimmed());
    m_model->select();
    while (m_model->canFetchMore()) m_model->fetchMore();
    m_view->setModel(m_model);
    delete old;
    int idCol = m_model->fieldIndex(QStringLiteral("_id"));
    if (idCol >= 0) m_view->setColumnHidden(idCol, true);
    m_view->resizeColumnsToContents();
    for (int c = 0; c < m_model->columnCount(); ++c) if (m_view->columnWidth(c) > 260) m_view->setColumnWidth(c, 260);
    connect(m_model, &QSqlTableModel::dataChanged, this, [this, t]() { m_db->notifyChanged(t); emit dataChanged(); });
    QString err = m_model->lastError().isValid() ? m_model->lastError().text() : QString();
    m_status->setText(err.isEmpty() ? tr("%1 rows, %2 columns. Edit cells directly; changes are saved to SQLite immediately.")
                                          .arg(m_model->rowCount()).arg(m_db->columnNames(t).size())
                                    : QStringLiteral("<span style='color:%2'>%1</span>").arg(err.toHtmlEscaped(), Theme::hex(QStringLiteral("danger"))));
    if (m_tabs->currentWidget() == m_analysis) showAnalysis();
}

void DataPanel::applyFilter()
{
    tableChosen();
}

void DataPanel::addRow()
{
    if (!m_model) return;
    int r = m_model->rowCount();
    if (!m_model->insertRow(r)) { m_status->setText(m_model->lastError().text()); return; }
    m_view->scrollToBottom();
    m_view->setCurrentIndex(m_model->index(r, 0));
}

void DataPanel::deleteRows()
{
    if (!m_model) return;
    QModelIndexList rows = m_view->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    if (QMessageBox::question(this, tr("Delete rows"), tr("Delete %1 row(s)?").arg(rows.size())) != QMessageBox::Yes) return;
    QList<int> rr;
    foreach (const QModelIndex &i, rows) rr << i.row();
    std::sort(rr.begin(), rr.end());
    for (int i = rr.size() - 1; i >= 0; --i) m_model->removeRow(rr.at(i));
    m_model->select();
    m_db->notifyChanged(currentTable());
    emit dataChanged();
    refresh();
}

void DataPanel::dropTable()
{
    QString t = currentTable();
    if (t.isEmpty()) return;
    if (QMessageBox::warning(this, tr("Drop table"), tr("Permanently delete table \"%1\" and all its rows?").arg(t),
                             QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) return;
    m_view->setModel(0);
    delete m_model;
    m_model = 0;
    m_db->dropTable(t);
    refresh();
    emit dataChanged();
}

void DataPanel::renameTable()
{
    QString t = currentTable();
    if (t.isEmpty()) return;
    bool ok = false;
    QString n = QInputDialog::getText(this, tr("Rename table"), tr("New name:"), QLineEdit::Normal, t, &ok).trimmed();
    if (!ok || n.isEmpty() || n == t) return;
    n = Importer::sanitizeName(n);
    m_view->setModel(0);
    delete m_model;
    m_model = 0;
    if (!m_db->renameTable(t, n)) QMessageBox::warning(this, tr("Rename table"), m_db->lastError());
    refresh();
    selectTable(n);
    emit dataChanged();
}

void DataPanel::showResult(const QStringList &cols, const QVector<QVariantList> &rows)
{
    m_result->clear();
    m_result->setColumnCount(cols.size());
    m_result->setHorizontalHeaderLabels(cols);
    const int n = qMin(rows.size(), 5000);
    m_result->setRowCount(n);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < cols.size(); ++c) {
            QVariant v = rows.at(i).value(c);
            QTableWidgetItem *it = new QTableWidgetItem(v.toString());
            if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_result->setItem(i, c, it);
        }
    m_result->resizeColumnsToContents();
}

void DataPanel::runSql()
{
    if (!m_db) return;
    QString sql = m_sql->textCursor().hasSelection() ? m_sql->textCursor().selectedText().replace(QChar(0x2029), '\n') : m_sql->toPlainText();
    sql = sql.trimmed();
    if (sql.isEmpty()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (Database::isReadOnlySql(sql)) {
        QueryResult r = m_db->query(sql);
        QApplication::restoreOverrideCursor();
        if (!r.ok()) { m_sqlStatus->setText(QStringLiteral("<span style='color:%2'>%1</span>").arg(r.error.toHtmlEscaped(), Theme::hex(QStringLiteral("danger")))); return; }
        showResult(r.columns, r.rows);
        m_sqlStatus->setText(tr("%1 row(s)%2").arg(r.rows.size()).arg(r.rows.size() > 5000 ? tr(" (first 5000 shown)") : QString()));
    } else {
        QString err;
        bool ok = m_db->execScript(sql, &err);
        QApplication::restoreOverrideCursor();
        if (!ok) { m_sqlStatus->setText(QStringLiteral("<span style='color:%2'>%1</span>").arg(err.toHtmlEscaped(), Theme::hex(QStringLiteral("danger")))); return; }
        m_sqlStatus->setText(tr("Statement(s) executed."));
        m_db->notifyChanged();
        refresh();
        emit dataChanged();
    }
}

void DataPanel::showAnalysis()
{
    QString t = currentTable();
    if (!m_db || t.isEmpty()) { m_analysis->setHtml(tr("<p>Select a table.</p>")); return; }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    TableAnalysis a = Analyzer::analyze(*m_db, t);
    QApplication::restoreOverrideCursor();
    m_analysis->document()->setDefaultStyleSheet(ReportBuilder::css());
    m_analysis->setHtml(Analyzer::htmlForTable(a));
}

void DataPanel::fullReport()
{
    if (!m_db || !m_db->isOpen()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    ReportBuilder r(m_db);
    r.setTitle(tr("Data analysis report"));
    QString t = currentTable();
    r.fullAnalysis(t.isEmpty() ? QStringList() : QStringList() << t, true);
    QApplication::restoreOverrideCursor();
    ReportWindow *w = new ReportWindow(r, this);
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->show();
}

void DataPanel::importExcel()
{
    if (!m_db || !m_db->isOpen()) return;
    ImportDialog d(m_db, this);
    QSettings s;
    QStringList files = QFileDialog::getOpenFileNames(this, tr("Choose workbooks to import"), s.value(QStringLiteral("lastImportDir")).toString(),
                                                      tr("Spreadsheets (*.xlsx *.xlsm *.csv *.tsv *.txt);;All files (*)"));
    if (files.isEmpty()) return;
    s.setValue(QStringLiteral("lastImportDir"), QFileInfo(files.first()).absolutePath());
    d.addFiles(files);
    if (d.exec() != QDialog::Accepted) return;
    refresh();
    QStringList tables = d.importedTables();
    if (!tables.isEmpty()) selectTable(tables.first());
    emit dataChanged();
}

void DataPanel::exportTables()
{
    if (!m_db || !m_db->isOpen() || m_db->tables().isEmpty()) return;
    QStringList all = m_db->tables();
    QString which = QInputDialog::getItem(this, tr("Export to Excel"), tr("Export:"),
                                          QStringList() << tr("Current table (%1)").arg(currentTable()) << tr("All tables (one sheet each)")
                                                        << tr("Result of the SQL console query"), 0, false);
    if (which.isEmpty()) return;
    QString path = QFileDialog::getSaveFileName(this, tr("Export to Excel"), currentTable() + QStringLiteral(".xlsx"), tr("Excel workbook (*.xlsx);;CSV (*.csv)"));
    if (path.isEmpty()) return;
    QString err;
    bool ok;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (which.startsWith(tr("Result"))) {
        QString sql = m_sql->toPlainText().trimmed();
        SheetData sh = Importer::queryToSheet(*m_db, sql, QStringLiteral("Query"), &err);
        WorkbookData wb;
        wb.sheets << sh;
        ok = err.isEmpty() && Xlsx::write(path, wb, true, &err);
    } else {
        ok = Importer::exportTables(*m_db, which.startsWith(tr("All")) ? all : QStringList() << currentTable(), path, &err);
    }
    QApplication::restoreOverrideCursor();
    if (!ok) QMessageBox::warning(this, tr("Export"), err);
    else QMessageBox::information(this, tr("Export"), tr("Saved %1").arg(QDir::toNativeSeparators(path)));
}

void DataPanel::exportSource()
{
    if (!m_db) return;
    QStringList files;
    foreach (const QVariant &v, m_db->sources()) {
        QString f = v.toMap().value(QStringLiteral("file")).toString();
        if (!f.isEmpty() && !files.contains(f)) files << f;
    }
    if (files.isEmpty()) { QMessageBox::information(this, tr("Export back"), tr("No table was imported from a workbook yet.")); return; }
    bool ok = false;
    QString src = QInputDialog::getItem(this, tr("Export back to the source workbook"), tr("Workbook:"), files, 0, false, &ok);
    if (!ok) return;
    QFileInfo fi(src);
    QString path = QFileDialog::getSaveFileName(this, tr("Save updated workbook"),
                                                fi.absolutePath() + '/' + fi.completeBaseName() + QStringLiteral("_updated.xlsx"), tr("Excel workbook (*.xlsx)"));
    if (path.isEmpty()) return;
    QString err;
    if (!Importer::exportSource(*m_db, src, path, &err)) QMessageBox::warning(this, tr("Export back"), err);
    else QMessageBox::information(this, tr("Export back"), tr("Saved %1 with the same sheet names as %2.").arg(QDir::toNativeSeparators(path), fi.fileName()));
}

void DataPanel::designSheet(const QString &name)
{
    if (!m_db || !m_db->isOpen()) return;
    SheetBuilderDialog d(m_db, this, name.isEmpty() ? currentTable() : name);
    d.exec();
    refresh();
    if (!d.builtTable().isEmpty()) selectTable(d.builtTable());
    emit dataChanged();
}

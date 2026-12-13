#pragma once
#include "importer.h"
#include <QDialog>
#include <QMap>

class Database;
class QCheckBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

// Excel import wizard: several workbooks at once, choose sheets, target table names,
// header row (auto-detected, overridable), replace or append, live preview.
class ImportDialog : public QDialog {
    Q_OBJECT
public:
    ImportDialog(Database *db, QWidget *parent = 0);
    void addFiles(const QStringList &paths);
    QList<ImportResult> results() const { return m_results; }
    QStringList importedTables() const;

public slots:
    void accept() override;

private slots:
    void browse();
    void onCurrentChanged();
    void onItemChanged(QTreeWidgetItem *item, int column);

private:
    const SheetData *sheetFor(QTreeWidgetItem *item) const;
    void showPreview(const SheetData *sheet, int headerRow);

    Database *m_db;
    QMap<QString, WorkbookData> m_books;   // file -> data
    QTreeWidget *m_tree;
    QTableWidget *m_preview;
    QLabel *m_info;
    QRadioButton *m_replace;
    QRadioButton *m_append;
    QLineEdit *m_prefix;
    QList<ImportResult> m_results;
    bool m_updating = false;
};

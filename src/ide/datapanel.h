#pragma once
#include <QWidget>

class Database;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSqlTableModel;
class QTabWidget;
class QTableView;
class QTableWidget;
class QTextBrowser;

// Data workspace: the project's SQLite tables (imported from Excel), browse/edit rows,
// SQL console, per-table analysis with recommendations, sources, Excel import/export.
class DataPanel : public QWidget {
    Q_OBJECT
public:
    explicit DataPanel(QWidget *parent = 0);
    void setDatabase(Database *db);
    QString currentTable() const;
    void selectTable(const QString &table);

public slots:
    void refresh();
    void importExcel();
    void exportTables();
    void exportSource();
    void showAnalysis();
    void fullReport();
    void designSheet(const QString &name = QString());   // custom sheet builder

signals:
    void dataChanged();

private slots:
    void tableChosen();
    void runSql();
    void applyFilter();
    void addRow();
    void deleteRows();
    void dropTable();
    void renameTable();

private:
    void showResult(const QStringList &cols, const QVector<QVariantList> &rows);

    Database *m_db = 0;
    QListWidget *m_tables;
    QTabWidget *m_tabs;
    QTableView *m_view;
    QSqlTableModel *m_model = 0;
    QLineEdit *m_filter;
    QLabel *m_status;
    QPlainTextEdit *m_sql;
    QTableWidget *m_result;
    QLabel *m_sqlStatus;
    QTextBrowser *m_analysis;
    QTableWidget *m_sources;
};

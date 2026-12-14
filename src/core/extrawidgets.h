#pragma once
// Additional widgets: Spreadsheet (Excel sheets shown directly), Pivot Table, Tree View,
// Gauge, Toggle Switch, File Picker and Hyperlink.
#include "xlsx.h"
#include <QCheckBox>
#include <QLabel>
#include <QTableWidget>
#include <QTreeWidget>
#include <QWidget>

class QLineEdit;
class QTabWidget;
class QToolButton;
class Database;

// One tab per worksheet; many files can be shown together (filePath "a.xlsx;b.xlsx;c.csv").
// Merged cells are shown as spans, numbers/dates keep their type, cells can be edited and the
// whole workbook saved back to .xlsx or sent to SQLite.
class SpreadsheetWidget : public QWidget {
    Q_OBJECT
public:
    explicit SpreadsheetWidget(QWidget *parent = 0);

    bool load(const QStringList &paths, const QStringList &onlySheets = QStringList(), QString *error = 0);
    void loadWorkbook(const WorkbookData &wb, const QString &fileLabel = QString());
    void clearSheets();
    QStringList files() const { return m_files; }

    int sheetCount() const;
    QStringList sheetNames() const;          // "Sheet" or "file.xlsx/Sheet" when several files are shown
    int currentSheet() const;
    void setCurrentSheet(int index);
    int sheetIndex(const QVariant &nameOrIndex) const;   // -1 when unknown
    QString sheetFile(int index) const;
    QString sheetName(int index) const;      // the worksheet's own name

    int rowCount(int sheet) const;
    int columnCount(int sheet) const;
    QVariant cell(int sheet, int row, int col) const;
    void setCell(int sheet, int row, int col, const QVariant &value);
    void addSheet(const QString &name, const QVector<QVariantList> &rows = QVector<QVariantList>());
    SheetData sheetData(int sheet) const;
    WorkbookData workbook() const;
    bool save(const QString &path, QString *error = 0) const;

    void setEditable(bool e);
    bool isEditable() const { return m_editable; }
    void setShowTabs(bool s);
    void setPlaceholder(const QString &text);

signals:
    void cellEdited(int sheet, int row, int col, const QVariant &value);
    void cellSelected(int sheet, int row, int col, const QVariant &value);
    void sheetChanged(int sheet, const QString &name);

private:
    QTableWidget *table(int sheet) const;
    QTableWidget *newTable(const SheetData &s);
    QTabWidget *m_tabs;
    QLabel *m_placeholder;
    QStringList m_files;
    bool m_editable = true;
    bool m_filling = false;
    struct Meta { QString file; QString sheet; };
    QList<Meta> m_meta;
};

// Cross-tab of a table: rows = rowField values, columns = columnField values, cells = aggregate(valueField).
class PivotTableWidget : public QTableWidget {
    Q_OBJECT
public:
    explicit PivotTableWidget(QWidget *parent = 0);
    // rows of (rowKey, columnKey, value)
    void setPivot(const QList<QVariantList> &triples, int decimals, bool totals, const QString &rowTitle);
    QVariantList pivotRows() const;          // [{rowField: key, col1: v, ...}, ...]
signals:
    void cellPicked(const QString &rowKey, const QString &columnKey, const QVariant &value);
};

// Hierarchy built from group columns (e.g. Region > Rep) with row counts, or from "A/B/C" item paths.
class TreeViewWidget : public QTreeWidget {
    Q_OBJECT
public:
    explicit TreeViewWidget(QWidget *parent = 0);
    void setPaths(const QStringList &paths);                    // "Europe/France/Paris"
    void setGroups(const QList<QVariantList> &rows, int levels, bool showCounts, const QString &valueTitle);
    QString selectedPath() const;
signals:
    void pathSelected(const QString &path);
};

class GaugeWidget : public QWidget {
    Q_OBJECT
public:
    explicit GaugeWidget(QWidget *parent = 0);
    void setRange(double minimum, double maximum);
    void setValue(double v);
    double value() const { return m_value; }
    void setTitle(const QString &t) { m_title = t; update(); }
    QString title() const { return m_title; }
    void setSuffix(const QString &s) { m_suffix = s; update(); }
    void setAccent(const QColor &c) { m_accent = c; update(); }
    void setDecimals(int d) { m_decimals = d; update(); }
signals:
    void clicked();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override { emit clicked(); }
private:
    double m_min = 0, m_max = 100, m_value = 0;
    int m_decimals = 0;
    QString m_title, m_suffix;
    QColor m_accent = QColor(0x2E, 0x86, 0xDE);
};

class ToggleSwitch : public QCheckBox {
    Q_OBJECT
public:
    explicit ToggleSwitch(QWidget *parent = 0);
    QSize sizeHint() const override;
    void setAccent(const QColor &c) { m_accent = c; update(); }
protected:
    void paintEvent(QPaintEvent *) override;
    bool hitButton(const QPoint &) const override { return true; }
private:
    QColor m_accent = QColor(0x2F, 0x6B, 0xED);
};

// Line edit + browse button. mode: open, openMany, save, folder. Several files are joined with ';'.
class FilePicker : public QWidget {
    Q_OBJECT
public:
    explicit FilePicker(QWidget *parent = 0);
    QString path() const;
    void setPath(const QString &p);
    void setMode(const QString &m) { m_mode = m; }
    void setFilter(const QString &f) { m_filter = f; }
    void setPlaceholder(const QString &p);
    void setButtonText(const QString &t);
    QLineEdit *lineEdit() const { return m_edit; }
signals:
    void pathChanged(const QString &path);
    void picked(const QString &path);
public slots:
    void browse();
private:
    QLineEdit *m_edit;
    QToolButton *m_button;
    QString m_mode = QStringLiteral("open");
    QString m_filter;
};

class HyperlinkLabel : public QLabel {
    Q_OBJECT
public:
    explicit HyperlinkLabel(QWidget *parent = 0);
    void setLink(const QString &text, const QString &url);
    QString url() const { return m_url; }
    QString linkText() const { return m_text; }
    void setOpenUrl(bool o) { m_open = o; }
signals:
    void clicked(const QString &url);
protected:
    void mousePressEvent(QMouseEvent *) override;
private:
    QString m_text, m_url;
    bool m_open = true;
};

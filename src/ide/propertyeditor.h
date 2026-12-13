#pragma once
#include "project.h"
#include <QPointer>
#include <QWidget>

class Database;
class QLabel;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

// Property sheet for the selected widget(s) or, with nothing selected, for the form.
// Typed editors: text, multi-line text, numbers, booleans, colors, choices, lists, tables,
// columns (of the bound table), SQL (with a test runner), forms, widgets and files.
// Also lists the widget's events with buttons that jump to (or create) the handler.
class PropertyEditor : public QWidget {
    Q_OBJECT
public:
    explicit PropertyEditor(QWidget *parent = 0);
    void setContext(Project *project, Database *db);
    void showItems(const QString &formName, const QStringList &ids);
    void refresh();                 // rebuild with the same target
    void updateGeometryFields();    // cheap update during drags

signals:
    void widgetPropertyChanged(const QString &key, const QVariant &value);
    void formPropertyChanged(const QString &key, const QVariant &value);
    void editHandlerRequested(const QString &widget, const QString &event);

private:
    FormModel *form() const;
    QList<WidgetItem *> items() const;
    QTreeWidgetItem *group(const QString &name);
    void addRow(QTreeWidgetItem *parent, const QString &label, QWidget *editor, const QString &tip = QString());
    QWidget *makeEditor(const QString &key, const QString &type, const QVariant &value, const QStringList &options, bool forForm);
    void emitChange(const QString &key, const QVariant &value, bool forForm);
    QStringList columnOptions() const;

    Project *m_project = 0;
    Database *m_db = 0;
    QString m_formName;
    QStringList m_ids;
    QTreeWidget *m_tree;
    QLabel *m_header;
    QHash<QString, QTreeWidgetItem *> m_groups;
    QPointer<QSpinBox> m_x, m_y, m_w, m_h;
    bool m_loading = false;
};

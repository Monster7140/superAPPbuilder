#pragma once
#include <QTreeWidget>
#include <QWidget>

class QAction;
class QLineEdit;

#define SGAB_WIDGET_MIME "application/x-sgab-widget"

class PaletteTree : public QTreeWidget {
    Q_OBJECT
public:
    explicit PaletteTree(QWidget *parent = 0);
protected:
    void startDrag(Qt::DropActions supportedActions) override;
};

// Widget toolbox: categories of widget types; drag onto a form or double-click to add.
class WidgetPalette : public QWidget {
    Q_OBJECT
public:
    explicit WidgetPalette(QWidget *parent = 0);
signals:
    void addRequested(const QString &type);
private slots:
    void filter(const QString &text);
private:
    void applyTheme();
    PaletteTree *m_tree;
    QLineEdit *m_search;
    QAction *m_searchIcon = 0;
};

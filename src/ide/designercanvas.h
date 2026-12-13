#pragma once
#include "project.h"
#include <QHash>
#include <QPointer>
#include <QScrollArea>

class Database;
class DataBinder;
class FormSurface;
class SelectionOverlay;
class DesignerPage;

// WYSIWYG form designer. Shows the real widgets (inert, with live data preview from SQLite)
// and lets the user select (click, Ctrl+click, rubber band), move, resize (8 handles), snap to
// grid, align, reorder, copy/paste, drop widgets from the palette and resize the form itself.
class DesignerCanvas : public QScrollArea {
    Q_OBJECT
public:
    enum AlignMode { AlignLeft, AlignRight, AlignTop, AlignBottom, AlignHCenter, AlignVCenter, SameWidth, SameHeight, SameSize,
                     DistributeH, DistributeV };

    DesignerCanvas(Project *project, const QString &formName, Database *db, QWidget *parent = 0);
    ~DesignerCanvas();

    QString formName() const { return m_formName; }
    void setFormName(const QString &name) { m_formName = name; }
    FormModel *form() const;
    Project *project() const { return m_project; }

    void rebuild();                         // recreate every preview widget
    void refreshItem(const QString &id);    // recreate one preview widget after a property change
    void refreshData();                     // re-query data previews
    void syncGeometry();                    // form size / widget geometry from the model

    QStringList selection() const { return m_selection; }
    QList<WidgetItem *> selectedItems() const;
    void setSelection(const QStringList &ids);
    void selectByName(const QString &name);
    void selectAll();

    QString addWidget(const QString &type, const QPoint &pos = QPoint(-1, -1));
    void deleteSelection();
    void copySelection();
    void cutSelection();
    void paste();
    void duplicate();
    void align(AlignMode mode);
    void bringToFront();
    void sendToBack();
    void nudge(int dx, int dy, bool resize);

    static bool clipboardHasWidgets();
    void setGridVisible(bool v);
    bool gridVisible() const { return m_grid; }
    void setSnapToGrid(bool v) { m_snap = v; }
    int gridSize() const { return m_gridSize; }

    QWidget *previewWidget(const QString &id) const { return m_previews.value(id).data(); }
    QImage grabForm();                      // screenshot of the form preview

signals:
    void selectionChanged();
    void changed();                         // a completed edit (undo checkpoint)
    void geometryChanging();                // live during drag
    void editHandlerRequested(const QString &widget, const QString &event);
    void formResized();

protected:
    void keyPressEvent(QKeyEvent *e) override;

private:
    friend class FormSurface;
    friend class SelectionOverlay;
    friend class DesignerPage;

    enum Mode { None, Moving, Resizing, Rubber, FormResize };

    QWidget *createPreview(const WidgetItem &item);
    void restack();
    WidgetItem *itemAt(const QPoint &pos) const;
    int handleAt(const QPoint &pos) const;          // 0..7 or -1
    static QRect handleRect(const QRect &r, int handle);
    int snap(int v) const;
    void setItemGeometry(WidgetItem *item, const QRect &r);
    void contextMenu(const QPoint &surfacePos, const QPoint &globalPos);
    void pasteItems(const QList<WidgetItem> &items, int offset);

    // mouse handling (surface coordinates)
    void surfacePress(QMouseEvent *e);
    void surfaceMove(QMouseEvent *e);
    void surfaceRelease(QMouseEvent *e);
    void surfaceDoubleClick(QMouseEvent *e);

    Project *m_project;
    QString m_formName;
    Database *m_db;
    DataBinder *m_binder = 0;
    DesignerPage *m_page;
    FormSurface *m_surface;
    SelectionOverlay *m_overlay;
    QHash<QString, QPointer<QWidget> > m_previews;   // id -> preview widget
    QStringList m_selection;                          // ids, first = primary

    Mode m_mode = None;
    QPoint m_pressPos;
    int m_handle = -1;
    QHash<QString, QRect> m_startGeom;                 // ids being moved / resized
    QRect m_rubber;
    QStringList m_rubberBase;
    bool m_dirty = false;
    bool m_grid = true;
    bool m_snap = true;
    int m_gridSize = 8;
    QSize m_formStartSize;
};

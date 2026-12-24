#pragma once
#include "designerruler.h"
#include "project.h"
#include <QHash>
#include <QLineF>
#include <QPointer>
#include <QScrollArea>

class Database;
class DataBinder;
class FormSurface;
class SelectionOverlay;
class DesignerPage;
class QMenu;
class QToolButton;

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

    // rulers, guide lines and measuring (rulers are off until setRulersVisible)
    void setRulersVisible(bool v);          // hiding the rulers hides the guides too
    bool rulersVisible() const { return m_rulers; }
    void setRulerUnit(RulerUnit::Unit u);
    RulerUnit::Unit rulerUnit() const { return m_unit; }
    void setSnapToGuides(bool v);
    bool snapToGuides() const { return m_snapGuides; }
    void setMeasuring(bool v);              // drag on the form to measure instead of selecting
    bool measuring() const { return m_measuring; }
    QLineF measuredLine() const { return m_measure; }
    QList<int> guides(Qt::Orientation ruler) const;   // Horizontal: x of the vertical lines
    void addGuide(Qt::Orientation ruler, int pos);
    void clearGuides();
    static QColor guideColor() { return QColor(0xE0, 0x3E, 0x9A); }

    QWidget *previewWidget(const QString &id) const { return m_previews.value(id).data(); }
    QImage grabForm();                      // screenshot of the form preview

signals:
    void selectionChanged();
    void changed();                         // a completed edit (undo checkpoint)
    void geometryChanging();                // live during drag
    void editHandlerRequested(const QString &widget, const QString &event);
    void formResized();
    void rulersVisibleChanged(bool visible);
    void rulerUnitChanged(int unit);
    void snapToGuidesChanged(bool on);
    void measuringChanged(bool on);

protected:
    void keyPressEvent(QKeyEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    friend class FormSurface;
    friend class SelectionOverlay;
    friend class DesignerPage;
    friend class DesignerRuler;

    enum Mode { None, Moving, Resizing, Rubber, FormResize, GuideDrag, Measuring };

    QWidget *createPreview(const WidgetItem &item);
    void restack();
    WidgetItem *itemAt(const QPoint &pos) const;
    int handleAt(const QPoint &pos) const;          // 0..7 or -1
    static QRect handleRect(const QRect &r, int handle);
    int snap(int v) const;
    void setItemGeometry(WidgetItem *item, const QRect &r);
    void contextMenu(const QPoint &surfacePos, const QPoint &globalPos);
    void pasteItems(const QList<WidgetItem> &items, int offset);

    // rulers (positions are form pixels along the ruler)
    void layoutRulers();
    void updateRulers();
    int rulerOrigin(Qt::Orientation ruler) const;      // where 0 of the form is on the ruler
    bool rulerSpan(Qt::Orientation ruler, int *from, int *to) const;   // selection or measured part
    bool rulerCursor(Qt::Orientation ruler, int *pos) const;
    QPoint toSurface(const QWidget *from, const QPoint &pos) const;
    void trackCursor(const QPoint &surfacePos);
    void clearCursor();
    QList<int> *guideList(Qt::Orientation ruler) const;
    int guideAt(Qt::Orientation ruler, int pos, int tolerance) const;  // index or -1
    void beginGuideDrag(Qt::Orientation ruler, int index);             // -1: a new guide
    void dragGuide(const QPoint &surfacePos, Qt::KeyboardModifiers mods);
    void endGuideDrag();
    void cancelGuideDrag();
    void removeGuide(Qt::Orientation ruler, int index);
    void askGuidePosition(Qt::Orientation ruler, int index, int pos);
    void rulerMenu(Qt::Orientation ruler, int pos, const QPoint &globalPos);
    void fillRulerMenu(QMenu *menu);
    bool guideOffset(Qt::Orientation ruler, const QList<int> &edges, int *offset) const;
    int snapEdge(Qt::Orientation ruler, int v) const;  // to a guide, else to the grid
    QPoint measurePoint(const QPoint &pos, Qt::KeyboardModifiers mods) const;
    QString lengthText(double px) const;               // number in the ruler unit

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

    DesignerRuler *m_rulerTop = 0;
    DesignerRuler *m_rulerLeft = 0;
    QToolButton *m_rulerCorner = 0;                    // shows the unit, opens the ruler menu
    bool m_rulers = false;
    RulerUnit::Unit m_unit = RulerUnit::Pixels;
    bool m_snapGuides = true;
    bool m_hasCursor = false;
    QPoint m_cursor;
    Qt::Orientation m_guideRuler = Qt::Horizontal;     // the guide being dragged
    int m_guideIndex = -1;                             // -1 while it is off the form
    QList<int> m_guideStart;                           // the guides before the drag
    int m_guideGrabbed = -1;                           // its index in m_guideStart, -1 for a new one
    bool m_measuring = false;
    QLineF m_measure;                                  // null when nothing is measured
};

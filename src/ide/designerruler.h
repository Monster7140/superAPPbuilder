#pragma once
#include <QList>
#include <QString>
#include <QWidget>

class DesignerCanvas;

// Units of the designer rulers. Forms are laid out in pixels; the other units use the standard
// 96 pixels per inch, so 1 in = 96 px, 1 cm = 37.8 px and 1 pt = 1.33 px.
class RulerUnit {
public:
    enum Unit { Pixels, Millimeters, Centimeters, Inches, Points };
    struct Scale { double major; int divisions; };      // labelled step (in units) and ticks per step

    static QList<Unit> all();
    static QString symbol(Unit u);                      // px, mm, cm, in, pt (also the saved setting)
    static QString label(Unit u);                       // "Millimeters (mm)"
    static Unit fromSymbol(const QString &s);           // Pixels when unknown
    static double pixelsPerUnit(Unit u);
    static int decimals(Unit u);
    static Scale scale(Unit u);
    static double fromPixels(double px, Unit u) { return px / pixelsPerUnit(u); }
    static int toPixels(double value, Unit u) { return qRound(value * pixelsPerUnit(u)); }
    static QString number(double px, Unit u);           // "24", "6.35"
    static int nearestTick(int px, Unit u);             // the closest tick of the ruler, in pixels
};

// One ruler along the top or the left edge of the designer. 0 is the corner of the form. It marks
// the form, the selection and the mouse. Dragging from the top ruler pulls down a horizontal guide,
// from the left ruler a vertical one; the markers on a ruler move the guides that cross it.
class DesignerRuler : public QWidget {
    Q_OBJECT
public:
    static const int Thickness = 22;

    DesignerRuler(Qt::Orientation o, DesignerCanvas *canvas);
    Qt::Orientation orientation() const { return m_o; }

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void leaveEvent(QEvent *) override;

private:
    int formPos(const QPoint &p) const;     // position along the ruler, in form pixels
    int along(const QPoint &p) const { return m_o == Qt::Horizontal ? p.x() : p.y(); }

    Qt::Orientation m_o;
    DesignerCanvas *m_c;
};

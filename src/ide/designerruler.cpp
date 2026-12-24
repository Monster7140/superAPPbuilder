#include "designerruler.h"
#include "designercanvas.h"
#include "theme.h"

#include <cmath>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPainter>

// ---------------------------------------------------------------- units

QList<RulerUnit::Unit> RulerUnit::all()
{
    return QList<Unit>() << Pixels << Millimeters << Centimeters << Inches << Points;
}

QString RulerUnit::symbol(Unit u)
{
    switch (u) {
    case Millimeters: return QStringLiteral("mm");
    case Centimeters: return QStringLiteral("cm");
    case Inches: return QStringLiteral("in");
    case Points: return QStringLiteral("pt");
    default: return QStringLiteral("px");
    }
}

QString RulerUnit::label(Unit u)
{
    switch (u) {
    case Millimeters: return QObject::tr("Millimeters (mm)");
    case Centimeters: return QObject::tr("Centimeters (cm)");
    case Inches: return QObject::tr("Inches (in)");
    case Points: return QObject::tr("Points (pt)");
    default: return QObject::tr("Pixels (px)");
    }
}

RulerUnit::Unit RulerUnit::fromSymbol(const QString &s)
{
    foreach (Unit u, all()) if (symbol(u) == s) return u;
    return Pixels;
}

double RulerUnit::pixelsPerUnit(Unit u)
{
    switch (u) {
    case Millimeters: return 96.0 / 25.4;
    case Centimeters: return 96.0 / 2.54;
    case Inches: return 96.0;
    case Points: return 96.0 / 72.0;
    default: return 1.0;
    }
}

int RulerUnit::decimals(Unit u)
{
    switch (u) {
    case Pixels: return 0;
    case Millimeters: case Points: return 1;
    default: return 2;
    }
}

RulerUnit::Scale RulerUnit::scale(Unit u)
{
    Scale s;
    switch (u) {
    case Millimeters: s.major = 10; s.divisions = 10; break;
    case Centimeters: s.major = 1; s.divisions = 10; break;
    case Inches: s.major = 1; s.divisions = 8; break;
    case Points: s.major = 50; s.divisions = 10; break;
    default: s.major = 50; s.divisions = 10; break;
    }
    return s;
}

QString RulerUnit::number(double px, Unit u)
{
    return QString::number(fromPixels(px, u), 'f', decimals(u));
}

int RulerUnit::nearestTick(int px, Unit u)
{
    const Scale s = scale(u);
    const double tick = s.major / s.divisions * pixelsPerUnit(u);
    return qRound(qRound(px / tick) * tick);
}

// ---------------------------------------------------------------- ruler

DesignerRuler::DesignerRuler(Qt::Orientation o, DesignerCanvas *canvas) : QWidget(canvas), m_o(o), m_c(canvas)
{
    setObjectName(o == Qt::Horizontal ? QStringLiteral("rulerTop") : QStringLiteral("rulerLeft"));
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setCursor(o == Qt::Horizontal ? Qt::SplitVCursor : Qt::SplitHCursor);
    setToolTip(tr("Drag from the ruler onto the form to add a guide line; drag it off the form to remove it.\n"
                  "Double-click to add a guide at an exact position. Right-click for units and more."));
}

int DesignerRuler::formPos(const QPoint &p) const
{
    return along(p) - m_c->rulerOrigin(m_o);
}

void DesignerRuler::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool horizontal = m_o == Qt::Horizontal;
    const int length = horizontal ? width() : height();
    const QColor accent = Theme::color(QStringLiteral("accent"));
    // everything below is painted for a top ruler; the left ruler is the same picture mirrored on
    // the diagonal, only its labels are turned
    if (!horizontal) p.setTransform(QTransform(0, 1, 1, 0, 0, 0));
    p.fillRect(0, 0, length, Thickness, Theme::color(QStringLiteral("surface2")));

    const int origin = m_c->rulerOrigin(m_o);
    FormModel *f = m_c->form();
    if (f) p.fillRect(origin, 0, horizontal ? f->width : f->height, Thickness, Theme::color(QStringLiteral("surface")));

    int from = 0, to = 0;
    if (m_c->rulerSpan(m_o, &from, &to)) {
        QColor band = accent;
        band.setAlpha(60);
        p.fillRect(origin + from, 0, qMax(1, to - from), Thickness, band);
        p.fillRect(origin + from, 0, 1, Thickness, accent);
        p.fillRect(origin + to, 0, 1, Thickness, accent);
    }

    const RulerUnit::Unit unit = m_c->rulerUnit();
    const RulerUnit::Scale s = RulerUnit::scale(unit);
    const double tick = s.major / s.divisions * RulerUnit::pixelsPerUnit(unit);
    QFont fnt = font();
    fnt.setPixelSize(10);
    p.setFont(fnt);
    const QFontMetrics fm(fnt);
    // one labelled step earlier, so a label that starts left of the visible part is still painted
    const int first = int(std::floor(-origin / tick)) - s.divisions;
    const int last = int(std::ceil((length - origin) / tick));
    for (int i = first; i <= last; ++i) {
        const int x = origin + qRound(i * tick);
        const bool major = i % s.divisions == 0;
        const bool half = s.divisions % 2 == 0 && i % (s.divisions / 2) == 0;
        const int h = major ? Thickness : half ? 8 : 5;
        p.fillRect(x, Thickness - h, 1, h, Theme::color(major ? QStringLiteral("muted") : QStringLiteral("borderStrong")));
        if (!major) continue;
        const QString text = QString::number(i / s.divisions * s.major);
        p.setPen(Theme::color(QStringLiteral("muted")));
        if (horizontal) {
            p.drawText(x + 3, fm.ascent(), text);
        } else {
            // read from the bottom up, ending just below the tick
            p.save();
            p.resetTransform();
            p.translate(fm.ascent(), x + 3 + fm.boundingRect(text).width() + 1);
            p.rotate(-90);
            p.drawText(0, 0, text);
            p.restore();
        }
    }
    p.fillRect(0, Thickness - 1, length, 1, Theme::color(QStringLiteral("border")));

    // guides: a marker that can be dragged
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(DesignerCanvas::guideColor());
    foreach (int g, m_c->guides(m_o)) {
        const double x = origin + g + 0.5;
        p.drawPolygon(QPolygonF() << QPointF(x - 5, Thickness - 9) << QPointF(x + 5, Thickness - 9) << QPointF(x, Thickness - 1));
    }
    p.setRenderHint(QPainter::Antialiasing, false);

    int at = 0;
    if (m_c->rulerCursor(m_o, &at)) p.fillRect(origin + at, 0, 1, Thickness, Theme::color(QStringLiteral("danger")));
}

void DesignerRuler::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    const int marker = m_c->guideAt(m_o, formPos(e->pos()), 5);
    if (marker >= 0) m_c->beginGuideDrag(m_o, marker);
    else m_c->beginGuideDrag(m_o == Qt::Horizontal ? Qt::Vertical : Qt::Horizontal, -1);
}

void DesignerRuler::mouseMoveEvent(QMouseEvent *e)
{
    const QPoint surfacePos = m_c->toSurface(this, e->pos());
    m_c->trackCursor(surfacePos);
    if (!e->buttons()) {
        const bool marker = m_c->guideAt(m_o, formPos(e->pos()), 5) >= 0;
        setCursor(marker == (m_o == Qt::Horizontal) ? Qt::SplitHCursor : Qt::SplitVCursor);
    }
    m_c->dragGuide(surfacePos, e->modifiers());
}

void DesignerRuler::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) m_c->endGuideDrag();
}

void DesignerRuler::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    const int pos = formPos(e->pos());
    m_c->askGuidePosition(m_o, m_c->guideAt(m_o, pos, 5), pos);
}

void DesignerRuler::contextMenuEvent(QContextMenuEvent *e)
{
    m_c->rulerMenu(m_o, formPos(e->pos()), e->globalPos());
}

void DesignerRuler::leaveEvent(QEvent *)
{
    m_c->clearCursor();
}

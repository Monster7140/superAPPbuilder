#include "icons.h"
#include "theme.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QtMath>

namespace {

const int S = 64;   // drawing size; QIcon scales down smoothly

QColor tint(const QColor &c)
{
    QColor t = c;
    t.setAlpha(Theme::isDark() ? 60 : 36);
    return t;
}

// Colours that keep their contrast on both a light and a dark tile.
QColor role(const QString &name)
{
    bool d = Theme::isDark();
    if (name == QLatin1String("blue")) return d ? QColor(0x6B, 0x9B, 0xFF) : QColor(0x2F, 0x6B, 0xED);
    if (name == QLatin1String("purple")) return d ? QColor(0xB3, 0x8B, 0xFA) : QColor(0x7C, 0x3A, 0xED);
    if (name == QLatin1String("green")) return d ? QColor(0x4C, 0xC3, 0x8A) : QColor(0x16, 0x8A, 0x4A);
    if (name == QLatin1String("teal")) return d ? QColor(0x3D, 0xD0, 0xC0) : QColor(0x0E, 0x8C, 0x80);
    if (name == QLatin1String("orange")) return d ? QColor(0xFF, 0xA0, 0x57) : QColor(0xD9, 0x5D, 0x0F);
    if (name == QLatin1String("amber")) return d ? QColor(0xF5, 0xC2, 0x4C) : QColor(0xC2, 0x81, 0x0C);
    return Theme::color(QStringLiteral("muted"));
}

QPixmap tile(const QColor &c, bool solid = false)
{
    QPixmap pm(S, S);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(solid ? c : tint(c));
    p.drawRoundedRect(QRectF(3, 3, S - 6, S - 6), 14, 14);
    return pm;
}

QPen pen(const QColor &c, qreal w = 4.2)
{
    QPen pn(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    return pn;
}

void arrowHead(QPainter &p, QPointF tip, qreal angleDeg)
{
    qreal a = qDegreesToRadians(angleDeg);
    for (int s = -1; s <= 1; s += 2) {
        qreal b = a + s * qDegreesToRadians(40.0);
        p.drawLine(tip, tip - QPointF(qCos(b) * 9, qSin(b) * 9));
    }
}

} // namespace

QIcon Icons::letters(const QString &text, const QColor &color)
{
    QPixmap pm = tile(color);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    QFont f = QApplication::font();
    f.setBold(true);
    f.setPixelSize(text.size() > 2 ? 19 : (text.size() > 1 ? 24 : 32));
    p.setFont(f);
    p.setPen(color);
    p.drawText(QRect(0, 0, S, S), Qt::AlignCenter, text);
    p.end();
    return QIcon(pm);
}

QIcon Icons::get(const QString &name)
{
    if (name == QLatin1String("ai")) return letters(QStringLiteral("AI"), role(QStringLiteral("purple")));
    if (name == QLatin1String("assistant")) return letters(QStringLiteral("AI"), role(QStringLiteral("teal")));
    if (name == QLatin1String("excel")) return letters(QStringLiteral("X"), role(QStringLiteral("green")));
    if (name == QLatin1String("macros")) return letters(QStringLiteral("M"), role(QStringLiteral("green")));
    if (name == QLatin1String("exe")) return letters(QStringLiteral("EXE"), role(QStringLiteral("orange")));
    if (name == QLatin1String("app")) {
        QPixmap pm = tile(QColor(0x2F, 0x6B, 0xED), true);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        QFont f = QApplication::font();
        f.setBold(true);
        f.setPixelSize(34);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRect(0, 0, S, S), Qt::AlignCenter, QStringLiteral("S"));
        return QIcon(pm);
    }

    QColor c = role(QStringLiteral("neutral"));
    if (name == QLatin1String("addform") || name == QLatin1String("designer") || name == QLatin1String("form")) c = role(QStringLiteral("blue"));
    else if (name == QLatin1String("data")) c = role(QStringLiteral("purple"));
    else if (name == QLatin1String("check")) c = role(QStringLiteral("teal"));
    else if (name == QLatin1String("run")) c = role(QStringLiteral("green"));
    else if (name == QLatin1String("sun") || name == QLatin1String("moon")) c = role(QStringLiteral("amber"));

    bool solid = name == QLatin1String("run");
    QPixmap pm = tile(c, solid);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen(c));

    if (name == QLatin1String("new")) {
        QPainterPath page;
        page.moveTo(21, 15); page.lineTo(36, 15); page.lineTo(44, 23); page.lineTo(44, 49); page.lineTo(21, 49); page.closeSubpath();
        p.drawPath(page);
        p.drawLine(QPointF(36, 15), QPointF(36, 23)); p.drawLine(QPointF(36, 23), QPointF(44, 23));
        p.drawLine(QPointF(32.5, 31), QPointF(32.5, 42)); p.drawLine(QPointF(27, 36.5), QPointF(38, 36.5));
    } else if (name == QLatin1String("open")) {
        QPainterPath f;
        f.moveTo(15, 22); f.lineTo(26, 22); f.lineTo(30, 26); f.lineTo(49, 26); f.lineTo(49, 46); f.lineTo(15, 46); f.closeSubpath();
        p.drawPath(f);
        p.drawLine(QPointF(15, 32), QPointF(49, 32));
    } else if (name == QLatin1String("save")) {
        p.drawRoundedRect(QRectF(16, 16, 32, 32), 4, 4);
        p.drawRect(QRectF(23, 16, 15, 9));
        p.drawRoundedRect(QRectF(22, 34, 20, 14), 2, 2);
    } else if (name == QLatin1String("undo") || name == QLatin1String("redo")) {
        if (name == QLatin1String("redo")) { p.translate(S, 0); p.scale(-1, 1); }
        QPainterPath a;
        a.moveTo(45, 45);
        a.cubicTo(45, 30, 36, 25, 19, 27);
        p.drawPath(a);
        arrowHead(p, QPointF(18, 27), -5);
    } else if (name == QLatin1String("addform") || name == QLatin1String("designer") || name == QLatin1String("form")) {
        p.drawRoundedRect(QRectF(14, 16, 36, 32), 4, 4);
        p.drawLine(QPointF(14, 25), QPointF(50, 25));
        if (name == QLatin1String("addform")) {
            p.drawLine(QPointF(32, 30), QPointF(32, 43)); p.drawLine(QPointF(25.5, 36.5), QPointF(38.5, 36.5));
        } else {
            p.drawLine(QPointF(21, 33), QPointF(34, 33)); p.drawLine(QPointF(21, 40), QPointF(43, 40));
        }
    } else if (name == QLatin1String("data")) {
        p.drawEllipse(QRectF(17, 14, 30, 10));
        p.drawLine(QPointF(17, 19), QPointF(17, 45)); p.drawLine(QPointF(47, 19), QPointF(47, 45));
        p.drawArc(QRectF(17, 26, 30, 10), 180 * 16, 180 * 16);
        p.drawArc(QRectF(17, 40, 30, 10), 180 * 16, 180 * 16);
    } else if (name == QLatin1String("check")) {
        p.drawEllipse(QRectF(16, 16, 32, 32));
        p.drawPolyline(QPolygonF() << QPointF(24, 32.5) << QPointF(30, 38.5) << QPointF(40.5, 26.5));
    } else if (name == QLatin1String("run")) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        QPainterPath t;
        t.moveTo(25, 19); t.lineTo(46, 32); t.lineTo(25, 45); t.closeSubpath();
        p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(t);
    } else if (name == QLatin1String("sun")) {
        p.drawEllipse(QPointF(32, 32), 7.5, 7.5);
        for (int i = 0; i < 8; ++i) {
            qreal a = qDegreesToRadians(i * 45.0);
            p.drawLine(QPointF(32 + qCos(a) * 13, 32 + qSin(a) * 13), QPointF(32 + qCos(a) * 18, 32 + qSin(a) * 18));
        }
    } else if (name == QLatin1String("moon")) {
        QPainterPath full, cut;
        full.addEllipse(QPointF(31, 33), 15, 15);
        cut.addEllipse(QPointF(40, 25), 13, 13);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawPath(full.subtracted(cut));
    }
    p.end();
    return QIcon(pm);
}

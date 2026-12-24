#ifndef SGAB_ICONSET_H
#define SGAB_ICONSET_H

#include <QColor>
#include <QIcon>
#include <QPainterPath>
#include <QPixmap>
#include <QStringList>

class QPainter;
class QWidget;

// The built-in line icons (Lucide, ISC licence): about 400 modern 24x24 outline icons used by
// the builder's own interface and by the Icon, Button, Alert, App Bar... widgets of user apps.
// They are vector paths, so they stay sharp at any size and DPI and take any colour.
namespace IconSet {
QStringList names();                                  // sorted
bool has(const QString &name);
QString resolve(const QString &name);                 // "home" -> "house", "" when unknown
QPainterPath path(const QString &name);               // in a 24 x 24 box
void paint(QPainter *p, const QString &name, const QRectF &rect, const QColor &color, qreal strokeWidth = 2.0);
QPixmap pixmap(const QString &name, const QColor &color, int size, qreal strokeWidth = 2.0, qreal devicePixelRatio = 1.0);
// An icon drawn at whatever size it is shown; disabled state is drawn faded.
QIcon icon(const QString &name, const QColor &color, qreal strokeWidth = 2.0);
// For push buttons: the icon at the left of a slightly wider pixmap, so text keeps a gap.
QIcon buttonIcon(const QString &name, const QColor &color, int size = 16, int gap = 6);
// An icon on a soft rounded tile of the colour (palette entries, list rows).
// Gives the tool buttons inside w whose "sgabIcon" property names an icon that icon in a new colour,
// so tool bars stay readable when the style sheet or the light / dark mode changes.
void tint(QWidget *w, const QColor &color);
QIcon tileIcon(const QString &name, const QColor &color, bool solid = false);
}

#endif

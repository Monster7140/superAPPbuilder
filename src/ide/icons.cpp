#include "icons.h"
#include "theme.h"
#include "iconset.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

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

QString Icons::lucideName(const QString &name)
{
    static const char *map[][2] = {
        {"new", "file-plus"}, {"open", "folder-open"}, {"save", "save"}, {"undo", "undo-2"}, {"redo", "redo-2"},
        {"addform", "app-window"}, {"ai", "wand-sparkles"}, {"excel", "file-spreadsheet"}, {"check", "circle-check"},
        {"macros", "square-terminal"}, {"run", "play"}, {"play", "play"}, {"exe", "package"}, {"sun", "sun"}, {"moon", "moon"},
        {"designer", "layout-dashboard"}, {"data", "database"}, {"assistant", "sparkles"}, {"form", "app-window"},
        {"widgets", "component"}, {"objects", "layers"}, {"properties", "sliders-horizontal"}, {"output", "square-terminal"},
        {"immediate", "terminal"}, {"settings", "settings"}, {"search", "search"}, {"help", "circle-question-mark"},
        {"export", "upload"}, {"import", "download"}, {"report", "file-text"}, {"sheet", "sheet"}, {"code", "code-xml"},
        {"layout", "layout-template"}, {"plus", "plus"}, {"trash", "trash"}, {"theme", "palette"}, {0, 0}};
    for (int i = 0; map[i][0]; ++i) if (name == QLatin1String(map[i][0])) return QLatin1String(map[i][1]);
    return IconSet::resolve(name);
}

QIcon Icons::get(const QString &name, const QColor &color)
{
    return IconSet::icon(lucideName(name), color, 2.0);
}

QIcon Icons::get(const QString &name)
{
    if (name == QLatin1String("app")) return logo();
    const bool dark = Theme::isDark();
    // neutral icons in a soft ink colour; a few carry meaning through colour
    QColor c = dark ? QColor(0xC9, 0xD0, 0xDC) : QColor(0x47, 0x54, 0x67);
    if (name == QLatin1String("ai") || name == QLatin1String("assistant")) c = role(QStringLiteral("purple"));
    else if (name == QLatin1String("run") || name == QLatin1String("play")) c = role(QStringLiteral("green"));
    else if (name == QLatin1String("excel")) c = role(QStringLiteral("green"));
    else if (name == QLatin1String("sun") || name == QLatin1String("moon")) c = role(QStringLiteral("amber"));
    return IconSet::icon(lucideName(name), c, 2.0);
}

QIcon Icons::logo()
{
    QPixmap pm(S * 2, S * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient g(0, 0, S * 2, S * 2);
    g.setColorAt(0, QColor(0x4F, 0x7C, 0xFF));
    g.setColorAt(1, QColor(0x8B, 0x5C, 0xF6));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(QRectF(4, 4, S * 2 - 8, S * 2 - 8), 30, 30);
    IconSet::paint(&p, QStringLiteral("layout-template"), QRectF(30, 30, S * 2 - 60, S * 2 - 60), Qt::white, 2.2);
    p.end();
    return QIcon(pm);
}

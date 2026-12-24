#include "iconset.h"

#include <QFile>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QTextStream>
#include <QToolButton>

static void initSgabIconResources() { Q_INIT_RESOURCE(resources); }

namespace {

struct Store {
    QHash<QString, QString> data;     // name -> path data (M L C Z, absolute)
    QHash<QString, QPainterPath> cache;
    QStringList names;
    Store()
    {
        initSgabIconResources();
        QFile f(QStringLiteral(":/sgab/icons/lucide.txt"));
        if (!f.open(QIODevice::ReadOnly)) return;
        QTextStream ts(&f);
        while (!ts.atEnd()) {
            const QString line = ts.readLine();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            int tab = line.indexOf(QLatin1Char('\t'));
            if (tab <= 0) continue;
            data.insert(line.left(tab), line.mid(tab + 1));
            names << line.left(tab);
        }
        names.sort();
    }
};

Store &store()
{
    static Store s;
    return s;
}

QPainterPath parse(const QString &d)
{
    QPainterPath p;
    const QChar *c = d.constData();
    const int n = d.size();
    int i = 0;
    auto number = [&](bool *ok) -> qreal {
        while (i < n && (c[i] == QLatin1Char(' ') || c[i] == QLatin1Char(','))) ++i;
        int s = i;
        if (i < n && (c[i] == QLatin1Char('-') || c[i] == QLatin1Char('+'))) ++i;
        while (i < n && (c[i].isDigit() || c[i] == QLatin1Char('.') || c[i] == QLatin1Char('e'))) ++i;
        *ok = i > s;
        return QString(c + s, i - s).toDouble();
    };
    QChar cmd;
    while (i < n) {
        if (c[i].isLetter()) { cmd = c[i]; ++i; }
        bool ok = true;
        if (cmd == QLatin1Char('Z')) { p.closeSubpath(); while (i < n && !c[i].isLetter()) ++i; continue; }
        if (cmd == QLatin1Char('M') || cmd == QLatin1Char('L')) {
            qreal x = number(&ok), y = number(&ok);
            if (!ok) break;
            if (cmd == QLatin1Char('M')) p.moveTo(x, y); else p.lineTo(x, y);
        } else if (cmd == QLatin1Char('C')) {
            qreal v[6];
            for (int k = 0; k < 6; ++k) v[k] = number(&ok);
            if (!ok) break;
            p.cubicTo(v[0], v[1], v[2], v[3], v[4], v[5]);
        } else {
            break;
        }
    }
    return p;
}

class LineIconEngine : public QIconEngine {
public:
    LineIconEngine(const QString &name, const QColor &color, qreal stroke, bool tile, bool solid)
        : m_name(name), m_color(color), m_stroke(stroke), m_tile(tile), m_solid(solid) {}
    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        QColor c = m_color;
        if (mode == QIcon::Disabled) c.setAlphaF(c.alphaF() * 0.38);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        QRectF r(rect);
        if (m_tile) {
            QColor bg = c;
            bg.setAlphaF(m_solid ? c.alphaF() : c.alphaF() * 0.14);
            p->setPen(Qt::NoPen);
            p->setBrush(bg);
            qreal rad = r.width() * 0.26;
            p->drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), rad, rad);
            r = r.adjusted(r.width() * 0.2, r.height() * 0.2, -r.width() * 0.2, -r.height() * 0.2);
            if (m_solid) c = Qt::white;
        }
        IconSet::paint(p, m_name, r, c, m_stroke);
        p->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }
    QIconEngine *clone() const override { return new LineIconEngine(m_name, m_color, m_stroke, m_tile, m_solid); }
private:
    QString m_name;
    QColor m_color;
    qreal m_stroke;
    bool m_tile, m_solid;
};

} // namespace

QStringList IconSet::names() { return store().names; }

bool IconSet::has(const QString &name) { return store().data.contains(name); }

QString IconSet::resolve(const QString &nameIn)
{
    QString name = nameIn.trimmed().toLower();
    name.replace(QLatin1Char(' '), QLatin1Char('-')).replace(QLatin1Char('_'), QLatin1Char('-'));
    if (name.isEmpty()) return QString();
    if (has(name)) return name;
    static const char *alias[][2] = {
        {"home", "house"}, {"filter", "funnel"}, {"delete", "trash"}, {"remove", "trash"}, {"edit", "pencil"}, {"add", "plus"},
        {"close", "x"}, {"cancel", "x"}, {"ok", "check"}, {"done", "check"}, {"warning", "triangle-exclamation-point"},
        {"alert", "circle-exclamation-point"}, {"error", "circle-x"}, {"help", "circle-question-mark"}, {"question", "circle-question-mark"},
        {"success", "circle-check"}, {"person", "user"}, {"people", "users"}, {"customer", "user"}, {"customers", "users"},
        {"email", "mail"}, {"envelope", "mail"}, {"chart", "chart-column"}, {"bar-chart", "chart-column"}, {"pie-chart", "chart-pie"},
        {"line-chart", "chart-line"}, {"money", "banknote"}, {"cash", "banknote"}, {"dollar", "dollar-sign"}, {"cart", "shopping-cart"},
        {"settings", "settings"}, {"gear", "settings"}, {"options", "sliders-horizontal"}, {"refresh", "refresh-cw"}, {"reload", "refresh-cw"},
        {"sync", "refresh-cw"}, {"excel", "file-spreadsheet"}, {"spreadsheet", "file-spreadsheet"}, {"report", "file-text"},
        {"document", "file-text"}, {"doc", "file-text"}, {"time", "clock"}, {"date", "calendar"}, {"location", "map-pin"},
        {"place", "map-pin"}, {"address", "map-pin"}, {"favorite", "heart"}, {"like", "thumbs-up"}, {"phone-call", "phone"},
        {"call", "phone"}, {"chat", "message-circle"}, {"message", "message-square"}, {"notification", "bell"}, {"notifications", "bell"},
        {"logout", "log-out"}, {"login", "log-in"}, {"sign-out", "log-out"}, {"sign-in", "log-in"}, {"product", "package"},
        {"products", "package"}, {"order", "receipt"}, {"orders", "receipt"}, {"invoice", "receipt"}, {"stock", "boxes"},
        {"inventory", "warehouse"}, {"dashboard", "layout-dashboard"}, {"menu", "menu"}, {"more", "ellipsis"}, {"next", "chevron-right"},
        {"previous", "chevron-left"}, {"back", "arrow-left"}, {"forward", "arrow-right"}, {"up", "arrow-up"}, {"down", "arrow-down"},
        {"info", "info"}, {"information", "info"}, {"magic", "wand-sparkles"}, {"ai", "sparkles"}, {"run", "play"}, {"start", "play"},
        {"stop", "circle-stop"}, {"export", "upload"}, {"import", "download"}, {"print", "printer"}, {"photo", "image"},
        {"picture", "image"}, {"secure", "lock"}, {"unlock", "lock-open"}, {"trend-up", "trending-up"}, {"trend-down", "trending-down"},
        {"growth", "trending-up"}, {"sales", "chart-line"}, {"revenue", "circle-dollar-sign"}, {"target", "target"}, {"goal", "target"},
        {"company", "building"}, {"office", "building"}, {"team", "users"}, {"admin", "shield"}, {"security", "shield-check"},
        {0, 0}};
    for (int i = 0; alias[i][0]; ++i) if (name == QLatin1String(alias[i][0]) && has(QLatin1String(alias[i][1]))) return QLatin1String(alias[i][1]);
    // "users-icon", "icon-user"
    QString bare = name;
    bare.remove(QStringLiteral("-icon")).remove(QStringLiteral("icon-"));
    if (has(bare)) return bare;
    return QString();
}

QPainterPath IconSet::path(const QString &nameIn)
{
    Store &s = store();
    const QString name = has(nameIn) ? nameIn : resolve(nameIn);
    if (name.isEmpty()) return QPainterPath();
    QHash<QString, QPainterPath>::const_iterator it = s.cache.constFind(name);
    if (it != s.cache.constEnd()) return it.value();
    QPainterPath p = parse(s.data.value(name));
    s.cache.insert(name, p);
    return p;
}

void IconSet::paint(QPainter *p, const QString &name, const QRectF &rect, const QColor &color, qreal strokeWidth)
{
    QPainterPath path = IconSet::path(name);
    if (path.isEmpty() || rect.isEmpty()) return;
    qreal side = qMin(rect.width(), rect.height());
    qreal k = side / 24.0;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->translate(rect.center().x() - side / 2, rect.center().y() - side / 2);
    p->scale(k, k);
    // thinner lines on big icons look better; keep at least ~1.1 px on small ones
    qreal w = strokeWidth;
    if (side * strokeWidth / 24.0 < 1.1) w = 1.1 / k;
    QPen pen(color, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
    p->restore();
}

QPixmap IconSet::pixmap(const QString &name, const QColor &color, int size, qreal strokeWidth, qreal dpr)
{
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    paint(&p, name, QRectF(0, 0, size * dpr, size * dpr), color, strokeWidth);
    p.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QIcon IconSet::icon(const QString &name, const QColor &color, qreal strokeWidth)
{
    return QIcon(new LineIconEngine(name, color, strokeWidth, false, false));
}

QIcon IconSet::tileIcon(const QString &name, const QColor &color, bool solid)
{
    return QIcon(new LineIconEngine(name, color, 2.2, true, solid));
}

QIcon IconSet::buttonIcon(const QString &name, const QColor &color, int size, int gap)
{
    QIcon icon;
    for (int k = 1; k <= 2; ++k) {
        QPixmap pm((size + gap) * k, size * k);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, name, QRectF(0, 0, size * k, size * k), color, 2.0);
        p.end();
        pm.setDevicePixelRatio(k);
        icon.addPixmap(pm);
    }
    return icon;
}

void IconSet::tint(QWidget *w, const QColor &color)
{
    if (w->property("sgabTint").value<QColor>() == color) return;
    w->setProperty("sgabTint", color);
    foreach (QToolButton *b, w->findChildren<QToolButton *>()) {
        const QString name = b->property("sgabIcon").toString();
        if (!name.isEmpty()) b->setIcon(icon(name, color));
    }
}

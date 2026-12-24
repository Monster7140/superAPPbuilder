#include "qrcode.h"
#include "qr/qrcodegen.hpp"
extern "C" {
#include "qr/quirc/quirc.h"
}

#include <QHash>
#include <QLinearGradient>
#include <QMap>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QScopedPointer>
#include <QSet>
#include <QTextCodec>

#include <algorithm>
#include <cmath>

namespace Qr {

ColorMode modeFrom(const QString &name)
{
    const QString n = name.trimmed().toLower();
    return n == QLatin1String("color") || n == QLatin1String("colour") ? Color : n == QLatin1String("layers") ? Layers : BlackWhite;
}

// ================================================================ making
namespace {

const int kQuiet = 4;                 // empty squares around the code

// A layer of a three-layer code: GS 'Q' '3', its number, the checksum of the whole text (4 hex digits), its part of the text
const int kHeader = 8;
QByteArray layerHeader(int i, const QByteArray &whole)
{
    return QByteArray("\x1DQ3") + char('0' + i) + QByteArray::number(qChecksum(whole.constData(), uint(whole.size())), 16).rightJustified(4, '0');
}

qrcodegen::QrCode::Ecc eccOf(const Style &s)
{
    const QString l = s.level.trimmed().toUpper();
    if (!s.logo.isNull()) return qrcodegen::QrCode::Ecc::HIGH;      // the logo covers a part of the code
    if (l == QLatin1String("L")) return qrcodegen::QrCode::Ecc::LOW;
    if (l == QLatin1String("Q")) return qrcodegen::QrCode::Ecc::QUARTILE;
    if (l == QLatin1String("H")) return qrcodegen::QrCode::Ecc::HIGH;
    return qrcodegen::QrCode::Ecc::MEDIUM;
}

// auto: more correction where it costs no bigger code
bool boost(const Style &s) { return s.logo.isNull() && s.level.trimmed().compare(QLatin1String("auto"), Qt::CaseInsensitive) == 0; }

std::vector<qrcodegen::QrSegment> segments(const QByteArray &bytes)
{
    return std::vector<qrcodegen::QrSegment>(1, qrcodegen::QrSegment::makeBytes(std::vector<std::uint8_t>(bytes.begin(), bytes.end())));
}

void addLayer(Symbol *s, const qrcodegen::QrCode &q)
{
    s->size = q.getSize();
    s->version = q.getVersion();
    QVector<bool> m(s->size * s->size);
    for (int y = 0; y < s->size; ++y) for (int x = 0; x < s->size; ++x) m[y * s->size + x] = q.getModule(x, y);
    s->layers << m;
}

} // namespace

Symbol encode(const QString &text, const Style &styleIn, QString *error)
{
    Style style = styleIn;
    Symbol s;
    if (text.isEmpty()) { if (error) *error = QObject::tr("There is no text for the QR code."); return s; }
    const QByteArray bytes = text.toUtf8();
    try {
        if (style.mode != Layers) {
            const bool ascii = std::find(bytes.begin(), bytes.end(), '\0') == bytes.end();
            // digits and capital letters take less room
            addLayer(&s, qrcodegen::QrCode::encodeSegments(ascii ? qrcodegen::QrSegment::makeSegments(bytes.constData()) : segments(bytes),
                                                           eccOf(style), 1, 40, -1, boost(style)));
            return s;
        }
        const int part = (bytes.size() + 2) / 3;
        QList<QByteArray> parts;
        for (int i = 0; i < 3; ++i) parts << layerHeader(i, bytes) + bytes.mid(i * part, part);
        // the first part is the longest: the others get the same size
        const qrcodegen::QrCode first = qrcodegen::QrCode::encodeSegments(segments(parts.at(0)), eccOf(style), 1, 40, -1, boost(style));
        addLayer(&s, first);
        for (int i = 1; i < 3; ++i)
            addLayer(&s, qrcodegen::QrCode::encodeSegments(segments(parts.at(i)), eccOf(style), first.getVersion(), first.getVersion(), -1, boost(style)));
    } catch (const qrcodegen::data_too_long &) {
        s = Symbol();
        if (boost(style)) {                 // auto: a long text gets less correction
            style.level = QStringLiteral("L");
            return encode(text, style, error);
        }
        if (error) *error = QObject::tr("The text is too long for one QR code.");
    }
    return s;
}

namespace {

// Finder squares and alignment patterns are what a reader looks for first: they are always drawn solid.
bool isEye(int size, int x, int y) { return (x < 7 && y < 7) || (x >= size - 7 && y < 7) || (x < 7 && y >= size - 7); }

QVector<bool> solidSquares(const Symbol &s)
{
    QVector<bool> solid(s.size * s.size, false);
    if (s.version < 2) return solid;
    const int n = s.version / 7 + 2;
    const int step = s.version == 32 ? 26 : (s.version * 4 + n * 2 + 1) / (n * 2 - 2) * 2;
    QVector<int> at;
    for (int i = 0, pos = s.size - 7; i < n - 1; ++i, pos -= step) at.prepend(pos);
    at.prepend(6);
    foreach (int cy, at) foreach (int cx, at) {
        if (isEye(s.size, cx, cy)) continue;
        for (int y = cy - 2; y <= cy + 2; ++y) for (int x = cx - 2; x <= cx + 2; ++x) solid[y * s.size + x] = true;
    }
    return solid;
}

double luminance(const QColor &c)
{
    double v[3] = {c.redF(), c.greenF(), c.blueF()};
    for (int i = 0; i < 3; ++i) v[i] = v[i] <= 0.03928 ? v[i] / 12.92 : std::pow((v[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}

} // namespace

QString colorProblem(const Style &style)
{
    if (style.mode != Color) return QString();
    const double back = luminance(style.back);
    QList<QColor> inks;
    inks << style.code;
    if (style.code2.isValid()) inks << style.code2;
    if (style.eyes.isValid()) inks << style.eyes;
    bool lighter = false, darker = false;
    foreach (const QColor &c, inks) {
        const double l = luminance(c);
        if ((qMax(l, back) + 0.05) / (qMin(l, back) + 0.05) < 3.0)
            return QObject::tr("The color %1 is too close to the background: cameras may not read this code.").arg(c.name());
        (l > back ? lighter : darker) = true;
    }
    if (lighter && darker) return QObject::tr("Some colors are lighter and some darker than the background: cameras cannot read this code.");
    if (lighter) return QObject::tr("The code is lighter than its background: some phones do not read that.");
    return QString();
}

void paint(QPainter *p, const QRectF &rect, const Symbol &s, const Style &style)
{
    if (s.isNull()) return;
    const int all = s.size + 2 * kQuiet;
    // whole pixels per square keep the edges sharp
    double unit = qMin(rect.width(), rect.height()) / all;
    if (unit >= 2) unit = std::floor(unit * p->device()->devicePixelRatioF()) / p->device()->devicePixelRatioF();
    const double side = unit * all;
    const QPointF corner(std::floor(rect.center().x() - side / 2), std::floor(rect.center().y() - side / 2));
    const QPointF origin = corner + QPointF(kQuiet * unit, kQuiet * unit);
    const bool colored = style.mode == Color;
    const QColor back = colored && style.back.isValid() ? style.back : QColor(Qt::white);
    const QColor ink = colored && style.code.isValid() ? style.code : QColor(Qt::black);
    p->save();
    p->setPen(Qt::NoPen);
    p->setRenderHint(QPainter::Antialiasing, false);
    p->fillRect(QRectF(corner, QSizeF(side, side)), back);

    const bool dots = style.shape == QLatin1String("dots"), rounded = style.shape == QLatin1String("rounded");
    const QVector<bool> solid = solidSquares(s);
    const int layers = s.layers.size();
    // squares by colour: 1 ... 7 = the layers that are dark there
    QHash<int, QPainterPath> squares, round;
    for (int y = 0; y < s.size; ++y) for (int x = 0; x < s.size; ++x) {
        int k = 0;
        for (int l = 0; l < layers; ++l) if (s.dark(l, x, y)) k |= 1 << l;
        if (!k || (layers == 1 && isEye(s.size, x, y) && (rounded || dots || style.eyes.isValid()))) continue;
        const QRectF r(origin.x() + x * unit, origin.y() + y * unit, unit, unit);
        // in a layered code neighbours of other colours meet, so only its shape inside one square may change
        if (solid.at(y * s.size + x) || (!dots && !rounded) || (layers > 1 && isEye(s.size, x, y))) squares[k].addRect(r);
        else if (dots) round[k].addEllipse(r.adjusted(unit * 0.05, unit * 0.05, -unit * 0.05, -unit * 0.05));
        else round[k].addRoundedRect(r, unit * 0.35, unit * 0.35);
    }
    QBrush brush(ink);
    if (colored && style.code2.isValid()) {
        QLinearGradient g(origin, origin + QPointF(s.size * unit, s.size * unit));
        g.setColorAt(0, ink);
        g.setColorAt(1, style.code2);
        brush = QBrush(g);
    }
    for (int k = 1; k < 8; ++k) {
        const QBrush b = layers == 1 ? brush : QBrush(QColor(k & 1 ? 0 : 255, k & 2 ? 0 : 255, k & 4 ? 0 : 255));
        if (squares.contains(k)) { squares[k].setFillRule(Qt::WindingFill); p->fillPath(squares.value(k), b); }
        if (round.contains(k)) { p->setRenderHint(QPainter::Antialiasing, true); p->fillPath(round.value(k), b); p->setRenderHint(QPainter::Antialiasing, false); }
    }
    if (layers == 1 && (rounded || dots || style.eyes.isValid())) {
        const QBrush eye = colored && style.eyes.isValid() ? QBrush(style.eyes) : brush;
        const double r = rounded || dots ? unit : 0;
        p->setRenderHint(QPainter::Antialiasing, r > 0);
        const int far = s.size - 7;
        const QPoint at[3] = {QPoint(0, 0), QPoint(far, 0), QPoint(0, far)};
        for (int i = 0; i < 3; ++i) {
            const QRectF outer(origin.x() + at[i].x() * unit, origin.y() + at[i].y() * unit, 7 * unit, 7 * unit);
            QPainterPath ring;
            ring.addRoundedRect(outer, 2 * r, 2 * r);
            ring.addRoundedRect(outer.adjusted(unit, unit, -unit, -unit), 1.2 * r, 1.2 * r);
            ring.setFillRule(Qt::OddEvenFill);
            p->fillPath(ring, eye);
            QPainterPath core;
            core.addRoundedRect(outer.adjusted(2 * unit, 2 * unit, -2 * unit, -2 * unit), r, r);
            p->fillPath(core, eye);
        }
    }
    if (!style.logo.isNull()) {
        // a fifth of the width: well inside what level H repairs
        const double w = s.size * unit * 0.2;
        const QPointF c = origin + QPointF(s.size * unit / 2, s.size * unit / 2);
        const QRectF plate(c.x() - w / 2 - unit * 0.6, c.y() - w / 2 - unit * 0.6, w + unit * 1.2, w + unit * 1.2);
        p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p->setBrush(back);
        p->drawRoundedRect(plate, unit, unit);
        const QSizeF z = QSizeF(style.logo.size()).scaled(w, w, Qt::KeepAspectRatio);
        p->drawImage(QRectF(c.x() - z.width() / 2, c.y() - z.height() / 2, z.width(), z.height()), style.logo);
    }
    p->restore();
}

QImage image(const QString &text, const Style &style, int pixels, QString *error)
{
    const Symbol s = encode(text, style, error);
    if (s.isNull()) return QImage();
    // no border besides the empty one: the picture is a whole number of pixels per square
    const int all = s.size + 2 * kQuiet, unit = qMax(1, qRound(double(qBound(64, pixels, 4096)) / all));
    QImage i(all * unit, all * unit, QImage::Format_RGB32);
    i.fill(Qt::white);
    QPainter p(&i);
    paint(&p, QRectF(i.rect()), s, style);
    return i;
}

// ================================================================ reading
namespace {

enum Plane { Brightness, Darkest, Lightest, Red, Green, Blue, VividRed, VividGreen, VividBlue };

struct Pass { Plane plane; bool inverted; bool local; };

struct Raw { QByteArray bytes; quint32 eci; int type; QPolygonF corners; };

struct Gray {
    int w, h;
    QVector<uchar> v;
};

Gray grayOf(const QImage &rgb, Plane plane)
{
    Gray g;
    g.w = rgb.width();
    g.h = rgb.height();
    g.v.resize(g.w * g.h);
    uchar *to = g.v.data();
    for (int y = 0; y < g.h; ++y) {
        const QRgb *from = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        for (int x = 0; x < g.w; ++x) {
            const QRgb c = from[x];
            const int r = qRed(c), gr = qGreen(c), b = qBlue(c);
            switch (plane) {
            case Brightness: *to++ = uchar(qGray(r, gr, b)); break;
            case Darkest: *to++ = uchar(qMin(r, qMin(gr, b))); break;       // every ink on white is dark here, yellow too
            case Lightest: *to++ = uchar(qMax(r, qMax(gr, b))); break;      // every light colour on black is light here
            case Red: *to++ = uchar(r); break;
            case Green: *to++ = uchar(gr); break;
            case Blue: *to++ = uchar(b); break;
            // pale colours of a camera made strong again: twice as far from grey
            case VividRed: *to++ = uchar(qBound(0, 2 * r - (r + gr + b) / 3, 255)); break;
            case VividGreen: *to++ = uchar(qBound(0, 2 * gr - (r + gr + b) / 3, 255)); break;
            case VividBlue: *to++ = uchar(qBound(0, 2 * b - (r + gr + b) / 3, 255)); break;
            }
        }
    }
    return g;
}

// Dark or light compared with the surroundings, for shadows and lamps
Gray localContrast(const Gray &g)
{
    const int half = qMax(12, qMax(g.w, g.h) / 16);
    QVector<quint32> sum((g.w + 1) * (g.h + 1), 0);
    for (int y = 0; y < g.h; ++y) {
        quint32 row = 0;
        for (int x = 0; x < g.w; ++x) {
            row += g.v.at(y * g.w + x);
            sum[(y + 1) * (g.w + 1) + x + 1] = sum.at(y * (g.w + 1) + x + 1) + row;
        }
    }
    Gray out;
    out.w = g.w;
    out.h = g.h;
    out.v.resize(g.v.size());
    for (int y = 0; y < g.h; ++y) {
        const int y1 = qMax(0, y - half), y2 = qMin(g.h, y + half + 1);
        for (int x = 0; x < g.w; ++x) {
            const int x1 = qMax(0, x - half), x2 = qMin(g.w, x + half + 1);
            const quint32 s = sum.at(y2 * (g.w + 1) + x2) - sum.at(y1 * (g.w + 1) + x2) - sum.at(y2 * (g.w + 1) + x1) + sum.at(y1 * (g.w + 1) + x1);
            const int mean = int(s / quint32((x2 - x1) * (y2 - y1)));
            out.v[y * g.w + x] = g.v.at(y * g.w + x) < mean - 4 ? 0 : 255;
        }
    }
    return out;
}

class Reader {
public:
    Reader() : m_q(quirc_new()) {}
    ~Reader() { if (m_q) quirc_destroy(m_q); }

    QList<Raw> look(const Gray &g, bool inverted)
    {
        QList<Raw> out;
        // an empty edge, for pictures that are cut right at the code
        const int edge = 12, w = g.w + 2 * edge, h = g.h + 2 * edge;
        if (!m_q || quirc_resize(m_q, w, h) < 0) return out;
        uchar *to = quirc_begin(m_q, 0, 0);
        std::fill(to, to + w * h, uchar(255));
        for (int y = 0; y < g.h; ++y) {
            const uchar *from = g.v.constData() + y * g.w;
            uchar *line = to + (y + edge) * w + edge;
            if (inverted) for (int x = 0; x < g.w; ++x) line[x] = uchar(255 - from[x]);
            else std::copy(from, from + g.w, line);
        }
        quirc_end(m_q);
        QScopedPointer<quirc_code> code(new quirc_code);
        QScopedPointer<quirc_data> data(new quirc_data);
        for (int i = 0; i < quirc_count(m_q); ++i) {
            quirc_extract(m_q, i, code.data());
            quirc_decode_error_t e = quirc_decode(code.data(), data.data());
            if (e == QUIRC_ERROR_DATA_ECC || e == QUIRC_ERROR_FORMAT_ECC) {      // seen in a mirror
                quirc_flip(code.data());
                e = quirc_decode(code.data(), data.data());
            }
            if (e != QUIRC_SUCCESS) continue;
            Raw r;
            r.bytes = QByteArray(reinterpret_cast<const char *>(data->payload), data->payload_len);
            r.eci = data->eci;
            r.type = data->data_type;
            for (int k = 0; k < 4; ++k)
                r.corners << QPointF(qBound(0.0, double(code->corners[k].x - edge) / g.w, 1.0), qBound(0.0, double(code->corners[k].y - edge) / g.h, 1.0));
            out << r;
        }
        return out;
    }

private:
    Q_DISABLE_COPY(Reader)
    quirc *m_q;
};

QString textOf(const QByteArray &bytes, quint32 eci, int type)
{
    QTextCodec *codec = 0;
    if (type == QUIRC_DATA_TYPE_KANJI || eci == QUIRC_ECI_SHIFT_JIS) codec = QTextCodec::codecForName("Shift-JIS");
    else if (eci > 2 && eci < 18) codec = QTextCodec::codecForName("ISO-8859-" + QByteArray::number(eci - 2));
    if (codec) return codec->toUnicode(bytes);
    QTextCodec::ConverterState state;
    const QString utf8 = QTextCodec::codecForName("UTF-8")->toUnicode(bytes.constData(), bytes.size(), &state);
    return state.invalidChars == 0 && state.remainingChars == 0 ? utf8 : QString::fromLatin1(bytes);
}

// Collects what the passes find; puts the layers of three-layer codes together.
class Collector {
public:
    void add(const QList<Raw> &raws)
    {
        foreach (const Raw &r, raws) {
            const int i = r.bytes.size() >= kHeader && r.bytes.startsWith("\x1DQ3") ? r.bytes.at(3) - '0' : -1;
            if (i < 0 || i > 2) { add(textOf(r.bytes, r.eci, r.type), r.corners, false); continue; }
            const QByteArray id = r.bytes.mid(4, 4);
            QMap<int, QByteArray> &parts = m_layers[id];
            parts.insert(i, r.bytes.mid(kHeader));
            if (parts.size() < 3) continue;
            const QByteArray whole = parts.value(0) + parts.value(1) + parts.value(2);
            if (layerHeader(0, whole).mid(4) == id) add(QString::fromUtf8(whole), r.corners, true);
        }
    }
    bool layersMissing() const
    {
        for (QHash<QByteArray, QMap<int, QByteArray> >::const_iterator it = m_layers.constBegin(); it != m_layers.constEnd(); ++it)
            if (it.value().size() < 3) return true;
        return false;
    }
    QVector<Found> found;
private:
    void add(const QString &text, const QPolygonF &corners, bool layered)
    {
        if (text.isEmpty()) return;
        foreach (const Found &f, found) if (f.text == text) return;
        Found f;
        f.text = text;
        f.corners = corners;
        f.layered = layered;
        found << f;
    }
    QHash<QByteArray, QMap<int, QByteArray> > m_layers;
};

// Runs passes over one picture; the grey pictures are made once.
class Looker {
public:
    Looker(const QImage &rgb, Collector *to) : m_rgb(rgb), m_to(to) {}
    void run(const Pass &p)
    {
        const int key = p.plane * 2 + (p.local ? 1 : 0);
        if (!m_grays.contains(key)) {
            if (!m_grays.contains(p.plane * 2)) m_grays.insert(p.plane * 2, grayOf(m_rgb, p.plane));
            if (p.local) m_grays.insert(key, localContrast(m_grays.value(p.plane * 2)));
        }
        m_to->add(m_reader.look(m_grays.value(key), p.inverted));
    }
    // one layer of a three-layer code was seen: the others are in the other colours
    void findLayers()
    {
        const Plane planes[6] = {Red, Green, Blue, VividRed, VividGreen, VividBlue};
        const bool local[4] = {false, true, true, false};
        for (int k = 0; k < 12 && m_to->layersMissing(); ++k) {
            const Pass p = {planes[k % 3 + (k < 6 ? 0 : 3)], false, local[k / 3]};
            run(p);
        }
    }
private:
    QImage m_rgb;
    Collector *m_to;
    Reader m_reader;
    QHash<int, Gray> m_grays;
};

const Pass kPasses[] = {
    {Brightness, false, false}, {Brightness, false, true}, {Darkest, false, false}, {Red, false, true}, {Green, false, true}, {Blue, false, true},
    {Brightness, true, false}, {Brightness, true, true}, {Darkest, false, true}, {Lightest, true, false}, {Lightest, true, true},
    {Red, false, false}, {Green, false, false}, {Blue, false, false}, {Red, true, true}, {Green, true, true}, {Blue, true, true},
    {VividRed, false, true}, {VividGreen, false, true}, {VividBlue, false, true}};
const int kPassCount = int(sizeof(kPasses) / sizeof(kPasses[0]));

QImage prepared(const QImage &picture)
{
    // see-through pictures: on white, like a page
    if (picture.hasAlphaChannel()) {
        QImage i(picture.size(), QImage::Format_RGB32);
        i.fill(Qt::white);
        QPainter p(&i);
        p.drawImage(QRect(QPoint(0, 0), picture.size()), picture);
        return i;
    }
    return picture.convertToFormat(QImage::Format_RGB32);
}

QImage scaledTo(const QImage &i, int longest)
{
    return i.scaled(longest, longest, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

} // namespace

QVector<Found> read(const QImage &picture, bool all)
{
    Collector c;
    if (picture.isNull()) return c.found;
    const QImage rgb = prepared(picture);
    const int longest = qMax(rgb.width(), rgb.height());
    // the usual size first; when nothing is there, small pictures bigger and big ones with their details
    QList<QImage> sizes;
    sizes << (longest > 1600 ? scaledTo(rgb, 1600) : rgb);
    if (longest <= 900) sizes << scaledTo(rgb, longest * (longest <= 300 ? 4 : 2));
    else if (longest > 1600) sizes << (longest > 3600 ? scaledTo(rgb, 3600) : rgb) << scaledTo(rgb, 800);
    else sizes << scaledTo(rgb, longest / 2);
    foreach (const QImage &i, sizes) {
        Looker look(i, &c);
        for (int k = 0; k < kPassCount; ++k) {
            look.run(kPasses[k]);
            if (c.layersMissing()) look.findLayers();
            if (!all && !c.found.isEmpty()) return c.found;
        }
        if (!c.found.isEmpty()) break;
    }
    return c.found;
}

QVector<Found> readFrame(const QImage &picture, int turn)
{
    Collector c;
    if (picture.isNull()) return c.found;
    QImage rgb = picture.convertToFormat(QImage::Format_RGB32);
    if (qMax(rgb.width(), rgb.height()) > 1280) rgb = scaledTo(rgb, 1280);
    // dots and soft pictures are easier at another size: a quarter of the pictures each
    if (turn % 4 == 1) rgb = scaledTo(rgb, qMax(rgb.width(), rgb.height()) * 6 / 10);
    else if (turn % 4 == 3 && qMax(rgb.width(), rgb.height()) <= 900) rgb = scaledTo(rgb, qMax(rgb.width(), rgb.height()) * 3 / 2);
    Looker look(rgb, &c);
    look.run(kPasses[0]);
    if (c.found.isEmpty()) look.run(kPasses[1]);
    for (int i = 0; i < 3 && c.found.isEmpty() && !c.layersMissing(); ++i) look.run(kPasses[2 + (turn * 3 + i) % (kPassCount - 2)]);
    if (c.layersMissing()) look.findLayers();
    return c.found;
}

} // namespace Qr

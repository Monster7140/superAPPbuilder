#include "faceengine.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace Face {

double similarity(const Template &a, const Template &b)
{
    if (a.isEmpty() || a.size() != b.size()) return -1;
    double s = 0;
    for (int i = 0; i < a.size(); ++i) s += double(a.at(i)) * b.at(i);
    return s;
}

double Detection::turn() const
{
    // nose = middle of the eyes + u * (left eye - right eye) + v * (middle of the mouth - middle of the eyes)
    const QPointF eyes = (points[0] + points[1]) / 2, across = points[1] - points[0];
    const QPointF down = (points[3] + points[4]) / 2 - eyes, nose = points[2] - eyes;
    const double det = across.x() * down.y() - across.y() * down.x();
    if (std::fabs(det) < 1e-6) return 0;
    return (nose.x() * down.y() - nose.y() * down.x()) / det;
}

QString modelFile()
{
    const QString f = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("face.sgm"));
    return QFileInfo::exists(f) ? f : QString();
}

// ================================================================ the networks
namespace {

struct Tensor {
    int c = 0, h = 0, w = 0;
    std::vector<float> v;
    void resize(int cc, int hh, int ww) { c = cc; h = hh; w = ww; v.assign(size_t(cc) * size_t(hh) * size_t(ww), 0.f); }
    float *plane(int i) { return v.data() + size_t(i) * size_t(h) * size_t(w); }
    const float *plane(int i) const { return v.data() + size_t(i) * size_t(h) * size_t(w); }
};

enum { Conv = 1, PRelu, Relu, Pool, Upsample, Add, Full };

struct Op {
    qint32 type, in0, in1, cin, cout, kernel, stride, pad, groups;
    std::vector<float> weights, bias;      // bias: the slopes of a PRelu
};

struct Reader {
    const QByteArray &d;
    int pos;
    bool ok;
    explicit Reader(const QByteArray &data) : d(data), pos(0), ok(true) {}
    const uchar *take(qint64 n)
    {
        if (!ok || n < 0 || n > d.size() - pos) { ok = false; return 0; }
        const uchar *p = reinterpret_cast<const uchar *>(d.constData()) + pos;
        pos += int(n);
        return p;
    }
    qint32 i32() { const uchar *p = take(4); return p ? qFromLittleEndian<qint32>(p) : 0; }
    float f32() { const qint32 i = i32(); float f; memcpy(&f, &i, 4); return f; }
    std::vector<float> floats(qint64 n)
    {
        std::vector<float> out;
        if (n < 0 || n > (d.size() - pos) / 4) { ok = false; return out; }
        out.resize(size_t(n));
        for (size_t i = 0; i < out.size(); ++i) out[i] = f32();
        return out;
    }
};

void convolve(const Op &op, const Tensor &in, Tensor &out)
{
    const int k = op.kernel, s = op.stride, p = op.pad;
    out.resize(op.cout, (in.h + 2 * p - k) / s + 1, (in.w + 2 * p - k) / s + 1);
    const int perGroup = op.cin / op.groups, outPerGroup = op.cout / op.groups;
    const int area = out.h * out.w;
    for (int o = 0; o < op.cout; ++o) {
        float *dst = out.plane(o);
        std::fill(dst, dst + area, op.bias[size_t(o)]);
        const float *weights = op.weights.data() + size_t(o) * size_t(perGroup) * size_t(k * k);
        const int first = (o / outPerGroup) * perGroup;
        if (k == 1 && s == 1) {
            int i = 0;
            for (; i + 4 <= perGroup; i += 4) {      // four input planes at a time
                const float *a = in.plane(first + i), *b = in.plane(first + i + 1), *c = in.plane(first + i + 2), *d = in.plane(first + i + 3);
                const float wa = weights[i], wb = weights[i + 1], wc = weights[i + 2], wd = weights[i + 3];
                for (int x = 0; x < area; ++x) dst[x] += wa * a[x] + wb * b[x] + wc * c[x] + wd * d[x];
            }
            for (; i < perGroup; ++i) {
                const float *a = in.plane(first + i);
                const float wa = weights[i];
                for (int x = 0; x < area; ++x) dst[x] += wa * a[x];
            }
            continue;
        }
        for (int i = 0; i < perGroup; ++i) {
            const float *src = in.plane(first + i);
            for (int ky = 0; ky < k; ++ky) for (int kx = 0; kx < k; ++kx) {
                const float weight = weights[i * k * k + ky * k + kx];
                const int dy = ky - p, dx = kx - p;
                // the output cells whose input cell lies inside the picture (outside counts as 0)
                const int y0 = dy < 0 ? (-dy + s - 1) / s : 0, y1 = std::min(out.h, (in.h - 1 - dy) / s + 1);
                const int x0 = dx < 0 ? (-dx + s - 1) / s : 0, x1 = std::min(out.w, (in.w - 1 - dx) / s + 1);
                for (int y = y0; y < y1; ++y) {
                    const float *from = src + (y * s + dy) * in.w + dx;
                    float *to = dst + y * out.w;
                    if (s == 1) for (int x = x0; x < x1; ++x) to[x] += weight * from[x];
                    else for (int x = x0; x < x1; ++x) to[x] += weight * from[x * s];
                }
            }
        }
    }
}

} // namespace

struct Engine::Net {
    float mean, scale;
    std::vector<Op> ops;
    std::vector<int> outputs;

    bool read(Reader &r)
    {
        mean = r.f32();
        scale = r.f32();
        const int n = r.i32();
        if (n < 1 || n > 1000) return false;
        for (int i = 0; i < n && r.ok; ++i) {
            Op op;
            qint32 *head[] = {&op.type, &op.in0, &op.in1, &op.cin, &op.cout, &op.kernel, &op.stride, &op.pad, &op.groups};
            for (int k = 0; k < 9; ++k) *head[k] = r.i32();
            if (op.type < Conv || op.type > Full || op.in0 < 0 || op.in0 > i || op.in1 > i || (op.type == Add && op.in1 < 0)
                || op.cin < 1 || op.cin > 100000 || op.cout < 1 || op.cout > 4096 || op.groups < 1 || op.cin % op.groups || op.cout % op.groups
                || op.stride < 1 || op.pad < 0 || (op.type == Conv && (op.kernel < 1 || op.kernel > 7))) return false;
            if (op.type == Conv || op.type == Full) {
                const qint64 each = op.type == Conv ? qint64(op.cin / op.groups) * op.kernel * op.kernel : op.cin;
                if (r.i32() == 8) {
                    const std::vector<float> scales = r.floats(op.cout);
                    const uchar *w = r.take(each * op.cout);
                    if (!w) return false;
                    op.weights.resize(size_t(each * op.cout));
                    for (int o = 0; o < op.cout; ++o)
                        for (qint64 k = 0; k < each; ++k)
                            op.weights[size_t(o * each + k)] = scales[size_t(o)] * float(static_cast<signed char>(w[o * each + k]));
                } else {
                    op.weights = r.floats(each * op.cout);
                }
                op.bias = r.floats(op.cout);
            } else if (op.type == PRelu) {
                op.bias = r.floats(op.cout);
            }
            ops.push_back(op);
        }
        const int outs = r.i32();
        if (outs < 1 || outs > 100) return false;
        for (int i = 0; i < outs; ++i) {
            outputs.push_back(r.i32());
            if (outputs.back() < 1 || outputs.back() > n) return false;
        }
        return r.ok;
    }

    std::vector<Tensor> run(const Tensor &input) const
    {
        std::vector<Tensor> t(ops.size() + 1);
        std::vector<int> last(t.size(), 0);           // the last op that needs a tensor
        for (size_t i = 0; i < ops.size(); ++i) {
            last[size_t(ops[i].in0)] = int(i);
            if (ops[i].type == Add) last[size_t(ops[i].in1)] = int(i);
        }
        foreach (int o, outputs) last[size_t(o)] = int(ops.size());
        t[0] = input;
        for (size_t i = 0; i < t[0].v.size(); ++i) t[0].v[i] = (t[0].v[i] - mean) * scale;
        for (size_t i = 0; i < ops.size(); ++i) {
            const Op &op = ops[i];
            Tensor &in = t[size_t(op.in0)], &out = t[i + 1];
            const bool mine = last[size_t(op.in0)] == int(i);      // nobody else reads it: change it in place
            switch (op.type) {
            case Conv: convolve(op, in, out); break;
            case PRelu: case Relu:
                if (mine) std::swap(in, out); else out = in;
                for (int c = 0; c < out.c; ++c) {
                    float *p = out.plane(c);
                    const float slope = op.type == PRelu ? op.bias[size_t(c)] : 0.f;
                    for (int x = 0, n = out.h * out.w; x < n; ++x) p[x] = p[x] > 0.f ? p[x] : slope * p[x];
                }
                break;
            case Pool:
                out.resize(in.c, in.h / 2, in.w / 2);
                for (int c = 0; c < out.c; ++c) for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) {
                    const float *p = in.plane(c) + 2 * y * in.w + 2 * x;
                    out.plane(c)[y * out.w + x] = std::max(std::max(p[0], p[1]), std::max(p[in.w], p[in.w + 1]));
                }
                break;
            case Upsample:
                out.resize(in.c, in.h * 2, in.w * 2);
                for (int c = 0; c < out.c; ++c) for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x)
                    out.plane(c)[y * out.w + x] = in.plane(c)[(y / 2) * in.w + x / 2];
                break;
            case Add: {
                const Tensor &b = t[size_t(op.in1)];
                out = in;
                for (size_t x = 0, n = std::min(out.v.size(), b.v.size()); x < n; ++x) out.v[x] += b.v[x];
                break;
            }
            case Full:
                out.resize(op.cout, 1, 1);
                if (in.v.size() != size_t(op.cin)) break;
                for (int o = 0; o < op.cout; ++o) {
                    const float *w = op.weights.data() + size_t(o) * size_t(op.cin);
                    double s = op.bias[size_t(o)];
                    for (int x = 0; x < op.cin; ++x) s += double(w[x]) * double(in.v[size_t(x)]);
                    out.v[size_t(o)] = float(s);
                }
                break;
            }
            if (mine) std::vector<float>().swap(in.v);
        }
        std::vector<Tensor> res;
        foreach (int o, outputs) res.push_back(t[size_t(o)]);
        return res;
    }
};

// ================================================================ Engine
Engine::Engine() : m_find(0), m_describe(0) {}

Engine::~Engine()
{
    delete m_find;
    delete m_describe;
}

bool Engine::isLoaded() const { return m_find && m_describe; }

bool Engine::load(const QString &pathIn, QString *error)
{
    if (isLoaded()) return true;
    const QString path = pathIn.isEmpty() ? modelFile() : pathIn;
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) {
        if (error) *error = QObject::tr("The face model (face.sgm) is missing next to the program.");
        return false;
    }
    const QByteArray data = f.readAll();
    Reader r(data);
    const uchar *magic = r.take(8);
    const bool known = magic && memcmp(magic, "SGFACE1\n", 8) == 0 && r.i32() == 2;
    Net *find = new Net, *describe = new Net;
    if (!known || !find->read(r) || !describe->read(r) || find->outputs.size() != 12) {
        delete find;
        delete describe;
        if (error) *error = QObject::tr("The face model (face.sgm) is damaged.");
        return false;
    }
    m_find = find;
    m_describe = describe;
    return true;
}

QVector<Detection> Engine::detect(const QImage &picture) const
{
    QVector<Detection> out;
    if (!isLoaded() || picture.width() < 32 || picture.height() < 32) return out;
    // a sign-in face fills a good part of the picture: 320 pixels are plenty, and fast
    const double shrink = qMin(1.0, 320.0 / qMax(picture.width(), picture.height()));
    const int w = qRound(picture.width() * shrink), h = qRound(picture.height() * shrink);
    const QImage img = (shrink < 1.0 ? picture.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : picture).convertToFormat(QImage::Format_RGB32);
    Tensor in;
    in.resize(3, (h + 31) / 32 * 32, (w + 31) / 32 * 32);
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            in.plane(0)[y * in.w + x] = float(qBlue(line[x]));
            in.plane(1)[y * in.w + x] = float(qGreen(line[x]));
            in.plane(2)[y * in.w + x] = float(qRed(line[x]));
        }
    }
    const std::vector<Tensor> t = m_find->run(in);      // cls, obj, bbox, kps for strides 8, 16, 32
    QVector<Detection> all;
    for (int level = 0; level < 3; ++level) {
        const int stride = 8 << level;
        const Tensor &cls = t[size_t(level * 4)], &obj = t[size_t(level * 4 + 1)], &box = t[size_t(level * 4 + 2)], &kps = t[size_t(level * 4 + 3)];
        const int cells = cls.h * cls.w;
        for (int i = 0; i < cells; ++i) {
            const double score = std::sqrt(1.0 / (1.0 + std::exp(-double(cls.v[size_t(i)]))) / (1.0 + std::exp(-double(obj.v[size_t(i)]))));
            if (score < 0.7) continue;
            const int cx = i % cls.w, cy = i / cls.w;
            const double k = stride / shrink;
            Detection d;
            d.score = float(score);
            const double bw = std::exp(double(box.plane(2)[i])) * k, bh = std::exp(double(box.plane(3)[i])) * k;
            d.box = QRectF((cx + double(box.plane(0)[i])) * k - bw / 2, (cy + double(box.plane(1)[i])) * k - bh / 2, bw, bh);
            for (int p = 0; p < 5; ++p) d.points[p] = QPointF((cx + double(kps.plane(2 * p)[i])) * k, (cy + double(kps.plane(2 * p + 1)[i])) * k);
            all << d;
        }
    }
    // several cells see the same face: keep the best one
    std::sort(all.begin(), all.end(), [](const Detection &a, const Detection &b) { return a.score > b.score; });
    foreach (const Detection &d, all) {
        bool again = false;
        foreach (const Detection &o, out) {
            const QRectF both = o.box & d.box;
            const double common = both.width() * both.height();
            if (common > 0.3 * (o.box.width() * o.box.height() + d.box.width() * d.box.height() - common)) { again = true; break; }
        }
        if (!again) out << d;
    }
    std::sort(out.begin(), out.end(), [](const Detection &a, const Detection &b) { return a.box.width() * a.box.height() > b.box.width() * b.box.height(); });
    return out;
}

Template Engine::describe(const QImage &picture, const Detection &face) const
{
    if (!isLoaded() || !face.isValid() || picture.isNull()) return Template();
    // Move, turn and scale the face so its five points lie where SFace expects them (least squares fit).
    static const double want[5][2] = {{38.2946, 51.6963}, {73.5318, 51.5014}, {56.0252, 71.7366}, {41.5493, 92.3655}, {70.7299, 92.2041}};
    double mx = 0, my = 0, ux = 0, uy = 0;
    for (int i = 0; i < 5; ++i) { mx += face.points[i].x() / 5; my += face.points[i].y() / 5; ux += want[i][0] / 5; uy += want[i][1] / 5; }
    double a = 0, b = 0, n = 0;     // picture = (a -b; b a) * (wanted - its middle) + middle of the face
    for (int i = 0; i < 5; ++i) {
        const double px = face.points[i].x() - mx, py = face.points[i].y() - my, qx = want[i][0] - ux, qy = want[i][1] - uy;
        a += px * qx + py * qy;
        b += py * qx - px * qy;
        n += px * px + py * py;
    }
    if (n < 1e-6 || a * a + b * b < 1e-9) return Template();
    // fitted from picture to model and then turned round, as the network was trained
    const double k = n / (a * a + b * b);
    a *= k;
    b *= k;
    const QImage img = picture.convertToFormat(QImage::Format_RGB32);
    Tensor in;
    in.resize(3, 112, 112);
    for (int y = 0; y < 112; ++y) for (int x = 0; x < 112; ++x) {
        const double qx = x - ux, qy = y - uy;
        const double sx = a * qx - b * qy + mx, sy = b * qx + a * qy + my;
        const int x0 = int(std::floor(sx)), y0 = int(std::floor(sy));
        const double fx = sx - x0, fy = sy - y0;
        double c[3] = {0, 0, 0};
        for (int j = 0; j < 4; ++j) {
            const int px = x0 + (j & 1), py = y0 + (j >> 1);
            if (px < 0 || py < 0 || px >= img.width() || py >= img.height()) continue;
            const double weight = ((j & 1) ? fx : 1 - fx) * ((j >> 1) ? fy : 1 - fy);
            const QRgb v = reinterpret_cast<const QRgb *>(img.constScanLine(py))[px];
            c[0] += weight * qRed(v);
            c[1] += weight * qGreen(v);
            c[2] += weight * qBlue(v);
        }
        for (int j = 0; j < 3; ++j) in.plane(j)[y * 112 + x] = float(c[j]);
    }
    const Tensor t = m_describe->run(in).front();
    double len = 0;
    for (size_t i = 0; i < t.v.size(); ++i) len += double(t.v[i]) * double(t.v[i]);
    len = std::sqrt(len);
    if (!(len > 1e-6)) return Template();
    Template out(int(t.v.size()));
    for (int i = 0; i < out.size(); ++i) out[i] = float(double(t.v[size_t(i)]) / len);
    return out;
}

} // namespace Face

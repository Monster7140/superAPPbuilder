#include "facedialog.h"

#include <QAbstractVideoSurface>
#include <QCamera>
#include <QCameraInfo>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QVideoSurfaceFormat>

namespace Face {

namespace {

const char *kAccent = "#2F6BED";
const char *kGood = "#16A34A";
const char *kBad = "#DC2626";

QRgb yuv(int y, int u, int v)
{
    const int c = 298 * (y - 16), d = u - 128, e = v - 128;
    return qRgb(qBound(0, (c + 409 * e + 128) >> 8, 255), qBound(0, (c - 100 * d - 208 * e + 128) >> 8, 255), qBound(0, (c + 516 * d + 128) >> 8, 255));
}

// QVideoFrame::image() exists only since Qt 5.15.
QImage toImage(const QVideoFrame &frameIn, bool upsideDown)
{
    QVideoFrame f(frameIn);
    if (!f.map(QAbstractVideoBuffer::ReadOnly)) return QImage();
    const int w = f.width(), h = f.height(), line = f.bytesPerLine();
    const uchar *p = f.bits();
    QImage out;
    const QImage::Format direct = QVideoFrame::imageFormatFromPixelFormat(f.pixelFormat());
    if (direct != QImage::Format_Invalid) {
        out = QImage(p, w, h, line, direct).convertToFormat(QImage::Format_RGB32);
        out.detach();       // the camera reuses its buffer
    } else if (f.pixelFormat() == QVideoFrame::Format_Jpeg) {
        out = QImage::fromData(p, f.mappedBytes()).convertToFormat(QImage::Format_RGB32);
    } else {
        out = QImage(w, h, QImage::Format_RGB32);
        const QVideoFrame::PixelFormat k = f.pixelFormat();
        const uchar *u = f.planeCount() > 1 ? f.bits(1) : p + line * h, *v = f.planeCount() > 2 ? f.bits(2) : 0;
        const int uLine = f.planeCount() > 1 ? f.bytesPerLine(1) : line, vLine = f.planeCount() > 2 ? f.bytesPerLine(2) : line;
        for (int y = 0; y < h; ++y) {
            QRgb *to = reinterpret_cast<QRgb *>(out.scanLine(y));
            const uchar *a = p + y * line;
            for (int x = 0; x < w; ++x) {
                const int e = x & ~1;
                if (k == QVideoFrame::Format_YUYV) to[x] = yuv(a[2 * x], a[2 * e + 1], a[2 * e + 3]);
                else if (k == QVideoFrame::Format_UYVY) to[x] = yuv(a[2 * x + 1], a[2 * e], a[2 * e + 2]);
                else if (k == QVideoFrame::Format_NV12) to[x] = yuv(a[x], u[y / 2 * uLine + e], u[y / 2 * uLine + e + 1]);
                else if (k == QVideoFrame::Format_NV21) to[x] = yuv(a[x], u[y / 2 * uLine + e + 1], u[y / 2 * uLine + e]);
                else if (v && k == QVideoFrame::Format_YUV420P) to[x] = yuv(a[x], u[y / 2 * uLine + x / 2], v[y / 2 * vLine + x / 2]);
                else if (v && k == QVideoFrame::Format_YV12) to[x] = yuv(a[x], v[y / 2 * vLine + x / 2], u[y / 2 * uLine + x / 2]);
                else to[x] = 0;
            }
        }
    }
    f.unmap();
    return upsideDown ? out.mirrored(false, true) : out;
}

class Surface : public QAbstractVideoSurface {
public:
    explicit Surface(PictureSource *source) : QAbstractVideoSurface(source), m_source(source) {}
    QList<QVideoFrame::PixelFormat> supportedPixelFormats(QAbstractVideoBuffer::HandleType type) const override
    {
        if (type != QAbstractVideoBuffer::NoHandle) return QList<QVideoFrame::PixelFormat>();
        return QList<QVideoFrame::PixelFormat>() << QVideoFrame::Format_RGB32 << QVideoFrame::Format_ARGB32 << QVideoFrame::Format_RGB24
                                                 << QVideoFrame::Format_YUYV << QVideoFrame::Format_UYVY << QVideoFrame::Format_NV12
                                                 << QVideoFrame::Format_NV21 << QVideoFrame::Format_YUV420P << QVideoFrame::Format_YV12 << QVideoFrame::Format_Jpeg;
    }
    bool present(const QVideoFrame &frame) override
    {
        const QImage i = toImage(frame, surfaceFormat().scanLineDirection() == QVideoSurfaceFormat::BottomToTop);
        if (i.isNull()) return false;
        emit m_source->picture(i);
        return true;
    }
private:
    PictureSource *m_source;
};

class ModelEyes : public Eyes {
public:
    QVector<Detection> detect(const QImage &picture) override { m_engine.load(); return m_engine.detect(picture); }
    Template describe(const QImage &picture, const Detection &face) override { return m_engine.describe(picture, face); }
private:
    Engine m_engine;
};

} // namespace

bool ready(QString *reason)
{
    if (modelFile().isEmpty()) {
        if (reason) *reason = QObject::tr("The face model (face.sgm) is missing next to the program.");
        return false;
    }
    if (WebCamera::count() == 0) {
        if (reason) *reason = QObject::tr("No camera is connected to this PC.");
        return false;
    }
    return true;
}

// ================================================================ WebCamera
struct WebCamera::Private {
    QList<QCameraInfo> infos;
    QCamera *camera = 0;
    Surface *surface = 0;
};

WebCamera::WebCamera(QObject *parent) : PictureSource(parent), d(new Private)
{
    d->infos = QCameraInfo::availableCameras();
    // the default camera first
    const QCameraInfo def = QCameraInfo::defaultCamera();
    for (int i = 1; i < d->infos.size(); ++i) if (d->infos.at(i) == def) d->infos.move(i, 0);
    d->surface = new Surface(this);
}

WebCamera::~WebCamera()
{
    stop();
    delete d;
}

bool WebCamera::mirrored(int camera) const
{
    return camera < 0 || camera >= d->infos.size() || d->infos.at(camera).position() != QCamera::BackFace;
}

int WebCamera::count() { return QCameraInfo::availableCameras().size(); }

QStringList WebCamera::cameras() const
{
    QStringList n;
    foreach (const QCameraInfo &i, d->infos) n << i.description();
    return n;
}

void WebCamera::start(int camera)
{
    stop();
    if (camera < 0 || camera >= d->infos.size()) { emit problem(tr("No camera is connected to this PC.")); return; }
    d->camera = new QCamera(d->infos.at(camera), this);
    QCamera *c = d->camera;
    connect(c, static_cast<void (QCamera::*)(QCamera::Error)>(&QCamera::error), this, [this, c](QCamera::Error) {
        emit problem(tr("The camera could not be used: %1. Close other programs that use it, and allow desktop apps to use the camera in "
                        "Windows Settings > Privacy > Camera.").arg(c->errorString()));
    });
    c->setViewfinder(d->surface);
    c->setCaptureMode(QCamera::CaptureViewfinder);
    // about 640 x 480 is enough and quick; cameras that do not tell their sizes keep their own
    connect(c, &QCamera::statusChanged, this, [this, c](QCamera::Status s) {
        if (s != QCamera::LoadedStatus || c->property("sized").toBool()) return;
        c->setProperty("sized", true);
        QSize best, biggest;
        foreach (const QSize &z, c->supportedViewfinderResolutions()) {
            if (z.width() * z.height() > biggest.width() * biggest.height()) biggest = z;
            if (z.width() >= m_wanted.width() && z.height() >= m_wanted.height() && (best.isEmpty() || z.width() * z.height() < best.width() * best.height())) best = z;
        }
        if (best.isEmpty()) best = biggest;
        if (best.isEmpty()) return;
        QCameraViewfinderSettings v = c->viewfinderSettings();
        v.setResolution(best);
        c->setViewfinderSettings(v);
    });
    c->load();
    c->start();
}

void WebCamera::stop()
{
    if (!d->camera) return;
    d->camera->disconnect(this);
    d->camera->stop();
    d->camera->unload();
    delete d->camera;
    d->camera = 0;
}

// ================================================================ Watcher
void Watcher::look(const QImage &image, qint64 milliseconds)
{
    if (!m_eyes) m_eyes = new ModelEyes;
    emit seen(m_session.add(image, milliseconds, m_eyes));
}

// ================================================================ the window
class FaceDialog::View : public QWidget {
public:
    explicit View(QWidget *parent) : QWidget(parent) { setFixedSize(440, 330); }
    QImage image;
    State state;
    QString note;       // instead of a picture
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath card;
        card.addRoundedRect(QRectF(rect()), 14, 14);
        p.setClipPath(card);
        p.fillRect(rect(), QColor(QStringLiteral("#0F172A")));
        const QRectF oval(width() / 2.0 - 105, 22, 210, 270);
        if (!image.isNull()) {
            // like a mirror, filling the window
            const double k = qMax(double(width()) / image.width(), double(height()) / image.height());
            const QSizeF part(width() / k, height() / k);
            const QRectF from(QPointF((image.width() - part.width()) / 2, (image.height() - part.height()) / 2), part);
            p.save();
            p.translate(width(), 0);
            p.scale(-1, 1);
            p.drawImage(QRectF(rect()), image, from);
            p.restore();
            QPainterPath shade;
            shade.addRect(QRectF(rect()));
            shade.addEllipse(oval);
            p.fillPath(shade, QColor(15, 23, 42, 120));
        } else {
            p.setPen(QColor(QStringLiteral("#CBD5E1")));
            p.drawText(rect().adjusted(40, 20, -40, -20), Qt::AlignCenter | Qt::TextWordWrap, note);
            if (state.over() || !note.isEmpty()) return;
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 150), 3));
        p.drawEllipse(oval);
        const QColor c(QLatin1String(state.step == State::Failed ? kBad : state.step == State::Done ? kGood : kAccent));
        p.setPen(QPen(c, 6, Qt::SolidLine, Qt::RoundCap));
        if (state.step == State::Failed) p.drawEllipse(oval);
        else p.drawArc(oval, 90 * 16, -state.progress * 360 * 16 / 100);
        // an arrow to the side to turn to (in the mirror, your left is on the left)
        if (state.step == State::TurnLeft || state.step == State::TurnRight) {
            const double dir = state.step == State::TurnLeft ? -1 : 1, x = width() / 2.0 + dir * 150, y = oval.center().y();
            p.setPen(QPen(Qt::white, 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF() << QPointF(x, y - 22) << QPointF(x + dir * 22, y) << QPointF(x, y + 22));
        }
    }
};

FaceDialog::FaceDialog(const Session &session, const QString &title, QWidget *parent, PictureSource *source, Eyes *eyes)
    : QDialog(parent), m_source(source ? source : new WebCamera), m_watcher(new Watcher(session, eyes)), m_state(session.state())
{
    qRegisterMetaType<Face::State>("Face::State");
    m_source->setParent(this);
    setWindowTitle(title);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(20, 20, 20, 16);
    l->setSpacing(10);
    m_view = new View(this);
    m_view->note = tr("Starting the camera...");
    l->addWidget(m_view, 0, Qt::AlignHCenter);
    m_instruction = new QLabel(this);
    m_instruction->setObjectName(QStringLiteral("faceInstruction"));
    m_instruction->setAlignment(Qt::AlignCenter);
    m_instruction->setWordWrap(true);
    QFont big = m_instruction->font();
    big.setPointSizeF(big.pointSizeF() * 1.35);
    big.setBold(true);
    m_instruction->setFont(big);
    l->addWidget(m_instruction);
    m_hint = new QLabel(this);
    m_hint->setObjectName(QStringLiteral("faceHint"));
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setWordWrap(true);
    m_hint->setMinimumHeight(m_hint->fontMetrics().height() * 2);
    l->addWidget(m_hint);
    QHBoxLayout *b = new QHBoxLayout;
    m_cameras = new QComboBox(this);
    m_cameras->addItems(m_source->cameras());
    m_cameras->setVisible(m_cameras->count() > 1);
    b->addWidget(m_cameras);
    b->addStretch(1);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setAutoDefault(false);
    b->addWidget(m_cancel);
    l->addLayout(b);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_cameras, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this](int i) { m_source->start(i); });

    connect(m_source, &PictureSource::picture, this, [this](const QImage &image) {
        if (m_state.over()) return;
        showPicture(image);
        if (m_busy) return;                     // still looking at an earlier one: skip this
        m_busy = true;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (!m_first) m_first = now;
        emit toLook(image, now - m_first);
    });
    connect(m_source, &PictureSource::problem, this, [this](const QString &t) { problem(t); });
    m_watcher->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_watcher, &QObject::deleteLater);
    connect(this, &FaceDialog::toLook, m_watcher, &Watcher::look);
    connect(m_watcher, &Watcher::seen, this, [this](const Face::State &s) {
        m_busy = false;
        if (m_state.over()) return;
        showState(s);
        if (s.step == State::Done) QTimer::singleShot(600, this, SLOT(accept()));
        if (s.over()) m_source->stop();
    });
    m_thread.start();
    showState(m_state);
}

FaceDialog::~FaceDialog()
{
    m_source->stop();
    m_thread.quit();
    m_thread.wait();
}

void FaceDialog::showPicture(const QImage &image)
{
    m_view->image = image;
    m_view->update();
}

void FaceDialog::showState(const State &s)
{
    m_state = s;
    m_view->state = s;
    m_view->update();
    m_instruction->setText(s.instruction);
    m_hint->setText(s.hint);
    m_cancel->setText(s.step == State::Failed ? tr("Close") : tr("Cancel"));
}

void FaceDialog::problem(const QString &text)
{
    if (m_state.over()) return;
    m_source->stop();
    State s = m_state;
    s.step = State::Failed;
    s.instruction = text;
    s.hint.clear();
    m_view->image = QImage();
    m_view->note = tr("No picture");
    showState(s);
}

void FaceDialog::showEvent(QShowEvent *e)
{
    QDialog::showEvent(e);
    if (m_started) return;
    m_started = true;
    QTimer::singleShot(0, this, [this]() { m_source->start(0); });
    // a camera that opens but never sends a picture (in use by another program)
    QTimer::singleShot(10000, this, [this]() { if (!m_first) problem(tr("The camera sends no picture. Close other programs that use it and try again.")); });
}

void FaceDialog::done(int r)
{
    m_source->stop();
    if (r != QDialog::Accepted && !m_state.over()) { m_state.step = State::Failed; m_state.instruction = tr("Cancelled."); m_state.stranger = false; }
    QDialog::done(r);
}

} // namespace Face

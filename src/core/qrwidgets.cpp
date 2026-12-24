#include "qrwidgets.h"
#include "compat.h"
#include "iconset.h"
#include "widgetfactory.h"
#ifndef SGAB_NO_LLM
#include "facedialog.h"
#endif

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPageSize>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPointer>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace QrTools {

Qr::Style styleFrom(const QVariantMap &o)
{
    Qr::Style s;
    s.mode = Qr::modeFrom(o.value(QStringLiteral("colorMode")).toString());
    const auto color = [&o](const char *key, const QColor &fallback) {
        const QColor c(o.value(QLatin1String(key)).toString().trimmed());
        return c.isValid() ? c : fallback;
    };
    s.code = color("codeColor", s.code);
    s.code2 = color("codeColor2", QColor());
    s.eyes = color("eyeColor", QColor());
    s.back = color("backColor", s.back);
    const QString shape = o.value(QStringLiteral("shape")).toString().trimmed().toLower();
    if (!shape.isEmpty()) s.shape = shape;
    const QString level = o.value(QStringLiteral("level")).toString().trimmed();
    if (!level.isEmpty()) s.level = level;
    const QString logo = o.value(QStringLiteral("logo")).toString().trimmed();
    if (!logo.isEmpty()) s.logo = QImage(WidgetFactory::resolvePath(logo));
    return s;
}

bool save(const QString &text, const Qr::Style &style, const QString &path, int pixels, QString *error)
{
    QString why;
    const Qr::Symbol symbol = Qr::encode(text, style, &why);
    if (symbol.isNull()) { if (error) *error = why; return false; }
    if (path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)) {
        QPdfWriter pdf(path);
        pdf.setPageSize(QPageSize(QSizeF(80, 80), QPageSize::Millimeter));
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
        QPainter p;
        if (!p.begin(&pdf)) { if (error) *error = QObject::tr("The file %1 cannot be written.").arg(path); return false; }
        Qr::paint(&p, QRectF(0, 0, pdf.width(), pdf.height()), symbol, style);
        return p.end();
    }
    const QImage i = Qr::image(text, style, qBound(64, pixels, 8192), &why);
    QImageWriter w(path, QFileInfo(path).suffix().isEmpty() ? QByteArray("png") : QByteArray());
    if (w.write(i)) return true;
    if (error) *error = QObject::tr("The file %1 cannot be written: %2").arg(path, w.errorString());
    return false;
}

QImage loadPicture(const QString &path, QString *error)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    r.setDecideFormatFromContent(true);
    const QImage i = r.read();
    if (i.isNull() && error) *error = QFileInfo::exists(path) ? QObject::tr("%1 is not a picture this app can open.").arg(QFileInfo(path).fileName())
                                                               : QObject::tr("The file %1 does not exist.").arg(path);
    return i;
}

} // namespace QrTools

// ---------------------------------------------------------------- QrCode
QrCodeWidget::QrCodeWidget(QWidget *parent) : ModernBase(parent) {}

QString QrCodeWidget::encodedText() const
{
    if (m_textValue.isEmpty()) return QString();
    return m_format.contains(QLatin1String("{0}")) ? QString(m_format).replace(QLatin1String("{0}"), m_textValue) : m_textValue;
}

void QrCodeWidget::rebuild()
{
    m_error.clear();
    const QString t = encodedText();
    m_symbol = t.isEmpty() ? Qr::Symbol() : Qr::encode(t, m_style, &m_error);
    update();
}

void QrCodeWidget::setText(const QString &t)
{
    if (t == m_textValue) return;
    m_textValue = t;
    rebuild();
}

void QrCodeWidget::setFormat(const QString &f)
{
    m_format = f;
    rebuild();
}

void QrCodeWidget::setStyle(const Qr::Style &s)
{
    m_style = s;
    rebuild();
}

QString QrCodeWidget::problem() const
{
    if (encodedText().isEmpty()) return tr("There is no text to show as a QR code.");
    return m_error;
}

QImage QrCodeWidget::image(int pixels) const { return Qr::image(encodedText(), m_style, pixels); }

bool QrCodeWidget::save(const QString &path, QString *error) const
{
    if (!problem().isEmpty()) { if (error) *error = problem(); return false; }
    return QrTools::save(encodedText(), m_style, path, 1024, error);
}

void QrCodeWidget::copyPicture()
{
    if (problem().isEmpty()) QApplication::clipboard()->setImage(image(1024));
}

void QrCodeWidget::savePicture()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Save QR code"), QStringLiteral("qrcode.png"),
                                                      tr("PNG picture (*.png);;JPEG picture (*.jpg);;PDF, sharp at any size (*.pdf)"));
    if (path.isEmpty()) return;
    QString why;
    if (!save(path, &why)) QMessageBox::warning(this, tr("Save QR code"), why);
}

void QrCodeWidget::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_design || !problem().isEmpty()) { e->ignore(); return; }
    QMenu m(this);
    m.addAction(tr("Copy picture"), this, SLOT(copyPicture()));
    m.addAction(tr("Save picture..."), this, SLOT(savePicture()));
    m.exec(e->globalPos());
}

void QrCodeWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r(rect());
    const QString caption = m_textValue.isEmpty() ? QString() : QString(m_caption).replace(QLatin1String("{0}"), m_textValue);
    if (!caption.isEmpty()) {
        const QFontMetricsF fm(font());
        const double h = fm.height() + 4;
        const QRectF line(r.left(), r.bottom() - h, r.width(), h);
        r.setBottom(line.top());
        p.setPen(textColor());
        p.drawText(line, Qt::AlignCenter, fm.elidedText(caption, Qt::ElideRight, line.width()));
    }
    if (!m_symbol.isNull()) {
        Qr::paint(&p, r, m_symbol, m_style);
        const QString warn = m_design ? Qr::colorProblem(m_style) : QString();
        if (!warn.isEmpty()) {
            // only in the designer: the whole reason is in the tool tip
            const QRectF band(r.left(), r.top(), r.width(), QFontMetricsF(font()).height() + 6);
            p.fillRect(band, QColor(0xFE, 0xF3, 0xC7));
            p.setPen(QColor(0x92, 0x40, 0x0E));
            p.drawText(band, Qt::AlignCenter, QFontMetricsF(font()).elidedText(tr("Hard to scan"), Qt::ElideRight, band.width() - 4));
        }
        return;
    }
    QPainterPath box;
    box.addRoundedRect(r.adjusted(1, 1, -1, -1), 8, 8);
    p.setPen(QPen(QColor(0xCB, 0xD2, 0xDC), 1, Qt::DashLine));
    p.setBrush(QColor(0xF8, 0xFA, 0xFC));
    p.drawPath(box);
    const double icon = qMin(40.0, qMin(r.width(), r.height()) / 3);
    const bool words = !m_error.isEmpty() || m_design;
    const QRectF at(r.center().x() - icon / 2, words ? r.top() + r.height() * 0.18 : r.center().y() - icon / 2, icon, icon);
    IconSet::paint(&p, QStringLiteral("qr-code"), at, QColor(0x98, 0xA2, 0xB3), 1.6);
    if (!words) return;
    p.setPen(m_error.isEmpty() ? mutedColor() : QColor(0xB4, 0x23, 0x18));
    p.drawText(QRectF(r.left() + 6, at.bottom() + 4, r.width() - 12, r.bottom() - at.bottom() - 8), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
               m_error.isEmpty() ? tr("QR code of the bound value") : m_error);
}

// ---------------------------------------------------------------- QrReader
void QrReader::look(const QImage &picture, int turn) { emit looked(Qr::readFrame(picture, turn)); }

// ---------------------------------------------------------------- QrScanner
class QrScannerWidget::View : public QWidget {
public:
    explicit View(QWidget *parent) : QWidget(parent)
    {
        setMinimumSize(40, 40);
        m_fade.setSingleShot(true);
        QObject::connect(&m_fade, &QTimer::timeout, this, [this]() { if (live) { outlines.clear(); update(); } });
    }
    QImage image;
    bool live = false, mirrored = false, showResult = true;
    QVector<QPolygonF> outlines;       // 0 ... 1 in the picture
    QString placeholder, note, result;
    QColor accent;
    void show(const QImage &i, bool isLive, bool mirror)
    {
        image = i;
        live = isLive;
        mirrored = mirror;
        note.clear();
        update();
    }
    void mark(const QVector<Qr::Found> &found)
    {
        if (found.isEmpty()) return;
        outlines.clear();
        foreach (const Qr::Found &f, found) outlines << f.corners;
        m_fade.start(700);
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath card;
        card.addRoundedRect(QRectF(rect()), 12, 12);
        p.setClipPath(card);
        p.fillRect(rect(), QColor(0x0F, 0x17, 0x2A));
        const QRectF r(rect());
        const QFontMetrics fm(font());
        const double band = showResult && !result.isEmpty() ? fm.height() + 14 : 0;
        if (!image.isNull()) {
            // the camera fills the view, an opened picture is shown whole
            const double kx = r.width() / image.width(), ky = (live ? r.height() : r.height() - band) / image.height();
            const double k = live ? qMax(kx, ky) : qMin(kx, ky);
            const QSizeF size(image.width() * k, image.height() * k);
            const QRectF to(QPointF((r.width() - size.width()) / 2, ((live ? r.height() : r.height() - band) - size.height()) / 2), size);
            p.save();
            if (mirrored) { p.translate(r.width(), 0); p.scale(-1, 1); }
            p.drawImage(to, image);
            QColor soft(0x22, 0xC5, 0x5E);
            p.setPen(QPen(soft, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            soft.setAlpha(28);
            p.setBrush(soft);
            foreach (const QPolygonF &o, outlines) {
                QPolygonF q;
                foreach (const QPointF &c, o) q << QPointF(to.left() + c.x() * to.width(), to.top() + c.y() * to.height());
                p.drawPolygon(q);
            }
            p.restore();
        }
        if (image.isNull() || live) {
            // the corners of a frame to put the code in
            const double side = qMin(r.width(), r.height() - band) * (live ? 0.72 : 0.62), arm = side * 0.2;
            const QRectF f(r.center().x() - side / 2, (r.height() - band - side) / 2, side, side);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(live && !outlines.isEmpty() ? QColor(0x22, 0xC5, 0x5E) : live ? QColor(255, 255, 255, 210) : QColor(0x64, 0x74, 0x8B), 3,
                          Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const double sx[] = {1, -1, 1, -1}, sy[] = {1, 1, -1, -1};
            const QPointF at[] = {f.topLeft(), f.topRight(), f.bottomLeft(), f.bottomRight()};
            for (int i = 0; i < 4; ++i)
                p.drawPolyline(QPolygonF() << at[i] + QPointF(sx[i] * arm, 0) << at[i] << at[i] + QPointF(0, sy[i] * arm));
            if (!live) {
                const QString words = note.isEmpty() ? placeholder : note;
                const double icon = qMin(44.0, side * 0.3);
                // icon and words in the middle of the frame
                const double most = r.width() - 24, tall = qMin(r.height() - band - icon - 16,
                    double(QFontMetrics(font()).boundingRect(QRect(0, 0, int(most), 2000), Qt::AlignHCenter | Qt::TextWordWrap, words).height()) + 4);
                const double top = qMax(4.0, f.center().y() - (icon + 10 + tall) / 2);
                const QRectF text(12, top + icon + 10, most, tall);
                IconSet::paint(&p, note.isEmpty() ? QStringLiteral("qr-code") : QStringLiteral("camera-off"),
                               QRectF(r.center().x() - icon / 2, top, icon, icon), QColor(0xCB, 0xD5, 0xE1), 1.6);
                p.setPen(QColor(0xE2, 0xE8, 0xF0));
                p.drawText(text, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, words);
            }
        }
        if (band > 0) {
            const QRectF b(0, r.height() - band, r.width(), band);
            p.fillRect(b, QColor(0x05, 0x2E, 0x16, 235));
            IconSet::paint(&p, QStringLiteral("check"), QRectF(12, b.center().y() - 8, 16, 16), QColor(0x4A, 0xDE, 0x80), 2.4);
            p.setPen(Qt::white);
            p.drawText(b.adjusted(36, 0, -12, 0), Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(QString(result).replace(QLatin1Char('\n'), QLatin1Char(' ')), Qt::ElideRight, int(b.width()) - 48));
        }
    }
private:
    QTimer m_fade;
};

QrScannerWidget::QrScannerWidget(QWidget *parent) : ModernBase(parent)
{
    qRegisterMetaType<QVector<Qr::Found> >("QVector<Qr::Found>");
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    m_view = new View(this);
    m_view->placeholder = tr("Point the camera at a QR code, or open a picture of one.");
    l->addWidget(m_view, 1);
    QHBoxLayout *b = new QHBoxLayout;
    b->setSpacing(6);
    m_cameraButton = new QPushButton(this);
    m_cameraButton->setObjectName(QStringLiteral("qrCamera"));
    m_pictureButton = new QPushButton(tr("Open picture"), this);
    m_pictureButton->setObjectName(QStringLiteral("qrPicture"));
    m_cameras = new QComboBox(this);
    m_cameras->setObjectName(QStringLiteral("qrCameras"));
    m_cameras->setToolTip(tr("The camera to use"));
    m_cameras->setMinimumContentsLength(6);
    m_cameras->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_cameras->hide();
    foreach (QPushButton *x, QList<QPushButton *>() << m_cameraButton << m_pictureButton) {
        x->setAutoDefault(false);
        b->addWidget(x, 1);
    }
    b->addWidget(m_cameras, 1);
    l->addLayout(b);
    connect(m_cameraButton, &QPushButton::clicked, this, [this]() { if (m_running) stop(); else start(); });
    connect(m_pictureButton, &QPushButton::clicked, this, &QrScannerWidget::choosePicture);
#ifndef SGAB_NO_LLM
    connect(m_cameras, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this, [this](int i) { if (m_running) m_source->start(i); });
#endif
    updateButtons();
}

QrScannerWidget::~QrScannerWidget()
{
    closeCamera();
    if (m_thread) {
        m_thread->quit();
        m_thread->wait();
    }
}

bool QrScannerWidget::cameraSupported()
{
#ifndef SGAB_NO_LLM
    return true;
#else
    return false;
#endif
}

void QrScannerWidget::setDesignMode(bool d)
{
    m_design = d;
    foreach (QWidget *w, QList<QWidget *>() << m_view << m_cameraButton << m_pictureButton) w->setAttribute(Qt::WA_TransparentForMouseEvents, d);
    setFocusPolicy(d ? Qt::NoFocus : Qt::StrongFocus);
    foreach (QWidget *w, QList<QWidget *>() << m_cameraButton << m_pictureButton) w->setFocusPolicy(d ? Qt::NoFocus : Qt::StrongFocus);
    setAcceptDrops(!d);
}

void QrScannerWidget::setAllowCamera(bool on)
{
    m_allowCamera = on;
    if (!on) stop();
    updateButtons();
}

void QrScannerWidget::setAllowPictures(bool on)
{
    m_allowPictures = on;
    updateButtons();
}

void QrScannerWidget::setAutoStart(bool on)
{
    const bool now = on && !m_autoStart;
    m_autoStart = on;
    if (now && !m_design) {
        if (isVisible()) start(); else m_resume = true;
    }
}

void QrScannerWidget::setShowResult(bool on)
{
    m_view->showResult = on;
    m_view->update();
}

void QrScannerWidget::setPlaceholder(const QString &t)
{
    m_view->placeholder = t;
    m_view->update();
}

void QrScannerWidget::setScannerAccent(const QColor &c)
{
    setAccent(c);
    updateButtons();
}

void QrScannerWidget::setValue(const QString &t)
{
    m_value = t;
    m_view->result = t;
    m_view->update();
}

void QrScannerWidget::updateButtons()
{
    const bool camera = m_allowCamera && cameraSupported();
    m_cameraButton->setVisible(camera);
    m_pictureButton->setVisible(m_allowPictures);
    m_cameras->setVisible(camera && m_running && m_cameras->count() > 1);
    m_cameraButton->setText(m_running ? tr("Stop camera") : tr("Start camera"));
    const QColor on = ModernUi::onColor(accent()), quiet = accent().darker(110);
    m_cameraButton->setIcon(IconSet::buttonIcon(m_running ? QStringLiteral("camera-off") : QStringLiteral("camera"), on));
    m_pictureButton->setIcon(IconSet::buttonIcon(QStringLiteral("image"), quiet));
    m_cameraButton->setIconSize(QSize(22, 16));
    m_pictureButton->setIconSize(QSize(22, 16));
    m_cameraButton->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %1; border-radius: 8px; padding: 6px 10px; font-weight: 600; }"
                                                 "QPushButton:hover { background: %3; border-color: %3; }")
                                      .arg(accent().name(), on.name(), accent().lighter(112).name()));
    m_pictureButton->setStyleSheet(QStringLiteral("QPushButton { background: white; color: %1; border: 1px solid %2; border-radius: 8px; padding: 6px 10px; font-weight: 600; }"
                                                  "QPushButton:hover { background: %3; border-color: %1; }")
                                       .arg(quiet.name(), ModernUi::soft(accent(), 0.55).name(), ModernUi::soft(accent(), 0.08).name()));
}

void QrScannerWidget::problem(const QString &text)
{
    stop();
    m_view->image = QImage();
    m_view->outlines.clear();
    m_view->note = text;
    m_view->update();
    emit failed(text);
}

void QrScannerWidget::closeCamera()
{
#ifndef SGAB_NO_LLM
    if (m_source) m_source->stop();
#endif
}

#ifndef SGAB_NO_LLM
void QrScannerWidget::setSource(Face::PictureSource *source)
{
    delete m_source;
    m_source = source;
    source->setParent(this);
    connect(source, &Face::PictureSource::picture, this, [this](const QImage &i) { cameraPicture(i); });
    connect(source, &Face::PictureSource::problem, this, [this](const QString &t) { if (m_running) problem(t); });
    m_cameras->clear();
    m_cameras->addItems(source->cameras());
}
#endif

void QrScannerWidget::start()
{
    if (m_design || m_running) return;
    if (!m_allowCamera || !cameraSupported()) { emit failed(tr("The camera is not available in this app. Open a picture instead.")); return; }
    if (!isVisible()) { m_resume = true; return; }      // starts with its form
#ifndef SGAB_NO_LLM
    if (!m_source) {
        if (Face::WebCamera::count() == 0) {
            problem(m_allowPictures ? tr("No camera is connected to this PC. Open a picture of the code instead.") : tr("No camera is connected to this PC."));
            return;
        }
        Face::WebCamera *cam = new Face::WebCamera;
        cam->setWantedSize(QSize(1024, 600));           // small and dense codes need more than a face does
        setSource(cam);
    }
    if (!m_thread) {
        m_thread = new QThread(this);
        QrReader *reader = new QrReader;
        reader->moveToThread(m_thread);
        connect(m_thread, &QThread::finished, reader, &QObject::deleteLater);
        connect(this, &QrScannerWidget::toLook, reader, &QrReader::look);
        connect(reader, &QrReader::looked, this, [this](const QVector<Qr::Found> &f) { lookedAt(f); });
        m_thread->start();
    }
    m_running = true;
    m_resume = false;
    m_seen.clear();
    m_view->image = QImage();
    m_view->outlines.clear();
    m_view->note.clear();
    m_view->update();
    updateButtons();
    emit runningChanged(true);
    m_source->start(qMax(0, m_cameras->currentIndex()));
#endif
}

void QrScannerWidget::stop()
{
    m_resume = false;
    if (!m_running) return;
    m_running = false;
    closeCamera();
    m_view->image = QImage();
    m_view->live = false;
    m_view->outlines.clear();
    m_view->update();
    updateButtons();
    emit runningChanged(false);
}

void QrScannerWidget::cameraPicture(const QImage &picture)
{
    if (!m_running) return;
    bool mirror = true;
#ifndef SGAB_NO_LLM
    mirror = m_source->mirrored(qMax(0, m_cameras->currentIndex()));
#endif
    m_view->show(picture, true, mirror);
    if (m_busy || m_handling) return;                   // still looking at an earlier one, or the app is still busy with a code
    m_busy = true;
    emit toLook(picture, m_turn++);
}

void QrScannerWidget::lookedAt(const QVector<Qr::Found> &found)
{
    m_busy = false;
    if (!m_running || m_handling) return;
    m_view->mark(found);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QStringList fresh;
    foreach (const Qr::Found &f, found) {
        // a code that stays in view counts once; taken away and shown again, it counts again
        const bool again = m_seen.contains(f.text) && now - m_seen.value(f.text) < 2500;
        m_seen.insert(f.text, now);
        if (!again && !f.text.isEmpty()) fresh << f.text;
    }
    foreach (const QString &t, fresh) {
        if (!m_keep) stop();
        if (!accept(t) || !m_running) return;
    }
}

bool QrScannerWidget::accept(const QString &text)
{
    QPointer<QrScannerWidget> guard(this);
    setValue(text);
    if (m_beep) QApplication::beep();
    m_handling = true;                                  // the app may show a message now
    emit scanned(text);
    if (!guard) return false;
    m_handling = false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (QHash<QString, qint64>::iterator it = m_seen.begin(); it != m_seen.end(); ++it) it.value() = now;
    return true;
}

QStringList QrScannerWidget::readPicture(const QImage &picture)
{
    QStringList texts;
    if (picture.isNull()) return texts;
    stop();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QVector<Qr::Found> found = Qr::read(picture);
    QApplication::restoreOverrideCursor();
    m_view->outlines.clear();
    m_view->show(picture, false, false);
    m_view->mark(found);
    foreach (const Qr::Found &f, found) if (!f.text.isEmpty() && !texts.contains(f.text)) texts << f.text;
    if (texts.isEmpty()) {
        setValue(QString());
        emit failed(tr("There is no QR code in this picture, or it is too blurred to read."));
        return texts;
    }
    foreach (const QString &t, texts) if (!accept(t)) break;
    return texts;
}

bool QrScannerWidget::openPicture(const QString &path)
{
    QString why;
    const QImage i = QrTools::loadPicture(path, &why);
    if (i.isNull()) { problem(why); return false; }
    return !readPicture(i).isEmpty();
}

void QrScannerWidget::choosePicture()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open a picture of a QR code"), QString(),
                                                      tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tif *.tiff);;All files (*)"));
    if (path.isEmpty()) return;
    QPointer<QrScannerWidget> guard(this);
    if (!openPicture(path) && guard && m_view->note.isEmpty())
        QMessageBox::information(this, tr("Open picture"), tr("There is no QR code in this picture, or it is too blurred to read."));
}

void QrScannerWidget::pastePicture()
{
    const QMimeData *m = QApplication::clipboard()->mimeData();
    if (!m_allowPictures || !m) return;
    if (m->hasImage()) readPicture(qvariant_cast<QImage>(m->imageData()));
    else if (m->hasUrls() && !m->urls().isEmpty() && m->urls().first().isLocalFile()) openPicture(m->urls().first().toLocalFile());
}

void QrScannerWidget::showEvent(QShowEvent *e)
{
    ModernBase::showEvent(e);
    if (m_resume && !m_design) QTimer::singleShot(0, this, [this]() { if (m_resume && isVisible()) { m_resume = false; start(); } });
}

void QrScannerWidget::hideEvent(QHideEvent *e)
{
    // nobody looks: the camera and its light go off until the form is shown again
    const bool resume = m_running || m_resume;
    stop();
    m_resume = resume;
    ModernBase::hideEvent(e);
}

void QrScannerWidget::keyPressEvent(QKeyEvent *e)
{
    if (e->matches(QKeySequence::Paste) && m_allowPictures) { pastePicture(); return; }
    ModernBase::keyPressEvent(e);
}

void QrScannerWidget::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_design) { e->ignore(); return; }
    QMenu m(this);
    QAction *copy = m.addAction(tr("Copy text"));
    copy->setEnabled(!m_value.isEmpty());
    connect(copy, &QAction::triggered, this, [this]() { QApplication::clipboard()->setText(m_value); });
    if (m_allowPictures) {
        const QMimeData *d = QApplication::clipboard()->mimeData();
        QAction *paste = m.addAction(tr("Paste picture"), this, SLOT(pastePicture()));
        paste->setEnabled(d && (d->hasImage() || d->hasUrls()));
    }
    m.exec(e->globalPos());
}

void QrScannerWidget::dragEnterEvent(QDragEnterEvent *e)
{
    const QMimeData *m = e->mimeData();
    if (m_allowPictures && (m->hasImage() || (m->hasUrls() && !m->urls().isEmpty() && m->urls().first().isLocalFile()))) e->acceptProposedAction();
}

void QrScannerWidget::dropEvent(QDropEvent *e)
{
    const QMimeData *m = e->mimeData();
    e->acceptProposedAction();
    if (m->hasUrls() && !m->urls().isEmpty() && m->urls().first().isLocalFile()) {
        const QString path = m->urls().first().toLocalFile();
        // after the drop is over: the app may answer with a window
        QTimer::singleShot(0, this, [this, path]() { openPicture(path); });
    } else if (m->hasImage()) {
        const QImage i = qvariant_cast<QImage>(m->imageData());
        QTimer::singleShot(0, this, [this, i]() { readPicture(i); });
    }
}

// ---------------------------------------------------------------- the window of qr.scan()
QrScanDialog::QrScanDialog(const QString &title, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title.isEmpty() ? tr("Scan a QR code") : title);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(10);
    m_scanner = new QrScannerWidget(this);
    m_scanner->setMinimumSize(420, 340);
    m_scanner->setKeepScanning(false);
    if (!QrScannerWidget::cameraSupported()) m_scanner->setPlaceholder(tr("Open, drop or paste a picture of a QR code."));
    l->addWidget(m_scanner, 1);
    QPushButton *cancel = new QPushButton(tr("Cancel"), this);
    cancel->setAutoDefault(false);
    l->addWidget(cancel, 0, Qt::AlignRight);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_scanner, &QrScannerWidget::scanned, this, [this](const QString &t) {
        if (!m_text.isEmpty()) return;
        m_text = t;
        QTimer::singleShot(350, this, SLOT(accept()));      // long enough to see what was read
    });
    if (QrScannerWidget::cameraSupported()) m_scanner->setAutoStart(true);
}

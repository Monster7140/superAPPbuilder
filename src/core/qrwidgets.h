#pragma once
// The QR code widgets of user apps: QrCode shows a text, a field or a query value as a code (black and
// white, coloured, or three-layer colour), QrScanner reads codes from the webcam (full edition) and
// from pictures (opened, dropped or pasted). Everything works offline; links are never opened by themselves.
#include "modernwidgets.h"
#include "qrcode.h"

#include <QDialog>
#include <QHash>
#include <QImage>
#include <QVariantMap>

class QComboBox;
class QPushButton;
class QThread;
namespace Face { class PictureSource; }

namespace QrTools {
// The style from widget properties or script options: colorMode, codeColor, codeColor2, eyeColor, backColor,
// shape, logo (a file), level.
Qr::Style styleFrom(const QVariantMap &options);
// Saves a code as .png, .jpg, .bmp ... or .pdf (sharp at any size).
bool save(const QString &text, const Qr::Style &style, const QString &path, int pixels, QString *error);
// A picture file as people see it (photos of phones know which way is up).
QImage loadPicture(const QString &path, QString *error);
}

class QrCodeWidget : public ModernBase {
    Q_OBJECT
public:
    explicit QrCodeWidget(QWidget *parent = 0);
    void setText(const QString &t);                    // "{0}" of the format becomes this
    QString text() const { return m_textValue; }
    void setFormat(const QString &f);
    QString encodedText() const;                       // what the code holds
    void setStyle(const Qr::Style &s);
    const Qr::Style &codeStyle() const { return m_style; }
    void setCaption(const QString &c) { m_caption = c; update(); }    // under the code; {0} = the text
    void setDesignMode(bool d) { m_design = d; update(); }
    QString problem() const;                           // why there is no code, "" when there is one
    QImage image(int pixels = 512) const;
    bool save(const QString &path, QString *error = 0) const;
public slots:
    void copyPicture();
    void savePicture();
protected:
    void paintEvent(QPaintEvent *) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
private:
    void rebuild();
    QString m_textValue, m_format = QStringLiteral("{0}"), m_caption, m_error;
    Qr::Style m_style;
    Qr::Symbol m_symbol;
    bool m_design = false;
};

// Reads camera pictures beside the window, so the live view stays smooth.
class QrReader : public QObject {
    Q_OBJECT
public slots:
    void look(const QImage &picture, int turn);
signals:
    void looked(const QVector<Qr::Found> &found);
};

class QrScannerWidget : public ModernBase {
    Q_OBJECT
public:
    explicit QrScannerWidget(QWidget *parent = 0);
    ~QrScannerWidget();
    void setDesignMode(bool d);
    void setAllowCamera(bool on);
    void setAllowPictures(bool on);
    void setAutoStart(bool on);
    void setKeepScanning(bool on) { m_keep = on; }     // off = the camera stops at the first code
    void setBeep(bool on) { m_beep = on; }
    void setShowResult(bool on);
    void setPlaceholder(const QString &t);
    void setScannerAccent(const QColor &c);
    QString value() const { return m_value; }          // the text read last
    void setValue(const QString &t);
    bool isRunning() const { return m_running; }
    static bool cameraSupported();                     // false in the no-LLM edition
#ifndef SGAB_NO_LLM
    void setSource(Face::PictureSource *source);       // instead of the webcam (tests, screenshots); owned
#endif
    QStringList readPicture(const QImage &picture);    // shows it and reports every code in it
    bool openPicture(const QString &path);
public slots:
    void start();
    void stop();
    void choosePicture();
    void pastePicture();
signals:
    void scanned(const QString &text);
    void failed(const QString &message);
    void runningChanged(bool running);
    void toLook(const QImage &picture, int turn);
protected:
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
private:
    class View;
    void cameraPicture(const QImage &picture);
    void lookedAt(const QVector<Qr::Found> &found);
    bool accept(const QString &text);                  // false = this widget is gone or stopped
    void problem(const QString &text);
    void updateButtons();
    void closeCamera();
    View *m_view;
    QPushButton *m_cameraButton, *m_pictureButton;
    QComboBox *m_cameras;
    Face::PictureSource *m_source = 0;
    QThread *m_thread = 0;
    QHash<QString, qint64> m_seen;                     // when each code was last in view
    QString m_value;
    int m_turn = 0;
    bool m_design = false, m_allowCamera = true, m_allowPictures = true, m_autoStart = false, m_keep = true, m_beep = true;
    bool m_running = false, m_resume = false, m_busy = false, m_handling = false;
};

// A window with a scanner; closes with the first code (script: qr.scan()).
class QrScanDialog : public QDialog {
    Q_OBJECT
public:
    explicit QrScanDialog(const QString &title, QWidget *parent = 0);
    QrScannerWidget *scanner() const { return m_scanner; }
    QString text() const { return m_text; }
private:
    QrScannerWidget *m_scanner;
    QString m_text;
};

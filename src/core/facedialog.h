#pragma once
// The camera window of face sign-in: a mirrored live picture with an oval to put the face in, one
// instruction at a time and a progress ring. Pictures are looked at in memory and thrown away; none
// is written to disk.
#include "facesession.h"

#include <QDialog>
#include <QImage>
#include <QThread>

class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

namespace Face {

// Where the pictures come from: the webcam, or something else in the tests and the screenshots.
class PictureSource : public QObject {
    Q_OBJECT
public:
    explicit PictureSource(QObject *parent = 0) : QObject(parent) {}
    virtual QStringList cameras() const { return QStringList(); }
    virtual void start(int camera) = 0;
    virtual void stop() = 0;
    virtual bool mirrored(int camera) const { Q_UNUSED(camera); return true; }   // shown like a mirror (not the back camera of a tablet)
signals:
    void picture(const QImage &image);
    void problem(const QString &text);
};

// The webcams of this PC (Qt Multimedia).
class WebCamera : public PictureSource {
    Q_OBJECT
public:
    explicit WebCamera(QObject *parent = 0);
    ~WebCamera();
    QStringList cameras() const override;
    void start(int camera) override;
    void stop() override;
    bool mirrored(int camera) const override;
    // the smallest picture that is at least this big (default 480 x 360); before start()
    void setWantedSize(const QSize &size) { m_wanted = size; }
    static int count();
private:
    struct Private;
    Private *d;
    QSize m_wanted = QSize(480, 360);
};

// Runs the session beside the window, so the picture stays smooth on slow PCs.
class Watcher : public QObject {
    Q_OBJECT
public:
    explicit Watcher(const Session &session, Eyes *eyes) : m_session(session), m_eyes(eyes) {}
    ~Watcher() { delete m_eyes; }
public slots:
    void look(const QImage &image, qint64 milliseconds);
signals:
    void seen(const Face::State &state);
private:
    Session m_session;
    Eyes *m_eyes;          // owned; 0 = the face model, loaded on first use
};

class FaceDialog : public QDialog {
    Q_OBJECT
public:
    // source and eyes: 0 = the webcam and the face model; both are owned by the window
    FaceDialog(const Session &session, const QString &title, QWidget *parent = 0, PictureSource *source = 0, Eyes *eyes = 0);
    ~FaceDialog();
    State result() const { return m_state; }
    void showState(const State &s);                   // also used for the README pictures
    void showPicture(const QImage &image);

signals:
    void toLook(const QImage &image, qint64 milliseconds);

protected:
    void showEvent(QShowEvent *e) override;
    void done(int r) override;

private:
    class View;
    void problem(const QString &text);
    View *m_view;
    QLabel *m_instruction, *m_hint;
    QComboBox *m_cameras;
    QPushButton *m_cancel;
    PictureSource *m_source;
    QThread m_thread;
    Watcher *m_watcher;
    State m_state;
    bool m_busy = false, m_started = false;
    qint64 m_first = 0;
};

// True when the face model is installed and a camera is connected; otherwise why not.
bool ready(QString *reason = 0);

} // namespace Face

#pragma once
// Offline face recognition for the sign-in screen: finds a face in a camera picture and turns it
// into 128 numbers that are close together for pictures of the same person.
//
// Two small public networks do the work: YuNet (finds the face and five points: eyes, nose, mouth
// corners) and SFace (describes the face). They are read from one 10 MB file, face.sgm, next to the
// program (made by tools/make_face_model.py) and run by the few lines of plain C++ here, so there is
// no other library to ship and it works on every PC the app works on. Nothing leaves the PC.
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

namespace Face {

struct Detection {
    QRectF box;
    float score = 0;
    QPointF points[5];       // the person's right eye, left eye, nose tip, right and left mouth corner
    bool isValid() const { return score > 0; }
    // How far the nose tip lies beside the line from the eyes to the mouth, in eye distances; above 0
    // when the head is turned to the person's own left. The value does not change when a flat picture
    // is tilted, turned or moved, only when a real (deep) head turns.
    double turn() const;
};

typedef QVector<float> Template;     // 128 numbers of length 1; empty = none

// Likeness of two faces, -1 ... 1.
double similarity(const Template &a, const Template &b);

QString modelFile();                 // full path of face.sgm, empty when it is not installed

class Engine {
public:
    Engine();
    ~Engine();
    bool load(const QString &path = QString(), QString *error = 0);   // empty = modelFile()
    bool isLoaded() const;
    // Every face in the picture, the biggest first.
    QVector<Detection> detect(const QImage &picture) const;
    Template describe(const QImage &picture, const Detection &face) const;
private:
    Q_DISABLE_COPY(Engine)
    struct Net;
    Net *m_find, *m_describe;
};

} // namespace Face

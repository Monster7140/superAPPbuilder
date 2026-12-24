#pragma once
// The steps of signing in with a face, or of setting it up, from a stream of camera pictures.
// No camera and no window here: FaceDialog feeds it, and the tests feed it their own pictures.
//
// Signing in: look at the camera (the face must match one account), turn the head to the side that is
// asked for (left or right, by chance), look back. The turn is what a photo or a phone with a picture
// cannot do: on a flat picture the nose keeps its place between the eyes and the mouth however the
// picture is turned (Face::Detection::turn). A film of the person turning the right way can still get
// past an ordinary camera, which is why the README calls face sign-in a convenience, not a vault.
#include "faceengine.h"

#include <QList>
#include <QMetaType>
#include <QString>

namespace Face {

// Finds and describes faces; the Engine in the app, a stand-in in the tests.
class Eyes {
public:
    virtual ~Eyes() {}
    virtual QVector<Detection> detect(const QImage &picture) = 0;
    virtual Template describe(const QImage &picture, const Detection &face) = 0;
};

struct Person {
    QString user;
    QList<Template> faces;
};

struct State {
    enum Step { Look, TurnLeft, TurnRight, Back, Done, Failed };
    Step step = Look;
    QString instruction;      // what to do now
    QString hint;             // why nothing happens yet (come closer, more light ...)
    int progress = 0;         // 0 ... 100
    QRectF box;               // the face in the picture, 0 ... 1; empty = none
    QString user;             // SignIn: who it is (when Done)
    QList<Template> faces;    // SetUp: what to keep (when Done)
    bool stranger = false;    // Failed because the face belongs to no account: counts as a wrong try
    bool over() const { return step == Done || step == Failed; }
};

class Session {
public:
    enum Purpose { SignIn, SetUp };
    // people: the accounts with a face. For SetUp, those of the other accounts (a face can belong to one only).
    // side: -1 left, 1 right, 0 by chance
    Session(Purpose purpose, const QList<Person> &people, int side = 0);
    State add(const QImage &picture, qint64 milliseconds, Eyes *eyes);
    State state() const { return m_s; }

    // How alike two pictures must be. Measured with this model file on 1,100 pairs of the same and
    // 1,100 pairs of different people (Labeled Faces in the Wild): different people never reached 0.38.
    static double sameFace() { return 0.50; }
    static double sameFaceTurned() { return 0.35; }
    static double turned() { return 0.25; }        // about 22 degrees
    static double straight() { return 0.13; }

private:
    void go(State::Step step, qint64 now);
    void fail(const QString &why, bool stranger = false);
    QString recognise(const Template &t) const;    // the account, empty when none or not clear
    double likeness(const Template &t) const;      // with the person of this session
    Purpose m_purpose;
    QList<Person> m_people;
    int m_side;
    State m_s;
    QString m_user;                // SignIn: the account recognised in the first step
    QList<Template> m_own;         // the templates of this person (SignIn: stored, SetUp: collected)
    int m_hits = 0, m_misses = 0;
    bool m_halfWay = false;        // seen between straight and turned: a real, continuous movement
    QRectF m_last;
    qint64 m_lastSeen = -1, m_since = -1, m_lastTaken = -1;
};

} // namespace Face

Q_DECLARE_METATYPE(Face::State)

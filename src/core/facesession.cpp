#include "facesession.h"
#include "auth.h"

#include <QObject>

#include <cmath>

namespace Face {

namespace {

// Average brightness of the face, 0 ... 255.
double brightness(const QImage &picture, const QRectF &box)
{
    const QRect r = box.toRect() & picture.rect();
    if (r.isEmpty()) return 0;
    double sum = 0;
    int n = 0;
    for (int y = r.top(); y <= r.bottom(); y += 4) for (int x = r.left(); x <= r.right(); x += 4) { sum += qGray(picture.pixel(x, y)); ++n; }
    return n ? sum / n : 0;
}

double area(const QRectF &r) { return r.width() * r.height(); }

} // namespace

Session::Session(Purpose purpose, const QList<Person> &people, int side) : m_purpose(purpose), m_people(people), m_side(side)
{
    if (!m_side) {
        const QByteArray r = Auth::secureRandom(1);
        m_side = !r.isEmpty() && (r.at(0) & 1) ? 1 : -1;
    }
    m_s.instruction = QObject::tr("Look straight at the camera");
}

void Session::go(State::Step step, qint64 now)
{
    m_s.step = step;
    m_since = now;
    m_hits = 0;
    m_halfWay = false;
    m_s.hint.clear();
    switch (step) {
    case State::Look: m_s.instruction = QObject::tr("Look straight at the camera"); m_misses = 0; break;
    case State::TurnLeft: m_s.instruction = QObject::tr("Slowly turn your head to your left"); break;
    case State::TurnRight: m_s.instruction = QObject::tr("Slowly turn your head to your right"); break;
    case State::Back: m_s.instruction = QObject::tr("Look straight at the camera again"); break;
    case State::Done: m_s.instruction = m_purpose == SetUp ? QObject::tr("Your face is set up") : QObject::tr("Welcome"); m_s.progress = 100; break;
    case State::Failed: break;
    }
}

void Session::fail(const QString &why, bool stranger)
{
    m_s.step = State::Failed;
    m_s.instruction = why;
    m_s.hint.clear();
    m_s.stranger = stranger;
}

QString Session::recognise(const Template &t) const
{
    QString best;
    double top = -1, second = -1;
    foreach (const Person &p, m_people) {
        double s = -1;
        foreach (const Template &f, p.faces) s = qMax(s, similarity(t, f));
        if (s > top) { second = top; top = s; best = p.user; }
        else if (s > second) second = s;
    }
    return top >= sameFace() && top - second >= 0.05 ? best : QString();
}

double Session::likeness(const Template &t) const
{
    double s = -1;
    foreach (const Template &f, m_own) s = qMax(s, similarity(t, f));
    return s;
}

State Session::add(const QImage &picture, qint64 now, Eyes *eyes)
{
    if (m_s.over()) return m_s;
    if (m_since < 0) m_since = now;
    const QVector<Detection> found = eyes->detect(picture);
    const Detection face = found.value(0);
    const bool moving = m_s.step != State::Look;

    // ---- one face, near enough, light enough
    if (!face.isValid()) {
        m_s.box = QRectF();
        m_s.hint = QObject::tr("No face to see: sit in front of the camera");
        if (moving && now - m_lastSeen > 1500) go(State::Look, now);     // the person left: start again
        if (now - m_since > 30000) fail(QObject::tr("No face was seen."));
        return m_s;
    }
    m_s.box = QRectF(face.box.x() / picture.width(), face.box.y() / picture.height(), face.box.width() / picture.width(), face.box.height() / picture.height());
    if (moving) {
        // another face in its place, or a jump: not the person we looked at
        const double common = area(m_last & face.box);
        if (common < 0.25 * (area(m_last) + area(face.box) - common)) { go(State::Look, now); }
    }
    m_last = face.box;
    m_lastSeen = now;
    if (found.size() > 1 && area(found.at(1).box) > 0.5 * area(face.box)) {
        m_s.hint = QObject::tr("One person at a time, please");
        return m_s;
    }
    if (face.box.width() < 70 || face.box.width() < 0.14 * picture.width()) { m_s.hint = QObject::tr("Come a little closer"); return m_s; }
    if (brightness(picture, face.box) < 40) { m_s.hint = QObject::tr("It is too dark: turn on a light in front of you"); return m_s; }
    m_s.hint.clear();

    const double turn = face.turn();
    const bool straightOn = std::fabs(turn) <= straight();
    if (now - m_since > (moving ? 15000 : 30000)) {
        fail(moving ? QObject::tr("The head turn was not seen. Try again, or use your password.")
                    : QObject::tr("Your face could not be read. Try again, or use your password."));
        return m_s;
    }

    switch (m_s.step) {
    case State::Look: {
        if (!straightOn) { m_s.hint = QObject::tr("Look straight ahead"); break; }
        if (m_purpose == SetUp && m_lastTaken >= 0 && now - m_lastTaken < 300) break;      // pictures that differ a little
        const Template t = eyes->describe(picture, face);
        if (t.isEmpty()) break;
        m_lastTaken = now;
        const QString user = recognise(t);
        if (m_purpose == SetUp) {
            if (!user.isEmpty()) { fail(QObject::tr("This face already signs in to another account of this app.")); break; }
            if (m_hits == 0) m_own.clear();
            if (m_hits > 0 && likeness(t) < sameFace()) { m_hits = 0; break; }              // blurred, or somebody else
            m_own << t;
            m_s.progress = ++m_hits * 15;
            if (m_hits >= 3) go(m_side < 0 ? State::TurnRight : State::TurnLeft, now);
        } else if (user.isEmpty()) {
            m_hits = 0;
            if (++m_misses >= 8) fail(QObject::tr("Your face was not recognised. Use your password."), true);
        } else {
            m_hits = user == m_user ? m_hits + 1 : 1;
            m_user = user;
            m_s.progress = m_hits * 20;
            if (m_hits >= 2) {
                m_own.clear();
                foreach (const Person &p, m_people) if (p.user == user) m_own = p.faces;
                go(m_side > 0 ? State::TurnLeft : State::TurnRight, now);
            }
        }
        break;
    }
    case State::TurnLeft: case State::TurnRight: {
        const double t = m_s.step == State::TurnLeft ? turn : -turn;       // above 0 = the right way
        if (t > 0.3 * turned() && t < 0.85 * turned()) m_halfWay = true;
        if (t < -0.6 * turned()) m_s.hint = QObject::tr("The other way, please");
        if (t < turned()) break;
        if (!m_halfWay) { m_s.hint = QObject::tr("That was too fast: look straight, then turn slowly"); break; }
        const Template d = eyes->describe(picture, face);
        if (d.isEmpty() || likeness(d) < sameFaceTurned()) { m_s.hint = QObject::tr("Not so far: keep your face to the camera"); break; }
        if (m_purpose == SetUp) {
            m_own << d;
            const bool first = m_own.size() == 4;
            m_s.progress = first ? 65 : 85;
            if (first) { go(m_s.step == State::TurnLeft ? State::TurnRight : State::TurnLeft, now); break; }
        } else {
            m_s.progress = 75;
        }
        go(State::Back, now);
        break;
    }
    case State::Back: {
        if (!straightOn) break;
        const Template d = eyes->describe(picture, face);
        if (d.isEmpty() || likeness(d) < sameFace()) break;
        if (m_purpose == SignIn && recognise(d) != m_user) break;
        m_s.user = m_user;
        if (m_purpose == SetUp) m_s.faces = m_own;
        go(State::Done, now);
        break;
    }
    case State::Done: case State::Failed: break;
    }
    return m_s;
}

} // namespace Face

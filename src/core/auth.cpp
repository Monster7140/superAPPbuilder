#include "auth.h"
#include "database.h"

#include <QFile>
#include <QObject>
#include <QSet>
#include <QtEndian>

#include <cstring>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")
#endif
#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#endif
#endif

namespace Auth {

// ================================================================ SHA-256 (FIPS 180-4)
// Our own small implementation so PBKDF2 can reuse the HMAC key states ("midstates"):
// each iteration then costs two compressions instead of four, and no memory is allocated.
namespace {

const quint32 K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline quint32 rotr(quint32 x, int n) { return (x >> n) | (x << (32 - n)); }

void compress(quint32 st[8], const uchar *block)
{
    quint32 w[64];
    for (int i = 0; i < 16; ++i) w[i] = qFromBigEndian<quint32>(block + 4 * i);
    for (int i = 16; i < 64; ++i) {
        const quint32 s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const quint32 s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    quint32 a = st[0], b = st[1], c = st[2], d = st[3], e = st[4], f = st[5], g = st[6], h = st[7];
    for (int i = 0; i < 64; ++i) {
        const quint32 S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const quint32 ch = (e & f) ^ (~e & g);
        const quint32 t1 = h + S1 + ch + K[i] + w[i];
        const quint32 S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const quint32 mj = (a & b) ^ (a & c) ^ (b & c);
        const quint32 t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d; st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

const quint32 H0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

struct Sha256 {
    quint32 st[8];
    uchar buf[64];
    int used = 0;
    quint64 total = 0;
    Sha256() { memcpy(st, H0, sizeof st); }
    void add(const uchar *p, int n)
    {
        total += quint64(n);
        while (n > 0) {
            const int take = qMin(n, 64 - used);
            memcpy(buf + used, p, size_t(take));
            used += take; p += take; n -= take;
            if (used == 64) { compress(st, buf); used = 0; }
        }
    }
    void add(const QByteArray &b) { add(reinterpret_cast<const uchar *>(b.constData()), b.size()); }
    void finish(uchar out[32])
    {
        const quint64 bits = total * 8;
        const uchar pad = 0x80;
        add(&pad, 1);
        const uchar zero = 0;
        while (used != 56) add(&zero, 1);
        uchar len[8];
        qToBigEndian<quint64>(bits, len);
        add(len, 8);
        for (int i = 0; i < 8; ++i) qToBigEndian<quint32>(st[i], out + 4 * i);
    }
};

// HMAC key pads, hashed once: the inner and outer states after the first block.
struct HmacKey {
    Sha256 inner, outer;
    explicit HmacKey(const QByteArray &keyIn)
    {
        QByteArray key = keyIn.size() > 64 ? sha256(keyIn) : keyIn;
        uchar ipad[64], opad[64];
        for (int i = 0; i < 64; ++i) {
            const uchar k = i < key.size() ? uchar(key.at(i)) : 0;
            ipad[i] = k ^ 0x36;
            opad[i] = k ^ 0x5c;
        }
        inner.add(ipad, 64);
        outer.add(opad, 64);
        memset(ipad, 0, sizeof ipad);
        memset(opad, 0, sizeof opad);
    }
    void mac(const uchar *msg, int n, uchar out[32]) const
    {
        Sha256 i = inner;
        i.add(msg, n);
        uchar ih[32];
        i.finish(ih);
        Sha256 o = outer;
        o.add(ih, 32);
        o.finish(out);
    }
    // the fast path of PBKDF2: a 32-byte message (one block with its padding, prepared once)
    void mac32(const uchar msg[32], uchar out[32]) const
    {
        uchar block[64];
        memcpy(block, msg, 32);
        block[32] = 0x80;
        memset(block + 33, 0, 64 - 33 - 8);
        qToBigEndian<quint64>(quint64(64 + 32) * 8, block + 56);
        quint32 s[8];
        memcpy(s, inner.st, sizeof s);
        compress(s, block);
        for (int k = 0; k < 8; ++k) qToBigEndian<quint32>(s[k], block + 4 * k);   // inner hash, same padding
        memcpy(s, outer.st, sizeof s);
        compress(s, block);
        for (int k = 0; k < 8; ++k) qToBigEndian<quint32>(s[k], out + 4 * k);
    }
};

int g_iterations = 600000;

const char *kScheme = "pbkdf2_sha256";

QString nowIso(const QDateTime &t) { return t.toUTC().toString(Qt::ISODate); }
QDateTime parseIso(const QString &s)
{
    if (s.isEmpty()) return QDateTime();
    QDateTime d = QDateTime::fromString(s, Qt::ISODate);
    d.setTimeSpec(Qt::UTC);
    return d;
}

} // namespace

QByteArray sha256(const QByteArray &data)
{
    Sha256 h;
    h.add(data);
    uchar out[32];
    h.finish(out);
    return QByteArray(reinterpret_cast<const char *>(out), 32);
}

QByteArray hmacSha256(const QByteArray &key, const QByteArray &message)
{
    HmacKey k(key);
    uchar out[32];
    k.mac(reinterpret_cast<const uchar *>(message.constData()), message.size(), out);
    return QByteArray(reinterpret_cast<const char *>(out), 32);
}

QByteArray pbkdf2Sha256(const QByteArray &password, const QByteArray &salt, int iterations, int keyLength)
{
    if (iterations < 1 || keyLength < 1) return QByteArray();
    HmacKey key(password);
    QByteArray out;
    for (quint32 block = 1; out.size() < keyLength; ++block) {
        QByteArray msg = salt;
        uchar be[4];
        qToBigEndian<quint32>(block, be);
        msg.append(reinterpret_cast<const char *>(be), 4);
        uchar u[32], t[32];
        key.mac(reinterpret_cast<const uchar *>(msg.constData()), msg.size(), u);
        memcpy(t, u, 32);
        for (int i = 1; i < iterations; ++i) {
            key.mac32(u, u);
            for (int k = 0; k < 32; ++k) t[k] ^= u[k];
        }
        out.append(reinterpret_cast<const char *>(t), 32);
    }
    return out.left(keyLength);
}

QByteArray secureRandom(int bytes)
{
    if (bytes <= 0) return QByteArray();
    QByteArray out(bytes, '\0');
#ifdef Q_OS_WIN
    if (BCryptGenRandom(NULL, reinterpret_cast<PUCHAR>(out.data()), ULONG(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != STATUS_SUCCESS)
        return QByteArray();
    return out;
#else
    QFile f(QStringLiteral("/dev/urandom"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return QByteArray();
    if (f.read(out.data(), bytes) != bytes) return QByteArray();
    return out;
#endif
}

bool constantTimeEquals(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size()) return false;
    uchar diff = 0;
    for (int i = 0; i < a.size(); ++i) diff |= uchar(a.at(i)) ^ uchar(b.at(i));
    return diff == 0;
}

int defaultIterations() { return g_iterations; }
void setDefaultIterations(int n) { g_iterations = qMax(1000, n); }

QString hashPassword(const QString &password, int iterations)
{
    if (iterations <= 0) iterations = g_iterations;
    const QByteArray salt = secureRandom(16);
    if (salt.size() != 16) return QString();
    const QByteArray dk = pbkdf2Sha256(password.toUtf8(), salt, iterations, 32);
    return QStringLiteral("%1$%2$%3$%4").arg(QLatin1String(kScheme)).arg(iterations)
        .arg(QString::fromLatin1(salt.toBase64()), QString::fromLatin1(dk.toBase64()));
}

bool verifyPassword(const QString &password, const QString &stored, bool *needsRehash)
{
    if (needsRehash) *needsRehash = false;
    const QStringList p = stored.split(QLatin1Char('$'));
    if (p.size() != 4 || p.at(0) != QLatin1String(kScheme)) return false;
    bool ok = false;
    const int iterations = p.at(1).toInt(&ok);
    if (!ok || iterations < 1000 || iterations > 50000000) return false;
    const QByteArray salt = QByteArray::fromBase64(p.at(2).toLatin1());
    const QByteArray want = QByteArray::fromBase64(p.at(3).toLatin1());
    if (salt.size() < 8 || want.size() < 16) return false;
    const QByteArray got = pbkdf2Sha256(password.toUtf8(), salt, iterations, want.size());
    const bool match = constantTimeEquals(got, want);
    if (match && needsRehash) *needsRehash = iterations < g_iterations;
    return match;
}

QString passwordProblem(const QString &password, const QString &userName, int minLength)
{
    minLength = qMax(4, minLength);
    if (password.size() < minLength) return QObject::tr("The password needs at least %1 characters.").arg(minLength);
    if (password.size() > 256) return QObject::tr("The password is too long (256 characters at most).");
    if (!userName.trimmed().isEmpty() && password.compare(userName.trimmed(), Qt::CaseInsensitive) == 0)
        return QObject::tr("The password must not be the user name.");
    bool allSame = true;
    for (int i = 1; i < password.size(); ++i) if (password.at(i) != password.at(0)) { allSame = false; break; }
    if (allSame) return QObject::tr("The password must not be one character repeated.");
    static const QSet<QString> common = QSet<QString>()
        << "password" << "password1" << "password123" << "passw0rd" << "12345678" << "123456789" << "1234567890" << "87654321"
        << "qwerty" << "qwertyui" << "qwerty123" << "qwertyuiop" << "abc12345" << "abcd1234" << "11111111" << "letmein"
        << "welcome" << "welcome1" << "iloveyou" << "admin" << "admin123" << "administrator" << "changeme" << "secret"
        << "123123123" << "sunshine" << "football" << "monkey123" << "1q2w3e4r" << "asdfghjkl" << "zaq12wsx";
    if (common.contains(password.toLower())) return QObject::tr("This password is too common; choose another one.");
    return QString();
}

QString userNameProblem(const QString &userName)
{
    const QString n = userName.trimmed();
    if (n.isEmpty()) return QObject::tr("Enter a user name.");
    if (n.size() > 64) return QObject::tr("The user name is too long (64 characters at most).");
    foreach (QChar c, n)
        if (!(c.isLetterOrNumber() || c == QLatin1Char('.') || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char('@')))
            return QObject::tr("A user name may use letters, digits and . _ - @ only.");
    return QString();
}

QVariantMap User::toMap() const
{
    QVariantMap m;
    m[QStringLiteral("name")] = name;
    m[QStringLiteral("fullName")] = fullName;
    m[QStringLiteral("role")] = role;
    m[QStringLiteral("active")] = active;
    m[QStringLiteral("mustChangePassword")] = mustChange;
    m[QStringLiteral("locked")] = lockedUntil.isValid() && lockedUntil > QDateTime::currentDateTimeUtc();
    m[QStringLiteral("lastLogin")] = lastLogin.isValid() ? lastLogin.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
    m[QStringLiteral("created")] = created.isValid() ? created.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
    return m;
}

// ================================================================ UserStore
bool UserStore::ensure()
{
    if (!m_db || !m_db->isOpen()) return false;
    QueryResult r = m_db->query(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS _sgab_users (username TEXT PRIMARY KEY COLLATE NOCASE, full_name TEXT, role TEXT NOT NULL DEFAULT 'user', "
        "password_hash TEXT NOT NULL, active INTEGER NOT NULL DEFAULT 1, must_change INTEGER NOT NULL DEFAULT 0, failed INTEGER NOT NULL DEFAULT 0, "
        "locked_until TEXT, created_at TEXT, last_login TEXT, password_changed_at TEXT)"));
    m_db->query(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_login_log (id INTEGER PRIMARY KEY AUTOINCREMENT, at TEXT, username TEXT, event TEXT)"));
    return r.ok();
}

int UserStore::count()
{
    if (!m_db || !m_db->isOpen()) return 0;
    QueryResult r = m_db->query(QStringLiteral("SELECT COUNT(*) FROM _sgab_users"));
    return r.ok() && !r.rows.isEmpty() ? r.rows.first().value(0).toInt() : 0;
}

int UserStore::adminCount()
{
    QueryResult r = m_db->query(QStringLiteral("SELECT COUNT(*) FROM _sgab_users WHERE LOWER(role) = 'admin' AND active = 1"));
    return r.ok() && !r.rows.isEmpty() ? r.rows.first().value(0).toInt() : 0;
}

static User userFromRow(const QVariantList &row)
{
    User u;
    u.name = row.value(0).toString();
    u.fullName = row.value(1).toString();
    u.role = row.value(2).toString();
    u.active = row.value(3).toInt() != 0;
    u.mustChange = row.value(4).toInt() != 0;
    u.failed = row.value(5).toInt();
    u.lockedUntil = parseIso(row.value(6).toString());
    u.created = parseIso(row.value(7).toString());
    u.lastLogin = parseIso(row.value(8).toString());
    return u;
}

static const char *kUserCols = "username, full_name, role, active, must_change, failed, locked_until, created_at, last_login";

QList<User> UserStore::users()
{
    QList<User> out;
    if (!m_db || !m_db->isOpen()) return out;
    QueryResult r = m_db->query(QStringLiteral("SELECT %1 FROM _sgab_users ORDER BY username COLLATE NOCASE").arg(QLatin1String(kUserCols)));
    foreach (const QVariantList &row, r.rows) out << userFromRow(row);
    return out;
}

User UserStore::user(const QString &name)
{
    if (!m_db || !m_db->isOpen()) return User();
    QueryResult r = m_db->query(QStringLiteral("SELECT %1 FROM _sgab_users WHERE username = ?").arg(QLatin1String(kUserCols)),
                                QVariantList() << name.trimmed());
    return r.ok() && !r.rows.isEmpty() ? userFromRow(r.rows.first()) : User();
}

bool UserStore::exists(const QString &name) { return user(name).isValid(); }

static QString cleanRole(const QString &role)
{
    QString r = role.trimmed().toLower();
    return r.isEmpty() ? QStringLiteral("user") : r;
}

bool UserStore::addUser(const QString &nameIn, const QString &password, const QString &role, const QString &fullName, int minLength, QString *error)
{
    const QString name = nameIn.trimmed();
    QString problem = userNameProblem(name);
    if (problem.isEmpty()) problem = passwordProblem(password, name, minLength);
    if (problem.isEmpty() && !ensure()) problem = QObject::tr("The user table could not be created: %1").arg(m_db ? m_db->lastError() : QString());
    if (problem.isEmpty() && exists(name)) problem = QObject::tr("There is already a user called %1.").arg(name);
    QString hash;
    if (problem.isEmpty()) {
        hash = hashPassword(password);
        if (hash.isEmpty()) problem = QObject::tr("No secure random numbers are available on this PC, so no password can be stored.");
    }
    if (!problem.isEmpty()) { if (error) *error = problem; return false; }
    const QString now = nowIso(QDateTime::currentDateTimeUtc());
    QueryResult r = m_db->query(QStringLiteral("INSERT INTO _sgab_users (username, full_name, role, password_hash, active, must_change, failed, created_at, password_changed_at) "
                                               "VALUES (?, ?, ?, ?, 1, 0, 0, ?, ?)"),
                                QVariantList() << name << fullName.trimmed() << cleanRole(role) << hash << now << now);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    log(name, QStringLiteral("account created"));
    return true;
}

bool UserStore::removeUser(const QString &name, QString *error)
{
    User u = user(name);
    if (!u.isValid()) { if (error) *error = QObject::tr("There is no user called %1.").arg(name); return false; }
    if (u.isAdmin() && u.active && adminCount() <= 1) { if (error) *error = QObject::tr("%1 is the last administrator and cannot be removed.").arg(u.name); return false; }
    QueryResult r = m_db->query(QStringLiteral("DELETE FROM _sgab_users WHERE username = ?"), QVariantList() << u.name);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    removeKeys(u.name);
    log(u.name, QStringLiteral("account removed"));
    return true;
}

bool UserStore::setPassword(const QString &name, const QString &password, int minLength, QString *error, bool mustChange)
{
    if (!storePassword(name, password, minLength, error, mustChange)) return false;
    // the administrator takes the account back: whoever set up a face or finger has to do it again
    removeKeys(name);
    return true;
}

bool UserStore::storePassword(const QString &name, const QString &password, int minLength, QString *error, bool mustChange)
{
    User u = user(name);
    QString problem = u.isValid() ? passwordProblem(password, u.name, minLength) : QObject::tr("There is no user called %1.").arg(name);
    QString hash;
    if (problem.isEmpty()) {
        hash = hashPassword(password);
        if (hash.isEmpty()) problem = QObject::tr("No secure random numbers are available on this PC, so no password can be stored.");
    }
    if (!problem.isEmpty()) { if (error) *error = problem; return false; }
    QueryResult r = m_db->query(QStringLiteral("UPDATE _sgab_users SET password_hash = ?, must_change = ?, failed = 0, locked_until = NULL, password_changed_at = ? WHERE username = ?"),
                                QVariantList() << hash << (mustChange ? 1 : 0) << nowIso(QDateTime::currentDateTimeUtc()) << u.name);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    log(u.name, QStringLiteral("password changed"));
    return true;
}

bool UserStore::changePassword(const QString &name, const QString &current, const QString &password, int minLength, QString *error)
{
    QueryResult r = m_db ? m_db->query(QStringLiteral("SELECT password_hash FROM _sgab_users WHERE username = ?"), QVariantList() << name.trimmed()) : QueryResult();
    if (!r.ok() || r.rows.isEmpty() || !verifyPassword(current, r.rows.first().value(0).toString())) {
        if (error) *error = QObject::tr("The current password is not right.");
        if (m_db) log(name, QStringLiteral("password change refused: wrong current password"));
        return false;
    }
    if (current == password) { if (error) *error = QObject::tr("Choose a password that is different from the current one."); return false; }
    return storePassword(name, password, minLength, error, false);
}

bool UserStore::setRole(const QString &name, const QString &role, QString *error)
{
    User u = user(name);
    if (!u.isValid()) { if (error) *error = QObject::tr("There is no user called %1.").arg(name); return false; }
    const QString r2 = cleanRole(role);
    if (u.isAdmin() && u.active && r2 != QLatin1String("admin") && adminCount() <= 1) {
        if (error) *error = QObject::tr("%1 is the last administrator; make someone else an administrator first.").arg(u.name);
        return false;
    }
    QueryResult r = m_db->query(QStringLiteral("UPDATE _sgab_users SET role = ? WHERE username = ?"), QVariantList() << r2 << u.name);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    log(u.name, QStringLiteral("role set to ") + r2);
    return true;
}

bool UserStore::setFullName(const QString &name, const QString &fullName, QString *error)
{
    User u = user(name);
    if (!u.isValid()) { if (error) *error = QObject::tr("There is no user called %1.").arg(name); return false; }
    QueryResult r = m_db->query(QStringLiteral("UPDATE _sgab_users SET full_name = ? WHERE username = ?"), QVariantList() << fullName.trimmed() << u.name);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    return true;
}

bool UserStore::setActive(const QString &name, bool active, QString *error)
{
    User u = user(name);
    if (!u.isValid()) { if (error) *error = QObject::tr("There is no user called %1.").arg(name); return false; }
    if (!active && u.isAdmin() && u.active && adminCount() <= 1) {
        if (error) *error = QObject::tr("%1 is the last administrator and cannot be disabled.").arg(u.name);
        return false;
    }
    QueryResult r = m_db->query(QStringLiteral("UPDATE _sgab_users SET active = ? WHERE username = ?"), QVariantList() << (active ? 1 : 0) << u.name);
    if (!r.ok()) { if (error) *error = r.error; return false; }
    log(u.name, active ? QStringLiteral("account enabled") : QStringLiteral("account disabled"));
    return true;
}

bool UserStore::unlock(const QString &name)
{
    QueryResult r = m_db->query(QStringLiteral("UPDATE _sgab_users SET failed = 0, locked_until = NULL WHERE username = ?"), QVariantList() << name.trimmed());
    return r.ok() && r.affected > 0;
}

LoginResult UserStore::login(const QString &name, const QString &password, const QDateTime &nowUtc)
{
    LoginResult res = check(name, password, nowUtc);
    if (!res.ok) return res;
    const QDateTime now = nowUtc.isValid() ? nowUtc.toUTC() : QDateTime::currentDateTimeUtc();
    m_db->query(QStringLiteral("UPDATE _sgab_users SET last_login = ? WHERE username = ?"), QVariantList() << nowIso(now) << res.user.name);
    res.user.lastLogin = now;
    log(res.user.name, QStringLiteral("signed in"));
    return res;
}

// The password check of login: counts wrong ones, locks, and clears the count after a right one.
LoginResult UserStore::check(const QString &nameIn, const QString &password, const QDateTime &nowIn)
{
    LoginResult res;
    const QDateTime now = nowIn.isValid() ? nowIn.toUTC() : QDateTime::currentDateTimeUtc();
    const QString name = nameIn.trimmed();
    const QString wrong = QObject::tr("Wrong user name or password.");
    if (!m_db || !m_db->isOpen()) { res.error = QObject::tr("The app's database is not open."); return res; }
    QString stored;
    User u;
    if (!name.isEmpty()) {
        QueryResult r = m_db->query(QStringLiteral("SELECT %1, password_hash FROM _sgab_users WHERE username = ?").arg(QLatin1String(kUserCols)),
                                    QVariantList() << name);
        if (r.ok() && !r.rows.isEmpty()) {
            u = userFromRow(r.rows.first());
            stored = r.rows.first().value(9).toString();
        }
    }
    if (!u.isValid()) {
        // the same work as for a real account, so the time taken does not tell which names exist
        static const QString dummy = hashPassword(QStringLiteral("no such user"), g_iterations);
        verifyPassword(password, dummy);
        res.error = wrong;
        if (!name.isEmpty()) log(name, QStringLiteral("failed: unknown user"));
        return res;
    }
    if (u.lockedUntil.isValid() && u.lockedUntil > now) {
        res.lockedSeconds = int(qMax<qint64>(1, now.secsTo(u.lockedUntil)));
        res.error = QObject::tr("Too many wrong passwords. Try again in %1.")
                        .arg(res.lockedSeconds >= 90 ? QObject::tr("%1 minutes").arg((res.lockedSeconds + 59) / 60)
                                                     : QObject::tr("%1 seconds").arg(res.lockedSeconds));
        log(u.name, QStringLiteral("refused: locked"));
        return res;
    }
    bool rehash = false;
    if (!verifyPassword(password, stored, &rehash)) {
        const int failed = u.failed + 1;
        QString locked;
        if (failed >= 5) {
            const int secs = qMin(900, 30 << qMin(5, failed - 5));   // 30 s, 1, 2, 4, 8 minutes, then 15 minutes
            locked = nowIso(now.addSecs(secs));
            res.lockedSeconds = secs;
        }
        m_db->query(QStringLiteral("UPDATE _sgab_users SET failed = ?, locked_until = ? WHERE username = ?"),
                    QVariantList() << failed << (locked.isEmpty() ? QVariant(QVariant::String) : QVariant(locked)) << u.name);
        res.error = wrong;
        if (res.lockedSeconds > 0)
            res.error += QLatin1Char(' ') + QObject::tr("The account is locked for %1 because of repeated wrong passwords.")
                                                .arg(res.lockedSeconds >= 90 ? QObject::tr("%1 minutes").arg(res.lockedSeconds / 60)
                                                                             : QObject::tr("%1 seconds").arg(res.lockedSeconds));
        log(u.name, QStringLiteral("failed: wrong password"));
        return res;
    }
    if (!u.active) {
        res.error = QObject::tr("This account is disabled. Ask an administrator.");
        log(u.name, QStringLiteral("refused: disabled"));
        return res;
    }
    if (rehash) {
        const QString h = hashPassword(password);
        if (!h.isEmpty()) m_db->query(QStringLiteral("UPDATE _sgab_users SET password_hash = ? WHERE username = ?"), QVariantList() << h << u.name);
    }
    m_db->query(QStringLiteral("UPDATE _sgab_users SET failed = 0, locked_until = NULL WHERE username = ?"), QVariantList() << u.name);
    u.failed = 0;
    u.lockedUntil = QDateTime();
    res.ok = true;
    res.user = u;
    return res;
}

// ---------------------------------------------------------------- face and fingerprint
QByteArray protect(const QByteArray &data)
{
#ifdef Q_OS_WIN
    DATA_BLOB in, out;
    in.cbData = DWORD(data.size());
    in.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(data.constData()));
    out.cbData = 0;
    out.pbData = 0;
    if (!CryptProtectData(&in, L"Sign-in", 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return QByteArray();
    const QByteArray r = "dpapi:" + QByteArray(reinterpret_cast<const char *>(out.pbData), int(out.cbData)).toBase64();
    LocalFree(out.pbData);
    return r;
#else
    return "plain:" + data.toBase64();
#endif
}

QByteArray unprotect(const QByteArray &data)
{
#ifdef Q_OS_WIN
    if (!data.startsWith("dpapi:")) return QByteArray();
    QByteArray enc = QByteArray::fromBase64(data.mid(6));
    DATA_BLOB in, out;
    in.cbData = DWORD(enc.size());
    in.pbData = reinterpret_cast<BYTE *>(enc.data());
    out.cbData = 0;
    out.pbData = 0;
    if (!CryptUnprotectData(&in, 0, 0, 0, 0, CRYPTPROTECT_UI_FORBIDDEN, &out)) return QByteArray();
    const QByteArray r(reinterpret_cast<const char *>(out.pbData), int(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return r;
#else
    return data.startsWith("plain:") ? QByteArray::fromBase64(data.mid(6)) : QByteArray();
#endif
}

static QString kindName(KeyKind k) { return k == FaceKey ? QStringLiteral("face") : QStringLiteral("fingerprint"); }

QList<SignInKey> UserStore::keys(KeyKind kind, const QString &user)
{
    QList<SignInKey> out;
    if (!m_db || !m_db->isOpen()) return out;
    // the user name and the kind are inside the encrypted part: a row moved to another account in the file is refused
    QueryResult r = m_db->query(QStringLiteral("SELECT id, username, data FROM _sgab_signin_keys WHERE kind = ? ORDER BY id"), QVariantList() << kindName(kind));
    foreach (const QVariantList &row, r.rows) {
        SignInKey k;
        k.id = row.value(0).toInt();
        k.user = row.value(1).toString();
        k.kind = kind;
        if (!user.isEmpty() && k.user.compare(user.trimmed(), Qt::CaseInsensitive) != 0) continue;
        const QByteArray open = unprotect(row.value(2).toString().toLatin1());
        const QByteArray head = kindName(kind).toUtf8() + '\n' + k.user.toLower().toUtf8() + '\n';
        if (!open.startsWith(head)) continue;
        k.data = open.mid(head.size());
        out << k;
    }
    return out;
}

bool UserStore::setKey(const QString &userIn, KeyKind kind, const QByteArray &data, QString *error)
{
    const User u = user(userIn);
    if (!u.isValid()) { if (error) *error = QObject::tr("There is no user called %1.").arg(userIn); return false; }
    m_db->query(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_signin_keys (id INTEGER PRIMARY KEY AUTOINCREMENT, "
                               "username TEXT NOT NULL COLLATE NOCASE, kind TEXT NOT NULL, data TEXT NOT NULL, created_at TEXT)"));
    const QByteArray safe = protect(kindName(kind).toUtf8() + '\n' + u.name.toLower().toUtf8() + '\n' + data);
    if (safe.isEmpty()) { if (error) *error = QObject::tr("Windows could not encrypt the sign-in data."); return false; }
    const QList<SignInKey> old = keys(kind, u.name);
    QueryResult r = m_db->query(QStringLiteral("INSERT INTO _sgab_signin_keys (username, kind, data, created_at) VALUES (?, ?, ?, ?)"),
                                QVariantList() << u.name << kindName(kind) << QString::fromLatin1(safe) << nowIso(QDateTime::currentDateTimeUtc()));
    if (!r.ok()) { if (error) *error = r.error; return false; }
    foreach (const SignInKey &k, old) m_db->query(QStringLiteral("DELETE FROM _sgab_signin_keys WHERE id = ?"), QVariantList() << k.id);
    log(u.name, kindName(kind) + QStringLiteral(" sign-in set up"));
    return true;
}

bool UserStore::removeKeys(const QString &name)
{
    if (!m_db || !m_db->isOpen()) return false;
    QueryResult r = m_db->query(QStringLiteral("DELETE FROM _sgab_signin_keys WHERE username = ?"), QVariantList() << name.trimmed());
    if (r.ok() && r.affected > 0) log(name.trimmed(), QStringLiteral("face and fingerprint sign-in removed"));
    return r.ok() && r.affected > 0;
}

bool UserStore::removeKeys(const QString &name, KeyKind kind)
{
    if (!m_db || !m_db->isOpen()) return false;
    QueryResult r = m_db->query(QStringLiteral("DELETE FROM _sgab_signin_keys WHERE username = ? AND kind = ?"), QVariantList() << name.trimmed() << kindName(kind));
    if (r.ok() && r.affected > 0) log(name.trimmed(), kindName(kind) + QStringLiteral(" sign-in removed"));
    return r.ok() && r.affected > 0;
}

bool UserStore::checkPassword(const QString &name, const QString &password, QString *error)
{
    const LoginResult r = check(name, password, QDateTime());
    if (!r.ok && error) *error = r.error;
    return r.ok;
}

LoginResult UserStore::loginWithKey(const QString &name, KeyKind kind)
{
    LoginResult res;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    User u = user(name);
    if (!u.isValid()) { res.error = QObject::tr("There is no user called %1.").arg(name); return res; }
    if (!u.active) {
        res.error = QObject::tr("This account is disabled. Ask an administrator.");
        log(u.name, QStringLiteral("refused: disabled"));
        return res;
    }
    if (u.lockedUntil.isValid() && u.lockedUntil > now) {
        res.lockedSeconds = int(qMax<qint64>(1, now.secsTo(u.lockedUntil)));
        res.error = QObject::tr("The account is locked because of repeated wrong passwords. Try again later.");
        log(u.name, QStringLiteral("refused: locked"));
        return res;
    }
    m_db->query(QStringLiteral("UPDATE _sgab_users SET last_login = ? WHERE username = ?"), QVariantList() << nowIso(now) << u.name);
    u.lastLogin = now;
    log(u.name, QStringLiteral("signed in with ") + kindName(kind));
    res.ok = true;
    res.user = u;
    return res;
}

void UserStore::strangerSeen() { log(QString(), QStringLiteral("failed: unknown face")); }

bool UserStore::faceBlocked()
{
    if (!m_db || !m_db->isOpen()) return false;
    QueryResult r = m_db->query(QStringLiteral("SELECT COUNT(*) FROM _sgab_login_log WHERE event = 'failed: unknown face' AND at > ?"),
                                QVariantList() << nowIso(QDateTime::currentDateTimeUtc().addSecs(-300)));
    return r.ok() && !r.rows.isEmpty() && r.rows.first().value(0).toInt() >= 5;
}

bool UserStore::stripKeys(const QString &databaseFile)
{
    Database db;
    if (!db.open(databaseFile)) return false;
    QueryResult has = db.query(QStringLiteral("SELECT COUNT(*) FROM sqlite_master WHERE type = 'table' AND name = '_sgab_signin_keys'"));
    if (!has.ok() || has.rows.isEmpty()) return false;
    if (has.rows.first().value(0).toInt() == 0) return true;
    const bool ok = db.query(QStringLiteral("DROP TABLE _sgab_signin_keys")).ok();
    // rewrite the file, so the deleted rows are not left in its free pages
    return ok && db.query(QStringLiteral("VACUUM")).ok();
}

void UserStore::log(const QString &name, const QString &event)
{
    if (!m_db || !m_db->isOpen()) return;
    m_db->query(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_login_log (id INTEGER PRIMARY KEY AUTOINCREMENT, at TEXT, username TEXT, event TEXT)"));
    m_db->query(QStringLiteral("INSERT INTO _sgab_login_log (at, username, event) VALUES (?, ?, ?)"),
                QVariantList() << nowIso(QDateTime::currentDateTimeUtc()) << name.left(64) << event);
    m_db->query(QStringLiteral("DELETE FROM _sgab_login_log WHERE id <= (SELECT MAX(id) - 2000 FROM _sgab_login_log)"));
}

QVariantList UserStore::history(int max)
{
    QVariantList out;
    QueryResult r = m_db->query(QStringLiteral("SELECT at, username, event FROM _sgab_login_log ORDER BY id DESC LIMIT ?"), QVariantList() << qMax(1, max));
    foreach (const QVariantList &row, r.rows) {
        QVariantMap m;
        m[QStringLiteral("at")] = parseIso(row.value(0).toString()).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        m[QStringLiteral("user")] = row.value(1);
        m[QStringLiteral("event")] = row.value(2);
        out << m;
    }
    return out;
}

} // namespace Auth

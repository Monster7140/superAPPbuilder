#pragma once
// Sign-in for the apps people build: user accounts with salted, slow password hashes.
//
// Accounts are kept in the app's own SQLite database, in the internal table _sgab_users
// (internal tables are hidden from data views, exports and the AI assistants). Passwords are
// never stored: only "pbkdf2_sha256$<iterations>$<salt>$<hash>" with a random 16-byte salt from
// the operating system's secure random generator and PBKDF2-HMAC-SHA256 at 600,000 iterations
// (the OWASP recommendation). Checks run in constant time, unknown user names cost as much time
// as known ones, and repeated wrong passwords lock the account for a growing time.
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class Database;

namespace Auth {

// Crypto primitives (unit tested against the RFC 4231 / RFC 7914 test vectors)
QByteArray sha256(const QByteArray &data);
QByteArray hmacSha256(const QByteArray &key, const QByteArray &message);
QByteArray pbkdf2Sha256(const QByteArray &password, const QByteArray &salt, int iterations, int keyLength = 32);
// Bytes from the operating system's secure random generator (BCryptGenRandom on Windows,
// /dev/urandom elsewhere). Returns an empty array when none is available: callers must fail.
QByteArray secureRandom(int bytes);
bool constantTimeEquals(const QByteArray &a, const QByteArray &b);

int defaultIterations();
void setDefaultIterations(int n);   // tests only (keeps the test suite fast); never below 1000
// "pbkdf2_sha256$600000$<salt b64>$<hash b64>"; empty when no secure random bytes are available.
QString hashPassword(const QString &password, int iterations = 0);
bool verifyPassword(const QString &password, const QString &stored, bool *needsRehash = 0);

// Why a new password is not good enough (empty = it is fine).
QString passwordProblem(const QString &password, const QString &userName = QString(), int minLength = 8);
QString userNameProblem(const QString &userName);

struct User {
    QString name;
    QString fullName;
    QString role;
    bool active = true;
    bool mustChange = false;
    int failed = 0;
    QDateTime lockedUntil;   // UTC; invalid = not locked
    QDateTime lastLogin;
    QDateTime created;
    bool isValid() const { return !name.isEmpty(); }
    bool isAdmin() const { return role.compare(QLatin1String("admin"), Qt::CaseInsensitive) == 0; }
    QVariantMap toMap() const;   // never includes the password hash
};

struct LoginResult {
    bool ok = false;
    User user;
    QString error;           // shown to the person signing in
    int lockedSeconds = 0;   // > 0: the account is locked for this long
};

// The accounts of one app database.
class UserStore {
public:
    explicit UserStore(Database *db) : m_db(db) {}
    static QString table() { return QStringLiteral("_sgab_users"); }
    bool ensure();                      // creates the tables when missing
    int count();                        // 0 when the table does not exist
    int adminCount();
    QList<User> users();
    User user(const QString &name);
    bool exists(const QString &name);
    // role: "admin", "user" or any word; minLength: the app's password rule
    bool addUser(const QString &name, const QString &password, const QString &role = QStringLiteral("user"),
                 const QString &fullName = QString(), int minLength = 8, QString *error = 0);
    bool removeUser(const QString &name, QString *error = 0);
    bool setPassword(const QString &name, const QString &password, int minLength = 8, QString *error = 0, bool mustChange = false);
    // the signed-in person changes their own password (the current one must be right)
    bool changePassword(const QString &name, const QString &current, const QString &password, int minLength = 8, QString *error = 0);
    bool setRole(const QString &name, const QString &role, QString *error = 0);
    bool setFullName(const QString &name, const QString &fullName, QString *error = 0);
    bool setActive(const QString &name, bool active, QString *error = 0);
    bool unlock(const QString &name);
    LoginResult login(const QString &name, const QString &password, const QDateTime &nowUtc = QDateTime());
    void log(const QString &name, const QString &event);   // sign-in history (_sgab_login_log, last 2000 events)
    QVariantList history(int max = 100);

private:
    Database *m_db;
};

} // namespace Auth

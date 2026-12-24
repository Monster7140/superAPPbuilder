#pragma once
// Fingerprint sign-in through Windows Hello.
//
// Windows owns the fingerprint reader: an app never sees a fingerprint. Instead, Windows makes a key
// pair for one account of the app and keeps the private key in the PC's security chip. To sign in, the
// app sends a new random number; Windows asks for the finger and only then signs the number. The app
// checks the signature with the public key, the only thing it stores. (This is the WebAuthn API,
// webauthn.dll, Windows 10 version 1903 or newer. It is loaded when needed, so the app still starts
// on older versions.) Windows itself decides what else it accepts instead of the finger: its own face
// recognition on infrared cameras, or the PIN.
#include <QByteArray>
#include <QList>
#include <QString>

class QWidget;

namespace Hello {

struct Status {
    bool available = false;         // Windows Hello is set up for this Windows user
    bool fingerprintReader = false; // a fingerprint reader is connected
    QString reason;                 // why not available, for the person
};

struct Key {
    QByteArray id;                  // given by Windows
    QByteArray publicKey;           // COSE key
};

struct Signature {
    QByteArray keyId, authData, signature;
};

// The Windows part. Tests put their own in place.
class Provider {
public:
    virtual ~Provider() {}
    virtual Status status() = 0;
    // authData: the authenticator data with the new key in it
    virtual bool create(QWidget *window, const QString &app, const QString &user, const QByteArray &clientData, QByteArray *authData, QString *error) = 0;
    virtual bool sign(QWidget *window, const QByteArray &clientData, const QList<QByteArray> &keyIds, Signature *out, QString *error) = 0;
    virtual bool checkSignature(const QByteArray &publicKey, const QByteArray &data, const QByteArray &signature) = 0;
};
Provider *provider();
void setProvider(Provider *p);      // 0 = the Windows one again; not owned

Status status();
// Asks for the finger and makes a key for this account of this app.
bool create(QWidget *window, const QString &app, const QString &user, Key *key, QString *error);
// Asks for the finger; true when one of the keys signed our random number. usedKey: which one.
bool verify(QWidget *window, const QList<Key> &keys, QByteArray *usedKey, QString *error);

// The pieces, for the tests.
QString relyingParty();
bool readNewKey(const QByteArray &authData, Key *key);                  // also checks that it is ours and that Windows checked the person
bool checkAuthData(const QByteArray &authData);                         // same checks for a signature
struct PublicKey { int algorithm = 0; QByteArray x, y, n, e; };         // -7: ECDSA P-256 (x, y), -257: RSA (n, e)
bool readPublicKey(const QByteArray &cose, PublicKey *key, int *length = 0);
QByteArray rawEcdsa(const QByteArray &der);                             // DER signature -> 64 bytes r|s, empty when malformed
bool checkWindowsSignature(const QByteArray &publicKey, const QByteArray &data, const QByteArray &signature);   // false off Windows

} // namespace Hello

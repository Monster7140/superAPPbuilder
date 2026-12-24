#include "winhello.h"
#include "auth.h"

#include <QEventLoop>
#include <QObject>
#include <QThread>
#include <QVector>
#include <QWidget>
#include <QtEndian>

#include <cstring>
#include <functional>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace Hello {

QString relyingParty() { return QStringLiteral("superguiappbuilder.local"); }

// ================================================================ formats (WebAuthn, CBOR, DER)
namespace {

// The few CBOR items a COSE key is made of.
struct Cbor {
    const QByteArray &d;
    int pos;
    bool ok;
    Cbor(const QByteArray &data, int at) : d(data), pos(at), ok(true) {}
    quint64 head(int *major)
    {
        if (!ok || pos < 0 || pos >= d.size()) { ok = false; return 0; }
        const int b = uchar(d.at(pos++));
        *major = b >> 5;
        const int info = b & 31;
        if (info < 24) return quint64(info);
        if (info > 27) { ok = false; return 0; }
        const int n = 1 << (info - 24);
        if (d.size() - pos < n) { ok = false; return 0; }
        quint64 v = 0;
        for (int i = 0; i < n; ++i) v = (v << 8) | uchar(d.at(pos++));
        return v;
    }
    int integer()
    {
        int major = -1;
        const quint64 v = head(&major);
        if ((major != 0 && major != 1) || v > 100000) { ok = false; return 0; }
        return major == 0 ? int(v) : -1 - int(v);
    }
    QByteArray bytes()
    {
        int major = -1;
        const quint64 n = head(&major);
        if (!ok || major != 2 || n > quint64(d.size() - pos)) { ok = false; return QByteArray(); }
        const QByteArray b = d.mid(pos, int(n));
        pos += int(n);
        return b;
    }
};

QByteArray clientDataFor(const char *type)
{
    const QByteArray challenge = Auth::secureRandom(32);
    if (challenge.size() != 32) return QByteArray();
    return QByteArray("{\"type\":\"") + type + "\",\"challenge\":\""
           + challenge.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)
           + "\",\"origin\":\"" + relyingParty().toLatin1() + "\"}";
}

} // namespace

bool checkAuthData(const QByteArray &a)
{
    // 32 bytes hash of the relying party, flags, 4 bytes counter
    if (a.size() < 37) return false;
    const int flags = uchar(a.at(32));
    return Auth::constantTimeEquals(a.left(32), Auth::sha256(relyingParty().toLatin1()))
           && (flags & 0x01) && (flags & 0x04);     // someone was there, and Windows checked who
}

bool readPublicKey(const QByteArray &cose, PublicKey *key, int *length)
{
    Cbor c(cose, 0);
    int major = -1;
    const quint64 n = c.head(&major);
    if (!c.ok || major != 5 || n > 10) return false;
    PublicKey k;
    int type = 0, curve = 0;
    QByteArray first, second;
    for (quint64 i = 0; i < n && c.ok; ++i) {
        const int label = c.integer();
        if (label == 1) type = c.integer();
        else if (label == 3) k.algorithm = c.integer();
        else if (label == -1 && type == 2) curve = c.integer();
        else if (label == -1) first = c.bytes();
        else if (label == -2) (type == 2 ? first : second) = c.bytes();
        else if (label == -3) second = c.bytes();
        else return false;
    }
    if (!c.ok) return false;
    if (type == 2 && k.algorithm == -7 && curve == 1 && first.size() == 32 && second.size() == 32) { k.x = first; k.y = second; }
    else if (type == 3 && k.algorithm == -257 && first.size() >= 256 && first.size() <= 1024 && !second.isEmpty() && second.size() <= 8) { k.n = first; k.e = second; }
    else return false;
    if (key) *key = k;
    if (length) *length = c.pos;
    return true;
}

bool readNewKey(const QByteArray &a, Key *key)
{
    // after the 37 bytes above: 16 bytes maker id, 2 bytes length, key id, COSE key
    if (!checkAuthData(a) || !(uchar(a.at(32)) & 0x40) || a.size() < 55) return false;
    const int n = qFromBigEndian<quint16>(reinterpret_cast<const uchar *>(a.constData()) + 53);
    if (n < 1 || a.size() < 55 + n) return false;
    const QByteArray cose = a.mid(55 + n);
    int length = 0;
    if (!readPublicKey(cose, 0, &length)) return false;
    key->id = a.mid(55, n);
    key->publicKey = cose.left(length);
    return true;
}

QByteArray rawEcdsa(const QByteArray &der)
{
    // SEQUENCE { INTEGER r, INTEGER s }, both below 2^256: every length fits one byte
    if (der.size() < 8 || der.size() > 72 || uchar(der.at(0)) != 0x30 || uchar(der.at(1)) != der.size() - 2) return QByteArray();
    QByteArray out;
    int pos = 2;
    for (int i = 0; i < 2; ++i) {
        if (pos + 2 > der.size() || uchar(der.at(pos)) != 0x02) return QByteArray();
        const int n = uchar(der.at(pos + 1));
        if (n < 1 || n > 33 || pos + 2 + n > der.size()) return QByteArray();
        QByteArray v = der.mid(pos + 2, n);
        if (uchar(v.at(0)) & 0x80) return QByteArray();
        while (v.size() > 1 && v.at(0) == 0) v.remove(0, 1);
        if (v.size() > 32) return QByteArray();
        out += QByteArray(32 - v.size(), '\0') + v;
        pos += 2 + n;
    }
    return pos == der.size() ? out : QByteArray();
}

// ================================================================ Windows
#ifdef Q_OS_WIN
bool checkWindowsSignature(const QByteArray &publicKey, const QByteArray &data, const QByteArray &signature)
{
    PublicKey k;
    if (!readPublicKey(publicKey, &k)) return false;
    const bool rsa = k.algorithm == -257;
    QByteArray blob, sig = signature;
    if (rsa) {
        BCRYPT_RSAKEY_BLOB h;
        h.Magic = BCRYPT_RSAPUBLIC_MAGIC;
        h.BitLength = ULONG(k.n.size() * 8);
        h.cbPublicExp = ULONG(k.e.size());
        h.cbModulus = ULONG(k.n.size());
        h.cbPrime1 = h.cbPrime2 = 0;
        blob = QByteArray(reinterpret_cast<const char *>(&h), int(sizeof h)) + k.e + k.n;
    } else {
        BCRYPT_ECCKEY_BLOB h;
        h.dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
        h.cbKey = 32;
        blob = QByteArray(reinterpret_cast<const char *>(&h), int(sizeof h)) + k.x + k.y;
        sig = rawEcdsa(signature);
    }
    if (sig.isEmpty()) return false;
    QByteArray hash = Auth::sha256(data);
    BCRYPT_ALG_HANDLE alg = 0;
    BCRYPT_KEY_HANDLE key = 0;
    bool good = false;
    if (BCryptOpenAlgorithmProvider(&alg, rsa ? L"RSA" : L"ECDSA_P256", 0, 0) == 0) {
        if (BCryptImportKeyPair(alg, 0, rsa ? L"RSAPUBLICBLOB" : L"ECCPUBLICBLOB", &key, reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), 0) == 0) {
            BCRYPT_PKCS1_PADDING_INFO pad;
            pad.pszAlgId = L"SHA256";
            good = BCryptVerifySignature(key, rsa ? &pad : 0, reinterpret_cast<PUCHAR>(hash.data()), ULONG(hash.size()),
                                         reinterpret_cast<PUCHAR>(sig.data()), ULONG(sig.size()), rsa ? BCRYPT_PAD_PKCS1 : 0) == 0;
            BCryptDestroyKey(key);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return good;
}

namespace {

// From webauthn.h (API version 1; the compilers this project supports do not all have the header).
struct WaRp { DWORD version; PCWSTR id, name, icon; };
struct WaUser { DWORD version; DWORD idSize; PBYTE id; PCWSTR name, icon, displayName; };
struct WaClientData { DWORD version; DWORD size; PBYTE json; LPCWSTR hash; };
struct WaParameter { DWORD version; LPCWSTR type; LONG algorithm; };
struct WaParameters { DWORD count; WaParameter *list; };
struct WaCredential { DWORD version; DWORD idSize; PBYTE id; LPCWSTR type; };
struct WaCredentials { DWORD count; WaCredential *list; };
struct WaExtensions { DWORD count; void *list; };
struct WaMakeOptions {
    DWORD version, timeout;
    WaCredentials exclude;
    WaExtensions extensions;
    DWORD attachment;
    BOOL residentKey;
    DWORD userVerification, attestation, flags;
};
struct WaSignOptions {
    DWORD version, timeout;
    WaCredentials allow;
    WaExtensions extensions;
    DWORD attachment, userVerification, flags;
};
struct WaAttestation { DWORD version; PCWSTR format; DWORD authDataSize; PBYTE authData; };             // more follows
struct WaAssertion { DWORD version; DWORD authDataSize; PBYTE authData; DWORD signatureSize; PBYTE signature; WaCredential credential; };

struct WaApi {
    typedef HRESULT (WINAPI *Available)(BOOL *);
    typedef HRESULT (WINAPI *Make)(HWND, const WaRp *, const WaUser *, const WaParameters *, const WaClientData *, const WaMakeOptions *, WaAttestation **);
    typedef HRESULT (WINAPI *Get)(HWND, LPCWSTR, const WaClientData *, const WaSignOptions *, WaAssertion **);
    typedef void (WINAPI *FreeMake)(WaAttestation *);
    typedef void (WINAPI *FreeGet)(WaAssertion *);
    Available available;
    Make make;
    Get get;
    FreeMake freeMake;
    FreeGet freeGet;
    bool ok;
    template <typename F> static F find(HMODULE m, const char *name) { return reinterpret_cast<F>(reinterpret_cast<void *>(GetProcAddress(m, name))); }
    static HMODULE systemLibrary(const wchar_t *name)
    {
        // only the one in the Windows folder, never a file that lies next to the program
        wchar_t path[MAX_PATH + 32];
        const UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n >= MAX_PATH) return 0;
        lstrcatW(path, L"\\");
        lstrcatW(path, name);
        return LoadLibraryW(path);
    }
    WaApi() : available(0), make(0), get(0), freeMake(0), freeGet(0), ok(false)
    {
        HMODULE m = systemLibrary(L"webauthn.dll");
        if (!m) return;
        available = find<Available>(m, "WebAuthNIsUserVerifyingPlatformAuthenticatorAvailable");
        make = find<Make>(m, "WebAuthNAuthenticatorMakeCredential");
        get = find<Get>(m, "WebAuthNAuthenticatorGetAssertion");
        freeMake = find<FreeMake>(m, "WebAuthNFreeCredentialAttestation");
        freeGet = find<FreeGet>(m, "WebAuthNFreeAssertion");
        ok = available && make && get && freeMake && freeGet;
    }
};

WaApi &api()
{
    static WaApi a;
    return a;
}

// Windows Biometric Framework: is there a fingerprint reader?
bool hasFingerprintReader()
{
    typedef HRESULT (WINAPI *Enum)(ULONG, void **, SIZE_T *);
    typedef HRESULT (WINAPI *Free)(void *);
    HMODULE m = WaApi::systemLibrary(L"winbio.dll");
    if (!m) return false;
    const Enum list = WaApi::find<Enum>(m, "WinBioEnumBiometricUnits");
    const Free release = WaApi::find<Free>(m, "WinBioFree");
    void *units = 0;
    SIZE_T n = 0;
    const bool found = list && SUCCEEDED(list(0x00000008 /* WINBIO_TYPE_FINGERPRINT */, &units, &n)) && n > 0;
    if (units && release) release(units);
    FreeLibrary(m);
    return found;
}

class Worker : public QThread {
public:
    explicit Worker(const std::function<void()> &f) : m_f(f) {}
protected:
    void run() override { m_f(); }
private:
    std::function<void()> m_f;
};

// The Windows prompt blocks its caller: call it from a thread, so the app behind it keeps painting.
// Input to the app is off meanwhile.
void runBeside(const std::function<void()> &f)
{
    Worker t(f);
    QEventLoop loop;
    QObject::connect(&t, &QThread::finished, &loop, &QEventLoop::quit);
    t.start();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    t.wait();
}

QString windowsError(HRESULT hr)
{
    switch (quint32(hr)) {
    case 0x800704C7u:      // ERROR_CANCELLED
    case 0x80090036u: return QObject::tr("Cancelled.");                                                     // NTE_USER_CANCELLED
    case 0x8009000Fu: return QObject::tr("The fingerprint is already set up for this account on this PC."); // NTE_EXISTS
    case 0x80090011u: return QObject::tr("This PC has no fingerprint sign-in for this account. Sign in with the password and set it up again."); // NTE_NOT_FOUND
    case 0x800705B4u: return QObject::tr("No finger was read in time. Try again.");                         // ERROR_TIMEOUT
    default: break;
    }
    return QObject::tr("Windows Hello did not confirm it (code %1).").arg(quint32(hr), 8, 16, QLatin1Char('0'));
}

HWND handleOf(QWidget *w)
{
    return w ? reinterpret_cast<HWND>(w->window()->winId()) : GetForegroundWindow();
}

const wchar_t *wide(const QString &s) { return reinterpret_cast<const wchar_t *>(s.utf16()); }

class WindowsProvider : public Provider {
public:
    Status status() override
    {
        Status s;
        BOOL yes = FALSE;
        if (!api().ok) {
            s.reason = QObject::tr("Fingerprint sign-in needs Windows 10 (version 1903) or newer.");
        } else if (FAILED(api().available(&yes)) || !yes) {
            s.reason = QObject::tr("Windows Hello is not set up on this PC. Open Windows Settings > Accounts > Sign-in options and add a fingerprint first.");
        } else {
            s.available = true;
        }
        s.fingerprintReader = hasFingerprintReader();
        return s;
    }

    bool create(QWidget *window, const QString &app, const QString &user, const QByteArray &clientData, QByteArray *authData, QString *error) override
    {
        if (!api().ok) { if (error) *error = status().reason; return false; }
        const QString rpId = relyingParty();
        QByteArray userId = Auth::secureRandom(32), json = clientData;
        WaRp rp = {1, wide(rpId), wide(app), 0};
        WaUser u = {1, DWORD(userId.size()), reinterpret_cast<PBYTE>(userId.data()), wide(user), 0, wide(user)};
        WaParameter kinds[2] = {{1, L"public-key", -7}, {1, L"public-key", -257}};
        WaParameters ps = {2, kinds};
        WaClientData cd = {1, DWORD(json.size()), reinterpret_cast<PBYTE>(json.data()), L"SHA-256"};
        WaMakeOptions o;
        memset(&o, 0, sizeof o);
        o.version = 1;
        o.timeout = 60000;
        o.attachment = 1;          // this PC, not a phone or a USB key
        o.userVerification = 1;    // required
        o.attestation = 1;         // none
        const HWND hwnd = handleOf(window);
        HRESULT hr = E_FAIL;
        WaAttestation *made = 0;
        runBeside([&]() { hr = api().make(hwnd, &rp, &u, &ps, &cd, &o, &made); });
        if (FAILED(hr) || !made) { if (error) *error = windowsError(hr); return false; }
        *authData = QByteArray(reinterpret_cast<const char *>(made->authData), int(made->authDataSize));
        api().freeMake(made);
        return true;
    }

    bool sign(QWidget *window, const QByteArray &clientData, const QList<QByteArray> &keyIds, Signature *out, QString *error) override
    {
        if (!api().ok) { if (error) *error = status().reason; return false; }
        const QString rpId = relyingParty();
        QByteArray json = clientData;
        QList<QByteArray> ids = keyIds;
        QVector<WaCredential> allowed;
        for (int i = 0; i < ids.size(); ++i) {
            WaCredential c = {1, DWORD(ids[i].size()), reinterpret_cast<PBYTE>(ids[i].data()), L"public-key"};
            allowed << c;
        }
        WaClientData cd = {1, DWORD(json.size()), reinterpret_cast<PBYTE>(json.data()), L"SHA-256"};
        WaSignOptions o;
        memset(&o, 0, sizeof o);
        o.version = 1;
        o.timeout = 60000;
        o.allow.count = DWORD(allowed.size());
        o.allow.list = allowed.data();
        o.attachment = 1;
        o.userVerification = 1;
        const HWND hwnd = handleOf(window);
        HRESULT hr = E_FAIL;
        WaAssertion *got = 0;
        runBeside([&]() { hr = api().get(hwnd, wide(rpId), &cd, &o, &got); });
        if (FAILED(hr) || !got) { if (error) *error = windowsError(hr); return false; }
        out->authData = QByteArray(reinterpret_cast<const char *>(got->authData), int(got->authDataSize));
        out->signature = QByteArray(reinterpret_cast<const char *>(got->signature), int(got->signatureSize));
        out->keyId = QByteArray(reinterpret_cast<const char *>(got->credential.id), int(got->credential.idSize));
        api().freeGet(got);
        return true;
    }

    bool checkSignature(const QByteArray &publicKey, const QByteArray &data, const QByteArray &signature) override
    {
        return checkWindowsSignature(publicKey, data, signature);
    }
};

} // namespace
#else
bool checkWindowsSignature(const QByteArray &, const QByteArray &, const QByteArray &) { return false; }

namespace {
class WindowsProvider : public Provider {
    static QString why() { return QObject::tr("Fingerprint sign-in uses Windows Hello and works only on Windows."); }
public:
    Status status() override { Status s; s.reason = why(); return s; }
    bool create(QWidget *, const QString &, const QString &, const QByteArray &, QByteArray *, QString *error) override { if (error) *error = why(); return false; }
    bool sign(QWidget *, const QByteArray &, const QList<QByteArray> &, Signature *, QString *error) override { if (error) *error = why(); return false; }
    bool checkSignature(const QByteArray &, const QByteArray &, const QByteArray &) override { return false; }
};
} // namespace
#endif

// ================================================================ what the app calls
static Provider *g_provider = 0;

Provider *provider()
{
    static WindowsProvider windows;
    return g_provider ? g_provider : &windows;
}
void setProvider(Provider *p) { g_provider = p; }

Status status() { return provider()->status(); }

bool create(QWidget *window, const QString &app, const QString &user, Key *key, QString *error)
{
    const QByteArray clientData = clientDataFor("webauthn.create");
    QByteArray authData;
    if (clientData.isEmpty()) { if (error) *error = QObject::tr("No secure random numbers are available on this PC."); return false; }
    if (!provider()->create(window, app, user, clientData, &authData, error)) return false;
    if (!readNewKey(authData, key)) {
        if (error) *error = QObject::tr("Windows Hello gave an answer this app cannot use.");
        return false;
    }
    return true;
}

bool verify(QWidget *window, const QList<Key> &keys, QByteArray *usedKey, QString *error)
{
    if (keys.isEmpty()) { if (error) *error = QObject::tr("No fingerprint is set up in this app yet."); return false; }
    const QByteArray clientData = clientDataFor("webauthn.get");
    if (clientData.isEmpty()) { if (error) *error = QObject::tr("No secure random numbers are available on this PC."); return false; }
    QList<QByteArray> ids;
    foreach (const Key &k, keys) ids << k.id;
    Signature s;
    if (!provider()->sign(window, clientData, ids, &s, error)) return false;
    foreach (const Key &k, keys) {
        if (k.id != s.keyId) continue;
        if (checkAuthData(s.authData) && provider()->checkSignature(k.publicKey, s.authData + Auth::sha256(clientData), s.signature)) {
            if (usedKey) *usedKey = k.id;
            return true;
        }
    }
    if (error) *error = QObject::tr("The fingerprint could not be confirmed.");
    return false;
}

} // namespace Hello

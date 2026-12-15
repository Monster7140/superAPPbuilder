// Single-file launcher for exported apps.
//
// An exported "single file" app is this small program followed by a bundle: the app's runtime
// player (with the project and database payload), the Qt DLLs and plugins, the Visual C++
// runtime and, if the app uses Python, a portable Python. Every file is zlib-compressed.
//
// On start the launcher unpacks the bundle once into a per-user cache folder
// (%LOCALAPPDATA%\SGAB Apps\<app>\<stamp> on Windows, ~/.cache/sgab-apps/... elsewhere),
// then starts the player from there with the same arguments and returns its exit code.
// Later starts find the cache and start immediately. A new export has a new stamp, so it
// never runs stale files. The launcher uses only the C++ standard library and the OS API
// (no Qt, static C runtime on MSVC), so the one .exe needs nothing installed on the PC.
//
// Bundle layout (all integers little-endian), appended after the launcher binary:
//   [file data ...][index][trailer]
//   index:   u32 version(1), u32 nameLen, name (UTF-8), u32 stampLen, stamp, u32 count,
//            count x { u32 pathLen, path (UTF-8, '/'), u64 offset (from bundle start),
//                      u64 compressedSize, u64 size, u32 flags (1 = main program, 2 = executable) }
//   trailer: u64 bundleStart, u64 indexOffset (from bundle start), u64 indexSize, 8-byte magic "SGAB1EXE"
//   Each file's data is the output of qCompress(): u32 big-endian size + zlib stream.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace {

// ---------------------------------------------------------------------------------------------
// Inflate (RFC 1951), table-driven canonical Huffman decoding.
// ---------------------------------------------------------------------------------------------
class Inflater {
public:
    Inflater(const uint8_t *in, size_t len, std::vector<uint8_t> &out) : m_in(in), m_len(len), m_out(out) {}

    void run()
    {
        int last;
        do {
            last = bits(1);
            int type = bits(2);
            if (type == 0) stored();
            else if (type == 1) fixed();
            else if (type == 2) dynamic();
            else throw std::runtime_error("invalid deflate block");
        } while (!last);
    }

private:
    enum { MAXBITS = 15, FASTBITS = 9 };
    struct Huffman {
        short count[MAXBITS + 1];
        short symbol[320];
        // fast table: (length << 9) | symbol for codes of up to FASTBITS bits, 0 when longer
        uint16_t fast[1 << FASTBITS];
    };

    const uint8_t *m_in;
    size_t m_len;
    size_t m_pos = 0;
    uint64_t m_buf = 0;
    int m_cnt = 0;
    std::vector<uint8_t> &m_out;

    void need(int n)
    {
        while (m_cnt < n) {
            if (m_pos >= m_len) {
                // Peeking past the end reads zero bits (the size and checksum checks catch real truncation).
                m_cnt += 8;
                m_pos++;
                if (m_pos > m_len + 8) throw std::runtime_error("compressed data is truncated");
                continue;
            }
            m_buf |= uint64_t(m_in[m_pos++]) << m_cnt;
            m_cnt += 8;
        }
    }
    int bits(int n)
    {
        if (n == 0) return 0;
        need(n);
        int v = int(m_buf & ((1u << n) - 1));
        m_buf >>= n;
        m_cnt -= n;
        return v;
    }

    static int reverse(int code, int len)
    {
        int r = 0;
        for (int i = 0; i < len; ++i) { r = (r << 1) | (code & 1); code >>= 1; }
        return r;
    }

    static int build(Huffman &h, const short *length, int n)
    {
        std::memset(h.count, 0, sizeof(h.count));
        std::memset(h.fast, 0, sizeof(h.fast));
        for (int s = 0; s < n; ++s) h.count[length[s]]++;
        if (h.count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len <= MAXBITS; ++len) {
            left <<= 1;
            left -= h.count[len];
            if (left < 0) return left;
        }
        short offs[MAXBITS + 1];
        offs[1] = 0;
        for (int len = 1; len < MAXBITS; ++len) offs[len + 1] = offs[len] + h.count[len];
        for (int s = 0; s < n; ++s)
            if (length[s] != 0) h.symbol[offs[length[s]]++] = short(s);
        // fast table: walk canonical codes in order
        int code = 0, index = 0;
        for (int len = 1; len <= FASTBITS; ++len) {
            for (int i = 0; i < h.count[len]; ++i, ++code, ++index) {
                int rev = reverse(code, len);
                for (int fill = rev; fill < (1 << FASTBITS); fill += (1 << len))
                    h.fast[fill] = uint16_t((len << 9) | h.symbol[index]);
            }
            code <<= 1;
        }
        return left;
    }

    int decode(const Huffman &h)
    {
        need(FASTBITS);
        uint16_t e = h.fast[m_buf & ((1u << FASTBITS) - 1)];
        if (e) {
            int len = e >> 9;
            m_buf >>= len;
            m_cnt -= len;
            return e & 0x1FF;
        }
        // slow path, bit by bit (codes longer than FASTBITS)
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= MAXBITS; ++len) {
            code |= bits(1);
            int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        throw std::runtime_error("invalid Huffman code");
    }

    void stored()
    {
        m_buf = 0;   // drop the rest of the current byte
        // bytes already loaded into the bit buffer beyond the current byte must be returned
        m_pos -= size_t(m_cnt / 8);
        m_cnt = 0;
        if (m_pos + 4 > m_len) throw std::runtime_error("stored block is truncated");
        unsigned len = m_in[m_pos] | (m_in[m_pos + 1] << 8);
        unsigned nlen = m_in[m_pos + 2] | (m_in[m_pos + 3] << 8);
        m_pos += 4;
        if (len != (~nlen & 0xFFFFu)) throw std::runtime_error("stored block length mismatch");
        if (m_pos + len > m_len) throw std::runtime_error("stored block is truncated");
        m_out.insert(m_out.end(), m_in + m_pos, m_in + m_pos + len);
        m_pos += len;
    }

    void codes(const Huffman &lencode, const Huffman &distcode)
    {
        static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = decode(lencode);
            if (sym < 256) {
                m_out.push_back(uint8_t(sym));
            } else if (sym == 256) {
                return;
            } else {
                sym -= 257;
                if (sym >= 29) throw std::runtime_error("invalid length symbol");
                size_t len = size_t(lbase[sym] + bits(lext[sym]));
                int ds = decode(distcode);
                if (ds >= 30) throw std::runtime_error("invalid distance symbol");
                size_t dist = size_t(dbase[ds] + bits(dext[ds]));
                if (dist > m_out.size()) throw std::runtime_error("distance too far back");
                size_t from = m_out.size() - dist;
                m_out.reserve(m_out.size() + len);
                for (size_t i = 0; i < len; ++i) m_out.push_back(m_out[from + i]);
            }
        }
    }

    void fixed()
    {
        static Huffman lencode, distcode;
        static bool built = false;
        if (!built) {
            short lengths[288];
            int s = 0;
            for (; s < 144; ++s) lengths[s] = 8;
            for (; s < 256; ++s) lengths[s] = 9;
            for (; s < 280; ++s) lengths[s] = 7;
            for (; s < 288; ++s) lengths[s] = 8;
            build(lencode, lengths, 288);
            for (s = 0; s < 30; ++s) lengths[s] = 5;
            build(distcode, lengths, 30);
            built = true;
        }
        codes(lencode, distcode);
    }

    void dynamic()
    {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        short lengths[320];
        int nlen = bits(5) + 257;
        int ndist = bits(5) + 1;
        int ncode = bits(4) + 4;
        if (nlen > 286 || ndist > 30) throw std::runtime_error("bad dynamic block counts");
        int index;
        for (index = 0; index < ncode; ++index) lengths[order[index]] = short(bits(3));
        for (; index < 19; ++index) lengths[order[index]] = 0;
        Huffman lencode, distcode;
        if (build(lencode, lengths, 19) != 0) throw std::runtime_error("incomplete code length code");
        index = 0;
        while (index < nlen + ndist) {
            int sym = decode(lencode);
            if (sym < 16) {
                lengths[index++] = short(sym);
            } else {
                int len = 0, rep;
                if (sym == 16) {
                    if (index == 0) throw std::runtime_error("repeat with no first length");
                    len = lengths[index - 1];
                    rep = 3 + bits(2);
                } else if (sym == 17) {
                    rep = 3 + bits(3);
                } else {
                    rep = 11 + bits(7);
                }
                if (index + rep > nlen + ndist) throw std::runtime_error("too many lengths");
                while (rep--) lengths[index++] = short(len);
            }
        }
        if (lengths[256] == 0) throw std::runtime_error("no end-of-block code");
        int err = build(lencode, lengths, nlen);
        if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1)) throw std::runtime_error("bad literal/length code");
        err = build(distcode, lengths + nlen, ndist);
        if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1)) throw std::runtime_error("bad distance code");
        codes(lencode, distcode);
    }
};

// qCompress() format: u32 big-endian uncompressed size, then a zlib stream (2-byte header,
// deflate data, Adler-32).
std::vector<uint8_t> qUncompress(const std::vector<uint8_t> &data)
{
    if (data.size() < 4) throw std::runtime_error("compressed entry is too short");
    size_t expected = (size_t(data[0]) << 24) | (size_t(data[1]) << 16) | (size_t(data[2]) << 8) | size_t(data[3]);
    std::vector<uint8_t> out;
    if (expected == 0) return out;
    if (data.size() < 6) throw std::runtime_error("compressed entry is too short");
    if ((data[4] & 0x0F) != 8 || ((data[4] << 8) | data[5]) % 31 != 0) throw std::runtime_error("not a zlib stream");
    out.reserve(expected);
    Inflater inf(data.data() + 6, data.size() - 6, out);
    inf.run();
    if (out.size() != expected) throw std::runtime_error("unpacked size does not match");
    // Adler-32 check
    uint32_t a = 1, b = 0;
    size_t i = 0;
    while (i < out.size()) {
        size_t chunk = std::min<size_t>(out.size() - i, 5552);
        for (size_t k = 0; k < chunk; ++k) { a += out[i + k]; b += a; }
        a %= 65521;
        b %= 65521;
        i += chunk;
    }
    uint32_t adler = (b << 16) | a;
    size_t n = data.size();
    uint32_t stored = (uint32_t(data[n - 4]) << 24) | (uint32_t(data[n - 3]) << 16) | (uint32_t(data[n - 2]) << 8) | data[n - 1];
    if (adler != stored) throw std::runtime_error("checksum mismatch (the file is damaged)");
    return out;
}

// ---------------------------------------------------------------------------------------------
// Platform helpers
// ---------------------------------------------------------------------------------------------
#ifdef _WIN32
std::wstring widen(const std::string &s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), 0, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
    return w;
}
typedef std::wstring Path;
const wchar_t kSep = L'\\';
Path fromUtf8Rel(const std::string &rel)
{
    Path p = widen(rel);
    for (size_t i = 0; i < p.size(); ++i) if (p[i] == L'/') p[i] = L'\\';
    return p;
}
void fail(const std::string &msg)
{
    MessageBoxW(0, widen(msg).c_str(), L"App", MB_ICONERROR | MB_OK);
    std::exit(9);
}
Path selfPath()
{
    std::wstring buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(0, &buf[0], DWORD(buf.size()));
    buf.resize(n);
    return buf;
}
bool exists(const Path &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
void makeDirs(const Path &p)
{
    for (size_t i = 3; i <= p.size(); ++i)
        if (i == p.size() || p[i] == L'\\') CreateDirectoryW(p.substr(0, i).c_str(), 0);
}
FILE *openFile(const Path &p, const char *mode) { return _wfopen(p.c_str(), widen(mode).c_str()); }
Path cacheRoot()
{
    const wchar_t *v = _wgetenv(L"LOCALAPPDATA");
    if (v && *v) return Path(v) + L"\\SGAB Apps";
    wchar_t tmp[MAX_PATH + 1];
    GetTempPathW(MAX_PATH, tmp);
    return Path(tmp) + L"SGAB Apps";
}
Path tempRoot()
{
    wchar_t tmp[MAX_PATH + 1];
    GetTempPathW(MAX_PATH, tmp);
    return Path(tmp) + L"SGAB Apps";
}
bool renameDir(const Path &from, const Path &to) { return MoveFileW(from.c_str(), to.c_str()) != 0; }
void removeTree(const Path &dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            Path c = dir + L"\\" + n;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) removeTree(c);
            else { SetFileAttributesW(c.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(c.c_str()); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}
std::string pidText() { return std::to_string(unsigned(GetCurrentProcessId())); }
void setExecutable(const Path &) {}
Path dirOf(const Path &p)
{
    size_t i = p.find_last_of(L"\\/");
    return i == Path::npos ? Path(L".") : p.substr(0, i);
}

// The command line after argv[0], kept exactly as the user's program received it.
std::wstring restOfCommandLine()
{
    const wchar_t *c = GetCommandLineW();
    bool quoted = false;
    while (*c && (quoted || (*c != L' ' && *c != L'\t'))) {
        if (*c == L'"') quoted = !quoted;
        ++c;
    }
    while (*c == L' ' || *c == L'\t') ++c;
    return c;
}

int runProgram(const Path &program, const Path &appDir, const Path &selfExe, int, char **)
{
    SetEnvironmentVariableW(L"SGAB_APP_DIR", appDir.c_str());
    SetEnvironmentVariableW(L"SGAB_APP_EXE", selfExe.c_str());
    std::wstring cmd = L"\"" + program + L"\"";
    std::wstring rest = restOfCommandLine();
    if (!rest.empty()) cmd += L" " + rest;
    STARTUPINFOW si;
    std::memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    GetStartupInfoW(&si);
    PROCESS_INFORMATION pi;
    std::memset(&pi, 0, sizeof(pi));
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    if (!CreateProcessW(program.c_str(), &buf[0], 0, 0, TRUE, 0, 0, 0, &si, &pi))
        fail("The app could not be started (error " + std::to_string(unsigned(GetLastError())) + ").");
    // Let the app's window come to the front (the launcher has no window of its own).
    AllowSetForegroundWindow(pi.dwProcessId);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(code);
}
#else
typedef std::string Path;
const char kSep = '/';
Path fromUtf8Rel(const std::string &rel) { return rel; }
void fail(const std::string &msg)
{
    std::fprintf(stderr, "%s\n", msg.c_str());
    std::exit(9);
}
Path selfPath()
{
    std::vector<char> buf(4096);
    ssize_t n = readlink("/proc/self/exe", &buf[0], buf.size() - 1);
    if (n <= 0) fail("Cannot find the program file.");
    return Path(&buf[0], size_t(n));
}
bool exists(const Path &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}
void makeDirs(const Path &p)
{
    for (size_t i = 1; i <= p.size(); ++i)
        if (i == p.size() || p[i] == '/') mkdir(p.substr(0, i).c_str(), 0755);
}
FILE *openFile(const Path &p, const char *mode) { return std::fopen(p.c_str(), mode); }
Path cacheRoot()
{
    const char *x = std::getenv("XDG_CACHE_HOME");
    if (x && *x) return Path(x) + "/sgab-apps";
    const char *h = std::getenv("HOME");
    if (h && *h) return Path(h) + "/.cache/sgab-apps";
    return "/tmp/sgab-apps";
}
Path tempRoot() { return "/tmp/sgab-apps-" + std::to_string(unsigned(getuid())); }
bool renameDir(const Path &from, const Path &to) { return std::rename(from.c_str(), to.c_str()) == 0; }
void removeTree(const Path &dir)
{
    std::string cmd = "rm -rf '" + dir + "'";
    if (dir.find('\'') == std::string::npos) { int r = std::system(cmd.c_str()); (void)r; }
}
std::string pidText() { return std::to_string(unsigned(getpid())); }
void setExecutable(const Path &p) { chmod(p.c_str(), 0755); }
Path dirOf(const Path &p)
{
    size_t i = p.find_last_of('/');
    return i == Path::npos ? Path(".") : p.substr(0, i);
}
int runProgram(const Path &program, const Path &appDir, const Path &selfExe, int argc, char **argv)
{
    setenv("SGAB_APP_DIR", appDir.c_str(), 1);
    setenv("SGAB_APP_EXE", selfExe.c_str(), 1);
    std::vector<char *> args;
    args.push_back(const_cast<char *>(program.c_str()));
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(0);
    execv(program.c_str(), &args[0]);
    fail("The app could not be started: " + std::string(std::strerror(errno)));
    return 9;
}
#endif

// ---------------------------------------------------------------------------------------------
// Bundle reading
// ---------------------------------------------------------------------------------------------
struct Entry {
    std::string path;
    uint64_t offset, csize, size;
    uint32_t flags;
};

uint32_t rd32(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t rd64(const uint8_t *p) { return uint64_t(rd32(p)) | (uint64_t(rd32(p + 4)) << 32); }

bool seekTo(FILE *f, uint64_t pos)
{
#ifdef _WIN32
    return _fseeki64(f, static_cast<long long>(pos), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(pos), SEEK_SET) == 0;
#endif
}
uint64_t fileSize(FILE *f)
{
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END);
    return uint64_t(_ftelli64(f));
#else
    fseeko(f, 0, SEEK_END);
    return uint64_t(ftello(f));
#endif
}

std::string safeName(const std::string &s)
{
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        r += (std::isalnum(c) || c == '-' || c == '_' || c == ' ') ? char(c) : '_';
    }
    while (!r.empty() && r[r.size() - 1] == ' ') r.erase(r.size() - 1);
    return r.empty() ? std::string("App") : r;
}

bool extractAll(FILE *f, uint64_t start, const std::vector<Entry> &entries, const Path &target, std::string *error)
{
    try {
        std::vector<uint8_t> comp;
        for (size_t i = 0; i < entries.size(); ++i) {
            const Entry &e = entries[i];
            if (e.path.find("..") != std::string::npos || e.path.empty() || e.path[0] == '/' || e.path.find(':') != std::string::npos)
                throw std::runtime_error("unsafe path in bundle: " + e.path);
            comp.resize(size_t(e.csize));
            if (!seekTo(f, start + e.offset) || (e.csize && std::fread(&comp[0], 1, comp.size(), f) != comp.size()))
                throw std::runtime_error("cannot read " + e.path);
            std::vector<uint8_t> data = qUncompress(comp);
            if (data.size() != e.size) throw std::runtime_error("wrong size for " + e.path);
            Path out = target + kSep + fromUtf8Rel(e.path);
            makeDirs(dirOf(out));
            FILE *o = openFile(out, "wb");
            if (!o) throw std::runtime_error("cannot write " + e.path);
            bool ok = data.empty() || std::fwrite(&data[0], 1, data.size(), o) == data.size();
            ok = (std::fclose(o) == 0) && ok;
            if (!ok) throw std::runtime_error("cannot write " + e.path + " (disk full?)");
            if (e.flags & 3) setExecutable(out);
        }
        FILE *m = openFile(target + kSep + fromUtf8Rel(".complete"), "wb");
        if (!m) throw std::runtime_error("cannot write the marker file");
        std::fclose(m);
        return true;
    } catch (const std::exception &ex) {
        if (error) *error = ex.what();
        return false;
    }
}

} // namespace

#if defined(_WIN32)
int run(int argc, char **argv);
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return run(0, 0); }
int run(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    const Path self = selfPath();
    FILE *f = openFile(self, "rb");
    if (!f) fail("Cannot open the program file.");
    uint64_t total = fileSize(f);
    uint8_t trailer[32];
    if (total < 32 || !seekTo(f, total - 32) || std::fread(trailer, 1, 32, f) != 32 || std::memcmp(trailer + 24, "SGAB1EXE", 8) != 0)
        fail("This program contains no app (the bundle is missing).");
    const uint64_t start = rd64(trailer), indexOff = rd64(trailer + 8), indexSize = rd64(trailer + 16);
    if (start + indexOff + indexSize + 32 != total || indexSize > 64u * 1024u * 1024u) fail("The app bundle is damaged.");
    std::vector<uint8_t> idx(static_cast<size_t>(indexSize));
    if (!seekTo(f, start + indexOff) || std::fread(&idx[0], 1, idx.size(), f) != idx.size()) fail("The app bundle is damaged.");

    // parse the index
    std::string name, stamp;
    std::vector<Entry> entries;
    size_t p = 0;
    try {
        auto need = [&](size_t n) { if (p + n > idx.size()) throw std::runtime_error("index"); };
        auto str = [&]() -> std::string { need(4); uint32_t n = rd32(&idx[p]); p += 4; need(n); std::string s((const char *)&idx[p], n); p += n; return s; };
        need(4);
        if (rd32(&idx[p]) != 1) throw std::runtime_error("version");
        p += 4;
        name = str();
        stamp = str();
        need(4);
        uint32_t count = rd32(&idx[p]);
        p += 4;
        for (uint32_t i = 0; i < count; ++i) {
            Entry e;
            e.path = str();
            need(28);
            e.offset = rd64(&idx[p]);
            e.csize = rd64(&idx[p + 8]);
            e.size = rd64(&idx[p + 16]);
            e.flags = rd32(&idx[p + 24]);
            p += 28;
            entries.push_back(e);
        }
    } catch (...) {
        fail("The app bundle index is damaged.");
    }
    std::string mainRel;
    for (size_t i = 0; i < entries.size(); ++i) if (entries[i].flags & 1) mainRel = entries[i].path;
    if (mainRel.empty()) fail("The app bundle has no main program.");

    // Unpack once per stamp; try the per-user cache first, then the temp folder.
    const std::string folder = safeName(name) + std::string(1, char(kSep)) + safeName(stamp);
    Path roots[2] = {cacheRoot(), tempRoot()};
    Path dir;
    std::string lastError;
    for (int r = 0; r < 2 && dir.empty(); ++r) {
        Path target = roots[r] + kSep + fromUtf8Rel(folder);
        if (exists(target + kSep + fromUtf8Rel(".complete")) && exists(target + kSep + fromUtf8Rel(mainRel))) { dir = target; break; }
        Path tmp = target + fromUtf8Rel(".part" + pidText());
        removeTree(tmp);
        makeDirs(tmp);
        if (!extractAll(f, start, entries, tmp, &lastError)) { removeTree(tmp); continue; }
        if (renameDir(tmp, target)) { dir = target; break; }
        // another copy of the app finished unpacking first: use that one
        removeTree(tmp);
        if (exists(target + kSep + fromUtf8Rel(".complete"))) { dir = target; break; }
        // a damaged old folder without the marker: replace it
        removeTree(target);
        makeDirs(tmp);
        if (extractAll(f, start, entries, tmp, &lastError) && renameDir(tmp, target)) { dir = target; break; }
        removeTree(tmp);
    }
    std::fclose(f);
    if (dir.empty()) fail("The app could not be unpacked: " + lastError);
    return runProgram(dir + kSep + fromUtf8Rel(mainRel), dirOf(self), self, argc, argv);
}

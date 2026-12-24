#include "transpiler.h"

#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QVector>

namespace Transpiler {

namespace {

// ---------------------------------------------------------------- literal masking
// String literals and comments are replaced by single private-use characters so regex
// transformations never touch them; restore() puts them back.
const ushort kMaskBase = 0xE000;
const ushort kMaskMax = 0xF8FF;

struct Masked {
    QString text;
    QStringList literals;
    QChar add(const QString &lit)
    {
        literals << lit;
        return QChar(ushort(kMaskBase + literals.size() - 1));
    }
    QString restore(const QString &s) const
    {
        QString out;
        out.reserve(s.size() + 64);
        for (int i = 0; i < s.size(); ++i) {
            ushort u = s.at(i).unicode();
            if (u >= kMaskBase && u <= kMaskMax && int(u - kMaskBase) < literals.size()) out += literals.at(u - kMaskBase);
            else out += s.at(i);
        }
        return out;
    }
};

bool isMask(QChar c)
{
    return c.unicode() >= kMaskBase && c.unicode() <= kMaskMax;
}

QString jsString(const QString &content)
{
    QString out = QStringLiteral("\"");
    for (int i = 0; i < content.size(); ++i) {
        QChar c = content.at(i);
        if (c == '"') out += QLatin1String("\\\"");
        else if (c == '\\') out += QLatin1String("\\\\");
        else if (c == '\n') out += QLatin1String("\\n");
        else if (c == '\r') out += QLatin1String("\\r");
        else if (c == '\t') out += QLatin1String("\\t");
        else out += c;
    }
    return out + '"';
}

int matching(const QString &s, int openPos, QChar open, QChar close)
{
    int depth = 0;
    for (int i = openPos; i < s.size(); ++i) {
        if (s.at(i) == open) ++depth;
        else if (s.at(i) == close) { if (--depth == 0) return i; }
    }
    return -1;
}

QStringList splitTopLevel(const QString &s, QChar sep, bool angle = false)
{
    QStringList parts;
    int depth = 0;
    QString cur;
    for (int i = 0; i < s.size(); ++i) {
        QChar c = s.at(i);
        if (c == '(' || c == '[' || c == '{' || (angle && c == '<')) ++depth;
        else if (c == ')' || c == ']' || c == '}' || (angle && c == '>')) --depth;
        if (c == sep && depth == 0) { parts << cur; cur.clear(); continue; }
        cur += c;
    }
    parts << cur;
    return parts;
}

// Replaces text keeping every newline, so line numbers do not move.
QString blankKeepingLines(const QString &s)
{
    QString out;
    foreach (QChar c, s) out += (c == '\n') ? QChar('\n') : QChar(' ');
    return out;
}

QString lcfirst(const QString &s)
{
    if (s.isEmpty()) return s;
    // Keep all-caps names such as "HTML" readable: only lower the first letter.
    return s.left(1).toLower() + s.mid(1);
}

// db.Query -> db.query, Grid1.Text -> grid1.text for widget/API names (case-insensitive base).
QString fixKnownMembers(const QString &code, const QStringList &knownNames)
{
    if (knownNames.isEmpty()) return code;
    QHash<QString, QString> canon;
    foreach (const QString &n, knownNames) canon.insert(n.toLower(), n);
    static const QRegularExpression re(QStringLiteral("(?<![\\w.])([A-Za-z_]\\w*)\\s*\\.\\s*([A-Za-z_]\\w*)"));
    QString out;
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(code);
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        QString base = m.captured(1);
        if (!canon.contains(base.toLower())) continue;
        out += code.mid(last, m.capturedStart() - last);
        out += canon.value(base.toLower()) + '.' + lcfirst(m.captured(2));
        last = m.capturedEnd();
    }
    out += code.mid(last);
    return out;
}

// ================================================================ C# / Java / C++

Masked maskCFamily(const QString &src, const QString &lang)
{
    Masked m;
    const int n = src.size();
    int i = 0;
    while (i < n) {
        QChar c = src.at(i);
        QChar next = i + 1 < n ? src.at(i + 1) : QChar();
        if (c == '/' && next == '/') {
            int end = src.indexOf('\n', i);
            if (end < 0) end = n;
            m.text += m.add(src.mid(i, end - i));
            i = end;
        } else if (c == '/' && next == '*') {
            int end = src.indexOf(QLatin1String("*/"), i + 2);
            end = end < 0 ? n : end + 2;
            QString body = src.mid(i, end - i);
            // keep newlines outside the mask so line numbers survive
            QStringList lines = body.split('\n');
            for (int k = 0; k < lines.size(); ++k) {
                QString part = lines.at(k);
                if (lines.size() > 1) {
                    if (k == 0) part = part + QStringLiteral(" */");
                    else if (k == lines.size() - 1) part = QStringLiteral("/* ") + part;
                    else part = QStringLiteral("/* ") + part + QStringLiteral(" */");
                }
                m.text += m.add(part);
                if (k + 1 < lines.size()) m.text += '\n';
            }
            i = end;
        } else if (lang == QLatin1String("csharp") && c == '@' && next == '"') {
            // verbatim string
            int j = i + 2;
            QString content;
            while (j < n) {
                if (src.at(j) == '"') {
                    if (j + 1 < n && src.at(j + 1) == '"') { content += '"'; j += 2; continue; }
                    break;
                }
                content += src.at(j++);
            }
            m.text += m.add(jsString(content));
            i = j + 1;
        } else if (lang == QLatin1String("csharp") && c == '$' && next == '"') {
            // interpolated string -> ("a" + (expr) + "b")
            int j = i + 2;
            QString lit;
            QString out = QStringLiteral("(");
            bool first = true;
            while (j < n && src.at(j) != '"') {
                QChar d = src.at(j);
                if (d == '\\' && j + 1 < n) { lit += d; lit += src.at(j + 1); j += 2; continue; }
                if (d == '{' && j + 1 < n && src.at(j + 1) == '{') { lit += '{'; j += 2; continue; }
                if (d == '}' && j + 1 < n && src.at(j + 1) == '}') { lit += '}'; j += 2; continue; }
                if (d == '{') {
                    int close = matching(src, j, '{', '}');
                    if (close < 0) break;
                    QString expr = src.mid(j + 1, close - j - 1);
                    QString fmt;
                    int colon = expr.lastIndexOf(':');
                    if (colon > 0 && !expr.contains('?') && !expr.contains('"')) { fmt = expr.mid(colon + 1); expr = expr.left(colon); }
                    if (!first) out += QLatin1String(" + ");
                    out += m.add('"' + lit + '"');
                    if (fmt.isEmpty()) out += QStringLiteral(" + __str(") + expr + ')';
                    else out += QStringLiteral(" + __numfmt(") + expr + QStringLiteral(", ") + m.add(jsString(fmt)) + ')';
                    lit.clear();
                    first = false;
                    j = close + 1;
                    continue;
                }
                lit += d;
                ++j;
            }
            if (!first) out += QLatin1String(" + ");
            out += m.add('"' + lit + '"') + ')';
            m.text += out;
            i = j + 1;
        } else if (lang == QLatin1String("cpp") && c == 'R' && next == '"' && (i == 0 || !src.at(i - 1).isLetterOrNumber())) {
            int open = src.indexOf('(', i + 2);
            QString delim = src.mid(i + 2, open - i - 2);
            QString endTok = ')' + delim + '"';
            int end = src.indexOf(endTok, open);
            if (open < 0 || end < 0) { m.text += c; ++i; continue; }
            m.text += m.add(jsString(src.mid(open + 1, end - open - 1)));
            i = end + endTok.size();
        } else if (c == '"' || c == '\'') {
            int j = i + 1;
            while (j < n && src.at(j) != c && src.at(j) != '\n') {
                if (src.at(j) == '\\') ++j;
                ++j;
            }
            QString lit = src.mid(i, qMin(j, n - 1) - i + 1);
            if (c == '\'') lit = '"' + lit.mid(1, lit.size() - 2).replace("\"", "\\\"").replace("\\'", "'") + '"';
            m.text += m.add(lit);
            i = j + 1;
        } else {
            m.text += c;
            ++i;
        }
    }
    return m;
}

const QSet<QString> &cKeywords()
{
    static QSet<QString> k;
    if (k.isEmpty()) {
        const char *words[] = {"return", "else", "new", "delete", "throw", "case", "goto", "typeof", "instanceof", "using", "yield",
                               "await", "do", "in", "of", "if", "for", "foreach", "while", "switch", "catch", "try", "finally",
                               "sizeof", "operator", "template", "typename", "class", "struct", "namespace", "enum", "break",
                               "continue", "default", "print", "echo", "lock", "checked", "unchecked", "fixed", "is", "as",
                               "public", "private", "protected", "internal", "static", "virtual", "override", "async", "final",
                               "inline", "extern", "const", "readonly", "sealed", "abstract", "synchronized", "volatile", "function",
                               "var_dummy", 0};
        for (int i = 0; words[i]; ++i) k.insert(QLatin1String(words[i]));
    }
    return k;
}

QString convertParams(const QString &params)
{
    QString p = params.trimmed();
    if (p.isEmpty() || p == QLatin1String("void")) return QString();
    QStringList out;
    foreach (QString part, splitTopLevel(p, ',', true)) {
        int eq = part.indexOf('=');
        if (eq >= 0) part = part.left(eq);
        part = part.trimmed();
        if (part == QLatin1String("...")) continue;
        static const QRegularExpression name(QStringLiteral("([A-Za-z_]\\w*)\\s*(\\[\\s*\\])*\\s*$"));
        QRegularExpressionMatch m = name.match(part);
        if (m.hasMatch()) out << m.captured(1);
    }
    return out.join(QStringLiteral(", "));
}

// Removes class/namespace/struct/interface wrappers (their bodies stay, flattened).
void flattenTypes(QString &t)
{
    static const QRegularExpression re(QStringLiteral(
        "(?:\\b(?:public|private|protected|internal|static|sealed|partial|abstract|final|export)\\s+)*"
        "\\b(class|namespace|struct|interface|module)\\s+[\\w.:]+(?:\\s*<[^{};]*>)?[^{;()]*\\{"));
    int guard = 0;
    for (;;) {
        QRegularExpressionMatch m = re.match(t);
        if (!m.hasMatch() || ++guard > 500) break;
        int open = m.capturedEnd() - 1;
        int close = matching(t, open, '{', '}');
        if (close < 0) break;
        t.replace(close, 1, QStringLiteral(" "));
        if (close + 1 < t.size() && t.at(close + 1) == ';') t[close + 1] = ' ';
        t.replace(m.capturedStart(), m.capturedLength(), blankKeepingLines(m.captured(0)));
    }
}

int operandEnd(const QString &t, int pos)
{
    int i = pos;
    while (i < t.size() && t.at(i) == ' ') ++i;
    if (i >= t.size()) return i;
    if (t.at(i) == '(') { int c = matching(t, i, '(', ')'); return c < 0 ? t.size() : c + 1; }
    if (t.at(i) == '-' || t.at(i) == '!') ++i;
    while (i < t.size()) {
        QChar c = t.at(i);
        if (c.isLetterOrNumber() || c == '_' || c == '.' || isMask(c)) { ++i; continue; }
        if (c == '(') { int m = matching(t, i, '(', ')'); if (m < 0) return t.size(); i = m + 1; continue; }
        if (c == '[') { int m = matching(t, i, '[', ']'); if (m < 0) return t.size(); i = m + 1; continue; }
        break;
    }
    return i;
}

void convertForeach(QString &t, const QString &lang, int &counter)
{
    static const QRegularExpression kw(QStringLiteral("\\b(foreach|for)\\s*\\("));
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = kw.match(t, from);
        if (!m.hasMatch()) break;
        int open = m.capturedEnd() - 1;
        int close = matching(t, open, '(', ')');
        if (close < 0) break;
        QString inner = t.mid(open + 1, close - open - 1);
        QString decl, coll;
        bool isEach = false;
        if (m.captured(1) == QLatin1String("foreach")) {
            static const QRegularExpression inRe(QStringLiteral("^(.*?)\\s+in\\s+(.*)$"), QRegularExpression::DotMatchesEverythingOption);
            QRegularExpressionMatch im = inRe.match(inner);
            if (im.hasMatch()) { decl = im.captured(1); coll = im.captured(2); isEach = true; }
        } else if (!splitTopLevel(inner, ';').isEmpty() && splitTopLevel(inner, ';').size() == 1) {
            // Java / C++ range-for: for (Type x : coll)
            int depth = 0;
            for (int i = 0; i < inner.size(); ++i) {
                QChar c = inner.at(i);
                if (c == '(' || c == '[' || c == '<') ++depth;
                else if (c == ')' || c == ']' || c == '>') --depth;
                else if (c == ':' && depth == 0 && (i + 1 >= inner.size() || inner.at(i + 1) != ':') && (i == 0 || inner.at(i - 1) != ':')) {
                    decl = inner.left(i);
                    coll = inner.mid(i + 1);
                    isEach = true;
                    break;
                }
            }
        }
        Q_UNUSED(lang);
        if (!isEach) { from = close; continue; }
        static const QRegularExpression nameRe(QStringLiteral("([A-Za-z_]\\w*)\\s*$"));
        QRegularExpressionMatch nm = nameRe.match(decl.trimmed());
        if (!nm.hasMatch()) { from = close; continue; }
        QString var = nm.captured(1);
        ++counter;
        QString it = QStringLiteral("__it%1").arg(counter);
        QString repl = QStringLiteral("for (var %1, %2 = __iter(%3); (%1 = %2.next()) !== __END; )").arg(var, it, coll.trimmed());
        // keep line count
        int nl = t.mid(m.capturedStart(), close + 1 - m.capturedStart()).count('\n');
        repl += QString(nl, '\n');
        t.replace(m.capturedStart(), close + 1 - m.capturedStart(), repl);
        from = m.capturedStart() + repl.size();
    }
}

QString defaultFor(const QString &type)
{
    QString ty = type;
    ty.remove(' ');
    QString low = ty.toLower();
    if (low.endsWith(QLatin1String("[]")) || low.contains(QLatin1String("list")) || low.contains(QLatin1String("vector")) ||
        low.contains(QLatin1String("set<")) || low.contains(QLatin1String("stack")) || low.contains(QLatin1String("queue")) ||
        low.contains(QLatin1String("deque")))
        return QStringLiteral("[]");
    if (low.contains(QLatin1String("map")) || low.contains(QLatin1String("dictionary"))) return QStringLiteral("new __Map()");
    static const QStringList nums = QStringList() << "int" << "long" << "short" << "byte" << "float" << "double" << "decimal"
                                                  << "unsignedint" << "unsigned" << "size_t" << "int32_t" << "int64_t" << "uint" << "ulong";
    if (nums.contains(low)) return QStringLiteral("0");
    if (low == QLatin1String("bool") || low == QLatin1String("boolean")) return QStringLiteral("false");
    if (low == QLatin1String("string") || low == QLatin1String("std::string") || low == QLatin1String("qstring") || low == QLatin1String("char"))
        return QStringLiteral("\"\"");
    return QStringLiteral("null");
}

void convertDeclarations(QString &t, QStringList *warnings)
{
    Q_UNUSED(warnings);
    static const QRegularExpression re(QStringLiteral(
        "(^|[;{}]|\\bfor\\s*\\(|\\)\\s*(?=\\w))([ \\t]*)"
        "((?:(?:const|final|static|readonly|unsigned|signed|volatile|mutable|public|private|protected|internal|constexpr|register)\\s+)*)"
        "([A-Za-z_]\\w*(?:\\s*::\\s*\\w+)*(?:\\s*<[^;{}()=]*?>)?(?:\\s*\\[\\s*\\])*(?:\\s*[*&]+)?)"
        "\\s+[*&]?\\s*([A-Za-z_]\\w*)\\s*(?=[=;,)]|\\{|\\[|:(?!:))"),
        QRegularExpression::MultilineOption);
    int from = 0;
    int guard = 0;
    while (++guard < 20000) {
        QRegularExpressionMatch m = re.match(t, from);
        if (!m.hasMatch()) break;
        QString type = m.captured(4).trimmed();
        QString firstWord = type.section(QRegularExpression(QStringLiteral("[^\\w]")), 0, 0);
        QString name = m.captured(5);
        if (cKeywords().contains(firstWord) || cKeywords().contains(name) || (firstWord == QLatin1String("var") && name == QLatin1String("in"))) {
            from = m.capturedStart(4) + 1;
            continue;
        }
        if (m.captured(1).startsWith(')') && !m.captured(3).isEmpty()) { from = m.capturedEnd(); continue; }
        if (m.captured(1).startsWith(')')) {
            // only treat ")<space>Type name" as a declaration for casts like "(int) x" - skip
            from = m.capturedEnd();
            continue;
        }
        int end = m.capturedEnd();
        QString repl = m.captured(1) + m.captured(2) + QStringLiteral("var ") + name;
        QString rest = t.mid(end);
        QString trimmedRest = rest;
        int ws = 0;
        while (ws < trimmedRest.size() && (trimmedRest.at(ws) == ' ' || trimmedRest.at(ws) == '\t')) ++ws;
        QChar nextCh = ws < trimmedRest.size() ? trimmedRest.at(ws) : QChar();
        if (nextCh == ';' || nextCh == ',') {
            repl += QStringLiteral(" = ") + defaultFor(type);
        } else if (nextCh == '{') {
            // C++ brace init: vector<int> v{1,2}
            int open = end + ws;
            int close = matching(t, open, '{', '}');
            if (close > 0) {
                bool mapLike = defaultFor(type).startsWith(QLatin1String("new __Map"));
                QString inner = t.mid(open + 1, close - open - 1);
                QString init = mapLike ? QStringLiteral("__mapOf([") + inner.replace('{', '[').replace('}', ']') + QStringLiteral("])")
                                       : '[' + inner + ']';
                if (!mapLike && defaultFor(type) != QLatin1String("[]")) init = inner.trimmed().isEmpty() ? defaultFor(type) : inner;
                t.replace(open, close - open + 1, QStringLiteral(" = ") + init);
            }
        } else if (nextCh == '[') {
            // C array: int a[10]; -> var a = __newArray(10)
            int open = end + ws;
            int close = matching(t, open, '[', ']');
            if (close > 0) {
                QString size = t.mid(open + 1, close - open - 1);
                int after = close + 1;
                while (after < t.size() && t.at(after) == ' ') ++after;
                if (after < t.size() && t.at(after) == '=') t.replace(open, close - open + 1, QString());
                else t.replace(open, close - open + 1, QStringLiteral(" = __newArray(") + (size.trimmed().isEmpty() ? QStringLiteral("0") : size) + ')');
            }
        } else if (nextCh == '=') {
            // array/collection initializer "= { ... }"
            int eq = end + ws;
            int k = eq + 1;
            while (k < t.size() && (t.at(k) == ' ' || t.at(k) == '\t')) ++k;
            if (k < t.size() && t.at(k) == '{') {
                int close = matching(t, k, '{', '}');
                if (close > 0) {
                    bool mapLike = defaultFor(type).startsWith(QLatin1String("new __Map"));
                    if (mapLike) {
                        QString inner = t.mid(k + 1, close - k - 1);
                        t.replace(k, close - k + 1, QStringLiteral("__mapOf([") + inner.replace('{', '[').replace('}', ']') + QStringLiteral("])"));
                    } else {
                        t[k] = '[';
                        t[close] = ']';
                    }
                }
            }
        }
        t.replace(m.capturedStart(), end - m.capturedStart(), repl);
        from = m.capturedStart() + repl.size();
    }
}

void convertCasts(QString &t)
{
    static const QRegularExpression re(QStringLiteral(
        "\\(\\s*(int|long|short|byte|sbyte|uint|ulong|ushort|char|float|double|decimal|bool|boolean|string|String|object|Object|size_t|int32_t|int64_t|unsigned\\s+int|unsigned)\\s*\\)(?=\\s*[\\w(\\-!\\x{E000}-\\x{F8FF}])"));
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = re.match(t, from);
        if (!m.hasMatch()) break;
        QString ty = m.captured(1);
        int end = operandEnd(t, m.capturedEnd());
        QString operand = t.mid(m.capturedEnd(), end - m.capturedEnd()).trimmed();
        QString fn;
        if (ty == QLatin1String("float") || ty == QLatin1String("double") || ty == QLatin1String("decimal")) fn = QStringLiteral("Number");
        else if (ty == QLatin1String("string") || ty == QLatin1String("String")) fn = QStringLiteral("__str");
        else if (ty == QLatin1String("bool") || ty == QLatin1String("boolean")) fn = QStringLiteral("Boolean");
        else if (ty == QLatin1String("object") || ty == QLatin1String("Object")) fn = QString();
        else if (ty == QLatin1String("char")) fn = QStringLiteral("__char");
        else fn = QStringLiteral("__int");
        QString repl = fn + '(' + operand + ')';
        t.replace(m.capturedStart(), end - m.capturedStart(), repl);
        from = m.capturedStart() + repl.size();
    }
    // reference-type casts: ((Map) o).get(...)  ->  (o).get(...)
    static const QRegularExpression refCast(QStringLiteral("(?<![\\w\\s])(\\s*)\\(\\s*[A-Z][\\w.]*(?:\\s*<[^()]*>)?(?:\\s*\\[\\s*\\])?\\s*\\)\\s*(?=[A-Za-z_(\\x{E000}-\\x{F8FF}])"));
    from = 0;
    for (;;) {
        QRegularExpressionMatch m = refCast.match(t, from);
        if (!m.hasMatch()) break;
        // skip control statements: if (Ready) x = 1;
        QString before = t.left(m.capturedStart()).trimmed();
        static const QRegularExpression ctl(QStringLiteral("\\b(if|while|for|switch|catch|foreach|using|lock|return|sizeof|typeof)$"));
        if (ctl.match(before).hasMatch() || before.endsWith(QLatin1String("function")) || (!before.isEmpty() && (before.at(before.size() - 1).isLetterOrNumber() || before.endsWith('_')))) {
            from = m.capturedEnd();
            continue;
        }
        t.replace(m.capturedStart(), m.capturedLength(), m.captured(1));
        from = m.capturedStart() + m.captured(1).size();
    }
    static const QRegularExpression sc(QStringLiteral("\\b(?:static_cast|dynamic_cast|reinterpret_cast|const_cast)\\s*<\\s*([\\w:]+)\\s*[*&]?\\s*>"));
    from = 0;
    for (;;) {
        QRegularExpressionMatch m = sc.match(t, from);
        if (!m.hasMatch()) break;
        QString ty = m.captured(1);
        QString fn = (ty == QLatin1String("double") || ty == QLatin1String("float")) ? QStringLiteral("Number")
                   : (ty.contains(QLatin1String("string"))) ? QStringLiteral("__str")
                   : (ty == QLatin1String("bool")) ? QStringLiteral("Boolean")
                   : (ty.contains(QLatin1String("int")) || ty == QLatin1String("long") || ty == QLatin1String("short") || ty == QLatin1String("size_t"))
                         ? QStringLiteral("__int") : QString();
        t.replace(m.capturedStart(), m.capturedLength(), fn);
        from = m.capturedStart() + fn.size();
    }
    // the rows of a widget get get(), containsKey(), keySet() like the rows of a query
    static const QRegularExpression rowsOf(QStringLiteral("(?<![\\w.])((?:\\w+\\.)?\\w+\\.(?:[sS]electedRows?|[rR]ows)\\(\\s*\\))"));
    t.replace(rowsOf, QStringLiteral("__rows(\\1)"));
}

void convertCout(QString &t)
{
    static const QRegularExpression re(QStringLiteral("\\b(?:std\\s*::\\s*)?(cout|cerr)\\s*<<"));
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = re.match(t, from);
        if (!m.hasMatch()) break;
        int semi = t.indexOf(';', m.capturedEnd());
        if (semi < 0) break;
        QString body = t.mid(m.capturedEnd(), semi - m.capturedEnd());
        QStringList parts;
        // split on top-level "<<"
        int depth = 0, last = 0;
        for (int i = 0; i < body.size(); ++i) {
            QChar c = body.at(i);
            if (c == '(' || c == '[') ++depth;
            else if (c == ')' || c == ']') --depth;
            else if (depth == 0 && c == '<' && i + 1 < body.size() && body.at(i + 1) == '<') {
                parts << body.mid(last, i - last);
                last = i + 2;
                ++i;
            }
        }
        parts << body.mid(last);
        QStringList args;
        foreach (QString p, parts) {
            QString s = p.trimmed();
            if (s == QLatin1String("std::endl") || s == QLatin1String("endl")) s = QStringLiteral("\"\\n\"");
            if (!s.isEmpty()) args << s;
        }
        int nl = body.count('\n');
        QString repl = QStringLiteral("__cout(") + args.join(QStringLiteral(", ")) + ')' + QString(nl, '\n');
        t.replace(m.capturedStart(), semi - m.capturedStart(), repl);
        from = m.capturedStart() + repl.size();
    }
}

void convertNew(QString &t)
{
    // new List<T>() / new ArrayList<>() / new std::vector<int>() -> []
    static const QRegularExpression listRe(QStringLiteral(
        "\\bnew\\s+(?:[\\w]+(?:\\.|::))*(List|ArrayList|LinkedList|Vector|vector|Stack|Queue|HashSet|Set|SortedSet|TreeSet|Collection|deque|list|IList|ObservableCollection)\\s*(<[^;(){}]*>)?\\s*(\\(\\s*\\))?\\s*(\\{)?"));
    static const QRegularExpression mapRe(QStringLiteral(
        "\\bnew\\s+(?:[\\w]+(?:\\.|::))*(Dictionary|HashMap|Map|TreeMap|SortedDictionary|LinkedHashMap|Hashtable|map|unordered_map|SortedList|IDictionary)\\s*(<[^;(){}]*>)?\\s*(\\(\\s*\\))?\\s*(\\{)?"));
    static const QRegularExpression arrRe(QStringLiteral("\\bnew\\s+[\\w.:]+\\s*\\[\\s*\\]\\s*\\{"));
    static const QRegularExpression arrSizeRe(QStringLiteral("\\bnew\\s+[\\w.:]+\\s*\\[([^\\]]+)\\]"));
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = listRe.match(t, from);
        if (!m.hasMatch()) break;
        if (!m.captured(4).isEmpty()) {
            int open = m.capturedEnd() - 1;
            int close = matching(t, open, '{', '}');
            if (close < 0) break;
            t[close] = ']';
            t.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("["));
        } else if (!m.captured(3).isEmpty()) {
            t.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("[]"));
        } else {
            from = m.capturedEnd();
            continue;
        }
        from = m.capturedStart() + 1;
    }
    // Dictionaries with initializers, innermost (last) first so nested ones are already converted.
    {
        QList<int> starts;
        QRegularExpressionMatchIterator it = mapRe.globalMatch(t);
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            if (!m.captured(4).isEmpty()) starts << m.capturedStart();
        }
        for (int k = starts.size() - 1; k >= 0; --k) {
            QRegularExpressionMatch m = mapRe.match(t, starts.at(k));
            if (!m.hasMatch() || m.capturedStart() != starts.at(k) || m.captured(4).isEmpty()) continue;
            int open = m.capturedEnd() - 1;
            int close = matching(t, open, '{', '}');
            if (close < 0) continue;
            QString inner = t.mid(open + 1, close - open - 1);
            inner.replace('{', '[').replace('}', ']');
            t.replace(m.capturedStart(), close + 1 - m.capturedStart(), QStringLiteral("__mapOf([") + inner + QStringLiteral("])"));
        }
    }
    from = 0;
    for (;;) {
        QRegularExpressionMatch m = mapRe.match(t, from);
        if (!m.hasMatch()) break;
        if (!m.captured(4).isEmpty()) {
            int open = m.capturedEnd() - 1;
            int close = matching(t, open, '{', '}');
            if (close < 0) break;
            QString inner = t.mid(open + 1, close - open - 1);
            inner.replace('{', '[').replace('}', ']');
            QString repl = QStringLiteral("__mapOf([") + inner + QStringLiteral("])");
            t.replace(m.capturedStart(), close + 1 - m.capturedStart(), repl);
            from = m.capturedStart() + repl.size();
        } else if (!m.captured(3).isEmpty()) {
            t.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("new __Map()"));
            from = m.capturedStart() + 10;
        } else {
            from = m.capturedEnd();
        }
    }
    from = 0;
    for (;;) {
        QRegularExpressionMatch m = arrRe.match(t, from);
        if (!m.hasMatch()) break;
        int open = m.capturedEnd() - 1;
        int close = matching(t, open, '{', '}');
        if (close < 0) break;
        t[close] = ']';
        t.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("["));
        from = m.capturedStart() + 1;
    }
    t.replace(arrSizeRe, QStringLiteral("__newArray(\\1)"));
}

void convertFunctions(QString &t)
{
    static const QRegularExpression re(QStringLiteral(
        "^([ \\t]*)((?:(?:public|private|protected|internal|static|virtual|override|async|final|inline|extern|unsafe|sealed|synchronized|abstract|new|constexpr|explicit|friend)\\s+)*)"
        "((?:[A-Za-z_][\\w]*(?:\\s*::\\s*\\w+)*)(?:\\s*<[^;{}()]*?>)?(?:\\s*\\[\\s*\\])*(?:\\s*[*&]+)?)\\s+[*&]?\\s*"
        "((?:\\w+\\s*::\\s*)*)([A-Za-z_]\\w*)\\s*\\(([^()]*(?:\\([^()]*\\)[^()]*)*)\\)\\s*(?:const\\s*)?(?:noexcept\\s*)?(?:override\\s*)?(?:throws\\s+[\\w.,\\s]+?)?(?=\\s*\\{)"),
        QRegularExpression::MultilineOption);
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = re.match(t, from);
        if (!m.hasMatch()) break;
        QString type = m.captured(3).trimmed();
        QString firstWord = type.section(QRegularExpression(QStringLiteral("[^\\w]")), 0, 0);
        QString name = m.captured(5);
        if (cKeywords().contains(firstWord) || cKeywords().contains(name)) { from = m.capturedEnd(); continue; }
        QString sig = m.captured(0);
        QString repl = m.captured(1) + QStringLiteral("function ") + name + '(' + convertParams(m.captured(6)) + ')';
        repl += QString(sig.count('\n'), '\n');
        t.replace(m.capturedStart(), m.capturedLength(), repl);
        from = m.capturedStart() + repl.size();
    }
}

} // namespace

Result fromCFamily(const QString &code, const QString &language, const QStringList &knownNames)
{
    Result r;
    Masked mk = maskCFamily(code, language);
    QString t = mk.text;

    // 1. preprocessor, imports, usings, packages, typedefs, templates, access labels, annotations
    static const QRegularExpression pre(QStringLiteral(
        "^[ \\t]*(#[ \\t]*\\w+.*|using\\s+(?:static\\s+|namespace\\s+)?[\\w.:]+\\s*(?:=\\s*[\\w.:]+\\s*)?;|import\\s+(?:static\\s+)?[\\w.*]+\\s*;|"
        "package\\s+[\\w.]+\\s*;|typedef\\s+[^;]*;|template\\s*<[^>]*>|(?:public|private|protected)\\s*:|\\[[\\w.]+(?:\\(.*\\))?\\])[ \\t]*$"),
        QRegularExpression::MultilineOption);
    t.replace(pre, QString());
    static const QRegularExpression annotations(QStringLiteral("@\\w+(?:\\([^)]*\\))?"));
    t.replace(annotations, QString());

    // 2. C# auto-properties: int X { get; set; } = 5;
    static const QRegularExpression prop(QStringLiteral("(\\w+)\\s*\\{\\s*get\\s*;\\s*(?:(?:private|protected|internal)\\s+)?set\\s*;\\s*\\}(\\s*=)?"));
    for (;;) {
        QRegularExpressionMatch m = prop.match(t);
        if (!m.hasMatch()) break;
        t.replace(m.capturedStart(), m.capturedLength(), m.captured(1) + (m.captured(2).isEmpty() ? QStringLiteral(";") : QStringLiteral(" =")));
    }

    flattenTypes(t);
    convertCout(t);
    convertFunctions(t);
    if (language == QLatin1String("java")) {
        // Java's replace() changes every match, JavaScript's only the first one
        static const QRegularExpression replace(QStringLiteral("(\\w*)\\.replace(?=\\s*\\()"));
        for (int at = t.indexOf(replace); at >= 0; at = t.indexOf(replace, at + 1)) {
            const QRegularExpressionMatch m = replace.match(t, at);
            if (!knownNames.contains(m.captured(1))) t[m.capturedEnd() - 7] = QLatin1Char('R');
            at = m.capturedEnd();
        }
    }
    int counter = 0;
    convertForeach(t, language, counter);
    if (language == QLatin1String("cpp")) {
        // C++11 temporaries: vector<QVariant>{ 1, 2 }, map<string, QVariant>{ { "k", v } } -> same as with "new"
        static const QRegularExpression temp(QStringLiteral(
            "(^|[^\\w:>.])((?:std::)?(?:vector|list|deque|set|map|unordered_map)\\s*<[^;(){}]*>\\s*(?:\\{|\\(\\s*\\)))"),
            QRegularExpression::MultilineOption);
        t.replace(temp, QStringLiteral("\\1new \\2"));
    }
    convertNew(t);
    convertCasts(t);

    // catch clauses
    static const QRegularExpression catchAll(QStringLiteral("\\bcatch\\s*\\(\\s*\\.\\.\\.\\s*\\)"));
    t.replace(catchAll, QStringLiteral("catch (__e)"));
    static const QRegularExpression catchTypeOnly(QStringLiteral("\\bcatch\\s*\\(\\s*(?:[\\w]+(?:\\.|::))*[A-Z][\\w]*\\s*\\)"));
    t.replace(catchTypeOnly, QStringLiteral("catch (__e)"));
    static const QRegularExpression catchTyped(QStringLiteral("\\bcatch\\s*\\(\\s*(?:const\\s+)?[\\w.:<>|\\s]*?[\\w>](?:\\s*[&*]\\s*|\\s+)(\\w+)\\s*\\)"));
    t.replace(catchTyped, QStringLiteral("catch (\\1)"));
    static const QRegularExpression catchBare(QStringLiteral("\\bcatch\\s*(?=\\{)"));
    t.replace(catchBare, QStringLiteral("catch (__e) "));
    static const QRegularExpression throwNew(QStringLiteral("\\bthrow\\s+new\\s+[\\w.:]*(?:Exception|Error)\\b"));
    t.replace(throwNew, QStringLiteral("throw new Error"));
    static const QRegularExpression throwStd(QStringLiteral("\\bthrow\\s+(?:std\\s*::\\s*)?\\w*(?:error|exception)\\s*\\("));
    t.replace(throwStd, QStringLiteral("throw new Error("));

    convertDeclarations(t, &r.warnings);

    // expressions
    static const QRegularExpression refOut(QStringLiteral("\\b(?:ref|out|params)\\s+(?=[\\w])"));
    t.replace(refOut, QString());
    t.replace(QStringLiteral("->"), QStringLiteral("."));
    static const QRegularExpression scope(QStringLiteral("\\s*::\\s*"));
    t.replace(scope, QStringLiteral("."));
    static const QRegularExpression sizeCall(QStringLiteral("\\.\\s*(?:size|length|Count|count|Length)\\s*\\(\\s*\\)"));
    t.replace(sizeCall, QStringLiteral(".length"));
    static const QRegularExpression lengthProp(QStringLiteral("\\.(?:Length|Count)\\b(?!\\s*\\()"));
    t.replace(lengthProp, QStringLiteral(".length"));
    static const QRegularExpression numSuffix(QStringLiteral("\\b(\\d+(?:\\.\\d+)?(?:[eE][-+]?\\d+)?)(?:[fFdDmM]|[uU]?[lL]{1,2}|[uU])\\b"));
    t.replace(numSuffix, QStringLiteral("\\1"));
    static const QRegularExpression nullp(QStringLiteral("\\b(?:nullptr|NULL)\\b"));
    t.replace(nullp, QStringLiteral("null"));
    static const QRegularExpression isNull(QStringLiteral("\\bis\\s+not\\s+null\\b"));
    t.replace(isNull, QStringLiteral("!= null"));
    static const QRegularExpression isNull2(QStringLiteral("\\bis\\s+null\\b"));
    t.replace(isNull2, QStringLiteral("== null"));
    static const QRegularExpression finalKw(QStringLiteral("\\b(?:final|const|readonly)\\s+(?=var\\b)"));
    t.replace(finalKw, QString());
    static const QRegularExpression stdStr(QStringLiteral("\\bstd\\.string\\b(?!\\s*\\()"));
    t.replace(stdStr, QStringLiteral("String"));

    t = fixKnownMembers(t, knownNames);
    r.js = mk.restore(t);
    if (r.js.count('\n') != code.count('\n'))
        r.warnings << QStringLiteral("Line numbers in error messages may be shifted (%1 vs %2 lines).").arg(r.js.count('\n') + 1).arg(code.count('\n') + 1);
    return r;
}

// ================================================================ VBA

namespace {

struct VbaState {
    QSet<QString> variables;      // lower-case names used with () as index
    QSet<QString> functions;      // user Subs/Functions (lower-case)
    QHash<QString, QString> canon;    // lower -> canonical spelling
    QStringList blocks;           // "if", "for", "do", "dowhile", "while", "select", "with", "sub", "function"
    QStringList selVars;
    QStringList withVars;
    QString currentFunction;      // VBA Function name (for return value)
    int counter = 0;
    QStringList warnings;
    QStringList errors;
    // On Error GoTo Failed ... Failed: (labels in lower case)
    QHash<QString, QSet<QString> > labels;   // Sub/Function (lower case) -> labels in it
    QString procedure;            // the Sub/Function being translated (lower case)
    QString guard;                // label of the open "try {"
    QSet<QString> handlers;       // labels used by On Error GoTo in this procedure
    bool inHandler = false;
    bool resumeNext = false;      // On Error Resume Next
};

// "On Error GoTo Failed" opens a try block that ends at On Error GoTo 0 or at the label; the lines
// after the label become a function inside the procedure, so every line stays where it is.
QString vbaEndGuard(VbaState &st)
{
    if (st.guard.isEmpty()) return QString();
    const QString out = QStringLiteral("} catch (__e) { return __on_%1(__e); } ").arg(st.guard);
    st.guard.clear();
    return out;
}
QString vbaOnError(const QString &what, VbaState &st)
{
    static const QRegularExpression target(QStringLiteral("^\\s*GoTo\\s+(-?\\w+)\\s*$"), QRegularExpression::CaseInsensitiveOption);
    const bool top = st.blocks.size() == 1;
    QRegularExpressionMatch m = target.match(what);
    if (!m.hasMatch()) {
        if (what.contains(QLatin1String("Resume"), Qt::CaseInsensitive)) {
            const QString end = top ? vbaEndGuard(st) : QString();
            st.resumeNext = true;
            return end + QStringLiteral("Err.Clear();");
        }
        st.errors << QStringLiteral("On Error GoTo <label>, On Error GoTo 0 or On Error Resume Next is expected");
        return QString();
    }
    const QString label = m.captured(1).toLower();
    if (label == QLatin1String("0") || label == QLatin1String("-1")) {
        st.resumeNext = false;
        if (!top && !st.guard.isEmpty()) {
            st.warnings << QStringLiteral("'On Error GoTo 0' inside a block has no effect; write it at the level of the Sub.");
            return QStringLiteral("// On Error GoTo 0");
        }
        return top && !st.guard.isEmpty() ? vbaEndGuard(st).trimmed() : QStringLiteral("// On Error GoTo 0");
    }
    if (!st.labels.value(st.procedure).contains(label)) {
        st.errors << QStringLiteral("the label '%1:' of On Error GoTo is not in this procedure").arg(m.captured(1));
        return QString();
    }
    if (!top || st.inHandler) {
        st.warnings << QStringLiteral("'On Error GoTo %1' works only at the level of the Sub, not inside a block or an error handler.").arg(m.captured(1));
        return QStringLiteral("// On Error GoTo ") + m.captured(1);
    }
    st.resumeNext = false;
    st.handlers.insert(label);
    const QString out = vbaEndGuard(st) + QStringLiteral("try {");
    st.guard = label;
    return out;
}
QString vbaLabel(const QString &name, VbaState &st)
{
    const QString label = name.toLower();
    if (!st.handlers.contains(label) || st.blocks.size() != 1) return QStringLiteral("// label ") + name + ':';
    QString out = vbaEndGuard(st);
    out += QStringLiteral("return __on_%1(null); ").arg(label);
    if (st.inHandler) out += QStringLiteral("} ");
    st.inHandler = true;
    st.resumeNext = false;
    return out + QStringLiteral("function __on_%1(__err) { Err.Caught(__err);").arg(label);
}

const QStringList &vbaBuiltins()
{
    static QStringList b;
    if (b.isEmpty()) {
        b << "MsgBox" << "InputBox" << "Len" << "Left" << "Right" << "Mid" << "UCase" << "LCase" << "Trim" << "LTrim" << "RTrim"
          << "InStr" << "InStrRev" << "Replace" << "Split" << "Join" << "CStr" << "CInt" << "CLng" << "CDbl" << "CSng" << "CBool"
          << "CDate" << "CCur" << "Val" << "IsNumeric" << "IsEmpty" << "IsNull" << "IsArray" << "IsDate" << "IsObject" << "Format" << "Now"
          << "Year" << "Month" << "Day" << "Hour" << "Minute" << "Second" << "Weekday" << "DateAdd" << "DateDiff" << "DateSerial"
          << "DateValue" << "Round" << "Abs" << "Int" << "Fix" << "Sqr" << "Exp" << "Log" << "Sgn" << "Rnd" << "Randomize" << "UBound"
          << "LBound" << "Chr" << "Asc" << "Space" << "StrReverse" << "StrComp" << "Nz" << "Timer" << "DoEvents" << "IIf" << "Hex"
          << "Collection" << "Dictionary" << "CreateObject" << "Debug" << "TypeName" << "VarType" << "FormatNumber" << "FormatCurrency"
          << "FormatPercent" << "FormatDateTime" << "MonthName" << "WeekdayName" << "Environ" << "Beep" << "LenB"
          << "vbCrLf" << "vbNewLine" << "vbTab" << "vbLf" << "vbCr" << "vbNullString" << "vbYes" << "vbNo" << "vbOK" << "vbCancel"
          << "vbYesNo" << "vbYesNoCancel" << "vbOKCancel" << "vbOKOnly" << "vbInformation" << "vbExclamation" << "vbCritical"
          << "vbQuestion" << "vbBinaryCompare" << "vbTextCompare" << "print" << "Err" << "vbObjectError";
    }
    return b;
}

QString vbaMaskLine(const QString &line, Masked &mk, QString &comment)
{
    QString out;
    comment.clear();
    int i = 0;
    const int n = line.size();
    while (i < n) {
        QChar c = line.at(i);
        if (c == '"') {
            int j = i + 1;
            QString content;
            while (j < n) {
                if (line.at(j) == '"') {
                    if (j + 1 < n && line.at(j + 1) == '"') { content += '"'; j += 2; continue; }
                    break;
                }
                content += line.at(j++);
            }
            out += mk.add(jsString(content));
            i = j + 1;
        } else if (c == '\'') {
            comment = QStringLiteral("//") + line.mid(i + 1);
            break;
        } else if ((i == 0 || !line.at(i - 1).isLetterOrNumber()) && line.mid(i, 4).compare(QLatin1String("rem "), Qt::CaseInsensitive) == 0 &&
                   out.trimmed().isEmpty()) {
            comment = QStringLiteral("//") + line.mid(i + 3);
            break;
        } else {
            out += c;
            ++i;
        }
    }
    return out;
}

// Converts identifiers that are variables followed by "(" into [] indexing.
QString vbaIndexing(const QString &e, const VbaState &st)
{
    QString s = e;
    static const QRegularExpression ident(QStringLiteral("(?<![\\w.])([A-Za-z_]\\w*)\\s*\\("));
    int from = 0;
    for (;;) {
        QRegularExpressionMatch m = ident.match(s, from);
        if (!m.hasMatch()) break;
        QString name = m.captured(1).toLower();
        int open = m.capturedEnd() - 1;
        if (!st.variables.contains(name) || st.functions.contains(name)) { from = open + 1; continue; }
        int pos = open;
        while (pos < s.size() && s.at(pos) == '(') {
            int close = matching(s, pos, '(', ')');
            if (close < 0) break;
            QString inner = s.mid(pos + 1, close - pos - 1);
            QStringList idx = splitTopLevel(inner, ',');
            QString repl = '[' + idx.join(QStringLiteral("][")) + ']';
            s.replace(pos, close - pos + 1, repl);
            pos += repl.size();
            while (pos < s.size() && s.at(pos) == ' ') ++pos;
            if (pos >= s.size() || s.at(pos) != '(') break;
        }
        from = m.capturedStart() + 1;
    }
    // chained default-member access: x[1]("Name") -> x[1]["Name"], Split(a, ",")(0) -> Split(a, ",")[0]
    static const QRegularExpression chain(QStringLiteral("[\\])]\\s*\\("));
    from = 0;
    for (;;) {
        QRegularExpressionMatch m = chain.match(s, from);
        if (!m.hasMatch()) break;
        int open = m.capturedEnd() - 1;
        int close = matching(s, open, '(', ')');
        if (close < 0) break;
        s[open] = '[';
        s[close] = ']';
        from = open + 1;
    }
    return s;
}

QString vbaExpr(const QString &in, VbaState &st, bool comparison = true);

// Translates a single expression segment without top-level logical/comparison handling.
QString vbaOperators(QString s, VbaState &st, bool comparison)
{
    // named arguments  foo(x:=1)
    static const QRegularExpression named(QStringLiteral("\\b\\w+\\s*:=\\s*"));
    s.replace(named, QString());
    if (!st.withVars.isEmpty()) {
        static const QRegularExpression withRef(QStringLiteral("(^|[^\\w)\\].\\x{E000}-\\x{F8FF}])\\.(?=[A-Za-z_])"));
        s.replace(withRef, QStringLiteral("\\1") + st.withVars.last() + '.');
    }
    static const QRegularExpression me(QStringLiteral("\\bMe\\s*\\."), QRegularExpression::CaseInsensitiveOption);
    s.replace(me, QString());
    // Not a = b  is  Not (a = b)
    static const QRegularExpression notWord(QStringLiteral("(?<![\\w.])Not\\s+(?!\\()"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression compares(QStringLiteral("[=<>]|\\bIs\\b|\\bLike\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression joins(QStringLiteral("^(And|Or|Xor|AndAlso|OrElse)\\b"), QRegularExpression::CaseInsensitiveOption);
    for (int at = s.lastIndexOf(notWord); at >= 0; at = at > 0 ? s.lastIndexOf(notWord, at - 1) : -1) {
        const int start = at + notWord.match(s, at).capturedLength();
        int end = start, depth = 0;
        for (; end < s.size(); ++end) {
            const QChar c = s.at(end);
            if (c == '(' || c == '[') ++depth;
            else if (c == ')' || c == ']') { if (--depth < 0) break; }
            else if (depth == 0 && (c == ',' || (s.at(end - 1).isSpace() && joins.match(s.mid(end, 8)).hasMatch()))) break;
        }
        QString operand = s.mid(start, end - start);
        if (!compares.match(operand).hasMatch()) continue;
        const QString space = operand.endsWith(' ') ? QStringLiteral(" ") : QString();
        s.replace(start, end - start, '(' + operand.trimmed() + ')' + space);
    }
    struct R { const char *re; const char *to; };
    const R rules[] = {
        {"\\bIs\\s+Nothing\\b", "== null"},
        {"\\bIsNot\\s+Nothing\\b", "!= null"},
        {"\\bAnd\\b", "&&"}, {"\\bAndAlso\\b", "&&"}, {"\\bOr\\b", "||"}, {"\\bOrElse\\b", "||"},
        {"\\bNot\\b", "!"}, {"\\bMod\\b", "%"}, {"\\bXor\\b", "^"},
        {"\\bTrue\\b", "true"}, {"\\bFalse\\b", "false"}, {"\\bNothing\\b", "null"}, {"\\bNull\\b", "null"},
        {"\\bEmpty\\b", "\"\""}, {"\\bIs\\b", "==="}, {"<>", "!="},
        {0, 0}};
    for (int i = 0; rules[i].re; ++i)
        s.replace(QRegularExpression(QLatin1String(rules[i].re), QRegularExpression::CaseInsensitiveOption), QLatin1String(rules[i].to));
    if (comparison) {
        static const QRegularExpression eq(QStringLiteral("(?<![<>=!])=(?![=>])"));
        s.replace(eq, QStringLiteral("=="));
    }
    // a ^ b  -> Math.pow(a, b)   (simple operands)
    static const QRegularExpression pw(QStringLiteral("([\\w.\\]\\)]+)\\s*\\^\\s*(-?[\\w.(\\[]+(?:\\([^()]*\\))?)"));
    s.replace(pw, QStringLiteral("Math.pow(\\1, \\2)"));
    static const QRegularExpression idiv(QStringLiteral("([\\w.\\]\\)]+)\\s*\\\\\\s*([\\w.(\\[]+(?:\\([^()]*\\))?)"));
    s.replace(idiv, QStringLiteral("__idiv(\\1, \\2)"));
    // VBA names that clash with JavaScript globals
    static const QRegularExpression vbDate(QStringLiteral("(?<![\\w.])Date(?!\\w)(?!\\s*\\()"), QRegularExpression::CaseInsensitiveOption);
    s.replace(vbDate, QStringLiteral("VBDate()"));
    static const QRegularExpression vbTime(QStringLiteral("(?<![\\w.])Time(?!\\w)(?!\\s*\\()"), QRegularExpression::CaseInsensitiveOption);
    s.replace(vbTime, QStringLiteral("VBTime()"));
    static const QRegularExpression vbArray(QStringLiteral("(?<![\\w.])Array\\s*\\("), QRegularExpression::CaseInsensitiveOption);
    s.replace(vbArray, QStringLiteral("VBArray("));
    static const QRegularExpression vbString(QStringLiteral("(?<![\\w.])String\\s*\\("), QRegularExpression::CaseInsensitiveOption);
    s.replace(vbString, QStringLiteral("VBString("));
    // parameterless function calls: x = Now  -> Now()
    static const QRegularExpression noArgs(QStringLiteral("(?<![\\w.])(Now|Timer|Rnd|Randomize|DoEvents)\\b(?!\\s*\\()"), QRegularExpression::CaseInsensitiveOption);
    s.replace(noArgs, QStringLiteral("\\1()"));
    // user functions called without parentheses
    if (!st.functions.isEmpty()) {
        static const QRegularExpression word(QStringLiteral("(?<![\\w.])([A-Za-z_]\\w*)\\b(?!\\s*[\\(\\[.])"));
        QString out;
        int last = 0;
        QRegularExpressionMatchIterator it = word.globalMatch(s);
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            QString w = m.captured(1).toLower();
            if (st.functions.contains(w) && w != st.currentFunction.toLower()) {
                out += s.mid(last, m.capturedEnd() - last) + QStringLiteral("()");
                last = m.capturedEnd();
            }
        }
        s = out + s.mid(last);
    }
    return vbaIndexing(s, st);
}

// Splits on top-level '&' to build __cat(...) so Null/Empty concatenate like VBA.
QString vbaConcat(const QString &seg, VbaState &st, bool comparison)
{
    QStringList parts = splitTopLevel(seg, '&');
    if (parts.size() == 1) return vbaOperators(seg, st, comparison);
    QStringList out;
    foreach (const QString &p, parts) out << vbaExpr(p.trimmed(), st, comparison);
    return QStringLiteral("__cat(") + out.join(QStringLiteral(", ")) + ')';
}

// Inside a VBA Function its own name, read without arguments, is the result so far ("total = total + b").
static QString vbaResultReads(const QString &expr, const QString &fn)
{
    QString out;
    bool inStr = false;
    for (int i = 0; i < expr.size(); ++i) {
        const QChar c = expr.at(i);
        if (c == QLatin1Char('"')) { inStr = !inStr; out += c; continue; }
        if (!inStr && (c.isLetter() || c == QLatin1Char('_')) && (i == 0 || !(expr.at(i - 1).isLetterOrNumber() || expr.at(i - 1) == QLatin1Char('_') || expr.at(i - 1) == QLatin1Char('.')))) {
            int j = i;
            while (j < expr.size() && (expr.at(j).isLetterOrNumber() || expr.at(j) == QLatin1Char('_'))) ++j;
            const QString word = expr.mid(i, j - i);
            int k = j;
            while (k < expr.size() && expr.at(k) == QLatin1Char(' ')) ++k;
            const bool call = k < expr.size() && (expr.at(k) == QLatin1Char('(') || expr.at(k) == QLatin1Char('.'));
            out += (!call && word.compare(fn, Qt::CaseInsensitive) == 0) ? QStringLiteral("__r_") + fn : word;
            i = j - 1;
            continue;
        }
        out += c;
    }
    return out;
}

QString vbaExpr(const QString &in, VbaState &st, bool comparison)
{
    QString e = in.trimmed();
    if (e.isEmpty()) return e;
    // Handle parenthesized sub-expressions/arguments recursively so '&' inside calls works.
    QString rebuilt;
    int i = 0;
    while (i < e.size()) {
        QChar c = e.at(i);
        if (c == '(') {
            int close = matching(e, i, '(', ')');
            if (close < 0) { rebuilt += e.mid(i); break; }
            QString inner = e.mid(i + 1, close - i - 1);
            QStringList args = splitTopLevel(inner, ',');
            QStringList conv;
            foreach (const QString &a, args) conv << (a.trimmed().isEmpty() ? QString() : vbaExpr(a, st, comparison));
            rebuilt += '(' + conv.join(QStringLiteral(", ")) + ')';
            i = close + 1;
        } else {
            rebuilt += c;
            ++i;
        }
    }
    // concat has lower precedence than arithmetic, higher than comparison/logical:
    // split at top-level logical/comparison operators first.
    static const QRegularExpression splitter(QStringLiteral("(\\s+(?:And|Or|AndAlso|OrElse|Xor)\\s+|<>|<=|>=|(?<![<>])=(?!>)|<|>)"), QRegularExpression::CaseInsensitiveOption);
    if (rebuilt.contains('&')) {
        QString out;
        int depth = 0, segStart = 0;
        QString masked = rebuilt;
        // Only split at depth 0: blank out nested parts for matching.
        for (int k = 0; k < masked.size(); ++k) {
            if (masked.at(k) == '(' || masked.at(k) == '[') ++depth;
            else if (masked.at(k) == ')' || masked.at(k) == ']') --depth;
            else if (depth > 0) masked[k] = '_';
        }
        QRegularExpressionMatchIterator it = splitter.globalMatch(masked);
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            QString seg = rebuilt.mid(segStart, m.capturedStart() - segStart);
            out += vbaConcat(seg, st, comparison);
            out += vbaOperators(m.captured(0), st, comparison);
            segStart = m.capturedEnd();
        }
        out += vbaConcat(rebuilt.mid(segStart), st, comparison);
        return out;
    }
    return vbaOperators(rebuilt, st, comparison);
}

QStringList vbaParams(const QString &params, QString &defaults, VbaState &st)
{
    QStringList names;
    foreach (QString p, splitTopLevel(params, ',')) {
        p = p.trimmed();
        if (p.isEmpty()) continue;
        QString def;
        int eq = p.indexOf('=');
        if (eq >= 0) { def = p.mid(eq + 1).trimmed(); p = p.left(eq).trimmed(); }
        static const QRegularExpression mods(QStringLiteral("^(?:(?:Optional|ByVal|ByRef|ParamArray)\\s+)*"), QRegularExpression::CaseInsensitiveOption);
        p.replace(mods, QString());
        static const QRegularExpression asType(QStringLiteral("\\s+As\\s+.*$"), QRegularExpression::CaseInsensitiveOption);
        p.replace(asType, QString());
        bool isArray = p.endsWith(QLatin1String("()"));
        p.remove(QStringLiteral("()"));
        p = p.trimmed();
        names << p;
        st.variables.insert(p.toLower());
        if (!st.canon.contains(p.toLower())) st.canon.insert(p.toLower(), p);
        Q_UNUSED(isArray);
        if (!def.isEmpty()) defaults += QStringLiteral(" if (%1 === undefined) %1 = %2;").arg(p, vbaExpr(def, st));
    }
    return names;
}

QString vbaDeclare(const QString &list, VbaState &st, bool isConst)
{
    QStringList out;
    foreach (QString d, splitTopLevel(list, ',')) {
        d = d.trimmed();
        if (d.isEmpty()) continue;
        QString init;
        int eq = -1;
        { // top-level '='
            int depth = 0;
            for (int i = 0; i < d.size(); ++i) {
                if (d.at(i) == '(') ++depth; else if (d.at(i) == ')') --depth;
                else if (d.at(i) == '=' && depth == 0) { eq = i; break; }
            }
        }
        if (eq >= 0) { init = d.mid(eq + 1).trimmed(); d = d.left(eq).trimmed(); }
        static const QRegularExpression re(QStringLiteral("^(\\w+)\\s*(\\(([^)]*)\\))?\\s*(?:As\\s+(New\\s+)?([\\w.]+))?"), QRegularExpression::CaseInsensitiveOption);
        QRegularExpressionMatch m = re.match(d);
        if (!m.hasMatch()) { st.errors << QStringLiteral("Cannot parse declaration: %1").arg(d); continue; }
        QString name = m.captured(1);
        st.variables.insert(name.toLower());
        st.canon.insert(name.toLower(), name);
        QString type = m.captured(5).toLower();
        bool isNew = !m.captured(4).isEmpty();
        QString value;
        if (!init.isEmpty()) value = vbaExpr(init, st);
        else if (m.capturedStart(2) >= 0 && !m.captured(2).isEmpty()) {
            QString dims = m.captured(3).trimmed();
            if (dims.isEmpty()) value = QStringLiteral("[]");
            else {
                QStringList ub;
                foreach (QString part, splitTopLevel(dims, ',')) {
                    static const QRegularExpression to(QStringLiteral("^.*\\bTo\\b"), QRegularExpression::CaseInsensitiveOption);
                    part.replace(to, QString());
                    ub << vbaExpr(part, st);
                }
                value = QStringLiteral("__dimArray([") + ub.join(QStringLiteral(", ")) + QStringLiteral("])");
            }
        } else if (isNew) {
            if (type.endsWith(QLatin1String("dictionary"))) value = QStringLiteral("new Dictionary()");
            else if (type == QLatin1String("collection")) value = QStringLiteral("new Collection()");
            else value = QStringLiteral("new %1()").arg(m.captured(5));
        } else if (type == "integer" || type == "long" || type == "longlong" || type == "byte" || type == "single" || type == "double" ||
                   type == "currency" || type == "decimal") value = QStringLiteral("0");
        else if (type == "string") value = QStringLiteral("\"\"");
        else if (type == "boolean") value = QStringLiteral("false");
        else value = QStringLiteral("null");
        Q_UNUSED(isConst);
        out << name + QStringLiteral(" = ") + value;
    }
    return QStringLiteral("var ") + out.join(QStringLiteral(", ")) + ';';
}

QString vbaStatement(const QString &stmtIn, VbaState &st);

QString vbaCaseCondition(const QString &items, VbaState &st)
{
    const QString sel = st.selVars.isEmpty() ? QStringLiteral("__sel") : st.selVars.last();
    QStringList conds;
    foreach (QString item, splitTopLevel(items, ',')) {
        item = item.trimmed();
        static const QRegularExpression isRe(QStringLiteral("^Is\\s*(<>|<=|>=|=|<|>)\\s*(.+)$"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression toRe(QStringLiteral("^(.+?)\\s+To\\s+(.+)$"), QRegularExpression::CaseInsensitiveOption);
        QRegularExpressionMatch m = isRe.match(item);
        if (m.hasMatch()) {
            QString op = m.captured(1);
            if (op == QLatin1String("=")) op = QStringLiteral("==");
            else if (op == QLatin1String("<>")) op = QStringLiteral("!=");
            conds << QStringLiteral("(%1 %2 %3)").arg(sel, op, vbaExpr(m.captured(2), st));
            continue;
        }
        m = toRe.match(item);
        if (m.hasMatch()) {
            conds << QStringLiteral("(%1 >= %2 && %1 <= %3)").arg(sel, vbaExpr(m.captured(1), st), vbaExpr(m.captured(2), st));
            continue;
        }
        conds << QStringLiteral("%1 == %2").arg(sel, vbaExpr(item, st));
    }
    return conds.join(QStringLiteral(" || "));
}

QString vbaPlainStatement(const QString &s, VbaState &st);

QString vbaSimpleStatement(const QString &s, VbaState &st)
{
    const bool skip = st.resumeNext;
    const QString js = vbaPlainStatement(s, st);
    if (!skip || !st.resumeNext || js.isEmpty() || js.contains(QLatin1String("//")) || js.startsWith(QLatin1String("return")) || js.startsWith(QLatin1String("break"))) return js;
    return QStringLiteral("try { %1 } catch (__e) { Err.Caught(__e); }").arg(js);
}

QString vbaPlainStatement(const QString &s, VbaState &st)
{
    QString t = s.trimmed();
    if (t.isEmpty()) return QString();
    QRegularExpressionMatch m;
#define RX(var, pattern) static const QRegularExpression var(QStringLiteral(pattern), QRegularExpression::CaseInsensitiveOption)
    RX(exitSub, "^Exit\\s+(Sub|Property)$");
    RX(exitFn, "^Exit\\s+Function$");
    RX(exitLoop, "^Exit\\s+(For|Do|While)$");
    RX(setLet, "^(?:Set|Let)\\s+(.*)$");
    RX(callRe, "^Call\\s+(.*)$");
    RX(debugPrint, "^Debug\\.Print\\b(.*)$");
    RX(onError, "^On\\s+Error\\b(.*)$");
    RX(redim, "^ReDim\\s+(Preserve\\s+)?(\\w+)\\s*\\((.*)\\)(?:\\s+As\\s+\\w+)?$");
    RX(erase, "^Erase\\s+(\\w+)$");
    RX(gotoRe, "^(GoTo|GoSub|Resume)\\b.*$");
    RX(endRe, "^End$");
    RX(stopRe, "^Stop$");
    RX(labelRe, "^[A-Za-z_]\\w*:$");
    RX(dimRe, "^(?:Dim|Private|Public|Static|Global)\\s+(?!Sub\\b|Function\\b|Const\\b|Property\\b)(.*)$");
    RX(constRe, "^(?:(?:Public|Private|Global)\\s+)?Const\\s+(.*)$");

    if (exitSub.match(t).hasMatch()) return QStringLiteral("return;");
    if (exitFn.match(t).hasMatch()) return QStringLiteral("return __r_%1;").arg(st.currentFunction);
    if (exitLoop.match(t).hasMatch()) return QStringLiteral("break;");
    if (endRe.match(t).hasMatch()) return QStringLiteral("app.quit(); return;");
    if (stopRe.match(t).hasMatch()) return QStringLiteral("// Stop");
    if (labelRe.match(t).hasMatch()) return vbaLabel(t.left(t.size() - 1), st);
    if ((m = onError.match(t)).hasMatch()) return vbaOnError(m.captured(1), st);
    if (gotoRe.match(t).hasMatch()) {
        st.warnings << QStringLiteral("GoTo/GoSub/Resume are not supported: %1").arg(t);
        return QStringLiteral("// unsupported: ") + t;
    }
    if ((m = constRe.match(t)).hasMatch()) return vbaDeclare(m.captured(1), st, true);
    if ((m = dimRe.match(t)).hasMatch()) return vbaDeclare(m.captured(1), st, false);
    if ((m = redim.match(t)).hasMatch()) {
        QString name = m.captured(2);
        st.variables.insert(name.toLower());
        QStringList dims = splitTopLevel(m.captured(3), ',');
        QString ub = dims.last();
        static const QRegularExpression to(QStringLiteral("^.*\\bTo\\b"), QRegularExpression::CaseInsensitiveOption);
        ub.replace(to, QString());
        if (dims.size() > 1) {
            QStringList all;
            foreach (QString d, dims) { d.replace(to, QString()); all << vbaExpr(d, st); }
            return QStringLiteral("%1 = __dimArray([%2]);").arg(name, all.join(QStringLiteral(", ")));
        }
        return QStringLiteral("%1 = __redim(%1, %2, %3);").arg(name, vbaExpr(ub, st), m.captured(1).isEmpty() ? QStringLiteral("false") : QStringLiteral("true"));
    }
    if ((m = erase.match(t)).hasMatch()) return m.captured(1) + QStringLiteral(" = [];");
    if ((m = setLet.match(t)).hasMatch()) t = m.captured(1).trimmed();
    if ((m = debugPrint.match(t)).hasMatch()) {
        QString args = m.captured(1).trimmed();
        QStringList parts;
        foreach (const QString &a, splitTopLevel(QString(args).replace(';', ','), ',')) if (!a.trimmed().isEmpty()) parts << vbaExpr(a, st);
        return QStringLiteral("print(") + parts.join(QStringLiteral(", ")) + QStringLiteral(");");
    }
    if ((m = callRe.match(t)).hasMatch()) {
        QString c = m.captured(1).trimmed();
        if (!c.contains('(')) c += QStringLiteral("()");
        return vbaExpr(c, st) + ';';
    }
    // Assignment?
    {
        int depth = 0;
        for (int i = 0; i < t.size(); ++i) {
            QChar c = t.at(i);
            if (c == '(') ++depth;
            else if (c == ')') --depth;
            else if (c == '=' && depth == 0) {
                if (i > 0 && (t.at(i - 1) == '<' || t.at(i - 1) == '>' || t.at(i - 1) == ':')) break;
                QString target = t.left(i).trimmed();
                static const QRegularExpression targetRe(QStringLiteral("^[\\w.]+(\\s*\\(.*\\))?$"));
                if (!targetRe.match(target).hasMatch() && !target.startsWith('.')) break;
                QString value = t.mid(i + 1).trimmed();
                if (!st.currentFunction.isEmpty()) value = vbaResultReads(value, st.currentFunction);
                if (!st.currentFunction.isEmpty() && target.compare(st.currentFunction, Qt::CaseInsensitive) == 0)
                    return QStringLiteral("__r_%1 = %2;").arg(st.currentFunction, vbaExpr(value, st));
                // a plain identifier assigned for the first time becomes a known variable
                static const QRegularExpression plainId(QStringLiteral("^[A-Za-z_]\\w*$"));
                if (plainId.match(target).hasMatch() && !st.variables.contains(target.toLower()) && !st.functions.contains(target.toLower())) {
                    st.variables.insert(target.toLower());
                    if (!st.canon.contains(target.toLower())) st.canon.insert(target.toLower(), target);
                }
                return vbaExpr(target, st, false) + QStringLiteral(" = ") + vbaExpr(value, st) + ';';
            }
        }
    }
    // Procedure call without parentheses:  MsgBox "Hi", vbInformation   /  lst.AddItem x
    static const QRegularExpression procCall(QStringLiteral("^([A-Za-z_][\\w.]*)(?:\\s+(.+))?$"));
    m = procCall.match(t);
    if (m.hasMatch() && !(m.captured(2).startsWith('(') && splitTopLevel(m.captured(2), ',').size() == 1 && m.captured(2).trimmed().endsWith(')'))) {
        QString name = m.captured(1);
        QStringList args;
        if (!m.captured(2).isEmpty())
            foreach (const QString &a, splitTopLevel(m.captured(2), ',')) args << (a.trimmed().isEmpty() ? QStringLiteral("undefined") : vbaExpr(a, st));
        if (st.variables.contains(name.toLower()) && args.isEmpty()) return name + ';';
        return vbaOperators(name, st, false) + '(' + args.join(QStringLiteral(", ")) + QStringLiteral(");");
    }
    return vbaExpr(t, st, false) + ';';
#undef RX
}

QString vbaStatement(const QString &stmtIn, VbaState &st)
{
    const QString t = stmtIn.trimmed();
    QRegularExpressionMatch m;
#define RX(var, pattern) static const QRegularExpression var(QStringLiteral(pattern), QRegularExpression::CaseInsensitiveOption)
    RX(optionRe, "^(Option\\s+\\w+.*|Attribute\\s+.*|Def(Int|Lng|Str|Dbl|Bool|Var)\\s+.*|Implements\\s+.*)$");
    RX(subRe, "^(?:(?:Public|Private|Friend)\\s+)?(?:Static\\s+)?(Sub|Function|Property\\s+Get|Property\\s+Let|Property\\s+Set)\\s+(\\w+)\\s*(?:\\((.*)\\))?(?:\\s+As\\s+[\\w.()]+)?$");
    RX(endSub, "^End\\s+(Sub|Function|Property)$");
    RX(ifThen, "^If\\s+(.*)\\s+Then$");
    RX(ifInline, "^If\\s+(.*?)\\s+Then\\s+(.+)$");
    RX(elseIf, "^ElseIf\\s+(.*)\\s+Then$");
    RX(elseRe, "^Else$");
    RX(endIf, "^End\\s+If$");
    RX(forEach, "^For\\s+Each\\s+(\\w+)(?:\\s+As\\s+\\w+)?\\s+In\\s+(.+)$");
    RX(forRe, "^For\\s+(\\w+)(?:\\s+As\\s+\\w+)?\\s*=\\s*(.+?)\\s+To\\s+(.+?)(?:\\s+Step\\s+(.+))?$");
    RX(nextRe, "^Next(\\s+\\w+)?$");
    RX(doWhile, "^Do\\s+(While|Until)\\s+(.+)$");
    RX(doRe, "^Do$");
    RX(loopRe, "^Loop(?:\\s+(While|Until)\\s+(.+))?$");
    RX(whileRe, "^While\\s+(.+)$");
    RX(wendRe, "^(Wend|End\\s+While)$");
    RX(selectRe, "^Select\\s+Case\\s+(.+)$");
    RX(caseElse, "^Case\\s+Else$");
    RX(caseRe, "^Case\\s+(.+)$");
    RX(endSelect, "^End\\s+Select$");
    RX(withRe, "^With\\s+(.+)$");
    RX(endWith, "^End\\s+With$");
#undef RX

    if (t.isEmpty()) return QString();
    if (optionRe.match(t).hasMatch()) return QString();
    if ((m = subRe.match(t)).hasMatch()) {
        QString kind = m.captured(1).toLower();
        QString name = m.captured(2);
        if (kind.startsWith(QLatin1String("property let")) || kind.startsWith(QLatin1String("property set"))) name = QStringLiteral("set") + name;
        QString defaults;
        QStringList params = vbaParams(m.captured(3), defaults, st);
        bool isFunction = kind == QLatin1String("function") || kind.startsWith(QLatin1String("property get"));
        st.blocks << (isFunction ? QStringLiteral("function") : QStringLiteral("sub"));
        st.currentFunction = isFunction ? name : QString();
        st.procedure = m.captured(2).toLower();
        st.guard.clear();
        st.handlers.clear();
        st.inHandler = st.resumeNext = false;
        QString out = QStringLiteral("function %1(%2) {").arg(name, params.join(QStringLiteral(", "))) + defaults;
        if (isFunction) out += QStringLiteral(" var __r_%1;").arg(name);
        return out;
    }
    if (endSub.match(t).hasMatch()) {
        QString kind = st.blocks.isEmpty() ? QString() : st.blocks.takeLast();
        QString out = kind == QLatin1String("function") ? QStringLiteral("return __r_%1; }").arg(st.currentFunction) : QStringLiteral("}");
        out.prepend(vbaEndGuard(st));
        if (st.inHandler) out += QStringLiteral(" }");
        st.inHandler = st.resumeNext = false;
        st.currentFunction.clear();
        return out;
    }
    if ((m = ifThen.match(t)).hasMatch()) { st.blocks << QStringLiteral("if"); return QStringLiteral("if (%1) {").arg(vbaExpr(m.captured(1), st)); }
    if ((m = ifInline.match(t)).hasMatch()) {
        QString rest = m.captured(2);
        QString thenPart = rest, elsePart;
        static const QRegularExpression elseSplit(QStringLiteral("\\s+Else\\s+"), QRegularExpression::CaseInsensitiveOption);
        QRegularExpressionMatch em = elseSplit.match(rest);
        if (em.hasMatch()) { thenPart = rest.left(em.capturedStart()); elsePart = rest.mid(em.capturedEnd()); }
        QStringList a, b;
        foreach (const QString &p, splitTopLevel(thenPart, ':')) a << vbaSimpleStatement(p, st);
        QString out = QStringLiteral("if (%1) { %2 }").arg(vbaExpr(m.captured(1), st), a.join(' '));
        if (!elsePart.isEmpty()) {
            foreach (const QString &p, splitTopLevel(elsePart, ':')) b << vbaSimpleStatement(p, st);
            out += QStringLiteral(" else { %1 }").arg(b.join(' '));
        }
        return out;
    }
    if ((m = elseIf.match(t)).hasMatch()) return QStringLiteral("} else if (%1) {").arg(vbaExpr(m.captured(1), st));
    if (elseRe.match(t).hasMatch()) return QStringLiteral("} else {");
    if (endIf.match(t).hasMatch()) { if (!st.blocks.isEmpty()) st.blocks.removeLast(); return QStringLiteral("}"); }
    if ((m = forEach.match(t)).hasMatch()) {
        QString var = m.captured(1);
        st.variables.insert(var.toLower());
        st.canon.insert(var.toLower(), var);
        st.blocks << QStringLiteral("for");
        int k = ++st.counter;
        return QStringLiteral("for (var %1, __it%2 = __iter(%3); (%1 = __it%2.next()) !== __END; ) {").arg(var).arg(k).arg(vbaExpr(m.captured(2), st));
    }
    if ((m = forRe.match(t)).hasMatch()) {
        QString var = m.captured(1);
        if (!st.canon.contains(var.toLower())) st.canon.insert(var.toLower(), var);
        st.blocks << QStringLiteral("for");
        int k = ++st.counter;
        QString step = m.captured(4).isEmpty() ? QStringLiteral("1") : vbaExpr(m.captured(4), st);
        return QStringLiteral("for (var %1 = %2, __e%3 = %4, __s%3 = %5; __s%3 >= 0 ? %1 <= __e%3 : %1 >= __e%3; %1 += __s%3) {")
            .arg(var, vbaExpr(m.captured(2), st)).arg(k).arg(vbaExpr(m.captured(3), st), step);
    }
    if (nextRe.match(t).hasMatch()) { if (!st.blocks.isEmpty()) st.blocks.removeLast(); return QStringLiteral("}"); }
    if ((m = doWhile.match(t)).hasMatch()) {
        st.blocks << QStringLiteral("dowhile");
        QString c = vbaExpr(m.captured(2), st);
        return m.captured(1).compare(QLatin1String("Until"), Qt::CaseInsensitive) == 0 ? QStringLiteral("while (!(%1)) {").arg(c) : QStringLiteral("while (%1) {").arg(c);
    }
    if (doRe.match(t).hasMatch()) { st.blocks << QStringLiteral("do"); return QStringLiteral("do {"); }
    if ((m = loopRe.match(t)).hasMatch()) {
        QString kind = st.blocks.isEmpty() ? QString() : st.blocks.takeLast();
        if (kind == QLatin1String("dowhile")) return QStringLiteral("}");
        if (m.captured(1).isEmpty()) return QStringLiteral("} while (true);");
        QString c = vbaExpr(m.captured(2), st);
        return m.captured(1).compare(QLatin1String("Until"), Qt::CaseInsensitive) == 0 ? QStringLiteral("} while (!(%1));").arg(c) : QStringLiteral("} while (%1);").arg(c);
    }
    if ((m = whileRe.match(t)).hasMatch()) { st.blocks << QStringLiteral("while"); return QStringLiteral("while (%1) {").arg(vbaExpr(m.captured(1), st)); }
    if (wendRe.match(t).hasMatch()) { if (!st.blocks.isEmpty()) st.blocks.removeLast(); return QStringLiteral("}"); }
    if ((m = selectRe.match(t)).hasMatch()) {
        int k = ++st.counter;
        QString var = QStringLiteral("__sel%1").arg(k);
        st.selVars << var;
        st.blocks << QStringLiteral("select");
        return QStringLiteral("var %1 = %2; if (false) {").arg(var, vbaExpr(m.captured(1), st));
    }
    // "Case 1: x = 2" / "Case Else: x = 0": the case, then the statements after the colon
    if (caseRe.match(t).hasMatch()) {
        QStringList parts = splitTopLevel(t, ':');
        if (parts.size() > 1 && !parts.at(1).trimmed().isEmpty() && !parts.at(1).startsWith('=')) {
            QString head = vbaStatement(parts.first().trimmed(), st);
            QString tail = vbaStatement(parts.mid(1).join(QStringLiteral(":")).trimmed(), st);
            return head + QLatin1Char(' ') + tail;
        }
    }
    if (caseElse.match(t).hasMatch()) return QStringLiteral("} else {");
    if ((m = caseRe.match(t)).hasMatch()) return QStringLiteral("} else if (%1) {").arg(vbaCaseCondition(m.captured(1), st));
    if (endSelect.match(t).hasMatch()) {
        if (!st.selVars.isEmpty()) st.selVars.removeLast();
        if (!st.blocks.isEmpty()) st.blocks.removeLast();
        return QStringLiteral("}");
    }
    if ((m = withRe.match(t)).hasMatch()) {
        int k = ++st.counter;
        QString var = QStringLiteral("__w%1").arg(k);
        QString target = vbaExpr(m.captured(1), st);
        st.withVars << var;
        st.blocks << QStringLiteral("with");
        return QStringLiteral("var %1 = %2; {").arg(var, target);
    }
    if (endWith.match(t).hasMatch()) {
        if (!st.withVars.isEmpty()) st.withVars.removeLast();
        if (!st.blocks.isEmpty()) st.blocks.removeLast();
        return QStringLiteral("}");
    }
    // multiple statements separated by ':'
    QStringList parts = splitTopLevel(t, ':');
    if (parts.size() > 1 && !t.endsWith(':')) {
        QStringList out;
        foreach (const QString &p, parts) {
            QString one = p.trimmed();
            if (one.startsWith('=')) { out.clear(); break; }   // ":=" named argument
            out << vbaStatement(one, st);
        }
        if (!out.isEmpty()) return out.join(' ');
    }
    return vbaSimpleStatement(t, st);
}

// Pre-scan: collect Sub/Function names and Dim'd variables so later references resolve.
void vbaPrescan(const QStringList &lines, VbaState &st)
{
    static const QRegularExpression subRe(QStringLiteral("^\\s*(?:(?:Public|Private|Friend)\\s+)?(?:Static\\s+)?(?:Sub|Function|Property\\s+Get)\\s+(\\w+)"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression fnRe(QStringLiteral("^\\s*(?:(?:Public|Private|Friend)\\s+)?(?:Static\\s+)?Function\\s+(\\w+)"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression label(QStringLiteral("^\\s*([A-Za-z_]\\w*):\\s*(?:'.*)?$"));
    QString procedure;
    foreach (const QString &l, lines) {
        QRegularExpressionMatch m = label.match(l);
        if (m.hasMatch()) { st.labels[procedure].insert(m.captured(1).toLower()); continue; }
        m = subRe.match(l);
        if (m.hasMatch()) procedure = m.captured(1).toLower();
        if (m.hasMatch()) {
            st.canon.insert(m.captured(1).toLower(), m.captured(1));
            if (fnRe.match(l).hasMatch()) st.functions.insert(m.captured(1).toLower());
        }
    }
}

QString vbaCanonicalize(const QString &js, const VbaState &st, const QStringList &knownNames)
{
    QHash<QString, QString> canon = st.canon;
    foreach (const QString &b, vbaBuiltins()) if (!st.variables.contains(b.toLower())) canon.insert(b.toLower(), b);
    foreach (const QString &k, knownNames) canon.insert(k.toLower(), k);
    static const QRegularExpression ident(QStringLiteral("(?<![\\w.\\x{E000}-\\x{F8FF}])([A-Za-z_]\\w*)"));
    static const QSet<QString> jsWords = QSet<QString>() << "var" << "function" << "return" << "if" << "else" << "for" << "while" << "do"
                                                         << "break" << "true" << "false" << "null" << "undefined" << "new" << "this";
    QString out;
    int last = 0;
    QRegularExpressionMatchIterator it = ident.globalMatch(js);
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        QString w = m.captured(1);
        if (jsWords.contains(w)) continue;
        QString c = canon.value(w.toLower());
        if (c.isEmpty() || c == w) continue;
        out += js.mid(last, m.capturedStart() - last) + c;
        last = m.capturedEnd();
    }
    out += js.mid(last);
    return out;
}

} // namespace

// VBA default property: "ws.Cells(2, 1) = 5" / "Range("A1") = x" assign the cell's Value.
static QString vbaRangeDefaultAssign(const QString &js)
{
    QStringList lines = js.split('\n');
    static const QRegExp re(QStringLiteral("^(\\s*)([A-Za-z_][A-Za-z0-9_.]*\\(.*\\)) = (.+);(\\s*)$"));
    for (int i = 0; i < lines.size(); ++i) {
        QRegExp m = re;
        if (!m.exactMatch(lines.at(i))) continue;
        QString lhs = m.cap(2);
        // balanced, and the last call in the chain is Cells/Range/Offset/Resize
        int depth = 0, lastOpen = -1;
        bool ok = true;
        for (int k = 0; k < lhs.size(); ++k) {
            if (lhs.at(k) == '(') { if (depth == 0) lastOpen = k; ++depth; }
            else if (lhs.at(k) == ')') { if (--depth < 0) ok = false; }
            else if (lhs.at(k) == '=' && depth == 0) ok = false;
        }
        if (!ok || depth != 0 || lastOpen < 0) continue;
        int b = lastOpen;
        while (b > 0 && (lhs.at(b - 1).isLetterOrNumber() || lhs.at(b - 1) == '_')) --b;
        QString fn = lhs.mid(b, lastOpen - b);
        if (fn != QLatin1String("Cells") && fn != QLatin1String("Range") && fn != QLatin1String("Offset") && fn != QLatin1String("Resize")) continue;
        lines[i] = m.cap(1) + lhs + QStringLiteral(".Value = ") + m.cap(3) + ';' + m.cap(4);
    }
    return lines.join('\n');
}

Result fromVba(const QString &code, const QStringList &knownNames)
{
    Result r;
    VbaState st;
    QStringList rawLines = code.split('\n');
    for (int i = 0; i < rawLines.size(); ++i) if (rawLines[i].endsWith('\r')) rawLines[i].chop(1);
    vbaPrescan(rawLines, st);
    foreach (const QString &k, knownNames) { st.canon.insert(k.toLower(), k); }

    Masked mk;
    QStringList outLines;
    for (int i = 0; i < rawLines.size(); ++i) {
        QString comment;
        QString line = vbaMaskLine(rawLines.at(i), mk, comment);
        int extra = 0;
        // line continuation " _"
        while (line.trimmed().endsWith(QLatin1String(" _")) || line.trimmed() == QLatin1String("_")) {
            QString l = line.trimmed();
            l.chop(1);
            if (i + 1 >= rawLines.size()) { line = l; break; }
            ++i;
            ++extra;
            QString c2;
            line = l + ' ' + vbaMaskLine(rawLines.at(i), mk, c2).trimmed();
            if (!c2.isEmpty()) comment += ' ' + c2;
        }
        QString indent;
        for (int k = 0; k < line.size() && (line.at(k) == ' ' || line.at(k) == '\t'); ++k) indent += line.at(k);
        QString js;
        int errorsBefore = st.errors.size();
        js = vbaStatement(line, st);
        for (int e = errorsBefore; e < st.errors.size(); ++e) st.errors[e] = QStringLiteral("Line %1: %2").arg(i + 1 - extra).arg(st.errors[e]);
        QString full = indent + js;
        if (!comment.isEmpty()) full += (js.isEmpty() ? QString() : QStringLiteral(" ")) + mk.add(comment);
        outLines << full;
        for (int k = 0; k < extra; ++k) outLines << QString();
    }
    if (!st.blocks.isEmpty())
        r.errors << QStringLiteral("Unclosed block(s) at end of module: %1").arg(st.blocks.join(QStringLiteral(", ")));
    QString js = outLines.join('\n');
    // Class_Initialize gives the module variables their first values
    if (st.canon.contains(QStringLiteral("class_initialize"))) js += QStringLiteral("\n") + st.canon.value(QStringLiteral("class_initialize")) + QStringLiteral("();");
    js = vbaCanonicalize(js, st, knownNames + (QStringList() << "app" << "db" << "excel" << "analysis" << "report" << "auth" << "qr"));
    js = fixKnownMembers(js, knownNames + (QStringList() << "app" << "db" << "excel" << "analysis" << "report" << "auth" << "qr"));
    js = vbaRangeDefaultAssign(js);
    r.js = mk.restore(js);
    r.errors << st.errors;
    r.warnings << st.warnings;
    return r;
}

Result toJavaScript(const QString &code, const QString &language, const QStringList &knownNames)
{
    if (language == QLatin1String("vba")) return fromVba(code, knownNames);
    if (language == QLatin1String("r")) return fromR(code, knownNames);
    if (language == QLatin1String("csharp") || language == QLatin1String("java") || language == QLatin1String("cpp"))
        return fromCFamily(code, language, knownNames + (QStringList() << "app" << "db" << "excel" << "analysis" << "report" << "auth" << "qr"));
    Result r;
    r.js = code;
    return r;
}

QString prelude()
{
    QString js;
    foreach (const QString &name, QStringList() << QStringLiteral(":/sgab/prelude.js") << QStringLiteral(":/sgab/rlang.js")) {
        QFile f(name);
        if (f.open(QIODevice::ReadOnly)) js += QString::fromUtf8(f.readAll()) + QLatin1Char('\n');
    }
    return js;
}

QString handlerKey(const QString &functionName)
{
    QString n = functionName.toLower();
    int us = n.lastIndexOf('_');
    if (us <= 0 || us == n.size() - 1) return n;
    QString widget = n.left(us);
    QString ev = n.mid(us + 1);
    static QHash<QString, QString> alias;
    if (alias.isEmpty()) {
        alias.insert("click", "clicked");
        alias.insert("onclick", "clicked");
        alias.insert("change", "changed");
        alias.insert("textchanged", "changed");
        alias.insert("valuechanged", "changed");
        alias.insert("checkedchanged", "changed");
        alias.insert("selectedindexchanged", "changed");
        alias.insert("afterupdate", "changed");
        alias.insert("select", "selected");
        alias.insert("selectionchanged", "selected");
        alias.insert("rowchanged", "selected");
        alias.insert("cellclick", "selected");
        alias.insert("activate", "load");
        alias.insert("initialize", "load");
        alias.insert("open", "load");
        alias.insert("shown", "load");
        alias.insert("formclosing", "closing");
        alias.insert("queryclose", "closing");
        alias.insert("formclosed", "closed");
        alias.insert("terminate", "closed");
        alias.insert("tick", "timeout");
        alias.insert("timer", "timeout");
        alias.insert("enter", "entered");
        alias.insert("keypress", "entered");
        alias.insert("returnpressed", "entered");
        alias.insert("cellvaluechanged", "edited");
        alias.insert("cellendedit", "edited");
    }
    if (alias.contains(ev)) ev = alias.value(ev);
    return widget + '_' + ev;
}

} // namespace Transpiler

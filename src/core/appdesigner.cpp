#include "appdesigner.h"
#include "auth.h"
#include "compat.h"
#include "database.h"

#include "formcode.h"
#include "widgetregistry.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJSEngine>
#include <QTextStream>
#include <QHash>
#include <QMap>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

// ================================================================ built-in planner

namespace {

QString norm(const QString &s)
{
    QString o;
    foreach (const QChar c, s) if (c.isLetterOrNumber()) o += c.toLower();
    return o;
}

QString singularWord(const QString &w)
{
    if (w.size() > 4 && w.endsWith(QLatin1String("ies"))) return w.left(w.size() - 3) + QLatin1Char('y');
    if (w.size() > 3 && w.endsWith(QLatin1Char('s')) && !w.endsWith(QLatin1String("ss"))) return w.left(w.size() - 1);
    return w;
}

QString pretty(const QString &c)
{
    QString s = c;
    s.replace(QLatin1Char('_'), QLatin1Char(' '));
    return s.simplified();
}

bool isNumeric(const QString &type)
{
    const QString u = type.toUpper();
    return u.contains(QLatin1String("INT")) || u.contains(QLatin1String("REAL")) || u.contains(QLatin1String("NUM")) ||
           u.contains(QLatin1String("DOUB")) || u.contains(QLatin1String("FLOAT")) || u.contains(QLatin1String("DEC"));
}

// Keywords of requests; several spellings map to one meaning.
const char *kKeywords[][2] = {
    // what the form is for
    {"add", "add"}, {"new", "add"}, {"enter", "add"}, {"entry", "add"}, {"entries", "add"}, {"register", "add"}, {"registration", "add"},
    {"input", "add"}, {"insert", "add"}, {"submit", "add"}, {"capture", "add"}, {"signup", "add"}, {"booking", "add"}, {"order", "add"},
    {"edit", "edit"}, {"update", "edit"}, {"manage", "edit"}, {"maintain", "edit"}, {"modify", "edit"}, {"editing", "edit"}, {"browse", "edit"},
    {"list", "list"}, {"view", "list"}, {"see", "list"}, {"display", "list"}, {"show", "list"}, {"table", "list"}, {"grid", "list"},
    {"all", "list"}, {"records", "list"}, {"overview", "dashboard"}, {"dashboard", "dashboard"}, {"summary", "dashboard"},
    {"statistics", "dashboard"}, {"stats", "dashboard"}, {"monitor", "dashboard"},
    {"readonly", "readonly"}, {"read", "readonly"},
    // parts
    {"search", "search"}, {"find", "search"}, {"lookup", "search"}, {"look", "search"},
    {"filter", "filter"}, {"filters", "filter"}, {"dropdown", "filter"}, {"choose", "filter"}, {"select", "filter"}, {"per", "by"}, {"by", "by"},
    {"chart", "chart"}, {"charts", "chart"}, {"graph", "chart"}, {"graphs", "chart"}, {"plot", "chart"}, {"diagram", "chart"}, {"visual", "chart"},
    {"pie", "pie"}, {"donut", "pie"}, {"line", "line"}, {"trend", "line"}, {"area", "area"}, {"bar", "bar"}, {"bars", "bar"}, {"column", "bar"},
    {"horizontal", "hbar"},
    {"total", "sum"}, {"totals", "sum"}, {"sum", "sum"}, {"kpi", "kpi"}, {"kpis", "kpi"}, {"card", "kpi"}, {"cards", "kpi"},
    {"average", "avg"}, {"avg", "avg"}, {"mean", "avg"}, {"count", "count"}, {"number", "count"}, {"many", "count"},
    {"maximum", "max"}, {"max", "max"}, {"highest", "max"}, {"biggest", "max"}, {"largest", "max"}, {"minimum", "min"}, {"min", "min"},
    {"lowest", "min"}, {"smallest", "min"}, {"gauge", "gauge"}, {"meter", "gauge"},
    {"pivot", "pivot"}, {"crosstab", "pivot"}, {"tree", "tree"}, {"hierarchy", "tree"},
    {"delete", "delete"}, {"remove", "remove"}, {"erase", "delete"}, {"without", "remove"}, {"hide", "remove"}, {"drop", "remove"},
    {"export", "export"}, {"excel", "export"}, {"download", "export"}, {"import", "import"}, {"upload", "import"},
    {"report", "report"}, {"analysis", "report"}, {"analyze", "report"}, {"analyse", "report"},
    {"save", "save"}, {"clear", "clear"}, {"reset", "clear"}, {"refresh", "refresh"}, {"reload", "refresh"},
    {"navigator", "navigator"}, {"navigation", "navigator"}, {"next", "navigator"}, {"previous", "navigator"},
    {"button", "button"}, {"buttons", "button"}, {"field", "field"}, {"fields", "field"}, {"box", "field"}, {"boxes", "field"},
    {"required", "required"}, {"mandatory", "required"}, {"must", "required"}, {"compulsory", "required"},
    {"times", "times"}, {"multiplied", "times"}, {"plus", "plus"}, {"minus", "minus"}, {"divided", "divided"},
    {"title", "title"}, {"call", "title"}, {"rename", "title"}, {"called", "title"}, {"heading", "title"},
    {"close", "quit"}, {"exit", "quit"}, {"quit", "quit"},
    {"change", "change"}, {"make", "change"}, {"turn", "change"}, {"switch", "change"}, {"instead", "change"}, {"use", "change"},
    {"also", "also"}, {"include", "also"}, {"with", "with"},
    {0, 0}};

// Spelling fixes for a design request. A misspelled design word ("buton", "chrat") is left alone, so it
// is not "fixed" into a data value that happens to look alike ("buton" -> Boston); table and column
// names are still fixed ("limt" -> Credit Limit).
QList<AiText::Correction> designFixes(const QString &text, const QHash<QString, AiText::Correction> &vocabulary)
{
    static QStringList designWords;
    if (designWords.isEmpty())
        for (int i = 0; kKeywords[i][0]; ++i)
            if (qstrlen(kKeywords[i][0]) >= 4) designWords << QLatin1String(kKeywords[i][0]);
    QList<AiText::Correction> out;
    foreach (const AiText::Correction &c, AiText::corrections(text, vocabulary)) {
        const QString w = c.from.toLower();
        bool designWord = false;
        if (c.kind == QLatin1String("value") && w.size() >= 4 && !vocabulary.contains(w))
            foreach (const QString &d, designWords)
                if (d.at(0) == w.at(0) && AiText::editDistance(w, d) <= 1) { designWord = true; break; }
        if (!designWord) out << c;
    }
    return out;
}

const QSet<QString> &stopWords()
{
    static QSet<QString> s;
    if (s.isEmpty()) {
        const char *w[] = {"a", "an", "the", "to", "for", "of", "and", "or", "in", "on", "at", "i", "we", "want", "need", "would", "like",
                           "please", "can", "could", "you", "me", "my", "our", "it", "its", "that", "this", "these", "is", "are", "be", "which",
                           "where", "some", "each", "every", "form", "forms", "app", "screen", "page", "window", "so", "build", "create",
                           "design", "give", "get", "have", "has", "there", "then", "also", "them", "they", "their", "from", "into", "one",
                           "two", "below", "under", "above", "top", "bottom", "next", "small", "big", "simple", "nice", "good", "data",
                           "should", "will", "let", "lets", "user", "users", "people", "too", "more", "just", "only", "as", "how", "what",
                           "do", "does", "by", "per", 0};
        for (int i = 0; w[i]; ++i) s.insert(QLatin1String(w[i]));
    }
    return s;
}

struct Token {
    QString word;        // as typed (lower case)
    QString keyword;     // meaning, or empty
    QString table;       // a table name
    QString column;      // a column name
    QString columnTable; // the table of the column
};

struct Analysis {
    QList<Token> tokens;
    QStringList understood;
    QString quoted;      // text in quotes ("call it 'Stock list'")
    bool colored = false;    // "a color QR code"
    QStringList modern;  // modern widgets named in the request ("tags", "a rating", "progress ring")
    bool has(const QString &kw) const { foreach (const Token &t, tokens) if (t.keyword == kw) return true; return false; }
    int index(const QString &kw, int from = 0) const
    {
        for (int i = from; i < tokens.size(); ++i) if (tokens.at(i).keyword == kw) return i;
        return -1;
    }
};

class Vocabulary {
public:
    explicit Vocabulary(Database *db)
    {
        if (db && db->isOpen()) {
            m_tables = db->tables();
            foreach (const QString &t, m_tables) {
                QList<ColumnDef> cols = db->columns(t);
                foreach (const ColumnDef &c, cols) {
                    if (c.name.startsWith(QLatin1Char('_'))) continue;
                    m_columns[t] << c.name;
                    m_types[t + QLatin1Char('.') + c.name] = c.type;
                }
            }
        }
    }
    QStringList tables() const { return m_tables; }
    QStringList columns(const QString &t) const { return m_columns.value(t); }
    QString type(const QString &t, const QString &c) const { return m_types.value(t + QLatin1Char('.') + c); }

    Analysis analyse(const QString &textIn, const QString &preferIn) const
    {
        Analysis a;
        QString preferTable = preferIn;
        if (preferTable.isEmpty()) {
            // the table the request talks about decides what "name" or "date" means
            foreach (const QString &w, textIn.toLower().split(QRegularExpression(QStringLiteral("[^\\w]+")), SGAB_SKIP_EMPTY)) {
                if (w.size() < 4 || stopWords().contains(w) || !keywordExact(w).isEmpty()) continue;
                QString t = tableExact(w);
                if (t.isEmpty()) t = AppSpec::closestName(w, m_tables);
                if (!t.isEmpty()) { preferTable = t; break; }
            }
        }
        QString text = textIn;
        QRegularExpression quote(QStringLiteral("[\"“”']([^\"“”']{2,60})[\"“”']"));
        QRegularExpressionMatch qm = quote.match(text);
        if (qm.hasMatch()) { a.quoted = qm.captured(1).trimmed(); text.remove(qm.captured(0)); }
        QStringList words;
        foreach (const QString &w, text.toLower().split(QRegularExpression(QStringLiteral("[^\\w*+/=-]+")), SGAB_SKIP_EMPTY)) {
            // "qty*price" -> qty * price
            QStringList parts = w.split(QRegularExpression(QStringLiteral("(?=[*+/=])|(?<=[*+/=])")), SGAB_SKIP_EMPTY);
            words << parts;
        }
        for (int i = 0; i < words.size(); ++i) {
            const QString w = words.at(i);
            Token t;
            t.word = w;
            if (w == QLatin1String("*") || w == QLatin1String("x")) { t.keyword = QStringLiteral("times"); a.tokens << t; continue; }
            if (w == QLatin1String("+")) { t.keyword = QStringLiteral("plus"); a.tokens << t; continue; }
            if (w == QLatin1String("/")) { t.keyword = QStringLiteral("divided"); a.tokens << t; continue; }
            if (w == QLatin1String("-") || w == QLatin1String("=")) { if (w == QLatin1String("=")) t.keyword = QStringLiteral("equals"); a.tokens << t; continue; }
            // two-word column names first ("unit price" -> Unit_Price, "sales rep" -> Sales_Rep)
            if (i + 1 < words.size()) {
                QString two = words.at(i) + words.at(i + 1);
                QString tt, cc;
                if (columnExact(two, preferTable, &tt, &cc)) {
                    t.word = words.at(i) + QLatin1Char(' ') + words.at(i + 1);
                    t.column = cc;
                    t.columnTable = tt;
                    a.tokens << t;
                    ++i;
                    continue;
                }
            }
            const QRegularExpression alpha(QStringLiteral("^[a-z]+$"));
            if (i + 1 < words.size() && !stopWords().contains(words.at(i + 1)) && keywordExact(words.at(i)).isEmpty()
                && alpha.match(words.at(i)).hasMatch() && alpha.match(words.at(i + 1)).hasMatch()) {
                QString two = words.at(i) + words.at(i + 1);
                QString tt, cc;
                int d = 99;
                columnFuzzy(two, preferTable, &tt, &cc, &d);
                if (!cc.isEmpty() && d <= 2 && norm(cc).size() >= 7 && norm(cc).contains(QRegularExpression(QStringLiteral("^.{3}")))
                    && AiText::editDistance(two, norm(cc)) <= 2) {
                    t.word = words.at(i) + QLatin1Char(' ') + words.at(i + 1);
                    t.column = cc;
                    t.columnTable = tt;
                    a.understood << QStringLiteral("%1 \u2192 %2").arg(t.word, cc);
                    a.tokens << t;
                    ++i;
                    continue;
                }
            }
            if (w == QLatin1String("name") || w == QLatin1String("names")) {
                QString tt, cc;
                if (nameColumn(preferTable, &tt, &cc)) { t.column = cc; t.columnTable = tt; a.tokens << t; continue; }
            }
            QString kw = keywordExact(w);
            if (!kw.isEmpty() && !(kw == QLatin1String("add") && w == QLatin1String("order") && tableExact(w).size())) {
                t.keyword = kw;
                // a keyword that is also exactly a column ("Total", "Date") stays a column when the data has it
                QString tt, cc;
                if (columnExact(w, preferTable, &tt, &cc) && kw != QLatin1String("by") && kw != QLatin1String("add") && kw != QLatin1String("list")
                    && kw != QLatin1String("delete") && kw != QLatin1String("remove")) {
                    t.column = cc;
                    t.columnTable = tt;
                }
                a.tokens << t;
                continue;
            }
            QString tb = tableExact(w);
            if (!tb.isEmpty()) { t.table = tb; a.tokens << t; continue; }
            QString tt, cc;
            if (columnExact(w, preferTable, &tt, &cc)) { t.column = cc; t.columnTable = tt; a.tokens << t; continue; }
            if (stopWords().contains(w) || w.size() < 3 || w.at(0).isDigit()) { a.tokens << t; continue; }
            // misspellings
            int dk = 99, dt = 99, dc = 99;
            QString fk = keywordFuzzy(w, &dk);
            QString ft = AppSpec::closestName(w, m_tables, &dt);
            QString fcTable, fc;
            columnFuzzy(w, preferTable, &fcTable, &fc, &dc);
            if (ft.isEmpty()) dt = 99;
            if (fc.isEmpty()) dc = 99;
            if (fk.isEmpty()) dk = 99;
            if (dk < 99 && dk <= dt && dk <= dc) {
                t.keyword = fk;
                a.understood << QStringLiteral("%1 → %2").arg(w, canonicalWord(w, fk));
            } else if (dt < 99 && dt <= dc) {
                t.table = ft;
                a.understood << QStringLiteral("%1 → %2").arg(w, ft);
            } else if (dc < 99) {
                t.column = fc;
                t.columnTable = fcTable;
                a.understood << QStringLiteral("%1 → %2").arg(w, fc);
            }
            a.tokens << t;
        }
        a.understood.removeDuplicates();
        return a;
    }

private:
    static QString keywordExact(const QString &w)
    {
        for (int i = 0; kKeywords[i][0]; ++i) if (w == QLatin1String(kKeywords[i][0])) return QLatin1String(kKeywords[i][1]);
        return QString();
    }
    static QString canonicalWord(const QString &typed, const QString &kw)
    {
        int best = 99;
        QString out = kw;
        for (int i = 0; kKeywords[i][0]; ++i) {
            if (kw != QLatin1String(kKeywords[i][1])) continue;
            int d = AiText::editDistance(typed, QLatin1String(kKeywords[i][0]));
            if (d < best) { best = d; out = QLatin1String(kKeywords[i][0]); }
        }
        return out;
    }
    static QString keywordFuzzy(const QString &w, int *dist)
    {
        if (w.size() < 4) return QString();
        int allowed = w.size() <= 6 ? 1 : 2;
        int best = 99;
        QString kw;
        for (int i = 0; kKeywords[i][0]; ++i) {
            QString k = QLatin1String(kKeywords[i][0]);
            if (k.size() < 4) continue;
            int d = AiText::editDistance(w, k);
            if (d <= allowed && d < best) { best = d; kw = QLatin1String(kKeywords[i][1]); }
        }
        *dist = best;
        return kw;
    }
    // "name": the column that names the record (Customer_Name, Name, or Customer in Customers)
    bool nameColumn(const QString &prefer, QString *table, QString *col) const
    {
        QStringList order = m_tables;
        if (!prefer.isEmpty() && order.contains(prefer)) { order.removeAll(prefer); order.prepend(prefer); }
        foreach (const QString &t, order)
            foreach (const QString &c, m_columns.value(t))
                if (norm(c).contains(QLatin1String("name"))) { *table = t; *col = c; return true; }
        foreach (const QString &t, order)
            foreach (const QString &c, m_columns.value(t))
                if (singularWord(norm(c)) == singularWord(norm(t))) { *table = t; *col = c; return true; }
        return false;
    }
    QString tableExact(const QString &w) const
    {
        foreach (const QString &t, m_tables)
            if (norm(t) == w || singularWord(norm(t)) == singularWord(w)) return t;
        return QString();
    }
    bool columnExact(const QString &w, const QString &prefer, QString *table, QString *col) const
    {
        QStringList order = m_tables;
        if (!prefer.isEmpty() && order.contains(prefer)) { order.removeAll(prefer); order.prepend(prefer); }
        foreach (const QString &t, order)
            foreach (const QString &c, m_columns.value(t))
                if (norm(c) == w || singularWord(norm(c)) == singularWord(w)) { *table = t; *col = c; return true; }
        return false;
    }
    void columnFuzzy(const QString &w, const QString &prefer, QString *table, QString *col, int *dist) const
    {
        QStringList order = m_tables;
        if (!prefer.isEmpty() && order.contains(prefer)) { order.removeAll(prefer); order.prepend(prefer); }
        *dist = 99;
        foreach (const QString &t, order) {
            int d = 99;
            QString c = AppSpec::closestName(w, m_columns.value(t), &d);
            if (!c.isEmpty() && d >= 0 && d < *dist) { *dist = d; *table = t; *col = c; }
        }
    }

    QStringList m_tables;
    QHash<QString, QStringList> m_columns;
    QHash<QString, QString> m_types;
};

QJsonObject item(const char *kind)
{
    QJsonObject o;
    o[QStringLiteral("kind")] = QLatin1String(kind);
    return o;
}

QString aggFrom(const Analysis &a, const QString &def)
{
    if (a.has(QStringLiteral("avg"))) return QStringLiteral("avg");
    if (a.has(QStringLiteral("max"))) return QStringLiteral("max");
    if (a.has(QStringLiteral("min"))) return QStringLiteral("min");
    if (a.has(QStringLiteral("count"))) return QStringLiteral("count");
    if (a.has(QStringLiteral("sum"))) return QStringLiteral("sum");
    return def;
}

QString chartTypeFrom(const Analysis &a)
{
    if (a.has(QStringLiteral("pie"))) return QStringLiteral("pie");
    if (a.has(QStringLiteral("hbar"))) return QStringLiteral("hbar");
    if (a.has(QStringLiteral("area"))) return QStringLiteral("area");
    if (a.has(QStringLiteral("line"))) return QStringLiteral("line");
    if (a.has(QStringLiteral("bar"))) return QStringLiteral("bar");
    return QString();
}

// The modern widgets by the words people use for them. Two-word names first.
struct ModernWord { const char *words; const char *type; };
const ModernWord kModernWords[] = {
    {"qr code scanner", "QrScanner"}, {"qr code reader", "QrScanner"}, {"qr scanner", "QrScanner"}, {"qr reader", "QrScanner"}, {"scan qr", "QrScanner"},
    {"qr code", "QrCode"}, {"qr codes", "QrCode"},
    {"app bar", "AppBar"}, {"header bar", "AppBar"}, {"top bar", "AppBar"}, {"nav bar", "AppBar"}, {"title bar", "AppBar"},
    {"tab bar", "TabBar"}, {"segmented control", "TabBar"}, {"card list", "CardList"}, {"progress ring", "ProgressRing"},
    {"circular progress", "ProgressRing"}, {"progress circle", "ProgressRing"}, {"color picker", "ColorPicker"}, {"colour picker", "ColorPicker"},
    {"busy indicator", "Spinner"}, {"loading spinner", "Spinner"}, {"status badge", "Badge"}, {"star rating", "Rating"},
    {"profile picture", "Avatar"}, {"activity feed", "Timeline"}, {"filter chips", "Tags"},
    {"tags", "Tags"}, {"tag", "Tags"}, {"chips", "Tags"}, {"chip", "Tags"}, {"pills", "Tags"},
    {"badge", "Badge"}, {"badges", "Badge"}, {"avatar", "Avatar"}, {"avatars", "Avatar"},
    {"rating", "Rating"}, {"ratings", "Rating"}, {"stars", "Rating"},
    {"stepper", "Steps"}, {"steps", "Steps"}, {"wizard", "Steps"},
    {"tabs", "TabBar"}, {"accordion", "Accordion"}, {"faq", "Accordion"}, {"collapsible", "Accordion"},
    {"alert", "Alert"}, {"banner", "Alert"}, {"notice", "Alert"},
    {"timeline", "Timeline"}, {"breadcrumb", "Breadcrumb"}, {"breadcrumbs", "Breadcrumb"},
    {"appbar", "AppBar"}, {"navbar", "AppBar"}, {"tabbar", "TabBar"}, {"cardlist", "CardList"}, {"leaderboard", "CardList"},
    {"qr", "QrCode"}, {"qrcode", "QrCode"}, {"qrscanner", "QrScanner"},
    {"ring", "ProgressRing"}, {"spinner", "Spinner"}, {"icon", "Icon"}, {"colorpicker", "ColorPicker"},
    {0, 0}};

QStringList modernWidgetsIn(const QString &request, QSet<QString> *consumed)
{
    QMap<int, QString> found;   // by position in the request
    QString unquoted = request;
    unquoted.remove(QRegularExpression(QStringLiteral("'[^']*'|\"[^\"]*\"")));
    QStringList ws = AiText::words(unquoted);
    QVector<bool> used(ws.size(), false);
    for (int k = 0; kModernWords[k].words; ++k) {
        const QStringList parts = QString::fromLatin1(kModernWords[k].words).split(QLatin1Char(' '));
        for (int i = 0; i + parts.size() <= ws.size(); ++i) {
            bool match = true;
            for (int j = 0; j < parts.size() && match; ++j) {
                const QString w = ws.at(i + j), p = parts.at(j);
                if (used.at(i + j)) match = false;
                else if (w == p) continue;
                // a typo in a longer word: "accordian", "timline", "breadcrum"
                else if (p.size() >= 6 && w.size() >= 5 && w.at(0) == p.at(0) && AiText::editDistance(w, p) <= (p.size() >= 9 ? 2 : 1)) continue;
                else match = false;
            }
            if (!match) continue;
            const QString type = QLatin1String(kModernWords[k].type);
            for (int j = 0; j < parts.size(); ++j) { used[i + j] = true; if (consumed) consumed->insert(ws.at(i + j)); }
            if (!found.values().contains(type)) found.insert(i, type);
        }
    }
    return found.values();
}

QString joinAnd(const QStringList &l)
{
    if (l.size() <= 1) return l.join(QString());
    return QStringList(l.mid(0, l.size() - 1)).join(QStringLiteral(", ")) + QObject::tr(" and ") + l.last();
}

// "an app bar", "a rating", "tags"
QString modernPhrase(const QString &type)
{
    if (type == QLatin1String("Tags")) return QObject::tr("tags");
    const WidgetType *wt = WidgetRegistry::instance().type(type);
    const QString n = wt ? (type.startsWith(QLatin1String("Qr")) ? QStringLiteral("QR ") + wt->displayName.mid(3).toLower() : wt->displayName.toLower()) : type;
    return (QStringLiteral("aeiou").contains(n.at(0)) ? QObject::tr("an %1") : QObject::tr("a %1")).arg(n);
}

class Planner {
public:
    Planner(Database *db, const Project &project) : m_voc(db), m_db(db), m_project(project) {}
    QJsonObject plan(const QString &request, const QJsonObject &current, QString *reply, QStringList *understood);

private:
    QJsonObject newForm(const Analysis &a, QString *reply);
    QJsonObject change(const Analysis &a, const QJsonObject &current, QString *reply);
    QString mainTable(const Analysis &a, const QString &fallback) const;
    QStringList columnsOf(const Analysis &a, const QString &table, int from = 0, int to = -1) const;
    QString byColumn(const Analysis &a, const QString &table) const;
    QString valueColumn(const Analysis &a, const QString &table, const QString &exclude) const;
    QString groupColumn(const QString &table) const;
    QString calcExpression(const Analysis &a, const QString &table, QString *label) const;
    QString buttonAction(const Analysis &a, int from) const;
    QJsonObject modernItem(const QString &type, const Analysis &a, const QString &table, const QString &title) const;
    int addModern(const Analysis &a, QJsonArray &items, const QString &table, const QString &title, QStringList *done) const;

    Vocabulary m_voc;
    Database *m_db;
    const Project &m_project;
};

QString Planner::mainTable(const Analysis &a, const QString &fallback) const
{
    QHash<QString, int> score;
    foreach (const Token &t, a.tokens) {
        if (!t.table.isEmpty()) score[t.table] += 3;
        if (!t.columnTable.isEmpty()) score[t.columnTable] += 1;
    }
    QString best = fallback;
    int bestScore = 0;
    foreach (const QString &t, m_voc.tables()) if (score.value(t) > bestScore) { bestScore = score.value(t); best = t; }
    if (best.isEmpty() && !m_voc.tables().isEmpty()) {
        // the biggest table is usually the main data
        qint64 rows = -1;
        foreach (const QString &t, m_voc.tables()) {
            qint64 r = m_db ? m_db->rowCount(t) : 0;
            if (r > rows) { rows = r; best = t; }
        }
    }
    return best;
}

QStringList Planner::columnsOf(const Analysis &a, const QString &table, int from, int to) const
{
    QStringList out;
    if (to < 0) to = a.tokens.size();
    for (int i = from; i < to && i < a.tokens.size(); ++i) {
        const Token &t = a.tokens.at(i);
        QString c = t.column;
        if (!c.isEmpty() && t.columnTable != table) c = AppSpec::closestName(c, m_voc.columns(table));
        if (!c.isEmpty() && m_voc.columns(table).contains(c) && !out.contains(c)) out << c;
    }
    return out;
}

QString Planner::byColumn(const Analysis &a, const QString &table) const
{
    for (int i = 0; i < a.tokens.size(); ++i) {
        if (a.tokens.at(i).keyword != QLatin1String("by") && a.tokens.at(i).keyword != QLatin1String("filter")) continue;
        for (int j = i + 1; j < qMin(a.tokens.size(), i + 4); ++j) {
            QStringList c = columnsOf(a, table, j, j + 1);
            if (!c.isEmpty()) return c.first();
        }
    }
    return QString();
}

QString Planner::valueColumn(const Analysis &a, const QString &table, const QString &exclude) const
{
    foreach (const QString &c, columnsOf(a, table))
        if (c != exclude && isNumeric(m_voc.type(table, c))) return c;
    // the money-like column of the table
    QRegularExpression money(QStringLiteral("amount|total|revenue|sales|price|value|cost|profit|sum|qty|quantity"), QRegularExpression::CaseInsensitiveOption);
    foreach (const QString &c, m_voc.columns(table))
        if (c != exclude && isNumeric(m_voc.type(table, c)) && money.match(c).hasMatch()) return c;
    return QString();
}

QString Planner::groupColumn(const QString &table) const
{
    // a text column with few distinct values (Region, Category, City)
    QString best;
    int bestD = 1000000;
    foreach (const QString &c, m_voc.columns(table)) {
        const QString t = m_voc.type(table, c).toUpper();
        if (isNumeric(t) || t.contains(QLatin1String("DATE"))) continue;
        int d = m_db ? m_db->scalar(QStringLiteral("SELECT COUNT(DISTINCT %1) FROM %2").arg(Database::quoteIdent(c), Database::quoteIdent(table))).toInt() : 0;
        if (d >= 2 && d < bestD) { bestD = d; best = c; }
    }
    return best;
}

QString Planner::calcExpression(const Analysis &a, const QString &table, QString *label) const
{
    for (int i = 1; i + 1 < a.tokens.size(); ++i) {
        const QString k = a.tokens.at(i).keyword;
        QString op = k == QLatin1String("times") ? QStringLiteral("*") : k == QLatin1String("plus") ? QStringLiteral("+")
                   : k == QLatin1String("minus") ? QStringLiteral("-") : k == QLatin1String("divided") ? QStringLiteral("/") : QString();
        if (op.isEmpty()) continue;
        QStringList left = columnsOf(a, table, qMax(0, i - 2), i);
        int r = i + 1;
        if (r < a.tokens.size() && a.tokens.at(r).word == QLatin1String("by")) ++r;
        QStringList right = columnsOf(a, table, r, qMin(a.tokens.size(), r + 2));
        if (left.isEmpty() || right.isEmpty()) continue;
        // a name before "=" or "is": "total = qty * price"
        *label = QObject::tr("Total");
        for (int j = 0; j < i - 1; ++j) {
            if (a.tokens.at(j + 1).keyword == QLatin1String("equals") || a.tokens.at(j + 1).word == QLatin1String("is")) {
                QString w = a.tokens.at(j).column.isEmpty() ? a.tokens.at(j).word : a.tokens.at(j).column;
                if (!w.isEmpty() && w.at(0).isLetter()) *label = pretty(w).left(1).toUpper() + pretty(w).mid(1);
            }
        }
        return QStringLiteral("[%1] %2 [%3]").arg(left.last(), op, right.first());
    }
    return QString();
}

QString Planner::buttonAction(const Analysis &a, int from) const
{
    for (int i = from; i < a.tokens.size(); ++i) {
        const QString k = a.tokens.at(i).keyword;
        if (k == QLatin1String("save") || k == QLatin1String("delete") || k == QLatin1String("clear") || k == QLatin1String("refresh") ||
            k == QLatin1String("export") || k == QLatin1String("import") || k == QLatin1String("report") || k == QLatin1String("quit"))
            return k;
        if (k == QLatin1String("remove")) return QStringLiteral("delete");
        if (k == QLatin1String("add") && a.tokens.at(i).word == QLatin1String("new")) return QStringLiteral("new");
    }
    return QString();
}

QJsonObject Planner::modernItem(const QString &type, const Analysis &a, const QString &table, const QString &title) const
{
    QJsonObject it = item("widget");
    it[QStringLiteral("type")] = type;
    QJsonObject props;
    const QString group = table.isEmpty() ? QString() : (byColumn(a, table).isEmpty() ? groupColumn(table) : byColumn(a, table));
    const QString value = table.isEmpty() ? QString() : valueColumn(a, table, group);
    QString nameCol, dateCol, textCol;
    if (!table.isEmpty()) {
        foreach (const QString &c, m_voc.columns(table)) {
            const QString t = m_voc.type(table, c).toUpper();
            if (dateCol.isEmpty() && t.contains(QLatin1String("DATE"))) dateCol = c;
            if (isNumeric(t) || t.contains(QLatin1String("DATE"))) continue;
            if (nameCol.isEmpty() && norm(c).contains(QLatin1String("name"))) nameCol = c;
            if (textCol.isEmpty() && c != group) textCol = c;
        }
    }
    const QString q = table.isEmpty() ? QString() : Database::quoteIdent(table);
    auto qi = [](const QString &c) { return Database::quoteIdent(c); };
    if (type == QLatin1String("Tags") || type == QLatin1String("TabBar")) {
        if (!group.isEmpty()) {
            props[QStringLiteral("itemsTable")] = table;
            props[QStringLiteral("itemsColumn")] = group;
        }
        if (type == QLatin1String("Tags")) props[QStringLiteral("selectable")] = QStringLiteral("multi");
        if (type == QLatin1String("TabBar")) props[QStringLiteral("tabStyle")] = QStringLiteral("segmented");
    } else if (type == QLatin1String("Badge")) {
        if (!table.isEmpty()) {
            props[QStringLiteral("bindQuery")] = QStringLiteral("SELECT COUNT(*) FROM %1").arg(q);
            props[QStringLiteral("format")] = QStringLiteral("{0} ") + table.toLower();
            props[QStringLiteral("variant")] = QStringLiteral("info");
            it[QStringLiteral("w")] = 140;
            it[QStringLiteral("h")] = 26;
        }
    } else if (type == QLatin1String("ProgressRing")) {
        if (!group.isEmpty()) {
            props[QStringLiteral("title")] = QObject::tr("top %1").arg(pretty(group).toLower());
            props[QStringLiteral("bindQuery")] = value.isEmpty()
                ? QStringLiteral("SELECT ROUND(100.0 * MAX(n) / SUM(n), 1) FROM (SELECT COUNT(*) AS n FROM %1 GROUP BY %2)").arg(q, qi(group))
                : QStringLiteral("SELECT ROUND(100.0 * MAX(n) / SUM(n), 1) FROM (SELECT SUM(%3) AS n FROM %1 GROUP BY %2)").arg(q, qi(group), qi(value));
            props[QStringLiteral("showPercent")] = false;
            props[QStringLiteral("suffix")] = QStringLiteral("%");
            props[QStringLiteral("decimals")] = 1;
        }
    } else if (type == QLatin1String("CardList")) {
        const QString who = nameCol.isEmpty() ? group : nameCol;
        if (!who.isEmpty()) {
            props[QStringLiteral("bindQuery")] = value.isEmpty()
                ? QStringLiteral("SELECT %2, COUNT(*) || ' records', COUNT(*) FROM %1 GROUP BY 1 ORDER BY 3 DESC").arg(q, qi(who))
                : QStringLiteral("SELECT %2, COUNT(*) || ' records', ROUND(SUM(%3)) FROM %1 GROUP BY 1 ORDER BY 3 DESC").arg(q, qi(who), qi(value));
            props[QStringLiteral("leading")] = QStringLiteral("avatar");
            it[QStringLiteral("w")] = 340;
            it[QStringLiteral("h")] = 300;
        }
    } else if (type == QLatin1String("Timeline")) {
        if (!dateCol.isEmpty()) {
            const QString head = nameCol.isEmpty() ? (textCol.isEmpty() ? group : textCol) : nameCol;
            if (!head.isEmpty())
                props[QStringLiteral("bindQuery")] = QStringLiteral("SELECT %2, %3, %4 FROM %1 ORDER BY %3 DESC LIMIT 5")
                    .arg(q, qi(head), qi(dateCol), group.isEmpty() || group == head ? QStringLiteral("''") : qi(group));
            it[QStringLiteral("w")] = 320;
            it[QStringLiteral("h")] = 240;
        }
    } else if (type == QLatin1String("QrCode") || type == QLatin1String("QrScanner")) {
        // the column that tells the records apart: a code, a number, a link
        QString key;
        if (!table.isEmpty()) {
            static const char *const wanted[] = {"qr|barcode|ticket", "sku|code|serial", "number|(^|_)(no|nr|id)$|[a-z]id$", "url|link|website|email", 0};
            for (int k = 0; wanted[k] && key.isEmpty(); ++k)
                foreach (const QString &c, m_voc.columns(table))
                    if (key.isEmpty() && !c.startsWith(QLatin1Char('_')) &&
                        QRegularExpression(QLatin1String(wanted[k]), QRegularExpression::CaseInsensitiveOption).match(c).hasMatch()) key = c;
            if (key.isEmpty()) key = !nameCol.isEmpty() ? nameCol : textCol;
        }
        if (!key.isEmpty()) {
            props[QStringLiteral("bindTable")] = table;
            props[QStringLiteral("bindColumn")] = key;
        }
        if (type == QLatin1String("QrCode") && a.colored) props[QStringLiteral("colorMode")] = QStringLiteral("color");
        it[QStringLiteral("w")] = type == QLatin1String("QrCode") ? 180 : 320;
        it[QStringLiteral("h")] = type == QLatin1String("QrCode") ? 180 : 300;
    } else if (type == QLatin1String("Rating")) {
        if (!table.isEmpty())
            foreach (const QString &c, m_voc.columns(table))
                if (QRegularExpression(QStringLiteral("rating|score|stars"), QRegularExpression::CaseInsensitiveOption).match(c).hasMatch()) {
                    props[QStringLiteral("bindTable")] = table;
                    props[QStringLiteral("bindColumn")] = c;
                    break;
                }
    } else if (type == QLatin1String("AppBar")) {
        props[QStringLiteral("title")] = title;
        props[QStringLiteral("subtitle")] = table.isEmpty() ? QString() : QObject::tr("%1 records").arg(m_db ? m_db->rowCount(table) : 0);
        props[QStringLiteral("barStyle")] = QStringLiteral("gradient");
        it[QStringLiteral("w")] = 760;
        it[QStringLiteral("h")] = 64;
    } else if (type == QLatin1String("Breadcrumb")) {
        props[QStringLiteral("items")] = QJsonArray::fromStringList(QStringList() << m_project.name << title);
    } else if (type == QLatin1String("Alert")) {
        props[QStringLiteral("title")] = a.quoted.isEmpty() ? QObject::tr("Heads up") : a.quoted;
        if (!table.isEmpty()) props[QStringLiteral("text")] = QObject::tr("The data comes from the %1 table.").arg(table);
        props[QStringLiteral("variant")] = QStringLiteral("info");
        props[QStringLiteral("closable")] = true;
        it[QStringLiteral("w")] = 520;
        it[QStringLiteral("h")] = 60;
    } else if (type == QLatin1String("Avatar")) {
        props[QStringLiteral("showName")] = true;
        it[QStringLiteral("w")] = 220;
        it[QStringLiteral("h")] = 48;
    }
    // quoted text names the tags / tabs / steps: "add tabs 'Open, Done'"
    if (!a.quoted.isEmpty() && a.quoted.contains(QLatin1Char(',')) &&
        (type == QLatin1String("Tags") || type == QLatin1String("TabBar") || type == QLatin1String("Steps") || type == QLatin1String("Breadcrumb"))) {
        QStringList parts;
        foreach (const QString &p, a.quoted.split(QLatin1Char(','))) if (!p.trimmed().isEmpty()) parts << p.trimmed();
        props[QStringLiteral("items")] = QJsonArray::fromStringList(parts);
        props.remove(QStringLiteral("itemsTable"));
        props.remove(QStringLiteral("itemsColumn"));
    }
    if (!props.isEmpty()) it[QStringLiteral("props")] = props;
    return it;
}

// Adds the modern widgets the request names; an app bar replaces the heading. Returns how many were added.
int Planner::addModern(const Analysis &a, QJsonArray &items, const QString &table, const QString &title, QStringList *done) const
{
    int n = 0;
    foreach (const QString &type, a.modern) {
        bool have = false;
        foreach (const QJsonValue &v, items) if (v.toObject().value(QStringLiteral("type")).toString() == type) have = true;
        if (have && (type == QLatin1String("AppBar") || type == QLatin1String("Breadcrumb"))) continue;
        QJsonObject it = modernItem(type, a, table, title);
        if (type == QLatin1String("AppBar")) {
            int at = 0;
            for (int i = items.size() - 1; i >= 0; --i)
                if (items.at(i).toObject().value(QStringLiteral("kind")).toString() == QLatin1String("heading")) { items.removeAt(i); at = i; }
            items.insert(qMin(at, items.size()), it);
        } else {
            items << it;
        }
        if (done) *done << modernPhrase(type);
        ++n;
    }
    return n;
}

QJsonObject Planner::newForm(const Analysis &a, QString *reply)
{
    const QString table = mainTable(a, QString());
    QJsonObject spec;
    QJsonArray items;
    if (table.isEmpty()) {
        spec[QStringLiteral("title")] = a.quoted.isEmpty() ? QObject::tr("My form") : a.quoted;
        QJsonObject h = item("heading");
        h[QStringLiteral("text")] = spec.value(QStringLiteral("title")).toString();
        items << h;
        QJsonObject t = item("text");
        t[QStringLiteral("text")] = QObject::tr("Import an Excel file first (File > Import Excel), then ask again: the form will be connected to your data.");
        items << t;
        spec[QStringLiteral("items")] = items;
        *reply = QObject::tr("There is no data in the project yet, so I made an empty form. Import your Excel file and ask me again.");
        return spec;
    }
    spec[QStringLiteral("table")] = table;
    if (!a.modern.isEmpty()) {
        bool other = false;
        foreach (const Token &t, a.tokens)
            if (!t.keyword.isEmpty() && t.keyword != QLatin1String("add") && t.keyword != QLatin1String("also") && t.keyword != QLatin1String("with")
                && t.keyword != QLatin1String("change") && t.keyword != QLatin1String("by") && t.keyword != QLatin1String("filter"))
                other = true;
        if (!other) {
            // only modern widgets asked for: a heading (or app bar) and the widgets, filled from the data
            const QString title = a.quoted.isEmpty() || a.quoted.contains(QLatin1Char(',')) ? table : a.quoted;
            QJsonObject h = item("heading");
            h[QStringLiteral("text")] = title;
            items << h;
            QStringList done;
            addModern(a, items, table, title, &done);
            spec[QStringLiteral("title")] = title;
            spec[QStringLiteral("mode")] = QStringLiteral("view");
            spec[QStringLiteral("items")] = items;
            *reply = QObject::tr("I made a %1 form with %2. Look at the preview; tell me what to change, or press Apply.").arg(table, joinAnd(done));
            return spec;
        }
    }
    const QString one = singularWord(table.toLower()) == table.toLower() ? table : table.left(table.size() - 1);
    QStringList cols = columnsOf(a, table);
    const bool add = a.has(QStringLiteral("add"));
    const bool edit = a.has(QStringLiteral("edit"));
    const bool dashboard = a.has(QStringLiteral("dashboard")) || ((a.has(QStringLiteral("kpi")) || a.has(QStringLiteral("sum")) || a.has(QStringLiteral("avg")))
                                                                   && a.has(QStringLiteral("chart")));
    const bool chart = a.has(QStringLiteral("chart")) || !chartTypeFrom(a).isEmpty();
    const bool kpiWords = a.has(QStringLiteral("kpi")) || a.has(QStringLiteral("sum")) || a.has(QStringLiteral("avg")) || a.has(QStringLiteral("max"))
                          || a.has(QStringLiteral("min")) || (a.has(QStringLiteral("count")) && !chart);
    const bool search = a.has(QStringLiteral("search"));
    const bool listWords = a.has(QStringLiteral("list"));
    QString by = byColumn(a, table);
    QString mode;
    QString title;
    QString what;

    if (dashboard || ((chart || kpiWords) && !add && !edit)) {
        // ---- dashboard: totals, chart, details
        mode = QStringLiteral("view");
        title = a.quoted.isEmpty() ? (dashboard ? QObject::tr("%1 dashboard").arg(table) : chart ? QObject::tr("%1 chart").arg(table) : QObject::tr("%1 totals").arg(table)) : a.quoted;
        QJsonObject h = item("heading");
        h[QStringLiteral("text")] = title;
        items << h;
        QString group = by.isEmpty() ? groupColumn(table) : by;
        QString value = valueColumn(a, table, group);
        QString ag = aggFrom(a, value.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
        if (dashboard || kpiWords) {
            QJsonObject k1 = item("kpi");
            k1[QStringLiteral("title")] = QObject::tr("Number of %1").arg(table);
            k1[QStringLiteral("aggregate")] = QStringLiteral("count");
            items << k1;
            QStringList nums;
            foreach (const QString &c, cols) if (isNumeric(m_voc.type(table, c)) && c != group) nums << c;
            if (nums.isEmpty() && !value.isEmpty()) nums << value;
            foreach (const QString &c, nums.mid(0, 3)) {
                QJsonObject k = item("kpi");
                k[QStringLiteral("valueColumn")] = c;
                k[QStringLiteral("aggregate")] = ag == QLatin1String("count") ? QStringLiteral("sum") : ag;
                items << k;
                if (dashboard && nums.size() == 1 && ag == QLatin1String("sum")) {
                    QJsonObject k2 = item("kpi");
                    k2[QStringLiteral("valueColumn")] = c;
                    k2[QStringLiteral("aggregate")] = QStringLiteral("avg");
                    items << k2;
                }
            }
        }
        if (!by.isEmpty() || a.has(QStringLiteral("filter"))) {
            QJsonObject f = item("filter");
            f[QStringLiteral("column")] = by.isEmpty() ? group : by;
            if (!f.value(QStringLiteral("column")).toString().isEmpty()) items << f;
        }
        if ((chart || dashboard) && !group.isEmpty()) {
            QJsonObject c = item("chart");
            c[QStringLiteral("labelColumn")] = group;
            if (!value.isEmpty() && ag != QLatin1String("count")) { c[QStringLiteral("valueColumn")] = value; c[QStringLiteral("aggregate")] = ag; }
            QString ct = chartTypeFrom(a);
            if (!ct.isEmpty()) c[QStringLiteral("chartType")] = ct;
            items << c;
            if (dashboard) {
                // a second chart over time when there is a date column
                foreach (const QString &dc, m_voc.columns(table)) {
                    if (!m_voc.type(table, dc).toUpper().contains(QLatin1String("DATE"))) continue;
                    QJsonObject c2 = item("chart");
                    c2[QStringLiteral("labelColumn")] = dc;
                    if (!value.isEmpty()) { c2[QStringLiteral("valueColumn")] = value; c2[QStringLiteral("aggregate")] = QStringLiteral("sum"); }
                    c2[QStringLiteral("chartType")] = QStringLiteral("line");
                    items << c2;
                    break;
                }
            }
        }
        if (dashboard || listWords || search) {
            if (search) items << item("search");
            QJsonObject g = item("grid");
            items << g;
        }
        what = QObject::tr("a %1 for %2").arg(dashboard ? QObject::tr("dashboard") : chart ? QObject::tr("chart") : QObject::tr("summary"), table);
    } else if (add) {
        // ---- data entry: empty boxes + Save
        mode = QStringLiteral("add");
        title = a.quoted.isEmpty() ? QObject::tr("New %1").arg(one) : a.quoted;
        QJsonObject h = item("heading");
        h[QStringLiteral("text")] = title;
        items << h;
        if (chart && !by.isEmpty() && cols.size() > 1) cols.removeAll(by);
        if (cols.isEmpty()) cols = m_voc.columns(table).mid(0, 10);
        bool requiredAsked = a.has(QStringLiteral("required"));
        int reqAt = a.index(QStringLiteral("required"));
        QStringList requiredCols = requiredAsked ? columnsOf(a, table, reqAt + 1, reqAt + 4) : QStringList();
        if (requiredAsked && requiredCols.isEmpty()) {
            // "name is required": the column just before the word
            requiredCols = columnsOf(a, table, qMax(0, reqAt - 3), reqAt);
            if (!requiredCols.isEmpty()) requiredCols = QStringList() << requiredCols.last();
        }
        if (requiredAsked && requiredCols.isEmpty() && !cols.isEmpty()) requiredCols << cols.first();
        foreach (const QString &c, cols) {
            QJsonObject f = item("field");
            f[QStringLiteral("column")] = c;
            if (requiredCols.contains(c)) f[QStringLiteral("required")] = true;
            items << f;
        }
        QString calcLabel;
        QString expr = calcExpression(a, table, &calcLabel);
        if (!expr.isEmpty()) {
            QJsonObject c = item("calc");
            c[QStringLiteral("label")] = calcLabel;
            c[QStringLiteral("expression")] = expr;
            items << c;
        }
        QJsonObject save = item("button");
        save[QStringLiteral("text")] = QObject::tr("Save");
        save[QStringLiteral("action")] = QStringLiteral("save");
        items << save;
        QJsonObject clear = item("button");
        clear[QStringLiteral("text")] = QObject::tr("Clear");
        clear[QStringLiteral("action")] = QStringLiteral("clear");
        items << clear;
        if (listWords || search || a.has(QStringLiteral("delete")) || a.has(QStringLiteral("remove"))) {
            QJsonObject t = item("text");
            t[QStringLiteral("text")] = QObject::tr("Saved %1:").arg(table);
            items << t;
            if (search) items << item("search");
            items << item("grid");
        }
        if (a.has(QStringLiteral("delete")) || a.has(QStringLiteral("remove"))) {
            QJsonObject d = item("button");
            d[QStringLiteral("text")] = QObject::tr("Delete selected");
            d[QStringLiteral("action")] = QStringLiteral("delete");
            items << d;
        }
        what = QObject::tr("a form to add new %1").arg(table);
    } else if (edit) {
        // ---- browse and edit records
        mode = QStringLiteral("edit");
        title = a.quoted.isEmpty() ? QObject::tr("%1 records").arg(table) : a.quoted;
        QJsonObject h = item("heading");
        h[QStringLiteral("text")] = title;
        items << h;
        if (search) items << item("search");
        if (!by.isEmpty()) { QJsonObject f = item("filter"); f[QStringLiteral("column")] = by; items << f; }
        if (cols.isEmpty()) cols = m_voc.columns(table).mid(0, 10);
        foreach (const QString &c, cols) { QJsonObject f = item("field"); f[QStringLiteral("column")] = c; items << f; }
        items << item("navigator");
        items << item("grid");
        what = QObject::tr("a form to look through and edit %1").arg(table);
    } else {
        // ---- a list with search
        mode = QStringLiteral("view");
        title = a.quoted.isEmpty() ? QObject::tr("%1 list").arg(table) : a.quoted;
        QJsonObject h = item("heading");
        h[QStringLiteral("text")] = title;
        items << h;
        items << item("search");
        if (!by.isEmpty()) { QJsonObject f = item("filter"); f[QStringLiteral("column")] = by; items << f; }
        QJsonObject g = item("grid");
        QStringList shown = cols;
        if (!by.isEmpty() && !shown.isEmpty() && !shown.contains(by)) shown.prepend(by);
        if (shown.size() >= 2) g[QStringLiteral("columns")] = QJsonArray::fromStringList(shown);
        items << g;
        what = QObject::tr("a list of %1 with a search box").arg(table);
    }
    // a chart asked for on a data-entry or edit form
    if ((add || edit) && chart && !dashboard) {
        QString group = by.isEmpty() ? groupColumn(table) : by;
        if (!group.isEmpty()) {
            QJsonObject c = item("chart");
            c[QStringLiteral("labelColumn")] = group;
            QString value = valueColumn(a, table, group);
            QString ag = aggFrom(a, value.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
            if (!value.isEmpty() && ag != QLatin1String("count")) { c[QStringLiteral("valueColumn")] = value; c[QStringLiteral("aggregate")] = ag; }
            QString ct = chartTypeFrom(a);
            if (!ct.isEmpty()) c[QStringLiteral("chartType")] = ct;
            items << c;
        }
    }
    // extra buttons asked for
    QSet<QString> have;
    foreach (const QJsonValue &v, items) have.insert(v.toObject().value(QStringLiteral("action")).toString());
    struct { const char *kw; const char *action; const char *text; } extras[] = {
        {"export", "export", "Export to Excel"}, {"import", "import", "Import Excel"}, {"report", "report", "Analysis report"},
        {"refresh", "refresh", "Refresh"}, {"quit", "quit", "Close"}, {0, 0, 0}};
    for (int i = 0; extras[i].kw; ++i) {
        if (!a.has(QLatin1String(extras[i].kw)) || have.contains(QLatin1String(extras[i].action))) continue;
        QJsonObject b = item("button");
        b[QStringLiteral("action")] = QLatin1String(extras[i].action);
        b[QStringLiteral("text")] = QObject::tr(extras[i].text);
        items << b;
    }
    if (mode != QLatin1String("add") && (a.has(QStringLiteral("delete"))) && !have.contains(QStringLiteral("delete"))) {
        QJsonObject d = item("button");
        d[QStringLiteral("text")] = QObject::tr("Delete selected");
        d[QStringLiteral("action")] = QStringLiteral("delete");
        items << d;
        mode = QStringLiteral("edit");
    }
    QStringList modernDone;
    if (addModern(a, items, table, title, &modernDone) > 0) what += QObject::tr(" with %1").arg(joinAnd(modernDone));
    spec[QStringLiteral("title")] = title;
    spec[QStringLiteral("mode")] = mode;
    spec[QStringLiteral("items")] = items;
    *reply = QObject::tr("I made %1. Look at the preview; tell me what to change, or press Apply.").arg(what);
    return spec;
}

QJsonObject Planner::change(const Analysis &a, const QJsonObject &current, QString *reply)
{
    QJsonObject spec = current;
    QJsonArray items = spec.value(QStringLiteral("items")).toArray();
    QString table = spec.value(QStringLiteral("table")).toString();
    if (table.isEmpty()) table = mainTable(a, QString());
    QStringList done;

    // what to do: the first verb decides
    QString op;
    int opAt = -1;
    for (int ti = 0; ti < a.tokens.size(); ++ti) {
        const Token &t = a.tokens.at(ti);
        const QString k = t.keyword;
        if (k == QLatin1String("remove") || (k == QLatin1String("delete") && op.isEmpty() && t.word != QLatin1String("delete"))) { op = QStringLiteral("remove"); opAt = ti; break; }
        if (k == QLatin1String("delete") && op.isEmpty()) {
            // "delete the chart" removes; "a delete button" adds
            int i = ti;
            bool button = false;
            for (int j = i + 1; j < qMin(a.tokens.size(), i + 3); ++j) if (a.tokens.at(j).keyword == QLatin1String("button")) button = true;
            op = button ? QStringLiteral("add") : QStringLiteral("remove");
            if (!button) opAt = ti;
            break;
        }
        if (k == QLatin1String("add") || k == QLatin1String("also") || k == QLatin1String("with")) { op = QStringLiteral("add"); break; }
        if (k == QLatin1String("change")) { op = QStringLiteral("change"); break; }
        if (k == QLatin1String("title")) { op = QStringLiteral("title"); break; }
    }
    if (op.isEmpty()) op = QStringLiteral("add");

    auto kindIndex = [&items](const QString &kind) {
        for (int i = items.size() - 1; i >= 0; --i) if (items.at(i).toObject().value(QStringLiteral("kind")).toString() == kind) return i;
        return -1;
    };
    QString ct = chartTypeFrom(a);

    if (op == QLatin1String("title") || (!a.quoted.isEmpty() && (a.has(QStringLiteral("title")) || op == QLatin1String("change")) && ct.isEmpty())) {
        QString t = a.quoted;
        if (t.isEmpty()) {
            // "call it stock list"
            int i = a.index(QStringLiteral("title"));
            QStringList rest;
            for (int j = i + 1; j < a.tokens.size(); ++j) if (a.tokens.at(j).word != QLatin1String("it") && a.tokens.at(j).word != QLatin1String("to")) rest << a.tokens.at(j).word;
            t = rest.join(QLatin1Char(' '));
            if (!t.isEmpty()) t[0] = t.at(0).toUpper();
        }
        if (!t.isEmpty()) {
            spec[QStringLiteral("title")] = t;
            int h = kindIndex(QStringLiteral("heading"));
            if (h >= 0) { QJsonObject o = items.at(h).toObject(); o[QStringLiteral("text")] = t; items[h] = o; }
            done << QObject::tr("renamed the form to \"%1\"").arg(t);
        }
    } else if (op == QLatin1String("remove")) {
        struct { const char *kw; const char *kind; } kinds[] = {
            {"chart", "chart"}, {"search", "search"}, {"filter", "filter"}, {"kpi", "kpi"}, {"sum", "kpi"}, {"gauge", "gauge"}, {"list", "grid"},
            {"navigator", "navigator"}, {"pivot", "pivot"}, {"tree", "tree"}, {"title", "heading"}, {0, 0}};
        bool removed = false;
        foreach (const QString &type, a.modern) {
            for (int i = items.size() - 1; i >= 0; --i)
                if (items.at(i).toObject().value(QStringLiteral("type")).toString() == type) { items.removeAt(i); removed = true; }
            if (removed) done << QObject::tr("removed %1").arg(modernPhrase(type).replace(QRegularExpression(QStringLiteral("^an? ")), QObject::tr("the ")));
        }
        for (int k = 0; kinds[k].kw && !removed; ++k) {
            if (!a.has(QLatin1String(kinds[k].kw))) continue;
            for (int i = items.size() - 1; i >= 0; --i)
                if (items.at(i).toObject().value(QStringLiteral("kind")).toString() == QLatin1String(kinds[k].kind)) { items.removeAt(i); removed = true; }
            if (removed) { done << QObject::tr("removed the %1").arg(QLatin1String(kinds[k].kw)); break; }
        }
        if (!removed && a.has(QStringLiteral("button"))) {
            QString act = buttonAction(a, opAt + 1);
            for (int i = items.size() - 1; i >= 0; --i) {
                QJsonObject o = items.at(i).toObject();
                if (o.value(QStringLiteral("kind")).toString() != QLatin1String("button")) continue;
                if (act.isEmpty() || o.value(QStringLiteral("action")).toString() == act ||
                    norm(o.value(QStringLiteral("text")).toString()).contains(act)) {
                    done << QObject::tr("removed the button \"%1\"").arg(o.value(QStringLiteral("text")).toString());
                    items.removeAt(i);
                    removed = true;
                    if (!act.isEmpty()) break;
                }
            }
        }
        if (!removed) {
            QStringList cols = columnsOf(a, table);
            for (int i = items.size() - 1; i >= 0 && !cols.isEmpty(); --i) {
                QJsonObject o = items.at(i).toObject();
                if (o.value(QStringLiteral("kind")).toString() == QLatin1String("field") && cols.contains(o.value(QStringLiteral("column")).toString())) {
                    done << QObject::tr("removed the box %1").arg(o.value(QStringLiteral("column")).toString());
                    items.removeAt(i);
                    removed = true;
                }
            }
        }
    } else if (op == QLatin1String("change")) {
        // the chart the request names by its column, else the first chart
        int c = -1;
        QStringList mentioned = columnsOf(a, table);
        for (int i = 0; i < items.size() && c < 0; ++i) {
            QJsonObject o = items.at(i).toObject();
            if (o.value(QStringLiteral("kind")).toString() == QLatin1String("chart") &&
                (mentioned.contains(o.value(QStringLiteral("labelColumn")).toString()) || mentioned.contains(o.value(QStringLiteral("valueColumn")).toString())))
                c = i;
        }
        for (int i = 0; i < items.size() && c < 0; ++i)
            if (items.at(i).toObject().value(QStringLiteral("kind")).toString() == QLatin1String("chart")) c = i;
        if (c >= 0 && (!ct.isEmpty() || a.has(QStringLiteral("chart")) || a.has(QStringLiteral("by")))) {
            QJsonObject o = items.at(c).toObject();
            if (!ct.isEmpty()) { o[QStringLiteral("chartType")] = ct; done << QObject::tr("made the chart a %1 chart").arg(ct); }
            QString by = byColumn(a, table);
            if (!by.isEmpty()) { o[QStringLiteral("labelColumn")] = by; o.remove(QStringLiteral("title")); done << QObject::tr("grouped the chart by %1").arg(by); }
            QString ag = aggFrom(a, QString());
            if (!ag.isEmpty()) {
                o[QStringLiteral("aggregate")] = ag;
                QString v = valueColumn(a, table, o.value(QStringLiteral("labelColumn")).toString());
                if (!v.isEmpty()) o[QStringLiteral("valueColumn")] = v;
                o.remove(QStringLiteral("title"));
                done << QObject::tr("made the chart show the %1").arg(ag);
            }
            items[c] = o;
        }
        if (a.has(QStringLiteral("readonly"))) { spec[QStringLiteral("mode")] = QStringLiteral("view"); done << QObject::tr("made the boxes read-only"); }
        if (a.has(QStringLiteral("edit"))) { spec[QStringLiteral("mode")] = QStringLiteral("edit"); done << QObject::tr("made the boxes edit the current record"); }
        if (a.has(QStringLiteral("required"))) {
            QStringList cols = columnsOf(a, table);
            for (int i = 0; i < items.size(); ++i) {
                QJsonObject o = items.at(i).toObject();
                if (o.value(QStringLiteral("kind")).toString() == QLatin1String("field") && cols.contains(o.value(QStringLiteral("column")).toString())) {
                    o[QStringLiteral("required")] = true;
                    items[i] = o;
                    done << QObject::tr("made %1 required").arg(o.value(QStringLiteral("column")).toString());
                }
            }
        }
        int k = kindIndex(QStringLiteral("kpi"));
        QString ag = aggFrom(a, QString());
        if (done.isEmpty() && k >= 0 && !ag.isEmpty()) {
            QJsonObject o = items.at(k).toObject();
            o[QStringLiteral("aggregate")] = ag;
            o.remove(QStringLiteral("title"));
            QString v = valueColumn(a, table, QString());
            if (!v.isEmpty()) o[QStringLiteral("valueColumn")] = v;
            items[k] = o;
            done << QObject::tr("made the card show the %1").arg(ag);
        }
        if (done.isEmpty()) op = QStringLiteral("add");   // "make a pie chart too"
    }
    if (op == QLatin1String("add")) {
        QStringList modernDone;
        const bool modernAdded = addModern(a, items, table, spec.value(QStringLiteral("title")).toString(), &modernDone) > 0;
        if (modernAdded) done << QObject::tr("added %1").arg(joinAnd(modernDone));
        bool added = false;
        QString act = buttonAction(a, 0);
        if (modernAdded && !a.has(QStringLiteral("button"))) act.clear();
        if (a.has(QStringLiteral("button")) || (!act.isEmpty() && !a.has(QStringLiteral("chart")))) {
            if (act.isEmpty()) act = QStringLiteral("message");
            if (act == QLatin1String("delete") && kindIndex(QStringLiteral("grid")) < 0 && spec.value(QStringLiteral("mode")).toString() == QLatin1String("add"))
                items << item("grid");
            QJsonObject b = item("button");
            b[QStringLiteral("action")] = act;
            if (!a.quoted.isEmpty()) b[QStringLiteral("text")] = a.quoted;
            if (act == QLatin1String("message")) b[QStringLiteral("arg")] = a.quoted.isEmpty() ? QObject::tr("Hello!") : a.quoted;
            items << b;
            done << QObject::tr("added a %1 button").arg(act);
            added = true;
        }
        if (!added && (a.has(QStringLiteral("chart")) || !ct.isEmpty())) {
            QString by = byColumn(a, table);
            if (by.isEmpty()) {
                QStringList cols = columnsOf(a, table);
                foreach (const QString &c, cols) if (!isNumeric(m_voc.type(table, c))) { by = c; break; }
            }
            if (by.isEmpty()) by = groupColumn(table);
            QJsonObject c = item("chart");
            c[QStringLiteral("table")] = table;
            c[QStringLiteral("labelColumn")] = by;
            QString v = valueColumn(a, table, by);
            QString ag = aggFrom(a, v.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
            if (!v.isEmpty() && ag != QLatin1String("count")) { c[QStringLiteral("valueColumn")] = v; c[QStringLiteral("aggregate")] = ag; }
            if (!ct.isEmpty()) c[QStringLiteral("chartType")] = ct;
            items << c;
            done << QObject::tr("added a chart by %1").arg(by);
            added = true;
        }
        if (!added && (a.has(QStringLiteral("sum")) || a.has(QStringLiteral("avg")) || a.has(QStringLiteral("kpi")) || a.has(QStringLiteral("count"))
                       || a.has(QStringLiteral("max")) || a.has(QStringLiteral("min")) || a.has(QStringLiteral("gauge")))) {
            QString v = valueColumn(a, table, QString());
            QJsonObject k = item(a.has(QStringLiteral("gauge")) ? "gauge" : "kpi");
            k[QStringLiteral("table")] = table;
            QString ag = aggFrom(a, v.isEmpty() ? QStringLiteral("count") : QStringLiteral("sum"));
            if (!v.isEmpty() && ag != QLatin1String("count")) k[QStringLiteral("valueColumn")] = v;
            k[QStringLiteral("aggregate")] = ag;
            if (!a.quoted.isEmpty()) k[QStringLiteral("title")] = a.quoted;
            // cards go near the top
            int at = 0;
            for (int i = 0; i < items.size(); ++i) {
                QString kind = items.at(i).toObject().value(QStringLiteral("kind")).toString();
                if (kind == QLatin1String("heading") || kind == QLatin1String("text") || kind == QLatin1String("kpi") || kind == QLatin1String("gauge")) at = i + 1;
                else break;
            }
            items.insert(at, k);
            done << QObject::tr("added a %1 card").arg(ag == QLatin1String("count") ? QObject::tr("count") : ag + QLatin1Char(' ') + v);
            added = true;
        }
        if (!added && a.has(QStringLiteral("search"))) {
            int g = kindIndex(QStringLiteral("grid"));
            if (g < 0) { items << item("search") << item("grid"); }
            else items.insert(g, item("search"));
            done << QObject::tr("added a search box");
            added = true;
        }
        if (modernAdded) added = true;   // "tags by region": the column fills the widget, it is not a filter or a box
        if (!added && (a.has(QStringLiteral("filter")) || a.has(QStringLiteral("by")))) {
            QString by = byColumn(a, table);
            if (by.isEmpty()) { QStringList c = columnsOf(a, table); if (!c.isEmpty()) by = c.first(); }
            if (!by.isEmpty()) {
                QJsonObject f = item("filter");
                f[QStringLiteral("column")] = by;
                int g = kindIndex(QStringLiteral("grid"));
                int at = items.size();
                for (int i = 0; i < items.size(); ++i) {
                    QString kind = items.at(i).toObject().value(QStringLiteral("kind")).toString();
                    if (kind == QLatin1String("chart") || kind == QLatin1String("grid") || kind == QLatin1String("search")) { at = i; break; }
                }
                if (g < 0) items << item("grid");
                items.insert(at, f);
                done << QObject::tr("added a %1 filter").arg(by);
                added = true;
            }
        }
        if (!added && a.has(QStringLiteral("navigator"))) { items << item("navigator"); done << QObject::tr("added record buttons"); added = true; }
        if (!added && a.has(QStringLiteral("list"))) { items << item("grid"); done << QObject::tr("added a table of %1").arg(table); added = true; }
        if (!added) {
            QString calcLabel;
            QString expr = calcExpression(a, table, &calcLabel);
            if (!expr.isEmpty()) {
                QJsonObject c = item("calc");
                c[QStringLiteral("label")] = calcLabel;
                c[QStringLiteral("expression")] = expr;
                int at = items.size();
                for (int i = 0; i < items.size(); ++i) if (items.at(i).toObject().value(QStringLiteral("kind")).toString() == QLatin1String("field")) at = i + 1;
                items.insert(at, c);
                done << QObject::tr("added %1 = %2").arg(calcLabel, expr);
                added = true;
            }
        }
        if (!added) {
            QStringList cols = columnsOf(a, table);
            QStringList have;
            foreach (const QJsonValue &v, items) if (v.toObject().value(QStringLiteral("kind")).toString() == QLatin1String("field")) have << v.toObject().value(QStringLiteral("column")).toString();
            int at = items.size();
            for (int i = 0; i < items.size(); ++i) {
                QString kind = items.at(i).toObject().value(QStringLiteral("kind")).toString();
                if (kind == QLatin1String("field") || kind == QLatin1String("heading") || kind == QLatin1String("text")) at = i + 1;
            }
            foreach (const QString &c, cols) {
                if (have.contains(c)) continue;
                QJsonObject f = item("field");
                f[QStringLiteral("column")] = c;
                if (a.has(QStringLiteral("required"))) f[QStringLiteral("required")] = true;
                items.insert(at++, f);
                done << QObject::tr("added a box for %1").arg(c);
                added = true;
            }
        }
    }
    spec[QStringLiteral("items")] = items;
    if (done.isEmpty()) {
        *reply = QObject::tr("Sorry, I did not understand what to change. Try for example: \"add a pie chart by region\", "
                             "\"remove the search box\", \"add a delete button\", \"make city required\" or \"call it 'Customer list'\".");
        return QJsonObject();
    }
    *reply = QObject::tr("Done: I %1.").arg(done.join(QObject::tr(", and ")));
    return spec;
}

QJsonObject Planner::plan(const QString &request, const QJsonObject &current, QString *reply, QStringList *understood)
{
    QString prefer = current.value(QStringLiteral("table")).toString();
    Analysis a = m_voc.analyse(request, prefer);
    QSet<QString> consumed;
    a.modern = modernWidgetsIn(request, &consumed);
    a.colored = QRegularExpression(QStringLiteral("colou?r"), QRegularExpression::CaseInsensitiveOption).match(request).hasMatch();
    for (int i = 0; i < a.tokens.size(); ++i)
        if (consumed.contains(a.tokens.at(i).word)) a.tokens[i].keyword.clear();   // "card list" is not a KPI card and a list
    if (understood) {
        *understood = a.understood;
        foreach (const QString &t, a.modern) {
            const WidgetType *wt = WidgetRegistry::instance().type(t);
            *understood << QStringLiteral("widget → %1").arg(wt ? wt->displayName : t);
        }
    }
    // "start again / new form" ignores the current form
    bool fresh = current.isEmpty();
    if (!fresh) {
        QString l = request.toLower();
        if (l.contains(QLatin1String("start over")) || l.contains(QLatin1String("start again")) || l.contains(QLatin1String("from scratch")))
            fresh = true;
    }
    return fresh ? newForm(a, reply) : change(a, current, reply);
}

} // namespace

QJsonObject AppPlanner::plan(const QString &request, const QJsonObject &current, Database *db, const Project &project,
                             QString *reply, QStringList *understood)
{
    Planner p(db, project);
    QString r;
    QJsonObject spec = p.plan(request, current, &r, understood);
    // "add an AI assistant": the offline AI data assistant widget for the app's users
    static const QRegularExpression aiRe(QStringLiteral("\\b(ai|a\\.i\\.|assistant|assistent|asistant|asisstant|chatbot|copilot)\\b"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression removeRe(QStringLiteral("\\b(remove|delete|drop|without|no)\\b"), QRegularExpression::CaseInsensitiveOption);
    QString unquoted = request;   // "call it 'Sales AI'" names the form, it does not ask for the assistant
    unquoted.remove(QRegularExpression(QStringLiteral("'[^']*'|\"[^\"]*\"")));
    if (aiRe.match(unquoted).hasMatch()) {
        QJsonObject base = spec.isEmpty() ? current : spec;
        QJsonArray items = base.value(QStringLiteral("items")).toArray();
        int at = -1;
        for (int i = 0; i < items.size(); ++i) {
            const QJsonObject o = items.at(i).toObject();
            if (o.value(QStringLiteral("kind")).toString() == QLatin1String("assistant")
                || o.value(QStringLiteral("type")).toString() == QLatin1String("AiAssistant"))
                at = i;
        }
        // only the assistant asked for on a new form: a heading and the assistant, nothing else
        static const QRegularExpression otherParts(QStringLiteral("\\b(form|forms|field|fields|box|boxes|grid|list|table|chart|graph|kpi|card|cards|"
                                                                  "total|totals|dashboard|search|filter|button|buttons|navigator|records?|edit|enter|input)\\b"),
                                                   QRegularExpression::CaseInsensitiveOption);
        if (current.isEmpty() && !otherParts.match(unquoted).hasMatch()) {
            QJsonArray only;
            QJsonObject h;
            h[QStringLiteral("kind")] = QStringLiteral("heading");
            h[QStringLiteral("text")] = QObject::tr("AI assistant");
            only << h;
            items = only;
            at = -1;
            base[QStringLiteral("title")] = QObject::tr("AI assistant");
            base[QStringLiteral("mode")] = QStringLiteral("view");
            spec = QJsonObject();
        }
        const bool remove = removeRe.match(request).hasMatch();
        if (remove && at >= 0) {
            items.removeAt(at);
            base[QStringLiteral("items")] = items;
            spec = base;
            r = QObject::tr("I removed the AI assistant.");
        } else if (!remove && at < 0) {
            QJsonObject it;
            it[QStringLiteral("kind")] = QStringLiteral("assistant");
            items << it;
            base[QStringLiteral("items")] = items;
            if (base.value(QStringLiteral("title")).toString().isEmpty()) base[QStringLiteral("title")] = QObject::tr("AI assistant");
            const bool plannerBuilt = !spec.isEmpty() && spec != current;
            spec = base;
            r = (plannerBuilt && !r.isEmpty() ? r + QLatin1Char(' ') : QString())
                + QObject::tr("I added the AI assistant: the app's users can pick an analysis (report, red flags, recommendations) of the app's data "
                              "or ask about it; it works offline and only on this app's data.");
        }
    }
    if (reply) *reply = r;
    return spec;
}

QString AppPlanner::offTopicReason(const QString &request, const QHash<QString, AiText::Correction> &vocabulary)
{
    static QSet<QString> structure, design;
    if (structure.isEmpty()) {
        const char *s[] = {"form", "forms", "app", "application", "window", "page", "screen", "dashboard", "button", "buttons", "list", "lists",
                           "grid", "table", "tables", "chart", "charts", "graph", "graphs", "field", "fields", "box", "boxes", "input", "inputs",
                           "filter", "filters", "search", "report", "layout", "label", "labels", "title", "column", "columns", "tab", "tabs", "menu",
                           "kpi", "kpis", "card", "cards", "navigator", "pivot", "tree", "gauge", "calendar", "slider", "dropdown", "combo",
                           "checkbox", "heading", "image", "picture", "widget", "widgets", "assistant", "ai", "chatbot", "record", "records",
                           "total", "totals", "pie", "bar", "line", "panel", "section", "toolbar",
                           "tag", "tags", "chip", "chips", "badge", "badges", "avatar", "avatars", "rating", "ratings", "stars", "stepper",
                           "steps", "wizard", "accordion", "faq", "alert", "banner", "timeline", "breadcrumb", "breadcrumbs", "appbar",
                           "navbar", "header", "ring", "spinner", "icon", "icons", "leaderboard", "picker", 0};
        for (int i = 0; s[i]; ++i) structure.insert(QLatin1String(s[i]));
        const char *d[] = {"add", "remove", "delete", "change", "make", "show", "hide", "move", "rename", "call", "required", "require", "save",
                           "edit", "view", "create", "build", "design", "need", "want", "use", "set", "include", "put", "undo", "new", "bigger",
                           "smaller", "wider", "taller", "larger", "color", "colour", "font", "size", "style", "dark", "light", "top", "bottom",
                           "left", "right", "above", "below", "under", "next", "sum", "average", "count", "group", "sort", "order", "enter",
                           "type", "pick", "choose", "select", "display", "keep", "drop", "replace", "swap", "again", "start", "over", "only",
                           "mandatory", "optional", "click", "open", "close", "export", "import", "print", "clear", "refresh", 0};
        for (int i = 0; d[i]; ++i) design.insert(QLatin1String(d[i]));
    }
    const QStringList ws = AiText::words(request);
    if (ws.isEmpty()) return QObject::tr("Tell me what the form should do.");
    bool hasStructure = false, hasDesign = false, hasData = false;
    foreach (const QString &w, ws) {
        if (structure.contains(w) || (w.endsWith(QLatin1Char('s')) && structure.contains(w.left(w.size() - 1)))) hasStructure = true;
        if (design.contains(w)) hasDesign = true;
        if (vocabulary.contains(w) && vocabulary.value(w).kind != QLatin1String("word")) hasData = true;
        if (w.size() >= 4 && !hasStructure) {   // "buton", "chrat"
            foreach (const QString &s, structure)
                if (s.size() >= 4 && s.at(0) == w.at(0) && AiText::editDistance(w, s) <= 1) { hasStructure = true; break; }
        }
    }
    if (!hasData)
        foreach (const AiText::Correction &c, AiText::corrections(request, vocabulary))
            if (c.kind != QLatin1String("word")) hasData = true;
    const QString subject = AiText::offLimitsSubject(request, vocabulary);
    // "a label with today's weather": the app has no such data and the assistant has no internet, so it is refused too
    if (!subject.isEmpty())
        return QObject::tr("I only design the forms of this app for its own data, so I can't help with \"%1\" or other general topics.").arg(subject);
    if (!hasStructure && !hasDesign && !hasData)
        return QObject::tr("I only design the forms of this app (boxes, lists, charts, totals, buttons, the AI assistant) for its data.");
    return QString();
}

QStringList AppPlanner::examples(Database *db)
{
    QStringList out;
    Vocabulary v(db);
    QStringList tables = v.tables();
    if (tables.isEmpty()) {
        out << QObject::tr("A form to add new customers with name, city and phone")
            << QObject::tr("A dashboard with totals and a chart");
        return out;
    }
    // the biggest table first
    QString big = tables.first();
    qint64 rows = -1;
    foreach (const QString &t, tables) { qint64 r = db->rowCount(t); if (r > rows) { rows = r; big = t; } }
    QStringList cols = v.columns(big);
    QString group, value;
    foreach (const QString &c, cols) {
        QString t = v.type(big, c);
        if (value.isEmpty() && isNumeric(t) && QRegularExpression(QStringLiteral("amount|total|revenue|sales|price|value|cost"), QRegularExpression::CaseInsensitiveOption).match(c).hasMatch()) value = c;
        if (group.isEmpty() && !isNumeric(t) && !t.toUpper().contains(QLatin1String("DATE"))) {
            int d = db->scalar(QStringLiteral("SELECT COUNT(DISTINCT %1) FROM %2").arg(Database::quoteIdent(c), Database::quoteIdent(big))).toInt();
            if (d >= 2 && d <= 20) group = c;
        }
    }
    QString one = singularWord(big.toLower());
    QStringList first3 = cols.mid(0, 3);
    for (int i = 0; i < first3.size(); ++i) first3[i] = pretty(first3.at(i)).toLower();
    out << QObject::tr("A form to add a new %1 with %2").arg(one, first3.join(QStringLiteral(", ")));
    out << QObject::tr("Dashboard of %1 with totals and a chart by %2").arg(big.toLower(), group.isEmpty() ? QStringLiteral("month") : pretty(group).toLower());
    out << QObject::tr("List of %1 with a search box%2").arg(big.toLower(), group.isEmpty() ? QString() : QObject::tr(" and a filter by %1").arg(pretty(group).toLower()));
    foreach (const QString &t, tables) {
        if (t == big) continue;
        out << QObject::tr("Edit %1 records one by one").arg(t.toLower());
        break;
    }
    return out;
}

// ================================================================ AppDesigner

AppDesigner::AppDesigner(Database *db, QObject *parent) : QObject(parent), m_db(db)
{
}

void AppDesigner::start(const QJsonObject &spec, const QString &formName)
{
    m_spec = spec;
    m_formName = formName;
    m_specHistory.clear();
    m_history.clear();
}

bool AppDesigner::undoLast()
{
    if (m_specHistory.isEmpty()) return false;
    m_spec = m_specHistory.takeLast();
    if (!m_history.isEmpty()) m_history.removeLast();
    return true;
}

const AiCatalog &AppDesigner::catalog()
{
    if (!m_catalogValid && m_db) {
        m_catalog = AiCatalog::build(*m_db);
        m_catalogValid = true;
    }
    return m_catalog;
}

QJsonArray AppDesigner::modelMessages(const QString &text, const QJsonObject &draft)
{
    if (specializedPrompts()) {
        // the designer model learned the spec format and its rules: it only needs the data and the request
        QString system = QStringLiteral("SGAB designer: form spec.\n\nTHE DATA:\n");
        system += m_db ? catalog().text : QString();
        if (m_project) {
            QStringList forms;
            foreach (const FormModel &f, m_project->forms) if (f.name != m_formName) forms << f.name;
            if (!forms.isEmpty()) system += QStringLiteral("\nOther forms of the app: %1").arg(forms.join(QStringLiteral(", ")));
        }
        QString user = m_spec.isEmpty() ? QStringLiteral("Design a new form: %1").arg(text)
                                        : QStringLiteral("The form now:\n%1\n\nChange it: %2").arg(AppSpec::canonical(m_spec), text);
        if (m_db) {
            QStringList f;
            foreach (const AiText::Correction &c, designFixes(text, catalog().vocabulary)) f << QStringLiteral("\"%1\" means %2").arg(c.from, c.to);
            if (!f.isEmpty()) user += QStringLiteral("\n(Spelling: %1.)").arg(f.join(QStringLiteral(", ")));
        }
        QJsonObject sys, u;
        sys[QStringLiteral("role")] = QStringLiteral("system");
        sys[QStringLiteral("content")] = system;
        u[QStringLiteral("role")] = QStringLiteral("user");
        u[QStringLiteral("content")] = user;
        return QJsonArray() << sys << u;
    }
    QString system = AppSpec::guide();
    system += QStringLiteral("\n\nThe data (tables, columns, types, example values):\n");
    system += m_db ? catalog().text : QString();
    if (m_project) {
        QStringList forms;
        foreach (const FormModel &f, m_project->forms) if (f.name != m_formName) forms << f.name;
        if (!forms.isEmpty()) system += QStringLiteral("\nOther forms of the app (for showForm buttons): %1\n").arg(forms.join(QStringLiteral(", ")));
    }
    QJsonArray messages;
    QJsonObject sys;
    sys[QStringLiteral("role")] = QStringLiteral("system");
    sys[QStringLiteral("content")] = system;
    messages << sys;
    // a little of the conversation, so "make it bigger" has a meaning
    int from = qMax(0, m_history.size() - 3);
    for (int i = from; i < m_history.size(); ++i) {
        QJsonObject u;
        u[QStringLiteral("role")] = QStringLiteral("user");
        u[QStringLiteral("content")] = m_history.at(i).request;
        messages << u;
        QJsonObject as;
        as[QStringLiteral("role")] = QStringLiteral("assistant");
        as[QStringLiteral("content")] = m_history.at(i).reply;
        messages << as;
    }
    QString user;
    if (!m_spec.isEmpty()) {
        QJsonObject shown = m_spec;
        shown.remove(QStringLiteral("message"));
        user += QStringLiteral("The form now (JSON):\n%1\n\nChange it: ").arg(QString::fromUtf8(QJsonDocument(shown).toJson(QJsonDocument::Compact)));
    } else {
        user += QStringLiteral("Design a new form: ");
    }
    user += text;
    if (!draft.isEmpty()) {
        QJsonObject d = draft;
        d.remove(QStringLiteral("message"));
        user += QStringLiteral("\n\nA first draft made by simple rules (it may be wrong or incomplete; keep what fits the request, fix the rest):\n%1")
                    .arg(QString::fromUtf8(QJsonDocument(d).toJson(QJsonDocument::Compact)));
    }
    if (m_db) {
        QList<AiText::Correction> fixes = designFixes(text, catalog().vocabulary);
        QStringList f;
        foreach (const AiText::Correction &c, fixes) f << QStringLiteral("\"%1\" means %2").arg(c.from, c.to);
        if (!f.isEmpty()) user += QStringLiteral("\n(Spelling: %1.)").arg(f.join(QStringLiteral(", ")));
    }
    QJsonObject u;
    u[QStringLiteral("role")] = QStringLiteral("user");
    u[QStringLiteral("content")] = user;
    messages << u;
    return messages;
}

QStringList AppDesigner::complete(QJsonObject &spec, const QJsonObject &draft, const QJsonObject &previous)
{
    QStringList added;
    if (draft.isEmpty()) return added;
    // changes the rules made to the previous form ("make the chart a pie") that the model forgot
    if (!previous.isEmpty()) {
        QJsonArray mi = spec.value(QStringLiteral("items")).toArray();
        const QJsonArray pi = previous.value(QStringLiteral("items")).toArray();
        const QJsonArray di = draft.value(QStringLiteral("items")).toArray();
        static const char *keys[] = {"chartType", "aggregate", "labelColumn", "valueColumn", "required", 0};
        QHash<QString, int> seenP, seenD, seenM;
        QHash<QString, QJsonObject> prevByKey, draftByKey;
        foreach (const QJsonValue &v, pi) { QString k = v.toObject().value(QStringLiteral("kind")).toString(); prevByKey[k + QString::number(seenP[k]++)] = v.toObject(); }
        foreach (const QJsonValue &v, di) { QString k = v.toObject().value(QStringLiteral("kind")).toString(); draftByKey[k + QString::number(seenD[k]++)] = v.toObject(); }
        for (int i = 0; i < mi.size(); ++i) {
            QJsonObject m = mi.at(i).toObject();
            const QString k = m.value(QStringLiteral("kind")).toString();
            const QString key = k + QString::number(seenM[k]++);
            if (!prevByKey.contains(key) || !draftByKey.contains(key)) continue;
            const QJsonObject p = prevByKey.value(key), d = draftByKey.value(key);
            bool changed = false;
            for (int j = 0; keys[j]; ++j) {
                const QString pk = QLatin1String(keys[j]);
                if (d.value(pk) == p.value(pk) || d.value(pk).isUndefined()) continue;      // the rules did not change it
                if (m.value(pk) != p.value(pk) && !m.value(pk).isUndefined()) continue;     // the model changed it its own way
                m[pk] = d.value(pk);
                changed = true;
            }
            if (changed) {
                if (k == QLatin1String("chart")) m.remove(QStringLiteral("title"));
                mi[i] = m;
                added << tr("the change to the %1").arg(k);
            }
        }
        spec[QStringLiteral("items")] = mi;
    }
    QJsonArray items = spec.value(QStringLiteral("items")).toArray();
    auto keyOf = [](const QJsonObject &o) {
        QString k = o.value(QStringLiteral("kind")).toString().toLower();
        if (k == QLatin1String("fields")) k = QStringLiteral("field");
        if (k == QLatin1String("assistant") || k == QLatin1String("ai") || k == QLatin1String("aiassistant") || k == QLatin1String("chatbot")
            || o.value(QStringLiteral("type")).toString().compare(QLatin1String("AiAssistant"), Qt::CaseInsensitive) == 0)
            return QStringLiteral("assistant");
        if (k == QLatin1String("button")) {
            QString a = o.value(QStringLiteral("action")).toString().toLower();
            if (a.isEmpty() || a == QLatin1String("custom") || a == QLatin1String("message")) {
                // the action said by the button's text ("Save", "Delete selected")
                const QString t = norm(o.value(QStringLiteral("text")).toString());
                static const char *const acts[] = {"save", "delete", "export", "import", "report", 0};
                for (int ai = 0; acts[ai]; ++ai)
                    if (t.startsWith(QLatin1String(acts[ai]))) a = QLatin1String(acts[ai]);
                if (t.startsWith(QLatin1String("remove"))) a = QStringLiteral("delete");
                if (t.startsWith(QLatin1String("add")) || t.startsWith(QLatin1String("submit"))) a = QStringLiteral("save");
            }
            if (a == QLatin1String("save") || a == QLatin1String("delete") || a == QLatin1String("export") || a == QLatin1String("import") || a == QLatin1String("report"))
                return k + QLatin1Char(':') + a;
            return QString();
        }
        return k;
    };
    QSet<QString> have;
    foreach (const QJsonValue &v, items) have.insert(keyOf(v.toObject()));
    static const char *wanted[] = {"field", "chart", "search", "filter", "kpi", "grid", "calc", "navigator",
                                   "button:save", "button:delete", "button:export", "button:import", "button:report", "assistant", 0};
    QSet<QString> want;
    for (int i = 0; wanted[i]; ++i) want.insert(QLatin1String(wanted[i]));
    QSet<QString> missing;
    foreach (const QJsonValue &v, draft.value(QStringLiteral("items")).toArray()) {
        const QString k = keyOf(v.toObject());
        if (want.contains(k) && !have.contains(k)) missing.insert(k);
    }
    if (missing.isEmpty()) return added;
    foreach (const QJsonValue &v, draft.value(QStringLiteral("items")).toArray()) {
        QJsonObject o = v.toObject();
        const QString k = keyOf(o);
        if (!missing.contains(k)) continue;
        // boxes and cards go after the title, the rest at the end
        int at = items.size();
        if (k == QLatin1String("field") || k == QLatin1String("kpi") || k == QLatin1String("calc")) {
            at = 0;
            for (int i = 0; i < items.size(); ++i) {
                const QString ik = keyOf(items.at(i).toObject());
                if (ik == QLatin1String("heading") || ik == QLatin1String("text") || ik == k) at = i + 1;
            }
        }
        if (k == QLatin1String("button:save")) {
            at = items.size();
            for (int i = 0; i < items.size(); ++i) if (keyOf(items.at(i).toObject()) == QLatin1String("field")) at = i + 1;
        }
        items.insert(at, o);
        QString what = k == QLatin1String("field") ? tr("boxes for the columns") : k == QLatin1String("kpi") ? tr("a total card")
                     : k == QLatin1String("grid") ? tr("a list of the records") : k == QLatin1String("calc") ? tr("the calculation")
                     : k == QLatin1String("navigator") ? tr("record buttons") : k == QLatin1String("assistant") ? tr("the AI assistant") : k.startsWith(QLatin1String("button:")) ? tr("a %1 button").arg(k.mid(7))
                     : tr("a %1").arg(k);
        if (!added.contains(what)) added << what;
    }
    // a form with boxes is about the planner's table and mode when the model did not say
    if (missing.contains(QStringLiteral("field"))) {
        if (spec.value(QStringLiteral("mode")).toString().isEmpty() || spec.value(QStringLiteral("mode")).toString() == QLatin1String("view"))
            spec[QStringLiteral("mode")] = draft.value(QStringLiteral("mode"));
        if (spec.value(QStringLiteral("table")).toString().isEmpty()) spec[QStringLiteral("table")] = draft.value(QStringLiteral("table"));
    }
    spec[QStringLiteral("items")] = items;
    return added;
}

DesignResult AppDesigner::viaModel(const QString &text, QString *error)
{
    DesignResult r;
    r.request = text;
    r.engine = QStringLiteral("ai");
    AiEngine *engine = m_engine ? m_engine : AiEngine::shared();
    const AiSetup setup = runSetup();
    if (!engine->isRunning() || engine->modelPath() != setup.model.path) {
        connect(engine, &AiEngine::status, this, &AppDesigner::progress, Qt::UniqueConnection);
        if (!engine->ensureStarted(setup, error)) return r;
    }
    const bool special = specializedPrompts();
    const Project &project = m_project ? *m_project : m_emptyProject;
    // the built-in planner's answer grounds the small model and fills in what it forgets
    QJsonObject draft = AppPlanner::plan(text, m_spec, m_db, project, 0, 0);
    QJsonArray messages = modelMessages(text, draft);
    QString lastProblem;
    for (int attempt = 0; attempt < 3; ++attempt) {
        emit progress(attempt == 0 ? tr("The AI is designing the form...") : tr("The AI is fixing its answer (try %1)...").arg(attempt + 1));
        QString err;
        QString answer = special ? engine->chat(messages, AppSpec::designerSchema(), 2000, &err)
                                : engine->chat(messages, AppSpec::jsonSchema(), 2000, &err);
        if (answer.isEmpty()) { *error = err; return r; }
        QString perr;
        QJsonObject spec = AppSpec::parse(answer, &perr);
        QStringList added;
        if (!spec.isEmpty()) added = complete(spec, draft, m_spec);
        QStringList problems;
        if (spec.isEmpty()) problems << perr;
        AppSpec::Compiled c;
        if (!spec.isEmpty()) {
            c = AppSpec::compile(spec, m_db, project, m_formName);
            if (!c.ok) problems << c.errors;
            // names the model invented that do not exist: ask once more, it usually gets them right
            int bad = 0;
            foreach (const QString &f, c.fixes) if (f.contains(tr("left out"))) ++bad;
            if (c.ok && bad > 0 && attempt == 0) problems << c.fixes;
        }
        if (problems.isEmpty() || (c.ok && attempt > 0)) {
            r.ok = true;
            r.compiled = c;
            r.reply = spec.value(QStringLiteral("message")).toString().trimmed();
            if (r.reply.isEmpty()) r.reply = tr("Here is the form. Tell me what to change, or press Apply.");
            if (!added.isEmpty()) r.note = tr("I also made what you asked for that the AI model missed: %1.").arg(added.join(QStringLiteral(", ")));
            return r;
        }
        lastProblem = problems.join(QLatin1Char(' '));
        QJsonObject as;
        as[QStringLiteral("role")] = QStringLiteral("assistant");
        as[QStringLiteral("content")] = answer;
        messages << as;
        QJsonObject u;
        u[QStringLiteral("role")] = QStringLiteral("user");
        u[QStringLiteral("content")] = QStringLiteral("That answer had problems: %1\nAnswer again with the whole corrected JSON. Use only the real table and column names.").arg(lastProblem);
        messages << u;
    }
    *error = tr("The AI could not make a working form (%1).").arg(lastProblem);
    return r;
}

// "a login page with face recognition and fingerprint": the buttons are settings of the Login Panel,
// set here from the words of the request (misspelled too), whoever designed the form. Later changes
// ("make it green") keep them.
static void applySignInKeys(const QString &text, const DesignResult *before, AppSpec::Compiled *c)
{
    if (!Auth::keysSupported()) return;
    static const QRegularExpression face(QStringLiteral("\\b(face|facial|fase)\\b|\\bface ?(id|recog)|\\bbiometr"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression finger(QStringLiteral("\\bfing\\w*|\\bthumb ?print|\\btouch ?id|\\bbiometr|\\bwindows hello"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression off(QStringLiteral("\\b(no|without|remove|delete|not)\\b"), QRegularExpression::CaseInsensitiveOption);
    const bool saysFace = face.match(text).hasMatch(), saysFinger = finger.match(text).hasMatch(), on = !off.match(text).hasMatch();
    bool wantFace = saysFace && on, wantFinger = saysFinger && on;
    if (before) foreach (const WidgetItem &w, before->compiled.form.widgets) if (w.type == QLatin1String("LoginPanel")) {
        if (!saysFace) wantFace = w.prop(QStringLiteral("faceSignIn"), false).toBool();
        if (!saysFinger) wantFinger = w.prop(QStringLiteral("fingerprintSignIn"), false).toBool();
    }
    for (int i = 0; i < c->form.widgets.size(); ++i) {
        WidgetItem &w = c->form.widgets[i];
        if (w.type != QLatin1String("LoginPanel")) continue;
        w.props[QStringLiteral("faceSignIn")] = wantFace;
        w.props[QStringLiteral("fingerprintSignIn")] = wantFinger;
        if (!wantFace && !wantFinger) continue;
        const int more = qMax(0, 500 - w.geometry.height()), bottom = w.geometry.bottom();
        w.geometry.setHeight(w.geometry.height() + more);
        for (int k = 0; k < c->form.widgets.size(); ++k)
            if (k != i && c->form.widgets.at(k).geometry.top() > bottom) c->form.widgets[k].geometry.translate(0, more);
        c->form.height = qMax(c->form.height, w.geometry.bottom() + 24);
        c->summary << (wantFace && wantFinger ? QObject::tr("People can sign in with their face or fingerprint after setting it up.")
                       : wantFace ? QObject::tr("People can sign in with their face after setting it up.")
                                  : QObject::tr("People can sign in with their fingerprint after setting it up."));
    }
}

DesignResult AppDesigner::request(const QString &textIn)
{
    QElapsedTimer timer;
    timer.start();
    const QString text = textIn.trimmed();
    DesignResult r;
    r.request = text;
    const Project &project = m_project ? *m_project : m_emptyProject;
    if (text.isEmpty()) { r.reply = tr("Tell me what the form should do."); return r; }
    {
        static const QHash<QString, AiText::Correction> none;
        const QString why = AppPlanner::offTopicReason(text, m_db ? catalog().vocabulary : none);
        if (!why.isEmpty()) {
            r.offTopic = true;
            r.engine = QStringLiteral("guard");
            r.reply = why + QLatin1Char(' ') + tr("Describe a form, for example \"%1\".").arg(AppPlanner::examples(m_db).value(0));
            r.seconds = timer.elapsed() / 1000.0;
            return r;
        }
    }

    QString modelError;
    if (modelAvailable()) {
        r = viaModel(text, &modelError);
        if (r.ok && m_db) {
            QList<AiText::Correction> fixes = designFixes(text, catalog().vocabulary);
            foreach (const AiText::Correction &c, fixes) r.understood << QStringLiteral("%1 → %2").arg(c.from, c.to);
        }
    }
    if (!r.ok) {
        // the built-in planner (no model, or the model failed)
        QString reply;
        QStringList understood;
        QJsonObject spec;
        static const QRegularExpression loginPage(QStringLiteral("\\b(log+ ?[io]n|sign ?[iu][np]|lgin)\\b.{0,12}\\b(page|screen|form|pag|scren)\\b"), QRegularExpression::CaseInsensitiveOption);
        if (m_spec.isEmpty() && loginPage.match(text).hasMatch()) {
            QJsonObject panel;
            panel[QStringLiteral("kind")] = QStringLiteral("login");
            panel[QStringLiteral("title")] = project.name.isEmpty() ? tr("Sign in") : project.name;
            spec[QStringLiteral("title")] = tr("Sign in");
            spec[QStringLiteral("items")] = QJsonArray() << panel;
            reply = tr("I made a sign-in screen. When you apply it, the app opens only for people with an account.");
        } else {
            spec = AppPlanner::plan(text, m_spec, m_db, project, &reply, &understood);
        }
        r = DesignResult();
        r.request = text;
        r.engine = QStringLiteral("builtin");
        r.understood = understood;
        if (!modelError.isEmpty()) r.note = tr("The AI model could not help (%1), so the built-in designer answered.").arg(modelError);
        if (spec.isEmpty()) {
            r.reply = reply;
            r.seconds = timer.elapsed() / 1000.0;
            return r;
        }
        r.compiled = AppSpec::compile(spec, m_db, project, m_formName);
        r.ok = r.compiled.ok;
        r.reply = r.ok ? reply : r.compiled.errors.join(QLatin1Char(' '));
    }
    r.seconds = timer.elapsed() / 1000.0;
    if (r.ok) {
        applySignInKeys(text, m_history.isEmpty() ? 0 : &m_history.last(), &r.compiled);
        m_specHistory << m_spec;
        m_spec = r.compiled.spec;
        m_formName = r.compiled.form.name;
        m_history << r;
    }
    return r;
}

int aiDesignCommandLine(Database &db, const Project &project, const QStringList &requests, bool requireModel)
{
    QTextStream out(stdout);
    AppDesigner d(&db);
    d.setProject(&project);
    const AiSetup all = AiSetup::detect();
    d.setSetup(all);
    const AiSetup setup = all.forRole(QStringLiteral("designer"));   // what designs: the designer model when installed
    QJsonObject info;
    info[QStringLiteral("setup")] = setup.message;
    info[QStringLiteral("model")] = setup.model.name;
    info[QStringLiteral("usable")] = setup.usable();
    info[QStringLiteral("hardware")] = setup.hw.describe();
    out << QJsonDocument(info).toJson(QJsonDocument::Compact) << "\n";
    out.flush();
    int rc = 0;
    foreach (const QString &req, requests) {
        if (req == QLatin1String("--new")) { d.start(); continue; }
        DesignResult r = d.request(req);
        QJsonObject o;
        o[QStringLiteral("request")] = req;
        o[QStringLiteral("ok")] = r.ok;
        o[QStringLiteral("engine")] = r.engine;
        o[QStringLiteral("reply")] = r.reply;
        o[QStringLiteral("seconds")] = r.seconds;
        if (r.offTopic) {
            // a refusal is the right answer to a request that is not about the app
            o[QStringLiteral("offTopic")] = true;
            o[QStringLiteral("valid")] = true;
            out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n";
            out.flush();
            continue;
        }
        if (!r.note.isEmpty()) o[QStringLiteral("note")] = r.note;
        o[QStringLiteral("understood")] = QJsonArray::fromStringList(r.understood);
        o[QStringLiteral("fixes")] = QJsonArray::fromStringList(r.compiled.fixes);
        o[QStringLiteral("summary")] = QJsonArray::fromStringList(r.compiled.summary);
        QStringList widgets;
        foreach (const WidgetItem &w, r.compiled.form.widgets) widgets << w.type + QLatin1Char(':') + w.name;
        o[QStringLiteral("widgets")] = QJsonArray::fromStringList(widgets);
        // the result must be usable by the designer and the runtime
        bool valid = r.ok;
        if (r.ok) {
            FormModel back = r.compiled.form;
            QString err;
            if (!FormCode::apply(FormCode::generate(r.compiled.form), back, &err)) { valid = false; o[QStringLiteral("layoutError")] = err; }
            QJSEngine e;
            QJSValue v = e.evaluate(QStringLiteral("(function(){\n%1\n})").arg(r.compiled.code));
            if (v.isError()) { valid = false; o[QStringLiteral("codeError")] = v.toString(); }
            foreach (const WidgetItem &w, r.compiled.form.widgets) {
                QString q = w.props.value(QStringLiteral("bindQuery")).toString();
                if (!q.isEmpty() && !db.query(q).ok()) { valid = false; o[QStringLiteral("queryError")] = q; }
            }
        }
        o[QStringLiteral("valid")] = valid;
        out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n";
        out.flush();
        if (!valid) rc = 4;
        else if (requireModel && r.engine != QLatin1String("ai") && rc == 0) rc = 5;
    }
    AiEngine::shared()->stop();
    return rc;
}

// ---------------------------------------------------------------- training data for the specialized models

static QJsonObject compileReport(const QJsonObject &spec, Database &db, const Project &project, const QString &replacing)
{
    QJsonObject o;
    AppSpec::Compiled c = AppSpec::compile(spec, &db, project, replacing);
    o[QStringLiteral("ok")] = c.ok;
    o[QStringLiteral("errors")] = QJsonArray::fromStringList(c.errors);
    o[QStringLiteral("fixes")] = QJsonArray::fromStringList(c.fixes);
    o[QStringLiteral("summary")] = QJsonArray::fromStringList(c.summary);
    o[QStringLiteral("target")] = AppSpec::canonical(spec);
    if (!c.ok) return o;
    o[QStringLiteral("clean")] = c.spec;
    o[QStringLiteral("formName")] = c.form.name;
    QStringList widgets;
    foreach (const WidgetItem &w, c.form.widgets) widgets << w.type + QLatin1Char(':') + w.name;
    o[QStringLiteral("widgets")] = QJsonArray::fromStringList(widgets);
    // the same checks as --ai-design: layout code, handler code and every query must work
    bool valid = true;
    FormModel back = c.form;
    QString err;
    if (!FormCode::apply(FormCode::generate(c.form), back, &err)) { valid = false; o[QStringLiteral("layoutError")] = err; }
    QJSEngine e;
    QJSValue v = e.evaluate(QStringLiteral("(function(){\n%1\n})").arg(c.code));
    if (v.isError()) { valid = false; o[QStringLiteral("codeError")] = v.toString(); }
    foreach (const WidgetItem &w, c.form.widgets) {
        QString q = w.props.value(QStringLiteral("bindQuery")).toString();
        if (!q.isEmpty() && !db.query(q).ok()) { valid = false; o[QStringLiteral("queryError")] = q; }
    }
    o[QStringLiteral("valid")] = valid;
    o[QStringLiteral("code")] = c.code;
    return o;
}

int aiDatasetCommandLine(Database &db, const Project &projectIn, const QString &inFile)
{
    // One JSON request per line in, one JSON answer per line out: the exact prompts of the specialized
    // models for questions, results, findings and design requests, and compile checks of design answers.
    QFile f(inFile);
    if (!f.open(QIODevice::ReadOnly)) { QTextStream(stderr) << "cannot read " << inFile << "\n"; return 2; }
    QTextStream out(stdout);
    out.setCodec("UTF-8");
    AiAssistant ai(&db);
    ai.setForceSpecializedPrompts(true);
    QHash<QString, QList<AiAction> > actionCache;
    AiSetup setup;
    bool haveSetup = false;
    AiAssistant *runner = 0;
    while (!f.atEnd()) {
        const QByteArray line = f.readLine().trimmed();
        if (line.isEmpty()) continue;
        const QJsonObject in = QJsonDocument::fromJson(line).object();
        const QString task = in.value(QStringLiteral("task")).toString();
        QJsonObject o;
        o[QStringLiteral("id")] = in.value(QStringLiteral("id"));
        Project project = projectIn;
        foreach (const QJsonValue &n, in.value(QStringLiteral("forms")).toArray()) {
            FormModel fm;
            fm.name = n.toString();
            project.forms << fm;
        }
        if (task == QLatin1String("plan")) {
            const QString q = in.value(QStringLiteral("question")).toString();
            QList<AiText::Correction> fixes = AiText::corrections(q, ai.catalog().vocabulary);
            QJsonArray corr;
            foreach (const AiText::Correction &c, fixes) corr << QStringLiteral("%1 -> %2").arg(c.from, c.to);
            o[QStringLiteral("corrections")] = corr;
            o[QStringLiteral("offLimits")] = AiText::offLimitsSubject(q, ai.catalog().vocabulary);
            o[QStringLiteral("clearlyOffTopic")] = AiText::clearlyOffTopic(q, ai.catalog().vocabulary);
            o[QStringLiteral("messages")] = ai.planMessages(q, AiText::applyCorrections(q, fixes), fixes, in.value(QStringLiteral("prevSql")).toString(),
                                                            in.value(QStringLiteral("prevError")).toString());
            const QString sql = in.value(QStringLiteral("sql")).toString();
            if (!sql.isEmpty()) {
                QueryResult r = ai.runQuery(sql);
                o[QStringLiteral("sqlOk")] = r.ok();
                o[QStringLiteral("sqlError")] = r.error;
                o[QStringLiteral("rowCount")] = r.rows.size();
            }
        } else if (task == QLatin1String("explain")) {
            const QString sql = in.value(QStringLiteral("sql")).toString();
            QueryResult r = ai.runQuery(sql);
            o[QStringLiteral("sqlOk")] = r.ok();
            if (!r.ok()) { o[QStringLiteral("sqlError")] = r.error; out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n"; continue; }
            o[QStringLiteral("messages")] = ai.explainMessages(in.value(QStringLiteral("question")).toString(), AiAssistant::resultContext(sql, r));
            o[QStringLiteral("columns")] = QJsonArray::fromStringList(r.columns);
            QJsonArray rows;
            foreach (const QVariantList &row, r.rows.mid(0, 30)) {
                QJsonArray cells;
                foreach (const QVariant &v, row) cells << AiText::formatValue(v);
                rows << cells;
            }
            o[QStringLiteral("rows")] = rows;
            o[QStringLiteral("rowCount")] = r.rows.size();
        } else if (task == QLatin1String("analysis")) {
            const QString t = in.value(QStringLiteral("table")).toString();
            const QStringList facts = ai.analysisFacts(t);
            o[QStringLiteral("facts")] = QJsonArray::fromStringList(facts);
            o[QStringLiteral("messages")] = ai.explainMessages(in.value(QStringLiteral("question")).toString(),
                                                               QStringLiteral("Findings of the analysis of table %1:\n- %2").arg(t, facts.join(QStringLiteral("\n- "))));
        } else if (task == QLatin1String("summarize")) {
            const QString kind = in.value(QStringLiteral("action")).toString(), table = in.value(QStringLiteral("table")).toString();
            if (!actionCache.contains(QStringLiteral("all"))) actionCache.insert(QStringLiteral("all"), ai.actions(60));
            AiAction act;
            foreach (const AiAction &x, actionCache.value(QStringLiteral("all")))
                if (x.kind == kind && (table.isEmpty() || x.table == table) && !act.isValid()) act = x;
            if (!act.isValid()) { o[QStringLiteral("error")] = QStringLiteral("no such action"); out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n"; continue; }
            AiAnswer a = ai.runAction(act);
            o[QStringLiteral("action")] = act.key();
            o[QStringLiteral("what")] = ai.lastSummaryWhat();
            o[QStringLiteral("facts")] = QJsonArray::fromStringList(ai.lastSummaryFacts());
            if (!ai.lastSummaryFacts().isEmpty()) o[QStringLiteral("messages")] = ai.summarizeMessages(ai.lastSummaryWhat(), ai.lastSummaryFacts());
        } else if (task == QLatin1String("design")) {
            AppDesigner d(&db);
            d.setProject(&project);
            d.setForceSpecializedPrompts(true);
            const QJsonObject prev = in.value(QStringLiteral("spec")).toObject();
            if (!prev.isEmpty()) {
                QJsonObject rep = compileReport(prev, db, project, QString());
                if (!rep.value(QStringLiteral("ok")).toBool()) { o[QStringLiteral("error")] = rep; out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n"; continue; }
                d.setCurrentSpec(rep.value(QStringLiteral("clean")).toObject(), rep.value(QStringLiteral("formName")).toString());
                o[QStringLiteral("current")] = rep.value(QStringLiteral("clean"));
                o[QStringLiteral("currentCanonical")] = AppSpec::canonical(rep.value(QStringLiteral("clean")).toObject());
                o[QStringLiteral("formName")] = rep.value(QStringLiteral("formName"));
            }
            o[QStringLiteral("messages")] = d.modelMessages(in.value(QStringLiteral("request")).toString());
        } else if (task == QLatin1String("compile")) {
            o = compileReport(in.value(QStringLiteral("spec")).toObject(), db, project, in.value(QStringLiteral("replacing")).toString());
            o[QStringLiteral("id")] = in.value(QStringLiteral("id"));
        } else if (task == QLatin1String("run_ask") || task == QLatin1String("run_design")) {
            // evaluations: the real assistant / designer with the model this PC uses (SGAB_AI_GENERAL=1: the general model)
            if (!haveSetup) { setup = AiSetup::detect(); haveSetup = true; }
            QElapsedTimer timer;
            timer.start();
            if (task == QLatin1String("run_ask")) {
                if (!runner) { runner = new AiAssistant(&db); runner->setSetup(setup); }
                AiAnswer a = runner->ask(in.value(QStringLiteral("question")).toString());
                o = QJsonObject::fromVariantMap(a.toMap());
                o[QStringLiteral("model")] = runner->runSetup().model.name;
            } else {
                AppDesigner d(&db);
                d.setProject(&project);
                d.setSetup(setup);
                const QJsonObject prev = in.value(QStringLiteral("spec")).toObject();
                if (!prev.isEmpty()) {
                    QJsonObject rep = compileReport(prev, db, project, QString());
                    d.setCurrentSpec(rep.value(QStringLiteral("clean")).toObject(), rep.value(QStringLiteral("formName")).toString());
                }
                DesignResult r = d.request(in.value(QStringLiteral("request")).toString());
                o[QStringLiteral("ok")] = r.ok;
                o[QStringLiteral("engine")] = r.engine;
                o[QStringLiteral("reply")] = r.reply;
                o[QStringLiteral("note")] = r.note;
                o[QStringLiteral("offTopic")] = r.offTopic;
                o[QStringLiteral("model")] = d.runSetup().model.name;
                if (r.ok) {
                    QJsonObject rep = compileReport(r.compiled.spec, db, project, QString());
                    o[QStringLiteral("spec")] = r.compiled.spec;
                    o[QStringLiteral("valid")] = rep.value(QStringLiteral("valid"));
                    o[QStringLiteral("widgets")] = rep.value(QStringLiteral("widgets"));
                    o[QStringLiteral("summary")] = QJsonArray::fromStringList(r.compiled.summary);
                    o[QStringLiteral("fixes")] = QJsonArray::fromStringList(r.compiled.fixes);
                    o[QStringLiteral("code")] = r.compiled.code;
                }
            }
            o[QStringLiteral("id")] = in.value(QStringLiteral("id"));
            o[QStringLiteral("seconds")] = timer.elapsed() / 1000.0;
        } else if (task == QLatin1String("catalog")) {
            o[QStringLiteral("catalog")] = ai.catalog().text;
            o[QStringLiteral("tables")] = QJsonArray::fromStringList(ai.catalog().tables);
        } else {
            o[QStringLiteral("error")] = QStringLiteral("unknown task");
        }
        out << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n";
        out.flush();
    }
    delete runner;
    AiEngine::shared()->stop();
    return 0;
}

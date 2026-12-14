// The built-in analysis engine of the no-LLM edition (see smartengine.h).
#include "smartengine.h"

#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {

QString q(const QString &ident) { return Database::quoteIdent(ident); }
QString pretty(const QString &name) { return QString(name).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified(); }
QString lit(const QString &s) { return QLatin1Char('\'') + QString(s).replace(QLatin1Char('\''), QStringLiteral("''")) + QLatin1Char('\''); }

QSet<QString> setOf(const char *const *w)
{
    QSet<QString> s;
    for (int i = 0; w[i]; ++i) s.insert(QLatin1String(w[i]));
    return s;
}

const QSet<QString> &moneyWords()
{
    static const char *w[] = {"sales", "revenue", "revenues", "turnover", "income", "money", "earned", "earnings", "earn", "earns", "amount",
                              "amounts", "value", "worth", "spent", "spend", "spending", "sold", "sell", "sells", "selling", "made", "makes",
                              "brought", "generated", "dollars", "euros", "cash", "billing", "billed", "invoiced", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
const QSet<QString> &qtyWords()
{
    static const char *w[] = {"units", "unit", "quantity", "quantities", "qty", "pieces", "pcs", "volume", "items", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
const QSet<QString> &priceWords()
{
    static const char *w[] = {"price", "prices", "priced", "expensive", "cheap", "cheaper", "cheapest", "costly", "pricey", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
// what a COUNT(*) of a fact table counts
const QSet<QString> &rowWords()
{
    static const char *w[] = {"orders", "order", "rows", "row", "records", "record", "entries", "entry", "transactions", "transaction",
                              "lines", "line", "deals", "deal", "invoices", "invoice", "purchases", "purchase", "bookings", "booking",
                              "tickets", "ticket", "cases", "items", "sales", "sale", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
// numbers businesses ask about that a table may simply not have
const QSet<QString> &missingMeasureWords()
{
    static const char *w[] = {"profit", "profits", "margin", "margins", "cost", "costs", "expense", "expenses", "discount", "discounts", "tax",
                              "taxes", "salary", "salaries", "wage", "wages", "age", "rating", "ratings", "score", "scores", "weight",
                              "height", "temperature", "stock", "inventory", "shipping", "freight", "returns", "refund", "refunds",
                              "commission", "commissions", "bonus", "bonuses", "rent", "interest", "satisfaction", "churn", "roi",
                              "ebitda", "headcount", "population", "gdp", "markup", "vat", "debt", "loss", "losses", "payroll",
                              "budget", "budgets", "forecasted", "duration", "distance", "speed", "size", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
// synonyms of common column names: word -> regular expression on the column name
const QList<QPair<QString, QString> > &columnSynonyms()
{
    static QList<QPair<QString, QString> > l;
    if (l.isEmpty()) {
        const char *w[][2] = {{"rep", "rep|salesperson|seller|agent|employee|staff"}, {"reps", "rep|salesperson|seller|agent|employee|staff"},
                              {"salesperson", "rep|salesperson|seller|agent|employee|staff"}, {"salespeople", "rep|salesperson|seller|agent|employee|staff"},
                              {"seller", "rep|salesperson|seller|agent"}, {"sellers", "rep|salesperson|seller|agent"},
                              {"agent", "rep|agent|seller"}, {"agents", "rep|agent|seller"}, {"employee", "employee|staff|rep|name"},
                              {"employees", "employee|staff|rep|name"}, {"staff", "employee|staff|rep"},
                              {"client", "customer|client|account"}, {"clients", "customer|client|account"},
                              {"customer", "customer|client|account"}, {"customers", "customer|client|account"},
                              {"buyer", "customer|client|buyer"}, {"buyers", "customer|client|buyer"},
                              {"item", "product|item|article|sku"}, {"article", "product|item|article"}, {"articles", "product|item|article"},
                              {"product", "product|item|article|sku"}, {"products", "product|item|article|sku"},
                              {"sku", "sku|product|item"}, {"town", "city|town"}, {"towns", "city|town"}, {"city", "city|town"}, {"cities", "city|town"},
                              {"area", "region|area|territory|zone"}, {"areas", "region|area|territory|zone"},
                              {"territory", "region|territory|area|zone"}, {"territories", "region|territory|area|zone"},
                              {"zone", "zone|region|area"}, {"zones", "zone|region|area"}, {"country", "country|nation"},
                              {"countries", "country|nation"}, {"type", "type|category|kind"}, {"types", "type|category|kind"},
                              {"kind", "kind|type|category"}, {"segment", "segment|tier|category"}, {"segments", "segment|tier|category"},
                              {"date", "date|day|time"}, {"when", "date|day"}, {"limit", "limit"}, {"credit", "credit"},
                              {"branch", "branch|store|shop|office"}, {"store", "store|shop|branch"}, {"stores", "store|shop|branch"},
                              {"shop", "shop|store|branch"}, {"shops", "shop|store|branch"}, {"department", "department|dept|division"},
                              {"departments", "department|dept|division"}, {"supplier", "supplier|vendor"}, {"suppliers", "supplier|vendor"},
                              {"vendor", "vendor|supplier"}, {"vendors", "vendor|supplier"}, {"status", "status|state"},
                              {0, 0}};
        for (int i = 0; w[i][0]; ++i) l << qMakePair(QString::fromLatin1(w[i][0]), QString::fromLatin1(w[i][1]));
    }
    return l;
}

const QSet<QString> &descWords()
{
    static const char *w[] = {"most", "highest", "largest", "biggest", "best", "top", "max", "maximum", "greatest", "leading", "strongest",
                              "more", "higher", "larger", "bigger", "better", "richest", "busiest", "popular", "expensive", "longest", 0};
    static QSet<QString> s = setOf(w);
    return s;
}
const QSet<QString> &ascWords()
{
    static const char *w[] = {"least", "lowest", "smallest", "worst", "fewest", "bottom", "min", "minimum", "weakest", "poorest", "less",
                              "lower", "smaller", "worse", "cheapest", "slowest", "shortest", "fewer", "unpopular", 0};
    static QSet<QString> s = setOf(w);
    return s;
}

// keywords whose spelling is fixed in questions ("averge", "whcih", "mny", "totl")
const char *const kKeywords[] = {
    "total", "average", "count", "number", "many", "much", "which", "what", "highest", "lowest", "most", "least", "largest",
    "biggest", "smallest", "monthly", "yearly", "weekly", "daily", "quarterly", "month", "months", "year", "years", "week", "weeks",
    "quarter", "compare", "comparison", "between", "forecast", "predict", "prediction", "correlation", "relationship", "outliers",
    "anomalies", "unusual", "show", "list", "orders", "sold", "units", "revenue", "median", "maximum", "minimum", "percentage",
    "percent", "share", "each", "every", "distinct", "different", "unique", "statistics", "distribution", "deviation", "there",
    "where", "sum", "mean", "greater", "less", "more", "than", "above", "below", "under", "over", "except", "excluding", "without",
    "january", "february", "march", "april", "june", "july", "august", "september", "october", "november", "december",
    "transactions", "records", "entries", "quantity", "amount", "price", "customers", "products", "region", "regions", "category",
    "categories", "expected", "estimate", "projection", "trend", "growth", "fewest", "cheapest", "expensive", "smallest",
    "weekday", "weekdays", "weekend", "forecasts", "predicted", "predictions", "correlate", "correlated", "anomaly", "outlier",
    "statistic", "affect", "affects", "influence", "impact", "compared", "versus", "insights", "analyze", "analyse", "analysis",
    "summary", "biggest", "lowest", "orders", "revenue", "quarters", "sold", "bought", "spent", 0};

const QSet<QString> &keywordSet()
{
    static QSet<QString> s = setOf(kKeywords);
    return s;
}

// words a question is made of that carry no data meaning (used to find words nobody understood)
const QSet<QString> &fillerWords()
{
    static const char *w[] = {
        "the", "a", "an", "and", "or", "of", "in", "on", "at", "to", "for", "by", "with", "from", "is", "are", "was", "were", "be", "been",
        "it", "its", "this", "that", "these", "those", "what", "which", "who", "whom", "whose", "when", "where", "why", "how", "do", "does",
        "did", "can", "could", "should", "would", "will", "me", "my", "we", "our", "us", "you", "your", "they", "their", "i", "am", "please",
        "give", "get", "tell", "show", "list", "find", "see", "let", "know", "want", "need", "like", "display", "all", "any", "some", "there",
        "here", "have", "has", "had", "about", "s", "much", "many", "each", "every", "per", "than", "then", "also", "only", "just", "both",
        "same", "now", "so", "as", "up", "into", "out", "whole", "entire", "overall", "value", "values", "data", "table", "column", "number",
        "amount", "figure", "figures", "result", "results", "one", "ones", "thing", "things", "them", "is", "isn", "t", "don", "doesn", 0};
    static QSet<QString> s = setOf(w);
    return s;
}

int monthOf(const QString &w)
{
    static const char *m[] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december", 0};
    static const char *s[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec", 0};
    for (int i = 0; m[i]; ++i)
        if (w == QLatin1String(m[i]) || (w == QLatin1String(s[i]) && w != QLatin1String("may")) || (w == QLatin1String("sept") && i == 8)) return i + 1;
    return 0;
}

int wordNumber(const QString &w)
{
    static const char *n[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
                              "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen", "twenty", 0};
    for (int i = 0; n[i]; ++i) if (w == QLatin1String(n[i])) return i;
    if (w == QLatin1String("dozen")) return 12;
    return -1;
}

struct Tok {
    QString w;          // lower-case word, or the operator, or the ISO date
    bool num = false;
    double v = 0;
    bool date = false;  // ISO date "2024-03-01" / "2024-03"
    bool used = false;
};

QList<Tok> tokenize(const QString &text)
{
    QList<Tok> out;
    static const QRegularExpression re(QStringLiteral(
        "(\\d{4}-\\d{1,2}(?:-\\d{1,2})?)|(>=|<=|<>|!=|>|<|=)|\\$?(\\d[\\d,]*(?:\\.\\d+)?)\\s?(k|m|%|percent)?(?![\\p{L}\\p{N}])|([\\p{L}\\p{N}]+)"),
        QRegularExpression::CaseInsensitiveOption);
    QString t = text.toLower();
    t.replace(QRegularExpression(QStringLiteral("'s\\b")), QString());
    QRegularExpressionMatchIterator it = re.globalMatch(t);
    while (it.hasNext()) {
        QRegularExpressionMatch m = it.next();
        Tok k;
        if (!m.captured(1).isEmpty()) { k.w = m.captured(1); k.date = true; }
        else if (!m.captured(2).isEmpty()) k.w = m.captured(2);
        else if (!m.captured(3).isEmpty()) {
            QString n = m.captured(3);
            k.w = n;
            n.remove(QLatin1Char(','));
            k.num = true;
            k.v = n.toDouble();
            const QString suf = m.captured(4).toLower();
            if (suf == QLatin1String("k")) k.v *= 1000;
            else if (suf == QLatin1String("m")) k.v *= 1000000;
        } else k.w = m.captured(5);
        out << k;
    }
    return out;
}

QString singular(const QString &w)
{
    if (w.size() > 4 && w.endsWith(QLatin1String("ies"))) return w.left(w.size() - 3) + QLatin1Char('y');
    if (w.size() > 4 && (w.endsWith(QLatin1String("ses")) || w.endsWith(QLatin1String("xes")) || w.endsWith(QLatin1String("ches"))))
        return w.left(w.size() - 2);
    if (w.size() > 3 && w.endsWith(QLatin1Char('s')) && !w.endsWith(QLatin1String("ss"))) return w.left(w.size() - 1);
    return w;
}

QString phraseOf(const QString &name)
{
    QString s = name;
    s.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])")), QStringLiteral("\\1 \\2"));
    s.replace(QRegularExpression(QStringLiteral("[_\\-.]+")), QStringLiteral(" "));
    return s.toLower().simplified();
}

bool isNumType(const QString &type)
{
    const QString t = type.toUpper();
    return t.contains(QLatin1String("INT")) || t.contains(QLatin1String("REAL")) || t.contains(QLatin1String("NUM")) || t.contains(QLatin1String("DOUB"))
           || t.contains(QLatin1String("FLOA")) || t.contains(QLatin1String("DEC"));
}

QString strength(double r)
{
    const double a = std::fabs(r);
    QString s = a >= 0.8 ? QStringLiteral("very strong") : a >= 0.6 ? QStringLiteral("strong") : a >= 0.4 ? QStringLiteral("moderate")
              : a >= 0.2 ? QStringLiteral("weak") : QStringLiteral("no clear");
    if (a >= 0.2) s += r > 0 ? QStringLiteral(" positive") : QStringLiteral(" negative");
    return s;
}

QString pct(double part, double whole)
{
    if (whole == 0) return QStringLiteral("-");
    return QString::number(100.0 * part / whole, 'f', 1) + QLatin1Char('%');
}

}   // namespace

// ---------------------------------------------------------------- helpers

QString SmartEngine::number(double v)
{
    static const QLocale loc(QLocale::English, QLocale::UnitedStates);
    if (std::fabs(v - std::floor(v + 0.5)) < 1e-9 && std::fabs(v) < 1e15) return loc.toString(qint64(std::floor(v + 0.5)));
    return loc.toString(v, 'f', 2);
}

double SmartEngine::median(QVector<double> v)
{
    if (v.isEmpty()) return 0;
    std::sort(v.begin(), v.end());
    const int n = v.size();
    return n % 2 ? v.at(n / 2) : (v.at(n / 2 - 1) + v.at(n / 2)) / 2.0;
}

SmartEngine::Fit SmartEngine::linearFit(const QVector<double> &y)
{
    Fit f;
    f.n = y.size();
    if (f.n < 2) { f.intercept = f.n ? y.first() : 0; return f; }
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < f.n; ++i) { sx += i; sy += y.at(i); sxx += double(i) * i; sxy += i * y.at(i); }
    const double d = f.n * sxx - sx * sx;
    f.slope = d == 0 ? 0 : (f.n * sxy - sx * sy) / d;
    f.intercept = (sy - f.slope * sx) / f.n;
    const double mean = sy / f.n;
    double ssTot = 0, ssRes = 0;
    for (int i = 0; i < f.n; ++i) {
        const double e = y.at(i) - (f.intercept + f.slope * i);
        ssRes += e * e;
        ssTot += (y.at(i) - mean) * (y.at(i) - mean);
    }
    f.r2 = ssTot > 0 ? qMax(0.0, 1.0 - ssRes / ssTot) : 1.0;
    return f;
}

// everyday words that look like a typo of a keyword ("last" is not "least", "west" is not "week")
static const QSet<QString> &commonWords()
{
    static const char *w[] = {
        "last", "this", "next", "past", "previous", "current", "latest", "first", "second", "third", "since", "before", "after", "until",
        "till", "between", "from", "into", "onto", "upon", "within", "without", "during", "while", "again", "already", "always", "never",
        "often", "sometimes", "usually", "still", "even", "ever", "very", "really", "quite", "rather", "almost", "about", "around",
        "above", "below", "under", "over", "near", "far", "less", "least", "lost", "list", "lest", "most", "much", "must", "made", "make",
        "makes", "take", "took", "give", "gave", "gives", "have", "has", "had", "hold", "holds", "held", "keep", "kept", "come", "came",
        "went", "goes", "done", "does", "doing", "want", "wants", "need", "needs", "show", "shows", "shown", "tell", "told", "said", "says",
        "same", "other", "another", "such", "only", "both", "either", "neither", "each", "every", "some", "many", "more", "most", "few",
        "fewer", "lot", "lots", "plus", "minus", "times", "half", "whole", "part", "parts", "where", "when", "what", "which", "while",
        "whose", "with", "would", "could", "should", "will", "were", "west", "east", "north", "south", "best", "worst", "better", "worse",
        "good", "bad", "high", "low", "big", "small", "large", "long", "short", "new", "old", "early", "late", "later", "today", "week",
        "month", "year", "day", "days", "hour", "hours", "time", "date", "dates", "item", "items", "line", "lines", "case", "cases",
        "name", "names", "type", "types", "kind", "group", "groups", "rate", "rates", "level", "levels", "change", "changes", "rise",
        "fall", "fell", "grow", "grew", "drop", "dropped", "gain", "gains", "loss", "per", "than", "then", "them", "they", "there", "their",
        "these", "those", "here", "hear", "near", "year", "years", "page", "pages", "sale", "sales", "store", "stores", 0};
    static QSet<QString> s = setOf(w);
    return s;
}

bool SmartEngine::isKeyword(const QString &w)
{
    return commonWords().contains(w) || keywordSet().contains(w) || fillerWords().contains(w) || moneyWords().contains(w) || rowWords().contains(w) || qtyWords().contains(w)
           || priceWords().contains(w) || descWords().contains(w) || ascWords().contains(w) || monthOf(w) || wordNumber(w) >= 0
           || missingMeasureWords().contains(w);
}

QString SmartEngine::fixKeywords(const QString &text, QStringList *fixes, const QSet<QString> &protect)
{
    QString out = text;
    static const QRegularExpression wordRe(QStringLiteral("[\\p{L}]+"));
    QRegularExpressionMatchIterator it = wordRe.globalMatch(text);
    QList<QPair<QString, QString> > reps;
    while (it.hasNext()) {
        const QString w = it.next().captured(0).toLower();
        if (w.size() < 3 || isKeyword(w) || isKeyword(singular(w)) || isKeyword(w + QLatin1Char('s')) || protect.contains(w)) continue;
        QString best;
        int bestD = 99;
        for (int i = 0; kKeywords[i]; ++i) {
            const QString k = QLatin1String(kKeywords[i]);
            if (qAbs(k.size() - w.size()) > 2) continue;
            const bool startOk = k.at(0) == w.at(0) || (w.size() > 1 && k.at(0) == w.at(1) && k.at(1) == w.at(0));
            if (!startOk) continue;
            const int d = AiText::editDistance(w, k);
            const int maxD = w.size() <= 4 ? 1 : (w.size() <= 7 ? 2 : 3);
            if (d > maxD || d >= k.size() / 2 + (k.size() > 6 ? 1 : 0)) continue;
            if (w.size() == 3 && !(k.size() == 4 && d == 1)) continue;   // "mny" -> "many", nothing riskier for 3 letters
            if (d < bestD) { bestD = d; best = k; }
        }
        if (!best.isEmpty() && best != w) reps << qMakePair(w, best);
    }
    for (int i = 0; i < reps.size(); ++i) {
        out.replace(QRegularExpression(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(reps.at(i).first)), QRegularExpression::CaseInsensitiveOption),
                    reps.at(i).second);
        if (fixes) fixes->append(QStringLiteral("%1 -> %2").arg(reps.at(i).first, reps.at(i).second));
    }
    return out;
}

// ---------------------------------------------------------------- the data

SmartEngine::SmartEngine(Database *db, const AiCatalog &catalog) : m_db(db), m_cat(catalog) { load(); }

void SmartEngine::load()
{
    if (!m_db) return;
    foreach (const QString &t, m_cat.tables) {
        m_tableKeys.insert(t.toLower(), t);
        foreach (const QString &part, phraseOf(t).split(QLatin1Char(' '))) m_protect.insert(part);
        m_tableKeys.insert(phraseOf(t), t);
        m_tableKeys.insert(singular(phraseOf(t)), t);
        const qint64 rows = m_db->rowCount(t);
        foreach (const ColumnDef &cd, m_db->columns(t)) {
            if (cd.name == QLatin1String("_id")) continue;
            Col c;
            c.table = t;
            c.name = cd.name;
            c.phrase = phraseOf(cd.name);
            const QString type = cd.type.toUpper();
            if (type.contains(QLatin1String("DATE")) || type.contains(QLatin1String("TIME"))) c.kind = QStringLiteral("date");
            else if (isNumType(type)) c.kind = QStringLiteral("num");
            else c.kind = QStringLiteral("text");
            const QString lower = cd.name.toLower();
            c.id = c.kind == QLatin1String("num") && (lower == QLatin1String("id") || lower.endsWith(QLatin1String("_id")) || lower.endsWith(QLatin1String(" id"))
                                                      || lower.endsWith(QLatin1String("id")) || lower.contains(QLatin1String("number")) || lower.endsWith(QLatin1String("_no"))
                                                      || lower == QLatin1String("year") || lower.contains(QLatin1String("phone")) || lower.contains(QLatin1String("zip")));
            if (c.kind == QLatin1String("num") && !c.id) {
                c.price = lower.contains(QRegularExpression(QStringLiteral("price|rate|cost|fee")));
                c.qty = lower.contains(QRegularExpression(QStringLiteral("quantity|qty|units|volume|pieces")));
                c.money = !c.price && !c.qty && lower.contains(QRegularExpression(QStringLiteral("amount|revenue|sales|turnover|income|total|value|sum|net|gross")));
            }
            m_cols << c;
            foreach (const QString &part, c.phrase.split(QLatin1Char(' '))) m_protect.insert(part);
            if (c.kind == QLatin1String("text") && rows > 0) {
                const qint64 distinct = m_db->scalar(QStringLiteral("SELECT COUNT(DISTINCT LOWER(TRIM(%1))) FROM %2").arg(q(c.name), q(t))).toLongLong();
                if (distinct > 5000) continue;
                // most frequent spelling first: it is the one shown ("East", not "east ")
                QueryResult r = m_db->query(QStringLiteral("SELECT TRIM(%1) FROM %2 WHERE %1 IS NOT NULL AND TRIM(%1) <> '' AND LENGTH(%1) <= 60 "
                                                           "GROUP BY TRIM(%1) ORDER BY COUNT(*) DESC").arg(q(c.name), q(t)));
                foreach (const QVariantList &row, r.rows) {
                    const QString v = row.value(0).toString();
                    const QString k = v.toLower().simplified();
                    if (k.size() < 2 || fillerWords().contains(k)) continue;
                    bool numeric = false;
                    k.toDouble(&numeric);
                    if (numeric) continue;
                    Val val;
                    val.table = t;
                    val.column = c.name;
                    val.value = v;
                    foreach (const QString &part, k.split(QLatin1Char(' '))) m_protect.insert(part);
                    QList<Val> &list = m_values[k];
                    bool dup = false;
                    foreach (const Val &x, list) if (x.table == t && x.column == c.name) dup = true;
                    if (!dup) list << val;
                }
            }
        }
    }
}

QList<SmartEngine::Col> SmartEngine::colsOf(const QString &table) const
{
    QList<Col> out;
    foreach (const Col &c, m_cols) if (c.table == table) out << c;
    return out;
}

SmartEngine::Col SmartEngine::col(const QString &table, const QString &name) const
{
    foreach (const Col &c, m_cols) if (c.table == table && c.name == name) return c;
    return Col();
}

QString SmartEngine::moneyCol(const QString &table) const
{
    QString best;
    int bestScore = -1;
    foreach (const Col &c, colsOf(table)) {
        if (!c.money) continue;
        const QString l = c.name.toLower();
        int s = l.contains(QLatin1String("amount")) || l.contains(QLatin1String("revenue")) ? 3 : l.contains(QLatin1String("sales")) ? 2 : 1;
        if (s > bestScore) { bestScore = s; best = c.name; }
    }
    return best;
}

QString SmartEngine::qtyCol(const QString &table) const
{
    foreach (const Col &c, colsOf(table)) if (c.qty) return c.name;
    return QString();
}

QString SmartEngine::priceCol(const QString &table) const
{
    foreach (const Col &c, colsOf(table)) if (c.price) return c.name;
    return QString();
}

QString SmartEngine::firstNumCol(const QString &table) const
{
    QString m = moneyCol(table);
    if (!m.isEmpty()) return m;
    foreach (const Col &c, colsOf(table)) if (c.kind == QLatin1String("num") && !c.id) return c.name;
    return QString();
}

QString SmartEngine::dateColOf(const QString &table) const
{
    foreach (const Col &c, colsOf(table)) if (c.kind == QLatin1String("date")) return c.name;
    return QString();
}

QString SmartEngine::maxDate(const QString &table, const QString &column) const
{
    return m_db->scalar(QStringLiteral("SELECT MAX(date(%1)) FROM %2").arg(q(column), q(table))).toString();
}

// ---------------------------------------------------------------- understanding

SmPlan SmartEngine::planOne(const QString &questionIn)
{
    SmPlan p;
    const QString question = fixKeywords(questionIn, 0, m_protect);
    QList<Tok> toks = tokenize(question);
    const int n = toks.size();
    auto w = [&](int i) -> QString { return i >= 0 && i < n ? toks.at(i).w : QString(); };
    auto has = [&](const char *word) { for (int i = 0; i < n; ++i) if (toks.at(i).w == QLatin1String(word)) return true; return false; };
    auto hasAny = [&](const QSet<QString> &s) { for (int i = 0; i < n; ++i) if (s.contains(toks.at(i).w)) return true; return false; };
    auto nearAny = [&](int i, int back, const QSet<QString> &s) {
        for (int j = qMax(0, i - back); j < i; ++j) if (s.contains(toks.at(j).w)) return j;
        return -1;
    };
    const QString lowerQ = question.toLower();

    // ---- names of the data in the question: tables, columns, values (longest phrases first)
    QList<Mention> ms;
    QVector<int> owner(n, -1);
    QHash<QString, QList<Col> > colKeys;
    foreach (const Col &c, m_cols) {
        colKeys[c.phrase] << c;
        if (singular(c.phrase) != c.phrase) colKeys[singular(c.phrase)] << c;
        colKeys[c.name.toLower()] << c;
    }
    // the head noun of a multi-word column ("price" for Unit_Price, "rep" for Sales_Rep), unless that is ambiguous
    QHash<QString, QList<Col> > headKeys;
    foreach (const Col &c, m_cols) {
        const QStringList parts = c.phrase.split(QLatin1Char(' '));
        if (parts.size() < 2 || c.id) continue;
        const QString head = parts.last();
        if (head.size() < 3 || head == QLatin1String("id") || fillerWords().contains(head)) continue;
        headKeys[head] << c;
    }
    for (int len = 4; len >= 1; --len) {
        for (int i = 0; i + len <= n; ++i) {
            bool free = true;
            for (int j = i; j < i + len; ++j) if (owner.at(j) >= 0 || toks.at(j).num || toks.at(j).date) free = false;
            if (!free) continue;
            QStringList parts;
            for (int j = i; j < i + len; ++j) parts << toks.at(j).w;
            const QString ph = parts.join(QLatin1Char(' '));
            const QString sg = singular(ph);
            Mention m;
            m.start = i;
            m.len = len;
            m.text = ph;
            QSet<QString> seenCols;
            foreach (const QString &key, QStringList() << ph << sg) {
                foreach (const Col &c, colKeys.value(key)) {
                    const QString id = c.table + QLatin1Char('.') + c.name;
                    if (!seenCols.contains(id)) { seenCols.insert(id); m.cols << c; }
                }
                if (m_tableKeys.contains(key) && !m.tables.contains(m_tableKeys.value(key))) m.tables << m_tableKeys.value(key);
            }
            if (m_values.contains(ph)) m.vals = m_values.value(ph);
            if (m.vals.isEmpty() && len == 1 && sg != ph && m_values.contains(sg)) m.vals = m_values.value(sg);
            if (len == 1) {
                if (m.cols.isEmpty())
                    foreach (const Col &c, headKeys.value(ph).isEmpty() ? headKeys.value(sg) : headKeys.value(ph)) m.cols << c;
                if (m.cols.isEmpty())
                    for (int s = 0; s < columnSynonyms().size(); ++s) {
                        if (columnSynonyms().at(s).first != ph) continue;
                        const QRegularExpression re(columnSynonyms().at(s).second, QRegularExpression::CaseInsensitiveOption);
                        foreach (const Col &c, m_cols) if (c.kind != QLatin1String("num") && re.match(c.name).hasMatch()) m.cols << c;
                    }
                if (moneyWords().contains(ph)) m.synonym = QStringLiteral("money");
                else if (qtyWords().contains(ph)) m.synonym = QStringLiteral("qty");
                else if (priceWords().contains(ph)) m.synonym = QStringLiteral("price");
                if (rowWords().contains(ph) && m.synonym.isEmpty()) m.synonym = QStringLiteral("rows");
                if (ph == QLatin1String("sales") || ph == QLatin1String("sale")) m.synonym = QStringLiteral("money");
                if (fillerWords().contains(ph) && m.cols.isEmpty() && m.tables.isEmpty() && m.vals.isEmpty()) continue;
            }
            if (m.cols.isEmpty() && m.tables.isEmpty() && m.vals.isEmpty() && m.synonym.isEmpty()) continue;
            for (int j = i; j < i + len; ++j) owner[j] = ms.size();
            ms << m;
        }
    }

    // ---- which table: the one that holds most of what the question names
    QString table;
    static const QRegularExpression timeRe(QStringLiteral("\\b(month|months|monthly|year|years|yearly|annual|quarter|quarters|quarterly|week|weeks|"
                                                          "weekly|weekday|weekdays|daily|days|january|february|march|april|june|july|august|"
                                                          "september|october|november|december|jan|feb|mar|apr|jun|jul|aug|sep|sept|oct|nov|dec|"
                                                          "19\\d\\d|20\\d\\d|since|forecast\\w*|predict\\w*|trend\\w*|over time)\\b"));
    const bool timeQ = timeRe.match(question.toLower()).hasMatch();
    {
        double bestScore = -1;
        foreach (const QString &t, m_cat.tables) {
            double s = 0;
            foreach (const Mention &m, ms) {
                if (m.tables.contains(t)) s += 5;
                bool c = false, v = false;
                foreach (const Col &x, m.cols) if (x.table == t) c = true;
                foreach (const Val &x, m.vals) if (x.table == t) v = true;
                if (c) s += 3;
                if (v) s += 3;
                if (m.synonym == QLatin1String("money") && !moneyCol(t).isEmpty()) s += 1;
                if (m.synonym == QLatin1String("qty") && !qtyCol(t).isEmpty()) s += 1;
                if (m.synonym == QLatin1String("price") && !priceCol(t).isEmpty()) s += 1;
                if (m.synonym == QLatin1String("rows") && !firstNumCol(t).isEmpty()) s += 0.5;
                if (m.synonym == QLatin1String("rows") || rowWords().contains(m.text)) {
                    // "orders": the table with one row per order (an Order_ID column) beats a summary table with an Orders count
                    foreach (const Col &x, colsOf(t))
                        if (x.id && x.phrase.startsWith(singular(m.text) + QLatin1Char(' '))) s += 4;
                }
            }
            if (timeQ && dateColOf(t).isEmpty()) s -= 4;
            const qint64 rows = m_db->rowCount(t);
            s += qMin(0.4, rows / 10000.0) + (dateColOf(t).isEmpty() ? 0 : 0.05) + (moneyCol(t).isEmpty() ? 0 : 0.05);
            if (s > bestScore) { bestScore = s; table = t; }
        }
    }
    if (table.isEmpty()) { p.kind = QStringLiteral("clarify"); p.reason = QStringLiteral("There is no data to ask about."); return p; }
    p.table = table;
    p.dateCol = dateColOf(table);
    bool namedTable = false;
    foreach (const Mention &m, ms) if (m.tables.contains(table)) namedTable = true;

    // a mention's meaning inside the chosen table
    auto mcol = [&](const Mention &m, const QString &kind) -> QString {
        foreach (const Col &c, m.cols) if (c.table == table && (kind.isEmpty() || c.kind == kind)) return c.name;
        return QString();
    };
    auto mval = [&](const Mention &m) -> Val {
        foreach (const Val &v, m.vals) if (v.table == table) return v;
        return Val();
    };
    auto mentionAt = [&](int i) -> int { return i >= 0 && i < n ? owner.at(i) : -1; };

    // ---- words about what to compute
    static const QSet<QString> negWords = QSet<QString>() << "not" << "except" << "excluding" << "exclude" << "without" << "besides" << "outside" << "but";
    static const QSet<QString> groupPrep = QSet<QString>() << "by" << "per" << "each" << "every" << "across" << "among" << "for";
    static const QSet<QString> whichWords = QSet<QString>() << "which" << "what" << "who" << "whose";
    bool wantCount = lowerQ.contains(QRegularExpression(QStringLiteral("\\bhow many\\b|\\bnumber of\\b|\\bcount\\b|\\bcounts\\b|\\bhow often\\b|\\bcount of\\b")));
    QString agg;
    if (hasAny(QSet<QString>() << "average" << "avg" << "mean" << "typical" << "averages")) agg = QStringLiteral("AVG");
    if (has("median")) agg = QStringLiteral("MEDIAN");
    if (hasAny(QSet<QString>() << "total" << "sum" << "totals" << "overall" << "altogether" << "combined") && agg.isEmpty()) agg = QStringLiteral("SUM");
    if (lowerQ.contains(QRegularExpression(QStringLiteral("\\bhow much\\b"))) && agg.isEmpty()) agg = QStringLiteral("SUM");
    const bool explicitMinMax = hasAny(QSet<QString>() << "max" << "maximum" << "min" << "minimum");
    bool distinctWord = hasAny(QSet<QString>() << "different" << "unique" << "distinct");
    const bool forecastQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(forecast\\w*|predict\\w*|projection|project(ed)?|expected?|estimate\\w*|extrapolat\\w*|will be|going to be|next (\\d+ |two |three |four |six |twelve )?(month|months|quarter|quarters|year|years|week|weeks))\\b")));
    const bool corrQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(correlat\\w*|relationship|related|relation|affects?|impacts?|influences?|depends? on|connected|linked)\\b")));
    const bool outlierQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(outliers?|anomal\\w*|unusual|abnormal|strange|odd|suspicious|extreme|irregular|exceptional)\\b")));
    const bool statsQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(statistics|stats|describe|distribution|spread|deviation|std|stdev|variance|percentiles?|quartiles?|range)\\b")));
    const bool shareQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(share|percent|percentage|proportion|contribution|contributes?|portion|ratio)\\b|%")));
    const bool listQ = lowerQ.contains(QRegularExpression(QStringLiteral("^\\s*(show|list|display|give|get|find|print|see|view|which|what)\\b|\\b(show|list|display) (me )?(all |the )?")));
    const bool compareQ = lowerQ.contains(QRegularExpression(QStringLiteral("\\b(compare|comparison|versus|vs|against|compared)\\b")));
    bool ranked = false, desc = true;
    for (int i = 0; i < n; ++i) {
        if (descWords().contains(w(i)) && !(w(i) == QLatin1String("more") && (w(i + 1) == QLatin1String("than"))) && w(i) != QLatin1String("max")) { ranked = true; desc = true; break; }
        if (ascWords().contains(w(i)) && !((w(i) == QLatin1String("less") || w(i) == QLatin1String("fewer")) && w(i + 1) == QLatin1String("than")) && w(i) != QLatin1String("min")) { ranked = true; desc = false; break; }
    }
    if (w(0) == QLatin1String("top") || w(0) == QLatin1String("bottom")) { ranked = true; desc = w(0) == QLatin1String("top"); }
    int limit = 0;
    for (int i = 0; i < n; ++i) {
        const bool rankWord = w(i) == QLatin1String("top") || w(i) == QLatin1String("bottom") || w(i) == QLatin1String("first") || w(i) == QLatin1String("best")
                              || w(i) == QLatin1String("worst") || w(i) == QLatin1String("last") || w(i) == QLatin1String("highest") || w(i) == QLatin1String("lowest");
        if (!rankWord) continue;
        int v = -1;
        if (i + 1 < n && toks.at(i + 1).num && toks.at(i + 1).v >= 1 && toks.at(i + 1).v <= 1000) { v = int(toks.at(i + 1).v); toks[i + 1].used = true; }
        else if (i + 1 < n && wordNumber(w(i + 1)) > 0) v = wordNumber(w(i + 1));
        else if (i > 0 && toks.at(i - 1).num && toks.at(i - 1).v >= 1 && toks.at(i - 1).v <= 1000) { v = int(toks.at(i - 1).v); toks[i - 1].used = true; }
        else if (i > 0 && wordNumber(w(i - 1)) > 0) v = wordNumber(w(i - 1));
        if (v > 0 && !(w(i) == QLatin1String("last") && (w(i + 2).startsWith(QLatin1String("month")) || w(i + 2).startsWith(QLatin1String("day"))
                                                         || w(i + 2).startsWith(QLatin1String("week")) || w(i + 2).startsWith(QLatin1String("year"))
                                                         || w(i + 2).startsWith(QLatin1String("quarter"))))) {
            limit = v;
            ranked = true;
            desc = !(w(i) == QLatin1String("bottom") || w(i) == QLatin1String("worst") || w(i) == QLatin1String("lowest"));
        }
    }
    if (has("top") && limit == 0 && !lowerQ.contains(QRegularExpression(QStringLiteral("\\bon top\\b")))) { ranked = true; desc = true; }

    // ---- grain words ("monthly", "per month", "which month")
    QString grain;
    bool grainRanked = false;
    {
        struct G { const char *word; const char *grain; };
        static const G gs[] = {{"monthly", "month"}, {"month", "month"}, {"months", "month"}, {"yearly", "year"}, {"annual", "year"}, {"annually", "year"},
                               {"year", "year"}, {"years", "year"}, {"quarterly", "quarter"}, {"quarter", "quarter"}, {"quarters", "quarter"},
                               {"weekly", "week"}, {"week", "week"}, {"weeks", "week"}, {"daily", "day"}, {"day", "day"}, {"days", "day"},
                               {"weekday", "weekday"}, {"weekdays", "weekday"}, {0, 0}};
        for (int i = 0; i < n && grain.isEmpty(); ++i) {
            for (int g = 0; gs[g].word; ++g) {
                if (w(i) != QLatin1String(gs[g].word)) continue;
                const QString gw = QLatin1String(gs[g].word);
                const bool adjective = gw.endsWith(QLatin1String("ly")) || gw == QLatin1String("annual");
                const QString b1 = w(i - 1), b2 = w(i - 2);
                const bool relative = b1 == QLatin1String("last") || b1 == QLatin1String("this") || b1 == QLatin1String("next") || b1 == QLatin1String("past")
                                      || b1 == QLatin1String("previous") || b1 == QLatin1String("current") || (i > 0 && (toks.at(i - 1).num || wordNumber(b1) > 0));
                if (relative && !adjective) continue;
                if (b1 == QLatin1String("of") && b2 == QLatin1String("day") ) { grain = QStringLiteral("weekday"); break; }
                if (gw == QLatin1String("day") && w(i + 1) == QLatin1String("of") && w(i + 2) == QLatin1String("week")) { grain = QStringLiteral("weekday"); break; }
                const bool prep = groupPrep.contains(b1) || (b1 == QLatin1String("the") && groupPrep.contains(b2)) || b1 == QLatin1String("a")
                                  || w(i + 1) == QLatin1String("by") || w(i + 1) == QLatin1String("over") || w(i + 1) == QLatin1String("wise");
                const bool which = whichWords.contains(b1) || descWords().contains(b1) || ascWords().contains(b1)
                                   || (b1 == QLatin1String("the") && (descWords().contains(b2) || ascWords().contains(b2)));
                if (adjective || prep || which || (gw.endsWith(QLatin1Char('s')) && b1 == QLatin1String("over"))) {
                    grain = QLatin1String(gs[g].grain);
                    grainRanked = which && !adjective;
                    toks[i].used = true;
                    break;
                }
            }
        }
    }

    // "how are sales trending", "growth over time": a time series
    if (grain.isEmpty() && lowerQ.contains(QRegularExpression(QStringLiteral("\\b(trend\\w*|over time|growth|growing|developing|evolv\\w*|progress\\w*)\\b"))))
        grain = QStringLiteral("month");

    // ---- filters: values, numbers, dates
    QList<SmFilter> filters;
    QSet<int> labelMentions;   // column names used as the label of a value ("region east")
    QHash<QString, QStringList> inValues, notValues;
    QStringList valueOrder;
    for (int mi = 0; mi < ms.size(); ++mi) {
        const Mention &m = ms.at(mi);
        const Val v = mval(m);
        if (v.table.isEmpty()) continue;
        // a value that is also a column name the user meant as a column ("show the category of ...") stays a value only next to its column
        if (!mcol(m, QString()).isEmpty()) continue;
        const bool neg = nearAny(m.start, 3, negWords) >= 0 && !(w(m.start - 1) == QLatin1String("but") && w(m.start - 2) == QLatin1String("not"));
        if (neg) notValues[v.column] << v.value; else inValues[v.column] << v.value;
        if (!valueOrder.contains(v.column)) valueOrder << v.column;
        // its column named right next to it is just its label
        for (int d = -2; d <= 2; ++d) {
            if (d == 0) continue;
            const int o = mentionAt(d < 0 ? m.start + d : m.start + m.len - 1 + d);
            if (o >= 0 && o != mi && mcol(ms.at(o), QString()) == v.column) labelMentions.insert(o);
        }
    }
    foreach (const QString &c, valueOrder) {
        const QStringList in = inValues.value(c), out = notValues.value(c);
        QStringList lits;
        if (!in.isEmpty()) {
            foreach (const QString &v, in) lits << lit(v.toLower().simplified());
            SmFilter f;
            f.column = c;
            f.isValue = true;
            f.sql = in.size() == 1 ? QStringLiteral("LOWER(TRIM(%1)) = %2").arg(q(c), lits.first())
                                   : QStringLiteral("LOWER(TRIM(%1)) IN (%2)").arg(q(c), lits.join(QStringLiteral(", ")));
            QStringList shown;
            foreach (const QString &v, in) shown << v;
            f.values = in;
            f.text = in.size() == 1 ? QStringLiteral("%1 is %2").arg(pretty(c), shown.first())
                                    : QStringLiteral("%1 is %2").arg(pretty(c), shown.join(QStringLiteral(" or ")));
            filters << f;
        }
        if (!out.isEmpty()) {
            QStringList ol;
            foreach (const QString &v, out) ol << lit(v.toLower().simplified());
            SmFilter f;
            f.column = c;
            f.isValue = true;
            f.sql = QStringLiteral("(%1 IS NULL OR LOWER(TRIM(%1)) NOT IN (%2))").arg(q(c), ol.join(QStringLiteral(", ")));
            f.text = QStringLiteral("%1 is not %2").arg(pretty(c), out.join(QStringLiteral(" or ")));
            filters << f;
        }
    }
    // missing values: "orders without a sales rep", "rows with no sales rep", "missing sales rep"
    QSet<int> missingMentions;
    for (int mi = 0; mi < ms.size(); ++mi) {
        const Mention &m = ms.at(mi);
        const QString c = mcol(m, QString());
        if (c.isEmpty()) continue;
        int j = m.start - 1;
        if (w(j) == QLatin1String("a") || w(j) == QLatin1String("an") || w(j) == QLatin1String("the") || w(j) == QLatin1String("any")) --j;
        const QString b = w(j);
        const bool missing = b == QLatin1String("without") || b == QLatin1String("no") || b == QLatin1String("missing") || b == QLatin1String("empty")
                             || b == QLatin1String("blank") || b == QLatin1String("unknown")
                             || (w(m.start + m.len) == QLatin1String("missing") || (w(m.start + m.len) == QLatin1String("is") && w(m.start + m.len + 1) == QLatin1String("missing"))
                                 || (w(m.start + m.len) == QLatin1String("is") && (w(m.start + m.len + 1) == QLatin1String("empty") || w(m.start + m.len + 1) == QLatin1String("blank"))));
        if (!missing) continue;
        SmFilter f;
        f.column = c;
        f.sql = QStringLiteral("(%1 IS NULL OR TRIM(CAST(%1 AS TEXT)) = '')").arg(q(c));
        f.text = QStringLiteral("%1 is missing").arg(pretty(c));
        filters << f;
        missingMentions.insert(mi);
    }

    // numbers with a comparison: "amount over 500", "more than 10 units", "between 100 and 200"
    QSet<int> filterMentions;
    QString measureFromFilterHint;
    auto numColNear = [&](int opStart, int numIdx, int *mentionIdx) -> QString {
        for (int j = opStart - 1; j >= qMax(0, opStart - 4); --j) {
            const int o = mentionAt(j);
            if (o < 0) continue;
            QString c = mcol(ms.at(o), QStringLiteral("num"));
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("money")) c = moneyCol(table);
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("qty")) c = qtyCol(table);
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("price")) c = priceCol(table);
            if (!c.isEmpty()) { *mentionIdx = o; return c; }
            if (ms.at(o).synonym == QLatin1String("rows") || !mcol(ms.at(o), QStringLiteral("text")).isEmpty()) break;
        }
        for (int j = numIdx + 1; j <= qMin(n - 1, numIdx + 2); ++j) {
            const int o = mentionAt(j);
            if (o < 0) continue;
            QString c = mcol(ms.at(o), QStringLiteral("num"));
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("qty")) c = qtyCol(table);
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("money")) c = moneyCol(table);
            if (c.isEmpty() && ms.at(o).synonym == QLatin1String("price")) c = priceCol(table);
            if (!c.isEmpty()) { *mentionIdx = o; return c; }
        }
        *mentionIdx = -1;
        return QString();
    };
    struct Op { const char *words; const char *op; };
    static const Op ops[] = {{"more than", ">"}, {"greater than", ">"}, {"bigger than", ">"}, {"higher than", ">"}, {"larger than", ">"},
                             {"over", ">"}, {"above", ">"}, {"exceeding", ">"}, {"exceeds", ">"}, {"exceed", ">"}, {"at least", ">="},
                             {"minimum of", ">="}, {"no less than", ">="}, {"less than", "<"}, {"fewer than", "<"}, {"smaller than", "<"},
                             {"lower than", "<"}, {"under", "<"}, {"below", "<"}, {"at most", "<="}, {"maximum of", "<="}, {"no more than", "<="},
                             {"up to", "<="}, {"equal to", "="}, {"equals", "="}, {"exactly", "="}, {">=", ">="}, {"<=", "<="}, {">", ">"},
                             {"<", "<"}, {"=", "="}, {"!=", "<>"}, {"<>", "<>"}, {0, 0}};
    for (int i = 0; i < n; ++i) {
        if (toks.at(i).used) continue;
        QString op;
        int opLen = 0;
        bool between = false;
        if (w(i) == QLatin1String("between") && i + 3 < n && toks.at(i + 1).num && w(i + 2) == QLatin1String("and") && toks.at(i + 3).num) {
            between = true;
            opLen = 1;
        } else {
            for (int o = 0; ops[o].words; ++o) {
                const QStringList parts = QString::fromLatin1(ops[o].words).split(QLatin1Char(' '));
                bool ok = i + parts.size() < n;
                for (int k = 0; ok && k < parts.size(); ++k) if (w(i + k) != parts.at(k)) ok = false;
                if (!ok) continue;
                int ni = i + parts.size();
                if (w(ni) == QLatin1String("than") || w(ni) == QLatin1String("to")) ++ni;
                if (ni < n && toks.at(ni).num && !toks.at(ni).used) { op = QLatin1String(ops[o].op); opLen = ni - i; break; }
            }
        }
        if (op.isEmpty() && !between) continue;
        const int numIdx = i + opLen;
        int mIdx = -1;
        QString c = numColNear(i, between ? i + 3 : numIdx, &mIdx);
        if (c.isEmpty()) c = firstNumCol(table);
        if (c.isEmpty()) continue;
        if (mIdx >= 0) filterMentions.insert(mIdx);
        SmFilter f;
        f.column = c;
        if (between) {
            const double a = qMin(toks.at(i + 1).v, toks.at(i + 3).v), b = qMax(toks.at(i + 1).v, toks.at(i + 3).v);
            f.sql = QStringLiteral("%1 BETWEEN %2 AND %3").arg(q(c), QString::number(a, 'g', 15), QString::number(b, 'g', 15));
            f.text = QStringLiteral("%1 between %2 and %3").arg(pretty(c), number(a), number(b));
            toks[i + 1].used = toks[i + 3].used = true;
        } else {
            const double v = toks.at(numIdx).v;
            f.sql = QStringLiteral("%1 %2 %3").arg(q(c), op, QString::number(v, 'g', 15));
            const QString words = op == QLatin1String(">") ? QStringLiteral("over") : op == QLatin1String(">=") ? QStringLiteral("at least")
                                : op == QLatin1String("<") ? QStringLiteral("under") : op == QLatin1String("<=") ? QStringLiteral("at most")
                                : op == QLatin1String("<>") ? QStringLiteral("not") : QStringLiteral("exactly");
            f.text = QStringLiteral("%1 %2 %3").arg(pretty(c), words, number(v));
            toks[numIdx].used = true;
        }
        filters << f;
    }

    // dates: "in 2024", "in march", "march 2024", "q3", "last month", "this year", "last 3 months", "since june", "after 2024-06-01"
    const QString dc = p.dateCol;
    QSet<QString> colNamesLower;
    foreach (const Col &c, colsOf(table)) colNamesLower.insert(c.name.toLower());
    if (!dc.isEmpty()) {
        const QString d = QStringLiteral("date(%1)").arg(q(dc));
        const QString latest = maxDate(table, dc);
        const QDate maxD = QDate::fromString(latest, QStringLiteral("yyyy-MM-dd"));
        auto addRange = [&](const QDate &from, const QDate &toExcl, const QString &text) {
            SmFilter f;
            f.column = dc;
            f.sql = QStringLiteral("%1 >= '%2' AND %1 < '%3'").arg(d, from.toString(QStringLiteral("yyyy-MM-dd")), toExcl.toString(QStringLiteral("yyyy-MM-dd")));
            f.text = text;
            f.isDate = true;
            filters << f;
        };
        auto boundFilter = [&](const QString &opr, const QDate &at, const QString &text) {
            SmFilter f;
            f.column = dc;
            f.sql = QStringLiteral("%1 %2 '%3'").arg(d, opr, at.toString(QStringLiteral("yyyy-MM-dd")));
            f.text = text;
            f.isDate = true;
            filters << f;
        };
        // a point in time named after position i: returns the first day and the day after it
        auto pointAt = [&](int i, QDate *from, QDate *to, int *consumed) -> bool {
            if (i >= n) return false;
            if (toks.at(i).date) {
                const QStringList ps = toks.at(i).w.split(QLatin1Char('-'));
                if (ps.size() == 3) { *from = QDate(ps.at(0).toInt(), ps.at(1).toInt(), ps.at(2).toInt()); *to = from->addDays(1); }
                else { *from = QDate(ps.at(0).toInt(), ps.at(1).toInt(), 1); *to = from->addMonths(1); }
                *consumed = 1;
                return from->isValid();
            }
            const int mo = monthOf(w(i));
            if (mo) {
                int y = 0;
                if (i + 1 < n && toks.at(i + 1).num && toks.at(i + 1).v >= 1900 && toks.at(i + 1).v <= 2100) y = int(toks.at(i + 1).v);
                if (!y) y = maxD.isValid() ? (QDate(maxD.year(), mo, 1) <= maxD ? maxD.year() : maxD.year() - 1) : QDate::currentDate().year();
                *from = QDate(y, mo, 1);
                *to = from->addMonths(1);
                *consumed = (i + 1 < n && toks.at(i + 1).num && toks.at(i + 1).v >= 1900 && toks.at(i + 1).v <= 2100) ? 2 : 1;
                return true;
            }
            if (toks.at(i).num && toks.at(i).v >= 1900 && toks.at(i).v <= 2100 && toks.at(i).w.size() == 4) {
                *from = QDate(int(toks.at(i).v), 1, 1);
                *to = from->addYears(1);
                *consumed = 1;
                return true;
            }
            return false;
        };
        for (int i = 0; i < n; ++i) {
            if (toks.at(i).used) continue;
            const QString b = w(i);
            // after / since / before / until / from X to Y
            if (b == QLatin1String("after") || b == QLatin1String("since") || b == QLatin1String("before") || b == QLatin1String("until") || b == QLatin1String("till")) {
                QDate f1, t1;
                int used = 0;
                if (pointAt(i + 1, &f1, &t1, &used)) {
                    const bool after = b == QLatin1String("after") || b == QLatin1String("since");
                    if (b == QLatin1String("after")) boundFilter(QStringLiteral(">="), t1, QStringLiteral("after %1").arg(f1.toString(used == 1 && toks.at(i + 1).date && toks.at(i + 1).w.size() > 7 ? QStringLiteral("yyyy-MM-dd") : QStringLiteral("MMMM yyyy"))));
                    else if (after) boundFilter(QStringLiteral(">="), f1, QStringLiteral("since %1").arg(f1.toString(QStringLiteral("yyyy-MM-dd"))));
                    else if (b == QLatin1String("before")) boundFilter(QStringLiteral("<"), f1, QStringLiteral("before %1").arg(f1.toString(QStringLiteral("yyyy-MM-dd"))));
                    else boundFilter(QStringLiteral("<"), t1, QStringLiteral("until %1").arg(t1.addDays(-1).toString(QStringLiteral("yyyy-MM-dd"))));
                    for (int k = 0; k <= used; ++k) toks[i + k].used = true;
                    continue;
                }
            }
            if ((b == QLatin1String("from") || b == QLatin1String("between")) && i + 1 < n) {
                QDate f1, t1, f2, t2;
                int u1 = 0, u2 = 0;
                if (pointAt(i + 1, &f1, &t1, &u1) && (w(i + 1 + u1) == QLatin1String("to") || w(i + 1 + u1) == QLatin1String("and") || w(i + 1 + u1) == QLatin1String("until"))
                    && pointAt(i + 2 + u1, &f2, &t2, &u2)) {
                    addRange(f1, t2, QStringLiteral("from %1 to %2").arg(f1.toString(QStringLiteral("yyyy-MM-dd")), t2.addDays(-1).toString(QStringLiteral("yyyy-MM-dd"))));
                    for (int k = 0; k < 2 + u1 + u2; ++k) toks[i + k].used = true;
                    continue;
                }
            }
            // relative to the latest date in the data
            if ((b == QLatin1String("last") || b == QLatin1String("past") || b == QLatin1String("this") || b == QLatin1String("previous")
                 || b == QLatin1String("current") || b == QLatin1String("latest")) && maxD.isValid()) {
                int k = i + 1, count = 1;
                if (k < n && toks.at(k).num) { count = qMax(1, int(toks.at(k).v)); ++k; }
                else if (k < n && wordNumber(w(k)) > 0) { count = wordNumber(w(k)); ++k; }
                const QString unit = singular(w(k));
                const bool thisOne = b == QLatin1String("this") || b == QLatin1String("current") || b == QLatin1String("latest");
                QDate from, to;
                QString text;
                if (unit == QLatin1String("month")) {
                    const QDate cur(maxD.year(), maxD.month(), 1);
                    if (thisOne) { from = cur; to = cur.addMonths(1); text = cur.toString(QStringLiteral("MMMM yyyy")); }
                    else if (count == 1 && b == QLatin1String("last") && k == i + 1) { from = cur; to = cur.addMonths(1); text = QStringLiteral("the latest month in the data (%1)").arg(cur.toString(QStringLiteral("MMMM yyyy"))); }
                    else { from = cur.addMonths(-(count - 1)); to = cur.addMonths(1); text = QStringLiteral("the last %1 months of the data (%2 to %3)").arg(count).arg(from.toString(QStringLiteral("yyyy-MM")), cur.toString(QStringLiteral("yyyy-MM"))); }
                } else if (unit == QLatin1String("year")) {
                    const QDate cur(maxD.year(), 1, 1);
                    if (count == 1) { from = cur; to = cur.addYears(1); text = QString::number(maxD.year()); }
                    else { from = maxD.addYears(-count).addDays(1); to = maxD.addDays(1); text = QStringLiteral("the last %1 years of the data").arg(count); }
                } else if (unit == QLatin1String("quarter")) {
                    const QDate cur(maxD.year(), (maxD.month() - 1) / 3 * 3 + 1, 1);
                    from = cur.addMonths(-3 * (count - 1));
                    to = cur.addMonths(3);
                    text = count == 1 ? QStringLiteral("the latest quarter in the data (%1 Q%2)").arg(cur.year()).arg((cur.month() + 2) / 3)
                                      : QStringLiteral("the last %1 quarters of the data").arg(count);
                } else if (unit == QLatin1String("week")) {
                    from = maxD.addDays(-7 * count + 1);
                    to = maxD.addDays(1);
                    text = QStringLiteral("the last %1 week(s) of the data").arg(count);
                } else if (unit == QLatin1String("day")) {
                    from = maxD.addDays(-count + 1);
                    to = maxD.addDays(1);
                    text = QStringLiteral("the last %1 day(s) of the data").arg(count);
                }
                if (from.isValid()) {
                    addRange(from, to, text);
                    for (int j = i; j <= k && j < n; ++j) toks[j].used = true;
                    continue;
                }
            }
            // quarter "q3" (when the table has no column of that name), "first half"
            if (b.size() == 2 && b.at(0) == QLatin1Char('q') && b.at(1) >= QLatin1Char('1') && b.at(1) <= QLatin1Char('4') && !colNamesLower.contains(b)) {
                const int qn = b.at(1).digitValue();
                int y = 0, used = 1;
                if (i + 1 < n && toks.at(i + 1).num && toks.at(i + 1).v >= 1900 && toks.at(i + 1).v <= 2100) { y = int(toks.at(i + 1).v); used = 2; }
                if (i > 0 && toks.at(i - 1).num && toks.at(i - 1).v >= 1900 && toks.at(i - 1).v <= 2100 && !toks.at(i - 1).used) { y = int(toks.at(i - 1).v); toks[i - 1].used = true; }
                if (y) addRange(QDate(y, 3 * qn - 2, 1), QDate(y, 3 * qn - 2, 1).addMonths(3), QStringLiteral("Q%1 %2").arg(qn).arg(y));
                else {
                    SmFilter f;
                    f.column = dc;
                    f.sql = QStringLiteral("(CAST(strftime('%m', %1) AS INTEGER) + 2) / 3 = %2").arg(q(dc)).arg(qn);
                    f.text = QStringLiteral("Q%1").arg(qn);
                    f.isDate = true;
                    filters << f;
                }
                for (int j = i; j < i + used; ++j) toks[j].used = true;
                continue;
            }
            QDate f1, t1;
            int used = 0;
            if (pointAt(i, &f1, &t1, &used)) {
                // a year next to "top"/a comparison was handled already; a month name needs a date context
                if (toks.at(i).num && (owner.value(i, -1) >= 0)) continue;
                QString text;
                if (toks.at(i).date) text = toks.at(i).w;
                else if (monthOf(w(i))) text = f1.toString(QStringLiteral("MMMM yyyy"));
                else text = QString::number(f1.year());
                // "march" with no year in a multi-year table: every March
                if (monthOf(w(i)) && used == 1 && maxD.isValid()) {
                    const QString minD = m_db->scalar(QStringLiteral("SELECT MIN(date(%1)) FROM %2").arg(q(dc), q(table))).toString();
                    if (!minD.isEmpty() && minD.left(4) != latest.left(4)) {
                        SmFilter f;
                        f.column = dc;
                        f.sql = QStringLiteral("strftime('%m', %1) = '%2'").arg(q(dc)).arg(monthOf(w(i)), 2, 10, QLatin1Char('0'));
                        f.text = QStringLiteral("%1 (every year)").arg(QDate(2000, monthOf(w(i)), 1).toString(QStringLiteral("MMMM")));
                        f.isDate = true;
                        filters << f;
                        toks[i].used = true;
                        continue;
                    }
                }
                addRange(f1, t1, text);
                for (int j = i; j < i + used; ++j) toks[j].used = true;
            }
        }
    }

    // ---- the number to compute (measure) and what to group by
    QString measure, measure2, group, countTarget;
    bool measureExplicit = false, groupExplicit = false, whichGroup = false, distinctList = false;
    QString entity;
    for (int mi = 0; mi < ms.size(); ++mi) {
        const Mention &m = ms.at(mi);
        if (filterMentions.contains(mi) || missingMentions.contains(mi)) continue;
        if (m.tables.contains(table)) { if (entity.isEmpty() && m.synonym != QLatin1String("money")) entity = m.text; continue; }   // "customers" = the rows of Customers
        const QString numC = mcol(m, QStringLiteral("num"));
        if (!numC.isEmpty() && !col(table, numC).id) {
            if (measure.isEmpty()) { measure = numC; measureExplicit = true; }
            else if (measure2.isEmpty() && numC != measure) measure2 = numC;
            continue;
        }
        const QString textC = mcol(m, QStringLiteral("text"));
        const QString dateC = mcol(m, QStringLiteral("date"));
        if (!textC.isEmpty() && !labelMentions.contains(mi) && mval(m).table.isEmpty()) {
            const QString b1 = w(m.start - 1), b2 = w(m.start - 2), a1 = w(m.start + m.len);
            const bool prep = groupPrep.contains(b1) || ((b1 == QLatin1String("the") || b1 == QLatin1String("each") || b1 == QLatin1String("every")) && groupPrep.contains(b2))
                              || a1 == QLatin1String("wise") || (b1 == QLatin1String("each") || b1 == QLatin1String("every"));
            const bool which = whichWords.contains(b1) || (b1 == QLatin1String("the") && (whichWords.contains(b2) || descWords().contains(b2) || ascWords().contains(b2)))
                               || descWords().contains(b1) || ascWords().contains(b1) || (m.start > 0 && toks.at(m.start - 1).num) || b1 == QLatin1String("top") || b1 == QLatin1String("bottom");
            const bool howMany = (b1 == QLatin1String("many") && b2 == QLatin1String("how")) || (b1 == QLatin1String("of") && b2 == QLatin1String("number"))
                                 || ((b1 == QLatin1String("different") || b1 == QLatin1String("unique") || b1 == QLatin1String("distinct"))
                                     && (w(m.start - 3) == QLatin1String("how") || b2 == QLatin1String("of") || b2 == QLatin1String("many")));
            if (howMany && m.tables.contains(table)) { if (entity.isEmpty()) entity = m.text; continue; }   // "how many customers" in Customers: its rows
            if (howMany && countTarget.isEmpty()) { countTarget = textC; continue; }
            if (group.isEmpty() && (prep || which)) { group = textC; groupExplicit = prep; whichGroup = which && !prep; continue; }
            if (group.isEmpty() && !whichGroup) {
                // "list the products", "what products are there", "products in the east"
                if (listQ || distinctWord) { group = textC; distinctList = true; continue; }
                // "sales by region" handled above; "region totals", "amount per region" too. A bare column name next to a
                // number word is still a grouping: "region sales", "product revenue"
                group = textC;
                groupExplicit = false;
            }
        } else if (!dateC.isEmpty() && grain.isEmpty()) {
            const QString b1 = w(m.start - 1);
            if (groupPrep.contains(b1)) grain = QStringLiteral("day");
        }
        if (m.synonym == QLatin1String("rows") && entity.isEmpty()) entity = m.text;
    }
    // measure from words: "revenue" / "units" / "price"
    QString synMeasure;
    for (int mi = 0; mi < ms.size() && synMeasure.isEmpty(); ++mi) {
        const Mention &m = ms.at(mi);
        if (filterMentions.contains(mi)) continue;
        if (m.synonym == QLatin1String("qty") && !qtyCol(table).isEmpty()) synMeasure = qtyCol(table);
        else if (m.synonym == QLatin1String("price") && !priceCol(table).isEmpty()) synMeasure = priceCol(table);
    }
    for (int mi = 0; mi < ms.size() && synMeasure.isEmpty(); ++mi) {
        const Mention &m = ms.at(mi);
        if (filterMentions.contains(mi)) continue;
        if (m.synonym == QLatin1String("money") && !moneyCol(table).isEmpty()) {
            // "how many sales" counts rows; "orders" is a count too
            if (m.text == QLatin1String("sales") && wantCount && !measureExplicit) { if (entity.isEmpty()) entity = QStringLiteral("sales"); continue; }
            if ((m.text == QLatin1String("sales") || m.text == QLatin1String("sale")) && m.tables.contains(table) && !agg.isEmpty() && false) continue;
            synMeasure = moneyCol(table);
        }
    }
    // "most popular product": the one sold most often (units when there are any, else orders)
    if (synMeasure.isEmpty() && measure.isEmpty() && lowerQ.contains(QRegularExpression(QStringLiteral("\\b(popular|frequent\\w*|common|often)\\b")))) {
        if (!qtyCol(table).isEmpty()) synMeasure = qtyCol(table);
        else if (entity.isEmpty()) entity = QStringLiteral("rows");
    }
    if (measure.isEmpty() && !synMeasure.isEmpty()) measure = synMeasure, measureExplicit = true;
    else if (!measure.isEmpty() && !synMeasure.isEmpty() && synMeasure != measure && corrQ && measure2.isEmpty()) measure2 = synMeasure;
    if (!measure.isEmpty() && col(table, measure).qty && entity.isEmpty() && agg.isEmpty()) agg = QStringLiteral("SUM");

    // a word for a number the data does not have: "profit margin", "cost"
    QStringList unknownMeasures;
    for (int i = 0; i < n; ++i) {
        if (owner.at(i) >= 0 || toks.at(i).num) continue;
        if (missingMeasureWords().contains(w(i)) || missingMeasureWords().contains(singular(w(i)))) unknownMeasures << w(i);
    }

    // ---- names the data does not have: "how many customers" or "average credit limit" when no table has them
    {
        static const QSet<QString> entityWords = QSet<QString>() << "customer" << "product" << "region" << "category" << "client" << "employee"
                                                                 << "supplier" << "city" << "country" << "store" << "department";
        auto unknownAt = [&](int i) {
            return i >= 0 && i < n && owner.at(i) < 0 && !toks.at(i).num && !toks.at(i).date && !toks.at(i).used && toks.at(i).w.size() > 2
                   && !m_protect.contains(toks.at(i).w)
                   && ((!isKeyword(toks.at(i).w) && !isKeyword(singular(toks.at(i).w)))   // a word nobody knows
                       || entityWords.contains(singular(toks.at(i).w)));                  // or a thing this data does not have
        };
        static const QSet<QString> stopAt = QSet<QString>() << "in" << "are" << "is" << "were" << "was" << "did" << "do" << "does" << "have"
                                                            << "has" << "with" << "for" << "by" << "per" << "from" << "at" << "on" << "there"
                                                            << "sold" << "of" << "where" << "who" << "that" << "which" << "than" << "over" << "under";
        static const QSet<QString> lead = QSet<QString>() << "average" << "avg" << "mean" << "median" << "total" << "sum" << "maximum" << "max"
                                                          << "minimum" << "min" << "highest" << "lowest";
        QStringList unknown;
        for (int i = 0; i < n && unknown.isEmpty(); ++i) {
            int j = -1;
            if (w(i) == QLatin1String("many") && w(i - 1) == QLatin1String("how")) j = i + 1;
            else if (w(i) == QLatin1String("of") && w(i - 1) == QLatin1String("number")) j = i + 1;
            else if (lead.contains(w(i))) j = i + 1;
            if (j < 0) continue;
            QStringList phrase;
            bool grounded = false;
            for (int k = j; k < n && k < j + 4 && !stopAt.contains(w(k)); ++k) {
                if (w(k) == QLatin1String("the") || w(k) == QLatin1String("different") || w(k) == QLatin1String("unique") || w(k) == QLatin1String("distinct")) continue;
                if (owner.at(k) >= 0 || rowWords().contains(w(k)) || toks.at(k).used || toks.at(k).num) { grounded = true; break; }
                if (unknownAt(k)) phrase << w(k);
                else break;
            }
            if (!grounded && !phrase.isEmpty()) unknown = phrase;
        }
        if (!unknown.isEmpty()) {
            QStringList nums, texts;
            foreach (const Col &c, colsOf(table)) {
                if (c.kind == QLatin1String("num") && !c.id) nums << pretty(c.name);
                else if (c.kind == QLatin1String("text")) texts << pretty(c.name);
            }
            p.kind = QStringLiteral("unanswerable");
            p.reason = QStringLiteral("The data this assistant can use (tables: %1) has nothing called \"%2\", so this cannot be answered without guessing. "
                                      "%3 has the columns %4.")
                           .arg(m_cat.tables.join(QStringLiteral(", ")), unknown.join(QLatin1Char(' ')), table,
                                (QStringList() << texts << nums).join(QStringLiteral(", ")));
            return p;
        }
    }

    // ---- what kind of answer
    if (measureExplicit) p.explicitParts << QStringLiteral("measure");
    if (!agg.isEmpty() || wantCount || explicitMinMax) p.explicitParts << QStringLiteral("agg");
    if (!group.isEmpty() || !countTarget.isEmpty()) p.explicitParts << QStringLiteral("group");
    if (!grain.isEmpty()) p.explicitParts << QStringLiteral("grain");
    if (namedTable) p.explicitParts << QStringLiteral("table");
    if (ranked || grainRanked) p.explicitParts << QStringLiteral("rank");
    if (forecastQ || corrQ || outlierQ || statsQ) p.explicitParts << QStringLiteral("special");
    p.ranked = ranked || grainRanked;
    p.desc = desc;
    p.limit = limit;
    p.share = shareQ;
    p.entity = entity.isEmpty() ? QStringLiteral("rows") : entity;
    p.filters = filters;
    p.grain = grain;
    p.group = group;
    if (!unknownMeasures.isEmpty() && (measure.isEmpty() || !measureExplicit || unknownMeasures.size() >= 1)) {
        QStringList nums;
        foreach (const Col &c, colsOf(table)) if (c.kind == QLatin1String("num") && !c.id) nums << pretty(c.name);
        bool anyTable = false;
        foreach (const QString &t, m_cat.tables)
            foreach (const Col &c, colsOf(t)) foreach (const QString &u, unknownMeasures) if (c.phrase.contains(u)) anyTable = true;
        if (!anyTable) {
            p.kind = QStringLiteral("unanswerable");
            p.reason = QStringLiteral("The data has no column for \"%1\", so it cannot be worked out without guessing. The number columns of %2 are: %3.")
                           .arg(unknownMeasures.join(QLatin1Char(' ')), table, nums.isEmpty() ? QStringLiteral("none") : nums.join(QStringLiteral(", ")));
            return p;
        }
    }
    if (corrQ && (!measure2.isEmpty() || !measure.isEmpty())) {
        p.kind = QStringLiteral("correlation");
        p.measure = measure;
        p.measure2 = measure2;
        return p;
    }
    if (forecastQ) {
        p.kind = QStringLiteral("forecast");
        p.measure = measure.isEmpty() ? (wantCount ? QString() : firstNumCol(table)) : measure;
        p.agg = p.measure.isEmpty() ? QStringLiteral("COUNT") : (agg == QLatin1String("AVG") ? agg : QStringLiteral("SUM"));
        if (p.grain.isEmpty() || p.grain == QLatin1String("weekday")) p.grain = QStringLiteral("month");
        static const QRegularExpression horizonRe(QStringLiteral("next (\\d+|two|three|four|five|six|twelve) "));
        QRegularExpressionMatch hm = horizonRe.match(lowerQ);
        if (hm.hasMatch()) {
            bool ok = false;
            int h = hm.captured(1).toInt(&ok);
            if (!ok) h = wordNumber(hm.captured(1));
            p.horizon = qBound(1, h, 24);
        } else if (lowerQ.contains(QRegularExpression(QStringLiteral("next (month|quarter|year|week)\\b")))) p.horizon = 1;
        return p;
    }
    if (outlierQ) {
        p.kind = QStringLiteral("outliers");
        p.measure = measure.isEmpty() ? firstNumCol(table) : measure;
        return p;
    }
    if (statsQ && !measure.isEmpty()) {
        p.kind = QStringLiteral("stats");
        p.measure = measure;
        return p;
    }
    // counting
    if (wantCount && countTarget.isEmpty() && !group.isEmpty() && !groupExplicit && !whichGroup && distinctWord) { countTarget = group; group.clear(); }
    if (wantCount && countTarget.isEmpty() && !group.isEmpty() && !groupExplicit && !whichGroup && !distinctList) {
        // "how many customers" where Customer is a column: different values
        const int at = lowerQ.indexOf(QStringLiteral("how many"));
        if (at >= 0 && entity == QLatin1String("") ) { countTarget = group; group.clear(); }
    }
    if (!countTarget.isEmpty() && group.isEmpty() && grain.isEmpty()) {
        p.kind = QStringLiteral("count");
        p.agg = QStringLiteral("COUNTD");
        p.countTarget = countTarget;
        return p;
    }
    if (distinctList && !wantCount && measure.isEmpty() && agg.isEmpty() && !ranked) {
        p.kind = QStringLiteral("distinct");
        p.group = group;
        return p;
    }
    if (wantCount && measureExplicit && !measure.isEmpty() && rowWords().contains(col(table, measure).phrase)) {
        // "how many orders" in a table that has an Orders count column: add the counts up
        p.agg = QStringLiteral("SUM");
        p.measure = measure;
        p.kind = group.isEmpty() ? QStringLiteral("value") : QStringLiteral("group");
        return p;
    }
    if (wantCount) {
        p.agg = QStringLiteral("COUNT");
        p.measure.clear();
        if (!group.isEmpty()) { p.kind = QStringLiteral("group"); p.group = group; return p; }
        if (!grain.isEmpty() && !dc.isEmpty()) { p.kind = QStringLiteral("series"); return p; }
        p.kind = QStringLiteral("value");
        return p;
    }
    // aggregation
    if (agg.isEmpty() && explicitMinMax) {
        agg = (has("max") || has("maximum")) ? QStringLiteral("MAX") : QStringLiteral("MIN");
    }
    const bool entityRows = !entity.isEmpty() && entity != QLatin1String("sales") && entity != QLatin1String("sale");
    if (measure.isEmpty()) {
        if (agg == QLatin1String("SUM") || agg == QLatin1String("AVG") || agg == QLatin1String("MEDIAN") || agg == QLatin1String("MAX") || agg == QLatin1String("MIN")
            || !group.isEmpty() || !grain.isEmpty() || ranked || compareQ || shareQ) {
            if (entityRows && agg.isEmpty() && (!group.isEmpty() || !grain.isEmpty())) { agg = QStringLiteral("COUNT"); }
            else measure = firstNumCol(table);
        }
    }
    const bool aggExplicit = !agg.isEmpty();
    if (agg.isEmpty() && !measure.isEmpty() && ranked && group.isEmpty() && grain.isEmpty()) agg = desc ? QStringLiteral("MAX") : QStringLiteral("MIN");
    if (agg.isEmpty() && !measure.isEmpty()) agg = col(table, measure).price ? QStringLiteral("AVG") : QStringLiteral("SUM");
    if (agg.isEmpty() && entityRows && (!group.isEmpty() || !grain.isEmpty())) agg = QStringLiteral("COUNT");
    p.agg = agg;
    p.measure = agg == QLatin1String("COUNT") ? QString() : measure;
    // "compare east and west": one row per value
    if (group.isEmpty() && grain.isEmpty() && (compareQ || lowerQ.contains(QRegularExpression(QStringLiteral("\\b(each|both|respectively|separately)\\b")))))
        foreach (const QString &c, valueOrder)
            if (inValues.value(c).size() >= 2) { group = c; p.group = c; p.explicitParts << QStringLiteral("group"); break; }
    if (p.agg.isEmpty() && !group.isEmpty() && p.measure.isEmpty() && !entityRows) { p.measure = firstNumCol(table); p.agg = p.measure.isEmpty() ? QStringLiteral("COUNT") : QStringLiteral("SUM"); }
    // a "which ... most" question needs something to rank by
    if (!group.isEmpty()) {
        if (p.agg.isEmpty()) { p.agg = QStringLiteral("COUNT"); }
        p.kind = QStringLiteral("group");
        return p;
    }
    if (!grain.isEmpty() && !dc.isEmpty()) {
        if (p.agg.isEmpty()) p.agg = QStringLiteral("COUNT");
        p.kind = QStringLiteral("series");
        return p;
    }
    if (!grain.isEmpty() && dc.isEmpty()) {
        p.kind = QStringLiteral("unanswerable");
        p.reason = QStringLiteral("%1 has no date column, so it cannot be split by %2.").arg(table, grain);
        return p;
    }
    // "the biggest order", "top 10 orders", "the cheapest product"
    if (ranked && !p.measure.isEmpty() && !explicitMinMax && !aggExplicit && (entityRows || listQ || limit > 0)) {
        p.kind = QStringLiteral("toprow");
        p.limit = limit > 0 ? limit : 5;
        return p;
    }

    if (!p.measure.isEmpty()) { p.kind = QStringLiteral("value"); return p; }
    // only filters: "show orders in the east over 3000", "electronics in north"
    if (!filters.isEmpty() || (namedTable && listQ)) {
        p.kind = (listQ || !entity.isEmpty() || namedTable) ? QStringLiteral("list") : QStringLiteral("value");
        if (p.kind == QLatin1String("value")) { p.agg = QStringLiteral("COUNT"); }
        return p;
    }
    if (namedTable) { p.kind = QStringLiteral("value"); p.agg = QStringLiteral("COUNT"); return p; }
    if (!entity.isEmpty() && entity != QLatin1String("sales")) { p.kind = QStringLiteral("value"); p.agg = QStringLiteral("COUNT"); return p; }
    // nothing understood
    const bool grounded = !ms.isEmpty();
    p.kind = grounded ? QStringLiteral("clarify") : QStringLiteral("offtopic");
    p.reason = grounded ? QStringLiteral("I found %1 in the question but not what to work out.").arg(ms.first().text) : QString();
    return p;
}

// ---------------------------------------------------------------- follow-up questions

SmPlan SmartEngine::plan(const QString &question, const SmPlan *previous)
{
    SmPlan p = planOne(question);
    if (!previous || !previous->valid()) return p;
    static const QSet<QString> mergeable = QSet<QString>() << "value" << "group" << "series" << "list" << "toprow" << "count" << "distinct";
    if (!mergeable.contains(previous->kind)) return p;
    if (p.kind == QLatin1String("unanswerable") || p.kind == QLatin1String("offtopic")) return p;
    const QString lower = fixKeywords(question, 0, m_protect).toLower().simplified();
    static const QRegularExpression cueRe(QStringLiteral("^(and|what about|how about|same|now|only|just|also|but|instead|then|what if|ok|okay|and for|and in)\\b"));
    const bool cue = cueRe.match(lower).hasMatch();
    const bool fresh = p.explicitParts.contains(QStringLiteral("measure")) || p.explicitParts.contains(QStringLiteral("agg"))
                       || p.explicitParts.contains(QStringLiteral("special"));
    Q_UNUSED(fresh);
    if (!cue && p.kind != QLatin1String("clarify")) return p;
    if (p.explicitParts.contains(QStringLiteral("table")) && p.table != previous->table) return p;
    // the new filters must belong to the previous table
    foreach (const SmFilter &f, p.filters) if (!f.column.isEmpty() && col(previous->table, f.column).name.isEmpty()) return p;
    if (p.table != previous->table && p.filters.isEmpty() && !cue) return p;
    SmPlan m = *previous;
    m.followUp = true;
    m.explicitParts = p.explicitParts;
    foreach (const SmFilter &f, p.filters) {
        for (int i = m.filters.size() - 1; i >= 0; --i)
            if (m.filters.at(i).column == f.column) m.filters.removeAt(i);
        m.filters << f;
    }
    if (p.explicitParts.contains(QStringLiteral("group")) && !p.group.isEmpty()) {
        m.group = p.group;
        m.grain.clear();
        m.kind = QStringLiteral("group");
        if (m.agg.isEmpty()) m.agg = QStringLiteral("SUM");
    } else if (p.explicitParts.contains(QStringLiteral("grain")) && !p.grain.isEmpty()) {
        m.grain = p.grain;
        m.group.clear();
        m.kind = QStringLiteral("series");
    }
    if (p.explicitParts.contains(QStringLiteral("measure")) && !p.measure.isEmpty()) {
        m.measure = p.measure;
        if (m.agg == QLatin1String("COUNT") || m.agg == QLatin1String("COUNTD")) m.agg = p.agg.isEmpty() ? QStringLiteral("SUM") : p.agg;
        if (m.kind == QLatin1String("count") || m.kind == QLatin1String("list") || m.kind == QLatin1String("distinct")) m.kind = m.group.isEmpty() ? QStringLiteral("value") : QStringLiteral("group");
    }
    if (p.explicitParts.contains(QStringLiteral("agg")) && !p.agg.isEmpty()) {
        m.agg = p.agg;
        if (m.agg == QLatin1String("COUNT")) m.measure.clear();
    }
    if (p.explicitParts.contains(QStringLiteral("rank"))) { m.ranked = p.ranked; m.desc = p.desc; if (p.limit) m.limit = p.limit; }
    return m;
}

// ---------------------------------------------------------------- SQL

QString SmartEngine::whereSql(const SmPlan &p, const QString &extra) const
{
    QStringList c;
    foreach (const SmFilter &f, p.filters) c << QLatin1Char('(') + f.sql + QLatin1Char(')');
    if (!extra.isEmpty()) c << QLatin1Char('(') + extra + QLatin1Char(')');
    return c.isEmpty() ? QString() : QStringLiteral(" WHERE ") + c.join(QStringLiteral(" AND "));
}

QString SmartEngine::groupExpr(const SmPlan &p) const
{
    if (!p.group.isEmpty()) return QStringLiteral("TRIM(%1)").arg(q(p.group));
    const QString d = q(p.dateCol);
    if (p.grain == QLatin1String("year")) return QStringLiteral("strftime('%Y', %1)").arg(d);
    if (p.grain == QLatin1String("quarter")) return QStringLiteral("strftime('%Y', %1) || '-Q' || ((CAST(strftime('%m', %1) AS INTEGER) + 2) / 3)").arg(d);
    if (p.grain == QLatin1String("week")) return QStringLiteral("strftime('%Y-W%W', %1)").arg(d);
    if (p.grain == QLatin1String("day")) return QStringLiteral("date(%1)").arg(d);
    if (p.grain == QLatin1String("weekday"))
        return QStringLiteral("CASE CAST(strftime('%w', %1) AS INTEGER) WHEN 0 THEN 'Sunday' WHEN 1 THEN 'Monday' WHEN 2 THEN 'Tuesday' WHEN 3 THEN "
                              "'Wednesday' WHEN 4 THEN 'Thursday' WHEN 5 THEN 'Friday' ELSE 'Saturday' END").arg(d);
    return QStringLiteral("strftime('%Y-%m', %1)").arg(d);
}

QString SmartEngine::aggExpr(const SmPlan &p) const
{
    const QString m = q(p.measure);
    if (p.agg == QLatin1String("COUNT") || p.measure.isEmpty()) return QStringLiteral("COUNT(*)");
    if (p.agg == QLatin1String("AVG")) return QStringLiteral("ROUND(AVG(%1), 2)").arg(m);
    if (p.agg == QLatin1String("MAX")) return QStringLiteral("MAX(%1)").arg(m);
    if (p.agg == QLatin1String("MIN")) return QStringLiteral("MIN(%1)").arg(m);
    return QStringLiteral("ROUND(SUM(%1), 2)").arg(m);
}

QString SmartEngine::measureLabel(const SmPlan &p) const
{
    if (p.agg == QLatin1String("COUNT") || p.measure.isEmpty()) {
        QString e = p.entity.isEmpty() || p.entity == QLatin1String("row") ? QStringLiteral("rows") : p.entity;
        if (e == QLatin1String("sales")) e = QStringLiteral("sales");
        if (!e.endsWith(QLatin1Char('s'))) e += QLatin1Char('s');
        return QStringLiteral("Number of %1").arg(e);
    }
    const QString m = pretty(p.measure);
    if (p.agg == QLatin1String("AVG")) return QStringLiteral("Average %1").arg(m);
    if (p.agg == QLatin1String("MAX")) return QStringLiteral("Highest %1").arg(m);
    if (p.agg == QLatin1String("MIN")) return QStringLiteral("Lowest %1").arg(m);
    if (p.agg == QLatin1String("MEDIAN")) return QStringLiteral("Median %1").arg(m);
    return QStringLiteral("Total %1").arg(m);
}

QString SmartEngine::filterWords(const SmPlan &p) const
{
    QStringList t, d;
    foreach (const SmFilter &f, p.filters) {
        if (!f.isDate) { t << f.text; continue; }
        static const QRegularExpression own(QStringLiteral("^(after|since|before|until|from) "));
        d << (own.match(f.text).hasMatch() ? f.text : QStringLiteral("in ") + f.text);
    }
    QString out = t.isEmpty() ? QString() : QStringLiteral(" where ") + t.join(QStringLiteral(" and "));
    if (!d.isEmpty()) out += QLatin1Char(' ') + d.join(QStringLiteral(" and "));
    return out;
}

static QString plural(qint64 n, const QString &word)
{
    if (n == 1) return QStringLiteral("1 ") + singular(word);
    return SmartEngine::number(double(n)) + QLatin1Char(' ') + word;
}

QString SmartEngine::describe(const SmPlan &p) const
{
    QString s;
    const QString label = measureLabel(p);
    const QString f = filterWords(p);
    const QString in = QStringLiteral(" in %1").arg(p.table);
    if (p.kind == QLatin1String("value")) s = label + in + f;
    else if (p.kind == QLatin1String("group")) {
        s = QStringLiteral("%1 per %2%3%4").arg(label, pretty(p.group), in, f);
        if (p.ranked) s += p.limit > 0 ? QStringLiteral(", %1 %2").arg(p.desc ? QStringLiteral("top") : QStringLiteral("bottom")).arg(p.limit)
                                       : (p.desc ? QStringLiteral(", highest first") : QStringLiteral(", lowest first"));
    } else if (p.kind == QLatin1String("series")) {
        s = QStringLiteral("%1 per %2%3%4").arg(label, p.grain, in, f);
        if (p.ranked) s += p.desc ? QStringLiteral(", highest first") : QStringLiteral(", lowest first");
    } else if (p.kind == QLatin1String("toprow"))
        s = QStringLiteral("The %1 %2 rows by %3%4%5").arg(p.desc ? QStringLiteral("top") : QStringLiteral("bottom")).arg(p.limit).arg(pretty(p.measure), in, f);
    else if (p.kind == QLatin1String("list")) s = QStringLiteral("The %1%2%3").arg(p.entity, in, f);
    else if (p.kind == QLatin1String("distinct")) s = QStringLiteral("The different %1 values%2%3").arg(pretty(p.group), in, f);
    else if (p.kind == QLatin1String("count")) s = QStringLiteral("Number of different %1 values%2%3").arg(pretty(p.countTarget), in, f);
    else if (p.kind == QLatin1String("forecast")) s = QStringLiteral("Forecast of %1 per %2 for the next %3 %2(s)%4%5").arg(label, p.grain).arg(p.horizon).arg(in, f);
    else if (p.kind == QLatin1String("correlation"))
        s = p.measure2.isEmpty() ? QStringLiteral("What %1 is related to%2").arg(pretty(p.measure), in)
                                 : QStringLiteral("Relationship between %1 and %2%3%4").arg(pretty(p.measure), pretty(p.measure2), in, f);
    else if (p.kind == QLatin1String("outliers")) s = QStringLiteral("Unusual %1 values%2%3").arg(pretty(p.measure), in, f);
    else if (p.kind == QLatin1String("stats")) s = QStringLiteral("Statistics of %1%2%3").arg(pretty(p.measure), in, f);
    if (p.followUp && !s.isEmpty()) s = QStringLiteral("Follow-up: ") + s;
    return s;
}

// ---------------------------------------------------------------- answers

// "east " and "EAST" are counted as East: say so, the user may want to fix the spelling in the data
QString SmartEngine::variantNote(const SmPlan &p) const
{
    QStringList notes;
    foreach (const SmFilter &f, p.filters) {
        if (!f.isValue || f.values.isEmpty()) continue;
        QStringList lower, exact;
        foreach (const QString &v, f.values) { lower << lit(v.toLower().simplified()); exact << lit(v); }
        QueryResult r = m_db->query(QStringLiteral("SELECT %1, COUNT(*) FROM %2 WHERE LOWER(TRIM(%1)) IN (%3) AND %1 NOT IN (%4) GROUP BY %1")
                                        .arg(q(f.column), q(p.table), lower.join(QStringLiteral(", ")), exact.join(QStringLiteral(", "))));
        foreach (const QVariantList &row, r.rows)
            notes << QStringLiteral("%1 row(s) where %2 is written '%3'").arg(row.value(1).toInt()).arg(pretty(f.column), row.value(0).toString());
    }
    if (notes.isEmpty()) return QString();
    return QStringLiteral(" This includes %1 (the same value with different spacing or capitals).").arg(notes.join(QStringLiteral(" and ")));
}

namespace {
QString rowText(const QueryResult &r, int row, const QString &skip)
{
    QStringList parts;
    for (int c = 0; c < r.columns.size() && parts.size() < 5; ++c) {
        if (r.columns.at(c) == skip || r.columns.at(c) == QLatin1String("_id")) continue;
        const QVariant v = r.rows.at(row).value(c);
        if (v.isNull() || v.toString().trimmed().isEmpty()) continue;
        bool ok = false;
        const double d = v.toDouble(&ok);
        parts << QStringLiteral("%1 %2").arg(pretty(r.columns.at(c)), ok && v.type() != QVariant::String ? SmartEngine::number(d) : v.toString());
    }
    return parts.join(QStringLiteral(", "));
}

QString nextPeriod(const QString &last, const QString &grain, int k)
{
    if (grain == QLatin1String("year")) return QString::number(last.toInt() + k);
    if (grain == QLatin1String("quarter")) {
        int y = last.left(4).toInt(), qn = last.right(1).toInt() + k;
        while (qn > 4) { qn -= 4; ++y; }
        return QStringLiteral("%1-Q%2").arg(y).arg(qn);
    }
    if (grain == QLatin1String("month")) {
        QDate d = QDate::fromString(last + QStringLiteral("-01"), QStringLiteral("yyyy-MM-dd"));
        if (d.isValid()) return d.addMonths(k).toString(QStringLiteral("yyyy-MM"));
    }
    if (grain == QLatin1String("day")) {
        QDate d = QDate::fromString(last, QStringLiteral("yyyy-MM-dd"));
        if (d.isValid()) return d.addDays(k).toString(QStringLiteral("yyyy-MM-dd"));
    }
    return QStringLiteral("+%1").arg(k);
}
}   // namespace

void SmartEngine::answer(const SmPlan &p, AiAnswer &a)
{
    a.table = p.table;
    a.verified = true;
    a.understood = describe(p);
    if (a.understood.isEmpty()) a.understood = a.question;
    if (p.kind == QLatin1String("offtopic")) {
        a.status = AiAnswer::OffTopic;
        a.text = QStringLiteral("I can only answer questions about the data in this app (tables: %1). Ask about that data, for example \"What is the total %2 by %3?\".")
                     .arg(m_cat.tables.join(QStringLiteral(", ")), QStringLiteral("amount"), QStringLiteral("region"));
        return;
    }
    if (p.kind == QLatin1String("unanswerable")) { a.status = AiAnswer::Unanswerable; a.text = p.reason; return; }
    if (p.kind == QLatin1String("clarify")) {
        a.status = AiAnswer::Clarify;
        QStringList nums, texts;
        foreach (const Col &c, colsOf(p.table)) {
            if (c.kind == QLatin1String("num") && !c.id) nums << pretty(c.name);
            else if (c.kind == QLatin1String("text")) texts << pretty(c.name);
        }
        a.text = QStringLiteral("%1 Say what to work out and about which column, for example \"total %2 by %3\", \"how many rows in %4\" or \"average %2 per month\".")
                     .arg(p.reason, nums.value(0, QStringLiteral("amount")).toLower(), texts.value(0, QStringLiteral("category")).toLower(), p.table);
        return;
    }
    const QString t = q(p.table);
    const QString label = measureLabel(p);
    const QString fw = filterWords(p);
    auto fail = [&](const QueryResult &r) { a.status = AiAnswer::Error; a.text = QStringLiteral("The query failed: %1").arg(r.error); };
    auto noRows = [&]() {
        a.status = AiAnswer::NoRows;
        a.text = QStringLiteral("No rows in %1 match%2, so there is no result. Check the names and values (the query is shown below).").arg(p.table, fw.isEmpty() ? QString() : QStringLiteral(" (") + fw.trimmed() + QLatin1Char(')'));
    };
    auto values = [&](const QString &col, const QString &extra, QString *sqlOut) -> QVector<double> {
        QVector<double> v;
        const QString sql = QStringLiteral("SELECT %1 FROM %2%3").arg(q(col), t, whereSql(p, QStringLiteral("%1 IS NOT NULL AND TRIM(CAST(%1 AS TEXT)) <> ''%2").arg(q(col), extra)));
        if (sqlOut) *sqlOut = sql;
        QueryResult r = m_db->query(sql);
        foreach (const QVariantList &row, r.rows) { bool ok = false; double d = row.value(0).toDouble(&ok); if (ok) v << d; }
        return v;
    };
    a.status = AiAnswer::Answered;

    if (p.kind == QLatin1String("value")) {
        if (p.agg == QLatin1String("MEDIAN")) {
            QString sql;
            QVector<double> v = values(p.measure, QString(), &sql);
            if (v.isEmpty()) { noRows(); return; }
            const double md = median(v);
            a.sql = sql;
            a.result.columns << label << QStringLiteral("Rows");
            a.result.rows << (QVariantList() << md << v.size());
            QVector<double> all = values(p.measure, QString(), 0);
            double mean = 0;
            foreach (double d, v) mean += d;
            mean /= v.size();
            a.text = QStringLiteral("The median %1%2 is %3 (half of the %4 values are below it). The average is %5%6.")
                         .arg(pretty(p.measure), fw, number(md)).arg(v.size()).arg(number(mean),
                              mean > md * 1.15 ? QStringLiteral(", higher than the median: a few large values pull the average up")
                              : mean < md * 0.85 ? QStringLiteral(", lower than the median: a few small values pull the average down") : QString());
            return;
        }
        a.sql = QStringLiteral("SELECT %1 AS %2, COUNT(*) AS %3 FROM %4%5").arg(aggExpr(p), q(label), q(QStringLiteral("Rows")), t,
                                                                               whereSql(p, p.measure.isEmpty() ? QString() : QStringLiteral("%1 IS NOT NULL").arg(q(p.measure))));
        if (p.agg == QLatin1String("COUNT")) a.sql = QStringLiteral("SELECT COUNT(*) AS %1 FROM %2%3").arg(q(label), t, whereSql(p));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        a.result = r;
        const QVariant v = r.rows.value(0).value(0);
        const int rows = r.rows.value(0).value(r.columns.size() > 1 ? 1 : 0).toInt();
        if (v.isNull() || (p.agg != QLatin1String("COUNT") && rows == 0)) { noRows(); return; }
        const double x = v.toDouble();
        const QString variants = variantNote(p);
        if (p.agg == QLatin1String("COUNT")) {
            QString e = label.mid(10);
            a.text = QStringLiteral("There %1 %2 in %3%4.").arg(x == 1 ? QStringLiteral("is") : QStringLiteral("are"), plural(qint64(x), e), p.table, fw);
            if (!p.filters.isEmpty()) {
                const double all = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM %1").arg(t)).toDouble();
                if (all > 0) a.text += QStringLiteral(" That is %1 of all %2 %3.").arg(pct(x, all), number(all), e);
            }
            a.text += variants;
            return;
        }
        const QString m = pretty(p.measure);
        if (p.agg == QLatin1String("SUM")) {
            a.text = QStringLiteral("The total %1%2 is %3 (from %4).").arg(m, fw, number(x), plural(rows, QStringLiteral("rows")));
            if (!p.filters.isEmpty()) {
                const double all = m_db->scalar(QStringLiteral("SELECT ROUND(SUM(%1), 2) FROM %2").arg(q(p.measure), t)).toDouble();
                if (all != 0) a.text += QStringLiteral(" That is %1 of the overall total %2 (%3).").arg(pct(x, all), m, number(all));
            }
        } else if (p.agg == QLatin1String("AVG")) {
            a.text = QStringLiteral("The average %1%2 is %3 (over %4).").arg(m, fw, number(x), plural(rows, QStringLiteral("rows")));
            if (!p.filters.isEmpty()) {
                const double all = m_db->scalar(QStringLiteral("SELECT ROUND(AVG(%1), 2) FROM %2").arg(q(p.measure), t)).toDouble();
                if (all != 0) {
                    const double d = 100.0 * (x - all) / std::fabs(all);
                    a.text += std::fabs(d) < 0.5 ? QStringLiteral(" That is the same as the overall average (%1).").arg(number(all))
                                                 : QStringLiteral(" The overall average is %1, so this is %2% %3.").arg(number(all), QString::number(std::fabs(d), 'f', 1),
                                                                                                                       d > 0 ? QStringLiteral("higher") : QStringLiteral("lower"));
                }
            }
        } else {
            const bool hi = p.agg == QLatin1String("MAX");
            a.text = QStringLiteral("The %1 %2%3 is %4.").arg(hi ? QStringLiteral("highest") : QStringLiteral("lowest"), m, fw, number(x));
            QueryResult row = m_db->query(QStringLiteral("SELECT * FROM %1%2 LIMIT 1").arg(t, whereSql(p, QStringLiteral("%1 = %2").arg(q(p.measure), QString::number(x, 'g', 15)))));
            if (row.ok() && !row.rows.isEmpty()) a.text += QStringLiteral(" It is in the row with %1.").arg(rowText(row, 0, p.measure));
        }
        a.text += variants;
        return;
    }

    if (p.kind == QLatin1String("group") || p.kind == QLatin1String("series") || p.kind == QLatin1String("distinct")) {
        const bool series = p.kind == QLatin1String("series");
        const QString gx = groupExpr(p);
        const QString gname = series ? (p.grain == QLatin1String("weekday") ? QStringLiteral("Weekday") : QString(p.grain.at(0).toUpper()) + p.grain.mid(1)) : pretty(p.group);
        QString notBlank = series ? QStringLiteral("%1 IS NOT NULL").arg(gx) : QStringLiteral("%1 IS NOT NULL AND TRIM(%1) <> ''").arg(q(p.group));
        if (!p.measure.isEmpty() && p.agg != QLatin1String("COUNT")) notBlank += QStringLiteral(" AND %1 IS NOT NULL").arg(q(p.measure));
        const QString key = series ? gx : QStringLiteral("LOWER(TRIM(%1))").arg(q(p.group));
        const QString shown = series ? gx : QStringLiteral("MIN(TRIM(%1))").arg(q(p.group));
        SmPlan pc = p;
        if (p.kind == QLatin1String("distinct")) pc.agg = QStringLiteral("COUNT");
        const QString lab = p.kind == QLatin1String("distinct") ? QStringLiteral("Rows") : label;
        QString order;
        if (series && !p.ranked) order = p.grain == QLatin1String("weekday") ? QStringLiteral("MIN(CAST(strftime('%w', %1) AS INTEGER))").arg(q(p.dateCol)) : QStringLiteral("1");
        else order = QStringLiteral("2 %1, 1").arg(p.desc ? QStringLiteral("DESC") : QStringLiteral("ASC"));
        QueryResult r;
        if (pc.agg == QLatin1String("MEDIAN")) {
            a.sql = QStringLiteral("SELECT %1, %2 FROM %3%4").arg(shown == gx ? gx : QStringLiteral("TRIM(%1)").arg(q(p.group)), q(p.measure), t, whereSql(p, notBlank));
            QueryResult raw = m_db->query(a.sql);
            if (!raw.ok()) { fail(raw); return; }
            QMap<QString, QVector<double> > by;
            QHash<QString, QString> name;
            foreach (const QVariantList &row, raw.rows) { const QString k = row.value(0).toString().toLower(); by[k] << row.value(1).toDouble(); if (!name.contains(k)) name.insert(k, row.value(0).toString()); }
            r.columns << gname << lab << QStringLiteral("Rows");
            QList<QPair<double, QString> > list;
            for (QMap<QString, QVector<double> >::const_iterator it = by.constBegin(); it != by.constEnd(); ++it) list << qMakePair(median(it.value()), it.key());
            std::sort(list.begin(), list.end());
            if (p.desc || !p.ranked) std::reverse(list.begin(), list.end());
            if (series && !p.ranked) std::sort(list.begin(), list.end(), [](const QPair<double, QString> &x, const QPair<double, QString> &y) { return x.second < y.second; });
            for (int i = 0; i < list.size(); ++i) r.rows << (QVariantList() << name.value(list.at(i).second) << list.at(i).first << by.value(list.at(i).second).size());
        } else {
            a.sql = QStringLiteral("SELECT %1 AS %2, %3 AS %4%5 FROM %6%7 GROUP BY %8 ORDER BY %9")
                        .arg(shown, q(gname), aggExpr(pc), q(lab), pc.agg == QLatin1String("COUNT") ? QString() : QStringLiteral(", COUNT(*) AS \"Rows\""),
                             t, whereSql(p, notBlank), key, order);
            r = m_db->query(a.sql);
            if (!r.ok()) { fail(r); return; }
        }
        if (r.rows.isEmpty()) { noRows(); return; }
        // share of the total (sums and counts)
        double total = 0;
        foreach (const QVariantList &row, r.rows) total += row.value(1).toDouble();
        const bool additive = pc.agg == QLatin1String("SUM") || pc.agg == QLatin1String("COUNT");
        if (additive && total != 0) {
            r.columns.insert(2, QStringLiteral("Share %"));
            for (int i = 0; i < r.rows.size(); ++i) r.rows[i].insert(2, QString::number(100.0 * r.rows.at(i).value(1).toDouble() / total, 'f', 1).toDouble());
        }
        const int all = r.rows.size();
        QueryResult shownR = r;
        if (p.limit > 0 && shownR.rows.size() > p.limit) shownR.rows.resize(p.limit);
        if (shownR.rows.size() > 200) shownR.rows.resize(200);
        a.result = shownR;
        auto nameAt = [&](int i) { return r.rows.at(i).value(0).toString(); };
        auto valAt = [&](int i) { return r.rows.at(i).value(1).toDouble(); };
        QStringList out;
        if (p.kind == QLatin1String("distinct")) {
            QStringList names;
            for (int i = 0; i < all && i < 12; ++i) names << QStringLiteral("%1 (%2)").arg(nameAt(i), plural(qint64(valAt(i)), QStringLiteral("rows")));
            out << QStringLiteral("There are %1 different %2 values in %3%4: %5%6.").arg(all).arg(gname, p.table, fw, names.join(QStringLiteral(", ")),
                                                                                       all > 12 ? QStringLiteral(", ...") : QString());
            a.text = out.join(QLatin1Char(' '));
            return;
        }
        const QString lower = label.at(0).toLower() + label.mid(1);
        if (series && !p.ranked) {
            QVector<double> ys;
            for (int i = 0; i < all; ++i) ys << valAt(i);
            int best = 0, worst = 0;
            for (int i = 1; i < all; ++i) { if (valAt(i) > valAt(best)) best = i; if (valAt(i) < valAt(worst)) worst = i; }
            out << QStringLiteral("%1 per %2%3, %4 to %5 (%6 %2s).").arg(label, p.grain, fw, nameAt(0), nameAt(all - 1)).arg(all);
            if (all >= 2) {
                out << QStringLiteral("Highest: %1 with %2; lowest: %3 with %4.").arg(nameAt(best), number(valAt(best)), nameAt(worst), number(valAt(worst)));
                if (p.grain != QLatin1String("weekday") && all >= 3) {
                    const Fit f = linearFit(ys);
                    double mean = 0;
                    foreach (double y, ys) mean += y;
                    mean /= all;
                    const double rel = mean != 0 ? 100.0 * f.slope / std::fabs(mean) : 0;
                    if (std::fabs(rel) < 1.0 || f.r2 < 0.1)
                        out << QStringLiteral("There is no clear upward or downward trend (the values move around an average of %1).").arg(number(mean));
                    else
                        out << QStringLiteral("The trend is %1 by about %2 per %3 (%4% of the average; the straight-line fit explains %5% of the changes).")
                                   .arg(f.slope > 0 ? QStringLiteral("rising") : QStringLiteral("falling"), number(std::fabs(f.slope)), p.grain,
                                        QString::number(std::fabs(rel), 'f', 1), QString::number(100 * f.r2, 'f', 0));
                }
                if (additive) out << QStringLiteral("Together: %1.").arg(number(total));
            }
            a.text = out.join(QLatin1Char(' '));
            return;
        }
        // ranked lists and groups
        const bool rankedAsc = p.ranked && !p.desc;
        Q_UNUSED(rankedAsc);
        if (p.ranked && p.limit > 0) {
            QStringList items;
            double part = 0;
            for (int i = 0; i < shownR.rows.size(); ++i) {
                items << QStringLiteral("%1. %2 (%3)").arg(i + 1).arg(nameAt(i), number(valAt(i)));
                part += valAt(i);
            }
            out << QStringLiteral("%1 %2 %3 by %4%5: %6.").arg(p.desc ? QStringLiteral("Top") : QStringLiteral("Bottom")).arg(shownR.rows.size()).arg(gname, lower, fw, items.join(QStringLiteral(", ")));
            if (additive && total != 0 && shownR.rows.size() < all) out << QStringLiteral("Together they make %1 of the total (%2 %3 values in all).").arg(pct(part, total)).arg(all).arg(gname);
        } else if (p.ranked) {
            out << QStringLiteral("'%1' has the %2 %3%4: %5%6.").arg(nameAt(0), p.desc ? QStringLiteral("highest") : QStringLiteral("lowest"), lower.mid(lower.indexOf(QLatin1Char(' ')) + 1) == lower ? lower : lower, fw,
                                                               number(valAt(0)), additive && total != 0 ? QStringLiteral(" (%1 of the total)").arg(pct(valAt(0), total)) : QString());
            if (all >= 2) {
                const double gap = valAt(0) - valAt(1);
                out << QStringLiteral("Next is '%1' with %2 (%3 %4).").arg(nameAt(1), number(valAt(1)), number(std::fabs(gap)), p.desc ? QStringLiteral("less") : QStringLiteral("more"));
                if (all >= 3) out << QStringLiteral("At the other end: '%1' with %2.").arg(nameAt(all - 1), number(valAt(all - 1)));
            }
        } else {
            int hi = 0, lo = 0;
            for (int i = 1; i < all; ++i) { if (valAt(i) > valAt(hi)) hi = i; if (valAt(i) < valAt(lo)) lo = i; }
            out << QStringLiteral("%1 by %2%3 (%4 %2 values).").arg(label, gname, fw).arg(all);
            if (all >= 2) {
                out << QStringLiteral("Highest: '%1' with %2%3; lowest: '%4' with %5%6.")
                           .arg(nameAt(hi), number(valAt(hi)), additive && total != 0 ? QStringLiteral(" (%1)").arg(pct(valAt(hi), total)) : QString(),
                                nameAt(lo), number(valAt(lo)), additive && total != 0 ? QStringLiteral(" (%1)").arg(pct(valAt(lo), total)) : QString());
                if (valAt(lo) > 0 && valAt(hi) / valAt(lo) >= 1.2) out << QStringLiteral("'%1' is %2 times '%3'.").arg(nameAt(hi), QString::number(valAt(hi) / valAt(lo), 'f', 1), nameAt(lo));
                else if (valAt(lo) > 0) out << QStringLiteral("The values are close to each other (the highest is only %1% above the lowest).").arg(QString::number(100.0 * (valAt(hi) / valAt(lo) - 1), 'f', 1));
            } else out << QStringLiteral("'%1': %2.").arg(nameAt(0), number(valAt(0)));
            if (additive) out << QStringLiteral("Together: %1.").arg(number(total));
        }
        if (!series) {
            const int blank = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(t, whereSql(p, QStringLiteral("%1 IS NULL OR TRIM(%1) = ''").arg(q(p.group))))).toInt();
            if (blank > 0) out << QStringLiteral("%1 row(s) have no %2 and are left out.").arg(blank).arg(gname);
        }
        const QString variants = variantNote(p);
        if (!variants.isEmpty()) out << variants.trimmed();
        a.text = out.join(QLatin1Char(' '));
        return;
    }

    if (p.kind == QLatin1String("toprow")) {
        QStringList cols;
        foreach (const Col &c, colsOf(p.table)) cols << q(c.name);
        a.sql = QStringLiteral("SELECT %1 FROM %2%3 ORDER BY %4 %5 LIMIT %6").arg(cols.join(QStringLiteral(", ")), t, whereSql(p, QStringLiteral("%1 IS NOT NULL").arg(q(p.measure))),
                                                                              q(p.measure), p.desc ? QStringLiteral("DESC") : QStringLiteral("ASC")).arg(p.limit);
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        if (r.rows.isEmpty()) { noRows(); return; }
        a.result = r;
        const int mi = r.columns.indexOf(p.measure);
        a.text = QStringLiteral("The %1 %2%3 is %4, in the row with %5.").arg(p.desc ? QStringLiteral("highest") : QStringLiteral("lowest"), pretty(p.measure), fw,
                                                                           number(r.rows.first().value(mi).toDouble()), rowText(r, 0, p.measure));
        if (r.rows.size() > 1) a.text += QStringLiteral(" The table shows the %1 %2 rows.").arg(p.desc ? QStringLiteral("top") : QStringLiteral("bottom")).arg(r.rows.size());
        return;
    }

    if (p.kind == QLatin1String("list")) {
        QStringList cols;
        foreach (const Col &c, colsOf(p.table)) cols << q(c.name);
        const qint64 count = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(t, whereSql(p))).toLongLong();
        a.sql = QStringLiteral("SELECT %1 FROM %2%3 LIMIT 200").arg(cols.join(QStringLiteral(", ")), t, whereSql(p));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        if (r.rows.isEmpty()) { noRows(); return; }
        a.result = r;
        QString e = p.entity == QLatin1String("rows") ? QStringLiteral("rows") : p.entity;
        a.text = QStringLiteral("%1 in %2%3.").arg(plural(count, e), p.table, fw);
        const QString money = moneyCol(p.table).isEmpty() ? firstNumCol(p.table) : moneyCol(p.table);
        if (!money.isEmpty()) {
            QueryResult s = m_db->query(QStringLiteral("SELECT ROUND(SUM(%1), 2), ROUND(AVG(%1), 2) FROM %2%3").arg(q(money), t, whereSql(p)));
            if (s.ok() && !s.rows.isEmpty() && !s.rows.first().value(0).isNull())
                a.text += QStringLiteral(" Their total %1 is %2 (average %3).").arg(pretty(money), number(s.rows.first().value(0).toDouble()), number(s.rows.first().value(1).toDouble()));
        }
        if (count > 200) a.text += QStringLiteral(" The first 200 are listed.");
        a.text += variantNote(p);
        return;
    }

    if (p.kind == QLatin1String("count")) {
        const QString c = q(p.countTarget);
        a.sql = QStringLiteral("SELECT COUNT(DISTINCT LOWER(TRIM(%1))) AS %2 FROM %3%4").arg(c, q(QStringLiteral("Different %1").arg(pretty(p.countTarget))), t,
                                                                                              whereSql(p, QStringLiteral("%1 IS NOT NULL AND TRIM(%1) <> ''").arg(c)));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        const int k = r.rows.value(0).value(0).toInt();
        if (k == 0) { noRows(); return; }
        QueryResult names = m_db->query(QStringLiteral("SELECT MIN(TRIM(%1)), COUNT(*) FROM %2%3 GROUP BY LOWER(TRIM(%1)) ORDER BY 2 DESC LIMIT 200")
                                            .arg(c, t, whereSql(p, QStringLiteral("%1 IS NOT NULL AND TRIM(%1) <> ''").arg(c))));
        a.result = r;
        QStringList list;
        for (int i = 0; i < names.rows.size() && i < 10; ++i) list << names.rows.at(i).value(0).toString();
        a.text = QStringLiteral("There are %1 different %2 values in %3%4: %5%6.").arg(k).arg(pretty(p.countTarget), p.table, fw, list.join(QStringLiteral(", ")),
                                                                                      k > 10 ? QStringLiteral(", ...") : QString());
        return;
    }

    if (p.kind == QLatin1String("forecast")) {
        if (p.dateCol.isEmpty()) { a.status = AiAnswer::Unanswerable; a.text = QStringLiteral("%1 has no date column, so there is no time series to forecast from.").arg(p.table); return; }
        if (p.measure.isEmpty() && p.agg != QLatin1String("COUNT")) { a.status = AiAnswer::Unanswerable; a.text = QStringLiteral("%1 has no number column to forecast.").arg(p.table); return; }
        const QString gx = groupExpr(p);
        a.sql = QStringLiteral("SELECT %1 AS \"Period\", %2 AS %3 FROM %4%5 GROUP BY 1 ORDER BY 1").arg(gx, aggExpr(p), q(label), t,
                                                                                                        whereSql(p, QStringLiteral("date(%1) IS NOT NULL").arg(q(p.dateCol))));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        if (r.rows.size() < 3) { a.status = AiAnswer::Unanswerable; a.text = QStringLiteral("A forecast needs at least 3 %1s of data; there are %2.").arg(p.grain).arg(r.rows.size()); return; }
        QVector<double> ys;
        foreach (const QVariantList &row, r.rows) ys << row.value(1).toDouble();
        const Fit f = linearFit(ys);
        double ssRes = 0, mean = 0;
        for (int i = 0; i < ys.size(); ++i) { const double e = ys.at(i) - (f.intercept + f.slope * i); ssRes += e * e; mean += ys.at(i); }
        mean /= ys.size();
        const double se = ys.size() > 2 ? std::sqrt(ssRes / (ys.size() - 2)) : 0;
        QueryResult out;
        out.columns << QStringLiteral("Period") << label << QStringLiteral("Type") << QStringLiteral("Low") << QStringLiteral("High");
        foreach (const QVariantList &row, r.rows) out.rows << (QVariantList() << row.value(0) << row.value(1) << QStringLiteral("actual") << QVariant() << QVariant());
        const QString last = r.rows.last().value(0).toString();
        QStringList fc;
        const bool weak = f.r2 < 0.3;
        double recent = 0;
        const int k3 = qMin(3, ys.size());
        for (int i = ys.size() - k3; i < ys.size(); ++i) recent += ys.at(i);
        recent /= k3;
        for (int k = 1; k <= p.horizon; ++k) {
            double y = f.intercept + f.slope * (ys.size() - 1 + k);
            if (weak) y = 0.5 * y + 0.5 * recent;   // a weak line: lean on the recent level too
            if (p.agg != QLatin1String("AVG") && y < 0) y = 0;
            y = QString::number(y, 'f', 2).toDouble();
            const double lo = qMax(p.agg == QLatin1String("AVG") ? -1e300 : 0.0, QString::number(y - 1.96 * se, 'f', 2).toDouble());
            const double hi = QString::number(y + 1.96 * se, 'f', 2).toDouble();
            const QString per = nextPeriod(last, p.grain, k);
            out.rows << (QVariantList() << per << y << QStringLiteral("forecast") << lo << hi);
            if (fc.size() < 3) fc << QStringLiteral("%1: about %2 (likely %3 to %4)").arg(per, number(y), number(lo), number(hi));
        }
        a.result = out;
        QStringList text;
        text << QStringLiteral("Forecast of %1%2 from %3 %4s of data (%5 to %6):").arg(label.at(0).toLower() + label.mid(1), fw).arg(ys.size()).arg(p.grain, r.rows.first().value(0).toString(), last);
        text << fc.join(QStringLiteral("; ")) + QLatin1Char('.');
        const double rel = mean != 0 ? 100.0 * f.slope / std::fabs(mean) : 0;
        text << QStringLiteral("Method: least-squares trend line%1; the trend is %2 by %3 per %4 (%5% of the average), and the line explains %6% of the ups and downs.")
                    .arg(weak ? QStringLiteral(" blended with the average of the last 3 periods, because the line alone fits weakly") : QString(),
                         f.slope >= 0 ? QStringLiteral("rising") : QStringLiteral("falling"), number(std::fabs(f.slope)), p.grain,
                         QString::number(std::fabs(rel), 'f', 1), QString::number(100 * f.r2, 'f', 0));
        text << QStringLiteral("The range is where about 95% of %1s fell around the line, so treat the forecast as a guide, not a promise.").arg(p.grain);
        a.text = text.join(QLatin1Char(' '));
        return;
    }

    if (p.kind == QLatin1String("correlation")) {
        QStringList others;
        if (!p.measure2.isEmpty()) others << p.measure2;
        else foreach (const Col &c, colsOf(p.table)) if (c.kind == QLatin1String("num") && !c.id && c.name != p.measure) others << c.name;
        if (p.measure.isEmpty() || others.isEmpty()) { a.status = AiAnswer::Unanswerable; a.text = QStringLiteral("A correlation needs two number columns; %1 does not have them.").arg(p.table); return; }
        QueryResult out;
        out.columns << QStringLiteral("Column A") << QStringLiteral("Column B") << QStringLiteral("r") << QStringLiteral("Strength") << QStringLiteral("Rows");
        QList<QPair<double, QVariantList> > rows;
        foreach (const QString &o, others) {
            const QString sql = QStringLiteral("SELECT %1, %2 FROM %3%4").arg(q(p.measure), q(o), t, whereSql(p, QStringLiteral("%1 IS NOT NULL AND %2 IS NOT NULL").arg(q(p.measure), q(o))));
            if (a.sql.isEmpty()) a.sql = sql;
            QueryResult r = m_db->query(sql);
            QVector<double> x, y;
            foreach (const QVariantList &row, r.rows) { x << row.value(0).toDouble(); y << row.value(1).toDouble(); }
            if (x.size() < 3) continue;
            const double rr = QString::number(Analyzer::pearson(x, y), 'f', 2).toDouble();
            rows << qMakePair(-std::fabs(rr), QVariantList() << pretty(p.measure) << pretty(o) << rr << strength(rr) << x.size());
        }
        if (rows.isEmpty()) { noRows(); return; }
        std::sort(rows.begin(), rows.end(), [](const QPair<double, QVariantList> &x, const QPair<double, QVariantList> &y) { return x.first < y.first; });
        for (int i = 0; i < rows.size(); ++i) out.rows << rows.at(i).second;
        a.result = out;
        const QVariantList b = out.rows.first();
        const double rr = b.value(2).toDouble();
        QString text = QStringLiteral("Between %1 and %2: r = %3, %4 relationship (%5 rows%6).").arg(b.value(0).toString(), b.value(1).toString(), QString::number(rr, 'f', 2), strength(rr))
                           .arg(b.value(4).toInt()).arg(fw.isEmpty() ? QString() : QStringLiteral(",") + fw);
        if (std::fabs(rr) >= 0.2)
            text += rr > 0 ? QStringLiteral(" When %1 is higher, %2 tends to be higher too.").arg(b.value(0).toString(), b.value(1).toString())
                           : QStringLiteral(" When %1 is higher, %2 tends to be lower.").arg(b.value(0).toString(), b.value(1).toString());
        else text += QStringLiteral(" The two do not move together in a clear way.");
        if (p.measure2.isEmpty() && out.rows.size() > 1) text += QStringLiteral(" (The strongest of %1 number columns compared; all are in the table.)").arg(out.rows.size());
        text += QStringLiteral(" A correlation shows that values move together, not that one causes the other.");
        a.text = text;
        return;
    }

    if (p.kind == QLatin1String("outliers")) {
        if (p.measure.isEmpty()) { a.status = AiAnswer::Unanswerable; a.text = QStringLiteral("%1 has no number column to check for unusual values.").arg(p.table); return; }
        QVector<double> v = values(p.measure, QString(), 0);
        if (v.size() < 4) { noRows(); return; }
        std::sort(v.begin(), v.end());
        const double q1 = Analyzer::percentile(v, 0.25), q3 = Analyzer::percentile(v, 0.75), md = median(v);
        const double iqr = q3 - q1;
        const double lo = q1 - 1.5 * iqr, hi = q3 + 1.5 * iqr;
        QStringList cols;
        foreach (const Col &c, colsOf(p.table)) cols << q(c.name);
        a.sql = QStringLiteral("SELECT %1 FROM %2%3 ORDER BY ABS(%4 - %5) DESC LIMIT 200").arg(cols.join(QStringLiteral(", ")), t,
                                                                                              whereSql(p, QStringLiteral("%1 < %2 OR %1 > %3").arg(q(p.measure), QString::number(lo, 'g', 15), QString::number(hi, 'g', 15))),
                                                                                              q(p.measure), QString::number(md, 'g', 15));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { fail(r); return; }
        a.result = r;
        int high = 0, low = 0;
        foreach (double d, v) { if (d > hi) ++high; else if (d < lo) ++low; }
        if (r.rows.isEmpty()) {
            a.text = QStringLiteral("No unusual %1 values%2: all %3 values are between %4 and %5 (the IQR rule; the typical value is %6).")
                         .arg(pretty(p.measure), fw).arg(v.size()).arg(number(lo), number(hi), number(md));
            return;
        }
        const int mi = r.columns.indexOf(p.measure);
        a.text = QStringLiteral("%1 of %2 %3 values%4 are unusual (outside %5 to %6, the IQR rule): %7 very high, %8 very low. The typical value is %9. The most extreme is %10, in the row with %11.")
                     .arg(high + low).arg(v.size()).arg(pretty(p.measure), fw, number(lo), number(hi)).arg(high).arg(low)
                     .arg(number(md), number(r.rows.first().value(mi).toDouble()), rowText(r, 0, p.measure));
        a.text += QStringLiteral(" Check these rows for typing mistakes before using them in totals.");
        return;
    }

    if (p.kind == QLatin1String("stats")) {
        QString sql;
        QVector<double> v = values(p.measure, QString(), &sql);
        if (v.isEmpty()) { noRows(); return; }
        a.sql = sql;
        std::sort(v.begin(), v.end());
        double sum = 0;
        foreach (double d, v) sum += d;
        const double mean = sum / v.size();
        double ss = 0;
        foreach (double d, v) ss += (d - mean) * (d - mean);
        const double sd = v.size() > 1 ? std::sqrt(ss / (v.size() - 1)) : 0;
        const double md = median(v), q1 = Analyzer::percentile(v, 0.25), q3 = Analyzer::percentile(v, 0.75);
        const int missing = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(t, whereSql(p, QStringLiteral("%1 IS NULL OR TRIM(CAST(%1 AS TEXT)) = ''").arg(q(p.measure))))).toInt();
        auto r2 = [](double d) { return QString::number(d, 'f', 2).toDouble(); };
        QueryResult out;
        out.columns << QStringLiteral("Figure") << pretty(p.measure);
        out.rows << (QVariantList() << QStringLiteral("Values") << v.size()) << (QVariantList() << QStringLiteral("Missing") << missing)
                 << (QVariantList() << QStringLiteral("Total") << r2(sum)) << (QVariantList() << QStringLiteral("Average") << r2(mean))
                 << (QVariantList() << QStringLiteral("Median") << r2(md)) << (QVariantList() << QStringLiteral("Standard deviation") << r2(sd))
                 << (QVariantList() << QStringLiteral("Minimum") << r2(v.first())) << (QVariantList() << QStringLiteral("25th percentile") << r2(q1))
                 << (QVariantList() << QStringLiteral("75th percentile") << r2(q3)) << (QVariantList() << QStringLiteral("Maximum") << r2(v.last()));
        a.result = out;
        a.text = QStringLiteral("%1%2: %3 values, average %4, median %5, from %6 to %7. The middle half lies between %8 and %9 (standard deviation %10).")
                     .arg(pretty(p.measure), fw).arg(v.size()).arg(number(mean), number(md), number(v.first()), number(v.last()), number(q1), number(q3), number(sd));
        if (mean > md * 1.15) a.text += QStringLiteral(" The average is above the median: a few large values pull it up.");
        else if (mean < md * 0.85) a.text += QStringLiteral(" The average is below the median: a few small values pull it down.");
        if (missing > 0) a.text += QStringLiteral(" %1 row(s) have no value.").arg(missing);
        return;
    }
    a.status = AiAnswer::Clarify;
    a.text = QStringLiteral("I did not understand what to work out. Try for example \"total amount by region\".");
}

// ---------------------------------------------------------------- summaries of the ready-made actions

QString SmartEngine::summarize(const QString &what, const QStringList &facts)
{
    // The findings come most important first (critical, then warnings, then the rest), after one overview
    // sentence that the report shows right below the summary anyway. The summary names the two findings
    // that matter most, so a reader who stops here still knows what to look at.
    Q_UNUSED(what);
    if (facts.isEmpty()) return QString();
    QStringList picked;
    const int start = facts.size() >= 3 ? 1 : 0;
    for (int i = start; i < facts.size() && picked.size() < 2; ++i) {
        QString f = facts.at(i).simplified();
        const int cut = f.indexOf(QLatin1String(" What to do:"));
        if (cut > 0) f = f.left(cut);
        if (f.endsWith(QLatin1Char(':')) || f.size() < 12) continue;   // a lead-in to a list, not a finding
        if (!f.endsWith(QLatin1Char('.'))) f += QLatin1Char('.');
        if (!picked.contains(f)) picked << f;
    }
    if (picked.isEmpty()) return QString();
    return (picked.size() == 1 ? QStringLiteral("Key point: ") : QStringLiteral("Key points: ")) + picked.join(QLatin1Char(' '));
}

// ---------------------------------------------------------------- the assistant's entry point in this edition

AiAnswer AiAssistant::askBuiltIn(AiAnswer a)
{
    const AiCatalog &cat = catalog();
    emit progress(tr("Working it out from your data..."));
    SmartEngine engine(m_db, cat);
    // spelling: data names first, but never turn a word the engine understands into a data name ("predict" is no "Product")
    QList<AiText::Correction> fixes;
    a.corrections.clear();
    foreach (const AiText::Correction &c, AiText::corrections(a.question, cat.vocabulary)) {
        const QString kw = SmartEngine::fixKeywords(c.from).toLower();
        if (SmartEngine::isKeyword(c.from) || (kw != c.from && kw != c.to.toLower() && kw != QString(c.to).replace(QLatin1Char('_'), QLatin1Char(' ')).toLower())) continue;
        fixes << c;
        a.corrections << QStringLiteral("%1 -> %2").arg(c.from, c.to);
    }
    QStringList kwFixes;
    const QString understood = SmartEngine::fixKeywords(AiText::applyCorrections(a.question, fixes), &kwFixes);
    foreach (const QString &f, kwFixes) if (!a.corrections.contains(f)) a.corrections << f;
    SmPlan p = engine.plan(understood, m_lastPlan.data());
    // "analyse the customers table", "give me insights on sales": the full analysis report of that table
    static const QRegularExpression analysisWords(QStringLiteral("\\b(analy[sz]\\w*|insights?|explore|examine|investigate|review|assess|evaluate|"
                                                                 "health ?check|look into|tell me about)\\b"),
                                                  QRegularExpression::CaseInsensitiveOption);
    if (analysisWords.match(understood).hasMatch() && !p.explicitParts.contains(QStringLiteral("special"))
        && !p.explicitParts.contains(QStringLiteral("agg")) && p.kind != QLatin1String("offtopic")) {
        AiAction act;
        act.kind = QStringLiteral("report");
        act.table = p.table;
        act.label = tr("Analysis report: %1").arg(p.table);
        const QString question = a.question;
        const QStringList corr = a.corrections;
        AiAnswer r = runActionInner(act);
        r.question = question;
        r.corrections = corr;
        return r;
    }
    engine.answer(p, a);
    if (a.status == AiAnswer::Answered) m_lastPlan = QSharedPointer<SmPlan>(new SmPlan(p));
    if (a.status == AiAnswer::OffTopic)
        a.text = tr("I can only answer questions about the data in this app (tables: %1). Please ask about that data, for example \"%2\".")
                     .arg(cat.tables.join(QStringLiteral(", ")), suggestions().value(0));
    return a;
}

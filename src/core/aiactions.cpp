// Ready-made analyses of the AI data assistant ("Analysis report", "Find red flags", "Critical
// issues", "Recommendations", "Top / bottom performers", "Trends", "Issues in <column>").
//
// The user picks one instead of typing a question. Every finding is computed here with SQL queries
// and the analyzer, so it is right and it works even without the AI model (weak PCs, no AI pack).
// When the model is available it only writes a short summary of the findings, and every number in
// that summary is checked against the findings before it is shown.
#include "aiassistant.h"
#ifdef SGAB_NO_LLM
#include "smartengine.h"
#endif
#include "compat.h"
#include "theme.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace {

QString q(const QString &name) { return Database::quoteIdent(name); }
QString pretty(const QString &name) { return QString(name).replace(QLatin1Char('_'), QLatin1Char(' ')); }
// numbers with thousands separators ("665,405.06"); the number check reads them back
QString num(double v)
{
    static const QLocale en(QLocale::English);
    if (v == std::floor(v) && std::fabs(v) < 1e15) return en.toString(qint64(v));
    return en.toString(v, 'f', 2);
}
QString pct(double part, double whole)
{
    if (whole == 0) return QStringLiteral("0%");
    const double p = 100.0 * part / whole;
    if (p != 0 && std::fabs(p) < 1) return QString::number(p, 'f', 1) + QLatin1Char('%');
    return QString::number(qRound(p)) + QLatin1Char('%');
}
// "down 73%" / "up 12%": a change said plainly, so a summary cannot turn "27% of" into "a 27% drop"
QString change(double from, double to)
{
    if (from == 0) return QString();
    const int p = qRound(100.0 * (to - from) / std::fabs(from));
    return p < 0 ? QObject::tr("down %1%").arg(-p) : p > 0 ? QObject::tr("up %1%").arg(p) : QObject::tr("unchanged");
}
QString esc(const QString &s) { return s.toHtmlEscaped(); }

bool isIdName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(^|_|\\s)(id|no|nr|num|number|code|key|zip|postcode|phone|year)$"),
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression camel(QStringLiteral("[a-z](ID|Id|No|Code)$"));
    return name == QLatin1String("_id") || re.match(name).hasMatch() || camel.match(name).hasMatch();
}

int measureRank(const QString &name)
{
    static const QRegularExpression r0(QStringLiteral("amount|revenue|sales|turnover|income|profit|total|value"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression r1(QStringLiteral("cost|spend|price|balance|budget|limit|salary|wage"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression r2(QStringLiteral("quantity|qty|units|score|count|hours|orders"), QRegularExpression::CaseInsensitiveOption);
    if (r0.match(name).hasMatch()) return 0;
    if (r1.match(name).hasMatch()) return 1;
    if (r2.match(name).hasMatch()) return 2;
    return 3;
}

int groupRank(const QString &name)
{
    // people first ("top performers" are usually sales reps or employees), then customers, products, places
    static const QRegularExpression r0(QStringLiteral("rep\\b|rep$|seller|salesperson|employee|agent|staff|manager|team|owner|person|worker|operator|driver"),
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression r1(QStringLiteral("customer|client|account|member|student|patient"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression r2(QStringLiteral("product|item|store|shop|branch|supplier|vendor|project|service|name"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression r3(QStringLiteral("region|area|city|country|state|category|segment|department|type|channel|class|group|zone"),
                                       QRegularExpression::CaseInsensitiveOption);
    if (r0.match(name).hasMatch()) return 0;
    if (r1.match(name).hasMatch()) return 1;
    if (r2.match(name).hasMatch()) return 2;
    if (r3.match(name).hasMatch()) return 3;
    return 4;
}

// What the columns of a table are good for.
struct Profile {
    QString table;
    qint64 rows = 0;
    int columns = 0;
    QString measure;        // the main number column (Amount, Revenue...)
    QStringList numbers;    // number columns that are not ids
    QStringList groups;     // text columns to group by, best first (Sales_Rep, Region...)
    QString date;
    QString target, actual; // a target column and the column it is a target for
    QString label;          // a text column that names the rows (for the targets check)
    QString status;         // a status column (On track / Below target)
};

Profile profileOf(const TableAnalysis &an)
{
    Profile p;
    p.table = an.table;
    p.rows = an.rows;
    QList<QPair<int, QString> > measures, groups;
    int order = 0;
    foreach (const ColumnStats &c, an.columns) {
        if (c.name == QLatin1String("_id")) continue;
        ++p.columns;
        ++order;
        if (c.kind == QLatin1String("numeric") && !isIdName(c.name)) {
            p.numbers << c.name;
            measures << qMakePair(measureRank(c.name) * 1000 + order, c.name);
        } else if (c.kind == QLatin1String("date")) {
            if (p.date.isEmpty()) p.date = c.name;
        } else if (c.kind == QLatin1String("text")) {
            if (p.label.isEmpty() && !isIdName(c.name)) p.label = c.name;
            if (p.status.isEmpty() && c.name.contains(QRegularExpression(QStringLiteral("status|state|flag|condition"), QRegularExpression::CaseInsensitiveOption)))
                p.status = c.name;
            else if (!isIdName(c.name) && c.distinct >= 2 && c.distinct <= 50 && (c.distinct < an.rows || an.rows <= 50))
                groups << qMakePair(groupRank(c.name) * 1000 + order, c.name);
        }
    }
    std::sort(measures.begin(), measures.end());
    std::sort(groups.begin(), groups.end());
    for (int i = 0; i < groups.size(); ++i) p.groups << groups.at(i).second;
    // a target column and the number it is a target for (Revenue vs Target)
    static const QRegularExpression targetRe(QStringLiteral("target|goal|budget|plan|quota|forecast"), QRegularExpression::CaseInsensitiveOption);
    foreach (const QString &n, p.numbers)
        if (p.target.isEmpty() && targetRe.match(n).hasMatch()) p.target = n;
    if (!p.target.isEmpty()) {
        int best = 99;
        foreach (const QString &n, p.numbers) {
            if (n == p.target || targetRe.match(n).hasMatch()) continue;
            int r = measureRank(n);
            if (n.contains(QRegularExpression(QStringLiteral("actual|achieved|real"), QRegularExpression::CaseInsensitiveOption))) r = -1;
            if (r < best) { best = r; p.actual = n; }
        }
        if (p.actual.isEmpty()) p.target.clear();
    }
    for (int i = 0; i < measures.size(); ++i)
        if (measures.at(i).second != p.target) { p.measure = measures.at(i).second; break; }
    if (p.measure.isEmpty() && !measures.isEmpty()) p.measure = measures.first().second;
    return p;
}

QString groupExpr(const QString &col) { return QStringLiteral("MIN(TRIM(%1))").arg(q(col)); }
QString groupWhere(const QString &col) { return QStringLiteral("%1 IS NOT NULL AND TRIM(%1) <> ''").arg(q(col)); }

// SUM of the measure per group, highest first (spellings that differ only by case or spaces are one group).
QString groupSql(const Profile &p, const QString &group, bool desc, int limit)
{
    return QStringLiteral("SELECT %1 AS %2, ROUND(SUM(%3), 2) AS %4, COUNT(*) AS \"Rows\", ROUND(AVG(%3), 2) AS %5 FROM %6 WHERE %7 "
                          "GROUP BY LOWER(TRIM(%8)) ORDER BY 2 %9%10")
        .arg(groupExpr(group), q(group), q(p.measure), q(QStringLiteral("Total_") + p.measure), q(QStringLiteral("Average_") + p.measure),
             q(p.table), groupWhere(group), q(group), desc ? QStringLiteral("DESC") : QStringLiteral("ASC"))
        .arg(limit > 0 ? QStringLiteral(" LIMIT %1").arg(limit) : QString());
}

QString trendSql(const Profile &p)
{
    return QStringLiteral("SELECT strftime('%Y-%m', %1) AS \"Month\", ROUND(SUM(%2), 2) AS %3, COUNT(*) AS \"Rows\" FROM %4 "
                          "WHERE date(%1) IS NOT NULL GROUP BY 1 ORDER BY 1")
        .arg(q(p.date), q(p.measure), q(QStringLiteral("Total_") + p.measure), q(p.table));
}

QString levelName(int level)
{
    return level >= 3 ? QObject::tr("Critical") : level == 2 ? QObject::tr("Warning") : QObject::tr("Info");
}

QString levelHtml(int level)
{
    const QString token = level >= 3 ? QStringLiteral("danger") : level == 2 ? QStringLiteral("warning") : QStringLiteral("muted");
    return QStringLiteral("<b style='color:%1'>%2</b>").arg(Theme::c(token), esc(levelName(level).toUpper()));
}

#if defined(SGAB_NO_LLM) && defined(__GNUC__)
__attribute__((unused))
#endif
QJsonObject msg(const QString &role, const QString &content)
{
    QJsonObject o;
    o[QStringLiteral("role")] = role;
    o[QStringLiteral("content")] = content;
    return o;
}

// Builds the text and the HTML of an action answer side by side.
struct Report {
    QStringList text;
    QString html;
    QStringList facts;   // what the model may summarize (and the only numbers it may use)
    void heading(const QString &h)
    {
        text << QString() << h.toUpper();
        html += QStringLiteral("<p style='margin-top:8px; margin-bottom:2px'><b>%1</b></p>").arg(esc(h));
    }
    void para(const QString &s, bool fact = true)
    {
        text << s;
        html += QStringLiteral("<p style='margin-top:2px; margin-bottom:2px'>%1</p>").arg(esc(s));
        if (fact) facts << s;
    }
    void bullets(const QStringList &items, const QStringList &prefixHtml = QStringList(), bool fact = true)
    {
        if (items.isEmpty()) return;
        html += QStringLiteral("<ul style='margin-top:0px; margin-bottom:2px; margin-left:-20px'>");
        for (int i = 0; i < items.size(); ++i) {
            const QString pre = prefixHtml.value(i);
            text << QStringLiteral("- ") + items.at(i);
            html += QStringLiteral("<li>%1%2</li>").arg(pre.isEmpty() ? QString() : pre + QStringLiteral(" &nbsp;"), esc(items.at(i)));
            if (fact) facts << items.at(i);
        }
        html += QStringLiteral("</ul>");
    }
};

QueryResult findingsTable(const QList<AiFinding> &fs)
{
    QueryResult r;
    r.columns << QStringLiteral("Level") << QStringLiteral("Area") << QStringLiteral("Column") << QStringLiteral("Finding") << QStringLiteral("What to do");
    foreach (const AiFinding &f, fs) r.rows << (QVariantList() << levelName(f.level) << f.area << f.column << f.text << f.action);
    return r;
}

} // namespace

// ---------------------------------------------------------------- AiAction

QString AiAction::key() const
{
    QStringList parts;
    parts << kind << table << column << value;
    for (int i = 0; i < parts.size(); ++i) parts[i] = QString::fromLatin1(parts.at(i).toUtf8().toPercentEncoding());
    return parts.join(QLatin1Char('|'));
}

AiAction AiAction::fromKey(const QString &key)
{
    AiAction a;
    QStringList parts = key.split(QLatin1Char('|'));
    for (int i = 0; i < parts.size(); ++i) parts[i] = QString::fromUtf8(QByteArray::fromPercentEncoding(parts.at(i).toLatin1()));
    a.kind = parts.value(0);
    a.table = parts.value(1);
    a.column = parts.value(2);
    a.value = parts.value(3);
    return a;
}

// ---------------------------------------------------------------- off-limits subjects

QString AiText::offLimitsSubject(const QString &text, const QHash<QString, Correction> &vocabulary)
{
    // Subjects the assistants never handle, whatever else the request says. A word that the data
    // itself uses (a table, column or value, e.g. a "Weather" column) is allowed.
    static QSet<QString> words;
    static QStringList phrases;
    if (words.isEmpty()) {
        const char *w[] = {"news", "headline", "headlines", "weather", "forecast", "politics", "political", "president", "election",
                           "elections", "government", "minister", "celebrity", "celebrities", "gossip", "football", "soccer", "basketball",
                           "baseball", "cricket", "nba", "nfl", "fifa", "olympics", "movie", "movies", "film", "films", "song", "songs",
                           "lyrics", "music", "recipe", "recipes", "cooking", "joke", "jokes", "poem", "poems", "poetry", "essay", "novel",
                           "translate", "translation", "horoscope", "zodiac", "astrology", "religion", "religious", "bible", "facebook",
                           "instagram", "twitter", "tiktok", "youtube", "whatsapp", "snapchat", "reddit", "linkedin", "dating", "girlfriend",
                           "boyfriend", "wife", "husband", "bitcoin", "crypto", "cryptocurrency", "lottery", "homework", "chatgpt",
                           "programming", "javascript", "python", "symptoms", "diagnosis", "medicine", "vacation", "tourist", "wikipedia",
                           "google", "trivia", "riddle", 0};
        for (int i = 0; w[i]; ++i) words.insert(QLatin1String(w[i]));
        phrases << QStringLiteral("social media") << QStringLiteral("social network") << QStringLiteral("world cup") << QStringLiteral("stock market")
                << QStringLiteral("stock price") << QStringLiteral("share price") << QStringLiteral("capital of") << QStringLiteral("who is ")
                << QStringLiteral("who was ") << QStringLiteral("who won") << QStringLiteral("tell me about yourself") << QStringLiteral("meaning of life")
                << QStringLiteral("how are you") << QStringLiteral("current events") << QStringLiteral("what time is it") << QStringLiteral("write a story")
                << QStringLiteral("write code") << QStringLiteral("write a program") << QStringLiteral("relationship advice");
    }
    const QString low = QLatin1Char(' ') + AiText::words(text).join(QLatin1Char(' ')) + QLatin1Char(' ');
    foreach (const QString &w, AiText::words(text)) {
        if (!words.contains(w)) continue;
#ifdef SGAB_NO_LLM
        if (w == QLatin1String("forecast")) continue;   // this edition forecasts the user's numbers (a weather forecast still says "weather")
#endif
        if (vocabulary.contains(w) || (w.endsWith(QLatin1Char('s')) && vocabulary.contains(w.left(w.size() - 1)))) continue;
        return w;
    }
    foreach (const QString &ph, phrases) {
        if (!low.contains(QLatin1Char(' ') + ph)) continue;
        // "who is the best sales rep" is about the data: a name of the data after "who is" makes it so
        if (ph.startsWith(QLatin1String("who "))) {
            bool data = false;
            foreach (const QString &w, AiText::words(text))
                if (vocabulary.contains(w) && vocabulary.value(w).kind != QLatin1String("word")) data = true;
            static const QRegularExpression dataQ(QStringLiteral("\\b(best|worst|top|most|least|highest|lowest|biggest|smallest)\\b"));
            if (data || dataQ.match(low).hasMatch()) continue;
        }
        return ph.trimmed();
    }
    return QString();
}

// ---------------------------------------------------------------- analysis cache

const TableAnalysis &AiAssistant::analysis(const QString &table)
{
    if (!m_analyses.contains(table)) m_analyses.insert(table, Analyzer::analyze(*m_db, table));
    return m_analyses[table];
}

const QList<AiFinding> &AiAssistant::findings(const QString &table)
{
    if (m_findings.contains(table)) return m_findings[table];
    QList<AiFinding> out;
    if (!m_db || !m_db->hasTable(table)) { m_findings.insert(table, out); return m_findings[table]; }
    const TableAnalysis &an = analysis(table);
    const Profile p = profileOf(an);
    Database &db = *m_db;
    const QString t = q(table);
    const double rows = double(an.rows);
    auto add = [&out](int level, const QString &area, const QString &column, const QString &text, const QString &action) {
        AiFinding f;
        f.level = level; f.area = area; f.column = column; f.text = text; f.action = action;
        out << f;
    };
    const QString quality = tr("Data quality");
    if (an.rows == 0) {
        add(3, quality, QString(), tr("The table %1 has no rows.").arg(table), tr("Import the data again and check the header row."));
        m_findings.insert(table, out);
        return m_findings[table];
    }
    // ---- targets and status (the business red flags first)
    if (!p.target.isEmpty() && !p.actual.isEmpty()) {
        const QString label = p.label.isEmpty() ? QStringLiteral("_id") : p.label;
        QueryResult r = db.query(QStringLiteral("SELECT %1, %2, %3 FROM %4 WHERE %2 < %3 AND %3 > 0 ORDER BY (1.0 * %2 / %3)")
                                     .arg(q(label), q(p.actual), q(p.target), t));
        QStringList names;
        int worstLevel = 2;
        foreach (const QVariantList &row, r.rows) {
            const double a = row.value(1).toDouble(), g = row.value(2).toDouble();
            if (g > 0 && a < 0.8 * g) worstLevel = 3;
            names << tr("%1 (%2 %3 vs %4 %5, %6 of target)").arg(AiText::formatValue(row.value(0)), pretty(p.actual), num(a), pretty(p.target), num(g), pct(a, g));
        }
        if (!names.isEmpty())
            add(worstLevel, tr("Targets"), p.actual,
                tr("%1 of %2 rows are below target: %3.").arg(names.size()).arg(an.rows).arg(names.mid(0, 5).join(QStringLiteral("; "))),
                tr("Find out why %1 is behind and plan how to close the gap.").arg(AiText::formatValue(r.rows.first().value(0))));
    }
    if (!p.status.isEmpty()) {
        QueryResult r = db.query(QStringLiteral("SELECT TRIM(%1), COUNT(*) FROM %2 WHERE %1 IS NOT NULL GROUP BY LOWER(TRIM(%1))").arg(q(p.status), t));
        static const QRegularExpression bad(QStringLiteral("below|behind|risk|late|overdue|fail|critical|miss|declin|loss|reject|cancel|delay|problem|bad|off.?track"),
                                            QRegularExpression::CaseInsensitiveOption);
        foreach (const QVariantList &row, r.rows) {
            const QString v = row.value(0).toString();
            if (!bad.match(v).hasMatch()) continue;
            add(2, tr("Status"), p.status, tr("%1 row(s) have the status '%2'.").arg(row.value(1).toInt()).arg(v),
                tr("Review the rows marked '%1' first.").arg(v));
        }
    }
    // ---- performance: weak groups, dependence on one group
    for (int gi = 0; gi < p.groups.size() && gi < 2 && !p.measure.isEmpty(); ++gi) {
        const QString g = p.groups.at(gi);
        QueryResult r = db.query(groupSql(p, g, true, 0));
        if (!r.ok() || r.rows.size() < 3) continue;
        double total = 0;
        foreach (const QVariantList &row, r.rows) total += row.value(1).toDouble();
        const double avg = total / r.rows.size();
        const QVariantList last = r.rows.last(), first = r.rows.first();
        const double lowV = last.value(1).toDouble();
        if (avg > 0 && lowV < 0.6 * avg)
            add(2, tr("Performance"), g,
                tr("%1 '%2' has the lowest %3: %4, only %5 of the average per %1 (%6).")
                    .arg(pretty(g), last.value(0).toString(), pretty(p.measure), num(lowV), pct(lowV, avg), num(QString::number(avg, 'f', 2).toDouble())),
                tr("Look into why '%1' is behind, and compare it with '%2' (%3).").arg(last.value(0).toString(), first.value(0).toString(), num(first.value(1).toDouble())));
        if (r.rows.size() >= 4 && total > 0 && first.value(1).toDouble() >= 0.5 * total)
            add(1, tr("Performance"), g, tr("%1 '%2' brings %3 of all %4 (%5 of %6).").arg(pretty(g), first.value(0).toString(), pct(first.value(1).toDouble(), total),
                                                                                     pretty(p.measure), num(first.value(1).toDouble()), num(total)),
                tr("The results depend heavily on '%1'; spread the risk.").arg(first.value(0).toString()));
    }
    // ---- trend: a drop in the last month
    if (!p.date.isEmpty() && !p.measure.isEmpty()) {
        QueryResult r = db.query(trendSql(p));
        if (r.ok() && r.rows.size() >= 3) {
            const QVariantList prev = r.rows.at(r.rows.size() - 2), last = r.rows.last();
            const double a = prev.value(1).toDouble(), b = last.value(1).toDouble();
            if (a > 0 && b < 0.7 * a) {
                const int lastDay = db.scalar(QStringLiteral("SELECT CAST(strftime('%d', MAX(date(%1))) AS INTEGER) FROM %2").arg(q(p.date), t)).toInt();
                const bool partial = lastDay > 0 && lastDay < 20;
                add(partial ? 1 : (b < 0.5 * a ? 3 : 2), tr("Trend"), p.measure,
                    tr("%1 dropped %2 in %3: from %4 in %5 to %6%7.")
                        .arg(pretty(p.measure), change(a, b).replace(QObject::tr("down "), QString()), last.value(0).toString(), num(a), prev.value(0).toString(), num(b),
                             partial ? tr("; the data of %1 may not be complete yet").arg(last.value(0).toString()) : QString()),
                    tr("Check what changed in %1.").arg(last.value(0).toString()));
            }
        }
    }
    // ---- data quality
    if (an.duplicateRows > 0)
        add(an.duplicateRows * 20 > an.rows ? 3 : 2, quality, QString(),
            tr("%1 duplicate row(s): the same values in every column.").arg(an.duplicateRows),
            tr("Remove the duplicates so they are not counted twice in the totals."));
    foreach (const ColumnStats &c, an.columns) {
        if (c.name == QLatin1String("_id")) continue;
        const QString name = pretty(c.name);
        if (c.kind == QLatin1String("empty")) {
            add(1, quality, c.name, tr("The column %1 is completely empty.").arg(name), tr("Fill it in or remove the column."));
            continue;
        }
        const bool important = c.name == p.measure || p.groups.mid(0, 2).contains(c.name) || c.name == p.date || c.name == p.target || c.name == p.actual;
        const int missing = db.scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE %2 IS NULL OR TRIM(CAST(%2 AS TEXT)) = ''").arg(t, q(c.name))).toInt();
        if (missing > 0) {
            const double share = 100.0 * missing / rows;
            add(share >= 30 ? 3 : (important ? 2 : 1), quality, c.name,
                tr("%1 of %2 rows (%3) have no %4.").arg(missing).arg(an.rows).arg(pct(missing, rows), name),
                c.name == p.measure ? tr("Fill in the missing %1 values, otherwise the totals are too low.").arg(name)
                                    : tr("Fill in the missing %1 values, otherwise these rows are left out when results are shown per %1.").arg(name));
        }
        if (c.kind == QLatin1String("text") && c.distinct <= 500) {
            QueryResult r = db.query(QStringLiteral("SELECT GROUP_CONCAT(%1, '\x1f') FROM %2 WHERE %1 IS NOT NULL AND TRIM(%1) <> '' GROUP BY LOWER(TRIM(%1)) "
                                                    "HAVING COUNT(DISTINCT %1) > 1").arg(q(c.name), t));
            if (r.ok() && !r.rows.isEmpty()) {
                QStringList example;
                QHash<QString, int> counts;
                foreach (const QString &v, r.rows.first().value(0).toString().split(QChar(0x1f))) {
                    if (!example.contains(v)) example << v;
                    counts[v] += 1;
                }
                std::stable_sort(example.begin(), example.end(), [&counts](const QString &x, const QString &y) { return counts.value(x) > counts.value(y); });
                QStringList quoted;
                foreach (const QString &v, example.mid(0, 3)) quoted << QLatin1Char('\'') + v + QLatin1Char('\'');
                add(p.groups.contains(c.name) ? 2 : 1, quality, c.name,
                    tr("%1 is written in different ways for %2 value(s), e.g. %3, so they can be counted as separate groups.")
                        .arg(name).arg(r.rows.size()).arg(quoted.join(QStringLiteral(" / "))),
                    tr("Use one spelling for each %1 value (for example '%2').").arg(name, example.first().trimmed()));
            }
            if (c.numericAsText > 0 && c.numericAsText * 10 >= c.count * 8)
                add(2, quality, c.name, tr("%1 holds numbers stored as text (%2 of %3 values).").arg(name).arg(c.numericAsText).arg(c.count),
                    tr("Correct the values that are not numbers so %1 can be added up.").arg(name));
        }
        if (c.kind == QLatin1String("numeric") && !isIdName(c.name)) {
            const int textValues = db.scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE typeof(%2) = 'text' AND TRIM(%2) <> ''").arg(t, q(c.name))).toInt();
            if (textValues > 0)
                add(2, quality, c.name, tr("%1 value(s) of %2 are text, not numbers, so they are left out of sums and averages.").arg(textValues).arg(name),
                    tr("Correct these %1 values.").arg(name));
            const int negatives = db.scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE typeof(%2) IN ('integer','real') AND %2 < 0").arg(t, q(c.name))).toInt();
            if (negatives > 0 && c.mean > 0)
                add(c.name == p.measure ? 2 : 1, quality, c.name, tr("%1 row(s) have a negative %2 (lowest %3).").arg(negatives).arg(name, num(c.min)),
                    tr("Check whether these are returns or refunds, or typing mistakes."));
            if (c.outliers > 0 && c.q3 > c.q1) {
                const double iqr = c.q3 - c.q1, lo = c.q1 - 1.5 * iqr, hi = c.q3 + 1.5 * iqr;
                const double loR = QString::number(lo, 'f', 2).toDouble(), hiR = QString::number(hi, 'f', 2).toDouble();
                const QString range = lo <= c.min ? tr("above %1, the normal maximum").arg(num(hiR))
                                    : hi >= c.max ? tr("below %1, the normal minimum").arg(num(loR))
                                                  : tr("outside the normal range %1 to %2").arg(num(loR), num(hiR));
                add((c.name == p.measure || c.outliers * 20 > c.count) ? 2 : 1, quality, c.name,
                    tr("%1 row(s) have an unusual %2, %3 (lowest %4, highest %5).")
                        .arg(c.outliers).arg(name, range, num(c.min), num(c.max)),
                    tr("Check these rows for typing mistakes (for example an extra zero)."));
            }
        }
        if (c.kind == QLatin1String("date")) {
            const int future = db.scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE date(%2) > date('now')").arg(t, q(c.name))).toInt();
            if (future > 0) add(2, quality, c.name, tr("%1 row(s) have a %2 in the future.").arg(future).arg(name), tr("Check these dates."));
            const int bad = db.scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE %2 IS NOT NULL AND TRIM(CAST(%2 AS TEXT)) <> '' AND date(%2) IS NULL").arg(t, q(c.name))).toInt();
            if (bad > 0) add(2, quality, c.name, tr("%1 value(s) of %2 are not valid dates.").arg(bad).arg(name), tr("Correct them to dates (YYYY-MM-DD)."));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const AiFinding &a, const AiFinding &b) { return a.level > b.level; });
    m_findings.insert(table, out);
    return m_findings[table];
}

// ---------------------------------------------------------------- the list of actions

QList<AiAction> AiAssistant::actions(int max)
{
    QList<AiAction> out;
    if (!m_db || !m_db->isOpen()) return out;
    const AiCatalog &cat = catalog();
    QList<QPair<qint64, QString> > bySize;
    foreach (const QString &t, cat.tables) bySize << qMakePair(-m_db->rowCount(t), t);
    std::sort(bySize.begin(), bySize.end());
    if (bySize.isEmpty()) return out;
    const QString main = bySize.first().second;
    const Profile p = profileOf(analysis(main));
    auto make = [&](const QString &kind, const QString &label, const QString &hint, const QString &column = QString(), const QString &value = QString()) {
        AiAction a;
        a.kind = kind; a.table = main; a.column = column; a.value = value; a.label = label; a.hint = hint;
        out << a;
    };
    make(QStringLiteral("report"), tr("Analysis report"), tr("A report on %1: key figures, best and worst, trend, red flags and recommendations").arg(main));
    make(QStringLiteral("redflags"), tr("Find red flags"), tr("Everything in %1 that looks wrong or risky, most serious first").arg(main));
    make(QStringLiteral("critical"), tr("Critical issues"), tr("Only the most serious problems in %1").arg(main));
    make(QStringLiteral("recommend"), tr("Recommendations"), tr("What to do next, based on the findings in %1").arg(main));
    if (!p.measure.isEmpty() && !p.groups.isEmpty()) {
        make(QStringLiteral("top"), tr("Top performers"), tr("Best %1 by total %2").arg(pretty(p.groups.first()), pretty(p.measure)), p.groups.first(), p.measure);
        make(QStringLiteral("bottom"), tr("Bottom performers"), tr("Weakest %1 by total %2").arg(pretty(p.groups.first()), pretty(p.measure)), p.groups.first(), p.measure);
    }
    if (!p.measure.isEmpty() && !p.date.isEmpty())
        make(QStringLiteral("trend"), tr("Trends"), tr("%1 per month, best and worst months, change over time").arg(pretty(p.measure)), p.date, p.measure);
    if (p.groups.size() > 1 && !p.measure.isEmpty())
        make(QStringLiteral("top"), tr("Compare by %1").arg(pretty(p.groups.at(1))), tr("Total %1 per %2").arg(pretty(p.measure), pretty(p.groups.at(1))), p.groups.at(1), p.measure);
    // columns with problems
    QStringList cols;
    foreach (const AiFinding &f, findings(main))
        if (f.level >= 2 && !f.column.isEmpty() && !cols.contains(f.column) && f.area == tr("Data quality")) cols << f.column;
    foreach (const QString &c, cols.mid(0, 3))
        make(QStringLiteral("issues"), tr("Issues in %1").arg(pretty(c)), tr("The rows with problems in %1 of %2").arg(pretty(c), main), c);
    // the other tables
    for (int i = 1; i < bySize.size() && i < 3; ++i) {
        AiAction a;
        a.kind = QStringLiteral("report");
        a.table = bySize.at(i).second;
        a.label = tr("Report on %1").arg(a.table);
        a.hint = tr("A report on the %1 table").arg(a.table);
        out << a;
    }
    return out.mid(0, max);
}

AiAction AiAssistant::actionFor(const QString &questionIn)
{
    AiAction none;
    if (!m_db || !m_db->isOpen()) return none;
    const AiCatalog &cat = catalog();
    QString question = AiText::applyCorrections(questionIn, AiText::corrections(questionIn, cat.vocabulary)).toLower();
    {
        // misspelled action words: "critcal isues", "reccomendations", "trnds"
        static const char *kw[] = {"critical", "issues", "issue", "problems", "problem", "errors", "mistakes", "recommendations", "recommend",
                                   "suggestions", "report", "overview", "summary", "summarize", "flags", "trends", "trend", "performers",
                                   "performer", "underperforming", "urgent", "serious", "risks", 0};
        QStringList out;
        foreach (const QString &w, AiText::words(question)) {
            QString best = w;
            if (w.size() >= 4 && !cat.vocabulary.contains(w)) {
                int bestD = w.size() <= 5 ? 2 : 3;
                for (int i = 0; kw[i]; ++i) {
                    const QString k = QLatin1String(kw[i]);
                    if (k.at(0) != w.at(0)) continue;
                    const int d = AiText::editDistance(w, k);
                    if (d < bestD && d <= qMax(1, k.size() / 4)) { bestD = d; best = k; }
                }
            }
            out << best;
        }
        question = out.join(QLatin1Char(' '));
    }
    // words of a table's name are not requests: "the RegionSummary table" is no "summary"
    foreach (const QString &t, cat.tables) {
        QString spaced = t;
        spaced.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])")), QStringLiteral("\\1 \\2"));
        spaced.replace(QLatin1Char('_'), QLatin1Char(' '));
        spaced = spaced.toLower().simplified();
        if (spaced.contains(QLatin1Char(' ')))
            question.replace(QRegularExpression(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(spaced))), t.toLower());
    }
    struct Rule { const char *re; const char *kind; };
    static const Rule rules[] = {
        {"red.?flags?|warning signs?|\\brisks?\\b|anything (wrong|odd|strange|suspicious)", "redflags"},
        {"\\b(critical|urgent|serious|severe|crucial)\\b", "critical"},
        {"recomm?end|reccom|suggestions?|advi[cs]e|what should (i|we) (do|improve|fix)|how (can|could|do) (i|we) improve|next steps?", "recommend"},
        {"\\b(top|best|strongest|leading) performers?|who performs? best|best performing", "top"},
        {"\\b(bottom|worst|weakest|lowest|poor|under) ?performers?|underperform|who performs? (worst|badly)|worst performing", "bottom"},
        {"\\btrends?\\b|over time|month (by|over) month|seasonal", "trend"},
        {"\\b(issues?|problems?|errors?|mistakes?|data quality|wrong values?|bad data)\\b", "issues"},
        {"\\b(report|overview|summary|summari[sz]e)\\b", "report"},
        {0, 0}};
    QString kind;
    for (int i = 0; rules[i].re; ++i)
        if (question.contains(QRegularExpression(QString::fromLatin1(rules[i].re)))) { kind = QString::fromLatin1(rules[i].kind); break; }
    if (kind.isEmpty()) return none;
    // which table and column it names
    QString table, column;
    foreach (const QString &w, AiText::words(question)) {
        if (!cat.vocabulary.contains(w)) continue;
        const AiText::Correction c = cat.vocabulary.value(w);
        if (c.kind == QLatin1String("table") && table.isEmpty()) table = c.to;
        if (c.kind == QLatin1String("column") && column.isEmpty()) { column = c.to; if (table.isEmpty()) table = c.where.section(QLatin1Char('.'), 0, 0); }
    }
    QList<AiAction> all = actions(50);
    if (all.isEmpty()) return none;
    if (table.isEmpty()) table = all.first().table;
    if (kind == QLatin1String("issues")) {
        if (column.isEmpty()) kind = QStringLiteral("redflags");
        else {
            AiAction a;
            a.kind = kind; a.table = table; a.column = column;
            a.label = tr("Issues in %1").arg(pretty(column));
            return a;
        }
    }
    foreach (const AiAction &a, all)
        if (a.kind == kind && a.table == table) return a;
    if (kind == QLatin1String("top") || kind == QLatin1String("bottom") || kind == QLatin1String("trend")) {
        // not possible for this table (no number or group column): give the report instead
        if (all.first().table == table) return all.first();
    }
    AiAction a;
    a.kind = kind;
    a.table = table;
    a.label = kind;
    return a;
}

// ---------------------------------------------------------------- running an action

AiAnswer AiAssistant::runAction(const AiAction &action)
{
    QElapsedTimer timer;
    timer.start();
    AiAnswer a = runActionInner(action);
    a.seconds = timer.elapsed() / 1000.0;
    return a;
}

QString AiAssistant::summarize(const QString &what, const QStringList &facts, QString *error)
{
#ifdef SGAB_NO_LLM
    Q_UNUSED(error);
    return m_setup.support == AiSetup::Disabled ? QString() : SmartEngine::summarize(what, facts);
#else
    m_lastSummaryWhat = what;
    m_lastSummaryFacts = facts.mid(0, 40);
    if (!m_setup.usable()) return QString();
    if (!m_engine) m_engine = AiEngine::shared();
    emit progress(tr("Preparing the AI engine..."));
    if (!m_engine->ensureStarted(runSetup(), error)) return QString();
    emit progress(tr("Writing the summary..."));
    return m_engine->chat(summarizeMessages(what, facts), QJsonObject(), 260, error);
#endif
}

QJsonArray AiAssistant::summarizeMessages(const QString &what, const QStringList &facts) const
{
    const QString system = specializedPrompts() ? QStringLiteral("SGAB analyst: summarize.") : QStringLiteral(
        "You write a short summary of findings about the user's own business data for a manager, in 2 or 3 plain sentences. "
        "Start with the most important finding. Use ONLY the facts given and copy every number exactly as written; do not "
        "calculate new numbers, do not round, do not guess and do not add anything that is not given. No markdown, no lists.");
    QJsonArray messages;
    messages << msg(QStringLiteral("system"), system)
             << msg(QStringLiteral("user"), QStringLiteral("Summarize: %1\n\nFindings:\n- %2").arg(what, facts.mid(0, 40).join(QStringLiteral("\n- "))));
    return messages;
}

AiAnswer AiAssistant::runActionInner(const AiAction &actionIn)
{
    AiAnswer a;
    AiAction action = actionIn;
    a.action = action.kind;
    a.question = action.label.isEmpty() ? action.kind : action.label;
    a.understood = a.question;
    if (!m_db || !m_db->isOpen()) { a.status = AiAnswer::NoData; a.text = tr("No database is open. Import an Excel file first."); return a; }
    const AiCatalog &cat = catalog();
    if (cat.tables.isEmpty()) { a.status = AiAnswer::NoData; a.text = tr("There is no data yet. Import an Excel or CSV file first."); return a; }
    if (action.table.isEmpty() || !cat.tables.contains(action.table)) {
        QList<AiAction> all = actions(1);
        action.table = all.isEmpty() ? cat.tables.first() : all.first().table;
    }
    const QString table = action.table;
    a.table = table;
    emit progress(tr("Checking %1...").arg(table));
    const TableAnalysis &an = analysis(table);
    const Profile p = profileOf(an);
    if (action.kind == QLatin1String("top") || action.kind == QLatin1String("bottom")) {
        if (action.column.isEmpty() && !p.groups.isEmpty()) action.column = p.groups.first();
        if (action.value.isEmpty()) action.value = p.measure;
    }
    if (action.kind == QLatin1String("trend")) {
        if (action.column.isEmpty()) action.column = p.date;
        if (action.value.isEmpty()) action.value = p.measure;
    }
    const QList<AiFinding> &fs = findings(table);
    Report rep;
    QString what;
    const QString k = action.kind;
    QList<AiFinding> shown;

    auto findingBullets = [&](const QList<AiFinding> &list, bool withAction) {
        QStringList items, pre;
        foreach (const AiFinding &f, list) {
            items << (withAction && !f.action.isEmpty() ? f.text + QLatin1Char(' ') + tr("What to do: %1").arg(f.action) : f.text);
            pre << levelHtml(f.level);
        }
        rep.bullets(items, pre);
    };
    auto countLevels = [&](int level) { int n = 0; foreach (const AiFinding &f, fs) if (f.level == level) ++n; return n; };

    if (k == QLatin1String("redflags")) {
        a.title = tr("Red flags in %1").arg(table);
        what = a.title;
        foreach (const AiFinding &f, fs) if (f.level >= 2) shown << f;
        if (shown.isEmpty()) {
            rep.para(tr("No red flags found in %1 (%2 rows checked).").arg(table).arg(an.rows));
            QList<AiFinding> info;
            foreach (const AiFinding &f, fs) if (f.level == 1) info << f;
            if (!info.isEmpty()) { rep.heading(tr("Worth knowing")); findingBullets(info.mid(0, 5), false); shown = info; }
        } else {
            rep.para(tr("%1 red flag(s) in %2 (%3 rows checked): %4 critical, %5 warning(s).")
                         .arg(shown.size()).arg(table).arg(an.rows).arg(countLevels(3)).arg(countLevels(2)));
            findingBullets(shown, true);
        }
        a.result = findingsTable(shown);
    } else if (k == QLatin1String("critical")) {
        a.title = tr("Critical issues in %1").arg(table);
        what = a.title;
        foreach (const AiFinding &f, fs) if (f.level >= 3) shown << f;
        if (shown.isEmpty()) {
            rep.para(tr("No critical issues found in %1 (%2 rows checked).").arg(table).arg(an.rows));
            QList<AiFinding> warn;
            foreach (const AiFinding &f, fs) if (f.level == 2) warn << f;
            if (!warn.isEmpty()) {
                rep.heading(tr("Not critical, but worth checking (%1)").arg(warn.size()));
                findingBullets(warn.mid(0, 4), true);
                shown = warn.mid(0, 4);
            }
        } else {
            rep.para(tr("%1 critical issue(s) in %2 need attention first.").arg(shown.size()).arg(table));
            findingBullets(shown, true);
        }
        a.result = findingsTable(shown);
    } else if (k == QLatin1String("recommend")) {
        a.title = tr("Recommendations for %1").arg(table);
        what = a.title;
        QStringList items, pre;
        QSet<QString> seen;
        foreach (const AiFinding &f, fs) {
            if (f.level < 2 || f.action.isEmpty() || seen.contains(f.action)) continue;
            seen.insert(f.action);
            items << f.action + QStringLiteral(" (") + f.text + QLatin1Char(')');
            pre << levelHtml(f.level);
            shown << f;
        }
        // business advice from the best and the weakest group, and the trend
        if (!p.measure.isEmpty() && !p.groups.isEmpty()) {
            QueryResult r = m_db->query(groupSql(p, p.groups.first(), true, 0));
            if (r.ok() && r.rows.size() >= 2) {
                double total = 0;
                foreach (const QVariantList &row, r.rows) total += row.value(1).toDouble();
                const double avg = QString::number(total / r.rows.size(), 'f', 2).toDouble();
                const QString g = pretty(p.groups.first()), m = pretty(p.measure);
                items << tr("Use '%1' as the example for the other %2 values: it has the highest %3 (%4).").arg(r.rows.first().value(0).toString(), g, m, num(r.rows.first().value(1).toDouble()));
                pre << levelHtml(1);
                items << tr("Support '%1': it has the lowest %2 (%3, the average per %4 is %5).").arg(r.rows.last().value(0).toString(), m, num(r.rows.last().value(1).toDouble()), g, num(avg));
                pre << levelHtml(1);
            }
        }
        if (!p.measure.isEmpty() && !p.date.isEmpty()) {
            QueryResult r = m_db->query(QStringLiteral("SELECT * FROM (%1) ORDER BY 2 DESC").arg(trendSql(p)));
            if (r.ok() && r.rows.size() >= 3) {
                items << tr("Learn from %1, the best month (%2 %3), and plan for months like %4 (%5).")
                             .arg(r.rows.first().value(0).toString(), pretty(p.measure), num(r.rows.first().value(1).toDouble()),
                                  r.rows.last().value(0).toString(), num(r.rows.last().value(1).toDouble()));
                pre << levelHtml(1);
            }
        }
        if (items.isEmpty()) rep.para(tr("No problems found in %1 that need action (%2 rows checked).").arg(table).arg(an.rows));
        else {
            rep.para(tr("%1 recommendation(s) for %2, most important first:").arg(items.size()).arg(table), false);
            rep.bullets(items, pre);
        }
        QueryResult r;
        r.columns << QStringLiteral("Priority") << QStringLiteral("Recommendation");
        for (int i = 0; i < items.size(); ++i) {
            const QString lv = pre.at(i).contains(QLatin1String("danger")) ? levelName(3) : pre.at(i).contains(QLatin1String("warning")) ? levelName(2) : levelName(1);
            r.rows << (QVariantList() << lv << items.at(i));
        }
        a.result = r;
    } else if (k == QLatin1String("top") || k == QLatin1String("bottom")) {
        if (action.column.isEmpty() || action.value.isEmpty()) {
            a.status = AiAnswer::Unanswerable;
            a.text = tr("%1 has no column to rank by (it needs a name column and a number column).").arg(table);
            return a;
        }
        Profile pp = p;
        pp.measure = action.value;
        const bool top = k == QLatin1String("top");
        const QString g = pretty(action.column), m = pretty(action.value);
        a.title = top ? tr("Top %1 by %2").arg(g, m) : tr("Bottom %1 by %2").arg(g, m);
        what = a.title;
        a.sql = groupSql(pp, action.column, top, 0);
        QueryResult r = m_db->query(a.sql);
        if (!r.ok() || r.rows.isEmpty()) { a.status = AiAnswer::NoRows; a.text = tr("No rows to rank."); a.sql = QString(); return a; }
        double total = 0;
        foreach (const QVariantList &row, r.rows) total += row.value(1).toDouble();
        const double avg = QString::number(total / r.rows.size(), 'f', 2).toDouble();
        rep.para(tr("%1 different %2 values; together %3 %4, %5 on average per %2.").arg(r.rows.size()).arg(g, num(total), m, num(avg)));
        QStringList items;
        for (int i = 0; i < r.rows.size() && i < 5; ++i) {
            const QVariantList row = r.rows.at(i);
            items << tr("%1. %2: %3 %4 (%5 of the total, %6 rows, %7 on average)")
                         .arg(i + 1).arg(row.value(0).toString(), num(row.value(1).toDouble()), m, pct(row.value(1).toDouble(), total))
                         .arg(row.value(2).toInt()).arg(num(row.value(3).toDouble()));
        }
        rep.bullets(items);
        if (r.rows.size() >= 2) {
            const QVariantList best = top ? r.rows.first() : r.rows.last(), worst = top ? r.rows.last() : r.rows.first();
            const double bv = best.value(1).toDouble(), wv = worst.value(1).toDouble();
            if (wv > 0) rep.para(tr("'%1' (%2) is %3 of '%4' (%5).").arg(worst.value(0).toString(), num(wv), pct(wv, bv), best.value(0).toString(), num(bv)));
        }
        const int missing = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM %1 WHERE %2 IS NULL OR TRIM(%2) = ''").arg(q(table), q(action.column))).toInt();
        if (missing > 0) rep.para(tr("Note: %1 row(s) have no %2 and are not in this ranking.").arg(missing).arg(g));
        a.result = r;
    } else if (k == QLatin1String("trend")) {
        if (action.column.isEmpty() || action.value.isEmpty()) {
            a.status = AiAnswer::Unanswerable;
            a.text = tr("%1 has no date and number columns, so there is no trend to show.").arg(table);
            return a;
        }
        Profile pp = p;
        pp.date = action.column;
        pp.measure = action.value;
        const QString m = pretty(action.value);
        a.title = tr("%1 per month").arg(m);
        what = tr("Trend of %1 per month in %2").arg(m, table);
        a.sql = trendSql(pp);
        QueryResult r = m_db->query(a.sql);
        if (!r.ok() || r.rows.isEmpty()) { a.status = AiAnswer::NoRows; a.text = tr("There are no valid dates to show a trend."); a.sql = QString(); return a; }
        int best = 0, worst = 0;
        for (int i = 1; i < r.rows.size(); ++i) {
            if (r.rows.at(i).value(1).toDouble() > r.rows.at(best).value(1).toDouble()) best = i;
            if (r.rows.at(i).value(1).toDouble() < r.rows.at(worst).value(1).toDouble()) worst = i;
        }
        const QVariantList first = r.rows.first(), last = r.rows.last();
        rep.para(tr("%1 months, from %2 to %3.").arg(r.rows.size()).arg(first.value(0).toString(), last.value(0).toString()));
        QStringList items;
        items << tr("Best month: %1 with %2 %3.").arg(r.rows.at(best).value(0).toString(), num(r.rows.at(best).value(1).toDouble()), m);
        items << tr("Weakest month: %1 with %2 %3.").arg(r.rows.at(worst).value(0).toString(), num(r.rows.at(worst).value(1).toDouble()), m);
        const double fv = first.value(1).toDouble(), lv = last.value(1).toDouble();
        if (r.rows.size() >= 2 && fv > 0)
            items << tr("From the first to the last month %1 went %2: from %3 in %4 to %5 in %6.").arg(m, change(fv, lv), num(fv), first.value(0).toString(), num(lv), last.value(0).toString());
        if (r.rows.size() >= 6) {
            const int h = r.rows.size() / 2;
            double a1 = 0, a2 = 0;
            for (int i = 0; i < h; ++i) a1 += r.rows.at(i).value(1).toDouble();
            for (int i = r.rows.size() - h; i < r.rows.size(); ++i) a2 += r.rows.at(i).value(1).toDouble();
            a1 = QString::number(a1, 'f', 2).toDouble();
            a2 = QString::number(a2, 'f', 2).toDouble();
            items << tr("The last %1 months brought %2 and the first %1 months %3, so the second half is %4 on the first.")
                         .arg(h).arg(num(a2), num(a1), change(a1, a2));
        }
        rep.bullets(items);
        foreach (const AiFinding &f, fs) if (f.area == tr("Trend")) shown << f;
        if (!shown.isEmpty()) { rep.heading(tr("Red flag")); findingBullets(shown, true); }
        a.result = r;
    } else if (k == QLatin1String("issues")) {
        const QString col = action.column;
        if (col.isEmpty() || !m_db->columnNames(table).contains(col)) {
            a.status = AiAnswer::Unanswerable;
            a.text = tr("%1 has no column called %2.").arg(table, col);
            return a;
        }
        a.title = tr("Issues in %1").arg(pretty(col));
        what = tr("Problems in the column %1 of %2").arg(pretty(col), table);
        foreach (const AiFinding &f, fs) if (f.column == col) shown << f;
        // the rows behind the problems
        QStringList conds;
        conds << QStringLiteral("%1 IS NULL OR TRIM(CAST(%1 AS TEXT)) = ''").arg(q(col));
        ColumnStats cs;
        foreach (const ColumnStats &c, an.columns) if (c.name == col) cs = c;
        if (cs.kind == QLatin1String("numeric")) {
            conds << QStringLiteral("typeof(%1) = 'text'").arg(q(col));
            conds << QStringLiteral("%1 < 0").arg(q(col));
            if (cs.q3 > cs.q1) {
                const double iqr = cs.q3 - cs.q1;
                conds << QStringLiteral("%1 < %2 OR %1 > %3").arg(q(col)).arg(cs.q1 - 1.5 * iqr, 0, 'f', 6).arg(cs.q3 + 1.5 * iqr, 0, 'f', 6);
            }
        } else if (cs.kind == QLatin1String("text")) {
            conds << QStringLiteral("%1 <> TRIM(%1)").arg(q(col));
            conds << QStringLiteral("LOWER(TRIM(%1)) IN (SELECT LOWER(TRIM(%1)) FROM %2 GROUP BY LOWER(TRIM(%1)) HAVING COUNT(DISTINCT %1) > 1) "
                                    "AND %1 <> (SELECT %1 FROM %2 AS b WHERE LOWER(TRIM(b.%1)) = LOWER(TRIM(%2.%1)) GROUP BY b.%1 ORDER BY COUNT(*) DESC, b.%1 LIMIT 1)")
                         .arg(q(col), q(table));
        } else if (cs.kind == QLatin1String("date")) {
            conds << QStringLiteral("date(%1) IS NULL OR date(%1) > date('now')").arg(q(col));
        }
        for (int i = 0; i < conds.size(); ++i) conds[i] = QLatin1Char('(') + conds.at(i) + QLatin1Char(')');
        a.sql = QStringLiteral("SELECT * FROM %1 WHERE %2 LIMIT 200").arg(q(table), conds.join(QStringLiteral(" OR ")));
        QueryResult r = m_db->query(a.sql);
        if (!r.ok()) { a.sql = QString(); r = QueryResult(); }
        if (shown.isEmpty()) rep.para(tr("No problems found in %1 (%2 rows checked).").arg(pretty(col)).arg(an.rows));
        else {
            rep.para(tr("%1 problem(s) found in %2:").arg(shown.size()).arg(pretty(col)), false);
            findingBullets(shown, true);
            if (!r.rows.isEmpty()) rep.para(tr("The %1 row(s) with these problems are listed in the table.").arg(r.rows.size()));
        }
        a.result = r;
    } else {   // report
        a.title = tr("Analysis report: %1").arg(table);
        what = a.title;
        a.action = QStringLiteral("report");
        rep.heading(tr("Overview"));
        QString span;
        foreach (const ColumnStats &c, an.columns)
            if (c.name == p.date) span = tr(", from %1 to %2").arg(c.minText, c.maxText);
        rep.para(tr("%1 has %2 rows and %3 columns%4.").arg(table).arg(an.rows).arg(p.columns).arg(span));
        QueryResult kpis;
        kpis.columns << QStringLiteral("Figure") << QStringLiteral("Value");
        kpis.rows << (QVariantList() << tr("Rows") << an.rows);
        if (!p.measure.isEmpty()) {
            foreach (const ColumnStats &c, an.columns) {
                if (c.name != p.measure) continue;
                rep.para(tr("Total %1: %2; average %3, median %4, from %5 to %6.").arg(pretty(c.name), num(c.sum), num(c.mean), num(c.median), num(c.min), num(c.max)));
                kpis.rows << (QVariantList() << tr("Total %1").arg(pretty(c.name)) << QString::number(c.sum, 'f', 2).toDouble());
                kpis.rows << (QVariantList() << tr("Average %1").arg(pretty(c.name)) << QString::number(c.mean, 'f', 2).toDouble());
            }
        }
        for (int gi = 0; gi < p.groups.size() && gi < 2 && !p.measure.isEmpty(); ++gi) {
            QueryResult r = m_db->query(groupSql(p, p.groups.at(gi), true, 0));
            if (!r.ok() || r.rows.size() < 2) continue;
            double total = 0;
            foreach (const QVariantList &row, r.rows) total += row.value(1).toDouble();
            if (gi == 0) rep.heading(tr("Best and worst"));
            const QString g = pretty(p.groups.at(gi)), m = pretty(p.measure);
            rep.bullets(QStringList() << tr("Highest total %1 per %2: '%3' with %4 (%5 of the total).").arg(m, g, r.rows.first().value(0).toString(), num(r.rows.first().value(1).toDouble()), pct(r.rows.first().value(1).toDouble(), total))
                                      << tr("Lowest total %1 per %2: '%3' with %4 (%5 of the total).").arg(m, g, r.rows.last().value(0).toString(), num(r.rows.last().value(1).toDouble()), pct(r.rows.last().value(1).toDouble(), total)));
            kpis.rows << (QVariantList() << tr("Best %1").arg(g) << QStringLiteral("%1 (%2)").arg(r.rows.first().value(0).toString(), num(r.rows.first().value(1).toDouble())));
            kpis.rows << (QVariantList() << tr("Weakest %1").arg(g) << QStringLiteral("%1 (%2)").arg(r.rows.last().value(0).toString(), num(r.rows.last().value(1).toDouble())));
        }
        if (!p.date.isEmpty() && !p.measure.isEmpty()) {
            QueryResult r = m_db->query(QStringLiteral("SELECT * FROM (%1) ORDER BY 2 DESC").arg(trendSql(p)));
            if (r.ok() && r.rows.size() >= 2) {
                rep.heading(tr("Trend"));
                rep.bullets(QStringList() << tr("Best month: %1 (%2).").arg(r.rows.first().value(0).toString(), num(r.rows.first().value(1).toDouble()))
                                          << tr("Weakest month: %1 (%2).").arg(r.rows.last().value(0).toString(), num(r.rows.last().value(1).toDouble())));
            }
        }
        rep.heading(tr("Red flags"));
        QList<AiFinding> flags;
        foreach (const AiFinding &f, fs) if (f.level >= 2) flags << f;
        if (flags.isEmpty()) rep.para(tr("No red flags found."));
        else {
            rep.para(tr("%1 critical issue(s) and %2 warning(s). The most important:").arg(countLevels(3)).arg(countLevels(2)));
            findingBullets(flags.mid(0, 5), false);
        }
        kpis.rows << (QVariantList() << tr("Critical issues") << countLevels(3));
        kpis.rows << (QVariantList() << tr("Warnings") << countLevels(2));
        if (!flags.isEmpty()) {
            rep.heading(tr("Recommendations"));
            QStringList recs;
            QSet<QString> seen;
            foreach (const AiFinding &f, flags) {
                if (f.action.isEmpty() || seen.contains(f.action)) continue;
                seen.insert(f.action);
                recs << f.action;
                if (recs.size() >= 4) break;
            }
            rep.bullets(recs, QStringList(), false);
        }
        shown = flags;
        a.result = kpis;
    }

    // a short summary by the model, checked against the findings
    QString err;
    const QString summary = rep.facts.isEmpty() ? QString() : summarize(what, rep.facts, &err);
    QList<double> allowed = AiText::numbersIn(rep.facts.join(QLatin1Char('\n')));
    allowed << AiText::numbersIn(what) << double(an.rows) << double(shown.size());
    foreach (const QVariantList &row, a.result.rows)
        foreach (const QVariant &v, row) {
            bool ok = false;
            const double d = v.toDouble(&ok);
            if (ok) allowed << d;
        }
    QStringList bad;
    QString head;
    QString shortSummary = summary.simplified();
    {
        // at most three sentences: the findings below carry the details
        const QStringList parts = shortSummary.split(QRegularExpression(QStringLiteral("(?<=[.!?])\\s+(?=[A-Z'\"(])")), SGAB_SKIP_EMPTY);
        if (parts.size() > 3) shortSummary = QStringList(parts.mid(0, 3)).join(QLatin1Char(' '));
    }
    if (!shortSummary.isEmpty() && AiText::numbersGrounded(summary, allowed, &bad)) {
        head = shortSummary;
    } else if (!bad.isEmpty()) {
        a.note = tr("The AI summary used numbers that are not in the findings (%1), so only the findings are shown.").arg(bad.join(QStringLiteral(", ")));
    }
    QString html = QStringLiteral("<p style='margin-top:0px; margin-bottom:4px'><b style='font-size:11pt'>%1</b></p>").arg(esc(a.title));
    QStringList text;
    text << a.title;
    if (!head.isEmpty()) {
        html += QStringLiteral("<p style='margin-top:2px; margin-bottom:6px'><i>%1</i></p>").arg(esc(head));
        text << head;
    }
    a.html = html + rep.html;
    text << rep.text;
    a.text = text.join(QLatin1Char('\n')).replace(QRegularExpression(QStringLiteral("\n{3,}")), QStringLiteral("\n\n"));
    a.status = AiAnswer::Answered;
    a.verified = true;

    // what to do next
    static const char *after[][4] = {
        {"report", "redflags", "recommend", "top"}, {"redflags", "issues", "recommend", "critical"},
        {"critical", "redflags", "recommend", "issues"}, {"recommend", "report", "bottom", "trend"},
        {"top", "bottom", "trend", "recommend"}, {"bottom", "top", "recommend", "redflags"},
        {"trend", "report", "redflags", "top"}, {"issues", "redflags", "recommend", "issues"}};
    QStringList order;
    for (unsigned i = 0; i < sizeof(after) / sizeof(after[0]); ++i)
        if (a.action == QLatin1String(after[i][0])) for (int j = 1; j < 4; ++j) order << QString::fromLatin1(after[i][j]);
    QList<AiAction> all = actions(50);
    foreach (const QString &kind, order) {
        foreach (const AiAction &n, all) {
            if (n.kind != kind || n.table != table) continue;
            if (n.kind == action.kind && n.column == action.column) continue;
            bool dup = false;
            foreach (const AiAction &x, a.next) if (x.key() == n.key()) dup = true;
            if (dup) continue;
            a.next << n;
            break;
        }
    }
    if (a.next.size() < 3)
        foreach (const AiAction &n, all) {
            if (a.next.size() >= 4) break;
            if (n.table == table) continue;
            a.next << n;
            break;
        }
    return a;
}

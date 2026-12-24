#include "formulaengine.h"
#include "numberformat.h"

#include <QDateTime>
#include <qmath.h>
#include <QRegExp>
#include <QSet>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>

namespace {

const int MaxRow = 1048576, MaxCol = 16384;

#define ERR_DIV QStringLiteral("#DIV/0!")
#define ERR_NA QStringLiteral("#N/A")
#define ERR_NAME QStringLiteral("#NAME?")
#define ERR_NUM QStringLiteral("#NUM!")
#define ERR_REF QStringLiteral("#REF!")
#define ERR_VALUE QStringLiteral("#VALUE!")
#define ERR_CYCLE QStringLiteral("#CYCLE!")

// ---------------------------------------------------------------- functions

#define SGAB_FUNCTIONS(F) \
    F(SUM, "number1, [number2], ...", 1, 255) F(AVERAGE, "number1, [number2], ...", 1, 255) F(COUNT, "value1, [value2], ...", 1, 255) \
    F(COUNTA, "value1, [value2], ...", 1, 255) F(COUNTBLANK, "range", 1, 1) F(MIN, "number1, [number2], ...", 1, 255) \
    F(MAX, "number1, [number2], ...", 1, 255) F(PRODUCT, "number1, [number2], ...", 1, 255) F(SUMSQ, "number1, [number2], ...", 1, 255) \
    F(SUMPRODUCT, "array1, [array2], ...", 1, 255) F(SUMIF, "range, criteria, [sum_range]", 2, 3) \
    F(SUMIFS, "sum_range, range1, criteria1, ...", 3, 255) F(COUNTIF, "range, criteria", 2, 2) F(COUNTIFS, "range1, criteria1, ...", 2, 255) \
    F(AVERAGEIF, "range, criteria, [average_range]", 2, 3) F(AVERAGEIFS, "average_range, range1, criteria1, ...", 3, 255) \
    F(MINIFS, "min_range, range1, criteria1, ...", 3, 255) F(MAXIFS, "max_range, range1, criteria1, ...", 3, 255) \
    F(SUBTOTAL, "function_num, range1, ...", 2, 255) F(AGGREGATE, "function_num, options, range, [k]", 3, 255) \
    F(MEDIAN, "number1, [number2], ...", 1, 255) F(MODE, "number1, [number2], ...", 1, 255) F(STDEV, "number1, [number2], ...", 1, 255) \
    F(STDEVP, "number1, [number2], ...", 1, 255) F(VAR, "number1, [number2], ...", 1, 255) F(VARP, "number1, [number2], ...", 1, 255) \
    F(GEOMEAN, "number1, [number2], ...", 1, 255) F(HARMEAN, "number1, [number2], ...", 1, 255) F(AVEDEV, "number1, [number2], ...", 1, 255) \
    F(DEVSQ, "number1, [number2], ...", 1, 255) F(LARGE, "array, k", 2, 2) F(SMALL, "array, k", 2, 2) F(RANK, "number, range, [order]", 2, 3) \
    F(PERCENTILE, "array, k", 2, 2) F(QUARTILE, "array, quart", 2, 2) F(PERCENTRANK, "array, x", 2, 3) F(CORREL, "array1, array2", 2, 2) \
    F(SLOPE, "known_y, known_x", 2, 2) F(INTERCEPT, "known_y, known_x", 2, 2) F(RSQ, "known_y, known_x", 2, 2) F(FORECAST, "x, known_y, known_x", 3, 3) \
    F(TRIMMEAN, "array, percent", 2, 2) \
    F(IF, "test, value_if_true, [value_if_false]", 2, 3) F(IFS, "test1, value1, [test2, value2], ...", 2, 254) \
    F(IFERROR, "value, value_if_error", 2, 2) F(IFNA, "value, value_if_na", 2, 2) F(SWITCH, "expression, value1, result1, ..., [default]", 3, 254) \
    F(CHOOSE, "index, value1, [value2], ...", 2, 255) F(AND, "test1, [test2], ...", 1, 255) F(OR, "test1, [test2], ...", 1, 255) \
    F(XOR, "test1, [test2], ...", 1, 255) F(NOT, "test", 1, 1) F(TRUE_, "", 0, 0) F(FALSE_, "", 0, 0) F(NA, "", 0, 0) \
    F(ISBLANK, "value", 1, 1) F(ISNUMBER, "value", 1, 1) F(ISTEXT, "value", 1, 1) F(ISNONTEXT, "value", 1, 1) F(ISLOGICAL, "value", 1, 1) \
    F(ISERROR, "value", 1, 1) F(ISERR, "value", 1, 1) F(ISNA, "value", 1, 1) F(ISEVEN, "number", 1, 1) F(ISODD, "number", 1, 1) \
    F(ISREF, "value", 1, 1) F(ISFORMULA, "reference", 1, 1) F(N, "value", 1, 1) F(T, "value", 1, 1) F(TYPE, "value", 1, 1) \
    F(ABS, "number", 1, 1) F(SIGN, "number", 1, 1) F(ROUND, "number, digits", 1, 2) F(ROUNDUP, "number, digits", 1, 2) \
    F(ROUNDDOWN, "number, digits", 1, 2) F(MROUND, "number, multiple", 2, 2) F(CEILING, "number, [significance]", 1, 3) F(FLOOR, "number, [significance]", 1, 3) \
    F(INT, "number", 1, 1) F(TRUNC, "number, [digits]", 1, 2) F(EVEN, "number", 1, 1) F(ODD, "number", 1, 1) F(MOD, "number, divisor", 2, 2) \
    F(QUOTIENT, "numerator, denominator", 2, 2) F(POWER, "number, power", 2, 2) F(SQRT, "number", 1, 1) F(EXP, "number", 1, 1) F(LN, "number", 1, 1) \
    F(LOG, "number, [base]", 1, 2) F(LOG10, "number", 1, 1) F(PI, "", 0, 0) F(SIN, "number", 1, 1) F(COS, "number", 1, 1) F(TAN, "number", 1, 1) \
    F(ASIN, "number", 1, 1) F(ACOS, "number", 1, 1) F(ATAN, "number", 1, 1) F(ATAN2, "x, y", 2, 2) F(SINH, "number", 1, 1) F(COSH, "number", 1, 1) \
    F(TANH, "number", 1, 1) F(DEGREES, "angle", 1, 1) F(RADIANS, "angle", 1, 1) F(FACT, "number", 1, 1) F(COMBIN, "number, chosen", 2, 2) \
    F(PERMUT, "number, chosen", 2, 2) F(GCD, "number1, [number2], ...", 1, 255) F(LCM, "number1, [number2], ...", 1, 255) \
    F(RAND, "", 0, 0) F(RANDBETWEEN, "bottom, top", 2, 2) F(ROMAN, "number", 1, 2) F(BASE, "number, radix, [length]", 2, 3) F(DECIMAL, "text, radix", 2, 2) \
    F(LEN, "text", 1, 1) F(LEFT, "text, [count]", 1, 2) F(RIGHT, "text, [count]", 1, 2) F(MID, "text, start, count", 3, 3) F(UPPER, "text", 1, 1) \
    F(LOWER, "text", 1, 1) F(PROPER, "text", 1, 1) F(TRIM, "text", 1, 1) F(CLEAN, "text", 1, 1) F(CONCATENATE, "text1, [text2], ...", 1, 255) \
    F(CONCAT, "text1, [text2], ...", 1, 255) F(TEXTJOIN, "delimiter, ignore_empty, text1, ...", 3, 255) F(REPT, "text, times", 2, 2) \
    F(FIND, "find_text, within_text, [start]", 2, 3) F(SEARCH, "find_text, within_text, [start]", 2, 3) \
    F(SUBSTITUTE, "text, old_text, new_text, [which]", 3, 4) F(REPLACE, "old_text, start, count, new_text", 4, 4) F(EXACT, "text1, text2", 2, 2) \
    F(TEXT, "value, format", 2, 2) F(VALUE, "text", 1, 1) F(NUMBERVALUE, "text, [decimal], [group]", 1, 3) F(FIXED, "number, [digits], [no_commas]", 1, 3) \
    F(DOLLAR, "number, [digits]", 1, 2) F(CHAR, "number", 1, 1) F(UNICHAR, "number", 1, 1) F(CODE, "text", 1, 1) F(UNICODE_, "text", 1, 1) \
    F(TEXTBEFORE, "text, delimiter, [which]", 2, 3) F(TEXTAFTER, "text, delimiter, [which]", 2, 3) \
    F(DATE, "year, month, day", 3, 3) F(TIME, "hour, minute, second", 3, 3) F(TODAY, "", 0, 0) F(NOW, "", 0, 0) F(YEAR, "date", 1, 1) \
    F(MONTH, "date", 1, 1) F(DAY, "date", 1, 1) F(HOUR, "time", 1, 1) F(MINUTE, "time", 1, 1) F(SECOND, "time", 1, 1) \
    F(WEEKDAY, "date, [type]", 1, 2) F(WEEKNUM, "date, [type]", 1, 2) F(ISOWEEKNUM, "date", 1, 1) F(EDATE, "date, months", 2, 2) \
    F(EOMONTH, "date, months", 2, 2) F(DATEDIF, "start, end, unit", 3, 3) F(DAYS, "end, start", 2, 2) F(DAYS360, "start, end, [european]", 2, 3) \
    F(YEARFRAC, "start, end, [basis]", 2, 3) F(NETWORKDAYS, "start, end, [holidays]", 2, 3) F(WORKDAY, "start, days, [holidays]", 2, 3) \
    F(DATEVALUE, "text", 1, 1) F(TIMEVALUE, "text", 1, 1) \
    F(VLOOKUP, "value, table, column, [approximate]", 3, 4) F(HLOOKUP, "value, table, row, [approximate]", 3, 4) \
    F(LOOKUP, "value, lookup_range, [result_range]", 2, 3) F(XLOOKUP, "value, lookup_range, return_range, [if_not_found], [match], [search]", 3, 6) \
    F(MATCH, "value, range, [match_type]", 2, 3) F(XMATCH, "value, range, [match], [search]", 2, 4) F(INDEX, "range, row, [column]", 2, 4) \
    F(OFFSET, "reference, rows, columns, [height], [width]", 3, 5) F(INDIRECT, "text", 1, 2) F(ROW, "[reference]", 0, 1) \
    F(COLUMN, "[reference]", 0, 1) F(ROWS, "range", 1, 1) F(COLUMNS, "range", 1, 1) F(ADDRESS, "row, column, [abs], [a1], [sheet]", 2, 5) \
    F(TRANSPOSE, "range", 1, 1) F(UNIQUE, "range", 1, 3) F(SORT, "range, [column], [order]", 1, 3) F(FILTER, "range, include, [if_empty]", 2, 3) \
    F(SEQUENCE, "rows, [columns], [start], [step]", 1, 4) F(HYPERLINK, "url, [text]", 1, 2) \
    F(PMT, "rate, periods, present, [future], [type]", 3, 5) F(PV, "rate, periods, payment, [future], [type]", 3, 5) \
    F(FV, "rate, periods, payment, [present], [type]", 3, 5) F(NPER, "rate, payment, present, [future], [type]", 3, 5) \
    F(RATE, "periods, payment, present, [future], [type], [guess]", 3, 6) F(IPMT, "rate, period, periods, present, [future], [type]", 4, 6) \
    F(PPMT, "rate, period, periods, present, [future], [type]", 4, 6) F(NPV, "rate, value1, ...", 2, 255) F(IRR, "values, [guess]", 1, 2) \
    F(SLN, "cost, salvage, life", 3, 3) F(SYD, "cost, salvage, life, period", 4, 4) F(DB, "cost, salvage, life, period, [month]", 4, 5) \
    F(DDB, "cost, salvage, life, period, [factor]", 4, 5) F(EFFECT, "nominal, periods", 2, 2) F(NOMINAL, "effective, periods", 2, 2)

enum Fn {
#define F(n, s, a, b) Fn_##n,
    SGAB_FUNCTIONS(F)
#undef F
    Fn_Unknown
};

struct FnInfo { const char *name; const char *args; int low, high; };
const FnInfo kFunctions[] = {
#define F(n, s, a, b) { #n, s, a, b },
    SGAB_FUNCTIONS(F)
#undef F
};

QString fnName(int f)
{
    QString n = QLatin1String(kFunctions[f].name);
    if (n.endsWith('_')) n.chop(1);
    return n;
}

Fn findFunction(QString name)
{
    static QHash<QString, int> map;
    if (map.isEmpty()) {
        for (int i = 0; i < Fn_Unknown; ++i) map.insert(fnName(i), i);
        const struct { const char *alias; Fn f; } alias[] = {
            { "STDEV.S", Fn_STDEV }, { "STDEV.P", Fn_STDEVP }, { "VAR.S", Fn_VAR }, { "VAR.P", Fn_VARP }, { "MODE.SNGL", Fn_MODE },
            { "RANK.EQ", Fn_RANK }, { "PERCENTILE.INC", Fn_PERCENTILE }, { "QUARTILE.INC", Fn_QUARTILE }, { "PERCENTRANK.INC", Fn_PERCENTRANK },
            { "CEILING.MATH", Fn_CEILING }, { "FLOOR.MATH", Fn_FLOOR }, { "FORECAST.LINEAR", Fn_FORECAST } };
        for (size_t i = 0; i < sizeof(alias) / sizeof(alias[0]); ++i) map.insert(QLatin1String(alias[i].alias), alias[i].f);
    }
    name = name.toUpper();
    if (name.startsWith(QLatin1String("_XLFN."))) name = name.mid(6);
    if (name.startsWith(QLatin1String("_XLWS."))) name = name.mid(6);
    return Fn(map.value(name, Fn_Unknown));
}

// Applied value by value when an argument is a range, e.g. SUM(LEN(A1:A9)).
bool elementwise(Fn f)
{
    if (f == Fn_NOT) return true;
    if (f >= Fn_ISBLANK && f <= Fn_ISODD) return true;
    if (f >= Fn_ABS && f <= Fn_PERMUT && f != Fn_PI) return true;
    if (f >= Fn_ROMAN && f <= Fn_CLEAN) return true;
    if (f >= Fn_REPT && f <= Fn_TEXTAFTER) return true;
    if (f == Fn_DATE || f == Fn_TIME || (f >= Fn_YEAR && f <= Fn_YEARFRAC) || f == Fn_DATEVALUE || f == Fn_TIMEVALUE) return true;
    return f == Fn_IFERROR || f == Fn_IFNA || f == Fn_IF;
}

// ---------------------------------------------------------------- references and tokens

struct RefPart { int row, col; bool absRow, absCol; RefPart() : row(-1), col(-1), absRow(false), absCol(false) {} };
struct Ref {
    QString sheet;        // as written, unquoted; empty = the formula's own sheet
    RefPart a, b;
    bool range;
    Ref() : range(false) {}
    QRect rect() const
    {
        const RefPart &e = range ? b : a;
        int r1 = a.row < 0 ? 0 : a.row, r2 = e.row < 0 ? MaxRow - 1 : e.row, c1 = a.col < 0 ? 0 : a.col, c2 = e.col < 0 ? MaxCol - 1 : e.col;
        if (r1 > r2) std::swap(r1, r2);
        if (c1 > c2) std::swap(c1, c2);
        return QRect(QPoint(c1, r1), QPoint(c2, r2));
    }
    static QString part(const RefPart &p)
    {
        QString s;
        if (p.col >= 0) s += (p.absCol ? QStringLiteral("$") : QString()) + Xlsx::columnName(p.col);
        if (p.row >= 0) s += (p.absRow ? QStringLiteral("$") : QString()) + QString::number(p.row + 1);
        return s;
    }
    QString text() const
    {
        QString s;
        if (!sheet.isEmpty()) {
            bool plain = !sheet.at(0).isDigit();
            foreach (const QChar &c, sheet) if (!c.isLetterOrNumber() && c != '_') plain = false;
            int r, c;
            if (Xlsx::parseCellRef(sheet, r, c)) plain = false;
            QString q = sheet;
            s = (plain ? sheet : '\'' + q.replace('\'', QLatin1String("''")) + '\'') + '!';
        }
        s += part(a);
        if (range) s += ':' + part(b);
        return s;
    }
};

enum Tok { TNum, TStr, TRef, TFunc, TName, TErr, TOp, TOpen, TClose, TSep, TBraceOpen, TBraceClose, TRowSep, TEnd, TBad };
struct Token { Tok t; int pos, len; QString text; double num; Ref ref; Token() : t(TEnd), pos(0), len(0), num(0) {} };

// Reads [$]COL[$]ROW, [$]COL or [$]ROW at i; returns the length or 0
int readPart(const QString &s, int i, RefPart *p)
{
    const int start = i;
    *p = RefPart();
    bool dollar = false;
    if (i < s.size() && s.at(i) == '$') { dollar = true; ++i; }
    int col = 0, n = 0;
    while (i < s.size() && n < 4) {
        const ushort u = s.at(i).toUpper().unicode();
        if (u < 'A' || u > 'Z') break;
        col = col * 26 + (u - 'A' + 1);
        ++i;
        ++n;
    }
    if (n > 3 || col > MaxCol) return 0;
    if (n) {
        p->col = col - 1;
        p->absCol = dollar;
        dollar = false;
        if (i < s.size() && s.at(i) == '$') { dollar = true; ++i; }
    }
    int row = 0, digits = 0;
    while (i < s.size() && s.at(i).unicode() >= '0' && s.at(i).unicode() <= '9' && digits < 8) { row = row * 10 + (s.at(i).unicode() - '0'); ++i; ++digits; }
    if (digits) {
        if (row < 1 || row > MaxRow) return 0;
        p->row = row - 1;
        p->absRow = dollar;
    } else if (dollar) return 0;
    return n || digits ? i - start : 0;
}

bool wordChar(const QString &s, int i) { return i < s.size() && (s.at(i).isLetterOrNumber() || s.at(i) == '_' || s.at(i) == '.' || s.at(i) == '$'); }

// A reference at i, including its sheet; returns the length or 0
int readRef(const QString &s, int start, Ref *ref)
{
    int i = start;
    *ref = Ref();
    if (s.at(i) == '\'') {
        int j = i + 1;
        QString name;
        for (; j < s.size(); ++j) {
            if (s.at(j) != '\'') { name += s.at(j); continue; }
            if (j + 1 < s.size() && s.at(j + 1) == '\'') { name += '\''; ++j; continue; }
            break;
        }
        if (j + 1 >= s.size() || s.at(j + 1) != '!' || name.contains('[')) return 0;
        ref->sheet = name;
        i = j + 2;
    } else {
        int j = i;
        while (wordChar(s, j) && s.at(j) != '$') ++j;
        if (j > i && j < s.size() && s.at(j) == '!') { ref->sheet = s.mid(i, j - i); i = j + 1; }
    }
    int n = readPart(s, i, &ref->a);
    if (!n) return 0;
    const bool cell = ref->a.row >= 0 && ref->a.col >= 0;
    int j = i + n;
    if (j < s.size() && s.at(j) == ':') {
        const int m = readPart(s, j + 1, &ref->b);
        if (m && !wordChar(s, j + 1 + m) && (ref->a.row < 0) == (ref->b.row < 0) && (ref->a.col < 0) == (ref->b.col < 0)) {
            ref->range = true;
            return j + 1 + m - start;
        }
    }
    if (!cell || wordChar(s, j) || (j < s.size() && (s.at(j) == '(' || s.at(j) == '!'))) return 0;
    return j - start;
}

bool isErrorText(const QString &s)
{
    if (s.size() < 4 || s.size() > 13 || s.at(0) != '#') return false;
    static const QSet<QString> all = QSet<QString>() << ERR_DIV << ERR_NA << ERR_NAME << ERR_NUM << ERR_REF << ERR_VALUE << ERR_CYCLE
                                                     << QStringLiteral("#NULL!") << QStringLiteral("#SPILL!") << QStringLiteral("#CALC!") << QStringLiteral("#GETTING_DATA");
    return all.contains(s);
}

QVector<Token> tokenize(const QString &s)
{
    QVector<Token> out;
    int i = 0, brace = 0;
    while (i < s.size()) {
        const QChar c = s.at(i);
        if (c.isSpace()) { ++i; continue; }
        Token t;
        t.pos = i;
        int n = 1;
        if (c == '"') {
            int j = i + 1;
            t.t = TBad;
            for (; j < s.size(); ++j) {
                if (s.at(j) != '"') { t.text += s.at(j); continue; }
                if (j + 1 < s.size() && s.at(j + 1) == '"') { t.text += '"'; ++j; continue; }
                t.t = TStr;
                break;
            }
            n = j + 1 - i;
        } else if (c == '#') {
            int j = i + 1;
            while (j < s.size() && (s.at(j).isLetterOrNumber() || s.at(j) == '/' || s.at(j) == '_')) ++j;
            if (j < s.size() && (s.at(j) == '!' || s.at(j) == '?')) ++j;
            t.text = s.mid(i, j - i).toUpper();
            t.t = isErrorText(t.text) ? TErr : TBad;
            n = qMax(1, j - i);
        } else if ((n = readRef(s, i, &t.ref)) > 0) {
            t.t = TRef;
        } else if (c.isDigit() || (c == '.' && i + 1 < s.size() && s.at(i + 1).isDigit())) {
            int j = i;
            while (j < s.size() && s.at(j).isDigit()) ++j;
            if (j < s.size() && s.at(j) == '.') { ++j; while (j < s.size() && s.at(j).isDigit()) ++j; }
            if (j < s.size() && s.at(j).toLower() == 'e') {
                int k = j + 1;
                if (k < s.size() && (s.at(k) == '+' || s.at(k) == '-')) ++k;
                if (k < s.size() && s.at(k).isDigit()) { j = k; while (j < s.size() && s.at(j).isDigit()) ++j; }
            }
            t.t = TNum;
            t.num = s.mid(i, j - i).toDouble();
            n = j - i;
        } else if (c.isLetter() || c == '_') {
            int j = i;
            while (wordChar(s, j) && s.at(j) != '$') ++j;
            t.text = s.mid(i, j - i);
            n = j - i;
            while (j < s.size() && s.at(j).isSpace()) ++j;
            t.t = j < s.size() && s.at(j) == '(' ? TFunc : TName;
        } else {
            n = 1;
            const ushort u = c.unicode();
            if (u == '(') t.t = TOpen;
            else if (u == ')') t.t = TClose;
            else if (u == '{') { t.t = TBraceOpen; ++brace; }
            else if (u == '}') { t.t = TBraceClose; --brace; }
            else if (u == ';' && brace > 0) t.t = TRowSep;
            else if (u == ',' || u == ';') t.t = TSep;
            else if (QStringLiteral("+-*/^&=<>%").contains(c)) {
                t.t = TOp;
                t.text = c;
                if ((u == '<' && i + 1 < s.size() && (s.at(i + 1) == '=' || s.at(i + 1) == '>')) || (u == '>' && i + 1 < s.size() && s.at(i + 1) == '=')) {
                    t.text += s.at(i + 1);
                    n = 2;
                }
            } else { t.t = TBad; t.text = c; }
        }
        t.len = n;
        i += n;
        out << t;
    }
    Token e;
    e.pos = s.size();
    out << e;
    return out;
}

} // namespace

// ---------------------------------------------------------------- syntax tree

struct FormulaNode {
    enum Kind { Value, Reference, Array, Binary, Negate, Plus, Percent, Call, Missing } kind;
    QVariant value;
    Ref ref;
    QString op;
    Fn fn;
    int rows, cols;                 // Array
    QVector<FormulaNodePtr> kids;
    FormulaNode(Kind k) : kind(k), fn(Fn_Unknown), rows(0), cols(0) {}
};

namespace {

struct Parser {
    QVector<Token> tk;
    int i;
    int depth;
    QString error;
    explicit Parser(const QString &s) : tk(tokenize(s)), i(0), depth(0) {}

    FormulaNodePtr fail(const QString &m) { if (error.isEmpty()) error = m; return FormulaNodePtr(); }
    FormulaNodePtr node(FormulaNode::Kind k) { return FormulaNodePtr(new FormulaNode(k)); }
    bool isOp(const char *list) const
    {
        if (tk.at(i).t != TOp) return false;
        return (QLatin1Char(' ') + QLatin1String(list) + QLatin1Char(' ')).contains(QLatin1Char(' ') + tk.at(i).text + QLatin1Char(' '));
    }
    FormulaNodePtr binary(int level)
    {
        static const char *ops[] = { "= <> < > <= >=", "&", "+ -", "* /", "^" };
        if (level == 5) return unary();
        FormulaNodePtr l = binary(level + 1);
        while (l && isOp(ops[level])) {
            FormulaNodePtr n = node(FormulaNode::Binary);
            n->op = tk.at(i++).text;
            FormulaNodePtr r = binary(level + 1);
            if (!r) return r;
            n->kids << l << r;
            l = n;
        }
        return l;
    }
    FormulaNodePtr unary()
    {
        if (++depth > 200) return fail(QStringLiteral("The formula is nested too deeply"));
        FormulaNodePtr r;
        if (isOp("- +")) {
            r = node(tk.at(i).text == QLatin1String("-") ? FormulaNode::Negate : FormulaNode::Plus);
            ++i;
            FormulaNodePtr k = unary();
            if (!k) return k;
            r->kids << k;
        } else {
            r = primary();
            while (r && isOp("%")) {
                ++i;
                FormulaNodePtr p = node(FormulaNode::Percent);
                p->kids << r;
                r = p;
            }
        }
        --depth;
        return r;
    }
    FormulaNodePtr primary()
    {
        const Token t = tk.at(i++);
        FormulaNodePtr n;
        switch (t.t) {
        case TNum: n = node(FormulaNode::Value); n->value = t.num; return n;
        case TStr: case TErr: n = node(FormulaNode::Value); n->value = t.text; return n;
        case TRef: n = node(FormulaNode::Reference); n->ref = t.ref; return n;
        case TName:
            if (t.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) && t.text.compare(QLatin1String("FALSE"), Qt::CaseInsensitive))
                return fail(QStringLiteral("Unknown name '%1' (text needs quotes: \"%1\")").arg(t.text));
            n = node(FormulaNode::Value);
            n->value = t.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0;
            return n;
        case TOpen:
            n = binary(0);
            if (!n) return n;
            if (tk.at(i).t != TClose) return fail(QStringLiteral("A closing bracket ) is missing"));
            ++i;
            return n;
        case TBraceOpen: {
            n = node(FormulaNode::Array);
            int cols = 0;
            n->rows = 1;
            forever {
                bool neg = false;
                if (isOp("-")) { neg = true; ++i; }
                const Token v = tk.at(i++);
                FormulaNodePtr k = node(FormulaNode::Value);
                if (v.t == TNum) k->value = neg ? -v.num : v.num;
                else if (v.t == TStr || v.t == TErr) k->value = v.text;
                else if (v.t == TName) k->value = v.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0;
                else return fail(QStringLiteral("Only constants are allowed between { and }"));
                n->kids << k;
                ++cols;
                const Token e = tk.at(i++);
                if (e.t == TSep) continue;
                if (n->cols && cols != n->cols) return fail(QStringLiteral("The rows between { and } differ in length"));
                n->cols = cols;
                cols = 0;
                if (e.t == TRowSep) { ++n->rows; continue; }
                if (e.t == TBraceClose) return n;
                return fail(QStringLiteral("A closing } is missing"));
            }
        }
        case TFunc: {
            const Fn f = findFunction(t.text);
            if (f == Fn_Unknown) return fail(QStringLiteral("Unknown function %1").arg(t.text.toUpper()));
            n = node(FormulaNode::Call);
            n->fn = f;
            ++i;   // (
            if (tk.at(i).t == TClose) ++i;
            else forever {
                if (tk.at(i).t == TSep || tk.at(i).t == TClose) n->kids << node(FormulaNode::Missing);
                else {
                    FormulaNodePtr k = binary(0);
                    if (!k) return k;
                    n->kids << k;
                }
                const Tok e = tk.at(i++).t;
                if (e == TSep) continue;
                if (e == TClose) break;
                return fail(e == TEnd ? QStringLiteral("A closing bracket ) is missing after %1(").arg(fnName(f)) : QStringLiteral("A comma is missing in %1(...)").arg(fnName(f)));
            }
            const FnInfo &info = kFunctions[f];
            if (n->kids.size() < info.low) return fail(QStringLiteral("%1 needs more values: %1(%2)").arg(fnName(f), QLatin1String(info.args)));
            if (n->kids.size() > info.high) return fail(QStringLiteral("%1 has too many values: %1(%2)").arg(fnName(f), QLatin1String(info.args)));
            return n;
        }
        case TEnd: --i; return fail(QStringLiteral("The formula is not complete"));
        default: return fail(QStringLiteral("'%1' is not expected here").arg(t.text.isEmpty() ? (t.t == TClose ? QStringLiteral(")") : QStringLiteral(",")) : t.text));
        }
    }
    FormulaNodePtr parse()
    {
        FormulaNodePtr n = binary(0);
        if (n && tk.at(i).t != TEnd) return fail(QStringLiteral("The formula is not understood after position %1").arg(tk.at(i).pos));
        return n;
    }
};

void collectRefs(const FormulaNode *n, QList<QPair<QString, QRect> > *out)
{
    if (n->kind == FormulaNode::Reference) out->append(qMakePair(n->ref.sheet, n->ref.rect()));
    // ROW(A1), COLUMNS(A:C)... look at the address only
    if (n->kind == FormulaNode::Call && (n->fn == Fn_ROW || n->fn == Fn_COLUMN || n->fn == Fn_ROWS || n->fn == Fn_COLUMNS || n->fn == Fn_ISFORMULA)) return;
    foreach (const FormulaNodePtr &k, n->kids) collectRefs(k.data(), out);
}

// ---------------------------------------------------------------- values

bool isNum(const QVariant &v)
{
    switch (int(v.type())) {
    case QVariant::Double: case QVariant::Int: case QVariant::UInt: case QVariant::LongLong: case QVariant::ULongLong:
    case QVariant::Date: case QVariant::DateTime: return true;
    }
    return false;
}
bool isEmpty(const QVariant &v) { return !v.isValid() || v.isNull(); }
bool isErr(const QVariant &v) { return v.type() == QVariant::String && isErrorText(v.toString()); }
bool isNA(const QVariant &v) { return v.type() == QVariant::String && v.toString() == ERR_NA; }

// false when it is no number; *err gets the error to show
bool toNum(const QVariant &v, double *d, QString *err)
{
    *d = 0;
    if (isEmpty(v)) return true;
    switch (int(v.type())) {
    case QVariant::Date: *d = Xlsx::toSerial(QDateTime(v.toDate(), QTime(0, 0))); return true;
    case QVariant::DateTime: *d = Xlsx::toSerial(v.toDateTime()); return true;
    case QVariant::Bool: *d = v.toBool() ? 1 : 0; return true;
    case QVariant::String: {
        const QString s = v.toString();
        if (isErrorText(s)) { *err = s; return false; }
        if (NumberFormat::parseNumber(s, d)) return true;
        QDateTime dt;
        if (NumberFormat::parseDate(s, &dt)) { *d = Xlsx::toSerial(dt); return true; }
        const QTime tm = QTime::fromString(s.trimmed(), s.count(':') > 1 ? QStringLiteral("H:m:s") : QStringLiteral("H:m"));
        if (tm.isValid()) { *d = QTime(0, 0).msecsTo(tm) / 86400000.0; return true; }
        *err = ERR_VALUE;
        return false;
    }
    default: *d = v.toDouble(); return true;
    }
}

QString toText(const QVariant &v)
{
    if (isEmpty(v)) return QString();
    if (v.type() == QVariant::Bool) return v.toBool() ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    if (v.type() == QVariant::DateTime) {
        const QDateTime dt = v.toDateTime();
        return dt.time() == QTime(0, 0) ? dt.date().toString(Qt::ISODate) : dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    }
    if (isNum(v)) return NumberFormat::plain(v);
    return v.toString();
}

QVariant num(double d) { return std::isfinite(d) ? QVariant(d) : QVariant(ERR_NUM); }

bool sameNumber(double a, double b) { return a == b || std::fabs(a - b) <= 4e-15 * std::max(std::fabs(a), std::fabs(b)); }

int typeRank(const QVariant &v) { return isEmpty(v) ? 0 : v.type() == QVariant::Bool ? 3 : isNum(v) ? 1 : 2; }

// Excel's order: numbers, text, FALSE, TRUE; text without case
int compareValues(const QVariant &a, const QVariant &b)
{
    int ra = typeRank(a), rb = typeRank(b);
    if (ra == 0 && rb == 0) return 0;
    if (ra == 0) ra = rb;
    if (rb == 0) rb = ra;
    if (ra != rb) return ra < rb ? -1 : 1;
    if (ra == 2) { const int c = QString::compare(toText(a), toText(b), Qt::CaseInsensitive); return c < 0 ? -1 : c > 0 ? 1 : 0; }
    double x, y;
    QString e;
    toNum(a, &x, &e);
    toNum(b, &y, &e);
    return sameNumber(x, y) ? 0 : x < y ? -1 : 1;
}

QDateTime dateOf(double serial) { return Xlsx::fromSerial(serial); }
QVariant dateValue(const QDateTime &dt) { return !dt.isValid() ? QVariant(ERR_NUM) : dt.time() == QTime(0, 0) ? QVariant(dt.date()) : QVariant(dt); }

double roundTo(double x, int digits)
{
    if (digits > 15) return x;
    const double p = std::pow(10.0, std::abs(digits));
    const double y = digits >= 0 ? x * p : x / p;
    double r = std::floor(std::fabs(y) + 0.5);
    if (sameNumber(std::fabs(y) + 0.5, r + 1)) r += 1;    // 1.005 * 100 = 100.49999999999999
    r = y < 0 ? -r : r;
    return digits >= 0 ? r / p : r * p;
}

// * and ? wildcards, ~ escapes them
QRegExp wildcard(const QString &s, bool anchored)
{
    QString rx;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == '~' && i + 1 < s.size()) { rx += QRegExp::escape(s.at(++i)); continue; }
        if (c == '*') rx += QLatin1String(".*");
        else if (c == '?') rx += '.';
        else rx += QRegExp::escape(c);
    }
    QRegExp r(anchored ? '^' + rx + '$' : rx, Qt::CaseInsensitive);
    r.setMinimal(!anchored);
    return r;
}

struct Criterion {
    QString op, text;
    double number;
    bool isNumber, wild, blank;
    QVariant raw;
    QRegExp rx;
    explicit Criterion(const QVariant &c) : number(0), isNumber(false), wild(false), blank(false), raw(c)
    {
        op = QStringLiteral("=");
        QString e;
        if (isNum(c) || c.type() == QVariant::Bool) { toNum(c, &number, &e); isNumber = true; text = toText(c); return; }
        text = toText(c);
        foreach (const QString &o, QStringList() << QStringLiteral("<>") << QStringLiteral("<=") << QStringLiteral(">=") << QStringLiteral("<") << QStringLiteral(">") << QStringLiteral("="))
            if (text.startsWith(o)) { op = o; text = text.mid(o.size()); raw = text; break; }
        isNumber = !text.isEmpty() && !isErrorText(text) && toNum(text, &number, &e);
        blank = text.isEmpty();
        wild = !isNumber && (text.contains('*') || text.contains('?') || text.contains('~'));
        if (wild) rx = wildcard(text, true);
    }
    bool matches(const QVariant &v) const
    {
        if (op == QLatin1String("=") || op == QLatin1String("<>")) {
            bool eq;
            if (blank) eq = isEmpty(v) || toText(v).isEmpty();
            else if (isNumber) {
                double d;
                QString e;
                if (isNum(v)) { toNum(v, &d, &e); eq = sameNumber(d, number); }
                else if (v.type() == QVariant::Bool) eq = raw.type() == QVariant::Bool && raw.toBool() == v.toBool();
                else eq = !isEmpty(v) && toText(v).compare(text, Qt::CaseInsensitive) == 0;
            } else if (v.type() != QVariant::String && v.type() != QVariant::Bool) eq = false;
            else eq = wild ? rx.indexIn(toText(v)) >= 0 : toText(v).compare(text, Qt::CaseInsensitive) == 0;
            return eq == (op == QLatin1String("="));
        }
        int c;
        if (isNumber) {
            if (!isNum(v)) return false;
            double d;
            QString e;
            toNum(v, &d, &e);
            c = sameNumber(d, number) ? 0 : d < number ? -1 : 1;
        } else {
            if (v.type() != QVariant::String) return false;
            c = QString::compare(v.toString(), text, Qt::CaseInsensitive);
        }
        return op == QLatin1String("<") ? c < 0 : op == QLatin1String(">") ? c > 0 : op == QLatin1String("<=") ? c <= 0 : c >= 0;
    }
};

struct Val {
    QVariant v;                          // single value
    bool array;                          // values holds rows x cols
    bool ref;                            // rect on a sheet
    int rows, cols, sheet;
    QRect rect;
    QVector<QVariant> values;
    Val() : array(false), ref(false), rows(1), cols(1), sheet(0) {}
    Val(const QVariant &x) : v(x), array(false), ref(false), rows(1), cols(1), sheet(0) {}
    bool many() const { return rows * cols != 1; }
    static Val matrix(int r, int c) { Val m; m.array = true; m.rows = r; m.cols = c; m.values.resize(r * c); return m; }
};

} // namespace

// ---------------------------------------------------------------- evaluation

struct FormulaCall {
    FormulaEngine *e;
    int sheet, row, col;

    QVariant at(const Val &x, int r, int c) const
    {
        if (x.rows == 1) r = 0;
        if (x.cols == 1) c = 0;
        if (r >= x.rows || c >= x.cols) return ERR_NA;
        if (x.array) return x.values.at(r * x.cols + c);
        if (x.ref) return e->value(x.sheet, x.rect.y() + r, x.rect.x() + c);
        return x.v;
    }
    QVariant single(const Val &x) const { return x.rows < 1 || x.cols < 1 ? QVariant() : at(x, 0, 0); }

    Val rangeVal(int sh, QRect r) const
    {
        Val v;
        v.ref = true;
        v.sheet = sh;
        const QSize used = e->m_sheets->usedSize(sh);
        // whole rows and columns end at the last used cell
        if (r.bottom() >= MaxRow - 1) r.setBottom(qMax(r.top(), used.height() - 1));
        if (r.right() >= MaxCol - 1) r.setRight(qMax(r.left(), used.width() - 1));
        v.rect = r;
        v.rows = r.height();
        v.cols = r.width();
        return v;
    }

    Val eval(const FormulaNode *n)
    {
        switch (n->kind) {
        case FormulaNode::Value: return n->value;
        case FormulaNode::Missing: return QVariant();
        case FormulaNode::Reference: {
            const int s = n->ref.sheet.isEmpty() ? sheet : e->m_sheets->sheetIndex(n->ref.sheet, sheet);
            return s < 0 ? Val(ERR_REF) : rangeVal(s, n->ref.rect());
        }
        case FormulaNode::Array: {
            Val m = Val::matrix(n->rows, n->cols);
            for (int i = 0; i < n->kids.size(); ++i) m.values[i] = n->kids.at(i)->value;
            return m;
        }
        case FormulaNode::Plus: return eval(n->kids.at(0).data());
        case FormulaNode::Negate: return map1(eval(n->kids.at(0).data()), true);
        case FormulaNode::Percent: return map1(eval(n->kids.at(0).data()), false);
        case FormulaNode::Binary: {
            const Val a = eval(n->kids.at(0).data()), b = eval(n->kids.at(1).data());
            const char op = n->op.size() == 2 ? (n->op == QLatin1String("<>") ? '!' : n->op == QLatin1String("<=") ? 'l' : 'g') : n->op.at(0).toLatin1();
            if (!a.many() && !b.many()) return operate(op, single(a), single(b));
            if (!fits(a, b)) return Val(ERR_NA);
            Val m = Val::matrix(qMax(a.rows, b.rows), qMax(a.cols, b.cols));
            for (int r = 0; r < m.rows; ++r) for (int c = 0; c < m.cols; ++c) m.values[r * m.cols + c] = operate(op, at(a, r, c), at(b, r, c));
            return m;
        }
        case FormulaNode::Call: return call(n);
        }
        return Val(ERR_VALUE);
    }
    static bool fits(const Val &a, const Val &b) { return qint64(qMax(a.rows, b.rows)) * qMax(a.cols, b.cols) <= 4000000 && a.rows && b.rows && a.cols && b.cols; }

    Val map1(const Val &a, bool negate) const
    {
        Val m = Val::matrix(a.rows, a.cols);
        for (int r = 0; r < a.rows; ++r) for (int c = 0; c < a.cols; ++c) {
            double d;
            QString err;
            m.values[r * a.cols + c] = toNum(at(a, r, c), &d, &err) ? num(negate ? -d : d / 100) : QVariant(err);
        }
        return a.many() ? m : Val(m.values.value(0));
    }

    static QVariant operate(char op, const QVariant &a, const QVariant &b)
    {
        if (isErr(a)) return a;
        if (isErr(b)) return b;
        switch (op) {
        case '&': return toText(a) + toText(b);
        case '=': return compareValues(a, b) == 0;
        case '!': return compareValues(a, b) != 0;
        case '<': return compareValues(a, b) < 0;
        case '>': return compareValues(a, b) > 0;
        case 'l': return compareValues(a, b) <= 0;
        case 'g': return compareValues(a, b) >= 0;
        }
        double x, y;
        QString err;
        if (!toNum(a, &x, &err) || !toNum(b, &y, &err)) return err;
        const bool da = a.type() == QVariant::Date || a.type() == QVariant::DateTime, db = b.type() == QVariant::Date || b.type() == QVariant::DateTime;
        switch (op) {
        case '+':
            if (da != db) return dateValue(dateOf(x + y));      // a date plus days is a date
            return num(x + y);
        case '-': {
            if (da && !db) return dateValue(dateOf(x - y));
            const double d = x - y;
            return num(std::fabs(d) < 1e-15 * std::max(std::fabs(x), std::fabs(y)) * 4 ? 0 : d);
        }
        case '*': return num(x * y);
        case '/': return y == 0 ? QVariant(ERR_DIV) : num(x / y);
        case '^': return x == 0 && y == 0 ? QVariant(ERR_NUM) : x == 0 && y < 0 ? QVariant(ERR_DIV) : num(std::pow(x, y));
        }
        return ERR_VALUE;
    }

    // ---- arguments
    // Numbers of the arguments. Text and TRUE/FALSE inside ranges are skipped, typed directly they count.
    bool numbers(const QVector<Val> &args, int from, QVector<double> *out, QString *err, bool skipErrors = false) const
    {
        for (int i = from; i < args.size(); ++i) {
            const Val &a = args.at(i);
            if (!a.ref && !a.array) {
                double d;
                if (isEmpty(a.v)) { continue; }
                if (!toNum(a.v, &d, err)) { if (skipErrors) continue; return false; }
                *out << d;
                continue;
            }
            for (int r = 0; r < a.rows; ++r) for (int c = 0; c < a.cols; ++c) {
                const QVariant v = at(a, r, c);
                if (v.type() == QVariant::Double) { *out << v.toDouble(); continue; }
                if (isNum(v)) { double d; toNum(v, &d, err); *out << d; }
                else if (!skipErrors && isErr(v)) { *err = v.toString(); return false; }
            }
        }
        return true;
    }
    QVector<QVariant> flat(const Val &a) const
    {
        QVector<QVariant> out;
        out.reserve(a.rows * a.cols);
        for (int r = 0; r < a.rows; ++r) for (int c = 0; c < a.cols; ++c) out << at(a, r, c);
        return out;
    }
    // Pairs of numbers of two equally long ranges
    bool pairs(const Val &a, const Val &b, QVector<double> *x, QVector<double> *y, QString *err) const
    {
        const QVector<QVariant> p = flat(a), q = flat(b);
        if (p.size() != q.size()) { *err = ERR_NA; return false; }
        for (int i = 0; i < p.size(); ++i) {
            if (isErr(p.at(i))) { *err = p.at(i).toString(); return false; }
            if (isErr(q.at(i))) { *err = q.at(i).toString(); return false; }
            if (!isNum(p.at(i)) || !isNum(q.at(i))) continue;
            double u, v;
            toNum(p.at(i), &u, err);
            toNum(q.at(i), &v, err);
            *x << u;
            *y << v;
        }
        return true;
    }

    Val call(const FormulaNode *n)
    {
        const Fn f = n->fn;
        // functions that do not look at every argument
        switch (f) {
        case Fn_IF: {
            const Val t = eval(n->kids.at(0).data());
            if (t.many()) break;
            const QVariant v = single(t);
            if (isErr(v)) return v;
            double d;
            QString err;
            bool yes;
            if (v.type() == QVariant::String && !v.toString().compare(QLatin1String("TRUE"), Qt::CaseInsensitive)) yes = true;
            else if (v.type() == QVariant::String && !v.toString().compare(QLatin1String("FALSE"), Qt::CaseInsensitive)) yes = false;
            else if (!toNum(v, &d, &err)) return Val(err);
            else yes = d != 0;
            if (yes) return value0(n->kids.at(1).data());
            return n->kids.size() > 2 ? value0(n->kids.at(2).data()) : Val(false);
        }
        case Fn_IFS:
            for (int i = 0; i + 1 < n->kids.size(); i += 2) {
                const QVariant v = single(eval(n->kids.at(i).data()));
                double d;
                QString err;
                if (!toNum(v, &d, &err)) return Val(err);
                if (d != 0) return value0(n->kids.at(i + 1).data());
            }
            return Val(ERR_NA);
        case Fn_SWITCH: {
            const QVariant v = single(eval(n->kids.at(0).data()));
            if (isErr(v)) return v;
            int i = 1;
            for (; i + 1 < n->kids.size(); i += 2) if (compareValues(v, single(eval(n->kids.at(i).data()))) == 0) return value0(n->kids.at(i + 1).data());
            return i < n->kids.size() ? value0(n->kids.at(i).data()) : Val(ERR_NA);
        }
        case Fn_CHOOSE: {
            double d;
            QString err;
            if (!toNum(single(eval(n->kids.at(0).data())), &d, &err)) return Val(err);
            const int i = int(d);
            return i >= 1 && i < n->kids.size() ? value0(n->kids.at(i).data()) : Val(ERR_VALUE);
        }
        case Fn_IFERROR: case Fn_IFNA: {
            const Val v = eval(n->kids.at(0).data());
            if (v.many()) break;
            const QVariant x = single(v);
            if (f == Fn_IFERROR ? isErr(x) : isNA(x)) return value0(n->kids.at(1).data());
            return v;
        }
        default: break;
        }
        QVector<Val> args;
        args.reserve(n->kids.size());
        foreach (const FormulaNodePtr &k, n->kids) args << eval(k.data());
        if (elementwise(f)) {
            int rows = 1, cols = 1;
            foreach (const Val &a, args) { rows = qMax(rows, a.rows); cols = qMax(cols, a.cols); }
            QVector<QVariant> one(args.size());
            if (rows * cols == 1) {
                for (int i = 0; i < args.size(); ++i) one[i] = single(args.at(i));
                return scalar(f, one);
            }
            if (qint64(rows) * cols > 4000000) return Val(ERR_NUM);
            Val m = Val::matrix(rows, cols);
            for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) {
                for (int i = 0; i < args.size(); ++i) one[i] = at(args.at(i), r, c);
                m.values[r * cols + c] = scalar(f, one);
            }
            return m;
        }
        return ranged(f, n, args);
    }
    // a missing value is 0
    Val value0(const FormulaNode *n) { return n->kind == FormulaNode::Missing ? Val(0.0) : eval(n); }

    // ---- one value per argument
    QVariant scalar(Fn f, const QVector<QVariant> &a) const
    {
        switch (f) {
        case Fn_ISBLANK: return isEmpty(a.at(0));
        case Fn_ISNUMBER: return isNum(a.at(0));
        case Fn_ISTEXT: return a.at(0).type() == QVariant::String && !isEmpty(a.at(0)) && !isErr(a.at(0));
        case Fn_ISNONTEXT: return a.at(0).type() != QVariant::String || isErr(a.at(0));
        case Fn_ISLOGICAL: return a.at(0).type() == QVariant::Bool;
        case Fn_ISERROR: return isErr(a.at(0));
        case Fn_ISERR: return isErr(a.at(0)) && !isNA(a.at(0));
        case Fn_ISNA: return isNA(a.at(0));
        case Fn_IFERROR: return isErr(a.at(0)) ? a.at(1) : a.at(0);
        case Fn_IFNA: return isNA(a.at(0)) ? a.at(1) : a.at(0);
        default: break;
        }
        if (f == Fn_IF) {
            double d;
            QString err;
            if (!toNum(a.at(0), &d, &err)) return err;
            return d != 0 ? a.at(1) : a.size() > 2 ? a.at(2) : QVariant(false);
        }
        foreach (const QVariant &v, a) if (isErr(v)) return v;

        // text functions
        const QString s = toText(a.at(0));
        switch (f) {
        case Fn_LEN: return double(s.size());
        case Fn_UPPER: return s.toUpper();
        case Fn_LOWER: return s.toLower();
        case Fn_TRIM: return s.simplified();
        case Fn_PROPER: {
            QString o = s.toLower();
            for (int i = 0; i < o.size(); ++i) if (o.at(i).isLetter() && (i == 0 || !o.at(i - 1).isLetter())) o[i] = o.at(i).toUpper();
            return o;
        }
        case Fn_CLEAN: { QString o; foreach (const QChar &c, s) if (c.unicode() >= 32) o += c; return o; }
        case Fn_EXACT: return s == toText(a.at(1));
        case Fn_CODE: case Fn_UNICODE_: return s.isEmpty() ? QVariant(ERR_VALUE) : QVariant(double(s.at(0).unicode()));
        case Fn_VALUE: case Fn_DATEVALUE: case Fn_TIMEVALUE: {
            double d;
            QString err;
            if (s.isEmpty()) return ERR_VALUE;
            if (!toNum(a.at(0), &d, &err)) return err;
            if (f == Fn_DATEVALUE) return dateValue(dateOf(std::floor(d)));
            return f == Fn_TIMEVALUE ? d - std::floor(d) : d;
        }
        case Fn_NUMBERVALUE: {
            QString t = s;
            const QString dec = a.size() > 1 && !toText(a.at(1)).isEmpty() ? toText(a.at(1)).left(1) : QStringLiteral(".");
            const QString grp = a.size() > 2 && !toText(a.at(2)).isEmpty() ? toText(a.at(2)).left(1) : (dec == QLatin1String(",") ? QStringLiteral(".") : QStringLiteral(","));
            t.remove(grp).remove(' ').replace(dec, QLatin1String("."));
            const bool pct = t.endsWith('%');
            if (pct) t.chop(1);
            bool ok;
            const double d = t.toDouble(&ok);
            return ok ? QVariant(pct ? d / 100 : d) : QVariant(ERR_VALUE);
        }
        case Fn_TEXT: {
            const QString fmt = toText(a.at(1));
            if (a.at(0).type() == QVariant::String || a.at(0).type() == QVariant::Bool) {
                double d;
                QString err;
                if (a.at(0).type() == QVariant::Bool || !toNum(a.at(0), &d, &err)) return s;
                return NumberFormat::isDatePattern(fmt) ? NumberFormat::format(dateOf(d), fmt) : NumberFormat::format(d, fmt);
            }
            if (isNum(a.at(0)) && a.at(0).type() != QVariant::Date && a.at(0).type() != QVariant::DateTime && NumberFormat::isDatePattern(fmt))
                return NumberFormat::format(dateOf(a.at(0).toDouble()), fmt);
            if (!NumberFormat::isDatePattern(fmt)) {
                double d;
                QString err;
                toNum(a.at(0), &d, &err);
                return NumberFormat::format(d, fmt);
            }
            return NumberFormat::format(a.at(0), fmt);
        }
        case Fn_FIND: case Fn_SEARCH: {
            const QString in = toText(a.at(1));
            double st = 1;
            QString err;
            if (a.size() > 2 && !toNum(a.at(2), &st, &err)) return err;
            if (st < 1 || st > in.size() + 1) return ERR_VALUE;
            const int i = f == Fn_FIND ? in.indexOf(s, int(st) - 1) : wildcard(s, false).indexIn(in, int(st) - 1);
            return i < 0 ? QVariant(ERR_VALUE) : QVariant(double(i + 1));
        }
        case Fn_SUBSTITUTE: {
            const QString from = toText(a.at(1)), to = toText(a.at(2));
            if (from.isEmpty()) return s;
            QString o = s;
            if (a.size() < 4 || isEmpty(a.at(3))) return o.replace(from, to);
            double k;
            QString err;
            if (!toNum(a.at(3), &k, &err)) return err;
            if (k < 1) return ERR_VALUE;
            int p = -1;
            for (int i = 0; i < int(k); ++i) { p = s.indexOf(from, p < 0 ? 0 : p + from.size()); if (p < 0) return s; }
            return o.replace(p, from.size(), to);
        }
        case Fn_TEXTBEFORE: case Fn_TEXTAFTER: {
            const QString d = toText(a.at(1));
            double k = 1;
            QString err;
            if (a.size() > 2 && !toNum(a.at(2), &k, &err)) return err;
            if (d.isEmpty() || k == 0) return ERR_VALUE;
            int p = -1;
            if (k > 0) for (int i = 0; i < int(k); ++i) { p = s.indexOf(d, p < 0 ? 0 : p + d.size()); if (p < 0) return ERR_NA; }
            else {
                p = s.size();
                for (int i = 0; i < int(-k); ++i) { p = p > 0 ? s.lastIndexOf(d, p - s.size() - 1) : -1; if (p < 0) return ERR_NA; }
            }
            return f == Fn_TEXTBEFORE ? s.left(p) : s.mid(p + d.size());
        }
        case Fn_REPLACE: {
            double st, cnt;
            QString err;
            if (!toNum(a.at(1), &st, &err) || !toNum(a.at(2), &cnt, &err)) return err;
            if (st < 1 || cnt < 0) return ERR_VALUE;
            return s.left(int(st) - 1) + toText(a.at(3)) + s.mid(int(st) - 1 + int(cnt));
        }
        case Fn_DATEDIF: {
            double x, y;
            QString err;
            if (!toNum(a.at(0), &x, &err) || !toNum(a.at(1), &y, &err)) return err;
            if (x > y) return ERR_NUM;
            const QDate p = dateOf(x).date(), q = dateOf(y).date();
            const QString u = toText(a.at(2)).toUpper();
            int months = (q.year() - p.year()) * 12 + q.month() - p.month();
            if (q.day() < p.day()) --months;
            if (u == QLatin1String("D")) return double(p.daysTo(q));
            if (u == QLatin1String("M")) return double(months);
            if (u == QLatin1String("Y")) return double(months / 12);
            if (u == QLatin1String("YM")) return double(months % 12);
            if (u == QLatin1String("MD")) return double(p.addMonths(months).daysTo(q));
            if (u == QLatin1String("YD")) return double(p.addYears(months / 12).daysTo(q));
            return ERR_NUM;
        }
        case Fn_DECIMAL: {
            double r;
            QString err;
            if (!toNum(a.at(1), &r, &err)) return err;
            bool ok = false;
            const qlonglong v = r >= 2 && r <= 36 ? s.trimmed().toLongLong(&ok, int(r)) : 0;
            return ok ? QVariant(double(v)) : QVariant(ERR_NUM);
        }
        default: break;
        }

        // the remaining ones take numbers, some after a text
        const bool textFirst = f == Fn_LEFT || f == Fn_RIGHT || f == Fn_MID || f == Fn_REPT;
        double d[6] = { 0, 0, 0, 0, 0, 0 };
        const int n = qMin(a.size(), 6);
        for (int i = textFirst ? 1 : 0; i < n; ++i) { QString err; if (!toNum(a.at(i), &d[i], &err)) return err; }
        const double x = d[0], y = d[1];
        const bool given = n > 1 && !isEmpty(a.at(1));
        switch (f) {
        case Fn_LEFT: case Fn_RIGHT: {
            const int c = given ? int(y) : 1;
            return c < 0 ? QVariant(ERR_VALUE) : QVariant(f == Fn_LEFT ? s.left(c) : s.right(c));
        }
        case Fn_MID: return y < 1 || d[2] < 0 ? QVariant(ERR_VALUE) : QVariant(s.mid(int(y) - 1, int(qMin(d[2], 1e9))));
        case Fn_REPT: return y < 0 || y * s.size() > 32767 ? QVariant(ERR_VALUE) : QVariant(s.repeated(int(y)));
        case Fn_CHAR: case Fn_UNICHAR: return x < 1 || x > 65535 ? QVariant(ERR_VALUE) : QVariant(QString(QChar(ushort(x))));
        case Fn_FIXED: case Fn_DOLLAR: {
            const int dg = qBound(-15, given ? int(y) : 2, 15);
            const QString p = (f == Fn_FIXED && n > 2 && d[2] != 0 ? QStringLiteral("0") : QStringLiteral("#,##0")) + (dg > 0 ? '.' + QString(dg, '0') : QString());
            return NumberFormat::format(roundTo(x, dg), f == Fn_DOLLAR ? '$' + p + QStringLiteral(";($") + p + ')' : p);
        }
        case Fn_NOT: return x == 0;
        case Fn_ISEVEN: return std::fmod(std::trunc(x), 2) == 0;
        case Fn_ISODD: return std::fmod(std::trunc(x), 2) != 0;
        case Fn_ABS: return std::fabs(x);
        case Fn_SIGN: return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0;
        case Fn_ROUND: return num(roundTo(x, int(y)));
        case Fn_ROUNDUP: case Fn_ROUNDDOWN: case Fn_TRUNC: {
            const int dg = int(y);
            if (dg > 15) return x;
            const double p = std::pow(10.0, std::abs(dg));
            double v = std::fabs(dg >= 0 ? x * p : x / p);
            const double near = std::floor(v + 0.5);
            v = sameNumber(v, near) ? near : f == Fn_ROUNDUP ? std::ceil(v) : std::floor(v);
            v = dg >= 0 ? v / p : v * p;
            return num(x < 0 ? -v : v);
        }
        case Fn_MROUND: return y == 0 ? QVariant(0.0) : x * y < 0 ? QVariant(ERR_NUM) : num(roundTo(x / y, 0) * y);
        case Fn_CEILING: case Fn_FLOOR: {
            const double step = given ? std::fabs(y) : 1;
            if (step == 0) return f == Fn_CEILING ? QVariant(0.0) : QVariant(ERR_DIV);
            const double q = x / step, near = std::floor(q + 0.5);
            return num((sameNumber(q, near) ? near : f == Fn_CEILING ? std::ceil(q) : std::floor(q)) * step);
        }
        case Fn_INT: return std::floor(x);
        case Fn_EVEN: { const double v = std::ceil(std::fabs(x) / 2) * 2; return x < 0 ? -v : v; }
        case Fn_ODD: { const double v = std::fabs(x) <= 1 ? 1 : std::ceil((std::fabs(x) - 1) / 2) * 2 + 1; return x < 0 ? -v : v; }
        case Fn_MOD: { if (y == 0) return ERR_DIV; const double v = x - y * std::floor(x / y); return num(std::fabs(v) < 1e-14 * std::fabs(x) ? 0 : v); }
        case Fn_QUOTIENT: return y == 0 ? QVariant(ERR_DIV) : num(std::trunc(x / y));
        case Fn_POWER: return operate('^', x, y);
        case Fn_SQRT: return num(std::sqrt(x));
        case Fn_EXP: return num(std::exp(x));
        case Fn_LN: return x <= 0 ? QVariant(ERR_NUM) : num(std::log(x));
        case Fn_LOG10: return x <= 0 ? QVariant(ERR_NUM) : num(std::log10(x));
        case Fn_LOG: { const double b = given ? y : 10; return x <= 0 || b <= 0 ? QVariant(ERR_NUM) : b == 1 ? QVariant(ERR_DIV) : num(b == 10 ? std::log10(x) : std::log(x) / std::log(b)); }
        case Fn_SIN: return num(std::sin(x));
        case Fn_COS: return num(std::cos(x));
        case Fn_TAN: return num(std::tan(x));
        case Fn_ASIN: return num(std::asin(x));
        case Fn_ACOS: return num(std::acos(x));
        case Fn_ATAN: return num(std::atan(x));
        case Fn_ATAN2: return x == 0 && y == 0 ? QVariant(ERR_DIV) : num(std::atan2(y, x));
        case Fn_SINH: return num(std::sinh(x));
        case Fn_COSH: return num(std::cosh(x));
        case Fn_TANH: return num(std::tanh(x));
        case Fn_DEGREES: return num(x * 180 / M_PI);
        case Fn_RADIANS: return num(x * M_PI / 180);
        case Fn_FACT: return x < 0 || x > 170 ? QVariant(ERR_NUM) : num(std::floor(std::tgamma(std::floor(x) + 1) + 0.5));
        case Fn_COMBIN: case Fn_PERMUT: {
            const double nn = std::floor(x), k = std::floor(y);
            if (nn < 0 || k < 0 || k > nn || k > 100000) return ERR_NUM;
            double v = 1;
            if (f == Fn_PERMUT) { for (double i = 0; i < k; ++i) v *= nn - i; return num(v); }
            const double kk = qMin(k, nn - k);
            for (double i = 1; i <= kk; ++i) v = v * (nn - kk + i) / i;
            return num(std::floor(v + 0.5));
        }
        case Fn_ROMAN: {
            int v = int(x);
            if (v < 0 || v > 3999) return ERR_VALUE;
            static const int k[] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
            static const char *t[] = { "M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I" };
            QString o;
            for (int i = 0; i < 13; ++i) while (v >= k[i]) { o += QLatin1String(t[i]); v -= k[i]; }
            return o;
        }
        case Fn_BASE: return x < 0 || x > 9e15 || y < 2 || y > 36 ? QVariant(ERR_NUM) : QVariant(QString::number(qlonglong(x), int(y)).toUpper().rightJustified(qBound(0, int(d[2]), 255), '0'));
        case Fn_DATE: {
            const int yr = int(x) < 1900 ? int(x) + 1900 : int(x);
            if (yr > 9999 || x < 0) return ERR_NUM;
            return dateValue(QDateTime(QDate(yr, 1, 1).addMonths(int(y) - 1).addDays(int(d[2]) - 1), QTime(0, 0)));
        }
        case Fn_TIME: { const double v = (x * 3600 + y * 60 + d[2]) / 86400; return v < 0 ? QVariant(ERR_NUM) : num(v - std::floor(v)); }
        case Fn_YEAR: return double(dateOf(x).date().year());
        case Fn_MONTH: return double(dateOf(x).date().month());
        case Fn_DAY: return double(dateOf(x).date().day());
        case Fn_HOUR: return double(dateOf(x + 1e-9).time().hour());
        case Fn_MINUTE: return double(dateOf(x + 1e-9).time().minute());
        case Fn_SECOND: return double(dateOf(x + 1e-9).time().second());
        case Fn_WEEKDAY: {
            const int wd = dateOf(x).date().dayOfWeek(), t = given ? int(y) : 1;   // Monday = 1
            if (t == 1 || t == 17) return double(wd % 7 + 1);
            if (t == 2 || t == 11) return double(wd);
            if (t == 3) return double(wd - 1);
            return t >= 12 && t <= 16 ? QVariant(double((wd - (t - 10) + 7) % 7 + 1)) : QVariant(ERR_NUM);
        }
        case Fn_WEEKNUM: {
            const QDate q = dateOf(x).date();
            const int t = given ? int(y) : 1;
            if (t == 21) return double(q.weekNumber());
            const int start = t == 2 || t == 11 ? 1 : t >= 12 && t <= 17 ? t - 10 : 7;   // first day of the week
            const int offset = (QDate(q.year(), 1, 1).dayOfWeek() - start + 7) % 7;
            return double((q.dayOfYear() - 1 + offset) / 7 + 1);
        }
        case Fn_ISOWEEKNUM: return double(dateOf(x).date().weekNumber());
        case Fn_EDATE: return dateValue(QDateTime(dateOf(x).date().addMonths(int(y)), QTime(0, 0)));
        case Fn_EOMONTH: { const QDate q = dateOf(x).date().addMonths(int(y)); return dateValue(QDateTime(QDate(q.year(), q.month(), q.daysInMonth()), QTime(0, 0))); }
        case Fn_DAYS: return std::floor(x) - std::floor(y);
        case Fn_DAYS360: case Fn_YEARFRAC: {
            const int basis = f == Fn_YEARFRAC ? int(d[2]) : d[2] != 0 ? 4 : 0;
            QDate p = dateOf(x).date(), q = dateOf(y).date();
            if (f == Fn_YEARFRAC && p > q) std::swap(p, q);
            if (basis == 2) return p.daysTo(q) / 360.0;
            if (basis == 3) return p.daysTo(q) / 365.0;
            if (basis == 1) {
                double sum = 0;
                for (int yy = p.year(); yy <= q.year(); ++yy) sum += QDate(yy, 1, 1).daysInYear();
                if (q <= p.addYears(1)) {   // within one year: does it contain 29 February?
                    bool leap = p.year() == q.year() && QDate::isLeapYear(p.year());
                    if (QDate::isLeapYear(p.year()) && p <= QDate(p.year(), 2, 29) && q >= QDate(p.year(), 2, 29)) leap = true;
                    if (QDate::isLeapYear(q.year()) && q >= QDate(q.year(), 2, 29) && p <= QDate(q.year(), 2, 29)) leap = true;
                    return p.daysTo(q) / (leap ? 366.0 : 365.0);
                }
                return p.daysTo(q) / (sum / (q.year() - p.year() + 1));
            }
            int d1 = p.day(), d2 = q.day();
            if (basis == 4) { d1 = qMin(d1, 30); d2 = qMin(d2, 30); }
            else {
                if (p.month() == 2 && d1 == p.daysInMonth() && q.month() == 2 && d2 == q.daysInMonth()) d2 = 30;
                if (p.month() == 2 && d1 == p.daysInMonth()) d1 = 30;
                if (d2 == 31 && d1 >= 30) d2 = 30;
                if (d1 == 31) d1 = 30;
            }
            const double days = (q.year() - p.year()) * 360.0 + (q.month() - p.month()) * 30 + d2 - d1;
            return f == Fn_DAYS360 ? days : days / 360;
        }
        default: return ERR_VALUE;
        }
    }

    // ---- statistics on a list of numbers
    static QVariant statistic(Fn f, QVector<double> v)
    {
        const int n = v.size();
        double sum = 0;
        foreach (double d, v) sum += d;
        switch (f) {
        case Fn_SUM: return num(sum);
        case Fn_COUNT: return double(n);
        case Fn_AVERAGE: return n ? num(sum / n) : QVariant(ERR_DIV);
        case Fn_MIN: return n ? *std::min_element(v.begin(), v.end()) : 0.0;
        case Fn_MAX: return n ? *std::max_element(v.begin(), v.end()) : 0.0;
        case Fn_PRODUCT: { double p = n ? 1 : 0; foreach (double d, v) p *= d; return num(p); }
        case Fn_SUMSQ: { double p = 0; foreach (double d, v) p += d * d; return num(p); }
        case Fn_MEDIAN: if (!n) return ERR_NUM; std::sort(v.begin(), v.end()); return n % 2 ? v.at(n / 2) : (v.at(n / 2 - 1) + v.at(n / 2)) / 2;
        case Fn_MODE: {
            QHash<double, int> cnt;
            int best = 1;
            double m = 0;
            foreach (double d, v) best = qMax(best, ++cnt[d]);
            if (best < 2) return ERR_NA;
            foreach (double d, v) if (cnt.value(d) == best) { m = d; break; }
            return m;
        }
        case Fn_STDEV: case Fn_STDEVP: case Fn_VAR: case Fn_VARP: case Fn_DEVSQ: case Fn_AVEDEV: {
            const bool sample = f == Fn_STDEV || f == Fn_VAR;
            if (n < (sample ? 2 : 1)) return f == Fn_DEVSQ || f == Fn_AVEDEV ? ERR_NUM : ERR_DIV;
            const double m = sum / n;
            double q = 0;
            foreach (double d, v) q += f == Fn_AVEDEV ? std::fabs(d - m) : (d - m) * (d - m);
            if (f == Fn_DEVSQ) return num(q);
            q /= sample ? n - 1 : n;
            return num(f == Fn_STDEV || f == Fn_STDEVP ? std::sqrt(q) : q);
        }
        case Fn_GEOMEAN: { if (!n) return ERR_NUM; double q = 0; foreach (double d, v) { if (d <= 0) return ERR_NUM; q += std::log(d); } return num(std::exp(q / n)); }
        case Fn_HARMEAN: { if (!n) return ERR_NUM; double q = 0; foreach (double d, v) { if (d <= 0) return ERR_NUM; q += 1 / d; } return num(n / q); }
        default: return ERR_VALUE;
        }
    }
    static QVariant percentile(QVector<double> v, double k)
    {
        if (v.isEmpty() || k < 0 || k > 1) return ERR_NUM;
        std::sort(v.begin(), v.end());
        const double p = k * (v.size() - 1);
        const int i = int(std::floor(p));
        return i + 1 < v.size() ? num(v.at(i) + (p - i) * (v.at(i + 1) - v.at(i))) : num(v.last());
    }

    // ---- lookup. exact: 0; next smaller: -1; next larger: 1; wildcard: 2. Returns the position or -1.
    int position(const QVariant &what, const Val &in, int mode, bool fromEnd = false) const
    {
        const int n = in.rows * in.cols;
        const bool column = in.cols == 1;
        const bool pattern = mode == 2 && what.type() == QVariant::String && (what.toString().contains('*') || what.toString().contains('?') || what.toString().contains('~'));
        if ((mode == 0 || (mode == 2 && !pattern)) && in.ref && n > 64 && !fromEnd) {
            // many VLOOKUPs search the same column: index it once per calculation
            const QString id = QStringLiteral("%1/%2/%3/%4/%5").arg(in.sheet).arg(in.rect.x()).arg(in.rect.y()).arg(in.cols).arg(in.rows);
            QHash<QString, QHash<QString, int> >::iterator it = e->m_lookup.find(id);
            if (it == e->m_lookup.end()) {
                QHash<QString, int> index;
                index.reserve(n);
                for (int i = 0; i < n; ++i) {
                    const QVariant v = column ? at(in, i, 0) : at(in, 0, i);
                    if (isEmpty(v)) continue;
                    const QString k = lookupKey(v);
                    if (!index.contains(k)) index.insert(k, i);
                }
                it = e->m_lookup.insert(id, index);
            }
            return it.value().value(lookupKey(what), -1);
        }
        const QRegExp rx = pattern ? wildcard(what.toString(), true) : QRegExp();
        int best = -1;
        QVariant bestValue;
        for (int k = 0; k < n; ++k) {
            const int i = fromEnd ? n - 1 - k : k;
            const QVariant v = column ? at(in, i, 0) : at(in, 0, i);
            if (isEmpty(v) || isErr(v)) continue;
            if (pattern) { if (v.type() == QVariant::String && rx.indexIn(v.toString()) >= 0) return i; continue; }
            if (typeRank(v) != (isEmpty(what) ? 1 : typeRank(what))) continue;
            const int c = compareValues(v, what);
            if (c == 0) return i;
            if (mode == -1 && c < 0 && (best < 0 || compareValues(v, bestValue) > 0)) { best = i; bestValue = v; }
            if (mode == 1 && c > 0 && (best < 0 || compareValues(v, bestValue) < 0)) { best = i; bestValue = v; }
        }
        return best;
    }
    static QString lookupKey(const QVariant &v)
    {
        double d;
        QString err;
        if (isNum(v) || isEmpty(v)) { toNum(v, &d, &err); return QStringLiteral("n") + QString::number(d, 'g', 15); }
        return v.type() == QVariant::Bool ? QStringLiteral("b") + toText(v) : QStringLiteral("t") + v.toString().toLower();
    }
    // Sorted data (MATCH type 1, VLOOKUP TRUE): the last value that is not larger
    int lastNotLarger(const QVariant &what, const Val &in) const
    {
        const bool column = in.cols == 1;
        int lo = 0, hi = in.rows * in.cols - 1, found = -1;
        while (lo <= hi) {
            const int mid = (lo + hi) / 2;
            int k = mid;
            QVariant v;
            for (; k <= hi; ++k) { v = column ? at(in, k, 0) : at(in, 0, k); if (!isEmpty(v) && typeRank(v) == typeRank(what)) break; }   // skip headings and gaps
            if (k > hi) { hi = mid - 1; continue; }
            if (compareValues(v, what) <= 0) { found = k; lo = k + 1; } else hi = mid - 1;
        }
        return found;
    }
    Val slice(const Val &t, int r, int c, int rows, int cols) const
    {
        if (t.ref) return rangeVal(t.sheet, QRect(t.rect.x() + c, t.rect.y() + r, cols, rows));
        Val m = Val::matrix(rows, cols);
        for (int i = 0; i < rows; ++i) for (int j = 0; j < cols; ++j) m.values[i * cols + j] = at(t, r + i, c + j);
        return m;
    }

    bool holiday(const QSet<qint64> &h, const QDate &d) const { return d.dayOfWeek() > 5 || h.contains(d.toJulianDay()); }

    // ---- functions that look at whole ranges
    Val ranged(Fn f, const FormulaNode *node, const QVector<Val> &a)
    {
        QString err;
        QVector<double> v;
        // a plain number argument
        #define NUMARG(name, i, def) double name = def; if (i < a.size() && !isEmpty(single(a.at(i))) && !toNum(single(a.at(i)), &name, &err)) return Val(err);
        switch (f) {
        case Fn_TRUE_: return Val(true);
        case Fn_FALSE_: return Val(false);
        case Fn_NA: return Val(ERR_NA);
        case Fn_PI: return Val(M_PI);
        case Fn_TODAY: return Val(QDate::currentDate());
        case Fn_NOW: return Val(QDateTime::currentDateTime());
        case Fn_RAND: return Val(randomNumber());
        case Fn_RANDBETWEEN: {
            NUMARG(lo, 0, 0) NUMARG(hi, 1, 0)
            lo = std::ceil(lo);
            hi = std::floor(hi);
            return lo > hi ? Val(ERR_NUM) : Val(lo + std::floor(randomNumber() * (hi - lo + 1)));
        }
        case Fn_N: { const QVariant x = single(a.at(0)); double d = 0; return isErr(x) ? Val(x) : isNum(x) || x.type() == QVariant::Bool ? (toNum(x, &d, &err), Val(d)) : Val(0.0); }
        case Fn_T: { const QVariant x = single(a.at(0)); return x.type() == QVariant::String ? Val(x) : Val(QString()); }
        case Fn_TYPE: { const QVariant x = single(a.at(0)); return Val(a.at(0).many() ? 64.0 : isErr(x) ? 16.0 : x.type() == QVariant::Bool ? 4.0 : x.type() == QVariant::String ? 2.0 : 1.0); }
        case Fn_ISREF: return Val(a.at(0).ref);
        case Fn_ISFORMULA: return a.at(0).ref ? Val(e->hasFormula(a.at(0).sheet, a.at(0).rect.y(), a.at(0).rect.x())) : Val(ERR_VALUE);
        case Fn_HYPERLINK: return Val(single(a.at(a.size() > 1 ? 1 : 0)));

        case Fn_SUM: case Fn_AVERAGE: case Fn_MIN: case Fn_MAX: case Fn_PRODUCT: case Fn_SUMSQ: case Fn_MEDIAN: case Fn_MODE: case Fn_STDEV: case Fn_STDEVP:
        case Fn_VAR: case Fn_VARP: case Fn_GEOMEAN: case Fn_HARMEAN: case Fn_AVEDEV: case Fn_DEVSQ:
            return numbers(a, 0, &v, &err) ? Val(statistic(f, v)) : Val(err);
        case Fn_COUNT: numbers(a, 0, &v, &err, true); return Val(double(v.size()));
        case Fn_COUNTA: {
            int n = 0;
            foreach (const Val &x, a) for (int r = 0; r < x.rows; ++r) for (int c = 0; c < x.cols; ++c) if (!isEmpty(at(x, r, c))) ++n;
            return Val(double(n));
        }
        case Fn_COUNTBLANK: { int n = 0; foreach (const QVariant &x, flat(a.at(0))) if (isEmpty(x) || (x.type() == QVariant::String && x.toString().isEmpty())) ++n; return Val(double(n)); }
        case Fn_SUBTOTAL: case Fn_AGGREGATE: {
            NUMARG(k, 0, 0)
            static const Fn list[] = { Fn_AVERAGE, Fn_COUNT, Fn_COUNTA, Fn_MAX, Fn_MIN, Fn_PRODUCT, Fn_STDEV, Fn_STDEVP, Fn_SUM, Fn_VAR, Fn_VARP, Fn_MEDIAN, Fn_MODE, Fn_LARGE, Fn_SMALL, Fn_PERCENTILE, Fn_QUARTILE };
            int i = int(k);
            if (f == Fn_SUBTOTAL && i > 100) i -= 100;
            if (i < 1 || i > (f == Fn_SUBTOTAL ? 11 : 17)) return Val(ERR_VALUE);
            const Fn g = list[i - 1];
            if (i >= 14 && a.size() < 4) return Val(ERR_VALUE);
            QVector<Val> rest = a.mid(f == Fn_SUBTOTAL ? 1 : 2);
            if (f == Fn_AGGREGATE) {
                NUMARG(opt, 1, 0)
                if (opt == 2 || opt == 3 || opt == 6 || opt == 7)
                    for (int j = 0; j < rest.size(); ++j) { Val &x = rest[j]; if (!x.many()) continue; Val m = Val::matrix(x.rows, x.cols); m.values = flat(x); for (int q = 0; q < m.values.size(); ++q) if (isErr(m.values.at(q))) m.values[q] = QVariant(); x = m; }
            }
            return ranged(g, node, rest);
        }
        case Fn_SUMPRODUCT: {
            const Val &x = a.at(0);
            foreach (const Val &y, a) if (y.rows != x.rows || y.cols != x.cols) return Val(ERR_VALUE);
            double sum = 0;
            for (int r = 0; r < x.rows; ++r) for (int c = 0; c < x.cols; ++c) {
                double p = 1;
                foreach (const Val &y, a) {
                    const QVariant q = at(y, r, c);
                    if (isErr(q)) return Val(q);
                    double d = 0;
                    if (isNum(q)) toNum(q, &d, &err);
                    p *= d;
                }
                sum += p;
            }
            return Val(num(sum));
        }
        case Fn_SUMIF: case Fn_AVERAGEIF: case Fn_COUNTIF: case Fn_SUMIFS: case Fn_COUNTIFS: case Fn_AVERAGEIFS: case Fn_MINIFS: case Fn_MAXIFS: {
            const bool one = f == Fn_SUMIF || f == Fn_AVERAGEIF || f == Fn_COUNTIF, count = f == Fn_COUNTIF || f == Fn_COUNTIFS;
            const int first = one || f == Fn_COUNTIFS ? 0 : 1;
            const int end = one ? 2 : a.size();
            if ((end - first) % 2) return Val(ERR_VALUE);
            const Val base = a.at(first);
            Val target = one ? (a.size() > 2 && !count ? a.at(2) : base) : first ? a.at(0) : base;
            if (one && target.ref) target.rect.setSize(base.rect.size()), target.rows = base.rows, target.cols = base.cols;   // only its first cell counts
            QList<Criterion> crit;
            for (int i = first; i < end; i += 2) {
                if (a.at(i).rows != base.rows || a.at(i).cols != base.cols) return Val(ERR_VALUE);
                crit << Criterion(single(a.at(i + 1)));
            }
            if (!one && (target.rows != base.rows || target.cols != base.cols)) return Val(ERR_VALUE);
            int n = 0;
            for (int r = 0; r < base.rows; ++r) for (int c = 0; c < base.cols; ++c) {
                bool ok = true;
                for (int i = 0; i < crit.size() && ok; ++i) ok = crit.at(i).matches(at(a.at(first + i * 2), r, c));
                if (!ok) continue;
                ++n;
                if (count) continue;
                const QVariant q = at(target, r, c);
                if (isErr(q)) return Val(q);
                double d;
                if (isNum(q)) { toNum(q, &d, &err); v << d; }
            }
            if (count) return Val(double(n));
            return Val(statistic(f == Fn_SUMIF || f == Fn_SUMIFS ? Fn_SUM : f == Fn_MINIFS ? Fn_MIN : f == Fn_MAXIFS ? Fn_MAX : Fn_AVERAGE, v));
        }
        case Fn_LARGE: case Fn_SMALL: {
            NUMARG(k, 1, 0)
            if (!numbers(a.mid(0, 1), 0, &v, &err)) return Val(err);
            if (k < 1 || k > v.size()) return Val(ERR_NUM);
            std::sort(v.begin(), v.end());
            return Val(f == Fn_SMALL ? v.at(int(k) - 1) : v.at(v.size() - int(k)));
        }
        case Fn_PERCENTILE: case Fn_QUARTILE: {
            NUMARG(k, 1, 0)
            if (!numbers(a.mid(0, 1), 0, &v, &err)) return Val(err);
            return Val(percentile(v, f == Fn_QUARTILE ? std::floor(k) / 4 : k));
        }
        case Fn_PERCENTRANK: {
            NUMARG(x, 1, 0)
            if (!numbers(a.mid(0, 1), 0, &v, &err)) return Val(err);
            std::sort(v.begin(), v.end());
            if (v.size() < 2 || x < v.first() || x > v.last()) return Val(ERR_NA);
            int i = 0;
            while (i + 1 < v.size() && v.at(i + 1) <= x) ++i;
            while (i > 0 && v.at(i - 1) == x) --i;
            double p = i;
            if (v.at(i) < x) p += (x - v.at(i)) / (v.at(i + 1) - v.at(i));
            return Val(std::floor(p / (v.size() - 1) * 1000 + 1e-9) / 1000);
        }
        case Fn_TRIMMEAN: {
            NUMARG(p, 1, 0)
            if (!numbers(a.mid(0, 1), 0, &v, &err)) return Val(err);
            if (p < 0 || p >= 1 || v.isEmpty()) return Val(ERR_NUM);
            std::sort(v.begin(), v.end());
            const int cut = int(v.size() * p / 2 + 1e-9);
            return Val(statistic(Fn_AVERAGE, v.mid(cut, v.size() - 2 * cut)));
        }
        case Fn_RANK: {
            NUMARG(x, 0, 0) NUMARG(up, 2, 0)
            if (!numbers(a.mid(1, 1), 0, &v, &err)) return Val(err);
            int rank = 1;
            bool found = false;
            foreach (double d, v) { if (d == x) found = true; else if (up != 0 ? d < x : d > x) ++rank; }
            return found ? Val(double(rank)) : Val(ERR_NA);
        }
        case Fn_CORREL: case Fn_SLOPE: case Fn_INTERCEPT: case Fn_RSQ: case Fn_FORECAST: {
            const int o = f == Fn_FORECAST ? 1 : 0;
            QVector<double> y, x;
            if (!pairs(a.at(o), a.at(o + 1), &y, &x, &err)) return Val(err);
            const int n = x.size();
            if (n < 2) return Val(ERR_DIV);
            double mx = 0, my = 0, xy = 0, xx = 0, yy = 0;
            for (int i = 0; i < n; ++i) { mx += x.at(i) / n; my += y.at(i) / n; }
            for (int i = 0; i < n; ++i) { xy += (x.at(i) - mx) * (y.at(i) - my); xx += (x.at(i) - mx) * (x.at(i) - mx); yy += (y.at(i) - my) * (y.at(i) - my); }
            if (xx == 0 || ((f == Fn_CORREL || f == Fn_RSQ) && yy == 0)) return Val(ERR_DIV);
            const double slope = xy / xx, r = yy == 0 ? 0 : xy / std::sqrt(xx * yy);
            if (f == Fn_CORREL) return Val(num(r));
            if (f == Fn_RSQ) return Val(num(r * r));
            if (f == Fn_SLOPE) return Val(num(slope));
            NUMARG(at0, 0, 0)
            return Val(num(my - slope * mx + (f == Fn_FORECAST ? slope * at0 : 0)));
        }
        case Fn_AND: case Fn_OR: case Fn_XOR: {
            int yes = 0, n = 0;
            foreach (const Val &x, a) for (int r = 0; r < x.rows; ++r) for (int c = 0; c < x.cols; ++c) {
                const QVariant q = at(x, r, c);
                if (isErr(q)) return Val(q);
                if (isEmpty(q) || (q.type() == QVariant::String && (x.ref || x.array))) continue;
                double d;
                if (!q.toString().compare(QLatin1String("true"), Qt::CaseInsensitive)) d = 1;
                else if (!q.toString().compare(QLatin1String("false"), Qt::CaseInsensitive)) d = 0;
                else if (!toNum(q, &d, &err)) return Val(err);
                ++n;
                if (d != 0) ++yes;
            }
            return n == 0 ? Val(ERR_VALUE) : Val(f == Fn_AND ? yes == n : f == Fn_OR ? yes > 0 : yes % 2 == 1);
        }
        case Fn_GCD: case Fn_LCM: {
            if (!numbers(a, 0, &v, &err)) return Val(err);
            double g = f == Fn_GCD ? 0 : 1;
            foreach (double d, v) {
                double x = std::floor(d), y = g;
                if (x < 0) return Val(ERR_NUM);
                if (f == Fn_LCM && x == 0) return Val(0.0);
                while (y > 0) { const double t = std::fmod(x, y); x = y; y = t; }
                g = f == Fn_GCD ? x : g / x * std::floor(d);
            }
            return Val(num(g));
        }
        case Fn_CONCATENATE: case Fn_CONCAT: case Fn_TEXTJOIN: {
            QStringList parts;
            const bool skip = f == Fn_TEXTJOIN && operate('!', single(a.at(1)), 0.0).toBool() && single(a.at(1)) != QVariant(false);
            for (int i = f == Fn_TEXTJOIN ? 2 : 0; i < a.size(); ++i)
                foreach (const QVariant &q, flat(a.at(i))) {
                    if (isErr(q)) return Val(q);
                    const QString t = toText(q);
                    if (!(skip && t.isEmpty())) parts << t;
                }
            return Val(parts.join(f == Fn_TEXTJOIN ? toText(single(a.at(0))) : QString()));
        }
        case Fn_NETWORKDAYS: case Fn_WORKDAY: {
            NUMARG(x, 0, 0) NUMARG(y, 1, 0)
            QSet<qint64> hol;
            if (a.size() > 2) { if (!numbers(a.mid(2), 0, &v, &err)) return Val(err); foreach (double d, v) hol.insert(dateOf(d).date().toJulianDay()); }
            QDate p = dateOf(x).date();
            if (f == Fn_NETWORKDAYS) {
                QDate q = dateOf(y).date();
                const int sign = p > q ? -1 : 1;
                if (sign < 0) std::swap(p, q);
                if (p.daysTo(q) > 200000) return Val(ERR_NUM);
                int n = 0;
                for (; p <= q; p = p.addDays(1)) if (!holiday(hol, p)) ++n;
                return Val(double(sign * n));
            }
            int left = int(std::fabs(y));
            if (left > 200000) return Val(ERR_NUM);
            while (left > 0) { p = p.addDays(y < 0 ? -1 : 1); if (!holiday(hol, p)) --left; }
            return Val(p);
        }
        case Fn_VLOOKUP: case Fn_HLOOKUP: {
            const QVariant what = single(a.at(0));
            if (isErr(what)) return Val(what);
            NUMARG(idx, 2, 0)
            const Val &t = a.at(1);
            const bool vert = f == Fn_VLOOKUP;
            const int i = int(idx) - 1;
            if (i < 0) return Val(ERR_VALUE);
            if (i >= (vert ? t.cols : t.rows)) return Val(ERR_REF);
            bool approx = true;
            if (a.size() > 3) { NUMARG(x, 3, 0) approx = x != 0; }
            const Val keys = vert ? slice(t, 0, 0, t.rows, 1) : slice(t, 0, 0, 1, t.cols);
            const int p = approx ? lastNotLarger(what, keys) : position(what, keys, 2);
            return p < 0 ? Val(ERR_NA) : Val(vert ? at(t, p, i) : at(t, i, p));
        }
        case Fn_LOOKUP: {
            const QVariant what = single(a.at(0));
            if (isErr(what)) return Val(what);
            Val keys = a.at(1), res = a.size() > 2 ? a.at(2) : a.at(1);
            if (a.size() < 3 && keys.rows > 1 && keys.cols > 1) {
                const bool vert = keys.rows >= keys.cols;
                res = vert ? slice(keys, 0, keys.cols - 1, keys.rows, 1) : slice(keys, keys.rows - 1, 0, 1, keys.cols);
                keys = vert ? slice(keys, 0, 0, keys.rows, 1) : slice(keys, 0, 0, 1, keys.cols);
            }
            const int p = lastNotLarger(what, keys);
            return p < 0 ? Val(ERR_NA) : Val(res.cols == 1 ? at(res, p, 0) : at(res, 0, p));
        }
        case Fn_MATCH: case Fn_XMATCH: case Fn_XLOOKUP: {
            const QVariant what = single(a.at(0));
            if (isErr(what)) return Val(what);
            const Val &in = a.at(1);
            if (in.rows > 1 && in.cols > 1) return Val(f == Fn_MATCH ? ERR_NA : ERR_VALUE);
            int p;
            if (f == Fn_MATCH) {
                double t = 1;
                if (a.size() > 2) { NUMARG(x, 2, 0) t = x; }
                p = t > 0 ? lastNotLarger(what, in) : t == 0 ? position(what, in, 2) : position(what, in, 1);
            } else {
                const int o = f == Fn_XMATCH ? 2 : 4;
                NUMARG(mode, o, 0) NUMARG(search, o + 1, 1)
                p = position(what, in, int(mode), search < 0);
            }
            if (f != Fn_XLOOKUP) return p < 0 ? Val(ERR_NA) : Val(double(p + 1));
            if (p < 0) return a.size() > 3 && node->kids.at(3)->kind != FormulaNode::Missing ? a.at(3) : Val(ERR_NA);
            const Val &res = a.at(2);
            return in.cols == 1 && in.rows > 1 ? (p < res.rows ? slice(res, p, 0, 1, res.cols) : Val(ERR_VALUE))
                                               : (p < res.cols ? slice(res, 0, p, res.rows, 1) : Val(ERR_VALUE));
        }
        case Fn_INDEX: {
            NUMARG(r, 1, 0) NUMARG(c, 2, 0)
            const Val &t = a.at(0);
            if (!t.ref && !t.array && isErr(t.v)) return t;
            if (a.size() == 2 && t.rows == 1 && t.cols > 1) { c = r; r = 1; }
            if (r < 0 || c < 0) return Val(ERR_VALUE);
            if (r > t.rows || c > t.cols) return Val(ERR_REF);
            const int ri = int(r), ci = int(c);
            return slice(t, ri ? ri - 1 : 0, ci ? ci - 1 : 0, ri ? 1 : t.rows, ci || t.cols == 1 ? 1 : t.cols);
        }
        case Fn_OFFSET: {
            if (!a.at(0).ref) return Val(ERR_VALUE);
            const QRect b = a.at(0).rect;
            NUMARG(r, 1, 0) NUMARG(c, 2, 0) NUMARG(h, 3, b.height()) NUMARG(w, 4, b.width())
            if (h < 1 || w < 1) return Val(ERR_REF);
            const QRect n(b.x() + int(c), b.y() + int(r), int(w), int(h));
            return n.x() < 0 || n.y() < 0 || n.right() >= MaxCol || n.bottom() >= MaxRow ? Val(ERR_REF) : rangeVal(a.at(0).sheet, n);
        }
        case Fn_INDIRECT: {
            const QString t = toText(single(a.at(0))).trimmed();
            Ref r;
            if (t.isEmpty() || readRef(t, 0, &r) != t.size()) return Val(ERR_REF);
            const int s = r.sheet.isEmpty() ? sheet : e->m_sheets->sheetIndex(r.sheet, sheet);
            return s < 0 ? Val(ERR_REF) : rangeVal(s, r.rect());
        }
        case Fn_ROW: case Fn_COLUMN: {
            const bool rows = f == Fn_ROW;
            if (a.isEmpty()) return Val(double((rows ? row : col) + 1));
            if (!a.at(0).ref) return Val(ERR_VALUE);
            const QRect r = a.at(0).rect;
            const int n = rows ? r.height() : r.width();
            if (n == 1) return Val(double((rows ? r.y() : r.x()) + 1));
            Val m = Val::matrix(rows ? n : 1, rows ? 1 : n);
            for (int i = 0; i < n; ++i) m.values[i] = double((rows ? r.y() : r.x()) + i + 1);
            return m;
        }
        case Fn_ROWS: case Fn_COLUMNS: {
            if (node->kids.at(0)->kind == FormulaNode::Reference) { const QRect r = node->kids.at(0)->ref.rect(); return Val(double(f == Fn_ROWS ? r.height() : r.width())); }
            return Val(double(f == Fn_ROWS ? a.at(0).rows : a.at(0).cols));
        }
        case Fn_ADDRESS: {
            NUMARG(r, 0, 0) NUMARG(c, 1, 0) NUMARG(abs, 2, 1)
            if (r < 1 || c < 1 || r > MaxRow || c > MaxCol) return Val(ERR_VALUE);
            Ref x;
            x.a.row = int(r) - 1;
            x.a.col = int(c) - 1;
            x.a.absRow = abs == 1 || abs == 2;
            x.a.absCol = abs == 1 || abs == 3;
            if (a.size() > 4) x.sheet = toText(single(a.at(4)));
            return Val(x.text());
        }
        case Fn_TRANSPOSE: {
            const Val &x = a.at(0);
            Val m = Val::matrix(x.cols, x.rows);
            for (int r = 0; r < x.rows; ++r) for (int c = 0; c < x.cols; ++c) m.values[c * x.rows + r] = at(x, r, c);
            return m;
        }
        case Fn_UNIQUE: case Fn_SORT: case Fn_FILTER: {
            const Val &x = a.at(0);
            QVector<int> keep;
            bool byColumn = false;
            if (f == Fn_UNIQUE) {
                QSet<QString> seen;
                for (int r = 0; r < x.rows; ++r) {
                    QString k;
                    for (int c = 0; c < x.cols; ++c) k += lookupKey(at(x, r, c)) + QChar(1);
                    if (!seen.contains(k)) { seen.insert(k); keep << r; }
                }
            } else if (f == Fn_SORT) {
                NUMARG(c, 1, 1) NUMARG(order, 2, 1)
                if (c < 1 || c > x.cols) return Val(ERR_VALUE);
                for (int r = 0; r < x.rows; ++r) keep << r;
                QVector<QVariant> key;
                for (int r = 0; r < x.rows; ++r) key << at(x, r, int(c) - 1);
                std::stable_sort(keep.begin(), keep.end(), [&key, order](int p, int q) {
                    if (isEmpty(key.at(p)) || isEmpty(key.at(q))) return !isEmpty(key.at(p)) && isEmpty(key.at(q));   // blanks last
                    const int k = compareValues(key.at(p), key.at(q));
                    return order < 0 ? k > 0 : k < 0;
                });
            } else {
                const Val &inc = a.at(1);
                byColumn = inc.rows == 1 && inc.cols == x.cols && x.rows != 1;
                if (!byColumn && (inc.cols != 1 || inc.rows != x.rows)) return Val(ERR_VALUE);
                for (int i = 0; i < (byColumn ? x.cols : x.rows); ++i) {
                    double d;
                    if (!toNum(byColumn ? at(inc, 0, i) : at(inc, i, 0), &d, &err)) return Val(err);
                    if (d != 0) keep << i;
                }
                if (keep.isEmpty()) return a.size() > 2 ? a.at(2) : Val(QStringLiteral("#CALC!"));
            }
            Val m = byColumn ? Val::matrix(x.rows, keep.size()) : Val::matrix(keep.size(), x.cols);
            for (int r = 0; r < m.rows; ++r) for (int c = 0; c < m.cols; ++c) m.values[r * m.cols + c] = byColumn ? at(x, r, keep.at(c)) : at(x, keep.at(r), c);
            return m;
        }
        case Fn_SEQUENCE: {
            NUMARG(r, 0, 1) NUMARG(c, 1, 1) NUMARG(st, 2, 1) NUMARG(step, 3, 1)
            if (r < 1 || c < 1 || r * c > 1000000) return Val(ERR_VALUE);
            Val m = Val::matrix(int(r), int(c));
            for (int i = 0; i < m.values.size(); ++i) m.values[i] = st + i * step;
            return m;
        }

        // ---- money
        case Fn_PMT: { NUMARG(rate, 0, 0) NUMARG(n, 1, 0) NUMARG(pv, 2, 0) NUMARG(fv, 3, 0) NUMARG(type, 4, 0) return Val(num(payment(rate, n, pv, fv, type))); }
        case Fn_PV: {
            NUMARG(rate, 0, 0) NUMARG(n, 1, 0) NUMARG(pmt, 2, 0) NUMARG(fv, 3, 0) NUMARG(type, 4, 0)
            if (rate == 0) return Val(-(fv + pmt * n));
            const double g = std::pow(1 + rate, n);
            return Val(num(-(fv + pmt * (1 + rate * (type != 0)) * (g - 1) / rate) / g));
        }
        case Fn_FV: { NUMARG(rate, 0, 0) NUMARG(n, 1, 0) NUMARG(pmt, 2, 0) NUMARG(pv, 3, 0) NUMARG(type, 4, 0) return Val(num(future(rate, n, pmt, pv, type))); }
        case Fn_NPER: {
            NUMARG(rate, 0, 0) NUMARG(pmt, 1, 0) NUMARG(pv, 2, 0) NUMARG(fv, 3, 0) NUMARG(type, 4, 0)
            if (rate == 0) return pmt == 0 ? Val(ERR_NUM) : Val(-(pv + fv) / pmt);
            const double z = pmt * (1 + rate * (type != 0)) / rate;
            return Val(num(std::log((z - fv) / (pv + z)) / std::log(1 + rate)));
        }
        case Fn_IPMT: case Fn_PPMT: {
            NUMARG(rate, 0, 0) NUMARG(per, 1, 0) NUMARG(n, 2, 0) NUMARG(pv, 3, 0) NUMARG(fv, 4, 0) NUMARG(type, 5, 0)
            if (per < 1 || per > n) return Val(ERR_NUM);
            const double pmt = payment(rate, n, pv, fv, type);
            double ip = type != 0 && per == 1 ? 0 : future(rate, per - 1, pmt, pv, type) * rate;
            if (type != 0) ip /= 1 + rate;
            return Val(num(f == Fn_IPMT ? ip : pmt - ip));
        }
        case Fn_RATE: {
            NUMARG(n, 0, 0) NUMARG(pmt, 1, 0) NUMARG(pv, 2, 0) NUMARG(fv, 3, 0) NUMARG(type, 4, 0) NUMARG(guess, 5, 0.1)
            return Val(root([=](double r) { return future(r, n, pmt, pv, type) - fv; }, guess));
        }
        case Fn_NPV: {
            NUMARG(rate, 0, 0)
            if (!numbers(a, 1, &v, &err)) return Val(err);
            double s = 0;
            for (int i = 0; i < v.size(); ++i) s += v.at(i) / std::pow(1 + rate, i + 1);
            return Val(num(s));
        }
        case Fn_IRR: {
            NUMARG(guess, 1, 0.1)
            if (!numbers(a.mid(0, 1), 0, &v, &err)) return Val(err);
            return Val(root([&v](double r) { double s = 0; for (int i = 0; i < v.size(); ++i) s += v.at(i) / std::pow(1 + r, i); return s; }, guess));
        }
        case Fn_SLN: { NUMARG(c, 0, 0) NUMARG(s, 1, 0) NUMARG(l, 2, 0) return l == 0 ? Val(ERR_DIV) : Val(num((c - s) / l)); }
        case Fn_SYD: { NUMARG(c, 0, 0) NUMARG(s, 1, 0) NUMARG(l, 2, 0) NUMARG(p, 3, 0) return l <= 0 || p < 1 || p > l ? Val(ERR_NUM) : Val(num((c - s) * (l - p + 1) * 2 / (l * (l + 1)))); }
        case Fn_DDB: {
            NUMARG(c, 0, 0) NUMARG(s, 1, 0) NUMARG(l, 2, 0) NUMARG(p, 3, 0) NUMARG(k, 4, 2)
            if (l <= 0 || p < 1 || p > l || l > 10000) return Val(ERR_NUM);
            double book = c, dep = 0;
            for (int i = 0; i < int(p); ++i) { dep = qMax(0.0, qMin(book * k / l, book - s)); book -= dep; }
            return Val(num(dep));
        }
        case Fn_DB: {
            NUMARG(c, 0, 0) NUMARG(s, 1, 0) NUMARG(l, 2, 0) NUMARG(p, 3, 0) NUMARG(m, 4, 12)
            if (c <= 0 || l <= 0 || p < 1 || p > l + 1 || l > 10000) return Val(ERR_NUM);
            const double rate = roundTo(1 - std::pow(s / c, 1 / l), 3);
            double total = 0, dep = 0;
            for (int i = 1; i <= int(p); ++i) { dep = i == 1 ? c * rate * m / 12 : i > l ? (c - total) * rate * (12 - m) / 12 : (c - total) * rate; total += dep; }
            return Val(num(dep));
        }
        case Fn_EFFECT: { NUMARG(r, 0, 0) NUMARG(n, 1, 0) return r <= 0 || n < 1 ? Val(ERR_NUM) : Val(num(std::pow(1 + r / std::floor(n), std::floor(n)) - 1)); }
        case Fn_NOMINAL: { NUMARG(r, 0, 0) NUMARG(n, 1, 0) return r <= 0 || n < 1 ? Val(ERR_NUM) : Val(num((std::pow(1 + r, 1 / std::floor(n)) - 1) * std::floor(n))); }
        default: return Val(ERR_VALUE);
        }
        #undef NUMARG
    }

    static double randomNumber()
    {
        static bool seeded = false;
        if (!seeded) { seeded = true; std::srand(uint(QDateTime::currentMSecsSinceEpoch())); }
        return ((std::rand() & 0x7fff) * 32768.0 + (std::rand() & 0x7fff)) / (32768.0 * 32768.0);
    }
    static double payment(double rate, double n, double pv, double fv, double type)
    {
        if (n == 0) return NAN;
        if (rate == 0) return -(pv + fv) / n;
        const double g = std::pow(1 + rate, n);
        return -(pv * g + fv) * rate / ((g - 1) * (1 + rate * (type != 0)));
    }
    static double future(double rate, double n, double pmt, double pv, double type)
    {
        if (rate == 0) return -(pv + pmt * n);
        const double g = std::pow(1 + rate, n);
        return -(pv * g + pmt * (1 + rate * (type != 0)) * (g - 1) / rate);
    }
    // Zero of a smooth function: secant steps from the guess, then bisection over a wide range
    static QVariant root(const std::function<double(double)> &fn, double guess)
    {
        double x0 = guess, x1 = guess + 0.01, y0 = fn(x0), y1 = fn(x1);
        for (int i = 0; i < 100 && std::isfinite(y1); ++i) {
            if (std::fabs(x1 - x0) < 1e-13 && std::fabs(y1) < 1e-6) return num(x1);
            if (y1 == 0) return num(x1);
            if (y1 == y0) break;
            const double x2 = x1 - y1 * (x1 - x0) / (y1 - y0);
            if (x2 <= -1 || !std::isfinite(x2)) break;
            x0 = x1; y0 = y1;
            x1 = x2; y1 = fn(x1);
        }
        if (std::isfinite(y1) && std::fabs(y1) < 1e-6 && x1 > -1) return num(x1);
        double lo = -0.99, flo = fn(lo);
        for (double hi = -0.95; hi < 10; hi += 0.05) {
            const double fhi = fn(hi);
            if (std::isfinite(flo) && std::isfinite(fhi) && (flo < 0) != (fhi < 0)) {
                double a = lo, b = hi;
                for (int i = 0; i < 200; ++i) { const double m = (a + b) / 2, fm = fn(m); if ((fm < 0) == (flo < 0)) a = m; else b = m; }
                return num((a + b) / 2);
            }
            lo = hi;
            flo = fhi;
        }
        return ERR_NUM;
    }
};

// ---------------------------------------------------------------- the engine

FormulaEngine::Cell *FormulaEngine::find(int sheet, int row, int col) const
{
    const QMap<int, SheetCells>::const_iterator s = m_cells.constFind(sheet);
    if (s == m_cells.constEnd()) return 0;
    const SheetCells::const_iterator c = s.value().constFind(col);
    if (c == s.value().constEnd()) return 0;
    const QMap<int, CellPtr>::const_iterator r = c.value().constFind(row);
    return r == c.value().constEnd() ? 0 : r.value().data();
}

void FormulaEngine::setFormula(int sheet, int row, int col, const QString &formula, const QVariant &cached)
{
    CellPtr c(new Cell);
    c->text = formula.trimmed();
    if (c->text.startsWith('=')) c->text = c->text.mid(1);
    Parser p(c->text);
    c->root = p.parse();
    if (c->root) collectRefs(c->root.data(), &c->refs);
    c->value = cached;
    if (!c->root && isEmpty(cached)) c->value = ERR_NAME;
    m_cells[sheet][col][row] = c;
}

void FormulaEngine::removeFormula(int sheet, int row, int col)
{
    if (!find(sheet, row, col)) return;
    m_cells[sheet][col].remove(row);
    if (m_cells[sheet][col].isEmpty()) m_cells[sheet].remove(col);
}

void FormulaEngine::removeSheet(int sheet)
{
    QMap<int, SheetCells> next;
    for (QMap<int, SheetCells>::const_iterator it = m_cells.constBegin(); it != m_cells.constEnd(); ++it)
        if (it.key() != sheet) next.insert(it.key() > sheet ? it.key() - 1 : it.key(), it.value());
    m_cells = next;
}

QString FormulaEngine::formula(int sheet, int row, int col) const { const Cell *c = find(sheet, row, col); return c ? c->text : QString(); }

QHash<CellPos, QString> FormulaEngine::formulas(int sheet) const
{
    QHash<CellPos, QString> out;
    const SheetCells s = m_cells.value(sheet);
    for (SheetCells::const_iterator c = s.constBegin(); c != s.constEnd(); ++c)
        for (QMap<int, CellPtr>::const_iterator r = c.value().constBegin(); r != c.value().constEnd(); ++r) out.insert(CellPos(r.key(), c.key()), r.value()->text);
    return out;
}

void FormulaEngine::moveCells(int sheet, const QString &sheetName, bool rows, int at, int count)
{
    const QMap<int, SheetCells> old = m_cells;
    m_cells.clear();
    for (QMap<int, SheetCells>::const_iterator s = old.constBegin(); s != old.constEnd(); ++s)
        for (SheetCells::const_iterator c = s.value().constBegin(); c != s.value().constEnd(); ++c)
            for (QMap<int, CellPtr>::const_iterator r = c.value().constBegin(); r != c.value().constEnd(); ++r) {
                int row = r.key(), col = c.key();
                int &pos = rows ? row : col;
                if (s.key() == sheet && pos >= at) {
                    if (count < 0 && pos < at - count) continue;
                    pos += count;
                }
                const QString t = adjusted(r.value()->text, s.key() == sheet, m_sheets->sheetIndex(sheetName, s.key()) == sheet ? sheetName : QString(), rows, at, count);
                if (t == r.value()->text) m_cells[s.key()][col][row] = r.value();
                else setFormula(s.key(), row, col, t, r.value()->value);
            }
}

QVariant FormulaEngine::value(int sheet, int row, int col)
{
    Cell *c = find(sheet, row, col);
    if (!c) return m_sheets->constant(sheet, row, col);
    if (c->state == 0) compute(c, sheet, row, col);     // reached through OFFSET or INDIRECT
    else if (c->state == 1) return ERR_CYCLE;
    return c->value;
}

void FormulaEngine::compute(Cell *c, int sheet, int row, int col)
{
    if (!c->root) { c->state = 2; return; }             // not understood: keeps the value from the file
    if (m_depth > 60) { c->state = 2; c->value = ERR_NUM; return; }
    ++m_depth;
    c->state = 1;
    FormulaCall call = { this, sheet, row, col };
    const QVariant v = call.single(call.eval(c->root.data()));
    c->value = isEmpty(v) ? QVariant(0.0) : v;           // =A1 of an empty cell is 0
    c->state = 2;
    --m_depth;
}

QList<FormulaEngine::Change> FormulaEngine::recalculate()
{
    m_lookup.clear();
    m_depth = 0;
    struct Item { Cell *cell; int sheet, row, col; };
    QVector<Item> all;
    QVector<QVariant> before;
    for (QMap<int, SheetCells>::iterator s = m_cells.begin(); s != m_cells.end(); ++s)
        for (SheetCells::iterator c = s.value().begin(); c != s.value().end(); ++c)
            for (QMap<int, CellPtr>::iterator r = c.value().begin(); r != c.value().end(); ++r) {
                const Item i = { r.value().data(), s.key(), r.key(), c.key() };
                i.cell->state = 0;
                all << i;
                before << i.cell->value;
            }
    // Depth first without recursion: long chains (running balances) must not fill the stack.
    QVector<Item> stack;
    foreach (const Item &start, all) {
        if (start.cell->state == 2) continue;
        stack << start;
        while (!stack.isEmpty()) {
            const Item top = stack.last();
            if (top.cell->state == 2) { stack.removeLast(); continue; }
            if (top.cell->state == 1) { stack.removeLast(); top.cell->state = 0; compute(top.cell, top.sheet, top.row, top.col); continue; }
            top.cell->state = 1;
            bool cycle = false;
            for (int k = 0; k < top.cell->refs.size() && !cycle; ++k) {
                const QPair<QString, QRect> &ref = top.cell->refs.at(k);
                const int sh = ref.first.isEmpty() ? top.sheet : m_sheets->sheetIndex(ref.first, top.sheet);
                const QMap<int, SheetCells>::const_iterator s = m_cells.constFind(sh);
                if (s == m_cells.constEnd()) continue;
                for (SheetCells::const_iterator c = s.value().lowerBound(ref.second.left()); c != s.value().constEnd() && c.key() <= ref.second.right() && !cycle; ++c)
                    for (QMap<int, CellPtr>::const_iterator r = c.value().lowerBound(ref.second.top()); r != c.value().constEnd() && r.key() <= ref.second.bottom(); ++r) {
                        if (r.value()->state == 2) continue;
                        if (r.value()->state == 1) { cycle = true; break; }
                        const Item i = { r.value().data(), sh, r.key(), c.key() };
                        stack << i;
                    }
            }
            if (cycle) { top.cell->value = ERR_CYCLE; top.cell->state = 2; }
        }
    }
    m_lookup.clear();
    QList<Change> out;
    for (int i = 0; i < all.size(); ++i) {
        const QVariant &v = all.at(i).cell->value;
        if (v.type() == before.at(i).type() && v == before.at(i)) continue;
        const Change c = { all.at(i).sheet, all.at(i).row, all.at(i).col, v };
        out << c;
    }
    return out;
}

QVariant FormulaEngine::evaluate(const QString &formula, int sheet, int row, int col)
{
    Parser p(formula.trimmed().startsWith('=') ? formula.trimmed().mid(1) : formula);
    const FormulaNodePtr n = p.parse();
    if (!n) return ERR_NAME;
    m_lookup.clear();
    FormulaCall call = { this, sheet, row, col };
    const QVariant v = call.single(call.eval(n.data()));
    m_lookup.clear();
    return isEmpty(v) ? QVariant(0.0) : v;
}

// ---------------------------------------------------------------- helpers

QString FormulaEngine::check(const QString &formula)
{
    Parser p(formula.trimmed().startsWith('=') ? formula.trimmed().mid(1) : formula);
    return p.parse() ? QString() : p.error;
}

bool FormulaEngine::isError(const QVariant &v) { return isErr(v); }

QStringList FormulaEngine::functions()
{
    QStringList n;
    for (int i = 0; i < Fn_Unknown; ++i) n << fnName(i);
    n.sort();
    return n;
}

QString FormulaEngine::signature(const QString &function)
{
    const Fn f = findFunction(function);
    return f == Fn_Unknown ? QString() : QStringLiteral("%1(%2)").arg(fnName(f), QLatin1String(kFunctions[f].args));
}

// Rewrites the references of a formula; the callback returns false when a reference no longer exists
static QString rewrite(const QString &s, const std::function<bool(Ref &)> &fn)
{
    QString out;
    int last = 0;
    foreach (const Token &t, tokenize(s)) {
        if (t.t != TRef) continue;
        Ref r = t.ref;
        const bool ok = fn(r);
        const QString now = ok ? r.text() : ERR_REF;
        out += s.midRef(last, t.pos - last);
        out += ok && now == t.ref.text() ? s.mid(t.pos, t.len) : now;    // untouched ones keep their spelling
        last = t.pos + t.len;
    }
    return out + s.mid(last);
}

QString FormulaEngine::shifted(const QString &formula, int rows, int cols)
{
    return rewrite(formula, [rows, cols](Ref &r) {
        RefPart *p[] = { &r.a, &r.b };
        for (int i = 0; i < (r.range ? 2 : 1); ++i) {
            if (p[i]->row >= 0 && !p[i]->absRow) { p[i]->row += rows; if (p[i]->row < 0 || p[i]->row >= MaxRow) return false; }
            if (p[i]->col >= 0 && !p[i]->absCol) { p[i]->col += cols; if (p[i]->col < 0 || p[i]->col >= MaxCol) return false; }
        }
        return true;
    });
}

QString FormulaEngine::adjusted(const QString &formula, bool sameSheet, const QString &sheetName, bool rows, int at, int count)
{
    return rewrite(formula, [=](Ref &r) {
        if (r.sheet.isEmpty() ? !sameSheet : r.sheet.compare(sheetName, Qt::CaseInsensitive) != 0) return true;
        int &a = rows ? r.a.row : r.a.col;
        if (a < 0) return true;                          // A:A and rows, 1:1 and columns
        if (!r.range) {
            if (a < at) return true;
            if (count < 0 && a < at - count) return false;
            a += count;
            return true;
        }
        int &b = rows ? r.b.row : r.b.col;
        int lo = qMin(a, b), hi = qMax(a, b);
        if (count > 0) { if (lo >= at) lo += count; if (hi >= at) hi += count; }
        else {
            const int end = at - count;                  // first one that stays
            if (lo >= at && hi < end) return false;
            lo = lo < at ? lo : lo < end ? at : lo + count;
            hi = hi < at ? hi : hi < end ? at - 1 : hi + count;
        }
        a = lo;
        b = hi;
        return true;
    });
}

void FormulaEngine::renameSheet(int sheet, const QString &before, const QString &now)
{
    foreach (int s, m_cells.keys()) {
        if (m_sheets->sheetIndex(before, s) != sheet) continue;
        const QHash<CellPos, QString> all = formulas(s);
        for (QHash<CellPos, QString>::const_iterator it = all.constBegin(); it != all.constEnd(); ++it) {
            const QString t = rewrite(it.value(), [&](Ref &r) { if (r.sheet.compare(before, Qt::CaseInsensitive) == 0) r.sheet = now; return true; });
            if (t != it.value()) setFormula(s, it.key().first, it.key().second, t, find(s, it.key().first, it.key().second)->value);
        }
    }
}

QList<QRect> FormulaEngine::references(const QString &formula)
{
    QList<QRect> out;
    foreach (const Token &t, tokenize(formula)) if (t.t == TRef && t.ref.sheet.isEmpty()) out << t.ref.rect();
    return out;
}

QString FormulaEngine::toFile(const QString &s)
{
    static const QSet<QString> newer = QSet<QString>() << "IFS" << "SWITCH" << "CONCAT" << "TEXTJOIN" << "MAXIFS" << "MINIFS" << "XLOOKUP" << "XMATCH" << "UNIQUE"
        << "SEQUENCE" << "TEXTBEFORE" << "TEXTAFTER" << "DAYS" << "ISOWEEKNUM" << "IFNA" << "XOR" << "NUMBERVALUE" << "UNICHAR" << "UNICODE" << "BASE" << "DECIMAL"
        << "ISFORMULA" << "STDEV.S" << "STDEV.P" << "VAR.S" << "VAR.P" << "MODE.SNGL" << "RANK.EQ" << "PERCENTILE.INC" << "QUARTILE.INC" << "PERCENTRANK.INC"
        << "CEILING.MATH" << "FLOOR.MATH" << "FORECAST.LINEAR";
    QString out;
    int last = 0;
    foreach (const Token &t, tokenize(s)) {
        QString now;
        if (t.t == TSep) now = QStringLiteral(",");
        else if (t.t == TFunc) {
            const QString n = t.text.toUpper();
            now = (n == QLatin1String("SORT") || n == QLatin1String("FILTER") ? QStringLiteral("_xlfn._xlws.") : newer.contains(n) ? QStringLiteral("_xlfn.") : QString()) + n;
        } else continue;
        out += s.midRef(last, t.pos - last);
        out += now;
        last = t.pos + t.len;
    }
    return out + s.mid(last);
}

QString FormulaEngine::fromFile(const QString &formula)
{
    QString s = formula;
    return s.remove(QLatin1String("_xlfn."), Qt::CaseInsensitive).remove(QLatin1String("_xlws."), Qt::CaseInsensitive);
}

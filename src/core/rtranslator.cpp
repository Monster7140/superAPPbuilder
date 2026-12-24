#include "transpiler.h"

#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QSharedPointer>
#include <QVector>

// R -> ES5 JavaScript. The code runs in the script engine of the app together with the functions
// of rlang.js, so exported apps need no R installation.
//
//   1. Lexer + Parser build a tree with R's own operator precedences.
//   2. Analyzer finds the variables of every function (assigning makes a variable local, "<<-"
//      changes the outer one) and what is known about their values (a number, a text, a vector...).
//   3. Generator writes JavaScript. Statements stay on the line of the R source, so error messages
//      point at the user's line. Values that are known to be single numbers or texts use plain
//      JavaScript operators; everything else goes through __R.add(), __R.eq()... which work on
//      whole vectors.
//
// The converter to the other languages (convert.js) reads the same output, and turns the __R
// helpers back into plain operators.
namespace Transpiler {

namespace {

// ---------------------------------------------------------------- the functions of rlang.js
// name(arguments):result   N number, S text, B TRUE/FALSE, V vector, O list or table.
// A lower-case result (n, s, b) holds when the arguments are single values.
// tests/test_main.cpp compares this list with rlang.js.
const char *const kBuiltins[] = {
    "Filter(f,x)", "IQR(x,na.rm)", "Map(f,...):O", "NCOL(x):N", "NROW(x):N", "Reduce(f,x,init,accumulate)", "Sys.Date()", "Sys.time()",
    "abs(x):n", "acos(x):n", "aggregate(x,data,FUN,by,...):O", "all(...,na.rm)", "any(...,na.rm)", "append(x,values,after):V",
    "as.Date(x,format,tryFormats,origin)", "as.POSIXct(x,tz,format)", "as.character(x):s", "as.data.frame(x):O", "as.double(x)", "as.factor(x)",
    "as.integer(x)", "as.list(x):O", "as.logical(x)", "as.numeric(x)", "as.vector(x)", "asin(x):n", "atan(x):n", "basename(path):s",
    "c(...):V", "cat(...,sep,fill)", "cbind(...):O", "ceiling(x):n", "character(length):V", "chartr(old,new,x):s", "choose(n,k):N", "class(x):S",
    "colMeans(x,na.rm):V", "colSums(x,na.rm):V", "colnames(x):V", "complete.cases(x):V", "conditionMessage(c):S", "cor(x,y)", "cos(x):n",
    "cummax(x)", "cummin(x)", "cumprod(x)", "cumsum(x)", "cut(x,breaks,labels,right,include.lowest)", "dQuote(x,q):s",
    "data.frame(...,stringsAsFactors,check.names):O", "date():S", "diff(x,lag):V", "difftime(time1,time2,units)", "dim(x):V", "dirname(path):s",
    "do.call(what,args)", "duplicated(x):V", "endsWith(x,suffix):b", "exp(x):n", "factor(x,levels,labels)", "factorial(x):n", "file.path(...):s",
    "fivenum(x):V", "floor(x):n", "format(x,format,digits,nsmall,big.mark,width,justify,trim):s", "format.Date(x,format)",
    "formatC(x,width,digits,format,flag,mode,big.mark):s", "gregexpr(pattern,text,ignore.case,fixed,perl)", "grep(pattern,x,ignore.case,value,fixed,perl):V",
    "grepl(pattern,x,ignore.case,fixed,perl):b", "gsub(pattern,replacement,x,ignore.case,fixed,perl):s", "head(x,n)", "identical(x,y):B", "identity(x)",
    "ifelse(test,yes,no)", "inherits(x,what):B", "integer(length):V", "intersect(x,y):V", "invisible(x)", "is.character(x):B", "is.data.frame(x):B",
    "is.element(el,table):b", "is.finite(x):b", "is.function(x):B", "is.infinite(x):b", "is.list(x):B", "is.logical(x):B", "is.na(x):b", "is.nan(x):b",
    "is.null(x):B", "is.numeric(x):B", "is.vector(x):B", "isFALSE(x):B", "isTRUE(x):B", "lapply(X,FUN,...):O", "length(x):N", "levels(x):V", "list(...):O",
    "log(x,base):n", "log10(x):n", "log1p(x):n", "log2(x):n", "logical(length):V", "mapply(FUN,...):V", "match(x,table)", "match.arg(arg,choices)",
    "max(...,na.rm):n", "mean(x,na.rm)", "median(x,na.rm)", "merge(x,y,by,all.x,all):O", "message(...)", "min(...,na.rm):n", "modifyList(x,val):O",
    "months(x,abbreviate)", "na.omit(object)", "names(x):V", "nchar(x,type):n", "ncol(x):N", "nlevels(x):N", "nrow(x):N", "numeric(length):V",
    "order(...,decreasing):V", "paste(...,sep,collapse):s", "paste0(...,collapse):s", "pmax(...,na.rm)", "pmin(...,na.rm)", "prettyNum(x,big.mark):s",
    "print(x,digits)", "prod(...,na.rm):n", "prop.table(x):V", "proportions(x):V", "quantile(x,probs,na.rm,names)", "range(...,na.rm):V", "rbind(...):O",
    "regexpr(pattern,text,ignore.case,fixed,perl)", "regmatches(x,m)", "rep(x,times,each,length.out):V", "rep_len(x,length.out):V", "rev(x):V",
    "rnorm(n,mean,sd)", "round(x,digits):n", "rowMeans(x,na.rm):V", "rowSums(x,na.rm):V", "rownames(x):V", "runif(n,min,max)", "sQuote(x,q):s",
    "sample(x,size,replace,prob)", "sapply(X,FUN,...,USE.NAMES,simplify):V", "sd(x,na.rm)", "seq(from,to,by,length.out,along.with):V",
    "seq_along(along.with):V", "seq_len(length.out):V", "set.seed(seed)", "setNames(object,nm)", "setdiff(x,y):V", "shQuote(string):s", "sign(x):n",
    "signif(x,digits):n", "sin(x):n", "sort(x,decreasing):V", "split(x,f):O", "sprintf(fmt,...):s", "sqrt(x):n", "startsWith(x,prefix):b", "stop(...,call.)",
    "stopifnot(...)", "strftime(x,format)", "strptime(x,format)", "strsplit(x,split,fixed,perl):O", "strtoi(x,base)",
    "sub(pattern,replacement,x,ignore.case,fixed,perl):s", "substr(x,start,stop):s", "substring(text,first,last):s", "strrep(x,times):s", "sum(...,na.rm):n",
    "summary(object)", "suppressMessages(expr)", "suppressWarnings(expr)", "table(x):V", "tail(x,n)", "tan(x):n", "tapply(X,INDEX,FUN,...):V",
    "toString(x,collapse):S", "tolower(x):s", "toupper(x):s", "trimws(x,which):s", "trunc(x):n", "union(x,y):V", "unique(x):V", "unlist(x,use.names):V",
    "unname(obj)", "utf8ToInt(x)", "intToUtf8(x):S", "rank(x):V", "findInterval(x,vec)", "bitwAnd(a,b):n", "bitwOr(a,b):n", "bitwXor(a,b):n", "vapply(X,FUN,FUN.VALUE,...,USE.NAMES):V", "var(x,na.rm)", "vector(mode,length):V", "warning(...,call.)", "weekdays(x,abbreviate)",
    "which(x):V", "which.max(x)", "which.min(x)", "writeLines(text,sep)", "xor(x,y):b"
};

// functions of R that have no counterpart here: say what to use instead
const char *const kNotAvailable[][2] = {
    { "plot", "use a Chart widget or report$chart(rows, \"bar\", \"Title\")" }, { "ggplot", "use a Chart widget or report$chart(rows, \"bar\", \"Title\")" },
    { "barplot", "use a Chart widget or report$chart(rows, \"bar\", \"Title\")" }, { "hist", "use a Chart widget or report$chart(rows, \"bar\", \"Title\")" },
    { "pie", "use a Chart widget or report$chart(rows, \"pie\", \"Title\")" }, { "boxplot", "use a Chart widget or report$chart()" },
    { "lm", "use cor(), analysis$correlation() or the Analysis page" }, { "glm", "use cor(), analysis$correlation() or the Analysis page" },
    { "t.test", "use mean(), sd() and the Analysis page" }, { "predict", "statistical models are not part of the app" },
    { "read.csv", "use excel$readObjects(path) or excel$importFile(path)" }, { "read.table", "use excel$readObjects(path) or excel$importFile(path)" },
    { "read_excel", "use excel$readObjects(path)" }, { "read_csv", "use excel$readObjects(path)" }, { "write.csv", "use excel$write(path, rows)" },
    { "write.table", "use excel$write(path, rows)" }, { "readRDS", "use the database: db$query()" }, { "saveRDS", "use the database: db$insert()" },
    { "readline", "use app$input(\"Question\")" }, { "readLines", "use excel$read(path) for files" }, { "matrix", "use a data.frame()" },
    { "array", "use a data.frame() or a list()" }, { "apply", "use sapply(seq_len(nrow(rows)), function(i) ...) or rowSums()" }, { "outer", "use two loops" },
    { "setClass", "use list() and functions" }, { "setRefClass", "use list() and functions" }, { "R6Class", "use list() and functions" }, { "new", "use list() and functions" },
    { "UseMethod", "use if or switch" }, { "eval", "write the code directly" }, { "parse", "write the code directly" }, { "quote", "write the code directly" },
    { "substitute", "write the code directly" }, { "deparse", "write the code directly" }, { "assign", "use <- or <<-" }, { "source", "put the code in another module of the project" },
    { "install.packages", "R packages cannot be used in the app" }, { "shinyApp", "design the window on the Design page" }, { "on.exit", "use tryCatch(..., finally = ...)" },
    { "dbConnect", "the database is ready: use db$query(sql, params)" }, { "dbGetQuery", "use db$query(sql, params)" }, { "dbExecute", "use db$exec(sql, params)" },
    { "within", "use transform()" }, { "structure", "use list()" }, { "attr", "use list()" }, { "environment", "use a list or new.env()" }
};

struct Builtin {
    QStringList formals;
    int dots;
    char kind;     // see kBuiltins; 0 = nothing known
};

const QHash<QString, Builtin> &builtins()
{
    static QHash<QString, Builtin> map;
    if (map.isEmpty()) {
        for (size_t i = 0; i < sizeof(kBuiltins) / sizeof(kBuiltins[0]); ++i) {
            const QString s = QLatin1String(kBuiltins[i]);
            const int open = s.indexOf('('), close = s.indexOf(')');
            Builtin b;
            const QString args = s.mid(open + 1, close - open - 1);
            if (!args.isEmpty()) b.formals = args.split(',');
            b.dots = b.formals.indexOf(QStringLiteral("..."));
            b.kind = close + 2 < s.size() ? s.at(close + 2).toLatin1() : 0;
            map.insert(s.left(open), b);
        }
    }
    return map;
}

QString notAvailable(const QString &name)
{
    for (size_t i = 0; i < sizeof(kNotAvailable) / sizeof(kNotAvailable[0]); ++i)
        if (name == QLatin1String(kNotAvailable[i][0])) return QString::fromLatin1(kNotAvailable[i][1]);
    return QString();
}

const QSet<QString> &apiObjects()
{
    static const QSet<QString> set = QSet<QString>() << "app" << "db" << "excel" << "analysis" << "report" << "auth" << "qr";
    return set;
}

// objects of the runtime that R code can use as well: Worksheets("Sales")$Cells(2, 1)$Value
const QSet<QString> &runtimeObjects()
{
    static const QSet<QString> set = QSet<QString>() << "ActiveSheet" << "ThisWorkbook" << "ActiveWorkbook" << "Application" << "WorksheetFunction" << "Math" << "JSON" << "RLang";
    return set;
}

bool isRuntimeObjectCall(const QString &name)
{
    return name == QLatin1String("Worksheets") || name == QLatin1String("Sheets") || name == QLatin1String("Range") || name == QLatin1String("Cells");
}

// API calls that are made for what they do, not for their result
const QSet<QString> &actionMethods()
{
    static const QSet<QString> set = QSet<QString>()
        << "print" << "log" << "message" << "showForm" << "openWindow" << "closeForm" << "close" << "keepOpen" << "goBack" << "goForward" << "setStatus" << "setTitle" << "refresh" << "quit" << "processEvents" << "logout" << "setProperty"
        << "runMacro" << "exec" << "insert" << "update" << "remove" << "begin" << "commit" << "rollback" << "setCurrent" << "createTable" << "dropTable"
        << "exportTable" << "exportTables" << "exportQuery" << "exportSource" << "write" << "writeSheets" << "importFile" << "importSheet" << "clear"
        << "title" << "heading" << "text" << "html" << "kpi" << "table" << "chart" << "analysis" << "overview" << "show" << "showIn" << "saveHtml" << "savePdf"
        << "set" << "setText" << "setValue" << "setChecked" << "setEnabled" << "setVisible" << "hide" << "setItems" << "addItem" << "setCurrentIndex"
        << "setHtml" << "append" << "setQuery" << "setTable" << "setFilter" << "next" << "previous" << "sortBy" << "filterColumn" << "clearFilters"
        << "setColumn" << "highlight" << "setUpSignIn" << "removeWidget" << "buildSheet" << "rebuildSheet" << "rebuildSheets" << "removeSheet"
        << "ClearContents" << "Clear" << "Select" << "Activate" << "start" << "stop";
    return set;
}

// ---------------------------------------------------------------- errors, tokens, tree
struct RError {
    int line;
    QString text;
    RError(int l, const QString &t) : line(l), text(t) {}
};

enum Tok { tEnd, tNewline, tNum, tStr, tId, tOp };

struct Token {
    Tok t;
    QString v;
    int line;
    bool quoted;     // an identifier written with backticks is never a keyword
};

enum NodeType {
    nNum, nStr, nBool, nNull, nNA, nInf, nNaN, nId, nUnary, nInfix, nAssign, nSuperAssign, nCall, nIndex1, nIndex2, nDollar,
    nFunc, nBlock, nIf, nFor, nWhile, nRepeat, nBreak, nNext, nFormula, nParen
};

struct Node {
    NodeType t;
    QString s;               // name, operator, text or number
    QList<Node *> k;         // children
    QStringList names;       // argument names of a call; parameters of a function
    int line, endLine;
    int pos;                 // order in the source
    Node(NodeType type, int l) : t(type), line(l), endLine(l), pos(0) {}
};

struct Comment {
    int line;
    QString text;
};

bool idStart(QChar c) { return c.isLetter() || c == '.'; }
bool idPart(QChar c) { return c.isLetterOrNumber() || c == '.' || c == '_'; }

class Lexer {
public:
    Lexer(const QString &src) : m_src(src), m_pos(0), m_line(1) {}
    QVector<Token> tokens;
    QList<Comment> comments;

    void run()
    {
        QVector<QString> open;       // brackets: a new line ends a statement only at the top or inside { }
        const int n = m_src.size();
        while (m_pos < n) {
            const QChar c = m_src.at(m_pos);
            if (c == '\n') {
                if (open.isEmpty() || open.last() == QLatin1String("{")) add(tNewline, QStringLiteral("\n"));
                ++m_line; ++m_pos;
            } else if (c.isSpace()) ++m_pos;
            else if (c == '#') {
                int e = m_src.indexOf('\n', m_pos);
                if (e < 0) e = n;
                Comment cm;
                cm.line = m_line;
                cm.text = m_src.mid(m_pos + 1, e - m_pos - 1);
                comments << cm;
                m_pos = e;
            } else if ((c == 'r' || c == 'R') && m_pos + 2 < n && (at(1) == '"' || at(1) == '\'') && rawString()) {
            } else if (c == '"' || c == '\'') string(c);
            else if (c == '`') {
                const int e = m_src.indexOf('`', m_pos + 1);
                if (e < 0) throw RError(m_line, QStringLiteral("the closing ` is missing"));
                add(tId, m_src.mid(m_pos + 1, e - m_pos - 1), true);
                m_pos = e + 1;
            } else if (c.isDigit() || (c == '.' && at(1).isDigit())) number();
            else if (idStart(c)) {
                int e = m_pos;
                while (e < n && idPart(m_src.at(e))) ++e;
                add(tId, m_src.mid(m_pos, e - m_pos));
                m_pos = e;
            } else {
                const QString op = oper();
                if (op == QLatin1String("(") || op == QLatin1String("[") || op == QLatin1String("{") || op == QLatin1String("[[")) open << op;
                else if (op == QLatin1String("]]")) { if (!open.isEmpty()) open.removeLast(); }
                else if (op == QLatin1String(")") || op == QLatin1String("]") || op == QLatin1String("}")) {
                    if (op == QLatin1String("]") && !open.isEmpty() && open.last() == QLatin1String("[[")) {
                        if (at(1) == ']') { add(tOp, QStringLiteral("]]")); m_pos += 2; open.removeLast(); continue; }
                        throw RError(m_line, QStringLiteral("]] expected"));
                    }
                    if (!open.isEmpty()) open.removeLast();
                }
                add(tOp, op);
                m_pos += op.size();
            }
        }
        add(tNewline, QStringLiteral("\n"));
        add(tEnd, QString());
    }

private:
    QChar at(int o) const { return m_pos + o < m_src.size() ? m_src.at(m_pos + o) : QChar(); }
    void add(Tok t, const QString &v, bool quoted = false)
    {
        Token k;
        k.t = t; k.v = v; k.line = m_line; k.quoted = quoted;
        tokens << k;
    }
    QString oper()
    {
        const QChar c = m_src.at(m_pos);
        if (c == '%') {
            const int e = m_src.indexOf('%', m_pos + 1), nl = m_src.indexOf('\n', m_pos);
            if (e < 0 || (nl >= 0 && nl < e)) throw RError(m_line, QStringLiteral("unexpected %"));
            return m_src.mid(m_pos, e - m_pos + 1);
        }
        static const char *const ops[] = { "<<-", "->>", "|>", "<-", "->", "<=", ">=", "==", "!=", "&&", "||", ":::", "::", "[[", 0 };
        for (int i = 0; ops[i]; ++i) if (m_src.midRef(m_pos, int(qstrlen(ops[i]))) == QLatin1String(ops[i])) return QLatin1String(ops[i]);
        if (QStringLiteral("+-*/^<>=!&|~?:$@()[]{},;\\").contains(c)) return QString(c);
        throw RError(m_line, QStringLiteral("unexpected character '%1'").arg(c));
    }
    void number()
    {
        static const QRegularExpression re(QStringLiteral("\\G(0[xX][0-9a-fA-F]+|(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?)(L?)"));
        const QRegularExpressionMatch m = re.match(m_src, m_pos);
        QString v = m.captured(1);
        if (!v.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
            while (v.size() > 1 && v.at(0) == '0' && v.at(1).isDigit()) v.remove(0, 1);      // 007 would be octal
            if (v.endsWith('.')) v.chop(1);
            if (v.startsWith('.')) v.prepend('0');
        }
        add(tNum, v);
        m_pos += m.capturedLength();
    }
    bool rawString()
    {
        static const QRegularExpression re(QStringLiteral("\\G[rR]([\"'])(-*)([(\\[{])"));
        const QRegularExpressionMatch m = re.match(m_src, m_pos);
        if (!m.hasMatch()) return false;
        const QString close = (m.captured(3) == QLatin1String("(") ? QStringLiteral(")") : m.captured(3) == QLatin1String("[") ? QStringLiteral("]") : QStringLiteral("}")) + m.captured(2) + m.captured(1);
        const int from = m.capturedEnd(), e = m_src.indexOf(close, from);
        if (e < 0) throw RError(m_line, QStringLiteral("this text has no end"));
        const QString text = m_src.mid(from, e - from);
        add(tStr, text);
        m_line += text.count('\n');
        m_pos = e + close.size();
        return true;
    }
    void string(QChar q)
    {
        const int startLine = m_line;
        QString v;
        int lines = 0;
        ++m_pos;
        for (;;) {
            if (m_pos >= m_src.size()) throw RError(startLine, QStringLiteral("this text has no closing %1").arg(q));
            const QChar c = m_src.at(m_pos);
            if (c == q) { ++m_pos; break; }
            if (c == '\n') ++lines;
            if (c != '\\') { v += c; ++m_pos; continue; }
            const QChar e = at(1);
            m_pos += 2;
            switch (e.toLatin1()) {
            case 'n': v += '\n'; break;
            case 't': v += '\t'; break;
            case 'r': v += '\r'; break;
            case '0': v += QChar(0); break;
            case 'a': v += QChar(7); break;
            case 'b': v += QChar(8); break;
            case 'f': v += QChar(12); break;
            case 'v': v += QChar(11); break;
            case '\\': case '"': case '\'': case '`': v += e; break;
            case '\n': v += '\n'; ++lines; break;
            case 'x': case 'u': case 'U': {
                const int max = e == 'x' ? 2 : e == 'u' ? 4 : 8;
                const bool brace = at(0) == '{';
                if (brace) ++m_pos;
                QString hex;
                while (hex.size() < max && m_pos < m_src.size() && QStringLiteral("0123456789abcdefABCDEF").contains(m_src.at(m_pos))) hex += m_src.at(m_pos++);
                if (brace && at(0) == '}') ++m_pos;
                const uint code = hex.toUInt(0, 16);
                v += QString::fromUcs4(&code, 1);
                break;
            }
            default:
                throw RError(m_line + lines, QStringLiteral("'\\%1' is not a known character in a text: write \\\\%1").arg(e));
            }
        }
        add(tStr, v);
        m_line += lines;
    }
    QString m_src;
    int m_pos, m_line;
};

// ---------------------------------------------------------------- parser
class Parser {
public:
    Parser(const QVector<Token> &t) : m_t(t), m_p(0), m_count(0) {}
    ~Parser() { qDeleteAll(m_all); }
    Node *make(NodeType t, int line, const QString &s = QString())
    {
        Node *n = new Node(t, line);
        n->s = s;
        n->pos = ++m_count;
        m_all << n;
        return n;
    }
    QStringList warnings;

    Node *program()
    {
        Node *b = make(nBlock, 1);
        while (peek().t != tEnd) {
            if (peek().t == tNewline || isOp(";")) { ++m_p; continue; }
            b->k << expr(0);
            endOfStatement();
        }
        b->endLine = peek().line;
        return b;
    }

private:
    const Token &peek(int o = 0) const { return m_t.at(qMin(m_p + o, m_t.size() - 1)); }
    bool isOp(const char *v, int o = 0) const { return peek(o).t == tOp && peek(o).v == QLatin1String(v); }
    bool isWord(const char *v) const { return peek().t == tId && !peek().quoted && peek().v == QLatin1String(v); }
    bool eat(const char *v) { if (!isOp(v)) return false; ++m_p; return true; }
    void skipNewlines() { while (peek().t == tNewline) ++m_p; }
    QString shown(const Token &t) const
    {
        if (t.t == tEnd || t.t == tNewline) return QStringLiteral("the end of the line");
        return t.t == tStr ? '"' + t.v + '"' : '\'' + t.v + '\'';
    }
    void expect(const char *v)
    {
        if (!eat(v)) throw RError(peek().line, QStringLiteral("%1 expected, found %2").arg(QLatin1String(v), shown(peek())));
    }
    void endOfStatement()
    {
        if (peek().t == tNewline || isOp(";")) { ++m_p; return; }
        if (peek().t == tEnd || isOp("}")) return;
        throw RError(peek().line, QStringLiteral("unexpected %1").arg(shown(peek())));
    }

    // binding power of an operator (0: not an operator); right: right to left
    int power(bool *right) const
    {
        const Token &t = peek();
        *right = false;
        if (t.t != tOp) return 0;
        const QString &v = t.v;
        if (v == QLatin1String("?")) return 1;
        if (v == QLatin1String("=")) { *right = true; return 5; }
        if (v == QLatin1String("<-") || v == QLatin1String("<<-")) { *right = true; return 10; }
        if (v == QLatin1String("->") || v == QLatin1String("->>")) return 15;
        if (v == QLatin1String("~")) return 20;
        if (v == QLatin1String("||") || v == QLatin1String("|")) return 25;
        if (v == QLatin1String("&&") || v == QLatin1String("&")) return 30;
        if (v == QLatin1String("==") || v == QLatin1String("!=") || v == QLatin1String("<") || v == QLatin1String(">") || v == QLatin1String("<=") || v == QLatin1String(">=")) return 40;
        if (v == QLatin1String("+") || v == QLatin1String("-")) return 45;
        if (v == QLatin1String("*") || v == QLatin1String("/")) return 50;
        if (v.startsWith('%') || v == QLatin1String("|>")) return 55;
        if (v == QLatin1String(":")) return 60;
        if (v == QLatin1String("^")) { *right = true; return 70; }
        return 0;
    }

    Node *expr(int min)
    {
        Node *l = prefix();
        for (;;) {
            bool right = false;
            const int p = power(&right);
            if (p == 0 || p < min || (p == min && !right && min > 0)) break;
            const Token op = peek();
            ++m_p;
            skipNewlines();
            // a^-b: the sign belongs to the exponent
            Node *r = expr(op.v == QLatin1String("^") ? 65 : p);
            l = infix(op, l, r);
        }
        return l;
    }

    Node *infix(const Token &op, Node *l, Node *r)
    {
        const QString &v = op.v;
        if (v == QLatin1String("<-") || v == QLatin1String("=") || v == QLatin1String("<<-")) return assign(v == QLatin1String("<<-"), l, r, op.line);
        if (v == QLatin1String("->") || v == QLatin1String("->>")) return assign(v == QLatin1String("->>"), r, l, l->line);
        if (v == QLatin1String("~")) {
            Node *f = make(nFormula, op.line);
            f->k << l << r;
            return f;
        }
        if (v == QLatin1String("|>") || v == QLatin1String("%>%") || v == QLatin1String("%<>%")) {
            if (r->t == nId) {                                   // x %>% f
                Node *c = make(nCall, r->line);
                c->k << r << l;
                c->names << QString();
                return c;
            }
            if (r->t != nCall) throw RError(op.line, QStringLiteral("a function call is expected after %1").arg(v));
            for (int i = 1; i < r->k.size(); ++i)                // x %>% f(a, .)  and  x |> f(a, b = _)
                if (r->k.at(i) && r->k.at(i)->t == nId && (r->k.at(i)->s == QLatin1String(".") || r->k.at(i)->s == QLatin1String("_"))) { r->k[i] = l; return r; }
            r->k.insert(1, l);
            r->names.insert(0, QString());
            return r;
        }
        if (v == QLatin1String("?")) throw RError(op.line, QStringLiteral("? is only for the R help"));
        Node *n = make(nInfix, op.line, v);
        n->k << l << r;
        n->line = l->line;
        return n;
    }

    Node *assign(bool super, Node *target, Node *value, int line)
    {
        const Node *root = target;
        while (root->t == nIndex1 || root->t == nIndex2 || root->t == nDollar || (root->t == nCall && root->k.size() > 1 && root->k.at(1))) {
            // Range("A1")$Value <- 1 ends at the call; names(x) <- v goes on with x
            if (root->t == nCall && root != target && isRuntimeObjectCall(root->k.at(0)->s)) break;
            root = root->t == nCall ? (root->k.at(0)->t == nDollar ? root->k.at(0) : root->k.at(1)) : root->k.at(0);
        }
        if (root->t != nId && root->t != nStr && root->t != nCall) throw RError(line, QStringLiteral("this cannot be on the left side of an assignment"));
        Node *n = make(super ? nSuperAssign : nAssign, target->line);
        n->k << target << value;
        return n;
    }

    Node *prefix()
    {
        const Token t = peek();
        if (t.t == tOp) {
            if (t.v == QLatin1String("-") || t.v == QLatin1String("+") || t.v == QLatin1String("!")) {
                ++m_p;
                skipNewlines();
                Node *n = make(nUnary, t.line, t.v);
                n->k << expr(t.v == QLatin1String("!") ? 35 : 65);
                return n;
            }
            if (t.v == QLatin1String("~")) {
                ++m_p;
                Node *n = make(nFormula, t.line);
                n->k << 0 << expr(20);
                return n;
            }
            if (t.v == QLatin1String("\\")) { ++m_p; return function(t.line); }
        }
        return postfix(primary());
    }

    Node *postfix(Node *e)
    {
        for (;;) {
            const Token t = peek();
            if (t.t != tOp) return e;
            if (t.v == QLatin1String("(")) {
                ++m_p;
                Node *c = make(nCall, t.line);
                c->k << e;
                args(c, ")");
                c->line = e->line;
                e = c;
            } else if (t.v == QLatin1String("[[") || t.v == QLatin1String("[")) {
                ++m_p;
                Node *c = make(t.v == QLatin1String("[") ? nIndex1 : nIndex2, e->line);
                c->k << e;
                args(c, t.v == QLatin1String("[") ? "]" : "]]");
                e = c;
            } else if (t.v == QLatin1String("$") || t.v == QLatin1String("@")) {
                ++m_p;
                skipNewlines();
                Node *d = make(nDollar, peek().line);
                if (peek().t == tId || peek().t == tStr) { d->s = peek().v; ++m_p; }
                else if (eat("(")) { Node *x = expr(0); expect(")"); Node *i = make(nIndex2, t.line); i->k << e << x; i->names << QString(); e = i; continue; }
                else throw RError(t.line, QStringLiteral("a name is expected after $"));
                d->k << e;
                e = d;
            } else if (t.v == QLatin1String("::") || t.v == QLatin1String(":::")) {     // pkg::f is f
                ++m_p;
                if (peek().t != tId) throw RError(t.line, QStringLiteral("a name is expected after ::"));
                e = make(nId, t.line, peek().v);
                ++m_p;
            } else return e;
        }
    }

    void args(Node *c, const char *close)
    {
        skipNewlines();
        if (eat(close)) { c->endLine = m_t.at(m_p - 1).line; return; }
        for (;;) {
            skipNewlines();
            QString name;
            if ((peek().t == tId || peek().t == tStr) && isOp("=", 1)) {
                name = peek().v;
                m_p += 2;
                skipNewlines();
                if (isOp(",") || isOp(close)) c->k << 0;               // switch(x, a = , b = 1)
                else c->k << expr(6);
            } else if (isOp(",") || isOp(close)) c->k << 0;
            else c->k << expr(6);
            c->names << name;
            skipNewlines();
            if (eat(",")) continue;
            if (eat(close)) break;
            throw RError(peek().line, QStringLiteral("%1 or , expected, found %2").arg(QLatin1String(close), shown(peek())));
        }
        c->endLine = m_t.at(m_p - 1).line;
        // f(a, ) has no second argument (x[1, ] has)
        if (c->t == nCall && c->k.size() > 1 && !c->k.last() && c->names.last().isEmpty()) { c->k.removeLast(); c->names.removeLast(); }
    }

    Node *function(int line)
    {
        Node *f = make(nFunc, line);
        f->k << 0;
        skipNewlines();
        expect("(");
        skipNewlines();
        while (!isOp(")")) {
            if (peek().t != tId) throw RError(peek().line, QStringLiteral("a parameter name is expected, found %1").arg(shown(peek())));
            f->names << peek().v;
            ++m_p;
            skipNewlines();
            if (eat("=")) { skipNewlines(); f->k << expr(6); } else f->k << 0;
            skipNewlines();
            if (!eat(",")) break;
            skipNewlines();
        }
        expect(")");
        skipNewlines();
        f->k[0] = expr(5);
        f->endLine = m_t.at(m_p - 1).line;
        return f;
    }

    Node *condition()
    {
        expect("(");
        skipNewlines();
        Node *c = expr(0);
        skipNewlines();
        expect(")");
        skipNewlines();
        return c;
    }

    Node *primary()
    {
        const Token t = peek();
        ++m_p;
        switch (t.t) {
        case tNum: return make(nNum, t.line, t.v);
        case tStr: return make(nStr, t.line, t.v);
        case tId: {
            if (t.quoted) return make(nId, t.line, t.v);
            const QString &v = t.v;
            if (v == QLatin1String("TRUE") || v == QLatin1String("FALSE")) return make(nBool, t.line, v == QLatin1String("TRUE") ? QStringLiteral("true") : QStringLiteral("false"));
            if (v == QLatin1String("NULL")) return make(nNull, t.line);
            if (v == QLatin1String("NA") || v == QLatin1String("NA_character_") || v == QLatin1String("NA_integer_") || v == QLatin1String("NA_real_")) return make(nNA, t.line);
            if (v == QLatin1String("Inf")) return make(nInf, t.line);
            if (v == QLatin1String("NaN")) return make(nNaN, t.line);
            if (v == QLatin1String("function")) return function(t.line);
            if (v == QLatin1String("break")) return make(nBreak, t.line);
            if (v == QLatin1String("next")) return make(nNext, t.line);
            if (v == QLatin1String("if")) {
                Node *n = make(nIf, t.line);
                n->k << condition();
                n->k << expr(5);
                // "else" may start the next line (R wants that only inside { }, scripts are often written so)
                int q = m_p;
                while (m_t.at(q).t == tNewline) ++q;
                if (m_t.at(q).t == tId && !m_t.at(q).quoted && m_t.at(q).v == QLatin1String("else")) {
                    n->endLine = m_t.at(q).line;
                    m_p = q + 1;
                    skipNewlines();
                    n->k << expr(5);
                }
                return n;
            }
            if (v == QLatin1String("for")) {
                Node *n = make(nFor, t.line);
                expect("(");
                if (peek().t != tId) throw RError(t.line, QStringLiteral("for (name in values) expected"));
                n->s = peek().v;
                ++m_p;
                if (!isWord("in")) throw RError(t.line, QStringLiteral("for (name in values) expected"));
                ++m_p;
                n->k << expr(0);
                skipNewlines();
                expect(")");
                skipNewlines();
                n->k << expr(5);
                n->endLine = m_t.at(m_p - 1).line;
                return n;
            }
            if (v == QLatin1String("while")) {
                Node *n = make(nWhile, t.line);
                n->k << condition();
                n->k << expr(5);
                n->endLine = m_t.at(m_p - 1).line;
                return n;
            }
            if (v == QLatin1String("repeat")) {
                Node *n = make(nRepeat, t.line);
                skipNewlines();
                n->k << expr(5);
                n->endLine = m_t.at(m_p - 1).line;
                return n;
            }
            if (v == QLatin1String("else")) throw RError(t.line, QStringLiteral("else without if"));
            if (v == QLatin1String("in")) throw RError(t.line, QStringLiteral("unexpected 'in'"));
            return make(nId, t.line, v);
        }
        case tOp:
            if (t.v == QLatin1String("(")) {
                skipNewlines();
                Node *n = make(nParen, t.line);
                n->k << expr(0);
                skipNewlines();
                expect(")");
                return n;
            }
            if (t.v == QLatin1String("{")) {
                Node *b = make(nBlock, t.line);
                for (;;) {
                    if (peek().t == tNewline || isOp(";")) { ++m_p; continue; }
                    if (peek().t == tEnd) throw RError(t.line, QStringLiteral("the closing } of this { is missing"));
                    if (isOp("}")) break;
                    b->k << expr(0);
                    endOfStatement();
                }
                b->endLine = peek().line;
                ++m_p;
                return b;
            }
            break;
        default: break;
        }
        throw RError(t.line, QStringLiteral("unexpected %1").arg(shown(t)));
    }

    QVector<Token> m_t;
    int m_p, m_count;
    QList<Node *> m_all;
};

// ---------------------------------------------------------------- variables
// What is known about a value. kUnknown can be anything, also a vector, NA or NULL.
enum Kind { kNone, kUnknown, kNumber, kText, kBool, kVector, kList, kObject, kFunction };

Kind join(Kind a, Kind b)
{
    if (a == kNone) return b;
    if (b == kNone || a == b) return a;
    return kUnknown;
}
bool isSingle(Kind k) { return k == kNumber || k == kText || k == kBool; }

struct Scope;
struct Var {
    QString js;                                      // name in JavaScript
    Kind kind;
    bool param, plain, declared, shadow, keyed, pushed, nullTested, catchParam, called;
    bool predeclare;
    int writes, functions;
    Node *fn;                                        // the only value, when that is a function
    QString init;                                    // name of the outer variable a copy starts from
    QList<QPair<Node *, Scope *> > values;           // everything assigned
    QList<QPair<Node *, Scope *> > indexes;          // x[[index]] of this variable
    QList<int> reads;                                // positions in the source
    int firstEvent;                                  // 0 none, 1 read, 2 sure assignment, 3 assignment that may be skipped
    Var() : kind(kNone), param(false), plain(false), declared(false), shadow(false), keyed(false), pushed(false), nullTested(false), catchParam(false),
            called(false), predeclare(false), writes(0), functions(0), fn(0), firstEvent(0) {}
};

struct Scope {
    Scope *parent;
    Node *node;                                      // the function (0: module)
    QHash<QString, Var *> vars;
    QStringList order;
    QList<Node *> memberWrites;                      // x$a <- 1, x[i] <- 1: targets
    QHash<QString, int> firstUse;                    // first event of names that are not variables here
    bool isVoid, voidKnown;
    Scope(Scope *p, Node *n) : parent(p), node(n), isVoid(false), voidKnown(false) {}
    ~Scope() { qDeleteAll(vars); }
};

const QSet<QString> &reservedJs()
{
    static const QSet<QString> set = QSet<QString>()
        << "var" << "new" << "this" << "delete" << "typeof" << "instanceof" << "void" << "with" << "case" << "catch" << "class" << "const" << "continue" << "debugger"
        << "default" << "do" << "enum" << "export" << "extends" << "finally" << "import" << "let" << "static" << "super" << "switch" << "throw" << "try" << "yield"
        << "return" << "true" << "false" << "null" << "undefined" << "arguments" << "eval" << "implements" << "interface" << "package" << "private" << "protected"
        << "public" << "else" << "for" << "function" << "if" << "in" << "while" << "break" << "int";
    return set;
}

QString quoteJs(const QString &content)
{
    QString out = QStringLiteral("\"");
    foreach (const QChar c, content) {
        const ushort u = c.unicode();
        if (c == '"') out += QLatin1String("\\\"");
        else if (c == '\\') out += QLatin1String("\\\\");
        else if (c == '\n') out += QLatin1String("\\n");
        else if (c == '\r') out += QLatin1String("\\r");
        else if (c == '\t') out += QLatin1String("\\t");
        else if (u < 32 || u == 0x2028 || u == 0x2029 || (u >= 0xE000 && u <= 0xE001)) out += QStringLiteral("\\u%1").arg(u, 4, 16, QLatin1Char('0'));
        else out += c;
    }
    return out + '"';
}

// Where the value of a statement goes: nowhere, to the caller, or into a variable.
struct Sink {
    enum Mode { None, Return, Assign } mode;
    QString prefix;                                  // "x = "
    Sink(Mode m = None, const QString &p = QString()) : mode(m), prefix(p) {}
};

// precedences of the generated JavaScript
enum { pAssign = 1, pCond = 2, pOr = 3, pAnd = 4, pEq = 5, pCmp = 6, pAdd = 7, pMul = 8, pUnary = 9, pCall = 10 };

// At the top level R prints the value of an expression: x, summary(df), sum(1:3). Those lines become print(...).
// Calls of the app (app$refresh()) and functions that end in an action or in invisible() print nothing.
class Visible {
public:
    static void apply(Node *program, Parser &parser)
    {
        QHash<QString, Node *> functions;
        foreach (Node *n, program->k)
            if (n->t == nAssign && n->k.size() == 2 && n->k.at(0)->t == nId && n->k.at(1)->t == nFunc) functions.insert(n->k.at(0)->s, n->k.at(1));
        for (int i = 0; i < program->k.size(); ++i) program->k[i] = printed(program->k.at(i), functions, parser);
    }

private:
    static bool has(const char *list, const QString &name) { return QString::fromLatin1(list).split(' ').contains(name); }
    static bool contains(const Node *n, const char *name)
    {
        if (!n) return false;
        if (n->t == nCall && n->k.at(0)->t == nId && n->k.at(0)->s == QLatin1String(name)) return true;
        foreach (const Node *c, n->k) if (contains(c, name)) return true;
        return false;
    }
    static bool visible(const Node *n, const QHash<QString, Node *> &functions, int depth)
    {
        if (!n || depth > 20) return false;
        switch (n->t) {
        case nAssign: case nSuperAssign: case nFor: case nWhile: case nRepeat: case nBreak: case nNext: case nFunc: case nNull: case nFormula: return false;
        case nBlock: return !n->k.isEmpty() && visible(n->k.last(), functions, depth + 1);
        case nIf: return n->k.size() == 3 && visible(n->k.at(1), functions, depth + 1) && visible(n->k.at(2), functions, depth + 1);
        case nCall: {
            const Node *f = n->k.at(0);
            if (f->t == nDollar) return has("query rows scalar count tables columns sheets read readObjects recommendations", f->s) && f->k.at(0)->t == nId && has("db excel analysis", f->k.at(0)->s);
            if (f->t != nId) return false;
            if (functions.contains(f->s)) {
                const Node *body = functions.value(f->s)->k.at(0);
                return !contains(body, "invisible") && visible(body, functions, depth + 1);
            }
            if (f->s == QLatin1String("return")) return n->k.size() > 1 && visible(n->k.at(1), functions, depth + 1);
            if (has("print cat message warning stop writeLines set.seed stopifnot invisible library require options rm gc suppressWarnings suppressMessages "
                    "suppressPackageStartupMessages tryCatch try switch assign Sys.sleep Sys.setenv Sys.setlocale source setwd flush close exists local repeat", f->s)) return false;
            foreach (const QString &b, Transpiler::rFunctionList()) if (b.startsWith(f->s + '(')) return true;
            return false;
        }
        default: return true;
        }
    }
    static Node *printed(Node *n, const QHash<QString, Node *> &functions, Parser &parser)
    {
        if (n->t == nIf || n->t == nBlock) {
            const int from = n->t == nIf ? 1 : qMax(0, n->k.size() - 1);
            for (int i = from; i < n->k.size(); ++i) if (n->k.at(i)) n->k[i] = printed(n->k.at(i), functions, parser);
            return n;
        }
        if (!visible(n, functions, 0)) return n;
        Node *f = parser.make(nId, n->line, QStringLiteral("print")), *call = parser.make(nCall, n->line);
        f->pos = call->pos = n->pos;
        call->endLine = n->endLine;
        call->k << f << n;
        call->names << QString();
        return call;
    }
};

class Generator {
public:
    Generator(Node *program, const QStringList &known) : m_program(program), m_scope(0), m_iife(0), m_loop(0), m_nse(0)
    {
        foreach (const QString &k, known) m_known.insert(k);
    }
    ~Generator() { qDeleteAll(m_scopes); }

    QStringList warnings;

    QString run()
    {
        Scope *module = newScope(0, 0);
        m_module = module;
        foreach (Node *n, m_program->k) if (n->t == nAssign && n->k.at(0)->t == nId && n->k.at(1)->t == nFunc) m_topFunctions.insert(n);
        prepare(m_program);
        m_scope = module;
        collect(m_program, module, 0);
        finishScopes();
        findKinds();
        findVoid();

        QString out;
        foreach (Node *n, m_program->k) out += mark(n->line) + stmt(n, Sink());
        QString pre = predeclared(module);
        foreach (const QString &name, module->order) {
            Var *v = module->vars.value(name);
            if (v->fn && !v->fn->names.isEmpty() && !v->fn->names.contains(QStringLiteral("...")) && !isHandler(name)) m_formals += formalsOf(v);
        }
        return pre + out + mark(m_program->endLine) + m_formals;
    }

private:
    // ------------------------------------------------------------ helpers
    static QString mark(int line) { return QChar(0xE000) + QString::number(line) + QChar(0xE001); }
    Scope *newScope(Scope *parent, Node *fn)
    {
        Scope *s = new Scope(parent, fn);
        m_scopes << s;
        if (fn) m_scopeOf.insert(fn, s);
        return s;
    }
    static QString formalsOf(const Var *v) { return QStringLiteral(" __R.formals(%1, %2);").arg(v->js, quoteJs(v->fn->names.join(','))); }
    static Node *bare(Node *n) { while (n && n->t == nParen) n = n->k.at(0); return n; }
    static bool isCallOf(const Node *n, const char *name) { return n && n->t == nCall && n->k.at(0)->t == nId && n->k.at(0)->s == QLatin1String(name); }
    static QString callName(const Node *n) { return n && n->t == nCall && n->k.at(0)->t == nId ? n->k.at(0)->s : QString(); }
    static Node *arg(const Node *call, const QString &name, int position)
    {
        for (int i = 0; i < call->names.size(); ++i) if (call->names.at(i) == name) return call->k.at(i + 1);
        int p = 0;
        for (int i = 0; i < call->names.size(); ++i) if (call->names.at(i).isEmpty() && p++ == position) return call->k.at(i + 1);
        return 0;
    }
    bool isHandler(const QString &name) const
    {
        static const QRegularExpression re(QStringLiteral("^.+_(on)?(click|clicked|change|changed|textchanged|valuechanged|afterupdate|select|selected|selectionchanged|rowchanged|cellclick|load|open|shown|"
                                                          "initialize|activate|timeout|tick|timer|enter|entered|returnpressed|keypress|edited|cellendedit|close|closed|start|started|scanned|clicked)$"),
                                           QRegularExpression::CaseInsensitiveOption);
        return re.match(name).hasMatch();
    }
    Var *find(Scope *s, const QString &name, Scope **where = 0) const
    {
        for (; s; s = s->parent) if (s->vars.contains(name)) { if (where) *where = s; return s->vars.value(name); }
        return 0;
    }
    // f(...) looks for a function: a variable with the same name does not hide it
    Var *findFunction(Scope *s, const QString &name) const
    {
        Scope *at = 0;
        Var *v = find(s, name, &at);
        while (v && !v->functions && !v->param && at->parent) {
            Var *outer = find(at->parent, name, &at);
            if (!outer) break;
            if (outer->functions) return outer;
        }
        return v;
    }
    // names that are app objects or widgets here (and not variables of the code)
    bool isAppName(const QString &name, Scope *s) const
    {
        if (find(s, name)) return false;
        return apiObjects().contains(name) || m_known.contains(name) || runtimeObjects().contains(name);
    }
    QString jsName(const QString &r)
    {
        if (m_js.contains(r)) return m_js.value(r);
        QString s;
        foreach (const QChar c, r) {
            if (c.isLetterOrNumber() || c == '_' || c == '$') s += c;
            else if (c == '.' || c == ' ') s += '_';
            else s += '_' + QString::number(c.unicode(), 16);
        }
        if (s.isEmpty() || s.at(0).isDigit()) s.prepend('_');
        if (reservedJs().contains(s)) s += '_';
        while (m_jsUsed.contains(s)) s += '_';
        m_js.insert(r, s);
        m_jsUsed.insert(s);
        return s;
    }
    QString freshName(const QString &base)
    {
        for (int i = 1;; ++i) {
            const QString s = base + '_' + QString::number(i);
            if (!m_jsUsed.contains(s) && !m_known.contains(s)) { m_jsUsed.insert(s); return s; }
        }
    }

    // ------------------------------------------------------------ 1. small rewrites of the tree
    void prepare(Node *n)
    {
        if (!n) return;
        // lbl.text written the way of the other languages: a member when lbl is a widget or an app object
        if (n->t == nId && n->s.contains('.') && !n->s.startsWith('.')) {
            const int dot = n->s.indexOf('.');
            const QString base = n->s.left(dot);
            if ((apiObjects().contains(base) || m_known.contains(base)) && !m_known.contains(n->s) && dot + 1 < n->s.size()) {
                const QStringList rest = n->s.mid(dot + 1).split('.');
                Node *obj = own(nId, n->line, base);
                for (int i = 0; i + 1 < rest.size(); ++i) { Node *d = own(nDollar, n->line, rest.at(i)); d->k << obj; obj = d; }
                n->t = nDollar;
                n->s = rest.last();
                n->k.clear();
                n->k << obj;
                return;
            }
        }
        if (n->t == nCall && n->k.at(0)->t == nId) {
            const QString f = n->k.at(0)->s;
            if (f == QLatin1String("local") && n->k.size() == 2) {          // local({ ... }) is a function called at once
                Node *fn = own(nFunc, n->line, QString());
                fn->k << n->k.at(1);
                fn->endLine = n->endLine;
                n->k.clear();
                n->k << fn;
                n->names.clear();
            } else if (f == QLatin1String("Recall")) throw RError(n->line, QStringLiteral("Recall() is not supported: call the function by its name"));
        }
        foreach (Node *c, n->k) prepare(c);
    }
    Node *own(NodeType t, int line, const QString &s)
    {
        Node *n = new Node(t, line);
        n->s = s;
        m_owned << QSharedPointer<Node>(n);
        return n;
    }

    // ------------------------------------------------------------ 2. variables
    static bool containsReturn(const Node *n)
    {
        if (!n || n->t == nFunc) return false;
        if (isCallOf(n, "return")) return true;
        foreach (const Node *c, n->k) if (containsReturn(c)) return true;
        return false;
    }
    static void assigned(const Node *n, QSet<QString> *out)
    {
        if (!n || n->t == nFunc) return;
        if (n->t == nAssign) { const Node *t = n->k.at(0); while (t->t != nId && t->t != nStr && !t->k.isEmpty()) t = t->t == nCall && t->k.size() > 1 ? t->k.at(1) : t->k.at(0); if (t) out->insert(t->s); }
        if (n->t == nFor) out->insert(n->s);
        foreach (const Node *c, n->k) assigned(c, out);
    }
    // in the catch block "x <<- 1" is the same as "x <- 1" when x is a variable of the function
    static void ownWrites(Node *n, const QSet<QString> &around)
    {
        if (!n || n->t == nFunc) return;
        if (n->t == nSuperAssign) {
            const Node *t = n->k.at(0);
            while (t && t->t != nId && t->t != nStr) t = t->k.isEmpty() ? 0 : t->t == nCall && t->k.size() > 1 ? t->k.at(1) : t->k.at(0);
            if (t && around.contains(t->s)) n->t = nAssign;
        }
        foreach (Node *c, n->k) ownWrites(c, around);
    }
    Var *declare(Scope *s, const QString &name)
    {
        Var *v = s->vars.value(name);
        if (!v) {
            v = new Var;
            v->js = jsName(name);
            s->vars.insert(name, v);
            s->order << name;
        }
        return v;
    }
    void event(Scope *s, const QString &name, int what)       // 1 read, 2 write, 3 conditional write
    {
        if (!s->firstUse.contains(name)) s->firstUse.insert(name, what);
    }
    void write(Scope *s, const QString &name, Node *value, int cond, Scope *valueScope)
    {
        event(s, name, cond ? 3 : 2);
        Var *v = declare(s, name);
        v->plain = true;
        ++v->writes;
        Node *b = bare(value);
        if (b && b->t == nFunc) { ++v->functions; v->fn = b; }
        v->values << qMakePair(value, valueScope);
        if (b && ((isCallOf(b, "c") && refersFirst(b, name)) || (isCallOf(b, "append") && refersFirst(b, name)))) v->pushed = true;
    }
    static bool refersFirst(const Node *call, const QString &name) { return call->k.size() > 1 && call->k.at(1) && call->k.at(1)->t == nId && call->k.at(1)->s == name; }
    static bool isAppendIndex(const Node *idx, const QString &name)        // length(x) + 1
    {
        while (idx && idx->t == nParen) idx = idx->k.at(0);
        return idx && idx->t == nInfix && idx->s == QLatin1String("+") && idx->k.at(1)->t == nNum && idx->k.at(1)->s == QLatin1String("1") &&
               isCallOf(idx->k.at(0), "length") && refersFirst(idx->k.at(0), name);
    }

    void collect(Node *n, Scope *s, int cond)
    {
        if (!n) return;
        switch (n->t) {
        case nId:
            event(s, n->s, 1);
            m_reads << qMakePair(n, s);
            return;
        case nAssign: case nSuperAssign: {
            Node *target = n->k.at(0), *value = n->k.at(1);
            collect(value, s, cond);
            if (target->t == nId || target->t == nStr) {
                if (n->t == nAssign) write(s, target->s, value, cond, s);
                else m_superWrites << qMakePair(n, s);
                return;
            }
            Node *t = target;
            QList<Node *> path;
            while (t->t == nIndex1 || t->t == nIndex2 || t->t == nDollar || t->t == nCall) {
                path << t;
                for (int i = 1; i < t->k.size(); ++i) if (t->t != nCall || i > 1 || t->k.at(0)->t == nDollar || isRuntimeObjectCall(callName(t))) collect(t->k.at(i), s, cond);
                if (t->t == nCall) {
                    if (isRuntimeObjectCall(callName(t)) || t->k.size() < 2) { t = 0; break; }
                    t = t->k.at(0)->t == nDollar ? t->k.at(0) : t->k.at(1);
                } else t = t->k.at(0);
            }
            if (!t || t->t != nId) return;
            event(s, t->s, 1);
            m_reads << qMakePair(t, s);
            if (n->t == nAssign) m_memberWrites << MemberWrite(target, t->s, s);
            else m_superWrites << qMakePair(n, s);
            const Node *inner = path.isEmpty() ? 0 : path.last();
            if (inner && inner->k.size() > 1 && (inner->t == nIndex1 || inner->t == nIndex2) && inner->k.at(1) && isAppendIndex(inner->k.at(1), t->s)) m_pushes << qMakePair(t->s, s);
            return;
        }
        case nFunc: {
            Scope *f = newScope(s, n);
            foreach (const QString &p, n->names) {
                Var *v = declare(f, p);
                v->param = v->declared = true;
                f->firstUse.insert(p, 2);
            }
            for (int i = 1; i < n->k.size(); ++i) collect(n->k.at(i), f, 0);
            collect(n->k.at(0), f, 0);
            return;
        }
        case nFor:
            collect(n->k.at(0), s, cond);
            event(s, n->s, 3);
            { Var *v = declare(s, n->s); v->plain = true; v->values << qMakePair(n, s); }
            collect(n->k.at(1), s, cond + 1);
            return;
        case nIf: case nWhile:
            collect(n->k.at(0), s, cond);
            for (int i = 1; i < n->k.size(); ++i) collect(n->k.at(i), s, cond + 1);
            return;
        case nFormula: return;
        case nDollar: collect(n->k.at(0), s, cond); return;
        case nIndex1: case nIndex2:
            foreach (Node *c, n->k) collect(c, s, cond);
            return;
        case nCall: {
            Node *f = n->k.at(0);
            const QString name = callName(n);
            if (f->t != nId) collect(f, s, cond);
            else m_calls << qMakePair(n, s);
            if (name == QLatin1String("missing") || name == QLatin1String("library") || name == QLatin1String("require") || name == QLatin1String("requireNamespace")) return;
            const bool handlers = name == QLatin1String("tryCatch") || name == QLatin1String("withCallingHandlers");
            if (handlers) {
                for (int i = 1; i < n->k.size(); ++i) {
                    Node *h = n->k.at(i);
                    if (!h || h->t != nFunc || h->names.size() > 1 || (n->names.at(i - 1) != QLatin1String("error") && n->names.at(i - 1) != QLatin1String("warning") && n->names.at(i - 1) != QLatin1String("condition"))) {
                        collect(h, s, cond + (n->names.at(i - 1).isEmpty() ? 0 : 1));
                        continue;
                    }
                    // the handler becomes the catch block when its variables cannot be confused with those around it
                    QSet<QString> inside, around;
                    assigned(h->k.at(0), &inside);
                    if (s->node) { assigned(s->node->k.at(0), &around); foreach (const QString &p, s->node->names) around.insert(p); }
                    else assigned(m_program, &around);
                    bool own = !containsReturn(h->k.at(0)) && (h->names.isEmpty() || (!around.contains(h->names.at(0)) && !find(s, h->names.at(0)))) && inside.isEmpty();
                    if (!own) { collect(h, s, cond + 1); continue; }
                    m_inlined.insert(h);
                    ownWrites(h->k.at(0), around);
                    if (!h->names.isEmpty()) {
                        m_catchNames << qMakePair(h->names.at(0), s);
                        s->firstUse.insert(h->names.at(0), 2);
                    }
                    collect(h->k.at(0), s, cond + 1);
                }
                return;
            }
            const bool maybe = name == QLatin1String("switch") || name == QLatin1String("ifelse");
            for (int i = 1; i < n->k.size(); ++i) collect(n->k.at(i), s, cond + (maybe && i > 1 ? 1 : 0));
            return;
        }
        case nInfix:
            collect(n->k.at(0), s, cond);
            collect(n->k.at(1), s, cond + (n->s == QLatin1String("&&") || n->s == QLatin1String("||") ? 1 : 0));
            return;
        default:
            foreach (Node *c, n->k) collect(c, s, cond);
        }
    }

    struct MemberWrite {
        Node *target;
        QString name;
        Scope *scope;
        MemberWrite(Node *t = 0, const QString &n = QString(), Scope *s = 0) : target(t), name(n), scope(s) {}
    };

    // values that are changed themselves, not a copy: widgets, sheets and environments
    static bool isObjectValue(const Node *n)
    {
        while (n && n->t == nParen) n = n->k.at(0);
        if (!n || n->t != nCall) return false;
        const Node *f = n->k.at(0);
        if (f->t == nId) return f->s == QLatin1String("new.env") || isRuntimeObjectCall(f->s);
        return f->t == nDollar && f->k.at(0)->t == nId && f->k.at(0)->s == QLatin1String("app") && (f->s == QLatin1String("widget") || f->s == QLatin1String("createWidget"));
    }
    static bool holdsObject(const Var *v)
    {
        if (!v || v->values.isEmpty()) return false;
        for (int i = 0; i < v->values.size(); ++i) if (!isObjectValue(v->values.at(i).first)) return false;
        return true;
    }

    void finishScopes()
    {
        // a name inside catch (e) belongs to the function around it
        for (int i = 0; i < m_catchNames.size(); ++i) {
            Var *v = declare(m_catchNames.at(i).second, m_catchNames.at(i).first);
            v->declared = v->catchParam = true;
            v->kind = kUnknown;
        }
        for (int i = 0; i < m_superWrites.size(); ++i) {
            Node *n = m_superWrites.at(i).first;
            Scope *s = m_superWrites.at(i).second;
            Node *t = n->k.at(0);
            const bool plain = t->t == nId || t->t == nStr;
            while (t->t != nId && t->t != nStr) { t = t->t == nCall && t->k.at(0)->t != nDollar && t->k.size() > 1 ? t->k.at(1) : t->k.at(0); if (!t) break; }
            if (!t) continue;
            Var *v = find(s->parent ? s->parent : s, t->s);
            if (!v) {
                if (!plain && isAppName(t->s, s)) continue;
                v = declare(m_module, t->s);                 // "<<-" makes a variable of the module
                v->declared = true;
            }
            if (plain) { v->plain = true; ++v->writes; v->values << qMakePair(n->k.at(1), s); if (bare(n->k.at(1))->t == nFunc) { ++v->functions; v->fn = bare(n->k.at(1)); } }
            else noteMember(v, n->k.at(0), s);
            Node *b = bare(n->k.at(1));
            if (plain && b && (isCallOf(b, "c") || isCallOf(b, "append")) && refersFirst(b, t->s)) v->pushed = true;
        }
        for (int i = 0; i < m_memberWrites.size(); ++i) {
            const MemberWrite &w = m_memberWrites.at(i);
            Var *v = w.scope->vars.value(w.name);
            if (!v) {
                Var *outer = find(w.scope->parent, w.name);
                if (outer ? holdsObject(outer) : (isAppName(w.name, w.scope) || !w.scope->node)) continue;
                v = declare(w.scope, w.name);                // R changes a copy that belongs to this function
            }
            noteMember(v, w.target, w.scope);
        }
        for (int i = 0; i < m_pushes.size(); ++i) { Var *v = find(m_pushes.at(i).second, m_pushes.at(i).first); if (v) v->pushed = true; }
        // names that hide a variable of the module or of the function around
        foreach (Scope *s, m_scopes) {
            foreach (const QString &name, s->order) {
                Var *v = s->vars.value(name);
                if (v->functions != 1 || v->writes != 1 || v->param) v->fn = 0;
                if (!s->node || v->param || v->catchParam) continue;
                Var *outer = find(s->parent, name);
                const int first = s->firstUse.value(name);
                const bool copy = first == 1 || first == 3;
                if (!outer) {
                    if (first == 1 && !v->plain) { v->js = freshName(jsName(name)); v->init = jsName(name); v->shadow = true; }
                    continue;
                }
                bool called = false;
                for (int c = 0; c < m_calls.size() && !called; ++c) called = m_calls.at(c).second == s && callName(m_calls.at(c).first) == name;
                if (outer->functions > 0 && called && v->functions == 0) { v->js = freshName(jsName(name)); v->called = true; }
                else if (copy) { v->js = freshName(jsName(name)); v->init = outer->js; v->shadow = true; }
            }
        }
        for (int i = 0; i < m_reads.size(); ++i) { Var *v = find(m_reads.at(i).second, m_reads.at(i).first->s); if (v) v->reads << m_reads.at(i).first->pos; }
        for (int i = 0; i < m_calls.size(); ++i) {
            Node *c = m_calls.at(i).first;
            if (callName(c) == QLatin1String("is.null") && c->k.size() > 1 && c->k.at(1) && c->k.at(1)->t == nId) { Var *v = find(m_calls.at(i).second, c->k.at(1)->s); if (v) v->nullTested = true; }
        }
    }
    void noteMember(Var *v, Node *target, Scope *s)
    {
        Node *t = target, *last = 0;
        while (t->t != nId && t->t != nStr) { last = t; t = t->t == nCall && t->k.at(0)->t != nDollar && t->k.size() > 1 ? t->k.at(1) : t->k.at(0); }
        if (!last) return;
        if (last->t == nDollar) v->keyed = true;
        else if ((last->t == nIndex1 || last->t == nIndex2) && last->k.size() == 2 && last->k.at(1)) v->indexes << qMakePair(last->k.at(1), s);
        v->values << qMakePair(last, s);                     // see valueKind()
    }

    // what a write tells about a variable
    Kind valueKind(Node *n, Scope *s, Kind now)
    {
        if (n->t == nFor) { Range r; return counting(n->k.at(0), s, &r) ? kNumber : kUnknown; }
        const Kind k = kindOf(n, s);
        return k == kNone ? now : k;
    }

    void findKinds()
    {
        foreach (Scope *s, m_scopes) foreach (Var *v, s->vars) if (v->param) v->kind = kUnknown;
        for (int round = 0; round < 8; ++round) {
            bool changed = false;
            foreach (Scope *s, m_scopes) foreach (const QString &name, s->order) {
                Var *v = s->vars.value(name);
                Kind k = v->kind;
                if (v->shadow) k = kUnknown;
                for (int i = 0; i < v->values.size(); ++i) {
                    Node *n = v->values.at(i).first;
                    const bool member = isMemberTarget(n, name);
                    if (member) {
                        if (k == kNumber || k == kText || k == kBool) k = kUnknown;
                        else if (k == kNone && round > 0) k = n->t == nDollar ? kList : kVector;
                        continue;
                    }
                    if (n->t == nNull && (k == kVector || k == kList || k == kNone)) { if (v->values.size() == 1) k = kUnknown; continue; }
                    k = join(k, valueKind(n, v->values.at(i).second, k));
                }
                if (k != v->kind) { v->kind = k; changed = true; }
            }
            if (!changed && round > 0) break;
        }
        foreach (Scope *s, m_scopes) foreach (Var *v, s->vars) if (v->kind == kNone) v->kind = kUnknown;
        m_kindsReady = true;
        foreach (Scope *s, m_scopes) foreach (Var *v, s->vars)
            for (int i = 0; i < v->indexes.size(); ++i) { const Kind k = kindOf(v->indexes.at(i).first, v->indexes.at(i).second); if (k != kNumber) v->keyed = true; }
    }
    bool isMemberTarget(const Node *n, const QString &name) const
    {
        if (n->t != nDollar && n->t != nIndex1 && n->t != nIndex2) return false;
        return isWritten(n, name);
    }
    // the value of "y <- x$a" is a member node too: only targets of assignments count
    bool isWritten(const Node *n, const QString &name) const
    {
        for (int i = 0; i < m_memberWrites.size(); ++i) if (m_memberWrites.at(i).name == name && contains(m_memberWrites.at(i).target, n)) return true;
        for (int i = 0; i < m_superWrites.size(); ++i) if (contains(m_superWrites.at(i).first->k.at(0), n)) return true;
        return false;
    }
    static bool contains(const Node *tree, const Node *n)
    {
        if (!tree) return false;
        if (tree == n) return true;
        return !tree->k.isEmpty() && (contains(tree->k.at(0), n) || (tree->t == nCall && tree->k.size() > 1 && contains(tree->k.at(1), n)));
    }

    static bool isNegative(const Node *n)
    {
        while (n && n->t == nParen) n = n->k.at(0);
        return n && n->t == nUnary && n->s == QLatin1String("-");
    }

    Kind kindOf(Node *n, Scope *s)
    {
        if (!n) return kUnknown;
        switch (n->t) {
        case nNum: case nInf: case nNaN: return kNumber;
        case nStr: return kText;
        case nBool: return kBool;
        case nFunc: return kFunction;
        case nParen: return kindOf(n->k.at(0), s);
        case nAssign: case nSuperAssign: return kindOf(n->k.at(1), s);
        case nBlock: return n->k.isEmpty() ? kUnknown : kindOf(n->k.last(), s);
        case nIf: return n->k.size() == 3 ? join(kindOf(n->k.at(1), s), kindOf(n->k.at(2), s)) : kUnknown;
        case nId: {
            if (m_nse) return kUnknown;
            Var *v = find(s, n->s);
            if (v) return v->kind == kNone && m_kindsReady ? kUnknown : v->kind;
            if (n->s == QLatin1String("T") || n->s == QLatin1String("F")) return kBool;
            if (n->s == QLatin1String("pi")) return kNumber;
            if (n->s == QLatin1String("letters") || n->s == QLatin1String("LETTERS") || n->s == QLatin1String("month.name") || n->s == QLatin1String("month.abb")) return kVector;
            if (isAppName(n->s, s)) return kObject;
            return kUnknown;
        }
        case nUnary: {
            const Kind k = kindOf(n->k.at(0), s);
            if (n->s == QLatin1String("!")) return k == kNone ? k : k == kBool || k == kNumber ? kBool : k == kVector ? kVector : kUnknown;
            return k == kNumber || k == kNone || k == kVector ? k : kUnknown;
        }
        case nInfix: {
            const Kind a = kindOf(n->k.at(0), s), b = kindOf(n->k.at(1), s);
            const QString &o = n->s;
            if (o == QLatin1String("&&") || o == QLatin1String("||")) return kBool;
            if (o == QLatin1String(":")) return kVector;
            if (o == QLatin1String("%in%")) return isSingle(a) ? kBool : a == kVector ? kVector : a == kNone ? kNone : kUnknown;
            if (a == kVector || b == kVector) return kVector;
            if (a == kNone || b == kNone) return kNone;
            if (o == QLatin1String("==") || o == QLatin1String("!=") || o == QLatin1String("<") || o == QLatin1String(">") || o == QLatin1String("<=") || o == QLatin1String(">="))
                return isSingle(a) && isSingle(b) ? kBool : kUnknown;
            if (o == QLatin1String("&") || o == QLatin1String("|")) return a == kBool && b == kBool ? kBool : kUnknown;
            if (o.startsWith('%') && o != QLatin1String("%%") && o != QLatin1String("%/%")) return kUnknown;
            return a == kNumber && b == kNumber ? kNumber : kUnknown;
        }
        case nDollar: {
            const Kind k = kindOf(n->k.at(0), s);
            if (k != kObject) return kUnknown;
            const QString p = n->s;
            static const QSet<QString> text = QSet<QString>() << "text" << "title" << "html" << "currentText" << "caption" << "name" << "type" << "subtitle" << "Text" << "Title" << "Caption";
            static const QSet<QString> flag = QSet<QString>() << "checked" << "enabled" << "visible" << "Checked" << "Enabled" << "Visible" << "running";
            static const QSet<QString> number = QSet<QString>() << "currentIndex" << "width" << "height" << "x" << "y" << "fontSize";
            static const QSet<QString> object = QSet<QString>() << "UsedRange" << "Rows" << "Columns" << "Cells" << "Font" << "ActiveSheet";
            if (object.contains(p)) return kObject;
            if (n->k.at(0)->t == nId && apiObjects().contains(n->k.at(0)->s)) return kUnknown;
            return text.contains(p) ? kText : flag.contains(p) ? kBool : number.contains(p) ? kNumber : kUnknown;
        }
        case nCall: return callKind(n, s);
        default: return kUnknown;
        }
    }

    Kind callKind(Node *n, Scope *s)
    {
        Node *f = n->k.at(0);
        if (f->t == nDollar) {
            const Node *o = f->k.at(0);
            if (kindOf(f->k.at(0), s) != kObject) return kUnknown;
            static const QSet<QString> yesNo = QSet<QString>() << "confirm" << "hasTable" << "isLoggedIn" << "hasRole" << "canOpen" << "login" << "loginWithFace" << "loginWithFingerprint" << "hasFace" << "hasFingerprint";
            static const QSet<QString> object = QSet<QString>() << "widget" << "createWidget" << "Worksheets" << "Sheets" << "Range" << "Cells" << "Offset" << "Resize" << "End" << "Rows" << "Columns";
            if (yesNo.contains(f->s)) return kBool;
            if (object.contains(f->s)) return kObject;
            if (f->s == QLatin1String("count") && o->t == nId && o->s == QLatin1String("db")) return kNumber;
            if (f->s == QLatin1String("tables") || f->s == QLatin1String("columns") || f->s == QLatin1String("sheets")) return kVector;
            return kUnknown;
        }
        if (f->t != nId) return kUnknown;
        const QString name = f->s;
        Var *v = findFunction(s, name);
        if (v && (v->functions > 0 || !builtins().contains(name))) return kUnknown;
        if (isRuntimeObjectCall(name) || name == QLatin1String("new.env")) return kObject;
        if (name == QLatin1String("missing")) return kBool;
        if (name == QLatin1String("nchar") && n->k.size() > 1) { const Kind a = kindOf(n->k.at(1), s); return a == kText ? kNumber : a == kNone ? kNone : kUnknown; }
        if (name == QLatin1String("c")) return n->k.size() == 1 ? kNone : kVector;
        if ((name == QLatin1String("as.numeric") || name == QLatin1String("as.integer")) && n->k.size() == 2) { const Kind a = kindOf(n->k.at(1), s); return a == kNumber || a == kNone ? a : kUnknown; }
        if (name == QLatin1String("rev") || name == QLatin1String("vector")) return kUnknown;
        if (name == QLatin1String("invisible") || name == QLatin1String("suppressWarnings") || name == QLatin1String("identity")) return n->k.size() > 1 ? kindOf(n->k.at(1), s) : kUnknown;
        if (name == QLatin1String("switch")) {
            Kind k = kNone;
            for (int i = 2; i < n->k.size(); ++i) if (n->k.at(i)) k = join(k, kindOf(n->k.at(i), s));
            const bool hasDefault = n->names.size() > 1 && n->names.last().isEmpty();
            return hasDefault ? k : kUnknown;
        }
        if (name == QLatin1String("ifelse") && n->k.size() == 4 && n->names.join(QString()).isEmpty())
            return isSingle(kindOf(n->k.at(1), s)) ? join(kindOf(n->k.at(2), s), kindOf(n->k.at(3), s)) : kUnknown;
        if (!builtins().contains(name)) return kUnknown;
        const char k = builtins().value(name).kind;
        switch (k) {
        case 'N': return kNumber;
        case 'S': return kText;
        case 'B': return kBool;
        case 'V': return kVector;
        case 'O': return kList;
        case 0: return kUnknown;
        default: break;
        }
        if (n->names.contains(QStringLiteral("collapse"))) return kText;
        bool vec = false;
        for (int i = 1; i < n->k.size(); ++i) {
            if (!n->k.at(i)) continue;
            const Kind a = kindOf(n->k.at(i), s);
            if (a == kNone) return kNone;
            if (a == kVector) vec = true;
            else if (!isSingle(a) || (k == 'n' && a != kNumber)) return kUnknown;
        }
        if (vec) return name == QLatin1String("sum") || name == QLatin1String("max") || name == QLatin1String("min") || name == QLatin1String("prod") ? kUnknown : kVector;
        return n->k.size() == 1 ? kUnknown : k == 'n' ? kNumber : k == 's' ? kText : kBool;
    }

    // ------------------------------------------------------------ functions that return nothing
    // The last value of an R function is its result. Functions that end with an action
    // (lbl$text <- "x", print(...)) and whose result nobody uses return nothing.
    void findVoid()
    {
        QSet<Node *> used;
        usedCalls(m_program, false, &used);
        for (int i = 0; i < m_calls.size(); ++i) if (used.contains(m_calls.at(i).first)) {
            Var *v = findFunction(m_calls.at(i).second, callName(m_calls.at(i).first));
            if (v && v->fn) m_usedFunctions.insert(v->fn);
        }
        for (int i = 0; i < m_reads.size(); ++i) { Var *v = find(m_reads.at(i).second, m_reads.at(i).first->s); if (v && v->fn) m_usedFunctions.insert(v->fn); }
        for (int round = 0; round < 6; ++round) foreach (Scope *s, m_scopes) {
            if (!s->node || s->isVoid) continue;
            Var *v = 0;
            QString name;
            for (Scope *p = s->parent; p && !v; p = p->parent) foreach (const QString &n, p->order) if (p->vars.value(n)->fn == s->node) { v = p->vars.value(n); name = n; }
            if (!v) continue;                                       // function(x) ... given to sapply(): the result counts
            if (m_usedFunctions.contains(s->node) || returnsValue(s->node->k.at(0))) continue;
            if (isHandler(name) || endsInAction(s->node->k.at(0), s)) s->isVoid = true;
        }
    }
    static void usedCalls(Node *n, bool value, QSet<Node *> *out)
    {
        if (!n) return;
        if (n->t == nCall && value) out->insert(n);
        switch (n->t) {
        case nBlock: for (int i = 0; i < n->k.size(); ++i) usedCalls(n->k.at(i), value && i + 1 == n->k.size(), out); return;
        case nIf: usedCalls(n->k.at(0), true, out); for (int i = 1; i < n->k.size(); ++i) usedCalls(n->k.at(i), value, out); return;
        case nFor: case nWhile: usedCalls(n->k.at(0), true, out); usedCalls(n->k.at(1), false, out); return;
        case nRepeat: usedCalls(n->k.at(0), false, out); return;
        case nFunc: for (int i = 1; i < n->k.size(); ++i) usedCalls(n->k.at(i), true, out); usedCalls(n->k.at(0), false, out); return;
        case nCall: {
            const QString name = callName(n);
            const bool pass = name == QLatin1String("tryCatch") || name == QLatin1String("try") || name == QLatin1String("invisible") || name == QLatin1String("suppressWarnings") || name == QLatin1String("switch");
            if (n->k.at(0)->t != nId) usedCalls(n->k.at(0), true, out);
            for (int i = 1; i < n->k.size(); ++i) usedCalls(n->k.at(i), !pass || (name == QLatin1String("switch") && i == 1) || value, out);
            return;
        }
        default: foreach (Node *c, n->k) usedCalls(c, true, out);
        }
    }
    static bool returnsValue(const Node *n)
    {
        if (!n || n->t == nFunc) return false;
        if (isCallOf(n, "return")) return n->k.size() > 1 && n->k.at(1) && bareConst(n->k.at(1))->t != nNull && !isCallOf(n->k.at(1), "invisible");
        foreach (const Node *c, n->k) if (returnsValue(c)) return true;
        return false;
    }
    static const Node *bareConst(const Node *n) { while (n->t == nParen) n = n->k.at(0); return n; }
    bool endsInAction(Node *n, Scope *s)
    {
        if (!n) return true;
        switch (n->t) {
        case nBlock: return n->k.isEmpty() || endsInAction(n->k.last(), s);
        case nParen: return endsInAction(n->k.at(0), s);
        case nAssign: case nSuperAssign: case nFor: case nWhile: case nRepeat: case nNull: case nBreak: case nNext: return true;
        case nIf: return endsInAction(n->k.at(1), s) && (n->k.size() < 3 || endsInAction(n->k.at(2), s));
        case nCall: {
            Node *f = n->k.at(0);
            if (f->t == nDollar) return kindOf(f->k.at(0), s) == kObject && actionMethods().contains(f->s);
            const QString name = callName(n);
            if (name == QLatin1String("print") || name == QLatin1String("cat") || name == QLatin1String("message") || name == QLatin1String("warning") || name == QLatin1String("stop") ||
                name == QLatin1String("writeLines") || name == QLatin1String("set.seed") || name == QLatin1String("stopifnot")) return true;
            if (name == QLatin1String("invisible")) return true;
            if (name == QLatin1String("return")) return n->k.size() == 1 || endsInAction(n->k.at(1), s);
            if (name == QLatin1String("tryCatch") || name == QLatin1String("try") || name == QLatin1String("suppressWarnings")) {
                for (int i = 1; i < n->k.size(); ++i) {
                    if (n->names.at(i - 1) == QLatin1String("finally") || n->names.at(i - 1) == QLatin1String("silent")) continue;
                    if (n->k.at(i) && !endsInAction(n->k.at(i)->t == nFunc ? n->k.at(i)->k.at(0) : n->k.at(i), s)) return false;
                }
                return true;
            }
            if (name == QLatin1String("switch")) { for (int i = 2; i < n->k.size(); ++i) if (n->k.at(i) && !endsInAction(n->k.at(i), s)) return false; return true; }
            Var *v = findFunction(s, name);
            if (v && v->fn) return m_scopeOf.value(v->fn)->isVoid;
            if (!v && !builtins().contains(name)) return isHandler(name);
            return false;
        }
        default: return false;
        }
    }

    // ------------------------------------------------------------ 3. expressions
    struct Code {
        QString s;
        int p;
        Code(const QString &t = QString(), int prec = pCall) : s(t), p(prec) {}
    };
    static QString paren(const Code &c, int min) { return c.p < min ? '(' + c.s + ')' : c.s; }
    QString ex(Node *n, int min = pAssign) { return paren(expr(n), min); }
    QString argText(Node *n) { return n ? mark(n->line) + ex(n) : QStringLiteral("undefined"); }
    Kind kind(Node *n) { return kindOf(n, m_scope); }

    static bool needsStatement(Node *n, bool top = true)
    {
        n = bare(n);
        if (!n) return false;
        switch (n->t) {
        case nBlock: return n->k.size() != 1 || needsStatement(n->k.at(0), top);
        case nFor: case nWhile: case nRepeat: case nBreak: case nNext: return true;
        case nIf: return n->k.size() < 3 || needsStatement(n->k.at(1), false) || needsStatement(n->k.at(2), false) || n->k.at(1)->t == nBlock || n->k.at(2)->t == nBlock;
        case nCall: {
            const QString f = callName(n);
            return f == QLatin1String("return") || f == QLatin1String("stop") || f == QLatin1String("tryCatch") || f == QLatin1String("try") || f == QLatin1String("switch") ||
                   (f == QLatin1String("invisible") && n->k.size() == 1);
        }
        default: return false;
        }
    }

    // a statement in the middle of an expression becomes a function that is called at once
    Code wrapped(Node *n)
    {
        if (containsReturn(n)) throw RError(n->line, QStringLiteral("return() cannot be used in the middle of an expression here: assign the value first"));
        ++m_iife;
        const int loop = m_loop;
        m_loop = 0;
        const QString body = stmt(n, Sink(Sink::Return));
        m_loop = loop;
        --m_iife;
        return Code(QStringLiteral("(function () { ") + body + QStringLiteral(" })()"));
    }

    Code expr(Node *n)
    {
        switch (n->t) {
        case nNum: return Code(n->s);
        case nStr: return Code(quoteJs(n->s));
        case nBool: return Code(n->s);
        case nNull: return Code(QStringLiteral("undefined"));
        case nNA: return Code(QStringLiteral("null"));
        case nInf: return Code(QStringLiteral("Infinity"));
        case nNaN: return Code(QStringLiteral("NaN"));
        case nParen: { const Code c = expr(n->k.at(0)); return c.p >= pCall ? c : Code('(' + c.s + ')'); }
        case nId: return identifier(n);
        case nUnary: return unary(n);
        case nInfix: return infix(n);
        case nFunc: return Code(function(n, QString()));
        case nAssign: case nSuperAssign: return Code(assignText(n, true), pAssign);
        case nCall: return needsStatement(n) ? wrapped(n) : call(n);
        case nIndex1: case nIndex2: return index(n);
        case nDollar: {
            Node *o = n->k.at(0);
            if (kind(o) == kObject) return Code(ex(o, pCall) + member(n->s));
            return Code(QStringLiteral("__R.get(%1, %2)").arg(ex(o), quoteJs(n->s)));
        }
        case nBlock:
            if (!needsStatement(n)) return expr(n->k.at(0));
            return wrapped(n);
        case nIf:
            if (needsStatement(n)) return wrapped(n);
            return Code(paren(Code(test(n->k.at(0), pOr)), pAssign) + QStringLiteral(" ? ") + mark(n->k.at(1)->line) + ex(n->k.at(1), pCond) + QStringLiteral(" : ") + mark(n->k.at(2)->line) + ex(n->k.at(2), pCond), pCond);
        case nFor: case nWhile: case nRepeat: return wrapped(n);
        case nBreak: case nNext: throw RError(n->line, QStringLiteral("break and next need a line of their own"));
        case nFormula: {
            QStringList l, r;
            formulaNames(n->k.at(0), &l);
            formulaNames(n->k.at(1), &r);
            return Code(QStringLiteral("__R.formula([%1], [%2])").arg(l.join(QStringLiteral(", ")), r.join(QStringLiteral(", "))));
        }
        }
        return Code();
    }
    static QString member(const QString &name)
    {
        static const QRegularExpression re(QStringLiteral("^[A-Za-z_$][\\w$]*$"));
        return re.match(name).hasMatch() ? '.' + name : '[' + quoteJs(name) + ']';
    }
    static void formulaNames(Node *n, QStringList *out)
    {
        n = bare(n);
        if (!n) return;
        if (n->t == nId) *out << quoteJs(n->s);
        else if (n->t == nInfix && (n->s == QLatin1String("+") || n->s == QLatin1String("*"))) { formulaNames(n->k.at(0), out); formulaNames(n->k.at(1), out); }
        else if (isCallOf(n, "cbind")) for (int i = 1; i < n->k.size(); ++i) formulaNames(n->k.at(i), out);
        else throw RError(n->line, QStringLiteral("only column names joined with + can be used in a formula"));
    }

    QString plainName(const QString &name)
    {
        Var *v = find(m_scope, name);
        if (v) return v->js;
        return isAppName(name, m_scope) ? name : jsName(name);
    }
    Code identifier(Node *n)
    {
        const QString &name = n->s;
        if (name == QLatin1String("...")) return Code(QStringLiteral("__dots"));
        Var *v = find(m_scope, name);
        QString s;
        if (v) s = v->js;
        else if (name == QLatin1String("T")) return Code(QStringLiteral("true"));
        else if (name == QLatin1String("F")) return Code(QStringLiteral("false"));
        else if (name == QLatin1String("pi")) s = QStringLiteral("Math.PI");
        else if (name == QLatin1String("letters") || name == QLatin1String("LETTERS") || name == QLatin1String("month.name") || name == QLatin1String("month.abb")) s = QStringLiteral("RLang.") + QString(name).replace('.', '_');
        else if (isAppName(name, m_scope)) s = name;
        else if (builtins().contains(name)) s = QStringLiteral("RLang.") + QString(name).replace('.', '_');
        else if (!operatorFunction(name).isEmpty()) s = QStringLiteral("RLang.") + operatorFunction(name);
        else s = jsName(name);
        // subset(rows, price > 10): a column first, then a variable
        if (m_nse && !m_nseLocals.contains(name)) {
            if (!v && !builtins().contains(name) && !isAppName(name, m_scope) && name != QLatin1String("pi")) return Code(QStringLiteral("__R.get(__d, %1)").arg(quoteJs(name)));
            return Code(QStringLiteral("__R.nse(__d, %1, function () { return %2; })").arg(quoteJs(name), s));
        }
        return Code(s);
    }
    static QString operatorFunction(const QString &op)
    {
        static QHash<QString, QString> map;
        if (map.isEmpty()) {
            const char *const all[][2] = { { "+", "add" }, { "-", "minus" }, { "*", "mul" }, { "/", "div" }, { "^", "pow" }, { "%%", "mod" }, { "%/%", "idiv" }, { "==", "eq" }, { "!=", "ne" }, { "<", "lt" },
                                           { ">", "gt" }, { "<=", "le" }, { ">=", "ge" }, { "&", "and" }, { "|", "or" }, { "&&", "and" }, { "||", "or" }, { "!", "not" }, { "%in%", "isin" }, { "%||%", "coalesce" }, { ":", "colon" },
                                           { "[[", "el" }, { "[", "sub1" }, { "$", "get" } };
            for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) map.insert(QLatin1String(all[i][0]), QLatin1String(all[i][1]));
        }
        return map.value(op);
    }

    Code unary(Node *n)
    {
        Node *a = n->k.at(0);
        const Kind k = kind(a);
        if (n->s == QLatin1String("!")) {
            if (k == kBool || isCondition(a)) return Code('!' + paren(Code(test(a, pUnary)), pAssign), pUnary);
            return Code(QStringLiteral("%1.not(%2)").arg(lib(k), ex(a)));
        }
        if (k == kNumber) return n->s == QLatin1String("-") ? Code('-' + ex(a, pCall), pUnary) : expr(a);
        return Code(QStringLiteral("%1.%2(%3)").arg(lib(k), n->s == QLatin1String("-") ? QStringLiteral("neg") : QStringLiteral("pos"), ex(a)));
    }
    // vectors keep the name RLang in converted code, unknown values become plain operators there
    static QString lib(Kind a, Kind b = kUnknown) { return a == kVector || b == kVector || a == kList || b == kList ? QStringLiteral("RLang") : QStringLiteral("__R"); }
    static bool isCondition(Node *n)
    {
        n = bare(n);
        return n->t == nInfix && (n->s == QLatin1String("&&") || n->s == QLatin1String("||"));
    }

    Code infix(Node *n)
    {
        Node *a = n->k.at(0), *b = n->k.at(1);
        const QString &o = n->s;
        if (o == QLatin1String("&&") || o == QLatin1String("||")) {
            const int p = o == QLatin1String("&&") ? pAnd : pOr;
            return Code(test(a, p) + ' ' + o + ' ' + mark(b->line) + test(b, p + 1), p);
        }
        const Kind ka = kind(a), kb = kind(b);
        const bool numbers = ka == kNumber && kb == kNumber;
        if (numbers && (o == QLatin1String("+") || o == QLatin1String("-"))) return Code(ex(a, pAdd) + ' ' + o + ' ' + mark(b->line) + ex(b, pMul), pAdd);
        if (numbers && (o == QLatin1String("*") || o == QLatin1String("/"))) return Code(ex(a, pMul) + ' ' + o + ' ' + mark(b->line) + ex(b, pUnary), pMul);
        if (numbers && o == QLatin1String("^")) return Code(QStringLiteral("Math.pow(%1, %2)").arg(ex(a), ex(b)));
        const bool same = ka == kb && (ka == kNumber || ka == kText || ka == kBool);
        if (same && (o == QLatin1String("==") || o == QLatin1String("!="))) return Code(ex(a, pEq) + ' ' + o + '=' + ' ' + mark(b->line) + ex(b, pCmp), pEq);
        if (numbers && (o == QLatin1String("<") || o == QLatin1String(">") || o == QLatin1String("<=") || o == QLatin1String(">="))) return Code(ex(a, pCmp) + ' ' + o + ' ' + mark(b->line) + ex(b, pAdd), pCmp);
        if (ka == kBool && kb == kBool && (o == QLatin1String("&") || o == QLatin1String("|"))) {
            const int p = o == QLatin1String("&") ? pAnd : pOr;
            return Code(ex(a, p) + (p == pAnd ? QStringLiteral(" && ") : QStringLiteral(" || ")) + mark(b->line) + ex(b, p + 1), p);
        }
        const QString f = operatorFunction(o);
        if (f.isEmpty() || find(m_scope, o)) return Code(QStringLiteral("%1(%2, %3)").arg(plainName(o), ex(a), argText(b)));      // `%+%` <- function(a, b) ...
        QString l = lib(ka, kb);
        if (o == QLatin1String(":")) l = QStringLiteral("RLang");
        else if (o == QLatin1String("%in%")) l = ka == kVector ? QStringLiteral("RLang") : QStringLiteral("__R");
        return Code(QStringLiteral("%1.%2(%3, %4)").arg(l, f, ex(a), argText(b)));
    }

    // the condition of if and while, and the sides of && and ||
    QString test(Node *n, int min)
    {
        Node *b = bare(n);
        if (kind(b) == kBool || isCondition(b)) return ex(b, min);
        if (b->t == nUnary && b->s == QLatin1String("!")) { const Code c('!' + paren(Code(test(b->k.at(0), pUnary)), pAssign), pUnary); return paren(c, min); }
        return QStringLiteral("__R.test(") + ex(b) + ')';
    }

    Code index(Node *n)
    {
        Node *x = n->k.at(0);
        QList<Node *> args;
        QString drop;
        for (int i = 1; i < n->k.size(); ++i) {
            if (n->names.at(i - 1) == QLatin1String("drop")) drop = ex(n->k.at(i));
            else if (n->names.at(i - 1) != QLatin1String("exact")) args << n->k.at(i);
        }
        const QString base = ex(x);
        if (args.size() == 2) {
            if (!args.at(0) && !args.at(1)) return expr(x);
            if (args.at(0) && args.at(1) && kind(args.at(0)) == kNumber && !isNegative(args.at(0)) && isSingle(kind(args.at(1))) && drop.isEmpty())
                return Code(QStringLiteral("__R.cell(%1, %2, %3)").arg(base, ex(args.at(0)), ex(args.at(1))));
            QString s = QStringLiteral("RLang.sub2(%1, %2, %3").arg(base, argText(args.at(0)), argText(args.at(1)));
            if (!drop.isEmpty()) s += QStringLiteral(", ") + drop;
            return Code(s + ')');
        }
        if (args.size() > 2) throw RError(n->line, QStringLiteral("only x[i] and x[row, column] are supported"));
        if (args.isEmpty() || !args.at(0)) return expr(x);
        Node *i = args.at(0);
        const Kind k = kind(i);
        if (n->t == nIndex2) return Code(QStringLiteral("__R.%1(%2, %3)").arg(k == kNumber ? QStringLiteral("at") : k == kText ? QStringLiteral("key") : QStringLiteral("el"), base, ex(i)));
        if (!isNegative(i) && k == kNumber) return Code(QStringLiteral("__R.at1(%1, %2)").arg(base, ex(i)));
        return Code(QStringLiteral("RLang.sub1(%1, %2)").arg(base, ex(i)));
    }

    // ------------------------------------------------------------ calls
    static bool usesDots(Node *n) { for (int i = 1; i < n->k.size(); ++i) if (n->k.at(i) && n->k.at(i)->t == nId && n->k.at(i)->s == QLatin1String("...")) return true; return false; }
    QString argList(const QList<Node *> &nodes)
    {
        QStringList out;
        foreach (Node *a, nodes) out << argText(a);
        while (!out.isEmpty() && out.last() == QLatin1String("undefined") && !nodes.at(out.size() - 1)) out.removeLast();
        return out.join(QStringLiteral(", "));
    }
    QString nameList(Node *n)
    {
        QStringList out;
        for (int i = 1; i < n->k.size(); ++i) out << (n->k.at(i) && n->k.at(i)->t == nId && n->k.at(i)->s == QLatin1String("...") ? QStringLiteral("null") : quoteJs(n->names.at(i - 1)));
        return out.join(QStringLiteral(", "));
    }
    // puts named arguments in the place of their parameter; false when only the runtime can do that
    static bool reorder(const QStringList &formals, int dots, const QStringList &names, const QList<Node *> &vals, QList<Node *> *out, int line, const QString &fname)
    {
        QVector<Node *> slot(formals.size(), 0);
        QVector<bool> used(formals.size(), false), taken(vals.size(), false);
        for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < vals.size(); ++i) {
            if (names.at(i).isEmpty() || taken.at(i)) continue;
            int j = pass == 0 ? formals.indexOf(names.at(i)) : -1;
            if (pass == 1) for (int q = 0; q < formals.size() && (dots < 0 || q < dots) && j < 0; ++q) if (!used.at(q) && formals.at(q).startsWith(names.at(i))) j = q;
            if (j < 0 || used.at(j)) continue;
            if (dots >= 0 && j > dots) return false;
            slot[j] = vals.at(i);
            used[j] = true;
            taken[i] = true;
        }
        QList<Node *> rest;
        int j = 0;
        for (int i = 0; i < vals.size(); ++i) {
            if (taken.at(i)) continue;
            if (!names.at(i).isEmpty()) {
                if (dots >= 0) return false;
                throw RError(line, QStringLiteral("%1() has no argument '%2' here (it has: %3)").arg(fname, names.at(i), formals.join(QStringLiteral(", "))));
            }
            const int end = dots < 0 ? formals.size() : dots;
            while (j < end && used.at(j)) ++j;
            if (j < end) { slot[j] = vals.at(i); used[j] = true; }
            else if (dots >= 0) rest << vals.at(i);
            else throw RError(line, QStringLiteral("too many arguments for %1(%2)").arg(fname, formals.join(QStringLiteral(", "))));
        }
        const int n = dots < 0 ? formals.size() : dots;
        for (int i = 0; i < n; ++i) *out << slot.at(i);
        *out << rest;
        if (rest.isEmpty()) while (!out->isEmpty() && !out->last()) out->removeLast();
        return true;
    }

    Code call(Node *n)
    {
        Node *f = n->k.at(0);
        QList<Node *> vals = n->k.mid(1);
        if (f->t == nDollar) return methodCall(n, f, vals);
        if (f->t != nId) {
            const QString fn = f->t == nFunc ? '(' + ex(f) + ')' : ex(f, pCall);
            if (usesDots(n)) return Code(QStringLiteral("__R.spread(%1, [%2], [%3])").arg(fn, argList(vals), nameList(n)));
            return Code(fn + '(' + argList(vals) + ')');
        }
        const QString name = f->s;
        Var *v = findFunction(m_scope, name);
        const bool user = v && (v->functions > 0 || !builtins().contains(name));
        if (!user) {
            const Code special = specialCall(n, name, vals);
            if (!special.s.isEmpty()) return special;
            const QString hint = notAvailable(name);
            if (!hint.isEmpty() && !v) throw RError(n->line, QStringLiteral("%1() is not available in the app: %2").arg(name, hint));
        }
        const bool builtin = !user && builtins().contains(name);
        const bool named = !n->names.join(QString()).isEmpty();
        if (builtin) {
            const Builtin &b = *builtins().constFind(name);
            const QString js = QString(name).replace('.', '_');
            if (usesDots(n)) return Code(QStringLiteral("__R.spread(%1, [%2], [%3])").arg(quoteJs(js), argList(vals), nameList(n)));
            QList<Node *> placed;
            if (!named && b.dots < 0 && vals.size() > b.formals.size()) throw RError(n->line, QStringLiteral("too many arguments for %1(%2)").arg(name, b.formals.join(QStringLiteral(", "))));
            // round(x, digits = 2) is round(x, 2); names stay where an argument in between is missing
            const bool inOrder = !named || (reorder(b.formals, b.dots, n->names, vals, &placed, n->line, name) && !placed.contains(0));
            if (inOrder) return Code(QStringLiteral("RLang.%1(%2)").arg(js, argList(named ? placed : vals)));
            return Code(QStringLiteral("RLang.call(%1, [%2], [%3])").arg(quoteJs(js), argList(vals), nameList(n)));
        }
        const QString js = v ? v->js : plainName(name);
        if (usesDots(n)) return Code(QStringLiteral("__R.spread(%1, [%2], [%3])").arg(js, argList(vals), nameList(n)));
        const int dots = v && v->fn ? v->fn->names.indexOf(QStringLiteral("...")) : -1;
        if (named) {
            QList<Node *> placed;
            if (v && v->fn && dots < 0 && reorder(v->fn->names, dots, n->names, vals, &placed, n->line, name)) return Code(js + '(' + argList(placed) + ')');
            return Code(QStringLiteral("__R.callf(%1, [%2], [%3])").arg(js, argList(vals), nameList(n)));
        }
        return Code(js + '(' + argList(vals) + ')');
    }

    Code methodCall(Node *n, Node *f, const QList<Node *> &vals)
    {
        Node *o = f->k.at(0);
        const bool object = kind(o) == kObject;
        // db$insert("customers", name = "Ann", city = "Rome"): the named arguments are the values
        const bool record = object && o->t == nId && ((o->s == QLatin1String("db") && (f->s == QLatin1String("insert") || f->s == QLatin1String("update"))) ||
                                                      (o->s == QLatin1String("app") && f->s == QLatin1String("createWidget")));
        QStringList args, pairs;
        for (int i = 0; i < vals.size(); ++i) {
            Node *a = vals.at(i);
            const QString name = n->names.at(i);
            if (record && !name.isEmpty() && a && name != QLatin1String("where") && name != QLatin1String("params") && name != QLatin1String("values") && name != QLatin1String("table")) {
                pairs << quoteJs(name) + QStringLiteral(", ") + mark(a->line) + value(a);
                if (pairs.size() == 1) args << QString();
                continue;
            }
            args << (a ? mark(a->line) + (object ? value(a) : ex(a)) : QStringLiteral("undefined"));
        }
        const QString rec = QStringLiteral("mapOf(") + pairs.join(QStringLiteral(", ")) + ')';
        for (int i = 0; i < args.size(); ++i) if (args.at(i).isEmpty()) args[i] = rec;
        if (object) return Code(ex(o, pCall) + member(f->s) + '(' + args.join(QStringLiteral(", ")) + ')');
        return Code(QStringLiteral("__R.callm(%1, %2, [%3])").arg(ex(o), quoteJs(f->s), args.join(QStringLiteral(", "))));
    }
    // a value for a widget or the app: a vector of one element is the element
    QString value(Node *n)
    {
        Node *b = bare(n);
        const Kind k = kind(b);
        if (isSingle(k) || k == kList || k == kVector || k == kObject || b->t == nNull || b->t == nNA || b->t == nFunc) return ex(b);
        return QStringLiteral("__R.v(") + ex(b) + ')';
    }

    static bool sameSingles(const QList<Kind> &k)
    {
        for (int i = 0; i < k.size(); ++i) if (!isSingle(k.at(i)) || k.at(i) != k.at(0)) return false;
        return true;
    }

    Code specialCall(Node *n, const QString &name, const QList<Node *> &vals)
    {
        const bool named = !n->names.join(QString()).isEmpty();
        if (name == QLatin1String("c") && !named && !usesDots(n)) {
            if (vals.isEmpty()) return Code(QStringLiteral("undefined"));
            QList<Kind> k;
            foreach (Node *a, vals) k << kind(a);
            if (sameSingles(k)) return Code('[' + argList(vals) + ']');
            if (k.contains(kVector) || k.contains(kList)) return Code(QStringLiteral("RLang.combine(") + argList(vals) + ')');
            return Code();
        }
        if (name == QLatin1String("list")) {
            if (vals.isEmpty()) return Code(QStringLiteral("RLang.list()"));
            if (n->names.contains(QString()) || usesDots(n)) return Code();
            QStringList out;
            for (int i = 0; i < vals.size(); ++i) out << mark(vals.at(i) ? vals.at(i)->line : n->line) + quoteJs(n->names.at(i)) + QStringLiteral(", ") + (vals.at(i) ? ex(vals.at(i)) : QStringLiteral("undefined"));
            return Code(QStringLiteral("mapOf(") + out.join(QStringLiteral(", ")) + ')');
        }
        if (name == QLatin1String("new.env")) return Code(QStringLiteral("__R.new_env()"));
        if (name == QLatin1String("missing") && vals.size() == 1) return Code(plainName(vals.at(0)->s) + QStringLiteral(" === undefined"), pEq);
        if (name == QLatin1String("Negate") && vals.size() == 1) return Code(QStringLiteral("__R.negate(%1)").arg(ex(vals.at(0))));
        if (name == QLatin1String("Sys.sleep")) return Code(QStringLiteral("app.processEvents()"));
        if (name == QLatin1String("nargs")) return Code(QStringLiteral("arguments.length"));
        if (name == QLatin1String("exists") && vals.size() == 1 && vals.at(0)->t == nStr) return Code(QStringLiteral("typeof %1 !== \"undefined\"").arg(plainName(vals.at(0)->s)), pEq);
        if (name == QLatin1String("quit") || name == QLatin1String("q")) return Code(QStringLiteral("app.quit()"));
        if (name == QLatin1String("withCallingHandlers")) throw RError(n->line, QStringLiteral("withCallingHandlers() is not supported: use tryCatch()"));
        if (name == QLatin1String("library") || name == QLatin1String("require") || name == QLatin1String("requireNamespace")) return Code(QStringLiteral("true"));
        if (name == QLatin1String("options") || name == QLatin1String("rm") || name == QLatin1String("gc") || name == QLatin1String("flush.console") || name == QLatin1String("Sys.setlocale")) return Code(QStringLiteral("undefined"));
        if ((name == QLatin1String("suppressWarnings") || name == QLatin1String("suppressMessages") || name == QLatin1String("suppressPackageStartupMessages") || name == QLatin1String("invisible") || name == QLatin1String("force")) && vals.size() == 1)
            return Code('(' + ex(vals.at(0)) + ')');
        if (name == QLatin1String("subset")) {
            Node *x = arg(n, QStringLiteral("x"), 0), *cond = arg(n, QStringLiteral("subset"), 1), *sel = arg(n, QStringLiteral("select"), 2);
            if (!x) throw RError(n->line, QStringLiteral("subset(rows, condition) expected"));
            QString s = QStringLiteral("RLang.subset(") + ex(x) + QStringLiteral(", ") + (cond ? columnFunction(cond) : QStringLiteral("undefined"));
            if (sel) s += QStringLiteral(", ") + columnNames(sel, ex(x));
            return Code(s + ')');
        }
        if (name == QLatin1String("with") && vals.size() == 2) return Code(QStringLiteral("RLang.with_(%1, %2)").arg(ex(vals.at(0)), columnFunction(vals.at(1))));
        if (name == QLatin1String("transform") && !vals.isEmpty()) {
            QStringList cols, fns;
            for (int i = 1; i < vals.size(); ++i) { cols << quoteJs(n->names.at(i)); fns << columnFunction(vals.at(i)); }
            return Code(QStringLiteral("RLang.transform(%1, [%2], [%3])").arg(ex(vals.at(0)), cols.join(QStringLiteral(", ")), fns.join(QStringLiteral(", "))));
        }
        return Code();
    }
    QString columnFunction(Node *n)
    {
        ++m_nse;
        const QString s = ex(n);
        --m_nse;
        return QStringLiteral("function (__d) { return ") + s + QStringLiteral("; }");
    }
    QString columnNames(Node *n, const QString &table)
    {
        n = bare(n);
        if (n->t == nUnary && n->s == QLatin1String("-")) return QStringLiteral("RLang.setdiff(RLang.names(%1), %2)").arg(table, columnNames(n->k.at(0), table));
        if (n->t == nId || n->t == nStr) return '[' + quoteJs(n->s) + ']';
        if (!isCallOf(n, "c")) return ex(n);
        QStringList out;
        for (int i = 1; i < n->k.size(); ++i) {
            Node *c = bare(n->k.at(i));
            if (c->t != nId && c->t != nStr) throw RError(n->line, QStringLiteral("select = c(...) needs the names of columns"));
            out << quoteJs(c->s);
        }
        return '[' + out.join(QStringLiteral(", ")) + ']';
    }

    // ------------------------------------------------------------ functions
    QString predeclared(Scope *s)
    {
        QStringList out;
        foreach (const QString &name, s->order) { Var *v = s->vars.value(name); if (v->shadow) out << v->js + QStringLiteral(" = ") + v->init; else if (v->predeclare) out << v->js; }
        return out.isEmpty() ? QString() : QStringLiteral("var ") + out.join(QStringLiteral(", ")) + QStringLiteral("; ");
    }
    QString function(Node *n, const QString &name)
    {
        Scope *s = m_scopeOf.value(n), *outer = m_scope;
        const int iife = m_iife, loop = m_loop, nse = m_nse;
        QSet<QString> locals = m_nseLocals;
        foreach (const QString &p, n->names) m_nseLocals.insert(p);
        m_scope = s;
        m_iife = m_loop = 0;
        QStringList params;
        QString head;
        const int dots = n->names.indexOf(QStringLiteral("..."));
        for (int i = 0; i < n->names.size(); ++i) {
            if (i == dots) continue;
            const QString js = s->vars.value(n->names.at(i))->js;
            Node *def = n->k.at(i + 1);
            if (dots < 0 || i < dots) params << js;
            else head += QStringLiteral("var %1 = __dots.__named[%2]; ").arg(js, quoteJs(n->names.at(i)));
            if (def && bare(def)->t != nNull) head += QStringLiteral("if (%1 === undefined) %1 = %2; ").arg(js, ex(def));
        }
        if (dots >= 0) head.prepend(QStringLiteral("var __dots = __R.dots(arguments, %1); ").arg(dots));
        Node *body = n->k.at(0);
        const Sink sink(s->isVoid ? Sink::None : Sink::Return);
        QString text;
        if (body->t == nBlock) text = block(body, sink);
        else text = mark(body->line) + stmt(body, sink);
        const QString pre = predeclared(s);
        m_scope = outer;
        m_iife = iife; m_loop = loop; m_nse = nse;
        m_nseLocals = locals;
        return QStringLiteral("function %1(%2) { %3%4%5%6}").arg(name, params.join(QStringLiteral(", ")), head, pre, text, body->t == nBlock ? mark(body->endLine) : QStringLiteral(" "));
    }

    // ------------------------------------------------------------ 4. statements
    QString block(Node *b, const Sink &sink)
    {
        QString out;
        for (int i = 0; i < b->k.size(); ++i) out += mark(b->k.at(i)->line) + stmt(b->k.at(i), i + 1 == b->k.size() ? sink : Sink()) + ' ';
        if (b->k.isEmpty() && sink.mode == Sink::Assign) out = sink.prefix + QStringLiteral("undefined; ");
        return out;
    }
    QString braces(Node *n, const Sink &sink)
    {
        if (n->t == nBlock) return QStringLiteral("{ ") + block(n, sink) + mark(n->endLine) + '}';
        return QStringLiteral("{ ") + mark(n->line) + stmt(n, sink) + QStringLiteral(" }");
    }
    QString give(const QString &e, const Sink &sink)
    {
        if (sink.mode == Sink::Return) return QStringLiteral("return ") + e + ';';
        if (sink.mode == Sink::Assign) return sink.prefix + e + ';';
        return e + ';';
    }

    QString stmt(Node *n, const Sink &sink)
    {
        switch (n->t) {
        case nParen: if (needsStatement(n->k.at(0))) return stmt(n->k.at(0), sink); break;
        case nBlock: return block(n, sink);
        case nNum: case nStr: case nBool: case nNull: case nNA: case nInf: case nNaN: case nId:
            if (sink.mode == Sink::None && (m_scope->node || n->t == nNull)) return QString();
            break;
        case nIf: {
            QString s = QStringLiteral("if (") + test(n->k.at(0), pAssign) + QStringLiteral(") ") + braces(n->k.at(1), sink);
            if (n->k.size() == 3) {
                s += ' ' + mark(n->endLine) + QStringLiteral("else ");
                if (n->k.at(2)->t == nIf) s += stmt(n->k.at(2), sink);
                else s += braces(n->k.at(2), sink);
            } else if (sink.mode == Sink::Assign) s += QStringLiteral(" else { ") + sink.prefix + QStringLiteral("undefined; }");
            return s;
        }
        case nFor: return afterLoop(forLoop(n), sink);
        case nWhile: {
            ++m_loop;
            const QString s = QStringLiteral("while (") + test(n->k.at(0), pAssign) + QStringLiteral(") ") + braces(n->k.at(1), Sink());
            --m_loop;
            return afterLoop(s, sink);
        }
        case nRepeat: {
            ++m_loop;
            const QString s = QStringLiteral("while (true) ") + braces(n->k.at(0), Sink());
            --m_loop;
            return afterLoop(s, sink);
        }
        case nBreak: case nNext:
            if (!m_loop) throw RError(n->line, QStringLiteral("%1 is only possible inside a loop").arg(n->t == nBreak ? QStringLiteral("break") : QStringLiteral("next")));
            return n->t == nBreak ? QStringLiteral("break;") : QStringLiteral("continue;");
        case nAssign: case nSuperAssign: {
            QString s = assignStatement(n);
            if (sink.mode != Sink::None) {
                Node *t = n->k.at(0);
                if (t->t == nId || t->t == nStr) s += ' ' + give(n->t == nAssign ? plainName(t->s) : outerName(t->s), sink);
                else if (isSingle(kind(n->k.at(1))) || bare(n->k.at(1))->t == nId) s += ' ' + give(ex(n->k.at(1)), sink);
                else if (sink.mode == Sink::Assign) s += ' ' + give(QStringLiteral("undefined"), sink);
            }
            return s;
        }
        case nCall: {
            const QString s = callStatement(n, sink);
            if (!s.isNull()) return s;
            break;
        }
        default: break;
        }
        return give(ex(n), sink);
    }
    static QString afterLoop(const QString &s, const Sink &sink) { return sink.mode == Sink::Assign ? s + ' ' + sink.prefix + QStringLiteral("undefined;") : s; }

    // ---- loops
    struct Range { QString from, to, step; Range() {} };
    static bool isWhole(const Node *n)
    {
        while (n->t == nParen || (n->t == nUnary && n->s == QLatin1String("-"))) n = n->k.at(0);
        return n->t == nNum && !n->s.contains('.') && !n->s.contains('e', Qt::CaseInsensitive);
    }
    // values that count from ... to: the loop needs no vector. With range = 0 strings only the answer matters.
    bool counting(Node *seq, Scope *s, Range *r)
    {
        seq = bare(seq);
        const bool write = m_kindsReady;
        const QString one = QStringLiteral("1");
        if (seq->t == nInfix && seq->s == QLatin1String(":")) {
            Node *a = seq->k.at(0), *b = seq->k.at(1);
            const Kind ka = kindOf(a, s), kb = kindOf(b, s);
            if (ka == kVector || kb == kVector || ka == kText || kb == kText) return false;
            if (!write) return true;
            r->from = ka == kNumber ? ex(a) : QStringLiteral("__R.n(") + ex(a) + ')';
            r->to = kb == kNumber ? ex(b) : QStringLiteral("__R.n(") + ex(b) + ')';
            bool okA, okB;
            const double x = literal(a, &okA), y = literal(b, &okB);
            if (okA && okB) r->step = x <= y ? one : QStringLiteral("-1");
            else r->step = QStringLiteral("__R.dir(%1, %2)").arg(r->from, r->to);
            return true;
        }
        // seq_len(n) - 1: from 0, the loops of the other languages
        if (seq->t == nInfix && seq->s == QLatin1String("-") && bare(seq->k.at(1))->t == nNum && bare(seq->k.at(1))->s == QLatin1String("1") &&
            (isCallOf(bare(seq->k.at(0)), "seq_len") || isCallOf(bare(seq->k.at(0)), "seq_along"))) {
            Range in;
            if (!counting(seq->k.at(0), s, &in)) return false;
            if (!write) return true;
            static const QRegularExpression simple(QStringLiteral("^[\\w.$]+(\\([^()]*\\))?$"));
            r->from = QStringLiteral("0");
            r->to = (simple.match(in.to).hasMatch() ? in.to : '(' + in.to + ')') + QStringLiteral(" - 1");
            r->step = one;
            return true;
        }
        if (seq->t != nCall || seq->k.at(0)->t != nId) return false;
        const QString f = seq->k.at(0)->s;
        if (find(s, f) && find(s, f)->functions) return false;
        if ((f == QLatin1String("seq_len") || f == QLatin1String("seq_along")) && seq->k.size() == 2 && seq->k.at(1)) {
            if (!write) return true;
            Node *a = seq->k.at(1);
            r->from = r->step = one;
            r->to = f == QLatin1String("seq_along") ? QStringLiteral("RLang.length(") + ex(a) + ')' : kindOf(a, s) == kNumber ? ex(a) : QStringLiteral("__R.n(") + ex(a) + ')';
            return true;
        }
        if (f == QLatin1String("rev") && seq->k.size() == 2 && seq->k.at(1)) {
            Range in;
            Node *a = bare(seq->k.at(1));
            if (!counting(a, s, &in)) return false;
            if (!write) return true;
            if (in.step != one) return false;
            r->from = in.to; r->to = in.from; r->step = QStringLiteral("-1");
            return true;
        }
        if (f == QLatin1String("seq") && seq->k.size() == 4) {
            Node *a = arg(seq, QStringLiteral("from"), 0), *b = arg(seq, QStringLiteral("to"), 1), *by = arg(seq, QStringLiteral("by"), 2);
            if (!a || !b || !by || !isWhole(by) || kindOf(a, s) != kNumber || !wholeValue(a, s) || kindOf(b, s) != kNumber) return false;
            if (!write) return true;
            r->from = ex(a); r->to = ex(b); r->step = ex(by);
            return true;
        }
        return false;
    }
    static bool wholeValue(Node *n, Scope *) { return isWhole(n) || isCallOf(n, "nrow") || isCallOf(n, "length"); }
    static double literal(Node *n, bool *ok)
    {
        n = bare(n);
        *ok = false;
        if (n->t == nNum) return n->s.toDouble(ok);
        if (n->t == nUnary && n->s == QLatin1String("-") && bare(n->k.at(0))->t == nNum) return -bare(n->k.at(0))->s.toDouble(ok);
        return 0;
    }
    static bool writes(const Node *n, const QString &name)
    {
        if (!n) return false;
        if (n->t == nAssign && (n->k.at(0)->t == nId || n->k.at(0)->t == nStr) && n->k.at(0)->s == name) return true;
        if (n->t == nFor && n->s == name) return true;
        foreach (const Node *c, n->k) if (writes(c, name)) return true;
        return false;
    }
    static int lastPos(const Node *n)
    {
        int p = n ? n->pos : 0;
        if (n) foreach (const Node *c, n->k) p = qMax(p, lastPos(c));
        return p;
    }
    // is the loop variable read after the loop (and not set again before)?
    bool readLater(Node *loop, Var *v)
    {
        const int end = lastPos(loop);
        int next = 0;
        for (int i = 0; i < v->values.size(); ++i) { const int p = v->values.at(i).first->pos; if (p > end && (!next || p < next)) next = p; }
        foreach (int p, v->reads) if (p > end && (!next || p < next)) return true;
        return false;
    }
    QString forLoop(Node *n)
    {
        Var *v = find(m_scope, n->s);
        const QString id = QString::number(++m_loops), var = v->shadow || v->predeclare || m_iife ? QString() : QStringLiteral("var ");
        if (m_iife) v->predeclare = true;
        v->declared = true;
        Range r;
        const QString name = v->js;
        QString head;
        if (counting(n->k.at(0), m_scope, &r) && !writes(n->k.at(1), n->s) && !readLater(n, v)) {
            const QString vars = QStringLiteral("%1 = %2, __e%3 = %4, __s%3 = %5").arg(name, r.from, id, r.to, r.step);
            head = QStringLiteral("for (%1%2; __s%3 >= 0 ? %4 <= __e%3 : %4 >= __e%3; %4 += __s%3) ").arg(QStringLiteral("var "), vars, id, name);
        } else {
            Node *seq = bare(n->k.at(0));
            QString items = ex(seq);
            if (!(isCallOf(seq, "c") && items.startsWith('['))) items = QStringLiteral("__R.items(") + items + ')';
            head = QStringLiteral("for (var %1, __it%2 = __iter(%3); (%1 = __it%2.next()) !== __END; ) ").arg(name, id, items);
            // after the loop the variable keeps the last value
            if (readLater(n, v) || !m_scope->node) {
                head = QStringLiteral("for (var __v%2, __it%2 = __iter(%3); (__v%2 = __it%2.next()) !== __END; ) ").arg(id, items);
                ++m_loop;
                QString body = braces(n->k.at(1), Sink());
                --m_loop;
                if (readLater(n, v)) return head + QStringLiteral("{ ") + var + name + QStringLiteral(" = __v") + id + ';' + body.mid(1);
                head = QStringLiteral("for (var %1, __it%2 = __iter(%3); (%1 = __it%2.next()) !== __END; ) ").arg(name, id, items);
                return head + body;
            }
        }
        ++m_loop;
        const QString body = braces(n->k.at(1), Sink());
        --m_loop;
        return head + body;
    }

    // ---- assignments
    QString outerName(const QString &name)
    {
        Var *v = find(m_scope->parent ? m_scope->parent : m_scope, name);
        return v ? v->js : jsName(name);
    }
    QString assignStatement(Node *n)
    {
        Node *t = n->k.at(0), *value = n->k.at(1);
        // a <- b <- 0
        Node *inner = bare(value);
        if ((inner->t == nAssign || inner->t == nSuperAssign) && inner->k.at(0)->t == nId) {
            const QString first = assignStatement(inner);
            Node *id = own(nId, inner->line, inner->k.at(0)->s);
            Node *copy = own(n->t, n->line, QString());
            copy->k << t << id;
            return first + ' ' + assignStatement(copy);
        }
        if ((t->t == nId || t->t == nStr) && n->t == nAssign) {
            Var *v = find(m_scope, t->s);
            if (m_topFunctions.contains(n) && v->fn == inner && v->writes == 1) {
                v->declared = true;
                // f(..., sep = "-") needs the argument names while the module still runs
                const bool now = inner->names.contains(QStringLiteral("..."));
                return function(inner, v->js) + (now ? formalsOf(v) : QString());
            }
            if (needsStatement(value)) {
                QString decl;
                if (!v->declared && !v->shadow) { if (m_iife) v->predeclare = true; else decl = QStringLiteral("var ") + v->js + QStringLiteral("; "); v->declared = true; }
                return decl + stmt(value, Sink(Sink::Assign, v->js + QStringLiteral(" = ")));
            }
        } else if (needsStatement(value) && (t->t == nId || t->t == nStr)) return stmt(value, Sink(Sink::Assign, outerName(t->s) + QStringLiteral(" = ")));
        return assignText(n, false) + ';';
    }
    QString initial(Node *value, Var *v)
    {
        Node *b = bare(value);
        const bool none = b->t == nNull || (isCallOf(b, "c") && b->k.size() == 1), list = isCallOf(b, "list") && b->k.size() == 1;
        if (list || none) {
            if (v && v->keyed && !v->pushed && list) return QStringLiteral("mapOf()");
            if (list || (v && v->pushed && !v->nullTested)) return QStringLiteral("[]");
        }
        return QString();
    }
    QString assignText(Node *n, bool inExpression)
    {
        Node *t = n->k.at(0), *value = n->k.at(1);
        const bool super = n->t == nSuperAssign;
        if (t->t == nId || t->t == nStr) {
            Var *v = super ? find(m_scope->parent ? m_scope->parent : m_scope, t->s) : find(m_scope, t->s);
            QString text = initial(value, v);
            Node *b = bare(value);
            if (text.isEmpty() && (isCallOf(b, "c") || isCallOf(b, "append")) && b->k.size() == 3 && refersFirst(b, t->s) && b->names.join(QString()).isEmpty() && b->k.at(2) && !find(m_scope, callName(b))) {
                const Kind k = kind(b->k.at(2));
                if (k != kVector && k != kList) text = QStringLiteral("__R.append1(%1, %2)").arg(plainName(t->s), ex(b->k.at(2)));
            }
            if (text.isEmpty()) text = ex(value);
            QString decl;
            if (!super && !v->declared && !v->shadow) {
                if (inExpression || m_iife) v->predeclare = true;
                else if (!v->predeclare) decl = QStringLiteral("var ");
                v->declared = true;
            }
            return decl + (super ? outerName(t->s) : v->js) + QStringLiteral(" = ") + text;
        }
        // widgets, sheets, environments
        Node *base = t->k.at(0);
        const bool result = bare(base)->t == nCall && bare(base)->k.at(0)->t == nDollar;     // ws$Cells(2, 1)$Value <- 5
        if (t->t == nDollar && (result || kind(base) == kObject)) return ex(base, pCall) + member(t->s) + QStringLiteral(" = ") + this->value(value);
        if (t->t == nIndex2 && t->k.size() == 2 && kind(base) == kObject) return ex(base, pCall) + '[' + ex(t->k.at(1)) + QStringLiteral("] = ") + this->value(value);
        return assignInto(t, ex(value), super, n->line);
    }
    // x$a[2] <- v  ->  x = setm(x, "a", setn(get(x, "a"), 2, v))
    QString assignInto(Node *t, const QString &v, bool super, int line)
    {
        if (t->t == nId || t->t == nStr) {
            const QString name = super ? outerName(t->s) : plainName(t->s);
            return name + QStringLiteral(" = ") + v;
        }
        if (t->t == nParen) return assignInto(t->k.at(0), v, super, line);
        if (t->t == nCall) {
            const QString f = callName(t);
            if (f == QLatin1String("rownames") || f == QLatin1String("row.names")) return assignInto(t->k.at(1), QStringLiteral("RLang.rownames_set(%1)").arg(read(t->k.at(1), super)), super, line);
            if (f != QLatin1String("names") && f != QLatin1String("colnames") && f != QLatin1String("levels"))
                throw RError(line, QStringLiteral("this cannot be on the left side of an assignment (%1)").arg(f.isEmpty() ? QStringLiteral("a function call") : f + QStringLiteral("()")));
            return assignInto(t->k.at(1), QStringLiteral("RLang.names_set(%1, %2)").arg(read(t->k.at(1), super), v), super, line);
        }
        Node *base = t->k.at(0);
        const QString x = read(base, super);
        if (t->t == nDollar) {
            if (kind(base) == kObject) return ex(base, pCall) + member(t->s) + QStringLiteral(" = ") + v;
            return assignInto(base, QStringLiteral("__R.setm(%1, %2, %3)").arg(x, quoteJs(t->s), v), super, line);
        }
        if (t->k.size() == 3) return assignInto(base, setCell(x, t->k.at(1), t->k.at(2), v), super, line);
        Node *i = t->k.at(1);
        if (!i) throw RError(line, QStringLiteral("x[] <- value is not supported: use x[seq_along(x)] <- value"));
        if (base->t == nId && isAppendIndex(i, base->s)) return assignInto(base, QStringLiteral("__R.push(%1, %2)").arg(x, v), super, line);
        const Kind k = kind(i);
        QString f = t->t == nIndex2 ? (k == kNumber ? QStringLiteral("__R.setn") : k == kText ? QStringLiteral("__R.setk") : QStringLiteral("__R.setel"))
                                    : (k == kNumber && !isNegative(i) ? QStringLiteral("__R.setn1") : k == kText ? QStringLiteral("__R.setk1")
                                       : QStringLiteral("RLang.seti"));
        return assignInto(base, QStringLiteral("%1(%2, %3, %4)").arg(f, x, ex(i), v), super, line);
    }
    QString setCell(const QString &x, Node *r, Node *c, const QString &v)
    {
        const bool cell = r && c && kind(r) == kNumber && !isNegative(r) && isSingle(kind(c));
        return QStringLiteral("%1(%2, %3, %4, %5)").arg(cell ? QStringLiteral("__R.setcell") : QStringLiteral("RLang.set2"), x, r ? ex(r) : QStringLiteral("undefined"), c ? ex(c) : QStringLiteral("undefined"), v);
    }
    QString read(Node *n, bool super)
    {
        if (super && n->t == nId) return outerName(n->s);
        if (super && n->t == nDollar) return QStringLiteral("__R.get(%1, %2)").arg(read(n->k.at(0), true), quoteJs(n->s));
        return ex(n);
    }

    // ---- calls that are statements. A null string: an ordinary call.
    QString callStatement(Node *n, const Sink &sink)
    {
        const QString name = callName(n);
        if (name.isEmpty()) return QString();
        Var *user = findFunction(m_scope, name);
        if (user && user->functions) return QString();
        const QString empty = QStringLiteral("");
        if (name == QLatin1String("return")) {
            if (m_iife || !m_scope->node) throw RError(n->line, m_scope->node ? QStringLiteral("return() cannot be used in the middle of an expression here: assign the value first")
                                                                              : QStringLiteral("return() is only possible inside a function"));
            if (n->k.size() < 2) return QStringLiteral("return;");
            Node *v = bare(n->k.at(1));
            if (m_scope->isVoid) {
                if (v->t == nNull || (isCallOf(v, "invisible") && (v->k.size() < 2 || bare(v->k.at(1))->t == nNull))) return QStringLiteral("return;");
                return stmt(v, Sink()) + QStringLiteral(" return;");
            }
            if (v->t == nNull) return QStringLiteral("return;");
            return stmt(v, Sink(Sink::Return));
        }
        if (name == QLatin1String("invisible")) {
            if (n->k.size() < 2) return sink.mode == Sink::None ? empty : give(QStringLiteral("undefined"), sink);
            return stmt(n->k.at(1), sink);
        }
        if (name == QLatin1String("suppressWarnings") || name == QLatin1String("suppressMessages") || name == QLatin1String("suppressPackageStartupMessages"))
            return n->k.size() > 1 ? stmt(n->k.at(1), sink) : empty;
        if (name == QLatin1String("library") || name == QLatin1String("require")) {
            Node *p = n->k.size() > 1 ? n->k.at(1) : 0;
            static const QStringList base = QStringList() << "stats" << "utils" << "methods" << "base" << "graphics" << "datasets" << "magrittr";
            if (p && !base.contains(p->s)) warnings << QStringLiteral("Line %1: R packages cannot be loaded in the app, %2(%3) is ignored").arg(n->line).arg(name, p->s);
            return sink.mode == Sink::None ? empty : give(QStringLiteral("true"), sink);
        }
        if ((name == QLatin1String("options") || name == QLatin1String("rm") || name == QLatin1String("gc")) && sink.mode == Sink::None) return empty;
        if (name == QLatin1String("stop")) {
            QList<Node *> parts;
            for (int i = 1; i < n->k.size(); ++i) if (n->names.at(i - 1) != QLatin1String("call.")) parts << n->k.at(i);
            if (parts.size() == 1 && kind(parts.at(0)) == kText) return QStringLiteral("throw new Error(") + ex(parts.at(0)) + QStringLiteral(");");
            if (parts.size() > 1) return QStringLiteral("throw new Error(RLang.paste0(") + argList(parts) + QStringLiteral("));");
            return QStringLiteral("RLang.stop(") + argList(parts) + QStringLiteral(");");
        }
        if (name == QLatin1String("switch")) return switchStatement(n, sink);
        if (name == QLatin1String("tryCatch")) return tryStatement(n, sink);
        if (name == QLatin1String("try")) {
            Node *e = arg(n, QStringLiteral("expr"), 0), *silent = arg(n, QStringLiteral("silent"), 1);
            const QString err = QStringLiteral("__R.tryError(__err, %1)").arg(silent ? ex(silent) : QStringLiteral("false"));
            return QStringLiteral("try ") + braces(e, sink) + QStringLiteral(" catch (__err) { ") + give(err, sink) + QStringLiteral(" }");
        }
        return QString();
    }

    static bool leavesLoop(const Node *n)
    {
        if (!n || n->t == nFunc || n->t == nFor || n->t == nWhile || n->t == nRepeat) return false;
        if (n->t == nBreak) return true;
        foreach (const Node *c, n->k) if (leavesLoop(c)) return true;
        return false;
    }
    QString switchStatement(Node *n, const Sink &sink)
    {
        if (n->k.size() < 2 || !n->k.at(1)) throw RError(n->line, QStringLiteral("switch(value, name = result, ...) expected"));
        const bool numbered = n->names.mid(1).join(QString()).isEmpty() && kind(n->k.at(1)) != kText;
        const QString what = kind(n->k.at(1)) == kText || kind(n->k.at(1)) == kNumber ? ex(n->k.at(1)) : QStringLiteral("__R.v(") + ex(n->k.at(1)) + ')';
        bool chain = false, def = false;
        for (int i = 2; i < n->k.size(); ++i) chain = chain || leavesLoop(n->k.at(i));
        QString out, pending;
        const QString tmp = QStringLiteral("__sw") + QString::number(++m_loops);
        out = chain ? QStringLiteral("var %1 = %2; ").arg(tmp, what) : QStringLiteral("switch (%1) { ").arg(what);
        QStringList tests;
        bool first = true;
        for (int i = 2; i < n->k.size(); ++i) {
            Node *body = n->k.at(i);
            const QString label = n->names.at(i - 1);
            const int line = body ? body->line : n->line;
            const bool isDefault = label.isEmpty() && !numbered;
            const QString caseValue = numbered ? QString::number(i - 1) : quoteJs(label);
            if (isDefault) def = true;
            if (chain) {
                if (!isDefault) tests << tmp + QStringLiteral(" === ") + caseValue;
                if (!body) continue;
                out += (first ? QString() : QStringLiteral(" else ")) + mark(line) + (isDefault ? QString() : QStringLiteral("if (%1) ").arg(tests.join(QStringLiteral(" || ")))) + braces(body, sink);
                first = false;
                tests.clear();
                continue;
            }
            out += mark(line) + (isDefault ? QStringLiteral("default: ") : QStringLiteral("case %1: ").arg(caseValue));
            if (!body) continue;
            if (body->t == nBlock) out += block(body, sink) + mark(body->endLine);
            else out += stmt(body, sink) + ' ';
            static const QRegularExpression leaves(QStringLiteral("^\\s*(return\\b|throw\\b)[^{}]*;\\s*$"));
            if (body->t == nBlock || !leaves.match(QString(out).section(isDefault ? QStringLiteral("default: ") : QStringLiteral("case %1: ").arg(caseValue), -1)).hasMatch()) out += QStringLiteral("break; ");
        }
        if (!def && sink.mode == Sink::Assign) out += chain ? QStringLiteral(" else { %1undefined; }").arg(sink.prefix) : QStringLiteral("default: %1undefined; ").arg(sink.prefix);
        return chain ? out : out + mark(n->endLine) + '}';
    }

    QString handler(Node *h, const QString &e, const Sink &sink)
    {
        if (h->t == nFunc && m_inlined.contains(h)) {
            if (!h->names.isEmpty()) find(m_scope, h->names.at(0))->js = e;
            if (h->k.at(0)->t == nBlock) return block(h->k.at(0), sink) + mark(h->k.at(0)->endLine);
            return mark(h->k.at(0)->line) + stmt(h->k.at(0), sink) + ' ';
        }
        const QString f = h->t == nFunc ? '(' + ex(h) + ')' : ex(h, pCall);
        return give(f + '(' + e + ')', sink) + ' ';
    }
    QString tryStatement(Node *n, const Sink &sink)
    {
        Node *body = 0, *error = 0, *warning = 0, *last = 0;
        for (int i = 1; i < n->k.size(); ++i) {
            const QString a = n->names.at(i - 1);
            if (a.isEmpty() || a == QLatin1String("expr")) body = n->k.at(i);
            else if (a == QLatin1String("error")) error = n->k.at(i);
            else if (a == QLatin1String("warning")) warning = n->k.at(i);
            else if (a == QLatin1String("condition")) { if (!error) error = n->k.at(i); if (!warning) warning = n->k.at(i); }
            else if (a == QLatin1String("finally")) last = n->k.at(i);
        }
        if (!body) return QStringLiteral("");
        if (!error && !warning && !last) return stmt(body, sink);
        Node *h = error ? error : warning;
        QString e = h && h->t == nFunc && !h->names.isEmpty() ? jsName(h->names.at(0)) : QStringLiteral("e");
        if (h && !(h->t == nFunc && m_inlined.contains(h))) e = QStringLiteral("__err");
        QString out;
        if (warning) out += QStringLiteral("__R.warn(1); ");
        out += QStringLiteral("try ") + braces(body, sink);
        if (h) {
            out += QStringLiteral(" catch (") + e + QStringLiteral(") { ");
            if (warning && error) out += QStringLiteral("if (__R.isWarning(%1)) { %2} else { %3}").arg(e, handler(warning, e, sink), handler(error, e, sink));
            else if (warning) out += QStringLiteral("if (!__R.isWarning(%1)) throw %1; ").arg(e) + handler(warning, e, sink);
            else out += handler(error, e, sink);
            out += '}';
        }
        if (last || warning) {
            QString f = warning ? QStringLiteral("__R.warn(-1); ") : QString();
            if (last) f += last->t == nBlock ? block(last, Sink()) + mark(last->endLine) : mark(last->line) + stmt(last, Sink()) + ' ';
            out += QStringLiteral(" finally { ") + f + '}';
        }
        return out;
    }

    Node *m_program;
    QSet<QString> m_known;
    Scope *m_scope, *m_module;
    QList<Scope *> m_scopes;
    QHash<Node *, Scope *> m_scopeOf;
    QSet<Node *> m_topFunctions, m_inlined, m_usedFunctions;
    QList<QPair<Node *, Scope *> > m_reads, m_calls, m_superWrites;
    QList<QPair<QString, Scope *> > m_catchNames, m_pushes;
    QList<MemberWrite> m_memberWrites;
    QList<QSharedPointer<Node> > m_owned;
    QHash<QString, QString> m_js;
    QSet<QString> m_jsUsed, m_nseLocals;
    QString m_formals;
    bool m_kindsReady = false;
    int m_iife, m_loop, m_nse;
    int m_loops = 0;
};

// Puts every statement on its line of the source and the comments back at the end of their lines.
QString layout(const QString &js, const QString &source, const QList<Comment> &comments)
{
    const QStringList src = source.split('\n');
    QHash<int, QString> notes;
    foreach (const Comment &c, comments) notes.insert(c.line, c.text);
    QStringList out;
    QString cur;
    auto indentOf = [&src](int line) {
        const QString &l = line >= 1 && line <= src.size() ? src.at(line - 1) : QString();
        int i = 0;
        while (i < l.size() && (l.at(i) == ' ' || l.at(i) == '\t')) ++i;
        return l.left(i);
    };
    auto finish = [&]() {
        const int line = out.size() + 1;
        while (cur.endsWith(' ')) cur.chop(1);
        if (notes.contains(line)) cur = (cur.trimmed().isEmpty() ? indentOf(line) : cur + ' ') + QStringLiteral("//") + notes.value(line);
        out << cur;
        cur.clear();
    };
    int i = 0;
    const int n = js.size();
    while (i < n) {
        const QChar c = js.at(i);
        if (c.unicode() != 0xE000) {
            cur += c;
            ++i;
            continue;
        }
        const int e = js.indexOf(QChar(0xE001), i);
        const int line = js.midRef(i + 1, e - i - 1).toInt();
        i = e + 1;
        if (out.size() + 1 < line) {
            while (out.size() + 1 < line) finish();
            cur = indentOf(line);
            while (i < n && js.at(i) == ' ') ++i;
        } else if (!cur.isEmpty() && (cur.endsWith(';') || cur.endsWith('}'))) cur += ' ';
    }
    while (out.size() < src.size()) finish();
    if (!cur.trimmed().isEmpty()) out << cur;
    return out.join('\n');
}

} // namespace

QStringList rFunctionList()
{
    QStringList out;
    for (size_t i = 0; i < sizeof(kBuiltins) / sizeof(kBuiltins[0]); ++i) out << QString(QLatin1String(kBuiltins[i])).section(':', 0, 0);
    return out;
}

Result fromR(const QString &code, const QStringList &knownNames)
{
    Result r;
    QString src = code;
    src.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    src.replace('\r', '\n');
    try {
        Lexer lexer(src);
        lexer.run();
        Parser parser(lexer.tokens);
        Node *program = parser.program();
        Visible::apply(program, parser);
        Generator g(program, knownNames);
        const QString js = g.run();
        r.warnings = g.warnings;
        r.js = layout(js, src, lexer.comments);
    } catch (const RError &e) {
        r.errors << QStringLiteral("Line %1: %2").arg(e.line).arg(e.text);
    }
    return r;
}

} // namespace Transpiler

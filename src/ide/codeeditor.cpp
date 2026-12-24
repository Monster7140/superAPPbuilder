#include "codeeditor.h"
#include "apicatalog.h"
#include "compat.h"
#include "snippets.h"
#include "theme.h"
#include "widgetregistry.h"

#include <algorithm>

#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDesktopWidget>
#include <QScreen>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSet>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

namespace {

enum Roles {
    KindRole = Qt::UserRole + 1,   // ApiCatalog::Kind
    DetailRole,                     // shown on the right of the row
    DocRole,                        // documentation panel (HTML)
    InsertRole,                     // member name / snippet body
    SignatureRole,                  // method signature
    MatchRole                       // positions of the typed characters in the label
};

const int kFoldWidth = 16;

QString esc(const QString &s) { return s.toHtmlEscaped(); }

bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == '_'; }

// VS Code like fuzzy match: the typed characters in order, the first one at the start of the
// label or of a word part (camelCase hump, after _ . :). Higher is better, -1 = no match.
int fuzzyScore(const QString &pattern, const QString &label, QList<int> *positions)
{
    if (positions) positions->clear();
    if (pattern.isEmpty()) return 0;
    if (label.startsWith(pattern, Qt::CaseInsensitive)) {
        if (positions) for (int i = 0; i < pattern.size(); ++i) *positions << i;
        int s = 1000 - label.size();
        if (label.startsWith(pattern)) s += 50;
        if (label.size() == pattern.size()) s += 100;
        return s;
    }
    int score = 500;
    int li = 0;
    for (int pi = 0; pi < pattern.size(); ++pi) {
        const QChar pc = pattern.at(pi).toLower();
        bool found = false;
        while (li < label.size()) {
            const QChar lc = label.at(li);
            const bool boundary = li == 0 || (lc.isUpper() && label.at(li - 1).isLower()) || label.at(li - 1) == '_'
                                  || label.at(li - 1) == '.' || label.at(li - 1) == ':' || label.at(li - 1) == '-';
            if (lc.toLower() == pc && (pi > 0 || boundary)) {
                if (positions) *positions << li;
                if (boundary) score += 10;
                ++li;
                found = true;
                break;
            }
            if (pi > 0) score -= 1;
            ++li;
        }
        if (!found) return -1;
    }
    return score - label.size();
}

QString kindLetter(int kind)
{
    switch (kind) {
    case ApiCatalog::Method: return QStringLiteral("m");
    case ApiCatalog::Function: return QStringLiteral("f");
    case ApiCatalog::Property: return QStringLiteral("p");
    case ApiCatalog::Object: return QStringLiteral("o");
    case ApiCatalog::Widget: return QStringLiteral("w");
    case ApiCatalog::Snippet: return QStringLiteral("{}");
    case ApiCatalog::Keyword: return QStringLiteral("k");
    case ApiCatalog::Table: return QStringLiteral("t");
    case ApiCatalog::Form: return QStringLiteral("F");
    default: return QStringLiteral("ab");
    }
}

QColor kindColor(int kind)
{
    switch (kind) {
    case ApiCatalog::Method: case ApiCatalog::Function: return Theme::color(QStringLiteral("kindMethod"));
    case ApiCatalog::Property: return Theme::color(QStringLiteral("kindProperty"));
    case ApiCatalog::Object: case ApiCatalog::Widget: case ApiCatalog::Form: return Theme::color(QStringLiteral("kindObject"));
    case ApiCatalog::Keyword: return Theme::color(QStringLiteral("kindKeyword"));
    case ApiCatalog::Table: return Theme::color(QStringLiteral("success"));
    default: return Theme::color(QStringLiteral("kindSnippet"));
    }
}

// One suggestion row: kind badge, label with the typed characters highlighted, detail on the right.
class CompletionDelegate : public QStyledItemDelegate {
public:
    explicit CompletionDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override
    {
        return QSize(360, QFontMetrics(opt.font).height() + 6);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        p->save();
        const bool sel = opt.state & QStyle::State_Selected;
        p->fillRect(opt.rect, sel ? Theme::color(QStringLiteral("accentSoft")) : Theme::color(QStringLiteral("surface")));
        if (sel) p->fillRect(QRect(opt.rect.left(), opt.rect.top(), 2, opt.rect.height()), Theme::color(QStringLiteral("accent")));
        const int kind = index.data(KindRole).toInt();
        QRect badge(opt.rect.left() + 6, opt.rect.top() + 3, 18, opt.rect.height() - 6);
        QColor kc = kindColor(kind);
        p->setRenderHint(QPainter::Antialiasing);
        QColor bg = kc;
        bg.setAlpha(40);
        p->setPen(Qt::NoPen);
        p->setBrush(bg);
        p->drawRoundedRect(badge, 3, 3);
        QFont small = opt.font;
        small.setPointSizeF(qMax(6.0, opt.font.pointSizeF() - 2));
        small.setBold(true);
        p->setFont(small);
        p->setPen(kc);
        p->drawText(badge, Qt::AlignCenter, kindLetter(kind));

        const QString label = index.data(Qt::DisplayRole).toString();
        const QVariantList match = index.data(MatchRole).toList();
        QSet<int> hit;
        foreach (const QVariant &v, match) hit.insert(v.toInt());
        QFont f = opt.font;
        QFont bold = f;
        bold.setBold(true);
        int x = badge.right() + 8;
        const int baseline = opt.rect.top() + (opt.rect.height() + QFontMetrics(f).ascent() - QFontMetrics(f).descent()) / 2;
        const QColor text = Theme::color(QStringLiteral("text"));
        const QColor matchColor = Theme::color(QStringLiteral("matchText"));
        for (int i = 0; i < label.size(); ++i) {
            const bool h = hit.contains(i);
            p->setFont(h ? bold : f);
            p->setPen(h ? matchColor : text);
            p->drawText(x, baseline, QString(label.at(i)));
            x += sgabTextWidth(QFontMetrics(h ? bold : f), QString(label.at(i)));
        }
        const QString detail = index.data(DetailRole).toString();
        if (!detail.isEmpty()) {
            p->setFont(f);
            p->setPen(Theme::color(QStringLiteral("muted")));
            QRect dr(x + 12, opt.rect.top(), opt.rect.right() - x - 18, opt.rect.height());
            if (dr.width() > 30)
                p->drawText(dr, Qt::AlignRight | Qt::AlignVCenter, QFontMetrics(f).elidedText(detail, Qt::ElideRight, dr.width()));
        }
        p->restore();
    }
};

}   // namespace

// The documentation panel shown beside the suggestion list (like VS Code's "Read more").
class CompletionDocPanel : public QFrame {
public:
    explicit CompletionDocPanel(QWidget *parent) : QFrame(parent, Qt::ToolTip | Qt::FramelessWindowHint)
    {
        setObjectName(QStringLiteral("sgabCompletionDoc"));
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFocusPolicy(Qt::NoFocus);
        QVBoxLayout *l = new QVBoxLayout(this);
        l->setContentsMargins(10, 8, 10, 8);
        m_label = new QLabel(this);
        m_label->setWordWrap(true);
        m_label->setTextFormat(Qt::RichText);
        m_label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        l->addWidget(m_label);
        setFixedWidth(340);
    }
    void setHtml(const QString &html)
    {
        setStyleSheet(QStringLiteral("QFrame#sgabCompletionDoc { background: %1; border: 1px solid %2; } QLabel { color: %3; background: transparent; }")
                          .arg(Theme::hex(QStringLiteral("surface")), Theme::hex(QStringLiteral("borderStrong")), Theme::hex(QStringLiteral("text"))));
        m_label->setText(html);
        adjustSize();
    }
    QString text() const { return m_label->text(); }
private:
    QLabel *m_label;
};

// Find / replace box at the top right of the editor (Ctrl+F, Ctrl+H).
class FindBar : public QFrame {
public:
    explicit FindBar(CodeEditor *editor) : QFrame(editor), m_editor(editor)
    {
        setObjectName(QStringLiteral("sgabFindBar"));
        setAutoFillBackground(true);
        QVBoxLayout *v = new QVBoxLayout(this);
        v->setContentsMargins(6, 4, 6, 4);
        v->setSpacing(3);
        QHBoxLayout *r1 = new QHBoxLayout;
        r1->setSpacing(2);
        m_toggle = button(QStringLiteral("›"), QApplication::translate("CodeEditor", "Toggle replace (Ctrl+H)"));
        m_find = new QLineEdit(this);
        m_find->setPlaceholderText(QApplication::translate("CodeEditor", "Find"));
        m_find->setMinimumWidth(180);
        m_case = button(QStringLiteral("Aa"), QApplication::translate("CodeEditor", "Match case"));
        m_case->setCheckable(true);
        m_word = button(QStringLiteral("ab"), QApplication::translate("CodeEditor", "Match whole word"));
        m_word->setCheckable(true);
        m_count = new QLabel(this);
        m_count->setMinimumWidth(sgabTextWidth(m_count->fontMetrics(), QStringLiteral("999 results ")));
        QToolButton *prev = button(QStringLiteral("↑"), QApplication::translate("CodeEditor", "Previous match (Shift+Enter)"));
        QToolButton *next = button(QStringLiteral("↓"), QApplication::translate("CodeEditor", "Next match (Enter)"));
        QToolButton *close = button(QStringLiteral("×"), QApplication::translate("CodeEditor", "Close (Escape)"));
        r1->addWidget(m_toggle);
        r1->addWidget(m_find, 1);
        r1->addWidget(m_case);
        r1->addWidget(m_word);
        r1->addWidget(m_count);
        r1->addWidget(prev);
        r1->addWidget(next);
        r1->addWidget(close);
        v->addLayout(r1);
        m_replaceRow = new QWidget(this);
        QHBoxLayout *r2 = new QHBoxLayout(m_replaceRow);
        r2->setContentsMargins(0, 0, 0, 0);
        r2->setSpacing(2);
        r2->addSpacing(m_toggle->sizeHint().width() + 2);
        m_replace = new QLineEdit(m_replaceRow);
        m_replace->setPlaceholderText(QApplication::translate("CodeEditor", "Replace"));
        QToolButton *one = button(QApplication::translate("CodeEditor", "Replace"), QApplication::translate("CodeEditor", "Replace this match"));
        QToolButton *all = button(QApplication::translate("CodeEditor", "All"), QApplication::translate("CodeEditor", "Replace all matches"));
        one->setParent(m_replaceRow);
        all->setParent(m_replaceRow);
        r2->addWidget(m_replace, 1);
        r2->addWidget(one);
        r2->addWidget(all);
        v->addWidget(m_replaceRow);
        m_replaceRow->hide();

        QObject::connect(m_find, &QLineEdit::textChanged, editor, [this]() { m_editor->highlightLines(); updateCount(); });
        QObject::connect(m_case, &QToolButton::toggled, editor, [this]() { m_editor->highlightLines(); updateCount(); });
        QObject::connect(m_word, &QToolButton::toggled, editor, [this]() { m_editor->highlightLines(); updateCount(); });
        QObject::connect(m_find, &QLineEdit::returnPressed, editor, [this]() { m_editor->findNext(QApplication::keyboardModifiers() & Qt::ShiftModifier); });
        QObject::connect(prev, &QToolButton::clicked, editor, [this]() { m_editor->findNext(true); });
        QObject::connect(next, &QToolButton::clicked, editor, [this]() { m_editor->findNext(false); });
        QObject::connect(close, &QToolButton::clicked, editor, [this]() { m_editor->hideFind(); });
        QObject::connect(m_toggle, &QToolButton::clicked, editor, [this]() { setReplaceVisible(!m_replaceRow->isVisible()); });
        QObject::connect(one, &QToolButton::clicked, editor, [this]() { replaceOne(); });
        QObject::connect(all, &QToolButton::clicked, editor, [this]() { m_editor->replaceAll(m_find->text(), m_replace->text()); });
        QObject::connect(m_replace, &QLineEdit::returnPressed, editor, [this]() { replaceOne(); });
        m_find->installEventFilter(editor);
        m_replace->installEventFilter(editor);
        applyTheme();
    }
    void applyTheme()
    {
        setStyleSheet(QStringLiteral("QFrame#sgabFindBar { background: %1; border: 1px solid %2; border-top: none; }"
                                     "QToolButton:checked { background: %3; border: 1px solid %4; }")
                          .arg(Theme::hex(QStringLiteral("surface")), Theme::hex(QStringLiteral("borderStrong")),
                               Theme::hex(QStringLiteral("accentSoft")), Theme::hex(QStringLiteral("accent"))));
    }
    void setReplaceVisible(bool on)
    {
        m_replaceRow->setVisible(on);
        m_toggle->setText(on ? QStringLiteral("⌄") : QStringLiteral("›"));
        adjustSize();
        place();
    }
    void place()
    {
        adjustSize();
        QRect vr = m_editor->viewport()->geometry();
        int w = qMin(qMax(sizeHint().width(), 380), qMax(200, vr.width() - 20));
        resize(w, sizeHint().height());
        move(vr.right() - w - 14, vr.top());
    }
    void updateCount()
    {
        if (m_find->text().isEmpty()) { m_count->setText(QApplication::translate("CodeEditor", "No results")); return; }
        const int n = m_editor->findMatchCount();
        if (!n) { m_count->setText(QApplication::translate("CodeEditor", "No results")); return; }
        int cur = 0;
        QList<QTextCursor> all = m_editor->findAll(m_find->text());
        QTextCursor c = m_editor->textCursor();
        for (int i = 0; i < all.size(); ++i)
            if (all.at(i).selectionStart() == c.selectionStart() && all.at(i).selectionEnd() == c.selectionEnd()) cur = i + 1;
        m_count->setText(cur ? QStringLiteral("%1 of %2").arg(cur).arg(n) : QApplication::translate("CodeEditor", "%1 results").arg(n));
    }
    void replaceOne()
    {
        QTextCursor c = m_editor->textCursor();
        if (c.hasSelection() && matches(c.selectedText())) c.insertText(m_replace->text());
        m_editor->findNext(false);
    }
    bool matches(const QString &s) const
    {
        return s.compare(m_find->text(), m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0;
    }
    QTextDocument::FindFlags flags() const
    {
        QTextDocument::FindFlags f;
        if (m_case->isChecked()) f |= QTextDocument::FindCaseSensitively;
        if (m_word->isChecked()) f |= QTextDocument::FindWholeWords;
        return f;
    }
    QLineEdit *m_find, *m_replace;
    QToolButton *m_case, *m_word, *m_toggle;
    QLabel *m_count;
    QWidget *m_replaceRow;
private:
    QToolButton *button(const QString &text, const QString &tip)
    {
        QToolButton *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        return b;
    }
    CodeEditor *m_editor;
};

// ---------------------------------------------------------------- highlighter

CodeHighlighter::CodeHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc)
{
    m_keyword.setFontWeight(QFont::Bold);
    m_api.setFontWeight(QFont::Bold);
    m_comment.setFontItalic(true);
    m_comment.setProperty(TokenProperty, (int)CommentToken);
    m_string.setProperty(TokenProperty, (int)StringToken);
    m_lang = QStringLiteral("javascript");
    applyTheme();
}

void CodeHighlighter::applyTheme()
{
    m_keyword.setForeground(Theme::color(QStringLiteral("kw")));
    m_api.setForeground(Theme::color(QStringLiteral("api")));
    m_function.setForeground(Theme::color(QStringLiteral("fn")));
    m_string.setForeground(Theme::color(QStringLiteral("str")));
    m_number.setForeground(Theme::color(QStringLiteral("num")));
    m_comment.setForeground(Theme::color(QStringLiteral("comment")));
    m_widget.setForeground(Theme::color(QStringLiteral("kindProperty")));
    setLanguage(m_lang);   // rebuilds the rules with the new formats and highlights again
}

void CodeHighlighter::setWidgetNames(const QStringList &names)
{
    if (names == m_widgets) return;
    m_widgets = names;
    setLanguage(m_lang);
}

void CodeHighlighter::setLanguage(const QString &language)
{
    m_lang = language;
    m_rules.clear();
    const bool vba = language == QLatin1String("vba");
    const Qt::CaseSensitivity cs = vba ? Qt::CaseInsensitive : Qt::CaseSensitive;

    if (!m_widgets.isEmpty()) {
        QStringList esc;
        foreach (const QString &w, m_widgets) esc << QRegExp::escape(w);
        Rule wr;
        wr.re = QRegExp(QStringLiteral("\\b(%1)\\b").arg(esc.join(QLatin1Char('|'))), cs);
        wr.fmt = m_widget;
        m_rules << wr;
    }
    const bool r = language == QLatin1String("r");       // names with dots (as.numeric), $ for members, # comments
    Rule fn;
    fn.re = QRegExp(r ? QStringLiteral("(\\b|\\.)[A-Za-z][A-Za-z0-9_.]*(?=\\s*\\()") : QStringLiteral("\\b[A-Za-z_][A-Za-z0-9_]*(?=\\s*\\()"));
    fn.fmt = m_function;
    m_rules << fn;

    QStringList kw = Snippets::keywords(language);
    foreach (const QString &k, kw) {
        Rule r;
        r.re = QRegExp(QStringLiteral("\\b%1\\b").arg(QRegExp::escape(k)), cs);
        r.fmt = m_keyword;
        m_rules << r;
    }
    Rule api;
    api.re = QRegExp(QStringLiteral("\\b(app|db|excel|analysis|report|auth|qr|Me)\\b(?=\\s*%1)").arg(r ? QStringLiteral("\\$") : QStringLiteral("\\.")), cs);
    api.fmt = m_api;
    m_rules << api;
    Rule num;
    num.re = QRegExp(QStringLiteral("\\b[0-9]+(\\.[0-9]+)?\\b"));
    num.fmt = m_number;
    m_rules << num;

    m_blockComments = !(vba || r || language == QLatin1String("python"));
    m_tripleQuotes = language == QLatin1String("python");
    if (vba) m_lineComment = QRegExp(QStringLiteral("(^|\\s)(')|^\\s*Rem\\b"), Qt::CaseInsensitive);
    else if (r || language == QLatin1String("python")) m_lineComment = QRegExp(QStringLiteral("#"));
    else m_lineComment = QRegExp(QStringLiteral("//"));
    rehighlight();
}

void CodeHighlighter::highlightBlock(const QString &text)
{
    foreach (const Rule &r, m_rules) {
        int i = r.re.indexIn(text);
        while (i >= 0) {
            int len = r.re.matchedLength();
            if (len <= 0) break;
            setFormat(i, len, r.fmt);
            i = r.re.indexIn(text, i + len);
        }
    }
    // Strings and comments in one left-to-right scan so quotes in comments (and comment
    // markers in strings) are handled correctly.
    const bool vba = m_lang == QLatin1String("vba");
    int start = 0;
    if (m_blockComments && previousBlockState() == 1) {
        int end = text.indexOf(QLatin1String("*/"));
        if (end < 0) { setFormat(0, text.length(), m_comment); setCurrentBlockState(1); return; }
        setFormat(0, end + 2, m_comment);
        start = end + 2;
    }
    if (m_tripleQuotes && previousBlockState() == 2) {
        int end = text.indexOf(QLatin1String("\"\"\""));
        if (end < 0) { setFormat(0, text.length(), m_string); setCurrentBlockState(2); return; }
        setFormat(0, end + 3, m_string);
        start = end + 3;
    }
    setCurrentBlockState(0);
    for (int i = start; i < text.length(); ++i) {
        QChar c = text.at(i);
        if (c == '"' || (c == '\'' && !vba) || (c == '`' && (m_lang == QLatin1String("javascript") || m_lang == QLatin1String("r")))) {
            if (m_tripleQuotes && text.mid(i, 3) == QLatin1String("\"\"\"")) {
                int end = text.indexOf(QLatin1String("\"\"\""), i + 3);
                if (end < 0) { setFormat(i, text.length() - i, m_string); setCurrentBlockState(2); return; }
                setFormat(i, end + 3 - i, m_string);
                i = end + 2;
                continue;
            }
            int j = i + 1;
            while (j < text.length()) {
                if (text.at(j) == '\\' && !vba) { j += 2; continue; }
                if (text.at(j) == c) {
                    if (vba && j + 1 < text.length() && text.at(j + 1) == '"') { j += 2; continue; }
                    break;
                }
                ++j;
            }
            setFormat(i, qMin(j, text.length() - 1) - i + 1, m_string);
            i = j;
            continue;
        }
        if (m_blockComments && c == '/' && i + 1 < text.length() && text.at(i + 1) == '*') {
            int end = text.indexOf(QLatin1String("*/"), i + 2);
            if (end < 0) { setFormat(i, text.length() - i, m_comment); setCurrentBlockState(1); return; }
            setFormat(i, end + 2 - i, m_comment);
            i = end + 1;
            continue;
        }
        bool comment = false;
        if (vba) comment = c == '\'' || (text.mid(i, 4).compare(QLatin1String("Rem "), Qt::CaseInsensitive) == 0 && text.left(i).trimmed().isEmpty());
        else if (m_lang == QLatin1String("python") || m_lang == QLatin1String("r")) comment = c == '#';
        else comment = c == '/' && i + 1 < text.length() && text.at(i + 1) == '/';
        if (comment) { setFormat(i, text.length() - i, m_comment); return; }
    }
}

// ---------------------------------------------------------------- line number area

class LineNumberArea : public QWidget {
public:
    explicit LineNumberArea(CodeEditor *e) : QWidget(e), m_editor(e) { setMouseTracking(true); setCursor(Qt::ArrowCursor); }
    QSize sizeHint() const override { return QSize(m_editor->lineNumberAreaWidth(), 0); }
protected:
    void paintEvent(QPaintEvent *e) override { m_editor->lineNumberAreaPaintEvent(e); }
    void mousePressEvent(QMouseEvent *e) override { m_editor->lineNumberAreaMousePress(e); }
private:
    CodeEditor *m_editor;
};

CodeEditor::CodeEditor(QWidget *parent) : QPlainTextEdit(parent)
{
    QFont f(QStringLiteral("Consolas"));
    f.setStyleHint(QFont::TypeWriter);
    f.setFixedPitch(true);
    f.setPointSize(10);
    setFont(f);
    setLineWrapMode(QPlainTextEdit::NoWrap);
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
    setTabStopDistance(4 * sgabTextWidth(fontMetrics(), QStringLiteral(" ")));
#else
    setTabStopWidth(4 * sgabTextWidth(fontMetrics(), QStringLiteral(" ")));
#endif
    m_lineArea = new LineNumberArea(this);
    m_hl = new CodeHighlighter(document());
    m_model = new QStandardItemModel(this);
    m_completer = new QCompleter(this);
    m_completer->setModel(m_model);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_completer->setMaxVisibleItems(10);
    m_completer->popup()->setItemDelegate(new CompletionDelegate(m_completer->popup()));
    m_completer->popup()->setFont(f);
    m_completer->popup()->installEventFilter(this);
    m_doc = new CompletionDocPanel(this);
    m_doc->hide();
    m_paramHint = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint);
    m_paramHint->setObjectName(QStringLiteral("sgabParamHint"));
    m_paramHint->setAttribute(Qt::WA_ShowWithoutActivating);
    m_paramHint->setTextFormat(Qt::RichText);
    m_paramHint->setMargin(6);
    m_paramHint->hide();
    m_find = new FindBar(this);
    m_find->hide();
    connect(m_completer, SIGNAL(activated(QModelIndex)), this, SLOT(completionActivated(QModelIndex)));
    connect(m_completer->popup()->selectionModel(), &QItemSelectionModel::currentChanged, this, &CodeEditor::updateDocPanel);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::onCursorMoved);
    connect(document(), &QTextDocument::contentsChanged, this, &CodeEditor::onContentsChanged);
    connect(Theme::instance(), &Theme::changed, this, [this]() {
        m_hl->applyTheme();
        m_find->applyTheme();
        highlightLines();
        m_lineArea->update();
    });
    updateLineNumberAreaWidth();
    highlightLines();
    setLanguage(QStringLiteral("javascript"));
}

CodeEditor::~CodeEditor()
{
    m_stops.clear();
}

void CodeEditor::setLanguage(const QString &language)
{
    m_lang = language;
    leaveSnippet();
    m_hl->setLanguage(language);
}

void CodeEditor::setExtraCompletions(const QStringList &words)
{
    m_extra = words;
}

void CodeEditor::setNamedItems(const QStringList &forms, const QStringList &tables)
{
    m_forms = forms;
    m_tables = tables;
}

void CodeEditor::setWidgetTypes(const QMap<QString, QString> &nameToType)
{
    m_widgetTypes.clear();
    m_widgetNames.clear();
    for (QMap<QString, QString>::const_iterator it = nameToType.constBegin(); it != nameToType.constEnd(); ++it) {
        m_widgetTypes.insert(it.key().toLower(), it.value());
        m_widgetNames.insert(it.key().toLower(), it.key());
    }
    m_hl->setWidgetNames(nameToType.keys());
}

QString CodeEditor::widgetTypeOf(const QString &name) const
{
    return m_widgetTypes.value(name.toLower());
}

void CodeEditor::setErrorLine(int line)
{
    m_errorLine = line;
    highlightLines();
}

void CodeEditor::goToLine(int line)
{
    QTextBlock b = document()->findBlockByNumber(qMax(0, line - 1));
    if (!b.isValid()) return;
    QTextCursor c(b);
    setTextCursor(c);
    centerCursor();
    setFocus();
}

void CodeEditor::insertBlock(const QString &code)
{
    QTextCursor c = textCursor();
    c.beginEditBlock();
    if (!c.block().text().trimmed().isEmpty()) {
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertText(QStringLiteral("\n"));
    }
    QString indent;
    QString line = c.block().text();
    for (int i = 0; i < line.size() && line.at(i).isSpace(); ++i) indent += line.at(i);
    QString text = code;
    if (!indent.isEmpty()) text.replace(QLatin1String("\n"), QLatin1String("\n") + indent);
    c.insertText(text);
    c.endEditBlock();
    setTextCursor(c);
    setFocus();
}

// ---------------------------------------------------------------- snippets with tab stops

void CodeEditor::insertSnippet(const QString &body, int replaceChars)
{
    leaveSnippet();
    QTextCursor c = textCursor();
    // indentation of the line the snippet starts on, repeated on every line of the body
    QString indent;
    {
        const QString line = c.block().text();
        for (int i = 0; i < line.size() && (line.at(i) == ' ' || line.at(i) == '\t'); ++i) indent += line.at(i);
    }
    // defaults of the placeholders (the first ${n:text} of each n)
    QHash<int, QString> defaults;
    {
        QRegExp ph(QStringLiteral("\\$\\{(\\d+):([^}]*)\\}"));
        for (int i = ph.indexIn(body); i >= 0; i = ph.indexIn(body, i + ph.matchedLength()))
            if (!defaults.contains(ph.cap(1).toInt())) defaults.insert(ph.cap(1).toInt(), Snippets::plainBody(ph.cap(2)));
    }
    struct Field { int index; int start; int len; };
    QList<Field> fields;
    QString text;
    for (int i = 0; i < body.size(); ++i) {
        const QChar ch = body.at(i);
        if (ch == '\\' && i + 1 < body.size()) { text += body.at(++i); continue; }
        if (ch == '\n') { text += QLatin1Char('\n') + indent; continue; }
        if (ch == '$' && i + 1 < body.size() && body.at(i + 1).isDigit()) {
            int j = i + 1;
            while (j < body.size() && body.at(j).isDigit()) ++j;
            Field f;
            f.index = body.mid(i + 1, j - i - 1).toInt();
            f.start = text.size();
            const QString d = defaults.value(f.index);
            text += d;
            f.len = d.size();
            fields << f;
            i = j - 1;
            continue;
        }
        if (ch == '$' && i + 1 < body.size() && body.at(i + 1) == '{') {
            int j = i + 2;
            while (j < body.size() && body.at(j).isDigit()) ++j;
            if (j == i + 2) { text += ch; continue; }
            Field f;
            f.index = body.mid(i + 2, j - i - 2).toInt();
            int k = j;
            QString inner;
            const bool hasText = k < body.size() && body.at(k) == ':';
            if (hasText) {
                ++k;
                int depth = 1;
                while (k < body.size()) {
                    if (body.at(k) == '\\' && k + 1 < body.size()) { inner += body.at(k); inner += body.at(k + 1); k += 2; continue; }
                    if (body.at(k) == '{') ++depth;
                    if (body.at(k) == '}' && --depth == 0) break;
                    inner += body.at(k);
                    ++k;
                }
            }
            const QString d = hasText ? Snippets::plainBody(inner) : defaults.value(f.index);
            f.start = text.size();
            text += d;
            f.len = d.size();
            fields << f;
            i = k;   // at the closing brace
            continue;
        }
        text += ch;
    }
    bool hasFinal = false;
    foreach (const Field &f, fields) if (f.index == 0) hasFinal = true;
    if (!hasFinal) { Field f; f.index = 0; f.start = text.size(); f.len = 0; fields << f; }

    c.beginEditBlock();
    if (replaceChars > 0) c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, qMin(replaceChars, c.positionInBlock()));
    c.insertText(QString());
    const int base = c.position();
    c.insertText(text);
    c.endEditBlock();

    QSet<int> seen;
    bool onlyFinal = true;
    foreach (const Field &f, fields) {
        Stop s;
        s.index = f.index;
        s.start = QTextCursor(document());
        s.start.setPosition(base + f.start);
        s.start.setKeepPositionOnInsert(true);
        s.end = QTextCursor(document());
        s.end.setPosition(base + f.start + f.len);
        s.end.setKeepPositionOnInsert(false);
        s.primary = !seen.contains(f.index);
        seen.insert(f.index);
        if (f.index != 0) onlyFinal = false;
        m_stops << s;
    }
    m_snippetStart = QTextCursor(document());
    m_snippetStart.setPosition(base);
    m_snippetStart.setKeepPositionOnInsert(true);
    m_snippetEnd = QTextCursor(document());
    m_snippetEnd.setPosition(base + text.size());
    if (onlyFinal) {
        QTextCursor fc = textCursor();
        fc.setPosition(m_stops.first().start.position());
        m_stops.clear();
        setTextCursor(fc);
    } else {
        // the lowest field number first
        int first = -1;
        for (int i = 0; i < m_stops.size(); ++i)
            if (m_stops.at(i).index != 0 && m_stops.at(i).primary && (first < 0 || m_stops.at(i).index < m_stops.at(first).index)) first = i;
        selectStop(first);
    }
    highlightLines();
    setFocus();
    emit snippetInserted(body);
}

void CodeEditor::selectStop(int i)
{
    if (i < 0 || i >= m_stops.size()) return;
    m_activeStop = i;
    QTextCursor c = textCursor();
    c.setPosition(m_stops.at(i).start.position());
    c.setPosition(m_stops.at(i).end.position(), QTextCursor::KeepAnchor);
    m_mirroring = true;   // do not end the snippet for this cursor move
    setTextCursor(c);
    m_mirroring = false;
    highlightLines();
}

bool CodeEditor::nextSnippetField(bool backwards)
{
    if (m_stops.isEmpty() || m_activeStop < 0) return false;
    QList<int> order;   // primary stops ordered 1, 2, ..., 0
    for (int i = 0; i < m_stops.size(); ++i)
        if (m_stops.at(i).primary) order << i;
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        int ia = m_stops.at(a).index, ib = m_stops.at(b).index;
        if (ia == 0) ia = 1 << 30;
        if (ib == 0) ib = 1 << 30;
        return ia < ib;
    });
    int pos = order.indexOf(m_activeStop);
    pos += backwards ? -1 : 1;
    if (pos < 0) pos = 0;
    if (pos >= order.size()) { leaveSnippet(); return true; }
    const int target = order.at(pos);
    if (m_stops.at(target).index == 0) {
        QTextCursor c = textCursor();
        c.setPosition(m_stops.at(target).start.position());
        leaveSnippet();
        setTextCursor(c);
        return true;
    }
    selectStop(target);
    return true;
}

void CodeEditor::leaveSnippet()
{
    if (m_stops.isEmpty()) return;
    m_stops.clear();
    m_activeStop = -1;
    highlightLines();
}

void CodeEditor::onContentsChanged()
{
    // the document may be in the middle of a change (clear, undo): finish it first
    if (m_pendingEdit || (!m_hasFolds && m_stops.isEmpty())) return;
    m_pendingEdit = true;
    QTimer::singleShot(0, this, [this]() { if (m_pendingEdit) afterEdit(); });
}

void CodeEditor::afterEdit()
{
    m_pendingEdit = false;
    if (m_hasFolds) {
        // a fold whose first line was edited away: show its lines again
        bool any = false;
        for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
            if (b.isVisible()) continue;
            any = true;
            QTextBlock h = b.previous();
            while (h.isValid() && !h.isVisible()) h = h.previous();
            if (!h.isValid() || !isFoldable(h.blockNumber()) || foldEnd(h).blockNumber() < b.blockNumber()) {
                b.setVisible(true);
                document()->markContentsDirty(b.position(), b.length());
            }
        }
        m_hasFolds = any;
    }
    if (m_mirroring || m_stops.isEmpty() || m_activeStop < 0) return;
    const Stop &active = m_stops.at(m_activeStop);
    QTextCursor sel(document());
    sel.setPosition(active.start.position());
    sel.setPosition(qMax(active.start.position(), active.end.position()), QTextCursor::KeepAnchor);
    const QString text = sel.selectedText();
    m_mirroring = true;
    for (int i = 0; i < m_stops.size(); ++i) {
        if (i == m_activeStop || m_stops.at(i).index != active.index) continue;
        QTextCursor m(document());
        m.setPosition(m_stops.at(i).start.position());
        m.setPosition(qMax(m_stops.at(i).start.position(), m_stops.at(i).end.position()), QTextCursor::KeepAnchor);
        if (m.selectedText() == text) continue;
        m.joinPreviousEditBlock();
        m.insertText(text);
        m.endEditBlock();
    }
    m_mirroring = false;
    highlightLines();
}

void CodeEditor::onCursorMoved()
{
    if (!m_mirroring && !m_stops.isEmpty()) {
        const int p = textCursor().position();
        if (p < m_snippetStart.position() || p > m_snippetEnd.position()) leaveSnippet();
        else {
            // follow the field the cursor is in
            for (int i = 0; i < m_stops.size(); ++i)
                if (m_stops.at(i).primary && p >= m_stops.at(i).start.position() && p <= m_stops.at(i).end.position()) { m_activeStop = i; break; }
        }
    }
    // the cursor went into folded lines: unfold them
    QTextBlock b = textCursor().block();
    int guard = 0;
    while (!b.isVisible() && guard++ < 64) {
        QTextBlock h = b.previous();
        while (h.isValid() && !h.isVisible()) h = h.previous();
        if (!h.isValid()) { b.setVisible(true); break; }
        toggleFold(h.blockNumber());
    }
    highlightLines();
    if (m_paramHint->isVisible()) updateParameterHint();
}

// ---------------------------------------------------------------- suggestions

bool CodeEditor::inStringOrComment(const QTextCursor &c) const
{
    const QTextBlock b = c.block();
    if (!b.layout()) return false;
    const int p = c.positionInBlock();
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    foreach (const QTextLayout::FormatRange &r, b.layout()->formats()) {
#else
    foreach (const QTextLayout::FormatRange &r, b.layout()->additionalFormats()) {
#endif
        if (p > r.start && p <= r.start + r.length && r.format.intProperty(CodeHighlighter::TokenProperty) != 0) {
            // right after a closing quote is outside the string
            if (r.format.intProperty(CodeHighlighter::TokenProperty) == CodeHighlighter::StringToken && p == r.start + r.length) {
                const QChar q = b.text().at(r.start);
                if (r.length > 1 && b.text().at(r.start + r.length - 1) == q) return false;
            }
            return true;
        }
    }
    return false;
}

CodeEditor::Context CodeEditor::contextAt() const
{
    Context ctx;
    const QTextCursor c = textCursor();
    const QString line = c.block().text().left(c.positionInBlock());
    int i = line.size();
    const bool r = m_lang == QLatin1String("r");
    while (i > 0 && (isWordChar(line.at(i - 1)) || (r && line.at(i - 1) == '.') || (m_lang == QLatin1String("cpp") && line.at(i - 1) == ':'))) --i;
    ctx.prefix = line.mid(i);
    int j = i;
    while (j > 0 && line.at(j - 1) == ' ') --j;
    // obj.member, and obj->member in C++
    int dot = -1;
    if (j > 0 && line.at(j - 1) == (r ? '$' : '.')) dot = j - 1;
    else if (!r && j > 1 && line.at(j - 1) == '>' && line.at(j - 2) == '-') dot = j - 2;
    if (dot >= 0) {
        int k = dot;
        while (k > 0 && line.at(k - 1) == ' ') --k;
        int e = k;
        while (k > 0 && (isWordChar(line.at(k - 1)) || line.at(k - 1) == '.' || (r && line.at(k - 1) == '$'))) --k;
        ctx.object = line.mid(k, e - k);
        ctx.member = !ctx.object.isEmpty();
        if (ctx.member && !ctx.object.contains('.')) ctx.widgetType = widgetTypeOf(ctx.object);
    }
    return ctx;
}

void CodeEditor::fillCompletions(const Context &ctx, bool snippetsOnly)
{
    struct Item { QString label; int kind; QString detail, doc, insert, signature; int score; QList<int> match; int rank; };
    QList<Item> items;
    QSet<QString> seen;
    int rank = 0;   // order among equal matches (snippet categories)
    auto add = [&](const QString &label, int kind, const QString &detail, const QString &doc, const QString &insert, const QString &sig) {
        const QString key = label + QLatin1Char('\x01') + QString::number(kind == ApiCatalog::Snippet ? 1 : 0);
        if (seen.contains(key)) return;
        QList<int> match;
        const int s = fuzzyScore(ctx.prefix, label, &match);
        if (s < 0) return;
        seen.insert(key);
        Item it;
        it.label = label;
        it.kind = kind;
        it.detail = detail;
        it.doc = doc;
        it.insert = insert;
        it.signature = sig;
        it.score = s;
        it.match = match;
        it.rank = rank;
        items << it;
    };
    auto memberDoc = [](const QString &owner, const ApiCatalog::Member &m) {
        QString h = QStringLiteral("<p style='margin:0'><code><b>%1</b></code></p>").arg(esc(m.signature));
        if (!m.returns.isEmpty()) h += QStringLiteral("<p style='margin:4px 0 0 0'>%1 &rarr; %2</p>").arg(esc(owner), esc(m.returns));
        if (!m.doc.isEmpty()) h += QStringLiteral("<p style='margin:6px 0 0 0'>%1</p>").arg(esc(m.doc));
        return h;
    };
    auto snippetDoc = [](const CodeSnippet &s) {
        QString code = Snippets::plainBody(s.body);
        QStringList lines = code.split('\n');
        if (lines.size() > 16) { lines = lines.mid(0, 16); lines << QStringLiteral("..."); }
        return QStringLiteral("<p style='margin:0'><b>%1</b> <span style='color:%4'>(%2)</span></p><p style='margin:4px 0'>%3</p>"
                              "<pre style='margin:6px 0 0 0; font-family:Consolas,monospace'>%5</pre>")
            .arg(esc(s.title), esc(s.category), esc(s.description), Theme::hex(QStringLiteral("muted")), esc(lines.join('\n')));
    };
    auto addSnippets = [&]() {
        static const char *order[] = { "Language", "Dialogs", "Database", "Data", "Excel", "Widgets", "Report", "Sign-in", "Handlers", "Code blocks", 0 };
        auto rankOf = [](const QString &category) {
            for (int i = 0; order[i]; ++i) if (category == QLatin1String(order[i])) return i;
            return 20;
        };
        foreach (const CodeSnippet &s, Snippets::library(m_lang)) {
            if (!snippetsOnly && s.category == QLatin1String("Code blocks")) continue;
            rank = rankOf(s.category);
            add(s.prefix, ApiCatalog::Snippet, s.title, snippetDoc(s), s.body, QString());
        }
        rank = rankOf(QStringLiteral("Handlers"));
        for (QMap<QString, QString>::const_iterator it = m_widgetNames.constBegin(); it != m_widgetNames.constEnd(); ++it)
            foreach (const CodeSnippet &s, Snippets::forWidget(m_lang, it.value(), m_widgetTypes.value(it.key())))
                add(s.prefix, ApiCatalog::Snippet, s.title, snippetDoc(s), s.body, QString());
        rank = 0;
    };

    if (snippetsOnly) {
        addSnippets();
    } else if (ctx.member) {
        const QString o = ctx.object.toLower();
        QList<ApiCatalog::Member> list;
        QString owner = ctx.object;
        if (ApiCatalog::objects().contains(o)) list = ApiCatalog::members(o, m_lang);
        else if (!ctx.widgetType.isEmpty()) {
            list = ApiCatalog::widgetMembers(ctx.widgetType, m_lang);
            const WidgetType *t = WidgetRegistry::instance().type(ctx.widgetType);
            owner = ctx.object + QStringLiteral(" (") + (t ? t->displayName : ctx.widgetType) + ')';
        } else if (m_forms.contains(ctx.object, Qt::CaseInsensitive)) {
            list = ApiCatalog::formMembers(m_lang);
        } else {
            // Console.WriteLine, Debug.Print, System.out.println ...
            foreach (const ApiCatalog::Member &g, ApiCatalog::globals(m_lang)) {
                if (!g.name.startsWith(ctx.object + '.', Qt::CaseInsensitive)) continue;
                ApiCatalog::Member m = g;
                m.name = g.name.mid(ctx.object.size() + 1);
                if (m.name.contains('.')) continue;
                list << m;
            }
        }
        foreach (const ApiCatalog::Member &m, list) {
            QString detail = m.kind == ApiCatalog::Property ? m.returns : m.signature.mid(m.name.size());
            if (m.kind != ApiCatalog::Property && !m.returns.isEmpty()) detail += QStringLiteral(" → ") + m.returns;
            add(m.name, m.kind == ApiCatalog::Function ? ApiCatalog::Method : m.kind, detail, memberDoc(owner, m), m.name, m.signature);
        }
    } else {
        addSnippets();
        foreach (const QString &o, ApiCatalog::objects()) {
            const QString name = m_lang == QLatin1String("vba") || m_lang == QLatin1String("csharp") ? o : o;
            add(name, ApiCatalog::Object, QStringLiteral("object"), QStringLiteral("<b>%1</b><p style='margin:6px 0 0 0'>%2</p>").arg(esc(name), esc(ApiCatalog::objectDoc(o))), name, QString());
        }
        for (QMap<QString, QString>::const_iterator it = m_widgetNames.constBegin(); it != m_widgetNames.constEnd(); ++it) {
            const WidgetType *t = WidgetRegistry::instance().type(m_widgetTypes.value(it.key()));
            QString doc = QStringLiteral("<b>%1</b> &nbsp;<span style='color:%3'>%2</span>").arg(esc(it.value()), esc(t ? t->displayName : m_widgetTypes.value(it.key())), Theme::hex(QStringLiteral("muted")));
            if (t) {
                doc += QStringLiteral("<p style='margin:6px 0 0 0'>%1</p>").arg(esc(t->description));
                if (!t->events.isEmpty()) doc += QStringLiteral("<p style='margin:6px 0 0 0'>Events: %1</p>").arg(esc(t->events.join(QStringLiteral(", "))));
            }
            add(it.value(), ApiCatalog::Widget, t ? t->displayName : QString(), doc, it.value(), QString());
        }
        foreach (const ApiCatalog::Member &g, ApiCatalog::globals(m_lang))
            add(g.name, ApiCatalog::Function, g.signature.mid(g.name.size()), memberDoc(QStringLiteral("returns"), g), g.name, g.signature);
        foreach (const QString &k, Snippets::keywords(m_lang)) add(k, ApiCatalog::Keyword, QStringLiteral("keyword"), QString(), k, QString());
        foreach (const QString &f, m_forms)
            add(f, ApiCatalog::Form, QStringLiteral("form"),
                QStringLiteral("<b>%1</b><p style='margin:6px 0 0 0'>A form of the app. %1.show() turns to the page or opens the window or dialog.</p>").arg(esc(f)), f, QString());
        foreach (const QString &t, m_tables) add(t, ApiCatalog::Table, QStringLiteral("table"), QStringLiteral("Database table <b>%1</b>").arg(esc(t)), t, QString());
        QSet<QString> labels;
        foreach (const Item &it, items) labels.insert(it.label);
        foreach (const QString &w, m_extra) if (!labels.contains(w) && !m_widgetNames.contains(w.toLower())) add(w, ApiCatalog::Word, QString(), QString(), w, QString());
        // words of the file
        if (!ctx.prefix.isEmpty()) {
            QRegExp word(m_lang == QLatin1String("r") ? QStringLiteral("[A-Za-z][A-Za-z0-9_.]*[A-Za-z0-9_]") : QStringLiteral("[A-Za-z_][A-Za-z0-9_]{2,}"));
            const QString all = toPlainText().left(200000);
            QSet<QString> words;
            for (int i = word.indexIn(all); i >= 0 && words.size() < 3000; i = word.indexIn(all, i + word.matchedLength())) words.insert(word.cap(0));
            words.remove(ctx.prefix);
            foreach (const QString &w, words) if (!labels.contains(w)) add(w, ApiCatalog::Word, QString(), QString(), w, QString());
        }
    }

    // best match first; on equal scores members / snippets before plain words
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.score != b.score) return a.score > b.score;
        const bool wa = a.kind == ApiCatalog::Word, wb = b.kind == ApiCatalog::Word;
        if (wa != wb) return !wa;
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.label.compare(b.label, Qt::CaseInsensitive) < 0;
    });
    if (items.size() > 300) items = items.mid(0, 300);
    m_model->clear();
    foreach (const Item &it, items) {
        QStandardItem *si = new QStandardItem(it.label);
        si->setData(it.kind, KindRole);
        si->setData(it.detail, DetailRole);
        si->setData(it.doc, DocRole);
        si->setData(it.insert, InsertRole);
        si->setData(it.signature, SignatureRole);
        QVariantList m;
        foreach (int p, it.match) m << p;
        si->setData(m, MatchRole);
        si->setEditable(false);
        m_model->appendRow(si);
    }
}

void CodeEditor::popupCompletions(bool snippetsOnly, bool explicitRequest)
{
    const Context ctx = contextAt();
    if (!explicitRequest) {
        const bool atWordStart = ctx.prefix.isEmpty() || ctx.prefix.at(0).isDigit();
        if ((!ctx.member && atWordStart) || inStringOrComment(textCursor())) { m_completer->popup()->hide(); return; }
    }
    fillCompletions(ctx, snippetsOnly);
    // nothing useful: only the word that is already typed
    if (m_model->rowCount() == 0
        || (!explicitRequest && m_model->rowCount() == 1 && m_model->item(0)->text() == ctx.prefix && m_model->item(0)->data(KindRole).toInt() != ApiCatalog::Snippet)) {
        m_completer->popup()->hide();
        return;
    }
    m_prefixLen = ctx.prefix.size();
    QAbstractItemView *popup = m_completer->popup();
    popup->setStyleSheet(QStringLiteral("QListView { background: %1; border: 1px solid %2; color: %3; outline: none; }")
                             .arg(Theme::hex(QStringLiteral("surface")), Theme::hex(QStringLiteral("borderStrong")), Theme::hex(QStringLiteral("text"))));
    QRect cr = cursorRect();
    cr.translate(viewportMargins().left(), 0);
    cr.setLeft(cr.left() - sgabTextWidth(fontMetrics(), ctx.prefix) - 26);
    cr.setWidth(qMax(380, popup->sizeHintForColumn(0)) + popup->verticalScrollBar()->sizeHint().width());
    m_completer->complete(cr);
    popup->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    updateDocPanel();
}

void CodeEditor::showCompletions(bool snippetsOnly)
{
    popupCompletions(snippetsOnly, true);
}

bool CodeEditor::completionVisible() const
{
    return m_completer->popup()->isVisible();
}

QStringList CodeEditor::completionLabels() const
{
    QStringList l;
    if (!completionVisible()) return l;
    for (int i = 0; i < m_model->rowCount(); ++i) l << m_model->item(i)->text();
    return l;
}

void CodeEditor::acceptCompletion(int row)
{
    if (!completionVisible()) return;
    QModelIndex idx = row < 0 ? m_completer->popup()->currentIndex() : m_completer->completionModel()->index(row, 0);
    m_completer->popup()->hide();
    if (idx.isValid()) completionActivated(idx);
}

void CodeEditor::updateDocPanel()
{
    QAbstractItemView *popup = m_completer->popup();
    const QModelIndex idx = popup->currentIndex();
    const QString html = idx.isValid() ? idx.data(DocRole).toString() : QString();
    if (!popup->isVisible() || html.isEmpty()) { m_doc->hide(); return; }
    m_doc->setHtml(html);
    QPoint p = popup->mapToGlobal(QPoint(popup->width() + 2, 0));
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
    QScreen *scr = QGuiApplication::screenAt(p);
    const QRect screen = scr ? scr->availableGeometry() : QRect(0, 0, 1 << 15, 1 << 15);
#else
    const QRect screen = QApplication::desktop()->availableGeometry(popup);
#endif
    const int left = popup->mapToGlobal(QPoint(0, 0)).x() - m_doc->width() - 2;
    if (p.x() + m_doc->width() > screen.right() && left >= screen.left()) p.setX(left);
    m_doc->move(p);
    m_doc->show();
    m_doc->raise();
}

void CodeEditor::completionActivated(const QModelIndex &index)
{
    m_doc->hide();
    const int kind = index.data(KindRole).toInt();
    const QString insert = index.data(InsertRole).toString();
    if (kind == ApiCatalog::Snippet) {
        insertSnippet(insert, m_prefixLen);
        return;
    }
    insertMember(insert, index.data(SignatureRole).toString(), kind, m_prefixLen);
}

void CodeEditor::insertMember(const QString &name, const QString &signature, int kind, int replaceChars)
{
    QTextCursor c = textCursor();
    const QString after = c.block().text().mid(c.positionInBlock(), 1);
    const bool callable = (kind == ApiCatalog::Method || kind == ApiCatalog::Function) && signature.contains('(') && after != QLatin1String("(");
    if (!callable) {
        c.beginEditBlock();
        c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, qMin(replaceChars, c.positionInBlock()));
        c.insertText(name);
        c.endEditBlock();
        setTextCursor(c);
        return;
    }
    // required parameters become snippet fields: db.query(${1:sql})
    QString params = signature.mid(signature.indexOf('(') + 1);
    params.chop(params.endsWith(')') ? 1 : 0);
    QStringList fields;
    int n = 1;
    foreach (QString p, params.split(',', SGAB_SKIP_EMPTY)) {
        p = p.trimmed();
        if (p.endsWith('?') || p.startsWith('*') || p.startsWith(QLatin1String("...")) || p.isEmpty()) break;
        fields << QStringLiteral("${%1:%2}").arg(n++).arg(Snippets::escapeBody(p));
    }
    QString body = Snippets::escapeBody(name) + '(' + fields.join(QStringLiteral(", ")) + ')' + QStringLiteral("$0");
    insertSnippet(body, replaceChars);
    if (!fields.isEmpty() || params.contains('?')) {
        updateParameterHint();
    }
}

// ---------------------------------------------------------------- parameter info

void CodeEditor::updateParameterHint()
{
    const QTextCursor c = textCursor();
    const QString line = c.block().text().left(c.positionInBlock());
    int depth = 0, commas = 0, open = -1;
    bool inStr = false;
    QChar q;
    // scan backwards for the unclosed "(" of the call the cursor is in
    for (int i = line.size() - 1; i >= 0; --i) {
        const QChar ch = line.at(i);
        if (inStr) { if (ch == q) inStr = false; continue; }
        if (ch == '"' || ch == '\'') {
            // count quotes before: odd = we are scanning from inside a string, ignore
            inStr = true;
            q = ch;
            continue;
        }
        if (ch == ')' || ch == ']' || ch == '}') ++depth;
        else if (ch == '(' || ch == '[' || ch == '{') {
            if (depth == 0) { if (ch == '(') open = i; break; }
            --depth;
        } else if (ch == ',' && depth == 0) ++commas;
    }
    QString object, member;
    if (open > 0) {
        QRegExp re(m_lang == QLatin1String("r") ? QStringLiteral("(?:([A-Za-z][\\w.]*)\\s*\\$\\s*)?([A-Za-z][\\w.]*)\\s*$")
                                                : QStringLiteral("(?:([A-Za-z_][\\w]*)\\s*(?:\\.|->)\\s*)?([A-Za-z_][\\w]*)\\s*$"));
        if (re.indexIn(line.left(open)) >= 0) { object = re.cap(1); member = re.cap(2); }
    } else if (m_lang == QLatin1String("vba")) {
        // VBA calls without parentheses: report.Title "x", 1
        QRegExp re(QStringLiteral("^\\s*(?:([A-Za-z_]\\w*)\\.)?([A-Za-z_]\\w*)\\s+(?![=])(.*)$"));
        if (re.indexIn(line) >= 0 && (!re.cap(1).isEmpty() || re.cap(2) == QLatin1String("MsgBox"))) {
            object = re.cap(1);
            member = re.cap(2);
            commas = re.cap(3).count(',');
        }
    }
    ApiCatalog::Member m;
    bool ok = false;
    if (!member.isEmpty()) {
        if (object.isEmpty()) ok = ApiCatalog::find(QString(), member, m_lang, &m);
        else if (ApiCatalog::objects().contains(object.toLower())) ok = ApiCatalog::find(object, member, m_lang, &m);
        else if (!widgetTypeOf(object).isEmpty()) ok = ApiCatalog::find(QStringLiteral("widget"), member, m_lang, &m, widgetTypeOf(object));
        else if (m_forms.contains(object, Qt::CaseInsensitive)) ok = ApiCatalog::find(QStringLiteral("form"), member, m_lang, &m);
        else ok = ApiCatalog::find(QString(), object + '.' + member, m_lang, &m);
    }
    if (!ok || !m.signature.contains('(')) { m_paramHint->hide(); return; }
    QString sig = m.signature;
    const int a = sig.indexOf('('), b = sig.lastIndexOf(')');
    QStringList ps = sig.mid(a + 1, b - a - 1).split(',', SGAB_SKIP_EMPTY);
    for (int i = 0; i < ps.size(); ++i) {
        ps[i] = esc(ps.at(i).trimmed());
        if (i == commas) ps[i] = QStringLiteral("<b><u>%1</u></b>").arg(ps.at(i));
    }
    QString html = QStringLiteral("<code>%1(%2)</code>").arg(esc(sig.left(a)), ps.join(QStringLiteral(", ")));
    if (!m.doc.isEmpty()) html += QStringLiteral("<br><span style='color:%1'>%2</span>").arg(Theme::hex(QStringLiteral("muted")), esc(m.doc));
    m_paramHint->setStyleSheet(QStringLiteral("QLabel#sgabParamHint { background: %1; color: %2; border: 1px solid %3; }")
                                   .arg(Theme::hex(QStringLiteral("surface")), Theme::hex(QStringLiteral("text")), Theme::hex(QStringLiteral("borderStrong"))));
    m_paramHint->setText(html);
    m_paramHint->setMaximumWidth(560);
    m_paramHint->setWordWrap(m.doc.size() > 60);
    m_paramHint->setMinimumWidth(m.doc.size() > 60 ? 380 : 0);
    m_paramHint->adjustSize();
    QRect cr = cursorRect();
    QPoint p = viewport()->mapToGlobal(QPoint(cr.left() - 10, cr.top() - m_paramHint->height() - 2));
    if (p.y() < 0) p = viewport()->mapToGlobal(QPoint(cr.left() - 10, cr.bottom() + 4));
    m_paramHint->move(p);
    if (isVisible()) m_paramHint->show();
}

QString CodeEditor::parameterHint() const
{
    return m_paramHint->isVisible() || !m_paramHint->text().isEmpty() ? QTextDocumentFragment::fromHtml(m_paramHint->text()).toPlainText() : QString();
}

// ---------------------------------------------------------------- hover

QString CodeEditor::hoverText(const QPoint &pos) const
{
    QTextCursor c = cursorForPosition(pos);
    const QString line = c.block().text();
    int p = c.positionInBlock();
    if (p >= line.size() || !isWordChar(line.at(p))) { if (p > 0 && p <= line.size() && isWordChar(line.at(p - 1))) --p; else return QString(); }
    int s = p, e = p;
    const bool r = m_lang == QLatin1String("r");          // as.numeric is one word, members come after $
    while (s > 0 && (isWordChar(line.at(s - 1)) || (r && line.at(s - 1) == '.'))) --s;
    while (e < line.size() && (isWordChar(line.at(e)) || (r && line.at(e) == '.'))) ++e;
    const QString word = line.mid(s, e - s);
    if (word.isEmpty() || word.at(0).isDigit()) return QString();
    // the character rectangle must really be under the mouse (not past the end of the line)
    QTextCursor wc(c.block());
    wc.setPosition(c.block().position() + e);
    if (pos.x() > cursorRect(wc).right() + 2) return QString();
    QString object;
    int k = s;
    while (k > 0 && line.at(k - 1) == ' ') --k;
    if (k > 0 && (line.at(k - 1) == (r ? '$' : '.') || (!r && k > 1 && line.at(k - 1) == '>' && line.at(k - 2) == '-'))) {
        int oe = line.at(k - 1) == '>' ? k - 2 : k - 1, os = oe;
        while (os > 0 && (isWordChar(line.at(os - 1)) || (r && line.at(os - 1) == '.'))) --os;
        object = line.mid(os, oe - os);
    }
    ApiCatalog::Member m;
    auto memberHtml = [this](const QString &owner, const ApiCatalog::Member &m) {
        QString h = QStringLiteral("<code><b>%1%3%2</b></code>").arg(esc(owner), esc(m.signature), m_lang == QLatin1String("r") ? QStringLiteral("$") : QStringLiteral("."));
        if (!m.returns.isEmpty()) h += QStringLiteral(" &rarr; %1").arg(esc(m.returns));
        if (!m.doc.isEmpty()) h += QStringLiteral("<br>%1").arg(esc(m.doc));
        h += QStringLiteral("<br><span style='color:%1'>%2</span>").arg(Theme::hex(QStringLiteral("muted")), ApiCatalog::kindName(m.kind));
        return h;
    };
    if (!object.isEmpty()) {
        if (ApiCatalog::objects().contains(object.toLower()) && ApiCatalog::find(object, word, m_lang, &m)) return memberHtml(object, m);
        const QString t = widgetTypeOf(object);
        if (!t.isEmpty() && ApiCatalog::find(QStringLiteral("widget"), word, m_lang, &m, t)) return memberHtml(object, m);
        if (ApiCatalog::find(QString(), object + '.' + word, m_lang, &m)) return memberHtml(object, m).replace(esc(object) + '.' + esc(object) + '.', esc(object) + '.');
        return QString();
    }
    if (ApiCatalog::objects().contains(word.toLower()))
        return QStringLiteral("<b>%1</b><br>%2").arg(esc(word), esc(ApiCatalog::objectDoc(word)));
    const QString t = widgetTypeOf(word);
    if (!t.isEmpty()) {
        const WidgetType *wt = WidgetRegistry::instance().type(t);
        QString h = QStringLiteral("<b>%1</b> : %2").arg(esc(word), esc(wt ? wt->displayName : t));
        if (wt) {
            h += QStringLiteral("<br>%1").arg(esc(wt->description));
            if (!wt->events.isEmpty()) h += QStringLiteral("<br><span style='color:%1'>Events: %2</span>").arg(Theme::hex(QStringLiteral("muted")), esc(wt->events.join(QStringLiteral(", "))));
        }
        return h;
    }
    if (ApiCatalog::find(QString(), word, m_lang, &m)) {
        QString h = QStringLiteral("<code><b>%1</b></code>").arg(esc(m.signature));
        if (!m.doc.isEmpty()) h += QStringLiteral("<br>%1").arg(esc(m.doc));
        return h;
    }
    if (m_tables.contains(word)) return QStringLiteral("Database table <b>%1</b>").arg(esc(word));
    return QString();
}

bool CodeEditor::viewportEvent(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        QHelpEvent *he = static_cast<QHelpEvent *>(e);
        const QString html = hoverText(he->pos());
        if (html.isEmpty()) QToolTip::hideText();
        else QToolTip::showText(he->globalPos(), html, viewport());
        return true;
    }
    return QPlainTextEdit::viewportEvent(e);
}

// ---------------------------------------------------------------- editing commands

QString CodeEditor::commentPrefix() const
{
    if (m_lang == QLatin1String("python") || m_lang == QLatin1String("r")) return QStringLiteral("#");
    if (m_lang == QLatin1String("vba")) return QStringLiteral("'");
    return QStringLiteral("//");
}

int CodeEditor::indentOf(const QTextBlock &b) const
{
    const QString t = b.text();
    int n = 0;
    for (int i = 0; i < t.size(); ++i) {
        if (t.at(i) == ' ') ++n;
        else if (t.at(i) == '\t') n += 4 - n % 4;
        else return n;
    }
    return -1;   // blank line
}

void CodeEditor::toggleComment()
{
    QTextCursor c = textCursor();
    const int a = document()->findBlock(c.selectionStart()).blockNumber();
    int b = document()->findBlock(c.selectionEnd()).blockNumber();
    if (b > a && c.hasSelection() && document()->findBlock(c.selectionEnd()).position() == c.selectionEnd()) --b;
    const QString pre = commentPrefix();
    bool allCommented = true;
    int minIndent = 1 << 20;
    for (int i = a; i <= b; ++i) {
        QTextBlock bl = document()->findBlockByNumber(i);
        if (bl.text().trimmed().isEmpty()) continue;
        if (!bl.text().trimmed().startsWith(pre)) allCommented = false;
        int ind = 0;
        while (ind < bl.text().size() && bl.text().at(ind).isSpace()) ++ind;
        minIndent = qMin(minIndent, ind);
    }
    if (minIndent == (1 << 20)) return;
    c.beginEditBlock();
    for (int i = a; i <= b; ++i) {
        QTextBlock bl = document()->findBlockByNumber(i);
        const QString t = bl.text();
        if (t.trimmed().isEmpty()) continue;
        QTextCursor lc(bl);
        if (allCommented) {
            int p = t.indexOf(pre);
            int len = pre.size() + (p + pre.size() < t.size() && t.at(p + pre.size()) == ' ' ? 1 : 0);
            lc.setPosition(bl.position() + p);
            lc.setPosition(bl.position() + p + len, QTextCursor::KeepAnchor);
            lc.removeSelectedText();
        } else {
            lc.setPosition(bl.position() + minIndent);
            lc.insertText(pre + ' ');
        }
    }
    c.endEditBlock();
}

static void blockRange(QPlainTextEdit *e, int *a, int *b)
{
    QTextCursor c = e->textCursor();
    *a = e->document()->findBlock(c.selectionStart()).blockNumber();
    *b = e->document()->findBlock(c.selectionEnd()).blockNumber();
    if (*b > *a && c.hasSelection() && e->document()->findBlock(c.selectionEnd()).position() == c.selectionEnd()) --*b;
}

void CodeEditor::moveLines(int direction)
{
    int a, b;
    blockRange(this, &a, &b);
    const int last = document()->blockCount() - 1;
    if ((direction < 0 && a == 0) || (direction > 0 && b >= last)) return;
    QTextCursor cur = textCursor();
    const QTextBlock first = document()->findBlockByNumber(a);
    const int anchorOff = cur.anchor() - first.position();
    const int posOff = cur.position() - first.position();
    QTextBlock lastBlock = document()->findBlockByNumber(b);
    QTextCursor sel(document());
    sel.setPosition(first.position());
    sel.setPosition(lastBlock.position() + lastBlock.length() - 1, QTextCursor::KeepAnchor);
    const QString lines = sel.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    const QTextBlock other = document()->findBlockByNumber(direction < 0 ? a - 1 : b + 1);
    const QString otherText = other.text();
    QTextCursor all(document());
    const QTextBlock top = direction < 0 ? other : first;
    const QTextBlock bottom = direction < 0 ? lastBlock : other;
    const int topPos = top.position();
    all.beginEditBlock();
    all.setPosition(topPos);
    all.setPosition(bottom.position() + bottom.length() - 1, QTextCursor::KeepAnchor);
    all.insertText(direction < 0 ? lines + '\n' + otherText : otherText + '\n' + lines);
    all.endEditBlock();
    const int newStart = direction < 0 ? topPos : topPos + otherText.size() + 1;
    QTextCursor nc(document());
    nc.setPosition(newStart + anchorOff);
    nc.setPosition(newStart + posOff, QTextCursor::KeepAnchor);
    setTextCursor(nc);
}

void CodeEditor::copyLines(int direction)
{
    int a, b;
    blockRange(this, &a, &b);
    QTextCursor cur = textCursor();
    const QTextBlock first = document()->findBlockByNumber(a);
    const QTextBlock lastBlock = document()->findBlockByNumber(b);
    QTextCursor sel(document());
    sel.setPosition(first.position());
    sel.setPosition(lastBlock.position() + lastBlock.length() - 1, QTextCursor::KeepAnchor);
    const QString lines = sel.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    const int anchorOff = cur.anchor() - first.position();
    const int posOff = cur.position() - first.position();
    const int firstPos = first.position();
    const int lastEnd = lastBlock.position() + lastBlock.length() - 1;
    QTextCursor ins(document());
    ins.beginEditBlock();
    ins.setPosition(lastEnd);
    ins.insertText('\n' + lines);
    ins.endEditBlock();
    const int start = direction > 0 ? lastEnd + 1 : firstPos;
    QTextCursor nc(document());
    nc.setPosition(start + anchorOff);
    nc.setPosition(start + posOff, QTextCursor::KeepAnchor);
    setTextCursor(nc);
}

void CodeEditor::deleteLines()
{
    int a, b;
    blockRange(this, &a, &b);
    const QTextBlock first = document()->findBlockByNumber(a);
    const QTextBlock lastBlock = document()->findBlockByNumber(b);
    const int col = textCursor().positionInBlock();
    QTextCursor c(document());
    c.beginEditBlock();
    if (lastBlock.next().isValid()) {
        c.setPosition(first.position());
        c.setPosition(lastBlock.next().position(), QTextCursor::KeepAnchor);
    } else if (first.previous().isValid()) {
        c.setPosition(first.previous().position() + first.previous().length() - 1);
        c.setPosition(lastBlock.position() + lastBlock.length() - 1, QTextCursor::KeepAnchor);
    } else {
        c.setPosition(first.position());
        c.setPosition(lastBlock.position() + lastBlock.length() - 1, QTextCursor::KeepAnchor);
    }
    c.removeSelectedText();
    c.endEditBlock();
    QTextCursor nc(document()->findBlock(c.position()));
    nc.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qMin(col, nc.block().length() - 1));
    setTextCursor(nc);
}

void CodeEditor::indentSelection(bool outdent)
{
    int a, b;
    blockRange(this, &a, &b);
    QTextCursor c = textCursor();
    c.beginEditBlock();
    for (int i = a; i <= b; ++i) {
        QTextBlock bl = document()->findBlockByNumber(i);
        if (!outdent) {
            if (a != b && bl.text().trimmed().isEmpty()) continue;
            QTextCursor lc(bl);
            lc.insertText(QStringLiteral("    "));
        } else {
            int n = 0;
            while (n < 4 && n < bl.text().size() && bl.text().at(n) == ' ') ++n;
            if (n == 0 && !bl.text().isEmpty() && bl.text().at(0) == '\t') n = 1;
            QTextCursor lc(bl);
            lc.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, n);
            lc.removeSelectedText();
        }
    }
    c.endEditBlock();
}

// ---------------------------------------------------------------- find

QList<QTextCursor> CodeEditor::findAll(const QString &text) const
{
    QList<QTextCursor> l;
    if (text.isEmpty()) return l;
    QTextCursor c(document());
    for (;;) {
        c = document()->find(text, c, m_find->flags());
        if (c.isNull() || l.size() > 5000) break;
        l << c;
    }
    return l;
}

int CodeEditor::findMatchCount() const
{
    return findAll(m_find->m_find->text()).size();
}

void CodeEditor::showFind(bool replace)
{
    QTextCursor c = textCursor();
    if (c.hasSelection() && !c.selectedText().contains(QChar::ParagraphSeparator)) m_find->m_find->setText(c.selectedText());
    m_find->setReplaceVisible(replace);
    m_find->show();
    m_find->place();
    m_find->raise();
    (replace && !m_find->m_find->text().isEmpty() ? m_find->m_replace : m_find->m_find)->setFocus();
    m_find->m_find->selectAll();
    m_find->updateCount();
    highlightLines();
}

void CodeEditor::hideFind()
{
    m_find->hide();
    highlightLines();
    setFocus();
}

bool CodeEditor::findNext(bool backwards)
{
    const QString text = m_find->m_find->text();
    if (text.isEmpty()) return false;
    QTextDocument::FindFlags f = m_find->flags();
    if (backwards) f |= QTextDocument::FindBackward;
    QTextCursor c = document()->find(text, textCursor(), f);
    if (c.isNull()) {
        QTextCursor wrap(document());
        if (backwards) wrap.movePosition(QTextCursor::End);
        c = document()->find(text, wrap, f);
    }
    if (c.isNull()) { m_find->updateCount(); return false; }
    setTextCursor(c);
    centerCursor();
    m_find->updateCount();
    return true;
}

int CodeEditor::replaceAll(const QString &find, const QString &with)
{
    if (find.isEmpty()) return 0;
    if (m_find->m_find->text() != find) m_find->m_find->setText(find);
    QList<QTextCursor> all = findAll(find);
    QTextCursor c(document());
    c.beginEditBlock();
    foreach (QTextCursor m, all) m.insertText(with);
    c.endEditBlock();
    m_find->updateCount();
    highlightLines();
    return all.size();
}

// ---------------------------------------------------------------- folding

QTextBlock CodeEditor::foldEnd(const QTextBlock &b) const
{
    const int ind = indentOf(b);
    QTextBlock last = b;
    for (QTextBlock n = b.next(); n.isValid(); n = n.next()) {
        const int ni = indentOf(n);
        if (ni >= 0 && ni <= ind) break;
        if (ni >= 0) last = n;
    }
    return last;
}

bool CodeEditor::isFoldable(int blockNumber) const
{
    QTextBlock b = document()->findBlockByNumber(blockNumber);
    if (!b.isValid()) return false;
    const int ind = indentOf(b);
    if (ind < 0) return false;
    for (QTextBlock n = b.next(); n.isValid(); n = n.next()) {
        const int ni = indentOf(n);
        if (ni < 0) continue;
        return ni > ind;
    }
    return false;
}

bool CodeEditor::isFolded(int blockNumber) const
{
    QTextBlock b = document()->findBlockByNumber(blockNumber);
    return b.isValid() && b.next().isValid() && !b.next().isVisible() && isFoldable(blockNumber);
}

void CodeEditor::toggleFold(int blockNumber)
{
    if (!isFoldable(blockNumber)) return;
    QTextBlock b = document()->findBlockByNumber(blockNumber);
    const QTextBlock end = foldEnd(b);
    const bool show = isFolded(blockNumber);
    for (QTextBlock n = b.next(); n.isValid() && n.blockNumber() <= end.blockNumber(); n = n.next()) n.setVisible(show);
    if (!show) m_hasFolds = true;
    document()->markContentsDirty(b.position(), end.position() + end.length() - b.position());
    if (!show) {
        const int p = textCursor().position();
        if (p > b.position() + b.length() - 1 && p < end.position() + end.length()) {
            QTextCursor c(b);
            c.movePosition(QTextCursor::EndOfBlock);
            setTextCursor(c);
        }
    }
    updateLineNumberAreaWidth();
    viewport()->update();
    m_lineArea->update();
    // let the scroll bar follow the new document height
    QTimer::singleShot(0, this, [this]() { viewport()->update(); });
}

void CodeEditor::foldAll()
{
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
        if (b.isVisible() && isFoldable(b.blockNumber()) && !isFolded(b.blockNumber())) toggleFold(b.blockNumber());
}

void CodeEditor::unfoldAll()
{
    QTextBlock b = document()->begin();
    for (; b.isValid(); b = b.next()) b.setVisible(true);
    m_hasFolds = false;
    document()->markContentsDirty(0, document()->characterCount());
    viewport()->update();
    m_lineArea->update();
}

// ---------------------------------------------------------------- gutter

int CodeEditor::lineNumberAreaWidth() const
{
    int digits = QString::number(qMax(1, blockCount())).size();
    return 14 + sgabTextWidth(fontMetrics(), QStringLiteral("9")) * qMax(3, digits) + kFoldWidth;
}

void CodeEditor::updateLineNumberAreaWidth()
{
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void CodeEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy) m_lineArea->scroll(0, dy);
    else m_lineArea->update(0, rect.y(), m_lineArea->width(), rect.height());
    if (rect.contains(viewport()->rect())) updateLineNumberAreaWidth();
}

void CodeEditor::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);
    QRect cr = contentsRect();
    m_lineArea->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
    if (m_find->isVisible()) m_find->place();
}

void CodeEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    QPainter p(m_lineArea);
    p.fillRect(event->rect(), Theme::color(QStringLiteral("gutter")));
    QTextBlock block = firstVisibleBlock();
    int n = block.blockNumber();
    int top = (int)blockBoundingGeometry(block).translated(contentOffset()).top();
    int bottom = top + (int)blockBoundingRect(block).height();
    const int current = textCursor().blockNumber();
    const int numW = m_lineArea->width() - kFoldWidth;
    p.setRenderHint(QPainter::Antialiasing);
    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            if (n + 1 == m_errorLine) p.fillRect(0, top, m_lineArea->width(), bottom - top, Theme::color(QStringLiteral("danger")));
            p.setPen(n == current ? Theme::color(QStringLiteral("text")) : Theme::color(QStringLiteral("gutterText")));
            p.drawText(0, top, numW - 4, fontMetrics().height(), Qt::AlignRight, QString::number(n + 1));
            if (isFoldable(n)) {
                const bool folded = isFolded(n);
                const int cx = numW + kFoldWidth / 2, cy = top + fontMetrics().height() / 2;
                QPainterPath path;
                if (folded) { path.moveTo(cx - 2, cy - 4); path.lineTo(cx + 2, cy); path.lineTo(cx - 2, cy + 4); }
                else { path.moveTo(cx - 4, cy - 2); path.lineTo(cx, cy + 2); path.lineTo(cx + 4, cy - 2); }
                QPen pen(folded ? Theme::color(QStringLiteral("text")) : Theme::color(QStringLiteral("foldMarker")));
                pen.setWidthF(1.4);
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
            }
        }
        block = block.next();
        top = bottom;
        bottom = top + (int)blockBoundingRect(block).height();
        ++n;
    }
}

void CodeEditor::lineNumberAreaMousePress(QMouseEvent *event)
{
    QTextBlock block = firstVisibleBlock();
    int top = (int)blockBoundingGeometry(block).translated(contentOffset()).top();
    while (block.isValid()) {
        const int h = block.isVisible() ? (int)blockBoundingRect(block).height() : 0;
        if (block.isVisible() && event->pos().y() >= top && event->pos().y() < top + h) {
            if (event->pos().x() >= m_lineArea->width() - kFoldWidth && isFoldable(block.blockNumber())) {
                toggleFold(block.blockNumber());
            } else {
                // click on a line number selects the line, like VS Code
                QTextCursor c(block);
                c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
                if (c.position() == block.position()) c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                setTextCursor(c);
                setFocus();
            }
            return;
        }
        top += h;
        if (top > m_lineArea->height()) break;
        block = block.next();
    }
}

// ---------------------------------------------------------------- painting: indent guides, folds

void CodeEditor::paintEvent(QPaintEvent *e)
{
    QPlainTextEdit::paintEvent(e);
    QPainter p(viewport());
    const int spaceW = sgabTextWidth(fontMetrics(), QStringLiteral(" "));
    const qreal margin = document()->documentMargin();
    const QColor guide = Theme::color(QStringLiteral("indentGuide"));
    QTextBlock block = firstVisibleBlock();
    const QPointF off = contentOffset();
    while (block.isValid()) {
        const QRectF r = blockBoundingGeometry(block).translated(off);
        if (r.top() > e->rect().bottom()) break;
        if (block.isVisible()) {
            int ind = indentOf(block);
            if (ind < 0) {
                // blank line inside a block: the guides of the next line
                QTextBlock nb = block.next();
                while (nb.isValid() && indentOf(nb) < 0) nb = nb.next();
                QTextBlock pb = block.previous();
                while (pb.isValid() && indentOf(pb) < 0) pb = pb.previous();
                ind = qMin(nb.isValid() ? indentOf(nb) : 0, pb.isValid() ? indentOf(pb) : 0);
            }
            p.setPen(guide);
            for (int col = 0; col < ind; col += 4) {
                const qreal x = r.left() + margin + col * spaceW + 0.5;
                if (x < 0) continue;
                p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            }
            if (isFolded(block.blockNumber())) {
                // the "..." box after a folded line
                QTextCursor end(block);
                end.movePosition(QTextCursor::EndOfBlock);
                const QRect cr = cursorRect(end);
                const QRect box(cr.right() + 6, cr.top() + 2, sgabTextWidth(fontMetrics(), QStringLiteral("⋯")) + 10, cr.height() - 4);
                p.setPen(Theme::color(QStringLiteral("foldMarker")));
                p.setBrush(Theme::color(QStringLiteral("wordHighlight")));
                p.drawRoundedRect(box, 3, 3);
                p.drawText(box, Qt::AlignCenter, QStringLiteral("⋯"));
            }
        }
        block = block.next();
    }
}

// ---------------------------------------------------------------- highlights

QTextCursor CodeEditor::matchBracket(const QTextCursor &at, QTextCursor *other) const
{
    const QString open = QStringLiteral("([{"), close = QStringLiteral(")]}");
    const QString all = toPlainText();
    const int pos = at.position();
    int i = -1;
    if (pos < all.size() && (open.contains(all.at(pos)) || close.contains(all.at(pos)))) i = pos;
    else if (pos > 0 && (open.contains(all.at(pos - 1)) || close.contains(all.at(pos - 1)))) i = pos - 1;
    if (i < 0) return QTextCursor();
    const QChar c = all.at(i);
    const bool forward = open.contains(c);
    const QChar mate = forward ? close.at(open.indexOf(c)) : open.at(close.indexOf(c));
    int depth = 0;
    const int limit = 50000;
    for (int j = i, steps = 0; j >= 0 && j < all.size() && steps < limit; j += forward ? 1 : -1, ++steps) {
        if (all.at(j) == c) ++depth;
        else if (all.at(j) == mate && --depth == 0) {
            QTextCursor a(document());
            a.setPosition(i);
            a.setPosition(i + 1, QTextCursor::KeepAnchor);
            QTextCursor b(document());
            b.setPosition(j);
            b.setPosition(j + 1, QTextCursor::KeepAnchor);
            *other = b;
            return a;
        }
    }
    return QTextCursor();
}

void CodeEditor::highlightLines()
{
    QList<QTextEdit::ExtraSelection> sel;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection s;
        s.format.setBackground(Theme::color(QStringLiteral("currentLine")));
        s.format.setProperty(QTextFormat::FullWidthSelection, true);
        s.cursor = textCursor();
        s.cursor.clearSelection();
        sel << s;
    }
    if (m_errorLine > 0) {
        QTextBlock b = document()->findBlockByNumber(m_errorLine - 1);
        if (b.isValid()) {
            QTextEdit::ExtraSelection s;
            s.format.setBackground(Theme::color(QStringLiteral("errorLine")));
            s.format.setProperty(QTextFormat::FullWidthSelection, true);
            s.cursor = QTextCursor(b);
            sel << s;
        }
    }
    const QTextCursor cur = textCursor();
    // other occurrences of the word under the cursor
    if (!cur.hasSelection() && document()->characterCount() < 300000) {
        const QString line = cur.block().text();
        int p = cur.positionInBlock(), s = p, e = p;
        while (s > 0 && isWordChar(line.at(s - 1))) --s;
        while (e < line.size() && isWordChar(line.at(e))) ++e;
        const QString word = line.mid(s, e - s);
        if (word.size() >= 2 && !word.at(0).isDigit() && !Snippets::keywords(m_lang).contains(word, m_lang == QLatin1String("vba") ? Qt::CaseInsensitive : Qt::CaseSensitive)) {
            QTextDocument::FindFlags f = QTextDocument::FindWholeWords;
            if (m_lang != QLatin1String("vba")) f |= QTextDocument::FindCaseSensitively;
            QList<QTextCursor> hits;
            QTextCursor c(document());
            for (;;) {
                c = document()->find(word, c, f);
                if (c.isNull() || hits.size() > 500) break;
                hits << c;
            }
            if (hits.size() > 1)
                foreach (const QTextCursor &h, hits) {
                    QTextEdit::ExtraSelection s2;
                    s2.format.setBackground(Theme::color(QStringLiteral("wordHighlight")));
                    s2.cursor = h;
                    sel << s2;
                }
        }
    }
    // matching brackets
    QTextCursor other;
    QTextCursor br = matchBracket(cur, &other);
    if (!br.isNull()) {
        foreach (const QTextCursor &c, QList<QTextCursor>() << br << other) {
            QTextEdit::ExtraSelection s;
            s.format.setBackground(Theme::color(QStringLiteral("bracketMatch")));
            s.format.setFontWeight(QFont::Bold);
            s.cursor = c;
            sel << s;
        }
    }
    // snippet fields
    for (int i = 0; i < m_stops.size(); ++i) {
        const Stop &st = m_stops.at(i);
        if (st.index == 0) continue;
        QTextEdit::ExtraSelection s;
        s.format.setBackground(Theme::color(QStringLiteral("snippetStop")));
        if (m_activeStop >= 0 && st.index == m_stops.at(m_activeStop).index) s.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        s.cursor = QTextCursor(document());
        s.cursor.setPosition(st.start.position());
        s.cursor.setPosition(qMax(st.start.position(), st.end.position()), QTextCursor::KeepAnchor);
        if (!s.cursor.hasSelection()) continue;
        sel << s;
    }
    // find matches
    if (m_find && m_find->isVisible())
        foreach (const QTextCursor &c, findAll(m_find->m_find->text())) {
            QTextEdit::ExtraSelection s;
            s.format.setBackground(Theme::color(QStringLiteral("findMatch")));
            s.cursor = c;
            sel << s;
        }
    setExtraSelections(sel);
    m_lineArea->update();
}

// ---------------------------------------------------------------- keyboard

bool CodeEditor::handleAutoPair(QKeyEvent *e)
{
    const QString t = e->text();
    if (t.size() != 1 || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) return false;
    const QChar ch = t.at(0);
    const QString opens = QStringLiteral("([{\"'`"), closes = QStringLiteral(")]}\"'`");
    const bool vba = m_lang == QLatin1String("vba");
    if (ch == '\'' && vba) return false;
    if (ch == '`' && m_lang != QLatin1String("javascript") && m_lang != QLatin1String("r")) return false;
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int p = c.positionInBlock();
    const QChar next = p < line.size() ? line.at(p) : QChar();
    const QChar prev = p > 0 ? line.at(p - 1) : QChar();
    const bool quote = ch == '"' || ch == '\'' || ch == '`';
    // typing the closing character that is already there: step over it
    if (closes.contains(ch) && next == ch && !c.hasSelection()) {
        if (!quote || inStringOrComment(c) || prev == ch || !isWordChar(prev)) {
            c.movePosition(QTextCursor::Right);
            setTextCursor(c);
            return true;
        }
    }
    if (!opens.contains(ch)) return false;
    const QChar close = closes.at(opens.indexOf(ch));
    if (c.hasSelection()) {
        // surround the selection
        const QString s = c.selectedText();
        if (s.contains(QChar::ParagraphSeparator) && quote) return false;
        const int start = c.selectionStart();
        c.beginEditBlock();
        c.insertText(QString(ch) + s + close);
        c.endEditBlock();
        c.setPosition(start + 1);
        c.setPosition(start + 1 + s.size(), QTextCursor::KeepAnchor);
        setTextCursor(c);
        return true;
    }
    if (inStringOrComment(c)) return false;
    const bool nextOk = next.isNull() || next.isSpace() || QStringLiteral(")]},;:").contains(next);
    if (!nextOk) return false;
    if (quote && (isWordChar(prev) || prev == ch)) return false;
    c.insertText(QString(ch) + close);
    c.movePosition(QTextCursor::Left);
    setTextCursor(c);
    return true;
}

bool CodeEditor::handleEnter()
{
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int p = c.positionInBlock();
    QString indent;
    for (int i = 0; i < line.size() && (line.at(i) == ' ' || line.at(i) == '\t'); ++i) indent += line.at(i);
    const QString t = line.left(p).trimmed();
    bool open = false;
    if (m_lang == QLatin1String("vba")) {
        QString l = t.toLower();
        open = (l.startsWith(QLatin1String("sub ")) || l.startsWith(QLatin1String("function ")) || l.startsWith(QLatin1String("private sub"))
                || l.startsWith(QLatin1String("public sub")) || l.startsWith(QLatin1String("private function")) || l.startsWith(QLatin1String("public function"))
                || l.startsWith(QLatin1String("for ")) || l == QLatin1String("do") || l.startsWith(QLatin1String("do "))
                || l.startsWith(QLatin1String("while ")) || l.startsWith(QLatin1String("with ")) || l.startsWith(QLatin1String("select case"))
                || (l.startsWith(QLatin1String("if ")) && l.endsWith(QLatin1String("then"))) || l == QLatin1String("else")
                || l.startsWith(QLatin1String("elseif ")) || l.startsWith(QLatin1String("case ")));
    } else if (m_lang == QLatin1String("python")) {
        open = t.endsWith(':');
    } else {
        open = t.endsWith('{') || t.endsWith('(') || t.endsWith('[');
    }
    const QChar next = p < line.size() ? line.at(p) : QChar();
    const QChar prev = p > 0 ? line.at(p - 1) : QChar();
    c.beginEditBlock();
    // drop spaces right after the cursor (they would end up at the start of the new line)
    while (c.positionInBlock() < c.block().text().size() && c.block().text().at(c.positionInBlock()) == ' ' && !c.hasSelection())
        c.deleteChar();
    if ((prev == '{' && next == '}') || (prev == '(' && next == ')') || (prev == '[' && next == ']')) {
        // {|} -> {\n    |\n}
        c.insertText(QLatin1Char('\n') + indent + QStringLiteral("    "));
        const int keep = c.position();
        c.insertText(QLatin1Char('\n') + indent);
        c.setPosition(keep);
    } else {
        c.insertText(QLatin1Char('\n') + indent + (open ? QStringLiteral("    ") : QString()));
    }
    c.endEditBlock();
    setTextCursor(c);
    ensureCursorVisible();
    return true;
}

bool CodeEditor::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        // keep the editor's own keys from triggering menu shortcuts of the main window
        QKeyEvent *k = static_cast<QKeyEvent *>(e);
        const Qt::KeyboardModifiers m = k->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        const int key = k->key();
        const bool ctrl = m & Qt::ControlModifier;
        if ((ctrl && (key == Qt::Key_Space || key == Qt::Key_Slash || key == Qt::Key_F || key == Qt::Key_H || key == Qt::Key_J
                      || key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight || key == Qt::Key_BraceLeft || key == Qt::Key_BraceRight
                      || key == Qt::Key_Return || key == Qt::Key_Enter || (key == Qt::Key_K && (m & Qt::ShiftModifier))))
            || ((m & Qt::AltModifier) && (key == Qt::Key_Up || key == Qt::Key_Down))
            || (key == Qt::Key_Escape && (snippetActive() || m_find->isVisible() || m_paramHint->isVisible()))
            || key == Qt::Key_F3) {
            e->accept();
            return true;
        }
    }
    return QPlainTextEdit::event(e);
}

void CodeEditor::keyPressEvent(QKeyEvent *e)
{
    if (m_completer->popup()->isVisible() && snippetActive() && (e->key() == Qt::Key_Tab || e->key() == Qt::Key_Backtab)) {
        m_completer->popup()->hide();
        nextSnippetField(e->key() == Qt::Key_Backtab);
        return;
    }
    if (m_completer->popup()->isVisible()) {
        // normally the suggestion list handles these keys itself; this is for keys sent to the editor
        switch (e->key()) {
        case Qt::Key_Escape:
            m_completer->popup()->hide();
            return;
        case Qt::Key_Enter: case Qt::Key_Return: case Qt::Key_Tab:
            acceptCompletion();
            return;
        case Qt::Key_Backtab:
            e->ignore();
            return;
        default: break;
        }
    }
    const Qt::KeyboardModifiers mods = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    const bool ctrl = mods & Qt::ControlModifier, shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    const int key = e->key();
    if (isReadOnly()) {
        // a read-only view (translation preview, snippet preview): find and navigation only
        if (ctrl && !shift && key == Qt::Key_F) { showFind(false); return; }
        if (key == Qt::Key_F3) { findNext(shift); return; }
        if (key == Qt::Key_Escape && m_find->isVisible()) { hideFind(); return; }
        QPlainTextEdit::keyPressEvent(e);
        return;
    }

    // ---- commands
    if (ctrl && key == Qt::Key_Space) { if (shift) updateParameterHint(); else showCompletions(false); return; }
    if (ctrl && !shift && key == Qt::Key_J) { showCompletions(true); return; }
    if (ctrl && !shift && key == Qt::Key_F) { showFind(false); return; }
    if (ctrl && !shift && key == Qt::Key_H) { showFind(true); return; }
    if (key == Qt::Key_F3) { findNext(shift); return; }
    if (ctrl && key == Qt::Key_Slash) { toggleComment(); return; }
    if (alt && !ctrl && (key == Qt::Key_Up || key == Qt::Key_Down)) {
        if (shift) copyLines(key == Qt::Key_Up ? -1 : 1);
        else moveLines(key == Qt::Key_Up ? -1 : 1);
        return;
    }
    if (ctrl && shift && key == Qt::Key_K) { deleteLines(); return; }
    if (ctrl && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
        QTextCursor c = textCursor();
        QString indent;
        const QString line = c.block().text();
        for (int i = 0; i < line.size() && line.at(i) == ' '; ++i) indent += ' ';
        c.beginEditBlock();
        if (shift) { c.movePosition(QTextCursor::StartOfBlock); c.insertText(indent + '\n'); c.movePosition(QTextCursor::Up); c.movePosition(QTextCursor::EndOfBlock); }
        else { c.movePosition(QTextCursor::EndOfBlock); c.insertText('\n' + indent); }
        c.endEditBlock();
        setTextCursor(c);
        return;
    }
    if (ctrl && shift && (key == Qt::Key_BracketLeft || key == Qt::Key_BraceLeft)) { toggleFold(textCursor().blockNumber()); return; }
    if (ctrl && shift && (key == Qt::Key_BracketRight || key == Qt::Key_BraceRight)) {
        if (isFolded(textCursor().blockNumber())) toggleFold(textCursor().blockNumber());
        return;
    }
    if (ctrl && !shift && key == Qt::Key_BracketRight) { indentSelection(false); return; }
    if (ctrl && !shift && key == Qt::Key_BracketLeft) { indentSelection(true); return; }
    if (key == Qt::Key_Escape) {
        if (m_paramHint->isVisible()) { m_paramHint->hide(); return; }
        if (snippetActive()) { leaveSnippet(); return; }
        if (m_find->isVisible()) { hideFind(); return; }
    }

    // ---- typing
    bool handled = false;
    if (key == Qt::Key_Tab && !ctrl) {
        handled = true;
        QTextCursor c = textCursor();
        if (snippetActive()) nextSnippetField(false);
        else if (c.hasSelection() && c.selectedText().contains(QChar::ParagraphSeparator)) indentSelection(false);
        else {
            // a snippet prefix right before the cursor expands (VS Code "tab completion")
            const Context ctx = contextAt();
            bool expanded = false;
            if (!ctx.member && !ctx.prefix.isEmpty() && !c.hasSelection()) {
                QList<CodeSnippet> all = Snippets::library(m_lang);
                for (QMap<QString, QString>::const_iterator it = m_widgetNames.constBegin(); it != m_widgetNames.constEnd(); ++it)
                    all += Snippets::forWidget(m_lang, it.value(), m_widgetTypes.value(it.key()));
                foreach (const CodeSnippet &s, all)
                    if (s.prefix == ctx.prefix) { insertSnippet(s.body, ctx.prefix.size()); expanded = true; break; }
            }
            if (!expanded) {
                const int col = c.positionInBlock();
                insertPlainText(QString(4 - col % 4, ' '));
            }
        }
    } else if (key == Qt::Key_Backtab) {
        handled = true;
        if (snippetActive()) nextSnippetField(true);
        else indentSelection(true);
    } else if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !shift) {
        handled = handleEnter();
    } else if (key == Qt::Key_Backspace && !ctrl && !textCursor().hasSelection()) {
        QTextCursor c = textCursor();
        const QString line = c.block().text();
        const int p = c.positionInBlock();
        const QString pair = p > 0 && p < line.size() ? line.mid(p - 1, 2) : QString();
        if (pair == QLatin1String("()") || pair == QLatin1String("[]") || pair == QLatin1String("{}") || pair == QLatin1String("\"\"")
            || (pair == QLatin1String("''") && m_lang != QLatin1String("vba"))) {
            c.beginEditBlock();
            c.deletePreviousChar();
            c.deleteChar();
            c.endEditBlock();
            setTextCursor(c);
            handled = true;
        } else if (p > 0 && line.left(p).trimmed().isEmpty() && line.left(p).endsWith(' ')) {
            // in the indentation: back to the previous tab stop
            int n = p % 4 == 0 ? 4 : p % 4;
            n = qMin(n, p);
            c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, n);
            if (c.selectedText().trimmed().isEmpty()) { c.removeSelectedText(); handled = true; }
        }
    } else if (!ctrl) {
        handled = handleAutoPair(e);
        if (!handled && key == Qt::Key_BraceRight) {
            QTextCursor c = textCursor();
            QString line = c.block().text();
            if (line.trimmed().isEmpty() && line.endsWith(QLatin1String("    "))) {
                c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, 4);
                c.removeSelectedText();
            }
        }
    }
    if (!handled) QPlainTextEdit::keyPressEvent(e);
    if (m_pendingEdit) afterEdit();

    // ---- suggestions while typing
    const QString text = e->text();
    const bool rCode = m_lang == QLatin1String("r");
    const bool arrow = !rCode && text == QLatin1String(">") && textCursor().positionInBlock() > 1
                       && textCursor().block().text().mid(textCursor().positionInBlock() - 2, 2) == QLatin1String("->");
    const bool typedWord = !ctrl && !text.isEmpty() && (isWordChar(text.at(0)) || text == QLatin1String(rCode ? "$" : ".") || arrow || (rCode && text == QLatin1String(".")));
    const bool editKey = key == Qt::Key_Backspace || key == Qt::Key_Delete;
    if (typedWord || (editKey && completionVisible()) || (text == QLatin1String(":") && m_lang == QLatin1String("cpp") && contextAt().prefix.endsWith(QLatin1String("::")))) {
        popupCompletions(false, false);
    } else if (!(key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt)) {
        m_completer->popup()->hide();
        m_doc->hide();
    }
    // ---- parameter info
    if (text == QLatin1String("(") || text == QLatin1String(",") || (m_lang == QLatin1String("vba") && text == QLatin1String(" "))) updateParameterHint();
    else if (text == QLatin1String(")")) { updateParameterHint(); }
    else if (m_paramHint->isVisible()) updateParameterHint();
}

bool CodeEditor::eventFilter(QObject *obj, QEvent *e)
{
    if (!m_find || !m_completer || !m_doc) return QPlainTextEdit::eventFilter(obj, e);
    if (obj == m_completer->popup() && (e->type() == QEvent::Hide)) m_doc->hide();
    if (obj == m_completer->popup() && e->type() == QEvent::KeyPress && snippetActive()) {
        // in a snippet, Tab / Shift+Tab move between its fields even while suggestions are open
        QKeyEvent *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) {
            m_completer->popup()->hide();
            nextSnippetField(k->key() == Qt::Key_Backtab);
            return true;
        }
    }
    if ((obj == m_find->m_find || obj == m_find->m_replace) && e->type() == QEvent::KeyPress) {
        QKeyEvent *k = static_cast<QKeyEvent *>(e);
        if (k->key() == Qt::Key_Escape) { hideFind(); return true; }
        if (k->key() == Qt::Key_F3) { findNext(k->modifiers() & Qt::ShiftModifier); return true; }
        if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && obj == m_find->m_find) {
            findNext(k->modifiers() & Qt::ShiftModifier);
            return true;
        }
    }
    return QPlainTextEdit::eventFilter(obj, e);
}

void CodeEditor::focusOutEvent(QFocusEvent *e)
{
    if (!m_completer->popup()->isVisible()) { m_doc->hide(); m_paramHint->hide(); }
    QPlainTextEdit::focusOutEvent(e);
}

void CodeEditor::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu *menu = createStandardContextMenu(e->pos());
    if (!isReadOnly()) {
        menu->addSeparator();
        menu->addAction(tr("Suggestions\tCtrl+Space"), this, [this]() { showCompletions(false); });
        menu->addAction(tr("Insert snippet...\tCtrl+J"), this, [this]() { showCompletions(true); });
        menu->addAction(tr("Toggle comment\tCtrl+/"), this, [this]() { toggleComment(); });
        menu->addSeparator();
        menu->addAction(tr("Find\tCtrl+F"), this, [this]() { showFind(false); });
        menu->addAction(tr("Replace\tCtrl+H"), this, [this]() { showFind(true); });
    }
    menu->addSeparator();
    menu->addAction(tr("Fold all"), this, [this]() { foldAll(); });
    menu->addAction(tr("Unfold all"), this, [this]() { unfoldAll(); });
    menu->exec(e->globalPos());
    delete menu;
}

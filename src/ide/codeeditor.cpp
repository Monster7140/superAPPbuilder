#include "codeeditor.h"
#include "compat.h"
#include "snippets.h"
#include "theme.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>

// ---------------------------------------------------------------- highlighter

CodeHighlighter::CodeHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc)
{
    m_keyword.setFontWeight(QFont::Bold);
    m_api.setFontWeight(QFont::Bold);
    m_comment.setFontItalic(true);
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
    setLanguage(m_lang);   // rebuilds the rules with the new formats and highlights again
}

void CodeHighlighter::setLanguage(const QString &language)
{
    m_lang = language;
    m_rules.clear();
    const bool vba = language == QLatin1String("vba");
    const Qt::CaseSensitivity cs = vba ? Qt::CaseInsensitive : Qt::CaseSensitive;

    Rule fn;
    fn.re = QRegExp(QStringLiteral("\\b[A-Za-z_][A-Za-z0-9_]*(?=\\s*\\()"));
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
    api.re = QRegExp(QStringLiteral("\\b(app|db|excel|analysis|report|Me)\\b(?=\\s*\\.)"));
    api.fmt = m_api;
    m_rules << api;
    Rule num;
    num.re = QRegExp(QStringLiteral("\\b[0-9]+(\\.[0-9]+)?\\b"));
    num.fmt = m_number;
    m_rules << num;

    m_blockComments = !(vba || language == QLatin1String("python"));
    m_tripleQuotes = language == QLatin1String("python");
    if (vba) m_lineComment = QRegExp(QStringLiteral("(^|\\s)(')|^\\s*Rem\\b"), Qt::CaseInsensitive);
    else if (language == QLatin1String("python")) m_lineComment = QRegExp(QStringLiteral("#"));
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
        if (c == '"' || (c == '\'' && !vba) || (c == '`' && m_lang == QLatin1String("javascript"))) {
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
        else if (m_lang == QLatin1String("python")) comment = c == '#';
        else comment = c == '/' && i + 1 < text.length() && text.at(i + 1) == '/';
        if (comment) { setFormat(i, text.length() - i, m_comment); return; }
    }
}

// ---------------------------------------------------------------- line number area

class LineNumberArea : public QWidget {
public:
    explicit LineNumberArea(CodeEditor *e) : QWidget(e), m_editor(e) {}
    QSize sizeHint() const override { return QSize(m_editor->lineNumberAreaWidth(), 0); }
protected:
    void paintEvent(QPaintEvent *e) override { m_editor->lineNumberAreaPaintEvent(e); }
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
    m_model = new QStringListModel(this);
    m_completer = new QCompleter(m_model, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setModelSorting(QCompleter::CaseInsensitivelySortedModel);
    connect(m_completer, SIGNAL(activated(QString)), this, SLOT(insertCompletion(QString)));
    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::highlightLines);
    connect(Theme::instance(), &Theme::changed, this, [this]() { m_hl->applyTheme(); highlightLines(); m_lineArea->update(); });
    updateLineNumberAreaWidth();
    highlightLines();
    setLanguage(QStringLiteral("javascript"));
}

void CodeEditor::setLanguage(const QString &language)
{
    m_lang = language;
    m_hl->setLanguage(language);
    updateCompleterModel();
}

void CodeEditor::setExtraCompletions(const QStringList &words)
{
    m_extra = words;
    updateCompleterModel();
}

void CodeEditor::updateCompleterModel()
{
    QStringList w = Snippets::completionWords(m_lang) + m_extra;
    w.removeDuplicates();
    w.sort(Qt::CaseInsensitive);
    m_model->setStringList(w);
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

int CodeEditor::lineNumberAreaWidth() const
{
    int digits = QString::number(qMax(1, blockCount())).size();
    return 14 + sgabTextWidth(fontMetrics(), QStringLiteral("9")) * qMax(3, digits);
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
    setExtraSelections(sel);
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
    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            if (n + 1 == m_errorLine) p.fillRect(0, top, m_lineArea->width(), bottom - top, Theme::color(QStringLiteral("danger")));
            p.setPen(n == current ? Theme::color(QStringLiteral("text")) : Theme::color(QStringLiteral("gutterText")));
            p.drawText(0, top, m_lineArea->width() - 6, fontMetrics().height(), Qt::AlignRight, QString::number(n + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + (int)blockBoundingRect(block).height();
        ++n;
    }
}

QString CodeEditor::wordUnderCursor() const
{
    QTextCursor c = textCursor();
    QString line = c.block().text().left(c.positionInBlock());
    int i = line.size();
    while (i > 0 && (line.at(i - 1).isLetterOrNumber() || line.at(i - 1) == '_' || line.at(i - 1) == '.' || line.at(i - 1) == ':')) --i;
    return line.mid(i);
}

void CodeEditor::insertCompletion(const QString &completion)
{
    QTextCursor c = textCursor();
    QString prefix = m_completer->completionPrefix();
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, prefix.size());
    c.insertText(completion);
    setTextCursor(c);
}

void CodeEditor::keyPressEvent(QKeyEvent *e)
{
    if (m_completer->popup()->isVisible()) {
        switch (e->key()) {
        case Qt::Key_Enter: case Qt::Key_Return: case Qt::Key_Escape: case Qt::Key_Tab: case Qt::Key_Backtab:
            e->ignore();
            return;
        default: break;
        }
    }
    const bool ctrlSpace = (e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_Space;
    if (!ctrlSpace) {
        if (e->key() == Qt::Key_Tab && !(e->modifiers() & Qt::ControlModifier)) {
            QTextCursor c = textCursor();
            if (c.hasSelection()) {
                // indent selected lines
                int a = document()->findBlock(c.selectionStart()).blockNumber();
                int b = document()->findBlock(c.selectionEnd()).blockNumber();
                c.beginEditBlock();
                for (int i = a; i <= b; ++i) {
                    QTextCursor lc(document()->findBlockByNumber(i));
                    lc.insertText(QStringLiteral("    "));
                }
                c.endEditBlock();
            } else {
                insertPlainText(QStringLiteral("    "));
            }
            return;
        }
        if (e->key() == Qt::Key_Backtab) {
            QTextCursor c = textCursor();
            int a = document()->findBlock(c.selectionStart()).blockNumber();
            int b = document()->findBlock(c.selectionEnd()).blockNumber();
            c.beginEditBlock();
            for (int i = a; i <= b; ++i) {
                QTextBlock bl = document()->findBlockByNumber(i);
                int n = 0;
                while (n < 4 && n < bl.text().size() && bl.text().at(n) == ' ') ++n;
                QTextCursor lc(bl);
                lc.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, n);
                lc.removeSelectedText();
            }
            c.endEditBlock();
            return;
        }
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            QString line = textCursor().block().text();
            QString indent;
            for (int i = 0; i < line.size() && (line.at(i) == ' ' || line.at(i) == '\t'); ++i) indent += line.at(i);
            QString t = line.trimmed();
            bool open = t.endsWith('{') || t.endsWith(':') ;
            if (m_lang == QLatin1String("vba")) {
                QString l = t.toLower();
                open = (l.startsWith(QLatin1String("sub ")) || l.startsWith(QLatin1String("function ")) || l.startsWith(QLatin1String("private sub"))
                        || l.startsWith(QLatin1String("public sub")) || l.startsWith(QLatin1String("for ")) || l.startsWith(QLatin1String("do"))
                        || l.startsWith(QLatin1String("while ")) || l.startsWith(QLatin1String("with ")) || l.startsWith(QLatin1String("select case"))
                        || (l.startsWith(QLatin1String("if ")) && l.endsWith(QLatin1String("then"))) || l == QLatin1String("else")
                        || l.startsWith(QLatin1String("elseif ")) || l.startsWith(QLatin1String("case ")));
            } else if (m_lang != QLatin1String("python")) {
                open = t.endsWith('{');
            }
            QPlainTextEdit::keyPressEvent(e);
            insertPlainText(indent + (open ? QStringLiteral("    ") : QString()));
            return;
        }
        if (e->key() == Qt::Key_BraceRight) {
            QTextCursor c = textCursor();
            QString line = c.block().text();
            if (line.trimmed().isEmpty() && line.endsWith(QLatin1String("    "))) {
                c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, 4);
                c.removeSelectedText();
            }
        }
        QPlainTextEdit::keyPressEvent(e);
    }

    QString prefix = wordUnderCursor();
    const bool typedText = !e->text().isEmpty() && (e->text().at(0).isLetterOrNumber() || e->text() == QLatin1String(".") || e->text() == QLatin1String("_"));
    if (!ctrlSpace && (!typedText || prefix.size() < 3)) {
        if (!(typedText && prefix.endsWith('.') && prefix.size() > 1)) {
            m_completer->popup()->hide();
            return;
        }
    }
    if (prefix != m_completer->completionPrefix()) {
        m_completer->setCompletionPrefix(prefix);
        m_completer->popup()->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    }
    if (m_completer->completionCount() == 0 ||
        (m_completer->completionCount() == 1 && m_completer->currentCompletion() == prefix)) {
        m_completer->popup()->hide();
        return;
    }
    QRect cr = cursorRect();
    cr.setWidth(m_completer->popup()->sizeHintForColumn(0) + m_completer->popup()->verticalScrollBar()->sizeHint().width() + 8);
    m_completer->complete(cr);
}

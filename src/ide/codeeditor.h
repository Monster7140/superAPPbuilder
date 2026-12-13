#pragma once
#include <QPlainTextEdit>
#include <QRegExp>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

class QCompleter;
class QStringListModel;

// Multi-language syntax highlighter (keywords, API objects, strings, numbers, comments).
class CodeHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit CodeHighlighter(QTextDocument *doc);
    void applyTheme();
    void setLanguage(const QString &language);

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule { QRegExp re; QTextCharFormat fmt; };
    QVector<Rule> m_rules;
    QString m_lang;
    QTextCharFormat m_comment, m_string, m_number, m_keyword, m_api, m_function;
    QRegExp m_lineComment;
    bool m_blockComments = true;
    bool m_tripleQuotes = false;
};

// Code editor with line numbers, current-line and error-line highlighting, auto indent,
// soft tabs and API-aware auto completion (Ctrl+Space or after typing 3 letters / ".").
class CodeEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit CodeEditor(QWidget *parent = 0);
    void setLanguage(const QString &language);
    QString language() const { return m_lang; }
    void setExtraCompletions(const QStringList &words);   // widget names, tables...
    void setErrorLine(int line);                          // 1-based, 0 clears
    void goToLine(int line);
    void insertBlock(const QString &code);                // inserts at cursor on its own lines

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

protected:
    void resizeEvent(QResizeEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private slots:
    void updateLineNumberAreaWidth();
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightLines();
    void insertCompletion(const QString &completion);

private:
    QString wordUnderCursor() const;
    void updateCompleterModel();
    QWidget *m_lineArea;
    CodeHighlighter *m_hl;
    QCompleter *m_completer;
    QStringListModel *m_model;
    QStringList m_extra;
    QString m_lang;
    int m_errorLine = 0;
};

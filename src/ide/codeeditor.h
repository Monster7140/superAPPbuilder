#pragma once
#include <QMap>
#include <QPlainTextEdit>
#include <QRegExp>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVector>

class QCompleter;
class QLabel;
class QStandardItemModel;
class CompletionDocPanel;
class FindBar;

// Multi-language syntax highlighter (keywords, API objects, strings, numbers, comments).
class CodeHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit CodeHighlighter(QTextDocument *doc);
    void applyTheme();
    void setLanguage(const QString &language);
    void setWidgetNames(const QStringList &names);
    enum TokenKind { Plain = 0, StringToken = 1, CommentToken = 2 };
    static const int TokenProperty = QTextFormat::UserProperty + 1;

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule { QRegExp re; QTextCharFormat fmt; };
    QVector<Rule> m_rules;
    QString m_lang;
    QStringList m_widgets;
    QTextCharFormat m_comment, m_string, m_number, m_keyword, m_api, m_function, m_widget;
    QRegExp m_lineComment;
    bool m_blockComments = true;
    bool m_tripleQuotes = false;
};

// A code editor in the style of VS Code, for every script language:
//  - line numbers, folding (gutter arrows, Ctrl+Shift+[ / ]), indent guides, current line,
//    matching brackets, other occurrences of the word under the cursor
//  - IntelliSense: suggestions while typing (API members after "db." / "grid1.", widgets,
//    keywords, words of the file, snippets) with kind icons, signatures and a documentation panel;
//    Ctrl+Space shows them, Ctrl+J lists every snippet, Ctrl+Shift+Space shows parameter info
//  - snippets with tab stops: Tab / Shift+Tab move between the fields, Esc leaves
//  - auto-closing brackets and quotes, surround selection, smart Enter, Tab / Shift+Tab indent
//  - Ctrl+/ comment, Alt+Up/Down move lines, Shift+Alt+Up/Down copy lines, Ctrl+Shift+K delete
//    line, Ctrl+Enter new line below, Ctrl+F find, Ctrl+H replace, F3 / Shift+F3 next / previous
//  - hover over an API call or a widget shows what it is
class CodeEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit CodeEditor(QWidget *parent = 0);
    ~CodeEditor();
    void setLanguage(const QString &language);
    QString language() const { return m_lang; }
    void setExtraCompletions(const QStringList &words);           // forms, tables...
    void setWidgetTypes(const QMap<QString, QString> &nameToType);  // widget name -> type id
    void setNamedItems(const QStringList &forms, const QStringList &tables);
    void setErrorLine(int line);                                  // 1-based, 0 clears
    void goToLine(int line);
    void insertBlock(const QString &code);                        // inserts at cursor on its own lines

    // Snippets: inserts a body with $1 / ${1:text} / $0 fields and selects the first field.
    // replaceChars characters before the cursor (the typed prefix) are replaced.
    void insertSnippet(const QString &body, int replaceChars = 0);
    bool snippetActive() const { return !m_stops.isEmpty(); }
    bool nextSnippetField(bool backwards = false);
    void leaveSnippet();

    // Suggestions (what the popup offers at the cursor). Ctrl+Space = showCompletions().
    void showCompletions(bool snippetsOnly = false);
    QStringList completionLabels() const;                         // labels shown now, in order
    bool completionVisible() const;
    void acceptCompletion(int row = -1);                          // as Enter / Tab in the popup
    QString parameterHint() const;                                // parameter info text, if shown

    // Editing commands
    void toggleComment();
    void moveLines(int direction);                                // -1 up, +1 down
    void copyLines(int direction);
    void deleteLines();
    void showFind(bool replace = false);
    void hideFind();
    int findMatchCount() const;
    bool findNext(bool backwards = false);
    int replaceAll(const QString &find, const QString &with);

    // Folding (indentation based, works for every language)
    bool isFoldable(int blockNumber) const;
    bool isFolded(int blockNumber) const;
    void toggleFold(int blockNumber);
    void foldAll();
    void unfoldAll();

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);
    void lineNumberAreaMousePress(QMouseEvent *event);

signals:
    void snippetInserted(const QString &body);

protected:
    void resizeEvent(QResizeEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    bool event(QEvent *e) override;
    void focusOutEvent(QFocusEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    bool eventFilter(QObject *obj, QEvent *e) override;
    bool viewportEvent(QEvent *e) override;

private slots:
    void updateLineNumberAreaWidth();
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightLines();
    void completionActivated(const QModelIndex &index);
    void onContentsChanged();
    void onCursorMoved();
    void updateDocPanel();

private:
    struct Stop { int index; QTextCursor start, end; bool primary; };
    struct Context { QString object; QString prefix; bool member = false; QString widgetType; };
    Context contextAt() const;
    bool inStringOrComment(const QTextCursor &c) const;
    void fillCompletions(const Context &ctx, bool snippetsOnly);
    void popupCompletions(bool snippetsOnly, bool explicitRequest);
    void insertMember(const QString &name, const QString &signature, int kind, int replaceChars);
    bool handleAutoPair(QKeyEvent *e);
    bool handleEnter();
    void indentSelection(bool outdent);
    void selectStop(int i);
    void afterEdit();   // mirrors snippet fields, checks folds; never inside a document change
    QString commentPrefix() const;
    QTextCursor matchBracket(const QTextCursor &at, QTextCursor *other) const;
    int indentOf(const QTextBlock &b) const;
    QTextBlock foldEnd(const QTextBlock &b) const;
    void updateParameterHint();
    QString hoverText(const QPoint &pos) const;
    QString widgetTypeOf(const QString &name) const;
    QList<QTextCursor> findAll(const QString &text) const;

    QWidget *m_lineArea = 0;
    CodeHighlighter *m_hl = 0;
    QCompleter *m_completer = 0;
    QStandardItemModel *m_model = 0;
    CompletionDocPanel *m_doc = 0;
    QLabel *m_paramHint = 0;
    FindBar *m_find = 0;
    QStringList m_extra, m_forms, m_tables;
    QMap<QString, QString> m_widgetTypes;   // lower-case name -> type
    QMap<QString, QString> m_widgetNames;   // lower-case name -> name
    QString m_lang;
    int m_errorLine = 0;
    int m_prefixLen = 0;                    // characters the accepted completion replaces
    QList<Stop> m_stops;                    // the snippet being filled in
    int m_activeStop = -1;
    QTextCursor m_snippetStart, m_snippetEnd;
    bool m_mirroring = false;
    bool m_hasFolds = false;
    bool m_pendingEdit = false;
    friend class FindBar;
};

#pragma once
#include "project.h"
#include <QMap>
#include <QWidget>

class CodeEditor;
class QComboBox;
class QLabel;
class QLineEdit;
class QSplitter;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

// The code panel: script modules (each in its own language), code blocks, event handler
// generation, translation preview and syntax check.
class CodePanel : public QWidget {
    Q_OBJECT
public:
    explicit CodePanel(QWidget *parent = 0);
    void setProject(Project *project);      // reloads the module list
    void commit();                          // stores editor text into the project
    QString currentModule() const;
    void selectModule(const QString &name);
    void setCompletionNames(const QStringList &names);
    // What the editor suggests: widgets (name -> type), forms and tables of the project.
    void setCodeContext(const QMap<QString, QString> &widgetTypes, const QStringList &forms, const QStringList &tables);
    // The snippet explorer beside the editor (searchable list of every snippet).
    void setSnippetPanelVisible(bool on);
    bool snippetPanelVisible() const;
    QTreeWidget *snippetTree() const { return m_snippetTree; }
    QLineEdit *snippetSearch() const { return m_snippetSearch; }
    bool insertSnippetByPrefix(const QString &prefix);   // as a double click in the explorer
    QString cursorStatus() const;
    void insertHandler(const QString &widget, const QString &event);
    void showError(const QString &module, int line);
    CodeEditor *editor() const { return m_editor; }
    // Converts the current module's code to another language (what the language box does).
    // On failure the code stays as it is. Ctrl+Z in the editor right after goes back.
    bool convertModule(const QString &language);
    bool undoConversion();
    QString notice() const { return m_notice; }

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;

signals:
    void modified();
    void checkRequested();
    void runRequested();

private slots:
    void moduleChosen(int index);
    void languageChosen(int index);
    void addModule();
    void renameModule();
    void removeModule();
    void showTranslation();
    void buildSnippetMenu();
    void buildHandlerMenu();
    void rebuildSnippetTree();
    void filterSnippets(const QString &text);
    void snippetChosen(QTreeWidgetItem *item);
    void insertChosenSnippet();
    void updateCursorStatus();

private:
    ScriptModule *module();
    void loadEditor();
    bool findHandler(const QString &key, QString *moduleName, int *line) const;

    Project *m_project = 0;
    int m_current = -1;
    bool m_loading = false;
    QComboBox *m_modules;
    QComboBox *m_language;
    QToolButton *m_snippets;
    QToolButton *m_handlers;
    QToolButton *m_translate;

    CodeEditor *m_editor;
    QLabel *m_hint;
    QLabel *m_cursorStatus;
    QSplitter *m_split;
    QWidget *m_snippetPanel;
    QLineEdit *m_snippetSearch;
    QTreeWidget *m_snippetTree;
    CodeEditor *m_snippetPreview;
    QLabel *m_snippetInfo;
    QToolButton *m_snippetToggle;
    QMap<QString, QString> m_widgetTypes;
    QString m_notice;
    void setNotice(const QString &text, bool warning);
    struct UndoConvert { bool valid = false; QString module, language, code, converted; } m_undoConvert;
};

#pragma once
#include "project.h"
#include <QWidget>

class CodeEditor;
class QComboBox;
class QLabel;
class QToolButton;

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
    void insertHandler(const QString &widget, const QString &event);
    void showError(const QString &module, int line);
    CodeEditor *editor() const { return m_editor; }
    // Converts the current module's code to another language after showing the result
    // (original and converted side by side, plus anything that could not be converted).
    // Returns true when the converted code was applied.
    bool convertModule(const QString &language);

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
    void buildConvertMenu();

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
    QToolButton *m_convert;
    CodeEditor *m_editor;
    QLabel *m_hint;
};

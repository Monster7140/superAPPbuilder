#pragma once
// "Design with AI" window: the user describes the form they need in plain words (typos are fine),
// sees a live preview with their real data, what each part does and the generated code, refines it
// by chatting ("make the chart a pie", "add a delete button"), tries it as a running app on a copy
// of the data, then applies it to the project. Applied changes can be undone.
#include "appdesigner.h"
#include "project.h"

#include <QDialog>
#include <QPointer>

class CodeEditor;
class Database;
class DesignerCanvas;
class MainWindow;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QTabWidget;
class QTextBrowser;
class QVBoxLayout;
class RuntimeWindow;

class AiDesignerDialog : public QDialog {
    Q_OBJECT
public:
    AiDesignerDialog(MainWindow *main, QWidget *parent = 0);
    ~AiDesignerDialog();

    // Starts a conversation about a new form (empty name) or about an existing form.
    void startFor(const QString &formName);
    void refreshSetup();                       // re-detects the AI pack and settings
    AppDesigner *designer() const { return m_designer; }
    bool hasResult() const { return m_result.ok; }
    const DesignResult &result() const { return m_result; }
    QString codeLanguage() const;
    void setCodeLanguage(const QString &language);
    QTabWidget *tabs() const { return m_tabs; }
    DesignerCanvas *previewCanvas() const { return m_canvas; }

public slots:
    bool send(const QString &text = QString());  // empty = the text in the input box
    bool apply();
    bool undoApplied();
    RuntimeWindow *tryIt();
    void undoStep();
    void startOver();

private slots:
    void targetChosen(int index);
    void updateCodeView();

private:
    void addChat(const QString &who, const QString &html);
    void renderChat();
    QString m_chatHtml;   // with theme tokens, shown again when the theme changes
    void showResult();
    void updateButtons();
    void fillTargets(const QString &select);
    void fillExamples();

    MainWindow *m_main;
    AppDesigner *m_designer;
    DesignResult m_result;
    Project m_preview;
    QString m_target;                 // form being changed; empty = new form
    QString m_tempDb;
    bool m_busy = false;
    bool m_filling = false;

    QLabel *m_engineLabel;
    QCheckBox *m_useModel;
    QComboBox *m_targetBox;
    QTextBrowser *m_chat;
    QVBoxLayout *m_examplesLayout;
    QWidget *m_examples;
    QPlainTextEdit *m_input;
    QPushButton *m_send;
    QLabel *m_status;
    QTabWidget *m_tabs;
    QWidget *m_previewPage;
    DesignerCanvas *m_canvas = 0;
    QTextBrowser *m_explain;
    CodeEditor *m_code;
    QPlainTextEdit *m_layoutCode;
    QComboBox *m_language;
    QPushButton *m_undoStep, *m_tryIt, *m_apply, *m_undoApplied;
    QPointer<RuntimeWindow> m_running;
};

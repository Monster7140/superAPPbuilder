#pragma once
#include <QWidget>

class CodeEditor;
class QLabel;
class QToolButton;

// Shows the current form as editable layout code (two-way):
//  - designer edits regenerate the code (unless the user has unapplied edits),
//  - edited code is applied back to the designer (Apply, Ctrl+Return, before Run/Save).
class LayoutCodePanel : public QWidget {
    Q_OBJECT
public:
    explicit LayoutCodePanel(QWidget *parent = 0);
    void showForm(const QString &formName, const QString &code);   // replaces text, clears pending
    QString formName() const { return m_form; }
    QString code() const;
    bool hasPendingEdits() const { return m_pending; }
    void setPending(bool pending);
    void showError(const QString &message, int line);
    CodeEditor *editor() const { return m_editor; }

signals:
    void applyRequested();
    void reloadRequested();

private:
    QString m_form;
    bool m_pending = false;
    bool m_loading = false;
    CodeEditor *m_editor;
    QLabel *m_title;
    QLabel *m_status;
    QToolButton *m_apply;
};

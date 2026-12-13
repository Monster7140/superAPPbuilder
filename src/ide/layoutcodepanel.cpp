#include "theme.h"
#include "layoutcodepanel.h"
#include "codeeditor.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

LayoutCodePanel::LayoutCodePanel(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(2);
    QHBoxLayout *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 0);
    m_title = new QLabel(this);
    m_apply = new QToolButton(this);
    m_apply->setText(tr("Apply to designer"));
    m_apply->setIcon(style()->standardIcon(QStyle::SP_DialogApplyButton));
    m_apply->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_apply->setAutoRaise(true);
    m_apply->setToolTip(tr("Rebuild the form from this code (Ctrl+Return). Undo with Ctrl+Z."));
    QToolButton *reload = new QToolButton(this);
    reload->setText(tr("Reload from designer"));
    reload->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    reload->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    reload->setAutoRaise(true);
    reload->setToolTip(tr("Discard unapplied edits and show the designer's current layout"));
    bar->addWidget(m_title);
    bar->addStretch(1);
    bar->addWidget(reload);
    bar->addWidget(m_apply);
    v->addLayout(bar);

    m_editor = new CodeEditor(this);
    m_editor->setLanguage(QStringLiteral("javascript"));
    v->addWidget(m_editor, 1);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    Theme::setRole(m_status, QStringLiteral("muted")); m_status->setContentsMargins(6, 1, 6, 1);
    v->addWidget(m_status);

    QAction *applyAct = new QAction(this);
    applyAct->setShortcut(QKeySequence(Qt::CTRL + Qt::Key_Return));
    applyAct->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(applyAct);
    connect(applyAct, SIGNAL(triggered()), this, SIGNAL(applyRequested()));
    connect(m_apply, SIGNAL(clicked()), this, SIGNAL(applyRequested()));
    connect(reload, SIGNAL(clicked()), this, SIGNAL(reloadRequested()));
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_loading) return;
        m_editor->setErrorLine(0);
        setPending(true);
    });
    setPending(false);
}

void LayoutCodePanel::showForm(const QString &formName, const QString &code)
{
    m_form = formName;
    m_title->setText(tr("<b>Layout code</b> of form <b>%1</b> (JavaScript; loops, variables and maths are allowed)").arg(formName.toHtmlEscaped()));
    if (code != m_editor->toPlainText()) {
        m_loading = true;
        int pos = m_editor->textCursor().position();
        int scroll = m_editor->verticalScrollBar()->value();
        m_editor->setPlainText(code);
        QTextCursor c = m_editor->textCursor();
        c.setPosition(qMin(pos, code.size()));
        m_editor->setTextCursor(c);
        m_editor->verticalScrollBar()->setValue(scroll);
        m_loading = false;
    }
    m_editor->setErrorLine(0);
    setPending(false);
}

QString LayoutCodePanel::code() const
{
    return m_editor->toPlainText();
}

void LayoutCodePanel::setPending(bool pending)
{
    m_pending = pending;
    m_apply->setEnabled(pending);
    Theme::setRole(m_status, QStringLiteral("muted")); m_status->setContentsMargins(6, 1, 6, 1);
    m_status->setText(pending
        ? tr("Edited - press Apply (Ctrl+Return) to update the designer. Edits are also applied automatically before Run and Save.")
        : tr("In sync with the designer. Move, add or change widgets in the designer and this code follows; edit this code and the designer follows. "
             "add(type, name, x, y, width, height, {properties}); remove a line to delete a widget."));
}

void LayoutCodePanel::showError(const QString &message, int line)
{
    Theme::setRole(m_status, QStringLiteral("error"));
    m_status->setText(line > 0 ? tr("Line %1: %2").arg(line).arg(message) : message);
    if (line > 0) m_editor->setErrorLine(line);
}

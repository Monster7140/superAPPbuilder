#pragma once
#include "aiassistant.h"

#include <QPointer>
#include <QWidget>

class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTextBrowser;
class QSplitter;
class QUrl;
class QToolButton;

// The AI data assistant: a chat about the app's data, used in the builder (its own tab) and in
// running / exported apps (a dock). Works fully offline; shows what it understood, the answer,
// the SQL and the rows behind it, and clear alerts when a question cannot be answered.
class AiPanel : public QWidget {
    Q_OBJECT
public:
    explicit AiPanel(Database *db, QWidget *parent = 0);
    void setDatabase(Database *db);
    AiAssistant *assistant() const { return m_assistant; }
    void refreshSetup();
    // Asks a question as if typed (screenshots, tests). Returns the answer that was shown.
    AiAnswer askNow(const QString &question);
    // Runs a suggested action as if its chip was clicked (screenshots, tests).
    AiAnswer runActionNow(const AiAction &action);
    // Limits the assistant to these tables (the AI Assistant widget passes the tables of its app).
    void setScope(const QStringList &tables);
    void setTitle(const QString &title);
    void setResultTableVisible(bool on);
    void setAlertPopups(bool on) { m_popups = on; }   // off for screenshots / headless runs
    QTableWidget *resultTable() const { return m_table; }
    QTextBrowser *chat() const { return m_chat; }

signals:
    // "Open as report" was clicked under an action answer (the runtime shows it as a printable report).
    void reportRequested(const QString &title, const QString &html);

public slots:
    void ask();
    void clearChat();

protected:
    void showEvent(QShowEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private slots:
    void onProgress(const QString &text);
    void onDataChanged();
    void onLink(const QUrl &url);

private:
    void addAnswer(const AiAnswer &a);
    void addQuestionBubble(const QString &text);
    QString actionLinks(const QList<AiAction> &actions) const;
    bool actionsAvailable() const;
    bool darkTokens() const;
    void appendHtml(const QString &html);
    void showResult(const QueryResult &r);
    void updateStatus();
    void updateSuggestions();
    void buildSettingsMenu();
    void setBusy(bool busy);

    QPointer<Database> m_db;
    AiAssistant *m_assistant;
    QLabel *m_status;
    QToolButton *m_settings;
    QTextBrowser *m_chat;
    QTableWidget *m_table;
    QLineEdit *m_input;
    QPushButton *m_ask;
    QWidget *m_chips;
    QGridLayout *m_chipLayout;
    QLabel *m_progress;
    QString m_html;
    bool m_busy = false;
    bool m_popups = true;
    bool m_warned = false;
    QStringList m_suggestions;
    QList<AiAction> m_actions;
    bool m_actionsValid = false;
    QHash<QString, AiAnswer> m_reports;   // action answers by link id, for "Open as report"
    QLabel *m_title;
    QSplitter *m_split;
    int m_chipCols = 0;
};

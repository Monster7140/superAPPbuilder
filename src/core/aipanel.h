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
    void setAlertPopups(bool on) { m_popups = on; }   // off for screenshots / headless runs
    QTableWidget *resultTable() const { return m_table; }
    QTextBrowser *chat() const { return m_chat; }

public slots:
    void ask();
    void clearChat();

protected:
    void showEvent(QShowEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private slots:
    void onProgress(const QString &text);
    void onDataChanged();

private:
    void addAnswer(const AiAnswer &a);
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
    int m_chipCols = 0;
};

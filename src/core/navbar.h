#ifndef SGAB_NAVBAR_H
#define SGAB_NAVBAR_H

#include <QHash>
#include <QList>
#include <QString>
#include <QWidget>

class QBoxLayout;
class QLabel;
class QToolButton;

// The navigation that every page of a running app shares, like the menu of a website:
// a sidebar at the left (it folds down to its icons) or a menu bar at the top (groups become
// drop-down menus), both with Back and Forward.
class NavBar : public QWidget {
    Q_OBJECT
public:
    struct Item {
        QString form, title, icon, group;
        Item(const QString &f = QString(), const QString &t = QString(), const QString &i = QString(), const QString &g = QString())
            : form(f), title(t), icon(i), group(g) {}
    };
    enum Kind { Sidebar, TopMenu, HistoryOnly };

    NavBar(Kind kind, const QString &title, const QString &accent, bool history, QWidget *parent = 0);
    void setItems(const QList<Item> &items);
    void setCurrent(const QString &form);
    void setHistory(const QString &back, const QString &forward);     // titles of the pages; empty = there is none
    void setFolded(bool folded);
    bool isFolded() const { return m_folded; }
    QStringList forms() const;

signals:
    void requested(const QString &form);
    void backRequested();
    void forwardRequested();

protected:
    void changeEvent(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    QToolButton *button(const QString &icon, const QString &tip);
    void rebuild();
    void restyle();

    Kind m_kind;
    QString m_title, m_accent, m_current;
    bool m_folded = false, m_styling = false;
    QList<Item> m_items;
    QHash<QString, QToolButton *> m_buttons;       // form -> its button (a group's button in the top menu)
    QToolButton *m_back = 0, *m_forward = 0, *m_fold = 0;
    QLabel *m_label = 0;
    QWidget *m_list = 0;
    QBoxLayout *m_layout = 0;
};

#endif

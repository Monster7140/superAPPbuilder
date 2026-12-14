#pragma once
// Widgets for sign-in in user apps (category "Security" of the palette):
//   LoginPanel   - the sign-in card: user name, password (hidden, with a show toggle), Sign in;
//                  also "create the first administrator" and optional "create an account" modes
//   UserManager  - administrators add users, reset passwords, change roles, disable and unlock
//                  accounts, and see the sign-in history
//   UserMenu     - who is signed in (initials, name, role), Change password and Sign out
// The widgets only show and collect; AppRuntime does the checking (see auth.h).
#include "auth.h"

#include <QDialog>
#include <QFrame>
#include <QPointer>
#include <functional>

class Database;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QToolButton;

class LoginPanel : public QFrame {
    Q_OBJECT
public:
    enum Mode { SignIn, FirstAdmin, SignUp };
    explicit LoginPanel(QWidget *parent = 0, bool designMode = false);

    void setTitle(const QString &t) { m_titleText = t; updateTexts(); }
    void setSubtitle(const QString &t) { m_subtitleText = t; updateTexts(); }
    void setButtonText(const QString &t) { m_buttonText = t; updateTexts(); }
    void setUserLabel(const QString &t);
    void setPasswordLabel(const QString &t);
    void setIconName(const QString &icon);
    void setAccent(const QColor &c);
    void setSignUpAllowed(bool on);
    void setPasswordToggle(bool on);
    void setMode(Mode m);
    Mode mode() const { return m_mode; }

    QString userName() const;
    QString password() const;
    void setUserName(const QString &u);
    void showError(const QString &text);
    void showInfo(const QString &text);
    void clearMessage();
    void clearPassword();
    void setBusy(bool busy);
    void focusFirstEmpty();

signals:
    void signInRequested(const QString &user, const QString &password);
    // FirstAdmin / SignUp: the person wants a new account (the runtime checks the confirmation too)
    void createRequested(const QString &user, const QString &password, const QString &confirm, const QString &fullName);

protected:
    void paintEvent(QPaintEvent *e) override;
private:
    void submit();
    void updateTexts();
    void restyle();
    QLabel *m_icon, *m_title, *m_subtitle, *m_message;
    QLabel *m_userLabel, *m_passLabel, *m_confirmLabel, *m_nameLabel;
    QLineEdit *m_user, *m_pass, *m_confirm, *m_name;
    QPushButton *m_button, *m_switch;
    QToolButton *m_eye;
    Mode m_mode = SignIn;
    bool m_design;
    bool m_signUp = false;
    QString m_titleText, m_subtitleText, m_buttonText, m_iconName;
    QColor m_accent;
};

class UserManagerWidget : public QFrame {
    Q_OBJECT
public:
    explicit UserManagerWidget(QWidget *parent = 0, bool designMode = false);
    // currentUser: the signed-in user (only administrators may manage; the designer passes an admin)
    void setContext(Database *db, const std::function<Auth::User()> &currentUser, int minPasswordLength);
    void setTitle(const QString &t);
    void setRoles(const QStringList &roles);
    void setHistoryVisible(bool on);
    QString selectedUser() const;

public slots:
    void refresh();
    void addUser();
    void resetPassword();
    void changeRole();
    void toggleActive();
    void unlockUser();
    void removeUser();

signals:
    void changed();

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    bool allowed(QString *why = 0) const;
    void fail(const QString &text);
    QLabel *m_title, *m_status;
    QTabWidget *m_tabs;
    QTableWidget *m_table, *m_history;
    QList<QPushButton *> m_buttons;
    QPointer<Database> m_db;
    std::function<Auth::User()> m_current;
    int m_minLength = 8;
    QStringList m_roles;
    bool m_design;
};

class UserMenuWidget : public QFrame {
    Q_OBJECT
public:
    explicit UserMenuWidget(QWidget *parent = 0, bool designMode = false);
    void setUser(const QString &name, const QString &fullName, const QString &role);
    void setRoleVisible(bool on);
    void setChangePasswordVisible(bool on);
    void setAccent(const QColor &c);
signals:
    void signOutRequested();
    void changePasswordRequested();
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    QLabel *m_name, *m_role;
    QPushButton *m_change, *m_signOut;
    QString m_initials;
    QColor m_accent;
    bool m_showRole = true;
};

// "Change password": current, new and repeated new password. Returns false when cancelled.
class ChangePasswordDialog : public QDialog {
    Q_OBJECT
public:
    ChangePasswordDialog(QWidget *parent, const QString &user, bool forced);
    QString current() const;
    QString newPassword() const;
    QString confirmation() const;
    void showError(const QString &text);
private:
    QLineEdit *m_old, *m_new, *m_again;
    QLabel *m_error;
};

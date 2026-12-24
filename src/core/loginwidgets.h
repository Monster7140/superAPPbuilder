#pragma once
// Widgets for sign-in in user apps (category "Security" of the palette):
//   LoginPanel   - the sign-in card: user name, password (hidden, with a show toggle), Sign in;
//                  also "create the first administrator" and optional "create an account" modes,
//                  and Face / Fingerprint buttons (LLM edition)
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
    // The Face and Fingerprint buttons under Sign in; new accounts are then offered to set them up.
    void setKeySignIn(bool face, bool fingerprint);
    bool setUpKeysNext() const;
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
    void faceRequested();
    void fingerprintRequested();

protected:
    void paintEvent(QPaintEvent *e) override;
private:
    void submit();
    void updateTexts();
    void restyle();
    void updateKeyButtons();
    QLabel *m_icon, *m_title, *m_subtitle, *m_message;
    QLabel *m_userLabel, *m_passLabel, *m_confirmLabel, *m_nameLabel;
    QLineEdit *m_user, *m_pass, *m_confirm, *m_name;
    QPushButton *m_button, *m_switch;
    QToolButton *m_eye;
    QWidget *m_or;
    QPushButton *m_face, *m_finger;
    QCheckBox *m_next;
    Mode m_mode = SignIn;
    bool m_design;
    bool m_signUp = false;
    bool m_faceOn = false, m_fingerOn = false;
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
    void removeKeys();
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
    void setKeysVisible(bool on);        // the "Face and fingerprint" button
    void setAccent(const QColor &c);
signals:
    void signOutRequested();
    void changePasswordRequested();
    void keysRequested();
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    QLabel *m_name, *m_role;
    QPushButton *m_change, *m_keys, *m_signOut;
    QString m_initials;
    QColor m_accent;
    bool m_showRole = true;
    bool m_showKeys = false;
};

// "Face and fingerprint": what is set up for the signed-in person, with Set up and Remove. Asks for
// the password first, so nobody can add their own face at a PC that was left signed in.
class SignInKeysDialog : public QDialog {
    Q_OBJECT
public:
    struct Handlers {
        std::function<bool(const QString &password, QString *error)> confirm;     // empty = already confirmed
        std::function<bool(Auth::KeyKind kind)> isSetUp;
        std::function<QString(Auth::KeyKind kind)> problem;                        // why it cannot be set up on this PC
        std::function<bool(Auth::KeyKind kind, QWidget *parent, QString *error)> setUp;
        std::function<void(Auth::KeyKind kind)> remove;
    };
    SignInKeysDialog(QWidget *parent, const QString &person, const QList<Auth::KeyKind> &offered, const Handlers &h);
private:
    struct Row { Auth::KeyKind kind; QLabel *state; QPushButton *set, *remove; };
    void refresh();
    bool confirmed();
    Handlers m_h;
    QList<Row> m_rows;
    QLabel *m_passLabel, *m_message;
    QLineEdit *m_pass;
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

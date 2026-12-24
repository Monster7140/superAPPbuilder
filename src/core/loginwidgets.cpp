#include "loginwidgets.h"
#include "database.h"
#include "iconset.h"
#include "theme.h"
#include "compat.h"
#include <QRegExp>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
const char *kText = "#0F172A";
const char *kMuted = "#64748B";
const char *kBorder = "#E2E8F0";

// The card behind a security widget (drawn here: form style sheets leave plain frames transparent).
void paintCard(QWidget *w, qreal radius)
{
    QPainter p(w);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(kBorder), 1));
    p.setBrush(Qt::white);
    p.drawRoundedRect(QRectF(w->rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

QString initialsOf(const QString &name)
{
    QStringList parts = name.split(QRegExp(QStringLiteral("[\\s._@-]+")), SGAB_SKIP_EMPTY);
    QString s;
    foreach (const QString &p, parts) { s += p.at(0).toUpper(); if (s.size() == 2) break; }
    return s.isEmpty() ? QStringLiteral("?") : s;
}
}

// ================================================================ LoginPanel
LoginPanel::LoginPanel(QWidget *parent, bool designMode) : QFrame(parent), m_design(designMode)
{
    setObjectName(QStringLiteral("sgabLoginPanel"));
    m_titleText = tr("Sign in");
    m_buttonText = tr("Sign in");
    m_iconName = QStringLiteral("lock");
    m_accent = QColor(QStringLiteral("#2F6BED"));
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(32, 28, 32, 24);
    l->setSpacing(6);
    l->addStretch(1);
    m_icon = new QLabel(this);
    m_icon->setFixedSize(48, 48);
    m_icon->setAlignment(Qt::AlignCenter);
    l->addWidget(m_icon, 0, Qt::AlignHCenter);
    l->addSpacing(4);
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("loginTitle"));
    m_title->setAlignment(Qt::AlignHCenter);
    l->addWidget(m_title);
    m_subtitle = new QLabel(this);
    m_subtitle->setObjectName(QStringLiteral("loginSubtitle"));
    m_subtitle->setAlignment(Qt::AlignHCenter);
    m_subtitle->setWordWrap(true);
    l->addWidget(m_subtitle);
    l->addSpacing(8);
    m_message = new QLabel(this);
    m_message->setObjectName(QStringLiteral("loginMessage"));
    m_message->setWordWrap(true);
    m_message->hide();
    l->addWidget(m_message);

    auto field = [&](QLabel *&label, QLineEdit *&edit, const QString &text, const QString &name) {
        label = new QLabel(text, this);
        label->setObjectName(QStringLiteral("loginLabel"));
        edit = new QLineEdit(this);
        edit->setObjectName(name);
        edit->setMinimumHeight(34);
        l->addWidget(label);
        l->addWidget(edit);
    };
    field(m_nameLabel, m_name, tr("Full name (optional)"), QStringLiteral("loginFullName"));
    field(m_userLabel, m_user, tr("User name"), QStringLiteral("loginUser"));
    field(m_passLabel, m_pass, tr("Password"), QStringLiteral("loginPassword"));
    field(m_confirmLabel, m_confirm, tr("Repeat the password"), QStringLiteral("loginConfirm"));
    m_user->setMaxLength(64);
    m_pass->setMaxLength(256);
    m_confirm->setMaxLength(256);
    m_pass->setEchoMode(QLineEdit::Password);
    m_confirm->setEchoMode(QLineEdit::Password);
    // no copying the hidden password out of the boxes, no input method keeping it
    m_pass->setContextMenuPolicy(Qt::NoContextMenu);
    m_confirm->setContextMenuPolicy(Qt::NoContextMenu);
    m_pass->setAttribute(Qt::WA_InputMethodEnabled, false);
    m_confirm->setAttribute(Qt::WA_InputMethodEnabled, false);
    m_user->setPlaceholderText(tr("e.g. alex"));
    m_eye = new QToolButton(m_pass);
    m_eye->setObjectName(QStringLiteral("loginEye"));
    m_eye->setCursor(Qt::PointingHandCursor);
    m_eye->setCheckable(true);
    m_eye->setToolTip(tr("Show the password while the button is down"));
    m_eye->setIcon(IconSet::icon(QStringLiteral("eye"), QColor(kMuted)));
    m_eye->setFocusPolicy(Qt::NoFocus);
    // shown only while held down, so the password is never left visible on the screen
    connect(m_eye, &QToolButton::pressed, this, [this]() { m_pass->setEchoMode(QLineEdit::Normal); m_eye->setIcon(IconSet::icon(QStringLiteral("eye-off"), QColor(kMuted))); });
    connect(m_eye, &QToolButton::released, this, [this]() { m_pass->setEchoMode(QLineEdit::Password); m_eye->setChecked(false); m_eye->setIcon(IconSet::icon(QStringLiteral("eye"), QColor(kMuted))); });
    QHBoxLayout *el = new QHBoxLayout(m_pass);
    el->setContentsMargins(0, 0, 4, 0);
    el->addStretch(1);
    el->addWidget(m_eye);
    m_pass->setTextMargins(0, 0, 26, 0);

    l->addSpacing(10);
    m_button = new QPushButton(this);
    m_button->setObjectName(QStringLiteral("loginButton"));
    m_button->setMinimumHeight(38);
    m_button->setCursor(Qt::PointingHandCursor);
    m_button->setDefault(true);
    m_next = new QCheckBox(tr("Set up face or fingerprint sign-in next"), this);
    m_next->setObjectName(QStringLiteral("loginSetUpNext"));
    m_next->setChecked(true);
    l->addWidget(m_next);
    l->addWidget(m_button);
    // ---- or ---- [Face] [Fingerprint]
    m_or = new QWidget(this);
    QVBoxLayout *ol = new QVBoxLayout(m_or);
    ol->setContentsMargins(0, 6, 0, 0);
    ol->setSpacing(8);
    QHBoxLayout *line = new QHBoxLayout;
    for (int i = 0; i < 3; ++i) {
        if (i == 1) {
            QLabel *t = new QLabel(tr("or sign in with"), m_or);
            t->setObjectName(QStringLiteral("loginSubtitle"));
            line->addWidget(t);
        } else {
            QFrame *f = new QFrame(m_or);
            f->setObjectName(QStringLiteral("loginLine"));
            f->setFixedHeight(1);
            line->addWidget(f, 1);
        }
    }
    ol->addLayout(line);
    QHBoxLayout *kl = new QHBoxLayout;
    kl->setSpacing(8);
    m_face = new QPushButton(tr("Face"), m_or);
    m_face->setObjectName(QStringLiteral("loginFace"));
    m_face->setToolTip(tr("Look into the camera to sign in"));
    m_finger = new QPushButton(tr("Fingerprint"), m_or);
    m_finger->setObjectName(QStringLiteral("loginFingerprint"));
    m_finger->setToolTip(tr("Sign in with the fingerprint reader (Windows Hello)"));
    foreach (QPushButton *b, QList<QPushButton *>() << m_face << m_finger) {
        b->setMinimumHeight(38);
        b->setIconSize(QSize(20, 20));
        b->setCursor(Qt::PointingHandCursor);
        b->setAutoDefault(false);
        kl->addWidget(b, 1);
    }
    ol->addLayout(kl);
    l->addWidget(m_or);
    m_switch = new QPushButton(this);
    m_switch->setObjectName(QStringLiteral("loginSwitch"));
    m_switch->setCursor(Qt::PointingHandCursor);
    m_switch->setFlat(true);
    l->addWidget(m_switch, 0, Qt::AlignHCenter);
    l->addStretch(1);

    connect(m_button, &QPushButton::clicked, this, [this]() { submit(); });
    connect(m_user, &QLineEdit::returnPressed, this, [this]() { if (m_pass->text().isEmpty()) m_pass->setFocus(); else submit(); });
    connect(m_pass, &QLineEdit::returnPressed, this, [this]() { if (m_mode == SignIn) submit(); else m_confirm->setFocus(); });
    connect(m_confirm, &QLineEdit::returnPressed, this, [this]() { submit(); });
    connect(m_face, &QPushButton::clicked, this, [this]() { if (!m_design) { clearMessage(); emit faceRequested(); } });
    connect(m_finger, &QPushButton::clicked, this, [this]() { if (!m_design) { clearMessage(); emit fingerprintRequested(); } });
    connect(m_switch, &QPushButton::clicked, this, [this]() { setMode(m_mode == SignIn ? SignUp : SignIn); });
    if (designMode) {
        foreach (QLineEdit *e, findChildren<QLineEdit *>()) e->setEnabled(false);
        m_user->setText(QStringLiteral("alex"));
        m_pass->setText(QStringLiteral("password"));
    }
    QGraphicsDropShadowEffect *sh = new QGraphicsDropShadowEffect(this);
    sh->setBlurRadius(28);
    sh->setOffset(0, 6);
    sh->setColor(QColor(15, 23, 42, 40));
    setGraphicsEffect(sh);
    setMode(SignIn);
    restyle();
}

void LoginPanel::paintEvent(QPaintEvent *) { paintCard(this, 16); }

void LoginPanel::setUserLabel(const QString &t) { m_userLabel->setText(t); }
void LoginPanel::setPasswordLabel(const QString &t) { m_passLabel->setText(t); }
void LoginPanel::setIconName(const QString &icon) { m_iconName = icon; restyle(); }
void LoginPanel::setAccent(const QColor &c) { if (c.isValid()) { m_accent = c; restyle(); } }
void LoginPanel::setSignUpAllowed(bool on) { m_signUp = on; setMode(m_mode == SignUp && !on ? SignIn : m_mode); }
void LoginPanel::setPasswordToggle(bool on) { m_eye->setVisible(on); m_pass->setTextMargins(0, 0, on ? 26 : 0, 0); }

void LoginPanel::setKeySignIn(bool face, bool fingerprint)
{
    m_faceOn = face && Auth::keysSupported();
    m_fingerOn = fingerprint && Auth::keysSupported();
    updateKeyButtons();
}

void LoginPanel::updateKeyButtons()
{
    const bool any = m_faceOn || m_fingerOn;
    m_face->setVisible(m_faceOn);
    m_finger->setVisible(m_fingerOn);
    m_or->setVisible(any && m_mode == SignIn);
    m_next->setVisible(any && m_mode != SignIn);
}

bool LoginPanel::setUpKeysNext() const { return (m_faceOn || m_fingerOn) && m_next->isChecked(); }

void LoginPanel::setMode(Mode m)
{
    m_mode = m;
    const bool create = m != SignIn;
    m_confirm->setVisible(create);
    m_confirmLabel->setVisible(create);
    m_name->setVisible(create);
    m_nameLabel->setVisible(create);
    m_switch->setVisible(m_signUp && m != FirstAdmin);
    m_confirm->clear();
    clearMessage();
    updateKeyButtons();
    updateTexts();
}

void LoginPanel::updateTexts()
{
    if (m_mode == FirstAdmin) {
        m_title->setText(tr("Create the administrator account"));
        m_subtitle->setText(tr("This app has no users yet. The account you create now can add other users and manage them."));
        m_button->setText(tr("Create account and sign in"));
    } else if (m_mode == SignUp) {
        m_title->setText(tr("Create an account"));
        m_subtitle->setText(tr("Choose a user name and a password."));
        m_button->setText(tr("Create account"));
        m_switch->setText(tr("I already have an account"));
    } else {
        m_title->setText(m_titleText);
        m_subtitle->setText(m_subtitleText);
        m_subtitle->setVisible(!m_subtitleText.isEmpty());
        m_button->setText(m_buttonText);
        m_switch->setText(tr("Create an account"));
    }
    if (m_mode != SignIn) m_subtitle->setVisible(true);
}

void LoginPanel::restyle()
{
    QColor soft = m_accent;
    soft.setAlpha(28);
    QPixmap tile(96, 96);
    tile.setDevicePixelRatio(2.0);
    tile.fill(Qt::transparent);
    {
        QPainter p(&tile);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(soft);
        p.drawRoundedRect(QRectF(0, 0, 48, 48), 14, 14);
        IconSet::paint(&p, m_iconName.isEmpty() ? QStringLiteral("lock") : m_iconName, QRectF(12, 12, 24, 24), m_accent, 2.0);
    }
    m_icon->setPixmap(tile);
    m_face->setIcon(IconSet::icon(QStringLiteral("scan-face"), m_accent));
    m_finger->setIcon(IconSet::icon(QStringLiteral("fingerprint-pattern"), m_accent));
    const QString a = m_accent.name();
    const QString hover = m_accent.darker(112).name();
    setStyleSheet(QStringLiteral(
        "QFrame#sgabLoginPanel { background: #FFFFFF; border: 1px solid %3; border-radius: 16px; }"
        "QLabel { background: transparent; border: none; }"
        "QLabel#loginTitle { color: %4; font-size: 16pt; font-weight: 600; }"
        "QLabel#loginSubtitle { color: %5; }"
        "QLabel#loginLabel { color: %4; font-weight: 600; margin-top: 4px; }"
        "QLabel#loginMessage[kind=\"error\"] { background: #FEF2F2; color: #B91C1C; border: 1px solid #FECACA; border-radius: 8px; padding: 8px 10px; }"
        "QLabel#loginMessage[kind=\"info\"] { background: #EFF6FF; color: #1E3A8A; border: 1px solid #BFDBFE; border-radius: 8px; padding: 8px 10px; }"
        "QLineEdit { background: #FFFFFF; color: %4; border: 1px solid #CBD5E1; border-radius: 8px; padding: 4px 10px; selection-background-color: %1; }"
        "QLineEdit:focus { border: 2px solid %1; padding: 3px 9px; }"
        "QLineEdit:disabled { background: #F8FAFC; color: %5; }"
        "QToolButton#loginEye { border: none; background: transparent; padding: 2px; }"
        "QPushButton#loginButton { background: %1; color: white; border: none; border-radius: 8px; font-weight: 600; padding: 6px 14px; }"
        "QPushButton#loginButton:hover { background: %2; }"
        "QPushButton#loginButton:disabled { background: #94A3B8; }"
        "QFrame#loginLine { background: %3; border: none; }"
        "QCheckBox { background: transparent; color: %4; }"
        "QPushButton#loginFace, QPushButton#loginFingerprint { background: #FFFFFF; color: %4; border: 1px solid #CBD5E1; border-radius: 8px; font-weight: 600; padding: 6px 10px; }"
        "QPushButton#loginFace:hover, QPushButton#loginFingerprint:hover { background: #F8FAFC; border-color: %1; }"
        "QPushButton#loginSwitch { color: %1; background: transparent; border: none; padding: 4px 8px; }"
        "QPushButton#loginSwitch:hover { text-decoration: underline; }")
                      .arg(a, hover, QLatin1String(kBorder), QLatin1String(kText), QLatin1String(kMuted)));
}

QString LoginPanel::userName() const { return m_user->text().trimmed(); }
QString LoginPanel::password() const { return m_pass->text(); }
void LoginPanel::setUserName(const QString &u) { m_user->setText(u); }

void LoginPanel::showError(const QString &text)
{
    m_message->setStyleSheet(QStringLiteral("background: #FEF2F2; color: #B91C1C; border: 1px solid #FECACA; border-radius: 8px; padding: 8px 10px;"));
    m_message->setText(text);
    m_message->show();
    m_message->updateGeometry();
}

void LoginPanel::showInfo(const QString &text)
{
    m_message->setStyleSheet(QStringLiteral("background: #EFF6FF; color: #1E3A8A; border: 1px solid #BFDBFE; border-radius: 8px; padding: 8px 10px;"));
    m_message->setText(text);
    m_message->show();
    m_message->updateGeometry();
}

void LoginPanel::clearMessage() { m_message->hide(); m_message->clear(); }

void LoginPanel::clearPassword()
{
    m_pass->clear();
    m_confirm->clear();
}

void LoginPanel::setBusy(bool busy)
{
    m_button->setEnabled(!busy);
    m_face->setEnabled(!busy);
    m_finger->setEnabled(!busy);
    if (busy) QApplication::setOverrideCursor(Qt::WaitCursor);
    else QApplication::restoreOverrideCursor();
}

void LoginPanel::focusFirstEmpty()
{
    if (m_mode != SignIn && m_name->isVisible() && m_user->text().isEmpty()) m_name->setFocus();
    else if (m_user->text().isEmpty()) m_user->setFocus();
    else m_pass->setFocus();
}

void LoginPanel::submit()
{
    if (m_design) return;
    if (userName().isEmpty()) { showError(tr("Enter your user name.")); m_user->setFocus(); return; }
    if (m_pass->text().isEmpty()) { showError(tr("Enter your password.")); m_pass->setFocus(); return; }
    if (m_mode == SignIn) emit signInRequested(userName(), m_pass->text());
    else emit createRequested(userName(), m_pass->text(), m_confirm->text(), m_name->text().trimmed());
}

// ================================================================ UserManagerWidget
UserManagerWidget::UserManagerWidget(QWidget *parent, bool designMode) : QFrame(parent), m_design(designMode)
{
    setObjectName(QStringLiteral("sgabUserManager"));
    m_roles << QStringLiteral("admin") << QStringLiteral("user") << QStringLiteral("viewer");
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(12, 10, 12, 10);
    l->setSpacing(8);
    QHBoxLayout *head = new QHBoxLayout;
    QLabel *icon = new QLabel(this);
    icon->setPixmap(IconSet::pixmap(QStringLiteral("users"), QColor(QStringLiteral("#2F6BED")), 20, 2.0, devicePixelRatioF()));
    head->addWidget(icon);
    m_title = new QLabel(tr("Users"), this);
    m_title->setObjectName(QStringLiteral("umTitle"));
    head->addWidget(m_title);
    head->addStretch(1);
    l->addLayout(head);
    QHBoxLayout *bar = new QHBoxLayout;
    bar->setSpacing(6);
    struct B { const char *text; const char *icon; const char *slot; } buttons[] = {
        {"Add user", "user-plus", SLOT(addUser())}, {"Reset password", "key", SLOT(resetPassword())},
        {"Role", "shield", SLOT(changeRole())}, {"Disable / enable", "user-cog", SLOT(toggleActive())},
        {"Unlock", "lock-open", SLOT(unlockUser())},
        {"Remove face / fingerprint", "fingerprint-pattern", SLOT(removeKeys())}, {"Remove", "trash-2", SLOT(removeUser())}};
    for (size_t i = 0; i < sizeof buttons / sizeof buttons[0]; ++i) {
        QPushButton *b = new QPushButton(tr(buttons[i].text), this);
        if (IconSet::has(QLatin1String(buttons[i].icon))) b->setIcon(IconSet::icon(QLatin1String(buttons[i].icon), QColor(i == 0 ? "#FFFFFF" : "#334155")));
        b->setObjectName(i == 0 ? QStringLiteral("umPrimary") : QStringLiteral("umButton"));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, SIGNAL(clicked()), this, buttons[i].slot);
        if (QLatin1String(buttons[i].icon) == QLatin1String("fingerprint-pattern")) { b->setText(tr("Face / finger")); b->setToolTip(tr("Remove the face and fingerprint sign-in of the selected user")); b->setVisible(Auth::keysSupported()); }
        bar->addWidget(b);
        m_buttons << b;
    }
    bar->addStretch(1);
    l->addLayout(bar);
    m_tabs = new QTabWidget(this);
    m_table = new QTableWidget(0, 5, this);
    m_table->setHorizontalHeaderLabels(QStringList() << tr("User") << tr("Full name") << tr("Role") << tr("Status") << tr("Last sign-in"));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setAlternatingRowColors(true);
    m_tabs->addTab(m_table, tr("Accounts"));
    m_history = new QTableWidget(0, 3, this);
    m_history->setHorizontalHeaderLabels(QStringList() << tr("When") << tr("User") << tr("What happened"));
    m_history->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_history->verticalHeader()->hide();
    m_history->horizontalHeader()->setStretchLastSection(true);
    m_tabs->addTab(m_history, tr("Sign-in history"));
    l->addWidget(m_tabs, 1);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("umStatus"));
    m_status->setWordWrap(true);
    l->addWidget(m_status);
    setStyleSheet(QStringLiteral(
        "QFrame#sgabUserManager { background: #FFFFFF; border: 1px solid %1; border-radius: 12px; }"
        "QLabel { background: transparent; border: none; }"
        "QLabel#umTitle { color: %2; font-size: 12pt; font-weight: 600; }"
        "QLabel#umStatus { color: %3; }"
        "QPushButton#umPrimary { background: #2F6BED; color: white; border: none; border-radius: 7px; padding: 5px 12px; font-weight: 600; }"
        "QPushButton#umPrimary:hover { background: #2559C9; }"
        "QPushButton#umButton { background: #F1F5F9; color: #334155; border: 1px solid %1; border-radius: 7px; padding: 5px 10px; }"
        "QPushButton#umButton:hover { background: #E2E8F0; }"
        "QPushButton:disabled { color: #94A3B8; }")
                      .arg(QLatin1String(kBorder), QLatin1String(kText), QLatin1String(kMuted)));
    if (designMode) {
        const char *rows[][5] = {{"admin", "Alex Morgan", "admin", "Active", "2024-06-03 09:12"},
                                 {"sam", "Sam Lee", "user", "Active", "2024-06-02 17:40"},
                                 {"kim", "Kim Novak", "viewer", "Disabled", ""}};
        m_table->setRowCount(3);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 5; ++c) m_table->setItem(r, c, new QTableWidgetItem(QLatin1String(rows[r][c])));
        foreach (QPushButton *b, m_buttons) b->setEnabled(false);
        m_status->setText(tr("In the running app administrators manage the users here."));
    }
    m_table->resizeColumnsToContents();
}

void UserManagerWidget::paintEvent(QPaintEvent *) { paintCard(this, 12); }

void UserManagerWidget::setContext(Database *db, const std::function<Auth::User()> &currentUser, int minPasswordLength)
{
    m_db = db;
    m_current = currentUser;
    m_minLength = minPasswordLength;
    refresh();
}

void UserManagerWidget::setTitle(const QString &t) { m_title->setText(t); }
void UserManagerWidget::setRoles(const QStringList &roles)
{
    QStringList r;
    foreach (const QString &s, roles) if (!s.trimmed().isEmpty() && !r.contains(s.trimmed().toLower())) r << s.trimmed().toLower();
    if (!r.contains(QStringLiteral("admin"))) r.prepend(QStringLiteral("admin"));
    m_roles = r;
}
void UserManagerWidget::setHistoryVisible(bool on) { m_tabs->tabBar()->setVisible(on); if (!on) m_tabs->setCurrentIndex(0); }

bool UserManagerWidget::allowed(QString *why) const
{
    if (m_design) return false;
    if (!m_db) { if (why) *why = tr("No database."); return false; }
    Auth::User u = m_current ? m_current() : Auth::User();
    if (!u.isAdmin()) { if (why) *why = tr("Only administrators can manage users. Sign in with an administrator account."); return false; }
    return true;
}

void UserManagerWidget::fail(const QString &text)
{
    m_status->setText(QStringLiteral("<span style='color:#B91C1C'>%1</span>").arg(text.toHtmlEscaped()));
}

QString UserManagerWidget::selectedUser() const
{
    int r = m_table->currentRow();
    return r >= 0 && m_table->item(r, 0) ? m_table->item(r, 0)->text() : QString();
}

void UserManagerWidget::refresh()
{
    if (m_design) return;
    QString why;
    const bool ok = allowed(&why);
    foreach (QPushButton *b, m_buttons) b->setEnabled(ok);
    const QString keep = selectedUser();
    m_table->setRowCount(0);
    m_history->setRowCount(0);
    if (!ok) { m_status->setText(why); return; }
    Auth::UserStore store(m_db);
    store.ensure();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QList<Auth::User> users = store.users();
    const QList<Auth::SignInKey> faces = store.keys(Auth::FaceKey), fingers = store.keys(Auth::FingerprintKey);
    m_table->setRowCount(users.size());
    for (int i = 0; i < users.size(); ++i) {
        const Auth::User &u = users.at(i);
        QString status = !u.active ? tr("Disabled") : (u.lockedUntil.isValid() && u.lockedUntil > now) ? tr("Locked") : tr("Active");
        if (u.mustChange && u.active) status += tr(" (must change password)");
        if (Auth::keysSupported()) {
            QStringList also;
            foreach (const Auth::SignInKey &k, faces) if (k.user.compare(u.name, Qt::CaseInsensitive) == 0) also << tr("face");
            foreach (const Auth::SignInKey &k, fingers) if (k.user.compare(u.name, Qt::CaseInsensitive) == 0) also << tr("fingerprint");
            if (!also.isEmpty()) status += tr(", uses %1").arg(also.join(tr(" and ")));
        }
        const QStringList cells = QStringList() << u.name << u.fullName << u.role << status
                                                << (u.lastLogin.isValid() ? u.lastLogin.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString());
        for (int c = 0; c < cells.size(); ++c) {
            QTableWidgetItem *it = new QTableWidgetItem(cells.at(c));
            if (c == 3 && !u.active) it->setForeground(QColor(QStringLiteral("#B91C1C")));
            if (c == 2 && u.isAdmin()) { QFont f = it->font(); f.setBold(true); it->setFont(f); }
            m_table->setItem(i, c, it);
        }
        if (u.name.compare(keep, Qt::CaseInsensitive) == 0) m_table->selectRow(i);
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    QVariantList h = store.history(200);
    m_history->setRowCount(h.size());
    for (int i = 0; i < h.size(); ++i) {
        QVariantMap m = h.at(i).toMap();
        m_history->setItem(i, 0, new QTableWidgetItem(m.value(QStringLiteral("at")).toString()));
        m_history->setItem(i, 1, new QTableWidgetItem(m.value(QStringLiteral("user")).toString()));
        m_history->setItem(i, 2, new QTableWidgetItem(m.value(QStringLiteral("event")).toString()));
    }
    m_history->resizeColumnsToContents();
    m_history->horizontalHeader()->setStretchLastSection(true);
    m_status->setText(tr("%n account(s). Passwords are stored only as salted PBKDF2-SHA256 hashes.", 0, users.size()));
}

void UserManagerWidget::addUser()
{
    if (!allowed()) return;
    QDialog d(this);
    d.setWindowTitle(tr("Add user"));
    QFormLayout *f = new QFormLayout(&d);
    QLineEdit *name = new QLineEdit(&d), *full = new QLineEdit(&d), *pw = new QLineEdit(&d), *pw2 = new QLineEdit(&d);
    pw->setEchoMode(QLineEdit::Password);
    pw2->setEchoMode(QLineEdit::Password);
    QComboBox *role = new QComboBox(&d);
    role->setEditable(true);
    role->addItems(m_roles);
    role->setCurrentText(m_roles.contains(QStringLiteral("user")) ? QStringLiteral("user") : m_roles.value(0));
    QCheckBox *must = new QCheckBox(tr("Must choose a new password at first sign-in"), &d);
    must->setChecked(true);
    QLabel *err = new QLabel(&d);
    err->setStyleSheet(QStringLiteral("color:#B91C1C"));
    err->setWordWrap(true);
    f->addRow(tr("User name"), name);
    f->addRow(tr("Full name"), full);
    f->addRow(tr("Role"), role);
    f->addRow(tr("Password"), pw);
    f->addRow(tr("Repeat password"), pw2);
    f->addRow(QString(), must);
    f->addRow(err);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &d, [&]() {
        if (pw->text() != pw2->text()) { err->setText(tr("The two passwords are not the same.")); return; }
        Auth::UserStore store(m_db);
        QString e;
        if (!store.addUser(name->text(), pw->text(), role->currentText(), full->text(), m_minLength, &e)) { err->setText(e); return; }
        if (must->isChecked()) m_db->query(QStringLiteral("UPDATE _sgab_users SET must_change = 1 WHERE username = ?"), QVariantList() << name->text().trimmed());
        d.accept();
    });
    if (d.exec() != QDialog::Accepted) return;
    refresh();
    m_status->setText(tr("Added %1.").arg(name->text().trimmed()));
    emit changed();
}

void UserManagerWidget::resetPassword()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    QDialog d(this);
    d.setWindowTitle(tr("Reset the password of %1").arg(u));
    QFormLayout *f = new QFormLayout(&d);
    QLineEdit *pw = new QLineEdit(&d), *pw2 = new QLineEdit(&d);
    pw->setEchoMode(QLineEdit::Password);
    pw2->setEchoMode(QLineEdit::Password);
    QCheckBox *must = new QCheckBox(tr("Must choose a new password at next sign-in"), &d);
    must->setChecked(true);
    QLabel *err = new QLabel(&d);
    err->setStyleSheet(QStringLiteral("color:#B91C1C"));
    err->setWordWrap(true);
    f->addRow(tr("New password"), pw);
    f->addRow(tr("Repeat password"), pw2);
    f->addRow(QString(), must);
    f->addRow(err);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &d, [&]() {
        if (pw->text() != pw2->text()) { err->setText(tr("The two passwords are not the same.")); return; }
        Auth::UserStore store(m_db);
        QString e;
        if (!store.setPassword(u, pw->text(), m_minLength, &e, must->isChecked())) { err->setText(e); return; }
        d.accept();
    });
    if (d.exec() != QDialog::Accepted) return;
    refresh();
    m_status->setText(tr("The password of %1 was reset.").arg(u));
    emit changed();
}

void UserManagerWidget::changeRole()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    Auth::UserStore store(m_db);
    const QString cur = store.user(u).role;
    bool ok = false;
    QString r = QInputDialog::getItem(this, tr("Role"), tr("Role of %1:").arg(u), m_roles, qMax(0, m_roles.indexOf(cur)), true, &ok);
    if (!ok) return;
    QString e;
    if (!store.setRole(u, r, &e)) { fail(e); return; }
    refresh();
    m_status->setText(tr("%1 is now %2.").arg(u, r.trimmed().toLower()));
    emit changed();
}

void UserManagerWidget::toggleActive()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    Auth::User me = m_current ? m_current() : Auth::User();
    Auth::UserStore store(m_db);
    Auth::User target = store.user(u);
    if (target.active && me.name.compare(u, Qt::CaseInsensitive) == 0) { fail(tr("You cannot disable your own account.")); return; }
    QString e;
    if (!store.setActive(u, !target.active, &e)) { fail(e); return; }
    refresh();
    m_status->setText(target.active ? tr("%1 is disabled and cannot sign in.").arg(u) : tr("%1 can sign in again.").arg(u));
    emit changed();
}

void UserManagerWidget::unlockUser()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    Auth::UserStore store(m_db);
    store.unlock(u);
    refresh();
    m_status->setText(tr("%1 is unlocked.").arg(u));
    emit changed();
}

void UserManagerWidget::removeKeys()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    if (!Auth::UserStore(m_db).removeKeys(u)) { m_status->setText(tr("%1 has no face or fingerprint sign-in.").arg(u)); return; }
    refresh();
    m_status->setText(tr("%1 signs in with the password only now.").arg(u));
    emit changed();
}

void UserManagerWidget::removeUser()
{
    if (!allowed()) return;
    const QString u = selectedUser();
    if (u.isEmpty()) { fail(tr("Select a user first.")); return; }
    Auth::User me = m_current ? m_current() : Auth::User();
    if (me.name.compare(u, Qt::CaseInsensitive) == 0) { fail(tr("You cannot remove your own account.")); return; }
    if (QMessageBox::question(this, tr("Remove user"), tr("Remove the account %1? This cannot be undone.").arg(u)) != QMessageBox::Yes) return;
    Auth::UserStore store(m_db);
    QString e;
    if (!store.removeUser(u, &e)) { fail(e); return; }
    refresh();
    m_status->setText(tr("Removed %1.").arg(u));
    emit changed();
}

// ================================================================ UserMenuWidget
UserMenuWidget::UserMenuWidget(QWidget *parent, bool designMode) : QFrame(parent)
{
    setObjectName(QStringLiteral("sgabUserMenu"));
    m_accent = QColor(QStringLiteral("#2F6BED"));
    QHBoxLayout *l = new QHBoxLayout(this);
    l->setContentsMargins(46, 4, 8, 4);
    l->setSpacing(6);
    QVBoxLayout *who = new QVBoxLayout;
    who->setSpacing(0);
    m_name = new QLabel(this);
    m_name->setObjectName(QStringLiteral("umName"));
    m_role = new QLabel(this);
    m_role->setObjectName(QStringLiteral("umRole"));
    m_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_role->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    who->addWidget(m_name);
    who->addWidget(m_role);
    l->addLayout(who, 1);
    m_change = new QPushButton(this);
    m_change->setObjectName(QStringLiteral("umLink"));
    m_change->setToolTip(tr("Change password"));
    m_change->setIcon(IconSet::icon(QStringLiteral("key"), QColor(kMuted)));
    m_change->setCursor(Qt::PointingHandCursor);
    m_keys = new QPushButton(this);
    m_keys->setObjectName(QStringLiteral("umLink"));
    m_keys->setToolTip(tr("Face and fingerprint sign-in"));
    m_keys->setIcon(IconSet::icon(QStringLiteral("fingerprint-pattern"), QColor(kMuted)));
    m_keys->setCursor(Qt::PointingHandCursor);
    m_keys->hide();
    m_signOut = new QPushButton(tr("Sign out"), this);
    m_signOut->setObjectName(QStringLiteral("umSignOut"));
    m_signOut->setIcon(IconSet::icon(QStringLiteral("log-out"), QColor(QStringLiteral("#B91C1C"))));
    m_signOut->setCursor(Qt::PointingHandCursor);
    l->addWidget(m_keys);
    l->addWidget(m_change);
    l->addWidget(m_signOut);
    connect(m_change, &QPushButton::clicked, this, &UserMenuWidget::changePasswordRequested);
    connect(m_keys, &QPushButton::clicked, this, &UserMenuWidget::keysRequested);
    connect(m_signOut, &QPushButton::clicked, this, &UserMenuWidget::signOutRequested);
    setStyleSheet(QStringLiteral(
        "QFrame#sgabUserMenu { background: #FFFFFF; border: 1px solid %1; border-radius: 22px; }"
        "QLabel { background: transparent; border: none; }"
        "QLabel#umName { color: %2; font-weight: 600; }"
        "QLabel#umRole { color: %3; font-size: 8pt; }"
        "QPushButton#umLink { background: transparent; border: none; padding: 4px; }"
        "QPushButton#umLink:hover { background: #F1F5F9; border-radius: 6px; }"
        "QPushButton#umSignOut { background: #FEF2F2; color: #B91C1C; border: 1px solid #FECACA; border-radius: 14px; padding: 4px 10px; }"
        "QPushButton#umSignOut:hover { background: #FEE2E2; }")
                      .arg(QLatin1String(kBorder), QLatin1String(kText), QLatin1String(kMuted)));
    if (designMode) setUser(QStringLiteral("alex"), QStringLiteral("Alex Morgan"), QStringLiteral("admin"));
    else setUser(QString(), QString(), QString());
}

void UserMenuWidget::setUser(const QString &name, const QString &fullName, const QString &role)
{
    const QString shown = fullName.isEmpty() ? name : fullName;
    m_initials = name.isEmpty() ? QString() : initialsOf(shown);
    m_name->setText(name.isEmpty() ? tr("Not signed in") : shown);
    m_role->setText(role);
    setToolTip(name.isEmpty() ? QString() : tr("Signed in as %1 (%2)").arg(name, role));
    m_role->setVisible(m_showRole && !name.isEmpty());
    m_signOut->setVisible(!name.isEmpty());
    m_change->setEnabled(!name.isEmpty());
    m_keys->setVisible(m_showKeys && !name.isEmpty());
    update();
}

void UserMenuWidget::setRoleVisible(bool on) { m_showRole = on; m_role->setVisible(on && !m_role->text().isEmpty()); }
void UserMenuWidget::setChangePasswordVisible(bool on) { m_change->setVisible(on); }
void UserMenuWidget::setKeysVisible(bool on) { m_showKeys = on; m_keys->setVisible(on && m_signOut->isVisibleTo(this)); }
void UserMenuWidget::setAccent(const QColor &c) { if (c.isValid()) { m_accent = c; update(); } }

void UserMenuWidget::paintEvent(QPaintEvent *)
{
    paintCard(this, height() / 2.0);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int d = qMin(height() - 10, 34);
    QRectF r(8, (height() - d) / 2.0, d, d);
    p.setPen(Qt::NoPen);
    p.setBrush(m_initials.isEmpty() ? QColor(QStringLiteral("#CBD5E1")) : m_accent);
    p.drawEllipse(r);
    if (m_initials.isEmpty()) {
        IconSet::paint(&p, QStringLiteral("user"), r.adjusted(d * 0.22, d * 0.22, -d * 0.22, -d * 0.22), Qt::white, 2.0);
    } else {
        QFont f = font();
        f.setBold(true);
        f.setPixelSize(qMax(9, int(d * 0.38)));
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(r, Qt::AlignCenter, m_initials);
    }
}

// ================================================================ SignInKeysDialog
SignInKeysDialog::SignInKeysDialog(QWidget *parent, const QString &person, const QList<Auth::KeyKind> &offered, const Handlers &h)
    : QDialog(parent), m_h(h)
{
    setWindowTitle(tr("Face and fingerprint sign-in"));
    setMinimumWidth(500);
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(20, 18, 20, 16);
    l->setSpacing(12);
    QLabel *head = new QLabel(tr("Sign in faster, %1").arg(person), this);
    QFont big = head->font();
    big.setPointSizeF(big.pointSizeF() * 1.3);
    big.setBold(true);
    head->setFont(big);
    l->addWidget(head);
    QLabel *intro = new QLabel(tr("Set up what you want to use on this PC. Your password keeps working."), this);
    intro->setWordWrap(true);
    l->addWidget(intro);
    m_passLabel = new QLabel(tr("Your password, to confirm it is you"), this);
    m_pass = new QLineEdit(this);
    m_pass->setObjectName(QStringLiteral("keysPassword"));
    m_pass->setEchoMode(QLineEdit::Password);
    m_pass->setContextMenuPolicy(Qt::NoContextMenu);
    l->addWidget(m_passLabel);
    l->addWidget(m_pass);
    m_passLabel->setVisible(bool(m_h.confirm));
    m_pass->setVisible(bool(m_h.confirm));
    foreach (Auth::KeyKind kind, offered) {
        const bool face = kind == Auth::FaceKey;
        QGridLayout *r = new QGridLayout;
        r->setHorizontalSpacing(10);
        r->setVerticalSpacing(2);
        r->setColumnStretch(1, 1);
        QLabel *icon = new QLabel(this);
        icon->setPixmap(IconSet::pixmap(face ? QStringLiteral("scan-face") : QStringLiteral("fingerprint-pattern"), QColor(QStringLiteral("#2F6BED")), 28, 2.0, devicePixelRatioF()));
        r->addWidget(icon, 0, 0, 2, 1, Qt::AlignTop);
        QLabel *name = new QLabel(face ? tr("Face") : tr("Fingerprint"), this);
        QFont b = name->font();
        b.setBold(true);
        name->setFont(b);
        r->addWidget(name, 0, 1);
        Row row;
        row.kind = kind;
        row.state = new QLabel(this);
        row.state->setWordWrap(true);
        r->addWidget(row.state, 1, 1);
        QLabel *kept = new QLabel(face ? tr("Kept on this PC only, as numbers that describe your face. No picture is saved.")
                                       : tr("Your fingerprint stays in Windows; this app never sees it."), this);
        kept->setWordWrap(true);
        Theme::setRole(kept, QStringLiteral("muted"));
        r->addWidget(kept, 2, 1, 1, 3);
        row.remove = new QPushButton(tr("Remove"), this);
        row.set = new QPushButton(this);
        row.set->setObjectName(face ? QStringLiteral("setUpFace") : QStringLiteral("setUpFingerprint"));
        row.remove->setObjectName(face ? QStringLiteral("removeFace") : QStringLiteral("removeFingerprint"));
        row.set->setAutoDefault(false);
        row.remove->setAutoDefault(false);
        r->addWidget(row.remove, 0, 2, 2, 1, Qt::AlignVCenter);
        r->addWidget(row.set, 0, 3, 2, 1, Qt::AlignVCenter);
        l->addLayout(r);
        m_rows << row;
        connect(row.set, &QPushButton::clicked, this, [this, kind]() {
            if (!confirmed()) return;
            QString err;
            if (m_h.setUp(kind, this, &err)) m_message->clear();
            else m_message->setText(err);
            refresh();
        });
        connect(row.remove, &QPushButton::clicked, this, [this, kind]() {
            if (!confirmed()) return;
            m_h.remove(kind);
            refresh();
        });
    }
    m_message = new QLabel(this);
    m_message->setObjectName(QStringLiteral("keysMessage"));
    m_message->setWordWrap(true);
    m_message->setStyleSheet(QStringLiteral("color:#DC2626"));
    l->addWidget(m_message);
    l->addStretch(1);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    l->addWidget(bb);
    refresh();
}

bool SignInKeysDialog::confirmed()
{
    if (!m_h.confirm) return true;
    QString err;
    const bool ok = !m_pass->text().isEmpty() && m_h.confirm(m_pass->text(), &err);
    if (!ok) {
        m_message->setText(m_pass->text().isEmpty() ? tr("Enter your password first.") : err);
        m_pass->clear();
        m_pass->setFocus();
        return false;
    }
    m_pass->clear();
    m_pass->hide();
    m_passLabel->hide();
    m_message->clear();
    m_h.confirm = std::function<bool(const QString &, QString *)>();
    return true;
}

void SignInKeysDialog::refresh()
{
    foreach (const Row &r, m_rows) {
        const bool on = m_h.isSetUp(r.kind);
        const QString why = m_h.problem(r.kind);
        r.state->setText(on ? tr("Set up on this PC") : why.isEmpty() ? tr("Not set up") : why);
        r.set->setText(on ? tr("Set up again") : tr("Set up"));
        r.set->setEnabled(why.isEmpty());
        r.remove->setVisible(on);
    }
}

// ================================================================ ChangePasswordDialog
ChangePasswordDialog::ChangePasswordDialog(QWidget *parent, const QString &user, bool forced) : QDialog(parent)
{
    setWindowTitle(tr("Change password"));
    QFormLayout *f = new QFormLayout(this);
    if (forced) {
        QLabel *why = new QLabel(tr("An administrator set a temporary password for %1. Choose your own password to continue.").arg(user), this);
        why->setWordWrap(true);
        f->addRow(why);
    }
    m_old = new QLineEdit(this);
    m_new = new QLineEdit(this);
    m_again = new QLineEdit(this);
    foreach (QLineEdit *e, QList<QLineEdit *>() << m_old << m_new << m_again) {
        e->setEchoMode(QLineEdit::Password);
        e->setContextMenuPolicy(Qt::NoContextMenu);
        e->setMinimumWidth(240);
    }
    f->addRow(tr("Current password"), m_old);
    f->addRow(tr("New password"), m_new);
    f->addRow(tr("Repeat new password"), m_again);
    m_error = new QLabel(this);
    m_error->setStyleSheet(QStringLiteral("color:#B91C1C"));
    m_error->setWordWrap(true);
    f->addRow(m_error);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    f->addRow(bb);
}

QString ChangePasswordDialog::current() const { return m_old->text(); }
QString ChangePasswordDialog::newPassword() const { return m_new->text(); }
QString ChangePasswordDialog::confirmation() const { return m_again->text(); }
void ChangePasswordDialog::showError(const QString &text) { m_error->setText(text); }

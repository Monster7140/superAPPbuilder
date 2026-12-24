#include "navbar.h"
#include "iconset.h"
#include "theme.h"

#include <QBoxLayout>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QToolButton>

NavBar::NavBar(Kind kind, const QString &title, const QString &accent, bool history, QWidget *parent)
    : QWidget(parent), m_kind(kind), m_title(title), m_accent(accent)
{
    setObjectName(QStringLiteral("navBar"));
    const bool side = kind == Sidebar;
    m_layout = new QBoxLayout(side ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    m_layout->setContentsMargins(side ? 10 : 12, side ? 10 : 6, side ? 10 : 12, side ? 10 : 6);
    m_layout->setSpacing(side ? 6 : 4);
    if (kind == HistoryOnly) m_layout->setContentsMargins(6, 2, 2, 2);

    QBoxLayout *head = m_layout;
    if (side) {
        QHBoxLayout *h = new QHBoxLayout;
        h->setSpacing(2);
        m_fold = button(QStringLiteral("menu"), tr("Fold the menu"));
        connect(m_fold, &QToolButton::clicked, this, [this]() { setFolded(!m_folded); });
        h->addWidget(m_fold);
        h->addStretch(1);
        m_layout->addLayout(h);
        head = h;
    }
    if (history) {
        m_back = button(QStringLiteral("arrow-left"), QString());
        m_forward = button(QStringLiteral("arrow-right"), QString());
        connect(m_back, &QToolButton::clicked, this, &NavBar::backRequested);
        connect(m_forward, &QToolButton::clicked, this, &NavBar::forwardRequested);
        head->addWidget(m_back);
        head->addWidget(m_forward);
        setHistory(QString(), QString());
    }
    if (kind != HistoryOnly) {
        m_label = new QLabel(m_title, this);
        m_label->setObjectName(QStringLiteral("navTitle"));
        QFont f = m_label->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() + 2);
        m_label->setFont(f);
        if (side) m_label->setWordWrap(true);
        m_layout->addWidget(m_label);
        if (!side) m_layout->addSpacing(16);
    }
    if (side) setFixedWidth(224);
    else setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    restyle();
}

QToolButton *NavBar::button(const QString &icon, const QString &tip)
{
    QToolButton *b = new QToolButton(this);
    b->setProperty("navIcon", icon);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setAutoRaise(true);
    b->setIconSize(QSize(18, 18));
    b->setFocusPolicy(Qt::TabFocus);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QStringList NavBar::forms() const
{
    QStringList l;
    foreach (const Item &i, m_items) l << i.form;
    return l;
}

void NavBar::setItems(const QList<Item> &items)
{
    m_items = items;
    rebuild();
}

void NavBar::rebuild()
{
    if (m_kind == HistoryOnly) return;
    m_buttons.clear();
    if (m_list) { m_layout->removeWidget(m_list); m_list->hide(); m_list->deleteLater(); }
    const bool side = m_kind == Sidebar;
    QWidget *inside = new QWidget;
    inside->setObjectName(QStringLiteral("navList"));
    QBoxLayout *l = new QBoxLayout(side ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, inside);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(2);
    // Sidebar: the forms without a group, then each group under its heading. Top menu: in the order of the
    // forms, with the drop-down menu of a group where its first form stands.
    QStringList groups;
    int loose = 0;
    foreach (const Item &i, m_items) {
        if (i.group.isEmpty()) { if (side) { if (!groups.contains(QString())) groups.prepend(QString()); } else groups << QString(); }
        else if (!groups.contains(i.group)) groups << i.group;
    }
    foreach (const QString &g, groups) {
        int nth = -1;
        QToolButton *top = 0;
        if (!g.isEmpty() && side) {
            if (!m_folded) {
                QLabel *h = new QLabel(g.toUpper(), inside);
                h->setObjectName(QStringLiteral("navGroup"));
                l->addWidget(h);
            } else l->addSpacing(12);
        } else if (!g.isEmpty()) {
            top = button(QStringLiteral("chevron-down"), QString());
            top->setText(g + QLatin1Char(' '));
            top->setAccessibleName(g);
            top->setIconSize(QSize(14, 14));
            top->setLayoutDirection(Qt::RightToLeft);            // the arrow stands behind the text
            top->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            top->setPopupMode(QToolButton::InstantPopup);
            top->setCheckable(true);
            top->setMenu(new QMenu(top));
            top->menu()->setLayoutDirection(Qt::LeftToRight);
            l->addWidget(top);
        }
        foreach (const Item &i, m_items) {
            if (i.group != g) continue;
            if (!side && g.isEmpty() && ++nth != loose) continue;         // one form at a time
            const QString form = i.form;
            const QString icon = IconSet::resolve(i.icon).isEmpty() ? QStringLiteral("file-text") : IconSet::resolve(i.icon);
            if (top) {
                QAction *a = top->menu()->addAction(IconSet::icon(icon, Theme::color(QStringLiteral("muted"))), i.title);
                a->setData(form);
                connect(a, &QAction::triggered, this, [this, form]() { emit requested(form); });
                m_buttons.insert(form.toLower(), top);
                continue;
            }
            QToolButton *b = button(icon, side && m_folded ? i.title : QString());
            b->setText(QStringLiteral("  ") + i.title);
            b->setAccessibleName(i.title);
            b->setToolButtonStyle(side && m_folded ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
            b->setCheckable(true);
            if (side) b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            connect(b, &QToolButton::clicked, this, [this, form]() { setCurrent(m_current); emit requested(form); });
            m_buttons.insert(form.toLower(), b);
            l->addWidget(b);
        }
        if (g.isEmpty()) ++loose;
    }
    l->addStretch(1);
    QScrollArea *area = new QScrollArea(this);
    area->setObjectName(QStringLiteral("navScroll"));
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setFocusPolicy(Qt::NoFocus);
    area->setWidget(inside);
    area->setHorizontalScrollBarPolicy(side ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    if (!side) {
        area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setFixedHeight(40);
    }
    m_list = area;
    m_layout->addWidget(area, 1);
    restyle();
    setCurrent(m_current);
}

void NavBar::setCurrent(const QString &form)
{
    m_current = form;
    foreach (QToolButton *b, m_buttons) b->setChecked(false);
    if (QToolButton *b = m_buttons.value(form.toLower())) b->setChecked(true);
}

void NavBar::setHistory(const QString &back, const QString &forward)
{
    if (!m_back) return;
    m_back->setEnabled(!back.isEmpty());
    m_forward->setEnabled(!forward.isEmpty());
    m_back->setToolTip(back.isEmpty() ? tr("Back") : tr("Back to %1 (Alt+Left)").arg(back));
    m_forward->setToolTip(forward.isEmpty() ? tr("Forward") : tr("Forward to %1 (Alt+Right)").arg(forward));
    m_back->setAccessibleName(tr("Back"));
    m_forward->setAccessibleName(tr("Forward"));
}

void NavBar::setFolded(bool folded)
{
    if (m_kind != Sidebar || folded == m_folded) return;
    m_folded = folded;
    m_fold->setToolTip(folded ? tr("Open the menu") : tr("Fold the menu"));
    m_label->setVisible(!folded);
    if (m_back) { m_back->setVisible(!folded); m_forward->setVisible(!folded); }
    setFixedWidth(folded ? 60 : 224);
    rebuild();
}

void NavBar::restyle()
{
    if (m_styling) return;
    m_styling = true;
    const QColor accent = QColor(m_accent).isValid() ? QColor(m_accent) : Theme::color(QStringLiteral("accent"));
    QColor soft = accent, hover = Theme::color(QStringLiteral("text"));
    soft.setAlpha(Theme::isDark() ? 70 : 30);
    hover.setAlpha(18);
    // a dark accent on the dark theme: lighter text
    const QColor strong = Theme::isDark() ? accent.lighter(170) : accent;
    auto rgba = [](const QColor &c) { return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha()); };
    setStyleSheet(QStringLiteral(
        "#navScroll, #navList { background: transparent; border: none; }"
        "QToolButton { border: none; border-radius: 8px; padding: 7px 10px; color: %1; background: transparent; text-align: left; }"
        "QToolButton::menu-indicator { image: none; width: 0; }"
        "QToolButton:hover { background: %2; }"
        "QToolButton:checked { background: %3; color: %4; font-weight: 600; }"
        "QToolButton:focus { border: 1px solid %4; }"
        "QToolButton:disabled { color: %5; }"
        "#navTitle { color: %1; background: transparent; %6 }"
        "#navGroup { color: %5; background: transparent; font-size: 8pt; font-weight: 600; padding: 12px 10px 3px 10px; }")
        .arg(Theme::hex(QStringLiteral("text")), rgba(hover), rgba(soft), strong.name(), Theme::hex(QStringLiteral("muted")),
             m_kind == Sidebar ? QStringLiteral("padding: 6px 10px;") : QString()));
    foreach (QToolButton *b, findChildren<QToolButton *>()) {
        const QString icon = b->property("navIcon").toString();
        if (icon.isEmpty()) continue;
        const int size = 18;
        QIcon i(IconSet::pixmap(icon, Theme::color(QStringLiteral("text")), size, 2.0, devicePixelRatioF()));
        i.addPixmap(IconSet::pixmap(icon, strong, size, 2.0, devicePixelRatioF()), QIcon::Normal, QIcon::On);
        QColor faded = Theme::color(QStringLiteral("muted"));
        faded.setAlpha(110);
        i.addPixmap(IconSet::pixmap(icon, faded, size, 2.0, devicePixelRatioF()), QIcon::Disabled, QIcon::Off);
        b->setIcon(i);
    }
    m_styling = false;
}

void NavBar::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && !m_styling) restyle();
}

void NavBar::paintEvent(QPaintEvent *)
{
    if (m_kind == HistoryOnly) return;
    QPainter p(this);
    p.fillRect(rect(), Theme::color(QStringLiteral("surface")));
    p.setPen(Theme::color(QStringLiteral("border")));
    if (m_kind == Sidebar) p.drawLine(width() - 1, 0, width() - 1, height());
    else p.drawLine(0, height() - 1, width(), height() - 1);
}

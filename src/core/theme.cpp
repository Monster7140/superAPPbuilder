#include "theme.h"

#include <algorithm>

#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QSettings>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

static void initSgabThemeResources() { Q_INIT_RESOURCE(resources); }

namespace {

typedef QHash<QString, QString> Tokens;

Tokens lightTokens()
{
    Tokens t;
    t[QStringLiteral("bg")] = QStringLiteral("#F3F5F9");
    t[QStringLiteral("surface")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("surface2")] = QStringLiteral("#EDF0F5");
    t[QStringLiteral("base")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("alt")] = QStringLiteral("#F7F9FC");
    t[QStringLiteral("border")] = QStringLiteral("#DDE2EA");
    t[QStringLiteral("borderStrong")] = QStringLiteral("#C6CEDA");
    t[QStringLiteral("text")] = QStringLiteral("#1D2433");
    t[QStringLiteral("muted")] = QStringLiteral("#667185");
    t[QStringLiteral("accent")] = QStringLiteral("#2F6BED");
    t[QStringLiteral("accentHover")] = QStringLiteral("#2457C5");
    t[QStringLiteral("accentSoft")] = QStringLiteral("#E8EFFE");
    t[QStringLiteral("accentBorder")] = QStringLiteral("#B9CDF9");
    t[QStringLiteral("accentText")] = QStringLiteral("#1F55C9");
    t[QStringLiteral("onAccent")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("success")] = QStringLiteral("#1C8C4C");
    t[QStringLiteral("warning")] = QStringLiteral("#B26A00");
    t[QStringLiteral("danger")] = QStringLiteral("#C8372D");
    t[QStringLiteral("successSoft")] = QStringLiteral("#E6F4EC");
    t[QStringLiteral("warningSoft")] = QStringLiteral("#FFF4E0");
    t[QStringLiteral("dangerSoft")] = QStringLiteral("#FCEBEA");
    t[QStringLiteral("canvas")] = QStringLiteral("#E3E7EE");
    t[QStringLiteral("gutter")] = QStringLiteral("#F6F7FA");
    t[QStringLiteral("gutterText")] = QStringLiteral("#9AA2AF");
    t[QStringLiteral("currentLine")] = QStringLiteral("#F1F5FD");
    t[QStringLiteral("errorLine")] = QStringLiteral("#FDE2E1");
    t[QStringLiteral("kw")] = QStringLiteral("#0033B3");
    t[QStringLiteral("api")] = QStringLiteral("#871094");
    t[QStringLiteral("fn")] = QStringLiteral("#00627A");
    t[QStringLiteral("str")] = QStringLiteral("#067D17");
    t[QStringLiteral("num")] = QStringLiteral("#1750EB");
    t[QStringLiteral("comment")] = QStringLiteral("#8C8C8C");
    t[QStringLiteral("link")] = QStringLiteral("#2F6BED");
    t[QStringLiteral("scroll")] = QStringLiteral("#C5CCD7");
    t[QStringLiteral("scrollHover")] = QStringLiteral("#A5AFBF");
    t[QStringLiteral("tooltip")] = QStringLiteral("#1D2433");
    t[QStringLiteral("tooltipText")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("arrowDown")] = QStringLiteral(":/sgab/theme/chevron-down-light.png");
    t[QStringLiteral("arrowUp")] = QStringLiteral(":/sgab/theme/chevron-up-light.png");
    return t;
}

Tokens darkTokens()
{
    Tokens t;
    t[QStringLiteral("bg")] = QStringLiteral("#15181E");
    t[QStringLiteral("surface")] = QStringLiteral("#1C2028");
    t[QStringLiteral("surface2")] = QStringLiteral("#262B35");
    t[QStringLiteral("base")] = QStringLiteral("#1A1E25");
    t[QStringLiteral("alt")] = QStringLiteral("#20242C");
    t[QStringLiteral("border")] = QStringLiteral("#2E3440");
    t[QStringLiteral("borderStrong")] = QStringLiteral("#3E4656");
    t[QStringLiteral("text")] = QStringLiteral("#E3E7EE");
    t[QStringLiteral("muted")] = QStringLiteral("#98A2B3");
    t[QStringLiteral("accent")] = QStringLiteral("#4C84FF");
    t[QStringLiteral("accentHover")] = QStringLiteral("#6B9BFF");
    t[QStringLiteral("accentSoft")] = QStringLiteral("#1F2C47");
    t[QStringLiteral("accentBorder")] = QStringLiteral("#34497A");
    t[QStringLiteral("accentText")] = QStringLiteral("#8DB1FF");
    t[QStringLiteral("onAccent")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("success")] = QStringLiteral("#4CC38A");
    t[QStringLiteral("warning")] = QStringLiteral("#F2B654");
    t[QStringLiteral("danger")] = QStringLiteral("#FF7B72");
    t[QStringLiteral("successSoft")] = QStringLiteral("#1B3328");
    t[QStringLiteral("warningSoft")] = QStringLiteral("#3A2F1B");
    t[QStringLiteral("dangerSoft")] = QStringLiteral("#3D2225");
    t[QStringLiteral("canvas")] = QStringLiteral("#101318");
    t[QStringLiteral("gutter")] = QStringLiteral("#181B21");
    t[QStringLiteral("gutterText")] = QStringLiteral("#5F6878");
    t[QStringLiteral("currentLine")] = QStringLiteral("#232935");
    t[QStringLiteral("errorLine")] = QStringLiteral("#4A2426");
    t[QStringLiteral("kw")] = QStringLiteral("#569CD6");
    t[QStringLiteral("api")] = QStringLiteral("#C586C0");
    t[QStringLiteral("fn")] = QStringLiteral("#DCDCAA");
    t[QStringLiteral("str")] = QStringLiteral("#CE9178");
    t[QStringLiteral("num")] = QStringLiteral("#B5CEA8");
    t[QStringLiteral("comment")] = QStringLiteral("#6A9955");
    t[QStringLiteral("link")] = QStringLiteral("#6B9BFF");
    t[QStringLiteral("scroll")] = QStringLiteral("#3A4250");
    t[QStringLiteral("scrollHover")] = QStringLiteral("#4E5869");
    t[QStringLiteral("tooltip")] = QStringLiteral("#E3E7EE");
    t[QStringLiteral("tooltipText")] = QStringLiteral("#15181E");
    t[QStringLiteral("arrowDown")] = QStringLiteral(":/sgab/theme/chevron-down-dark.png");
    t[QStringLiteral("arrowUp")] = QStringLiteral(":/sgab/theme/chevron-up-dark.png");
    return t;
}

const Tokens &tokens(bool dark)
{
    static const Tokens l = lightTokens();
    static const Tokens d = darkTokens();
    return dark ? d : l;
}

} // namespace

Theme::Theme(QObject *parent) : QObject(parent), m_mode(Light), m_dark(false) {}

Theme *Theme::instance()
{
    static Theme *t = 0;
    if (!t) {
        t = new Theme(qApp);
        if (qApp) qApp->installEventFilter(t);
    }
    return t;
}

QString Theme::modeName(Mode m)
{
    return m == Dark ? QStringLiteral("dark") : m == System ? QStringLiteral("system") : QStringLiteral("light");
}

Theme::Mode Theme::modeFromName(const QString &name)
{
    QString n = name.trimmed().toLower();
    if (n == QLatin1String("dark")) return Dark;
    if (n == QLatin1String("light")) return Light;
    return System;
}

Theme::Mode Theme::savedMode()
{
    QSettings s;
    return modeFromName(s.value(QStringLiteral("ui/theme"), QStringLiteral("system")).toString());
}

void Theme::saveMode(Mode m)
{
    QSettings s;
    s.setValue(QStringLiteral("ui/theme"), modeName(m));
}

bool Theme::systemPrefersDark()
{
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                  QSettings::NativeFormat);
    return reg.value(QStringLiteral("AppsUseLightTheme"), 1).toInt() == 0;
#else
    QByteArray env = qgetenv("SGAB_DARK");
    return env == "1";
#endif
}

Theme::Mode Theme::mode() { return instance()->m_mode; }
bool Theme::isDark() { return instance()->m_dark; }

QColor Theme::color(const QString &token) { return QColor(tokens(isDark()).value(token, QStringLiteral("#FF00FF"))); }
QColor Theme::lightColor(const QString &token) { return QColor(tokens(false).value(token, QStringLiteral("#FF00FF"))); }

QString Theme::html(QString text)
{
    const Tokens &t = tokens(isDark());
    int from = 0;
    for (;;) {
        int a = text.indexOf(QLatin1String("@@"), from);
        if (a < 0) break;
        int b = text.indexOf(QLatin1String("@@"), a + 2);
        if (b < 0) break;
        QString key = text.mid(a + 2, b - a - 2);
        if (t.contains(key)) {
            QString v = t.value(key);
            if (QColor(v).isValid()) v = QColor(v).name();
            text.replace(a, b - a + 2, v);
            from = a + v.size();
        } else {
            from = a + 2;
        }
    }
    return text;
}

QPalette Theme::palette(bool dark)
{
    const Tokens &t = tokens(dark);
    QColor bg(t.value(QStringLiteral("bg"))), surface(t.value(QStringLiteral("surface"))), base(t.value(QStringLiteral("base")));
    QColor text(t.value(QStringLiteral("text"))), muted(t.value(QStringLiteral("muted"))), accent(t.value(QStringLiteral("accent")));
    QColor border(t.value(QStringLiteral("borderStrong")));
    QPalette p;
    p.setColor(QPalette::Window, bg);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(t.value(QStringLiteral("alt"))));
    p.setColor(QPalette::ToolTipBase, QColor(t.value(QStringLiteral("tooltip"))));
    p.setColor(QPalette::ToolTipText, QColor(t.value(QStringLiteral("tooltipText"))));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, surface);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, QColor(t.value(QStringLiteral("danger"))));
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, QColor(t.value(QStringLiteral("onAccent"))));
    p.setColor(QPalette::Link, QColor(t.value(QStringLiteral("link"))));
    p.setColor(QPalette::LinkVisited, QColor(t.value(QStringLiteral("link"))));
    p.setColor(QPalette::Light, dark ? surface.lighter(130) : QColor(Qt::white));
    p.setColor(QPalette::Midlight, dark ? surface.lighter(115) : bg);
    p.setColor(QPalette::Mid, border);
    p.setColor(QPalette::Dark, dark ? QColor(0x0C, 0x0E, 0x12) : border.darker(120));
    p.setColor(QPalette::Shadow, dark ? QColor(0, 0, 0) : QColor(0x8A, 0x93, 0xA3));
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
    p.setColor(QPalette::PlaceholderText, muted);
#endif
    p.setColor(QPalette::Disabled, QPalette::WindowText, muted);
    p.setColor(QPalette::Disabled, QPalette::Text, muted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, muted);
    p.setColor(QPalette::Disabled, QPalette::Base, bg);
    p.setColor(QPalette::Disabled, QPalette::Highlight, border);
    return p;
}

// The style sheet. Every selector starts with "~", replaced by the scope: nothing for the
// builder itself, and the form-root selector for user forms (always light).
QString Theme::rules(const Tokens &t, const QString &scope)
{
    QString s = QStringLiteral(
        // menus and tool bars
        "~QMenuBar { background: @surface; border-bottom: 1px solid @border; padding: 2px 4px; }"
        "~QMenuBar::item { padding: 5px 10px; border-radius: 6px; background: transparent; }"
        "~QMenuBar::item:selected { background: @surface2; }"
        "~QMenu { background: @surface; border: 1px solid @border; padding: 5px; }"
        "~QMenu::item { padding: 6px 26px 6px 26px; border-radius: 6px; color: @text; }"
        "~QMenu::item:selected { background: @accentSoft; color: @text; }"
        "~QMenu::item:disabled { color: @muted; }"
        "~QMenu::separator { height: 1px; background: @border; margin: 5px 8px; }"
        "~QMenu::icon { padding-left: 8px; }"
        "~QToolBar { background: @surface; border: none; border-bottom: 1px solid @border; padding: 4px 6px; spacing: 3px; }"
        "~QToolBar::separator { background: @border; width: 1px; margin: 8px 6px; }"
        "~QToolBar QToolButton { border: 1px solid transparent; border-radius: 8px; padding: 4px 8px; background: transparent; color: @text; }"
        "~QToolBar QToolButton:hover { background: @surface2; border-color: @border; }"
        "~QToolBar QToolButton:pressed, ~QToolBar QToolButton:checked { background: @accentSoft; border-color: @accentBorder; }"
        "~QToolBar QToolButton:disabled { color: @muted; }"
        "~QStatusBar { background: @surface; border-top: 1px solid @border; color: @muted; }"
        "~QStatusBar::item { border: none; }"
        "~QStatusBar QLabel { color: @muted; padding: 0 6px; }"
        // tabs
        "~QTabWidget::pane { border: 1px solid @border; border-radius: 8px; background: @surface; top: -1px; }"
        "~QTabWidget::tab-bar { left: 6px; }"
        "~QTabBar { qproperty-drawBase: 0; }"
        "~QTabBar::tab { background: transparent; color: @muted; padding: 7px 14px; margin-right: 2px; border: none; border-bottom: 2px solid transparent; }"
        "~QTabBar::tab:selected { color: @text; border-bottom: 2px solid @accent; }"
        "~QTabBar::tab:hover:!selected { color: @text; background: @surface2; border-top-left-radius: 6px; border-top-right-radius: 6px; }"
        "~QTabBar::tab:bottom { border-bottom: none; border-top: 2px solid transparent; }"
        "~QTabBar::tab:bottom:selected { border-top: 2px solid @accent; }"
        "~QTabBar::tab:bottom:hover:!selected { border-radius: 0; border-bottom-left-radius: 6px; border-bottom-right-radius: 6px; }"
        "~QTabBar::close-button { subcontrol-position: right; }"
        // docks and splitters
        "~QDockWidget::title { background: @bg; padding: 7px 8px 5px 10px; text-align: left; }"
        "~QDockWidget::close-button, ~QDockWidget::float-button { border: none; background: transparent; border-radius: 4px; padding: 1px; }"
        "~QDockWidget::close-button:hover, ~QDockWidget::float-button:hover { background: @surface2; }"
        "~QMainWindow::separator { background: @bg; width: 5px; height: 5px; }"
        "~QMainWindow::separator:hover { background: @accentSoft; }"
        "~QSplitter::handle { background: transparent; }"
        "~QSplitter::handle:hover { background: @accentSoft; }"
        // buttons
        "~QPushButton { background: @surface; color: @text; border: 1px solid @borderStrong; border-radius: 7px; padding: 5px 14px; min-height: 17px; }"
        "~QPushButton:hover { background: @surface2; border-color: @accent; }"
        "~QPushButton:pressed { background: @accentSoft; }"
        "~QPushButton:checked { background: @accentSoft; border-color: @accent; color: @accentText; }"
        "~QPushButton:default, ~QPushButton[role=\"primary\"] { background: @accent; color: @onAccent; border-color: @accent; }"
        "~QPushButton:default:hover, ~QPushButton[role=\"primary\"]:hover { background: @accentHover; border-color: @accentHover; }"
        "~QPushButton:disabled { color: @muted; background: @bg; border-color: @border; }"
        "~QPushButton[role=\"chip\"] { color: @accentText; background: @accentSoft; border: 1px solid @accentBorder; border-radius: 12px; padding: 3px 11px; min-height: 0; }"
        "~QPushButton[role=\"chip\"]:hover { border-color: @accent; }"
        "~QPushButton[role=\"link\"] { text-align: left; color: @link; background: transparent; border: none; padding: 3px 6px; min-height: 0; }"
        "~QPushButton[role=\"link\"]:hover { background: @accentSoft; }"
        "~QToolButton { border-radius: 6px; }"
        // text inputs
        "~QLineEdit, ~QAbstractSpinBox, ~QComboBox { background: @base; color: @text; border: 1px solid @borderStrong; border-radius: 6px; padding: 3px 7px;"
        "  selection-background-color: @accent; selection-color: @onAccent; min-height: 18px; }"
        "~QLineEdit:hover, ~QAbstractSpinBox:hover, ~QComboBox:hover { border-color: @muted; }"
        "~QLineEdit:focus, ~QAbstractSpinBox:focus, ~QComboBox:focus { border: 1px solid @accent; }"
        "~QLineEdit:disabled, ~QAbstractSpinBox:disabled, ~QComboBox:disabled { background: @bg; color: @muted; border-color: @border; }"
        "~QLineEdit[readOnly=\"true\"] { background: @bg; }"
        "~QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px; border: none; }"
        "~QComboBox::down-arrow { image: url(@arrowDown); width: 10px; height: 6px; }"
        "~QComboBox QAbstractItemView { background: @surface; border: 1px solid @border; selection-background-color: @accentSoft; selection-color: @text; outline: 0; padding: 3px; }"
        "~QAbstractSpinBox::up-button, ~QAbstractSpinBox::down-button { subcontrol-origin: border; width: 18px; border: none; background: transparent; }"
        "~QAbstractSpinBox::up-button { subcontrol-position: top right; }"
        "~QAbstractSpinBox::down-button { subcontrol-position: bottom right; }"
        "~QAbstractSpinBox::up-button:hover, ~QAbstractSpinBox::down-button:hover { background: @surface2; }"
        "~QAbstractSpinBox::up-arrow { image: url(@arrowUp); width: 9px; height: 5px; }"
        "~QAbstractSpinBox::down-arrow { image: url(@arrowDown); width: 9px; height: 5px; }"
        "~QPlainTextEdit, ~QTextEdit { background: @base; color: @text; border: 1px solid @border; border-radius: 6px;"
        "  selection-background-color: @accent; selection-color: @onAccent; }"
        "~QPlainTextEdit:focus, ~QTextEdit:focus { border-color: @accentBorder; }"
        // item views
        "~QAbstractItemView { background: @base; alternate-background-color: @alt; color: @text; border: 1px solid @border; border-radius: 6px;"
        "  selection-background-color: @accent; selection-color: @onAccent; gridline-color: @border; outline: 0; }"
        "~QHeaderView { background: @surface2; border: none; }"
        "~QHeaderView::section { background: @surface2; color: @muted; border: none; border-right: 1px solid @border; border-bottom: 1px solid @border; padding: 4px 7px; font-weight: bold; }"
        "~QHeaderView::section:checked { background: @accentSoft; color: @accentText; }"
        "~QTableCornerButton::section { background: @surface2; border: none; border-right: 1px solid @border; border-bottom: 1px solid @border; }"
        // scroll bars
        "~QScrollBar:vertical { background: transparent; width: 12px; margin: 0; }"
        "~QScrollBar:horizontal { background: transparent; height: 12px; margin: 0; }"
        "~QScrollBar::handle:vertical { background: @scroll; border-radius: 4px; min-height: 28px; margin: 2px 3px; }"
        "~QScrollBar::handle:horizontal { background: @scroll; border-radius: 4px; min-width: 28px; margin: 3px 2px; }"
        "~QScrollBar::handle:hover { background: @scrollHover; }"
        "~QScrollBar::add-line, ~QScrollBar::sub-line { width: 0; height: 0; border: none; background: none; }"
        "~QScrollBar::add-page, ~QScrollBar::sub-page { background: none; }"
        "~QAbstractScrollArea::corner { background: transparent; }"
        // other controls
        "~QGroupBox { border: 1px solid @border; border-radius: 8px; margin-top: 16px; padding: 8px 6px 6px 6px; }"
        "~QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: @muted; font-weight: bold; }"
        "~QProgressBar { border: none; background: @surface2; border-radius: 4px; text-align: center; color: @text; min-height: 8px; }"
        "~QProgressBar::chunk { background: @accent; border-radius: 4px; }"
        "~QSlider::groove:horizontal { height: 4px; background: @surface2; border-radius: 2px; }"
        "~QSlider::sub-page:horizontal { background: @accent; border-radius: 2px; }"
        "~QSlider::handle:horizontal { background: @surface; border: 2px solid @accent; width: 12px; height: 12px; margin: -6px 0; border-radius: 8px; }"
        "~QToolTip { background: @tooltip; color: @tooltipText; border: none; padding: 5px 8px; }"
        // semantic roles (Theme::setRole)
        "~QLabel[role=\"muted\"] { color: @muted; }"
        "~QLabel[role=\"ok\"] { color: @success; }"
        "~QLabel[role=\"warn\"] { color: @warning; }"
        "~QLabel[role=\"error\"] { color: @danger; }"
        "~QLabel[role=\"banner-ok\"] { background: @successSoft; color: @text; border: 1px solid @border; border-radius: 8px; padding: 8px 10px; }"
        "~QLabel[role=\"banner-warn\"] { background: @warningSoft; color: @text; border: 1px solid @border; border-radius: 8px; padding: 8px 10px; }"
        "~QLabel[role=\"banner-error\"] { background: @dangerSoft; color: @text; border: 1px solid @border; border-radius: 8px; padding: 8px 10px; }"
        "~QLabel[role=\"banner-info\"] { background: @accentSoft; color: @text; border: 1px solid @border; border-radius: 8px; padding: 8px 10px; }"
        "~QLabel[role=\"header\"] { background: @accent; color: @onAccent; font-weight: bold; padding: 7px 9px; border-radius: 6px; }"
        "~QLabel[role=\"title\"] { font-size: 13pt; font-weight: bold; color: @text; }"
        );
    // tokens, longest first so "accentHover" is not read as "accent" + "Hover"
    QStringList keys = t.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    foreach (const QString &k, keys) s.replace(QLatin1Char('@') + k, t.value(k));
    s.replace(QStringLiteral("~"), scope);
    return s;
}

QString Theme::styleSheet(bool dark)
{
    // the builder in the chosen mode, then user forms always light (higher specificity)
    return rules(tokens(dark), QString())
         + rules(tokens(false), QStringLiteral("*[sgabForm=\"true\"] "))
         // a text view that is itself a form root (the report page)
         + QStringLiteral("QTextEdit[sgabForm=\"true\"] { background: #FFFFFF; color: %1; }").arg(tokens(false).value(QStringLiteral("text")));
}

void Theme::apply(Mode m)
{
    initSgabThemeResources();
    Theme *t = instance();
    t->m_mode = m;
    t->m_dark = m == Dark || (m == System && systemPrefersDark());
    if (QStyleFactory::keys().contains(QStringLiteral("Fusion"))) {
        if (!qApp->style() || qApp->style()->objectName().compare(QLatin1String("fusion"), Qt::CaseInsensitive) != 0)
            QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    }
#ifdef Q_OS_WIN
    static bool fontSet = false;
    if (!fontSet) {
        fontSet = true;
        if (QFontDatabase().families().contains(QStringLiteral("Segoe UI"))) {
            QFont f(QStringLiteral("Segoe UI"));
            f.setPointSizeF(9);
            QApplication::setFont(f);
        }
    }
#endif
    QApplication::setPalette(palette(t->m_dark));
    qApp->setStyleSheet(styleSheet(t->m_dark));
    foreach (QWidget *w, QApplication::topLevelWidgets()) applyTitleBar(w);
    emit t->changed();
}

void Theme::markFormRoot(QWidget *w, const QColor &background)
{
    if (!w) return;
    w->setProperty("sgabForm", true);
    QPalette p = palette(false);
    if (background.isValid()) p.setColor(QPalette::Window, background);
    else p.setColor(QPalette::Window, QColor(tokens(false).value(QStringLiteral("bg"))));
    w->setPalette(p);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

void Theme::setRole(QWidget *w, const QString &role)
{
    if (!w) return;
    if (w->property("role").toString() == role) return;
    w->setProperty("role", role.isEmpty() ? QVariant() : QVariant(role));
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

void Theme::applyTitleBar(QWidget *w)
{
#ifdef Q_OS_WIN
    if (!w || !w->isWindow() || !w->testAttribute(Qt::WA_WState_Created)) return;
    typedef HRESULT (WINAPI *SetAttr)(HWND, DWORD, LPCVOID, DWORD);
    static SetAttr fn = 0;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm) fn = (SetAttr)GetProcAddress(dwm, "DwmSetWindowAttribute");
    }
    if (!fn) return;
    BOOL dark = isDark() ? TRUE : FALSE;
    HWND h = (HWND)w->winId();
    if (FAILED(fn(h, 20, &dark, sizeof(dark)))) fn(h, 19, &dark, sizeof(dark));   // Windows 10 1809+ / 20H1+
#else
    Q_UNUSED(w);
#endif
}

bool Theme::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::Polish && o->isWidgetType()) {
        // With an application style sheet, palettes do not pass from parent to child, so
        // widgets inside a user form get the form's (light) palette here, before they show.
        QWidget *w = static_cast<QWidget *>(o);
        if (!w->property("sgabForm").toBool()) {
            for (QWidget *p = w->parentWidget(); p; p = p->parentWidget()) {
                if (p->property("sgabForm").toBool()) { w->setPalette(p->palette()); break; }
            }
        }
    }
#ifdef Q_OS_WIN
    if (e->type() == QEvent::Show && o->isWidgetType()) {
        QWidget *w = static_cast<QWidget *>(o);
        if (w->isWindow()) applyTitleBar(w);
    }
#endif
    return false;
}

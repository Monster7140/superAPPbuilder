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
    t[QStringLiteral("bg")] = QStringLiteral("#F5F6FA");
    t[QStringLiteral("surface")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("surface2")] = QStringLiteral("#EFF1F6");
    t[QStringLiteral("base")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("alt")] = QStringLiteral("#F8F9FC");
    t[QStringLiteral("border")] = QStringLiteral("#E4E7EE");
    t[QStringLiteral("borderStrong")] = QStringLiteral("#C8CDD8");
    t[QStringLiteral("text")] = QStringLiteral("#1A1D24");
    t[QStringLiteral("muted")] = QStringLiteral("#5E6573");
    t[QStringLiteral("accent")] = QStringLiteral("#3B5BDB");
    t[QStringLiteral("accentHover")] = QStringLiteral("#2F4CC4");
    t[QStringLiteral("accentSoft")] = QStringLiteral("#EDF1FF");
    t[QStringLiteral("accentBorder")] = QStringLiteral("#C3CDFA");
    t[QStringLiteral("accentText")] = QStringLiteral("#2C47B5");
    t[QStringLiteral("onAccent")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("success")] = QStringLiteral("#1C8C4C");
    t[QStringLiteral("warning")] = QStringLiteral("#B26A00");
    t[QStringLiteral("danger")] = QStringLiteral("#C8372D");
    t[QStringLiteral("successSoft")] = QStringLiteral("#E6F4EC");
    t[QStringLiteral("warningSoft")] = QStringLiteral("#FFF4E0");
    t[QStringLiteral("dangerSoft")] = QStringLiteral("#FCEBEA");
    t[QStringLiteral("canvas")] = QStringLiteral("#E8EBF2");
    t[QStringLiteral("gutter")] = QStringLiteral("#F6F7FA");
    t[QStringLiteral("gutterText")] = QStringLiteral("#9AA2AF");
    t[QStringLiteral("currentLine")] = QStringLiteral("#F2F5FE");
    t[QStringLiteral("errorLine")] = QStringLiteral("#FDE2E1");
    t[QStringLiteral("kw")] = QStringLiteral("#0033B3");
    t[QStringLiteral("api")] = QStringLiteral("#871094");
    t[QStringLiteral("fn")] = QStringLiteral("#00627A");
    t[QStringLiteral("str")] = QStringLiteral("#067D17");
    t[QStringLiteral("num")] = QStringLiteral("#1750EB");
    t[QStringLiteral("comment")] = QStringLiteral("#8C8C8C");
    t[QStringLiteral("bracketMatch")] = QStringLiteral("#D4DEFA");
    t[QStringLiteral("wordHighlight")] = QStringLiteral("#E6EAF3");
    t[QStringLiteral("snippetStop")] = QStringLiteral("#DDE6FF");
    t[QStringLiteral("indentGuide")] = QStringLiteral("#E4E6EB");
    t[QStringLiteral("findMatch")] = QStringLiteral("#FFE08A");
    t[QStringLiteral("foldMarker")] = QStringLiteral("#8A93A3");
    t[QStringLiteral("matchText")] = QStringLiteral("#0A66D8");
    t[QStringLiteral("kindMethod")] = QStringLiteral("#8A4FBF");
    t[QStringLiteral("kindProperty")] = QStringLiteral("#1F6FD1");
    t[QStringLiteral("kindObject")] = QStringLiteral("#C27D0E");
    t[QStringLiteral("kindSnippet")] = QStringLiteral("#5E6573");
    t[QStringLiteral("kindKeyword")] = QStringLiteral("#0033B3");
    t[QStringLiteral("link")] = QStringLiteral("#3B5BDB");
    t[QStringLiteral("scroll")] = QStringLiteral("#C5CCD7");
    t[QStringLiteral("scrollHover")] = QStringLiteral("#A5AFBF");
    t[QStringLiteral("tooltip")] = QStringLiteral("#1D2433");
    t[QStringLiteral("tooltipText")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("rail")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("hover")] = QStringLiteral("#F0F2F8");
    t[QStringLiteral("grad1")] = QStringLiteral("#4C6EF5");
    t[QStringLiteral("grad2")] = QStringLiteral("#9C5CF6");
    t[QStringLiteral("shadow")] = QStringLiteral("#D5DBE5");
    t[QStringLiteral("arrowDown")] = QStringLiteral(":/sgab/theme/chevron-down-light.png");
    t[QStringLiteral("arrowUp")] = QStringLiteral(":/sgab/theme/chevron-up-light.png");
    return t;
}

Tokens darkTokens()
{
    Tokens t;
    t[QStringLiteral("bg")] = QStringLiteral("#0F1115");
    t[QStringLiteral("surface")] = QStringLiteral("#171A20");
    t[QStringLiteral("surface2")] = QStringLiteral("#21252E");
    t[QStringLiteral("base")] = QStringLiteral("#13161B");
    t[QStringLiteral("alt")] = QStringLiteral("#1C1F26");
    t[QStringLiteral("border")] = QStringLiteral("#282D37");
    t[QStringLiteral("borderStrong")] = QStringLiteral("#3B4250");
    t[QStringLiteral("text")] = QStringLiteral("#E6E8EE");
    t[QStringLiteral("muted")] = QStringLiteral("#9AA1AE");
    t[QStringLiteral("accent")] = QStringLiteral("#5C7CFA");
    t[QStringLiteral("accentHover")] = QStringLiteral("#748FFC");
    t[QStringLiteral("accentSoft")] = QStringLiteral("#1D2647");
    t[QStringLiteral("accentBorder")] = QStringLiteral("#33427A");
    t[QStringLiteral("accentText")] = QStringLiteral("#A5B6FF");
    t[QStringLiteral("onAccent")] = QStringLiteral("#FFFFFF");
    t[QStringLiteral("success")] = QStringLiteral("#4CC38A");
    t[QStringLiteral("warning")] = QStringLiteral("#F2B654");
    t[QStringLiteral("danger")] = QStringLiteral("#FF7B72");
    t[QStringLiteral("successSoft")] = QStringLiteral("#1B3328");
    t[QStringLiteral("warningSoft")] = QStringLiteral("#3A2F1B");
    t[QStringLiteral("dangerSoft")] = QStringLiteral("#3D2225");
    t[QStringLiteral("canvas")] = QStringLiteral("#0B0D10");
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
    t[QStringLiteral("bracketMatch")] = QStringLiteral("#3A4560");
    t[QStringLiteral("wordHighlight")] = QStringLiteral("#343B4A");
    t[QStringLiteral("snippetStop")] = QStringLiteral("#2B3D63");
    t[QStringLiteral("indentGuide")] = QStringLiteral("#2C323D");
    t[QStringLiteral("findMatch")] = QStringLiteral("#6B5418");
    t[QStringLiteral("foldMarker")] = QStringLiteral("#7A8496");
    t[QStringLiteral("matchText")] = QStringLiteral("#2AAAFF");
    t[QStringLiteral("kindMethod")] = QStringLiteral("#B180D7");
    t[QStringLiteral("kindProperty")] = QStringLiteral("#75BEFF");
    t[QStringLiteral("kindObject")] = QStringLiteral("#EE9D28");
    t[QStringLiteral("kindSnippet")] = QStringLiteral("#C5CAD3");
    t[QStringLiteral("kindKeyword")] = QStringLiteral("#569CD6");
    t[QStringLiteral("link")] = QStringLiteral("#748FFC");
    t[QStringLiteral("scroll")] = QStringLiteral("#3A4250");
    t[QStringLiteral("scrollHover")] = QStringLiteral("#4E5869");
    t[QStringLiteral("tooltip")] = QStringLiteral("#E3E7EE");
    t[QStringLiteral("tooltipText")] = QStringLiteral("#15181E");
    t[QStringLiteral("rail")] = QStringLiteral("#13161B");
    t[QStringLiteral("hover")] = QStringLiteral("#1F232B");
    t[QStringLiteral("grad1")] = QStringLiteral("#5C7CFA");
    t[QStringLiteral("grad2")] = QStringLiteral("#A06BFA");
    t[QStringLiteral("shadow")] = QStringLiteral("#07080A");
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

QString Theme::html(QString text) { return html(text, isDark()); }

QString Theme::html(QString text, bool dark)
{
    const Tokens &t = tokens(dark);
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
        "~QMenu { background: @surface; border: 1px solid @border; border-radius: 10px; padding: 6px; }"
        "~QMenu::item { padding: 7px 28px 7px 26px; border-radius: 7px; color: @text; }"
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
        "~QTabBar::tab:selected { color: @accentText; border-bottom: 2px solid @accent; }"
        "~QTabBar::tab:hover:!selected { color: @text; background: @surface2; border-top-left-radius: 6px; border-top-right-radius: 6px; }"
        "~QTabBar::tab:bottom { border-bottom: none; border-top: 2px solid transparent; }"
        "~QTabBar::tab:bottom:selected { border-top: 2px solid @accent; }"
        "~QTabBar::tab:bottom:hover:!selected { border-radius: 0; border-bottom-left-radius: 6px; border-bottom-right-radius: 6px; }"
        "~QTabBar::close-button { subcontrol-position: right; }"
        // docks and splitters
        "~QDockWidget::title { background: @bg; padding: 7px 8px 5px 10px; text-align: left; }"
        "~QDockWidget::close-button, ~QDockWidget::float-button { border: none; background: transparent; border-radius: 4px; padding: 1px; }"
        "~QDockWidget::close-button:hover, ~QDockWidget::float-button:hover { background: @surface2; }"
        "~QMainWindow::separator { background: @bg; width: 8px; height: 8px; }"
        "~QMainWindow::separator:hover { background: @accentSoft; }"
        "~QSplitter::handle { background: transparent; }"
        "~QSplitter::handle:hover { background: @accentSoft; }"
        // buttons
        "~QPushButton { background: @surface; color: @text; border: 1px solid @borderStrong; border-radius: 8px; padding: 5px 15px; min-height: 18px; font-weight: 500; }"
        "~QPushButton:hover { background: @hover; border-color: @accentBorder; color: @accentText; }"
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
        "~QLineEdit, ~QAbstractSpinBox, ~QComboBox { background: @base; color: @text; border: 1px solid @borderStrong; border-radius: 8px; padding: 4px 8px;"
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
        "~QDateTimeEdit::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px; border: none; background: transparent; }"
        "~QAbstractSpinBox::up-arrow { image: url(@arrowUp); width: 9px; height: 5px; }"
        "~QAbstractSpinBox::down-arrow { image: url(@arrowDown); width: 9px; height: 5px; }"
        "~QPlainTextEdit, ~QTextEdit { background: @base; color: @text; border: 1px solid @border; border-radius: 8px;"
        "  selection-background-color: @accent; selection-color: @onAccent; }"
        "~QPlainTextEdit:focus, ~QTextEdit:focus { border-color: @accentBorder; }"
        // item views
        "~QAbstractItemView { background: @base; alternate-background-color: @alt; color: @text; border: 1px solid @border; border-radius: 8px;"
        "  selection-background-color: @accentSoft; selection-color: @accentText; gridline-color: @border; outline: 0; }"
        "~QHeaderView { background: @surface2; border: none; }"
        "~QHeaderView::section { background: @surface2; color: @muted; border: none; border-bottom: 1px solid @border; padding: 5px 8px; font-weight: 600; }"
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
        "~QGroupBox { border: 1px solid @border; border-radius: 10px; margin-top: 16px; padding: 8px 6px 6px 6px; }"
        "~QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: @muted; font-weight: 600; }"
        "~QProgressBar { border: none; background: @surface2; border-radius: 4px; text-align: center; color: @text; min-height: 8px; }"
        "~QProgressBar::chunk { background: @accent; border-radius: 4px; }"
        "~QSlider::groove:horizontal { height: 4px; background: @surface2; border-radius: 2px; }"
        "~QSlider::sub-page:horizontal { background: @accent; border-radius: 2px; }"
        "~QSlider::handle:horizontal { background: @surface; border: 2px solid @accent; width: 12px; height: 12px; margin: -6px 0; border-radius: 8px; }"
        "~QCheckBox, ~QRadioButton { spacing: 8px; }"
        "~QCheckBox::indicator, ~QRadioButton::indicator { width: 16px; height: 16px; }"
        "~QCheckBox::indicator { border: 2px solid @borderStrong; border-radius: 5px; background: @base; }"
        "~QCheckBox::indicator:hover, ~QRadioButton::indicator:hover { border-color: @accent; }"
        "~QCheckBox::indicator:checked { background: @accent; border-color: @accent; image: url(:/sgab/theme/check.png); }"
        "~QCheckBox::indicator:indeterminate { background: @accentSoft; border-color: @accent; }"
        "~QCheckBox::indicator:disabled, ~QRadioButton::indicator:disabled { background: @bg; border-color: @border; }"
        "~QRadioButton::indicator { border: 2px solid @borderStrong; border-radius: 9px; background: @base; }"
        "~QRadioButton::indicator:checked { border: 2px solid @accent; background: qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5, stop:0 @accent, stop:0.45 @accent, stop:0.55 @base, stop:1 @base); }"
        "~QToolTip { background: @tooltip; color: @tooltipText; border: none; border-radius: 6px; padding: 6px 9px; }"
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
        "~QLabel[role=\"title\"] { font-size: 13pt; font-weight: 600; color: @text; }"
        // ---- modern shell: header bar, navigation rail, cards, palette
        "~QMenuBar#appMenu { border-bottom: none; padding: 4px 8px 0 8px; }"
        "~QToolBar#header { background: @surface; border: none; border-bottom: 1px solid @border; padding: 6px 10px; spacing: 4px; }"
        "~QToolBar#header::separator { background: @border; width: 1px; margin: 9px 8px; }"
        "~QToolBar#header QToolButton { border: 1px solid transparent; border-radius: 10px; padding: 6px 10px; color: @text; font-weight: 500; }"
        "~QToolBar#header QToolButton:hover { background: @hover; border-color: @border; }"
        "~QToolBar#header QToolButton:pressed { background: @accentSoft; }"
        "~QToolBar#header QToolButton#primaryAction { background: @accent; color: @onAccent; border-color: @accent; padding: 6px 16px 6px 12px; }"
        "~QToolBar#header QToolButton#primaryAction:hover { background: @accentHover; border-color: @accentHover; }"
        "~QToolBar#header QToolButton#aiAction { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @grad1, stop:1 @grad2); color: #FFFFFF; border: none; padding: 7px 16px 7px 12px; }"
        "~QToolBar#header QToolButton#aiAction:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #6F8BFF, stop:1 #B07DFB); }"
        "~QToolBar#header QToolButton#softAction { background: @accentSoft; color: @accentText; border: 1px solid @accentBorder; }"
        "~QToolBar#header QToolButton#softAction:hover { border-color: @accent; }"
        "~QLabel#brandName { font-size: 11pt; font-weight: 700; color: @text; padding-left: 2px; }"
        "~QLabel#projectChip { color: @muted; background: @surface2; border: 1px solid @border; border-radius: 11px; padding: 2px 10px; margin-left: 6px; }"
        "~QToolBar#navRail { background: @rail; border: none; border-right: 1px solid @border; padding: 8px 6px; spacing: 6px; }"
        "~QToolBar#navRail QToolButton { border: none; border-radius: 10px; padding: 7px 2px 6px 2px; color: @muted; font-size: 8pt; font-weight: 600; min-width: 58px; }"
        "~QToolBar#navRail QToolButton:hover { background: @hover; color: @text; }"
        "~QToolBar#navRail QToolButton:checked { background: @accentSoft; color: @accentText; }"
        "~QFrame#card { background: @surface; border: 1px solid @border; border-radius: 12px; }"
        "~QWidget#dockTitle { background: transparent; }"
        "~QLabel#dockTitleText { color: @text; font-weight: 600; }"
        "~QLabel#dockTitleCount { color: @muted; background: @surface2; border-radius: 8px; padding: 0 6px; font-size: 8pt; }"
        "~QToolButton#dockTitleButton { border: none; border-radius: 6px; padding: 2px; background: transparent; }"
        "~QToolButton#dockTitleButton:hover { background: @hover; }"
        "~QDockWidget { titlebar-close-icon: none; }"
        "~QTreeWidget#palette { background: transparent; border: none; }"
        "~QTreeWidget#palette::item { border-radius: 8px; padding: 3px 4px; margin: 1px 4px; color: @text; }"
        "~QTreeWidget#palette::item:hover { background: @hover; }"
        "~QTreeWidget#palette::item:selected { background: @accentSoft; color: @accentText; }"
        "~QTreeWidget#palette::branch { background: transparent; border: none; image: none; }"
        "~QLineEdit#paletteSearch { border-radius: 10px; padding: 6px 10px; background: @bg; border: 1px solid @border; }"
        "~QLineEdit#paletteSearch:focus { border-color: @accent; background: @base; }"
        "~QTreeWidget#objectTree, ~QTreeWidget#propertyTree, ~QPlainTextEdit#outputLog { border: none; border-radius: 0; background: @surface; }"
        "~QTreeWidget#objectTree::item, ~QTreeWidget#propertyTree::item { padding: 2px 0; }"
        "~QTreeWidget#objectTree::item:hover { background: @hover; }"
        "~QTreeWidget#objectTree::item:selected { background: @accentSoft; color: @accentText; }"
        "~QTreeWidget#objectTree::branch, ~QTreeWidget#propertyTree::branch { background: transparent; }"
        "~QTreeWidget#objectTree::branch:selected { background: @accentSoft; }"
        "~QLabel#propertyHeader { background: @accentSoft; color: @accentText; font-weight: bold; border-radius: 9px; padding: 8px 10px; margin: 6px 6px 2px 6px; }"
        "~QStatusBar#appStatus { background: @surface; border-top: 1px solid @border; min-height: 24px; }"
        "~QStatusBar#appStatus QLabel#statusPill { color: @muted; background: @surface2; border-radius: 9px; padding: 1px 9px; margin: 2px 4px; }"
        "~QTabWidget#formTabs::pane { border: none; background: transparent; }"
        "~QTabWidget#formTabs > QTabBar::tab { padding: 8px 16px; }"
        "~QTabWidget#mainTabs::pane { border: none; }"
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
    static bool fontSet = false;
    if (!fontSet) {
        fontSet = true;
        // Inter (SIL Open Font License) ships inside the program: the same crisp type on every PC
        bool inter = false;
        foreach (const QString &w, QStringList() << "Regular" << "Medium" << "SemiBold" << "Bold")
            inter = QFontDatabase::addApplicationFont(QStringLiteral(":/sgab/fonts/Inter-%1.ttf").arg(w)) >= 0 || inter;
        QString fam = inter ? QStringLiteral("Inter") : QString();
#ifdef Q_OS_WIN
        if (fam.isEmpty()) {
            const QStringList fams = QFontDatabase().families();
            fam = fams.contains(QStringLiteral("Segoe UI Variable Text")) ? QStringLiteral("Segoe UI Variable Text")
                : fams.contains(QStringLiteral("Segoe UI")) ? QStringLiteral("Segoe UI") : QString();
        }
#endif
        if (!fam.isEmpty()) {
            QFont f(fam);
            f.setPointSizeF(9);
            f.setStyleStrategy(QFont::PreferAntialias);
            f.setHintingPreference(QFont::PreferVerticalHinting);
            QApplication::setFont(f);
        }
    }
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

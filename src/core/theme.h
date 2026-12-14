#ifndef SGAB_THEME_H
#define SGAB_THEME_H

#include <QColor>
#include <QHash>
#include <QObject>
#include <QPalette>
#include <QString>

class QWidget;
class QApplication;

// Light and dark look for the builder, the run window and exported apps.
//
// One set of colour tokens per mode drives the Qt palette and one style sheet, so
// every window, dialog and panel follows the theme without colours of its own.
// Forms the user designs are a "document" inside that chrome: they always keep the
// light look (markFormRoot), so what is designed is exactly what the app shows.
class Theme : public QObject
{
    Q_OBJECT
public:
    enum Mode { Light, Dark, System };

    static Theme *instance();

    // Applies a mode to the whole application (palette, style sheet, Fusion style)
    // and emits changed(). System follows the Windows app colour setting.
    static void apply(Mode mode);
    static Mode mode();
    static bool isDark();                 // the mode in effect (System resolved)
    static bool systemPrefersDark();

    static QString modeName(Mode m);      // "light", "dark", "system"
    static Mode modeFromName(const QString &name);
    static Mode savedMode();              // from the settings, System when not set
    static void saveMode(Mode m);

    // Colour tokens: bg, surface, surface2, base, alt, border, borderStrong, text, muted,
    // accent, accentHover, accentSoft, accentText, onAccent, success, warning, danger,
    // successSoft, warningSoft, dangerSoft, canvas, gutter, gutterText, currentLine,
    // errorLine, kw, api, fn, str, num, comment, link, scroll, scrollHover.
    static QColor color(const QString &token);
    static QColor lightColor(const QString &token);   // the light value, for forms
    static QString hex(const QString &token) { return color(token).name(); }

    // Replaces @@token@@ in HTML with the current colour, so stored HTML can be
    // shown again in the other theme.
    static QString html(QString text);
    static QString html(QString text, bool dark);   // with the tokens of one mode (forms stay light)
    static QString c(const QString &token) { return QStringLiteral("@@") + token + QStringLiteral("@@"); }

    // Marks a widget as the root of a user form: it and its children keep the light look.
    static void markFormRoot(QWidget *w, const QColor &background = QColor());

    // Gives a label or button a semantic look from the style sheet: muted, ok, warn,
    // error, banner-ok, banner-warn, banner-error, banner-info, chip, link, header, primary.
    static void setRole(QWidget *w, const QString &role);

    static QPalette palette(bool dark);
    static QString styleSheet(bool dark);

signals:
    void changed();

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    explicit Theme(QObject *parent = 0);
    static QString rules(const QHash<QString, QString> &t, const QString &scope);
    static void applyTitleBar(QWidget *w);
    Mode m_mode;
    bool m_dark;
};

#endif

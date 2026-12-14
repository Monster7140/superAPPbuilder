#pragma once
// Modern UI widgets for user apps: tags / chips, badge, card, avatar, rating, steps, tab bar,
// accordion, icon, progress ring, busy indicator, alert, breadcrumb, colour picker, card list,
// app bar and timeline. All are painted with QPainter (no extra Qt modules), follow one colour
// system (variants primary / success / warning / danger / info / neutral or any accent colour)
// and look the same in the designer, the run window and exported apps.
#include <QColor>
#include <QListWidget>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVector>
#include <QWidget>

class QLineEdit;

namespace ModernUi {
// "primary", "success", "warning", "danger", "info", "neutral", "purple", "pink" or any colour name / #hex
QColor variantColor(const QString &variant, const QColor &fallback = QColor());
QColor soft(const QColor &c, qreal alpha = 0.14);       // the colour mixed on white
QColor onColor(const QColor &bg);                      // readable text on bg (white or near black)
QString initials(const QString &name);
QColor colorForText(const QString &text);              // stable pleasant colour per name
QStringList splitItems(const QVariant &v);             // list, or text split by newline / ';' / ','
}

// Common base: an accent colour, a text colour and a clicked() signal.
class ModernBase : public QWidget {
    Q_OBJECT
public:
    explicit ModernBase(QWidget *parent = 0);
    void setAccent(const QColor &c) { m_accent = c; update(); }
    QColor accent() const { return m_accent; }
    void setTextColor(const QColor &c) { m_text = c; update(); }
    QColor textColor() const { return m_text.isValid() ? m_text : QColor(0x1D, 0x24, 0x33); }
    QColor mutedColor() const { return QColor(0x66, 0x71, 0x85); }
signals:
    void clicked();
protected:
    void mouseReleaseEvent(QMouseEvent *e) override;
    QColor m_accent;
    QColor m_text;
};

// Tags / chips: a wrapping row of rounded chips. Chips can be selected (filter chips), removed,
// and added by typing (Enter).
class ChipsWidget : public ModernBase {
    Q_OBJECT
public:
    explicit ChipsWidget(QWidget *parent = 0);
    void setItems(const QStringList &items);
    QStringList items() const { return m_items; }
    void addItem(const QString &item);
    bool removeItem(const QString &item);
    void setSelectionMode(const QString &mode);        // none, single, multi
    QString selectionMode() const { return m_mode; }
    void setSelected(const QStringList &sel);
    QStringList selected() const { return m_selected; }
    void setRemovable(bool r) { m_removable = r; relayout(); }
    void setEditable(bool e);
    void setChipStyle(const QString &s) { m_style = s; update(); }
    void setPlaceholder(const QString &p);
    QString valueText() const;                          // selected (or all) joined by ", "
signals:
    void changed(const QString &value);
    void chipClicked(const QString &chip);
    void chipRemoved(const QString &chip);
    void chipAdded(const QString &chip);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override { relayout(); }
private:
    void relayout();
    QStringList m_items, m_selected;
    QVector<QRectF> m_rects, m_closeRects;
    QString m_mode = QStringLiteral("none"), m_style = QStringLiteral("soft");
    bool m_removable = false;
    int m_hover = -1;
    QLineEdit *m_input = 0;
};

// Small status pill: "Paid", "Overdue", "3 new".
class BadgeWidget : public ModernBase {
    Q_OBJECT
public:
    explicit BadgeWidget(QWidget *parent = 0);
    void setText(const QString &t) { m_textValue = t; update(); }
    QString text() const { return m_textValue; }
    void setBadgeStyle(const QString &s) { m_style = s; update(); }   // soft, filled, outline, dot
    void setIconName(const QString &i) { m_icon = i; update(); }
    void setAlignment(Qt::Alignment a) { m_align = a; update(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_textValue, m_style = QStringLiteral("soft"), m_icon;
    Qt::Alignment m_align = Qt::AlignLeft;
};

// Card: rounded surface with a soft shadow, optional icon, title, subtitle and body text.
// Other widgets can be placed on top of it (send it to the back).
class CardWidget : public ModernBase {
    Q_OBJECT
public:
    explicit CardWidget(QWidget *parent = 0);
    void setTitle(const QString &t) { m_title = t; update(); }
    QString title() const { return m_title; }
    void setSubtitle(const QString &t) { m_subtitle = t; update(); }
    QString subtitle() const { return m_subtitle; }
    void setBody(const QString &t) { m_body = t; update(); }
    QString body() const { return m_body; }
    void setIconName(const QString &i) { m_icon = i; update(); }
    void setElevation(int e) { m_elevation = qBound(0, e, 4); update(); }
    void setRadius(int r) { m_radius = qBound(0, r, 40); update(); }
    void setHeaderStyle(const QString &s) { m_header = s; update(); }   // none, accentBar, tinted, banner
    void setSurface(const QColor &c) { m_surface = c; update(); }
    QRect contentRect() const;
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_title, m_subtitle, m_body, m_icon, m_header = QStringLiteral("none");
    int m_elevation = 1, m_radius = 12;
    QColor m_surface;
};

class AvatarWidget : public ModernBase {
    Q_OBJECT
public:
    explicit AvatarWidget(QWidget *parent = 0);
    void setName(const QString &n) { m_name = n; update(); }
    QString name() const { return m_name; }
    void setImagePath(const QString &p);
    void setShape(const QString &s) { m_shape = s; update(); }       // circle, rounded, square
    void setStatus(const QString &s) { m_status = s; update(); }     // none, online, away, busy, offline
    void setShowName(bool s) { m_showName = s; update(); }
    void setSubtitle(const QString &s) { m_subtitle = s; update(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_name, m_shape = QStringLiteral("circle"), m_status = QStringLiteral("none"), m_subtitle;
    QPixmap m_pix;
    bool m_showName = false;
};

class RatingWidget : public ModernBase {
    Q_OBJECT
public:
    explicit RatingWidget(QWidget *parent = 0);
    void setValue(double v);
    double value() const { return m_value; }
    void setMaximum(int m) { m_max = qBound(1, m, 20); update(); }
    int maximum() const { return m_max; }
    void setReadOnly(bool r) { m_readOnly = r; setCursor(r ? Qt::ArrowCursor : Qt::PointingHandCursor); }
    void setAllowHalf(bool h) { m_half = h; }
    void setIconName(const QString &i) { m_icon = i; update(); }     // star, heart, thumbs-up, circle...
    void setShowValue(bool s) { m_showValue = s; update(); }
signals:
    void changed(double value);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
private:
    double valueAt(const QPoint &pos) const;
    double m_value = 0, m_hover = -1;
    int m_max = 5;
    bool m_readOnly = false, m_half = false, m_showValue = false;
    QString m_icon = QStringLiteral("star");
};

// Steps / stepper: 1 - 2 - 3 progress through a process (wizard, order status).
class StepsWidget : public ModernBase {
    Q_OBJECT
public:
    explicit StepsWidget(QWidget *parent = 0);
    void setSteps(const QStringList &s) { m_steps = s; update(); }
    QStringList steps() const { return m_steps; }
    void setCurrent(int i);
    int current() const { return m_current; }
    void setClickable(bool c) { m_clickable = c; }
    void setVertical(bool v) { m_vertical = v; update(); }
signals:
    void changed(int index, const QString &step);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QRectF stepRect(int i) const;
    QStringList m_steps;
    int m_current = 0;
    bool m_clickable = true, m_vertical = false;
};

// Tab bar / segmented control: underline tabs, pills or a segmented button group.
class TabBarWidget : public ModernBase {
    Q_OBJECT
public:
    explicit TabBarWidget(QWidget *parent = 0);
    void setItems(const QStringList &items) { m_items = items; if (m_current >= m_items.size()) m_current = m_items.size() - 1; update(); }
    QStringList items() const { return m_items; }
    void setCurrent(int i);
    int current() const { return m_current; }
    QString currentText() const { return m_items.value(m_current); }
    void setTabStyle(const QString &s) { m_style = s; update(); }   // underline, pills, segmented
signals:
    void changed(int index, const QString &text);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
private:
    QVector<QRectF> rects() const;
    QStringList m_items;
    int m_current = 0, m_hover = -1;
    QString m_style = QStringLiteral("underline");
};

// Accordion: sections "Title|Text"; clicking a header opens it (one at a time unless multiple).
class AccordionWidget : public ModernBase {
    Q_OBJECT
public:
    explicit AccordionWidget(QWidget *parent = 0);
    void setSections(const QStringList &s);
    QStringList sections() const { return m_sections; }
    void setOpen(int i);
    int openIndex() const;
    void setAllowMultiple(bool m) { m_multi = m; }
signals:
    void changed(int index, const QString &title);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    struct Geo { QRectF header, body; };
    QVector<Geo> geometry() const;
    QStringList m_sections;
    QVector<bool> m_open;
    bool m_multi = false;
};

class IconWidget : public ModernBase {
    Q_OBJECT
public:
    explicit IconWidget(QWidget *parent = 0);
    void setIconName(const QString &i) { m_icon = i; update(); }
    QString iconName() const { return m_icon; }
    void setStroke(double s) { m_stroke = s; update(); }
    void setTile(const QString &t) { m_tile = t; update(); }          // none, soft, solid, circle
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QString m_icon = QStringLiteral("star"), m_tile = QStringLiteral("none");
    double m_stroke = 2.0;
};

class ProgressRingWidget : public ModernBase {
    Q_OBJECT
public:
    explicit ProgressRingWidget(QWidget *parent = 0);
    void setRange(double mn, double mx) { m_min = mn; m_max = mx; update(); }
    void setValue(double v) { m_value = v; update(); }
    double value() const { return m_value; }
    void setTitle(const QString &t) { m_title = t; update(); }
    void setSuffix(const QString &s) { m_suffix = s; update(); }
    void setDecimals(int d) { m_decimals = d; update(); }
    void setThickness(int t) { m_thickness = qBound(2, t, 40); update(); }
    void setShowPercent(bool p) { m_percent = p; update(); }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    double m_min = 0, m_max = 100, m_value = 0;
    int m_decimals = 0, m_thickness = 10;
    bool m_percent = true;
    QString m_title, m_suffix;
};

class SpinnerWidget : public ModernBase {
    Q_OBJECT
public:
    explicit SpinnerWidget(QWidget *parent = 0);
    void setRunning(bool r);
    bool isRunning() const { return m_running; }
    void setText(const QString &t) { m_textValue = t; update(); }
    QString text() const { return m_textValue; }
protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
private:
    QTimer m_timer;
    int m_angle = 0;
    bool m_running = true;
    QString m_textValue;
};

class AlertWidget : public ModernBase {
    Q_OBJECT
public:
    explicit AlertWidget(QWidget *parent = 0);
    void setTitle(const QString &t) { m_title = t; update(); }
    QString title() const { return m_title; }
    void setText(const QString &t) { m_textValue = t; update(); }
    QString text() const { return m_textValue; }
    void setVariant(const QString &v);
    QString variant() const { return m_variant; }
    void setAlertStyle(const QString &s) { m_style = s; update(); }   // soft, filled, outline, accentBar
    void setClosable(bool c) { m_closable = c; update(); }
    void setIconName(const QString &i) { m_icon = i; update(); }
signals:
    void closed();
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QRectF closeRect() const;
    QString m_title, m_textValue, m_variant = QStringLiteral("info"), m_style = QStringLiteral("soft"), m_icon;
    bool m_closable = false;
};

class BreadcrumbWidget : public ModernBase {
    Q_OBJECT
public:
    explicit BreadcrumbWidget(QWidget *parent = 0);
    void setItems(const QStringList &items) { m_items = items; update(); }
    QStringList items() const { return m_items; }
    void setSeparator(const QString &s) { m_sep = s; update(); }      // chevron, slash, dot
signals:
    void itemClicked(int index, const QString &item);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
private:
    QVector<QRectF> rects() const;
    QStringList m_items;
    QString m_sep = QStringLiteral("chevron");
    int m_hover = -1;
};

class ColorPickerWidget : public ModernBase {
    Q_OBJECT
public:
    explicit ColorPickerWidget(QWidget *parent = 0);
    void setColor(const QColor &c);
    QColor color() const { return m_color; }
    void setShowName(bool s) { m_showName = s; update(); }
    void setInteractive(bool i) { m_interactive = i; }
signals:
    void changed(const QString &color);
public slots:
    void pick();
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QColor m_color = QColor(0x2F, 0x6B, 0xED);
    bool m_showName = true, m_interactive = true;
};

// Card list: rows with an avatar or icon, a title, a subtitle and a value on the right.
// Items are "Title|Subtitle|Value|icon" or come from a query (title, subtitle, value, icon).
class CardListWidget : public QListWidget {
    Q_OBJECT
public:
    explicit CardListWidget(QWidget *parent = 0);
    void setRows(const QList<QStringList> &rows);
    void setItemsText(const QStringList &items);
    QList<QStringList> rows() const;
    void setAccent(const QColor &c) { m_accent = c; viewport()->update(); }
    QColor accent() const { return m_accent; }
    void setLeading(const QString &l) { m_leading = l; viewport()->update(); }   // avatar, icon, number, none
    QString leading() const { return m_leading; }
    void setRowHeight(int h);
    int rowHeightHint() const { return m_rowHeight; }
    QString selectedTitle() const;
signals:
    void rowSelected(int index, const QString &title);
private:
    QColor m_accent = QColor(0x2F, 0x6B, 0xED);
    QString m_leading = QStringLiteral("avatar");
    int m_rowHeight = 56;
};

// App bar: the coloured header of an app page with icon, title, subtitle and action buttons.
class AppBarWidget : public ModernBase {
    Q_OBJECT
public:
    explicit AppBarWidget(QWidget *parent = 0);
    void setTitle(const QString &t) { m_title = t; update(); }
    QString title() const { return m_title; }
    void setSubtitle(const QString &t) { m_subtitle = t; update(); }
    void setIconName(const QString &i) { m_icon = i; update(); }
    void setActions(const QStringList &a) { m_actions = a; update(); }   // "Text|icon"
    QStringList actions() const { return m_actions; }
    void setBarStyle(const QString &s) { m_style = s; update(); }       // filled, gradient, light
    void setRadius(int r) { m_radius = r; update(); }
signals:
    void actionClicked(const QString &action);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
private:
    QVector<QRectF> actionRects() const;
    QString m_title, m_subtitle, m_icon, m_style = QStringLiteral("gradient");
    QStringList m_actions;
    int m_hover = -1, m_radius = 0;
};

// Timeline: vertical list of events "Title|Time|Text" with dots and a line.
class TimelineWidget : public ModernBase {
    Q_OBJECT
public:
    explicit TimelineWidget(QWidget *parent = 0);
    void setRows(const QList<QStringList> &rows) { m_rows = rows; update(); }
    void setItemsText(const QStringList &items);
    QList<QStringList> rows() const { return m_rows; }
signals:
    void itemClicked(int index, const QString &title);
protected:
    void paintEvent(QPaintEvent *) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
private:
    QList<QStringList> m_rows;
};

struct WidgetItem;

// Creation, properties and uniform value access for the modern widgets (used by WidgetFactory
// and WidgetAdapter). Each function returns false / 0 when the widget is not a modern one.
namespace ModernFactory {
bool isModern(const QString &type);
QWidget *create(const QString &type, QWidget *parent);
bool apply(QWidget *w, const WidgetItem &item, bool designMode, const QString &baseCss);
bool value(QWidget *w, QVariant *out);
bool setValue(QWidget *w, const QVariant &v);
bool text(QWidget *w, QString *out);
bool setText(QWidget *w, const QString &t);
bool items(QWidget *w, QVariantList *out);
bool setItems(QWidget *w, const QVariantList &items);
bool currentIndex(QWidget *w, int *out);
bool title(QWidget *w, QString *out);
bool setTitle(QWidget *w, const QString &t);
bool setCurrentIndex(QWidget *w, int i);
// rows of a query for the list-like widgets (Card List, Timeline)
bool setRows(QWidget *w, const QVector<QVariantList> &rows);
}

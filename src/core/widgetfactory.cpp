#include "widgetfactory.h"
#include "loginwidgets.h"
#include "aipanel.h"
#include "theme.h"
#include "chartwidget.h"
#include "compat.h"
#include "extrawidgets.h"
#include "iconset.h"
#include "modernwidgets.h"
#include "widgetregistry.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTimeEdit>
#include <QDial>
#include <QDir>
#include <QFileInfo>
#include <QLCDNumber>
#include <QTimeEdit>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QTableView>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QFrame>

// ---------------------------------------------------------------- KpiCard
KpiCard::KpiCard(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("kpiCard"));
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(12, 8, 12, 8);
    l->setSpacing(2);
    m_title = new QLabel(this);
    m_value = new QLabel(this);
    QFont tf = m_title->font();
    tf.setPointSizeF(tf.pointSizeF() * 0.95);
    m_title->setFont(tf);
    QFont vf = m_value->font();
    vf.setBold(true);
    vf.setPointSizeF(vf.pointSizeF() * 2.0);
    m_value->setFont(vf);
    l->addWidget(m_title);
    l->addWidget(m_value);
    l->addStretch();
    setAccent(QColor("#2E86DE"));
}

void KpiCard::setTitle(const QString &t) { m_title->setText(t); }
QString KpiCard::title() const { return m_title->text(); }
void KpiCard::setValueText(const QString &v) { m_value->setText(v); }
QString KpiCard::valueText() const { return m_value->text(); }

void KpiCard::setValue(const QVariant &v)
{
    const int t = int(v.type());
    const bool number = t == int(QVariant::Double) || t == int(QVariant::Int) || t == int(QVariant::LongLong) || t == int(QVariant::UInt) || t == int(QVariant::ULongLong);
    if (!number || (m_prefix.isEmpty() && m_suffix.isEmpty() && m_decimals <= 0)) { setValueText(v.toString()); return; }
    const QLocale loc(QLocale::English);
    setValueText(m_prefix + (m_decimals > 0 ? loc.toString(v.toDouble(), 'f', m_decimals) : loc.toString(qRound64(v.toDouble()))) + m_suffix);
}

void KpiCard::setAccent(const QColor &c)
{
    setStyleSheet(QStringLiteral("KpiCard { background: white; border: 1px solid #dfe3e8; border-left: 5px solid %1; border-radius: 6px; }"
                                 "QLabel { border: none; background: transparent; }").arg(c.name()));
    m_title->setStyleSheet(QStringLiteral("color: #5d6d7e;"));
    m_value->setStyleSheet(QStringLiteral("color: %1;").arg(c.darker(115).name()));
}

void KpiCard::mousePressEvent(QMouseEvent *e)
{
    emit clicked();
    QFrame::mousePressEvent(e);
}

// ---------------------------------------------------------------- RecordNavigator
RecordNavigator::RecordNavigator(QWidget *parent) : QWidget(parent)
{
    QHBoxLayout *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(3);
    struct B { const char *icon; const char *tip; };
    const B nav[] = {{"chevrons-left", "First record"}, {"chevron-left", "Previous record"}, {"chevron-right", "Next record"}, {"chevrons-right", "Last record"}};
    QPushButton *buttons[4];
    for (int i = 0; i < 4; ++i) {
        buttons[i] = new QPushButton(this);
        buttons[i]->setIcon(IconSet::icon(QLatin1String(nav[i].icon), QColor("#64748B")));
        buttons[i]->setStyleSheet(QStringLiteral("padding: 4px 0;"));   // the theme's side padding leaves no room in 32 pixels
        buttons[i]->setToolTip(QLatin1String(nav[i].tip));
        buttons[i]->setAccessibleName(QLatin1String(nav[i].tip));
        buttons[i]->setFixedWidth(32);
        l->addWidget(buttons[i]);
    }
    m_status = new QLabel(QStringLiteral("0 of 0"), this);
    m_status->setAlignment(Qt::AlignCenter);
    m_status->setMinimumWidth(80);
    l->insertWidget(2, m_status, 1);
    QPushButton *add = new QPushButton(QStringLiteral("New"), this);
    QPushButton *del = new QPushButton(QStringLiteral("Delete"), this);
    QPushButton *save = new QPushButton(QStringLiteral("Save"), this);
    m_editButtons << add << del << save;
    foreach (QPushButton *b, m_editButtons) l->addWidget(b);
    connect(buttons[0], SIGNAL(clicked()), this, SIGNAL(first()));
    connect(buttons[1], SIGNAL(clicked()), this, SIGNAL(previous()));
    connect(buttons[2], SIGNAL(clicked()), this, SIGNAL(next()));
    connect(buttons[3], SIGNAL(clicked()), this, SIGNAL(last()));
    connect(add, SIGNAL(clicked()), this, SIGNAL(addNew()));
    connect(del, SIGNAL(clicked()), this, SIGNAL(remove()));
    connect(save, SIGNAL(clicked()), this, SIGNAL(save()));
}

void RecordNavigator::setStatus(const QString &s) { m_status->setText(s); }
void RecordNavigator::setEditButtonsVisible(bool v) { foreach (QPushButton *b, m_editButtons) b->setVisible(v); }

// ---------------------------------------------------------------- ImageView
void ImageView::setImagePath(const QString &path, bool scaled)
{
    m_path = path;
    m_scaled = scaled;
    m_pix = QPixmap(path);
    if (m_pix.isNull()) {
        setPixmap(QPixmap());
        setText(path.isEmpty() ? QStringLiteral("(image)") : QStringLiteral("(image not found)"));
        setStyleSheet(QStringLiteral("border: 1px dashed #aab; color: #889;"));
    } else {
        setStyleSheet(QString());
        resizeEvent(0);
    }
}

void ImageView::resizeEvent(QResizeEvent *)
{
    if (m_pix.isNull()) return;
    setPixmap(m_scaled ? m_pix.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation) : m_pix);
}

// ---------------------------------------------------------------- TimerWidget
TimerWidget::TimerWidget(QWidget *parent) : QLabel(parent)
{
    setText(QStringLiteral("⏱ Timer"));
    setAlignment(Qt::AlignCenter);
    setStyleSheet(QStringLiteral("background: #fef9e7; border: 1px dashed #d4ac0d; border-radius: 4px; color: #7d6608;"));
}

// ---------------------------------------------------------------- Factory
namespace WidgetFactory {

static QString s_baseDir;

void setBaseDir(const QString &dir) { s_baseDir = dir; }
QString baseDir() { return s_baseDir; }

QString resolvePath(const QString &path)
{
    if (path.isEmpty() || QFileInfo(path).isAbsolute() || s_baseDir.isEmpty()) return path;
    QString p = QDir(s_baseDir).filePath(path);
    return QFileInfo::exists(p) || !QFileInfo::exists(path) ? p : path;
}

QString typeOf(const QObject *w)
{
    return w ? w->property("sgabType").toString() : QString();
}

QWidget *create(const WidgetItem &item, QWidget *parent, bool designMode)
{
    const QString &t = item.type;
    QWidget *w = 0;
    if (t == QLatin1String("Label")) w = new QLabel(parent);
    else if (t == QLatin1String("Button") || t == QLatin1String("ExcelImport") || t == QLatin1String("ExcelExport") || t == QLatin1String("ReportButton")) {
        QPushButton *b = new QPushButton(parent);
        if (t == QLatin1String("ExcelImport") || t == QLatin1String("ExcelExport"))
            b->setStyleSheet(QStringLiteral("QPushButton { background: #1E8449; color: white; border-radius: 4px; padding: 4px 10px; } QPushButton:hover { background: #239B56; }"));
        else if (t == QLatin1String("ReportButton"))
            b->setStyleSheet(QStringLiteral("QPushButton { background: #2E86DE; color: white; border-radius: 4px; padding: 4px 10px; } QPushButton:hover { background: #3498DB; }"));
        w = b;
    }
    else if (t == QLatin1String("LineEdit") || t == QLatin1String("SearchBox")) w = new QLineEdit(parent);
    else if (t == QLatin1String("TextEdit")) w = new QPlainTextEdit(parent);
    else if (t == QLatin1String("SpinBox")) w = new QSpinBox(parent);
    else if (t == QLatin1String("DoubleSpinBox")) w = new QDoubleSpinBox(parent);
    else if (t == QLatin1String("CheckBox")) w = new QCheckBox(parent);
    else if (t == QLatin1String("RadioButton")) w = new QRadioButton(parent);
    else if (t == QLatin1String("ComboBox")) w = new QComboBox(parent);
    else if (t == QLatin1String("ListBox")) w = new QListWidget(parent);
    else if (t == QLatin1String("DateEdit")) { QDateEdit *d = new QDateEdit(parent); d->setCalendarPopup(true); w = d; }
    else if (t == QLatin1String("Calendar")) w = new QCalendarWidget(parent);
    else if (t == QLatin1String("Slider")) w = new QSlider(Qt::Horizontal, parent);
    else if (t == QLatin1String("ProgressBar")) w = new QProgressBar(parent);
    else if (t == QLatin1String("GroupBox")) w = new QGroupBox(parent);
    else if (t == QLatin1String("Panel") || t == QLatin1String("Line")) w = new QFrame(parent);
    else if (t == QLatin1String("Image")) w = new ImageView(parent);
    else if (t == QLatin1String("DataGrid")) {
        QTableView *v = new QTableView(parent);
        v->setSelectionBehavior(QAbstractItemView::SelectRows);
        v->setSelectionMode(QAbstractItemView::SingleSelection);
        v->horizontalHeader()->setStretchLastSection(true);
        v->verticalHeader()->setDefaultSectionSize(24);
        w = v;
    }
    else if (t == QLatin1String("RecordNavigator")) w = new RecordNavigator(parent);
    else if (t == QLatin1String("Chart")) w = new ChartWidget(parent);
    else if (t == QLatin1String("KpiCard")) w = new KpiCard(parent);
    else if (t == QLatin1String("AiAssistant")) {
        if (designMode) {
            // a still picture of the assistant: the real one starts in the running app, with its data
            QFrame *f = new QFrame(parent);
            f->setFrameShape(QFrame::StyledPanel);
            QVBoxLayout *l = new QVBoxLayout(f);
            QLabel *title = new QLabel(f);
            title->setObjectName(QStringLiteral("aiTitle"));
            l->addWidget(title);
            QLabel *body = new QLabel(QObject::tr("Offline AI data assistant. In the running app it looks at this app's data and offers "
                                                  "ready-made analyses, so users can pick one instead of typing:"), f);
            body->setWordWrap(true);
            Theme::setRole(body, QStringLiteral("muted"));
            l->addWidget(body);
            QGridLayout *g = new QGridLayout;
            const char *chips[] = {"Analysis report", "Find red flags", "Critical issues", "Recommendations", "Top performers", "Trends"};
            for (int i = 0; i < 6; ++i) {
                QPushButton *b = new QPushButton(QObject::tr(chips[i]), f);
                Theme::setRole(b, QStringLiteral("chip"));
                b->setFocusPolicy(Qt::NoFocus);
                g->addWidget(b, i / 2, i % 2);
            }
            l->addLayout(g);
            l->addStretch(1);
            QLineEdit *e = new QLineEdit(f);
            e->setPlaceholderText(QObject::tr("...or ask about the data in your own words"));
            e->setEnabled(false);
            l->addWidget(e);
            w = f;
        } else {
            w = new AiPanel(0, parent);
        }
    }
    else if (t == QLatin1String("LoginPanel")) w = new LoginPanel(parent, designMode);
    else if (t == QLatin1String("UserManager")) w = new UserManagerWidget(parent, designMode);
    else if (t == QLatin1String("UserMenu")) w = new UserMenuWidget(parent, designMode);
    else if (t == QLatin1String("ReportView")) w = new QTextBrowser(parent);
    else if (t == QLatin1String("Console")) {
        QPlainTextEdit *c = new QPlainTextEdit(parent);
        c->setReadOnly(true);
        QFont f(QStringLiteral("Monospace"));
        f.setStyleHint(QFont::TypeWriter);
        c->setFont(f);
        c->setStyleSheet(QStringLiteral("background: #1e1e1e; color: #d4d4d4;"));
        w = c;
    }
    else if (t == QLatin1String("Timer")) w = new TimerWidget(parent);
    else if (t == QLatin1String("Spreadsheet")) w = new SpreadsheetWidget(parent);
    else if (t == QLatin1String("PivotTable")) w = new PivotTableWidget(parent);
    else if (t == QLatin1String("TreeView")) w = new TreeViewWidget(parent);
    else if (t == QLatin1String("Gauge")) w = new GaugeWidget(parent);
    else if (t == QLatin1String("LcdNumber")) { QLCDNumber *l = new QLCDNumber(parent); l->setSegmentStyle(QLCDNumber::Flat); w = l; }
    else if (t == QLatin1String("Dial")) w = new QDial(parent);
    else if (t == QLatin1String("TimeEdit")) w = new QTimeEdit(parent);
    else if (t == QLatin1String("DateTimeEdit")) { QDateTimeEdit *d = new QDateTimeEdit(parent); d->setCalendarPopup(true); w = d; }
    else if (t == QLatin1String("ToggleSwitch")) w = new ToggleSwitch(parent);
    else if (t == QLatin1String("FilePicker")) w = new FilePicker(parent);
    else if (t == QLatin1String("Hyperlink")) w = new HyperlinkLabel(parent);
    else if (QWidget *mw = ModernFactory::create(t, parent)) w = mw;
    else {
        QLabel *l = new QLabel(QStringLiteral("Unknown widget: %1").arg(t), parent);
        l->setStyleSheet(QStringLiteral("color: red; border: 1px dashed red;"));
        w = l;
    }
    w->setProperty("sgabType", t);
    w->setProperty("sgabName", item.name);
    w->setObjectName(item.name);
    applyProperties(w, item, designMode);
    return w;
}

static QVariant propOrDefault(const WidgetItem &item, const QString &key)
{
    if (item.props.contains(key)) return item.props.value(key);
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    const PropDef *pd = wt ? wt->prop(key) : 0;
    return pd ? pd->def : QVariant();
}

void applyProperties(QWidget *w, const WidgetItem &item, bool designMode)
{
    const QString &t = item.type;
#define PROP(k) propOrDefault(item, QStringLiteral(k))
    w->setGeometry(item.geometry);
    w->setToolTip(PROP("toolTip").toString());
    if (!designMode) {
        w->setEnabled(PROP("enabled").toBool());
        w->setVisible(PROP("visible").toBool() && t != QLatin1String("Timer"));
    }
    QFont f = w->font();
    int fs = PROP("fontSize").toInt();
    if (fs > 0) f.setPointSize(fs);
    f.setBold(PROP("bold").toBool());
    w->setFont(f);

    QString css;
    QString color = PROP("textColor").toString();
    QString bg = PROP("background").toString();
    if (!color.isEmpty()) css += QStringLiteral("color: %1;").arg(color);
    if (!bg.isEmpty()) css += QStringLiteral("background-color: %1;").arg(bg);
    css += PROP("styleSheet").toString();
    // a style sheet overrides setFont(), so repeat the font settings in it
    if (!css.isEmpty()) {
        if (fs > 0) css += QStringLiteral("font-size: %1pt;").arg(fs);
        if (PROP("bold").toBool()) css += QStringLiteral("font-weight: bold;");
    }

    if (ModernFactory::apply(w, item, designMode, css)) return;

    if (t == QLatin1String("Label")) {
        QLabel *l = static_cast<QLabel *>(w);
        l->setText(PROP("text").toString());
        QString a = PROP("alignment").toString();
        l->setAlignment((a == QLatin1String("center") ? Qt::AlignHCenter : a == QLatin1String("right") ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        l->setWordWrap(PROP("wordWrap").toBool());
    } else if (QPushButton *b = qobject_cast<QPushButton *>(w)) {
        b->setText(PROP("text").toString());
        if (t == QLatin1String("Button")) {
            // modern variants: primary (filled), secondary (soft), outline, text, success, danger, warning
            const QString v = PROP("variant").toString();
            QColor a(PROP("accent").toString());
            if (!a.isValid()) a = ModernUi::variantColor(v == QLatin1String("success") || v == QLatin1String("danger") || v == QLatin1String("warning") ? v : QStringLiteral("primary"));
            const int radius = qBound(0, PROP("radius").toInt(), 40);
            QColor fg;
            QString rules;
            if (v == QLatin1String("primary") || v == QLatin1String("success") || v == QLatin1String("danger") || v == QLatin1String("warning")) {
                fg = ModernUi::onColor(a);
                rules = QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %1; border-radius: %3px; padding: 5px 14px; font-weight: 600; %5 }"
                                       "QPushButton:hover { background: %4; border-color: %4; } QPushButton:pressed { background: %1; }"
                                       "QPushButton:disabled { background: #CBD2DC; border-color: #CBD2DC; color: #F5F7FA; }")
                            .arg(a.name(), fg.name()).arg(radius).arg(a.lighter(112).name(), css);
            } else if (v == QLatin1String("secondary")) {
                fg = a.darker(120);
                rules = QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %1; border-radius: %3px; padding: 5px 14px; font-weight: 600; %5 }"
                                       "QPushButton:hover { background: %4; border-color: %4; } QPushButton:disabled { color: #98A2B3; }")
                            .arg(ModernUi::soft(a, 0.12).name(), fg.name()).arg(radius).arg(ModernUi::soft(a, 0.2).name(), css);
            } else if (v == QLatin1String("outline")) {
                fg = a.darker(110);
                rules = QStringLiteral("QPushButton { background: white; color: %1; border: 1px solid %2; border-radius: %3px; padding: 5px 14px; font-weight: 600; %5 }"
                                       "QPushButton:hover { background: %4; border-color: %1; } QPushButton:disabled { color: #98A2B3; border-color: #DDE2EA; }")
                            .arg(fg.name(), ModernUi::soft(a, 0.55).name()).arg(radius).arg(ModernUi::soft(a, 0.08).name(), css);
            } else if (v == QLatin1String("text")) {
                fg = a.darker(110);
                rules = QStringLiteral("QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-radius: %2px; padding: 5px 10px; font-weight: 600; %4 }"
                                       "QPushButton:hover { background: %3; } QPushButton:disabled { color: #98A2B3; }")
                            .arg(fg.name()).arg(radius).arg(ModernUi::soft(a, 0.1).name(), css);
            }
            if (!rules.isEmpty()) {
                QColor uc(PROP("textColor").toString());
                if (uc.isValid()) fg = uc;
                if (PROP("fontSize").toInt() > 0) rules.replace(QStringLiteral("font-weight: 600;"), QStringLiteral("font-weight: 600; font-size: %1pt;").arg(PROP("fontSize").toInt()));
                css = rules;
            }
            const QString icon = PROP("icon").toString().trimmed();
            if (!icon.isEmpty() && !IconSet::path(icon).isEmpty()) {
                b->setIcon(IconSet::buttonIcon(icon, fg.isValid() ? fg : QColor(0x1D, 0x24, 0x33)));
                b->setIconSize(QSize(22, 16));
            } else {
                b->setIcon(QIcon());
            }
        }
    } else if (t == QLatin1String("LineEdit") || t == QLatin1String("SearchBox")) {
        QLineEdit *e = static_cast<QLineEdit *>(w);
        e->setText(PROP("text").toString());
        e->setPlaceholderText(PROP("placeholder").toString());
        e->setReadOnly(PROP("readOnly").toBool());
        e->setEchoMode(PROP("password").toBool() ? QLineEdit::Password : QLineEdit::Normal);
        if (t == QLatin1String("SearchBox")) {
            e->setClearButtonEnabled(true);
            if (!e->property("sgabSearchIcon").toBool()) {
                e->setProperty("sgabSearchIcon", true);
                e->addAction(IconSet::icon(QStringLiteral("search"), QColor(0x8A, 0x94, 0xA6)), QLineEdit::LeadingPosition);
            }
            if (PROP("rounded").toBool())
                css = QStringLiteral("QLineEdit { border-radius: %1px; padding-left: 4px; %2 }").arg(qMax(6, item.geometry.height() / 2)).arg(css);
        }
    } else if (t == QLatin1String("TextEdit")) {
        QPlainTextEdit *e = static_cast<QPlainTextEdit *>(w);
        e->setPlainText(PROP("text").toString());
        e->setReadOnly(PROP("readOnly").toBool());
    } else if (t == QLatin1String("SpinBox")) {
        QSpinBox *s = static_cast<QSpinBox *>(w);
        s->setRange(PROP("minimum").toInt(), PROP("maximum").toInt());
        s->setValue(PROP("value").toInt());
    } else if (t == QLatin1String("DoubleSpinBox")) {
        QDoubleSpinBox *s = static_cast<QDoubleSpinBox *>(w);
        s->setDecimals(PROP("decimals").toInt());
        s->setRange(PROP("minimum").toDouble(), PROP("maximum").toDouble());
        s->setValue(PROP("value").toDouble());
        s->setPrefix(PROP("prefix").toString());
        s->setSuffix(PROP("suffix").toString());
    } else if (t == QLatin1String("CheckBox") || t == QLatin1String("RadioButton")) {
        QAbstractButton *b = static_cast<QAbstractButton *>(w);
        b->setText(PROP("text").toString());
        b->setChecked(PROP("checked").toBool());
    } else if (t == QLatin1String("ComboBox")) {
        QComboBox *c = static_cast<QComboBox *>(w);
        c->clear();
        if (PROP("addAllItem").toBool()) c->addItem(QStringLiteral("(All)"));
        c->addItems(PROP("items").toStringList());
        c->setEditable(PROP("editable").toBool());
    } else if (t == QLatin1String("ListBox")) {
        QListWidget *l = static_cast<QListWidget *>(w);
        l->clear();
        l->addItems(PROP("items").toStringList());
    } else if (t == QLatin1String("DateEdit")) {
        QDateEdit *d = static_cast<QDateEdit *>(w);
        d->setDisplayFormat(PROP("displayFormat").toString());
        QDate date = QDate::fromString(PROP("date").toString(), Qt::ISODate);
        d->setDate(date.isValid() ? date : QDate::currentDate());
    } else if (t == QLatin1String("Slider")) {
        QSlider *s = static_cast<QSlider *>(w);
        s->setOrientation(PROP("orientation").toString() == QLatin1String("vertical") ? Qt::Vertical : Qt::Horizontal);
        s->setRange(PROP("minimum").toInt(), PROP("maximum").toInt());
        s->setValue(PROP("value").toInt());
    } else if (t == QLatin1String("ProgressBar")) {
        QProgressBar *p = static_cast<QProgressBar *>(w);
        p->setRange(PROP("minimum").toInt(), PROP("maximum").toInt());
        p->setValue(PROP("value").toInt());
    } else if (t == QLatin1String("GroupBox")) {
        static_cast<QGroupBox *>(w)->setTitle(PROP("title").toString());
    } else if (t == QLatin1String("Panel")) {
        QFrame *fr = static_cast<QFrame *>(w);
        QString frame = PROP("frame").toString();
        int radius = PROP("radius").toInt();
        QString bgc = bg.isEmpty() ? QStringLiteral("#ffffff") : bg;
        QString border = frame == QLatin1String("box") ? QStringLiteral("1px solid #d0d7de") : QStringLiteral("none");
        fr->setObjectName(item.name);
        css = QStringLiteral("QFrame#%1 { background-color: %2; border: %3; border-radius: %4px; } %5")
                  .arg(item.name, bgc, border).arg(radius).arg(PROP("styleSheet").toString());
        if (frame == QLatin1String("none"))
            css = QStringLiteral("QFrame#%1 { background: %2; border: none; border-radius: %3px; } %4")
                      .arg(item.name, bg.isEmpty() ? QStringLiteral("transparent") : bg).arg(radius).arg(PROP("styleSheet").toString());
    } else if (t == QLatin1String("Line")) {
        QFrame *fr = static_cast<QFrame *>(w);
        fr->setFrameShape(PROP("orientation").toString() == QLatin1String("vertical") ? QFrame::VLine : QFrame::HLine);
        fr->setFrameShadow(QFrame::Sunken);
    } else if (t == QLatin1String("Image")) {
        static_cast<ImageView *>(w)->setImagePath(resolvePath(PROP("path").toString()), PROP("scaled").toBool());
    } else if (t == QLatin1String("DataGrid")) {
        QTableView *v = static_cast<QTableView *>(w);
        v->setAlternatingRowColors(PROP("alternatingRows").toBool());
        v->setSortingEnabled(PROP("sortable").toBool() && !designMode);
        v->setEditTriggers(PROP("editable").toBool() ? QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed
                                                     : QAbstractItemView::NoEditTriggers);
    } else if (t == QLatin1String("RecordNavigator")) {
        static_cast<RecordNavigator *>(w)->setEditButtonsVisible(PROP("showEditButtons").toBool());
    } else if (t == QLatin1String("Chart")) {
        ChartWidget *c = static_cast<ChartWidget *>(w);
        c->setChartType(PROP("chartType").toString());
        c->setTitle(PROP("title").toString());
        c->setShowValues(PROP("showValues").toBool());
        if (designMode && c->labels().isEmpty()) {
            QVariantList sample;
            const char *labels[] = {"Jan", "Feb", "Mar", "Apr", "May"};
            const double values[] = {12, 19, 7, 15, 22};
            for (int i = 0; i < 5; ++i) sample << QVariant(QVariantList() << QLatin1String(labels[i]) << values[i]);
            c->setRows(sample);
        }
    } else if (LoginPanel *lp = qobject_cast<LoginPanel *>(w)) {
        lp->setTitle(PROP("title").toString());
        lp->setSubtitle(PROP("subtitle").toString());
        lp->setButtonText(PROP("buttonText").toString());
        lp->setUserLabel(PROP("userLabel").toString());
        lp->setPasswordLabel(PROP("passwordLabel").toString());
        lp->setIconName(PROP("icon").toString());
        lp->setAccent(QColor(PROP("accent").toString()));
        lp->setPasswordToggle(PROP("showPasswordToggle").toBool());
        lp->setKeySignIn(PROP("faceSignIn").toBool(), PROP("fingerprintSignIn").toBool());
        css.clear();
    } else if (UserManagerWidget *um = qobject_cast<UserManagerWidget *>(w)) {
        um->setTitle(PROP("title").toString());
        QStringList roles;
        foreach (const QVariant &v, PROP("roles").toList()) roles << v.toString();
        if (roles.isEmpty()) roles = PROP("roles").toStringList();
        um->setRoles(roles);
        um->setHistoryVisible(PROP("showHistory").toBool());
        css.clear();
    } else if (UserMenuWidget *mu = qobject_cast<UserMenuWidget *>(w)) {
        mu->setRoleVisible(PROP("showRole").toBool());
        mu->setChangePasswordVisible(PROP("showChangePassword").toBool());
        mu->setAccent(QColor(PROP("accent").toString()));
        css.clear();
    } else if (t == QLatin1String("AiAssistant")) {
        if (AiPanel *p = qobject_cast<AiPanel *>(w)) {
            p->setTitle(PROP("title").toString());
            p->setResultTableVisible(PROP("showResultTable").toBool());
        } else if (QLabel *l = w->findChild<QLabel *>(QStringLiteral("aiTitle"))) {
            l->setText(QStringLiteral("<b style='font-size:12pt'>&#10022; %1</b>").arg(PROP("title").toString().toHtmlEscaped()));
        }
        css.clear();
    } else if (t == QLatin1String("KpiCard")) {
        KpiCard *k = static_cast<KpiCard *>(w);
        k->setTitle(PROP("title").toString());
        k->setFormat(PROP("prefix").toString(), PROP("suffix").toString(), PROP("decimals").toInt());
        k->setValueText(PROP("prefix").toString() + PROP("value").toString() + PROP("suffix").toString());
        QColor accent(PROP("accent").toString());
        k->setAccent(accent.isValid() ? accent : QColor("#2E86DE"));
        css.clear();   // card manages its own style
    } else if (t == QLatin1String("ReportView")) {
        QString html = PROP("html").toString();
        static_cast<QTextBrowser *>(w)->setHtml(html.isEmpty() && designMode ? QStringLiteral("<i style='color:gray'>Report output appears here</i>") : html);
    } else if (t == QLatin1String("Timer")) {
        TimerWidget *tw = static_cast<TimerWidget *>(w);
        tw->timer()->setInterval(qMax(10, PROP("interval").toInt()));
    } else if (t == QLatin1String("Spreadsheet")) {
        SpreadsheetWidget *sw = static_cast<SpreadsheetWidget *>(w);
        sw->setEditable(PROP("editable").toBool() && !designMode);
        sw->setShowTabs(PROP("showTabs").toBool());
        QString files = PROP("filePath").toString().trimmed();
        QString key = files + QLatin1Char('|') + PROP("sheet").toString();
        if (w->property("sgabLoadedKey").toString() != key) {
            w->setProperty("sgabLoadedKey", key);
            QStringList paths;
            foreach (const QString &f, files.split(QLatin1Char(';'), SGAB_SKIP_EMPTY)) paths << resolvePath(f.trimmed());
            QStringList sheets;
            foreach (const QString &sh, PROP("sheet").toString().split(QLatin1Char(','), SGAB_SKIP_EMPTY)) sheets << sh.trimmed();
            if (!paths.isEmpty()) {
                QString err;
                sw->load(paths, sheets, &err);
                if (!err.isEmpty()) sw->setToolTip(err);
            } else if (PROP("bindTable").toString().isEmpty()) {
                sw->clearSheets();
            }
        }
    } else if (t == QLatin1String("TreeView")) {
        QStringList items = PROP("items").toStringList();
        if (!items.isEmpty() || PROP("bindTable").toString().isEmpty())
            static_cast<TreeViewWidget *>(w)->setPaths(items.isEmpty() && designMode ? QStringList() << "Group A/Item 1" << "Group A/Item 2" << "Group B/Item 3" : items);
    } else if (t == QLatin1String("PivotTable")) {
        PivotTableWidget *pv = static_cast<PivotTableWidget *>(w);
        if (designMode && PROP("bindTable").toString().isEmpty())
            pv->setPivot(QList<QVariantList>() << (QVariantList() << "Row 1" << "Col A" << 10) << (QVariantList() << "Row 1" << "Col B" << 20)
                                               << (QVariantList() << "Row 2" << "Col A" << 30), 0, PROP("showTotals").toBool(), PROP("rowField").toString());
    } else if (t == QLatin1String("Gauge")) {
        GaugeWidget *g = static_cast<GaugeWidget *>(w);
        g->setTitle(PROP("title").toString());
        g->setRange(PROP("minimum").toDouble(), PROP("maximum").toDouble());
        g->setValue(PROP("value").toDouble());
        g->setSuffix(PROP("suffix").toString());
        g->setDecimals(PROP("decimals").toInt());
        QColor accent(PROP("accent").toString());
        g->setAccent(accent.isValid() ? accent : QColor("#2E86DE"));
    } else if (t == QLatin1String("LcdNumber")) {
        QLCDNumber *l = static_cast<QLCDNumber *>(w);
        l->setDigitCount(qBound(1, PROP("digits").toInt(), 30));
        l->display(PROP("value").toDouble());
    } else if (t == QLatin1String("Dial")) {
        QDial *d = static_cast<QDial *>(w);
        d->setRange(PROP("minimum").toInt(), PROP("maximum").toInt());
        d->setValue(PROP("value").toInt());
        d->setNotchesVisible(PROP("notches").toBool());
    } else if (t == QLatin1String("TimeEdit")) {
        QTimeEdit *te = static_cast<QTimeEdit *>(w);
        te->setDisplayFormat(PROP("format").toString().isEmpty() ? QStringLiteral("HH:mm") : PROP("format").toString());
        QTime tm = QTime::fromString(PROP("value").toString(), Qt::ISODate);
        te->setTime(tm.isValid() ? tm : QTime(9, 0));
    } else if (t == QLatin1String("DateTimeEdit")) {
        QDateTimeEdit *de = static_cast<QDateTimeEdit *>(w);
        de->setDisplayFormat(PROP("format").toString().isEmpty() ? QStringLiteral("yyyy-MM-dd HH:mm") : PROP("format").toString());
        QDateTime dt = QDateTime::fromString(PROP("value").toString(), Qt::ISODate);
        de->setDateTime(dt.isValid() ? dt : QDateTime(QDate::currentDate(), QTime(9, 0)));
    } else if (t == QLatin1String("ToggleSwitch")) {
        ToggleSwitch *ts = static_cast<ToggleSwitch *>(w);
        ts->setText(PROP("text").toString());
        ts->setChecked(PROP("checked").toBool());
        QColor ac(PROP("accent").toString());
        ts->setAccent(ac.isValid() ? ac : QColor(0x2F, 0x6B, 0xED));
    } else if (t == QLatin1String("FilePicker")) {
        FilePicker *fp = static_cast<FilePicker *>(w);
        fp->setPath(PROP("text").toString());
        fp->setMode(PROP("mode").toString());
        fp->setFilter(PROP("filter").toString());
        fp->setPlaceholder(PROP("placeholder").toString());
        fp->setButtonText(PROP("buttonText").toString());
    } else if (t == QLatin1String("Hyperlink")) {
        HyperlinkLabel *h = static_cast<HyperlinkLabel *>(w);
        h->setLink(PROP("text").toString(), PROP("url").toString());
        h->setOpenUrl(PROP("openUrl").toBool() && !designMode);
    }
    if (!css.isEmpty() || t != QLatin1String("KpiCard")) {
        // Keep factory default styles for special buttons unless the user overrides colors.
        bool special = t == QLatin1String("ExcelImport") || t == QLatin1String("ExcelExport") || t == QLatin1String("ReportButton");
        if (!(special && css.isEmpty()) && t != QLatin1String("Timer") && t != QLatin1String("Console") && t != QLatin1String("AiAssistant")
            && t != QLatin1String("LoginPanel") && t != QLatin1String("UserManager") && t != QLatin1String("UserMenu"))
            w->setStyleSheet(css);
    }
#undef PROP
}

} // namespace WidgetFactory

// ---------------------------------------------------------------- Adapter
namespace WidgetAdapter {

QVariant value(QWidget *w)
{
    { QVariant mv; if (ModernFactory::value(w, &mv)) return mv; }
    const QString t = WidgetFactory::typeOf(w);
    if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) return e->text();
    if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) return e->toPlainText();
    if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) return s->value();
    if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) return s->value();
    if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w))
        if (!de->specialValueText().isEmpty() && de->dateTime() == de->minimumDateTime()) return QString();   // blank
    if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) return d->date().toString(Qt::ISODate);
    if (QTimeEdit *te = qobject_cast<QTimeEdit *>(w)) return te->time().toString(QStringLiteral("HH:mm:ss"));
    if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w)) return de->dateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
    if (QDial *d = qobject_cast<QDial *>(w)) return d->value();
    if (QLCDNumber *l = qobject_cast<QLCDNumber *>(w)) return l->value();
    if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) return g->value();
    if (FilePicker *fp = qobject_cast<FilePicker *>(w)) return fp->path();
    if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) return sw->sheetNames().value(sw->currentSheet());
    if (TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(w)) return tv->selectedPath();
    if (HyperlinkLabel *h = qobject_cast<HyperlinkLabel *>(w)) return h->url();
    if (QCalendarWidget *c = qobject_cast<QCalendarWidget *>(w)) return c->selectedDate().toString(Qt::ISODate);
    if (qobject_cast<QCheckBox *>(w) || qobject_cast<QRadioButton *>(w)) return static_cast<QAbstractButton *>(w)->isChecked();
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) return c->currentText();
    if (QListWidget *l = qobject_cast<QListWidget *>(w)) return l->currentItem() ? l->currentItem()->text() : QString();
    if (QSlider *s = qobject_cast<QSlider *>(w)) return s->value();
    if (QProgressBar *p = qobject_cast<QProgressBar *>(w)) return p->value();
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) return k->valueText();
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) return b->toHtml();
    if (TimerWidget *tw = qobject_cast<TimerWidget *>(w)) return tw->timer()->isActive();
    return text(w);
    Q_UNUSED(t);
}

// false = the widget has no value of its own
static bool applyValue(QWidget *w, const QVariant &v)
{
    if (ModernFactory::setValue(w, v)) return true;
    if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) { e->setText(v.isNull() ? QString() : v.toString()); return true; }
    if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) {
        if (WidgetFactory::typeOf(w) == QLatin1String("Console")) e->appendPlainText(v.toString());
        else e->setPlainText(v.isNull() ? QString() : v.toString());
        return true;
    }
    if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) { s->setValue(v.toInt()); return true; }
    if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) { s->setValue(v.toDouble()); return true; }
    if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) {
        QDate date = v.type() == QVariant::Date ? v.toDate() : QDate::fromString(v.toString().left(10), Qt::ISODate);
        if (date.isValid()) d->setDate(date);
        return true;
    }
    if (QTimeEdit *te = qobject_cast<QTimeEdit *>(w)) {
        QTime tm = v.type() == QVariant::Time ? v.toTime() : QTime::fromString(v.toString().trimmed(), Qt::ISODate);
        if (!tm.isValid()) tm = QTime::fromString(v.toString().trimmed(), QStringLiteral("H:mm"));
        if (tm.isValid()) te->setTime(tm);
        return true;
    }
    if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w)) {
        QDateTime dt = v.type() == QVariant::DateTime ? v.toDateTime() : QDateTime::fromString(v.toString().trimmed().replace(' ', 'T'), Qt::ISODate);
        if (dt.isValid()) de->setDateTime(dt);
        return true;
    }
    if (QDial *d = qobject_cast<QDial *>(w)) { d->setValue(v.toInt()); return true; }
    if (QLCDNumber *l = qobject_cast<QLCDNumber *>(w)) { l->display(v.toDouble()); return true; }
    if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) { g->setValue(v.toDouble()); return true; }
    if (FilePicker *fp = qobject_cast<FilePicker *>(w)) { fp->setPath(v.toString()); return true; }
    if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) { sw->setCurrentSheet(sw->sheetIndex(v)); return true; }
    if (HyperlinkLabel *h = qobject_cast<HyperlinkLabel *>(w)) { h->setLink(h->linkText(), v.toString()); return true; }
    if (QCalendarWidget *c = qobject_cast<QCalendarWidget *>(w)) {
        QDate date = v.type() == QVariant::Date ? v.toDate() : QDate::fromString(v.toString().left(10), Qt::ISODate);
        if (date.isValid()) c->setSelectedDate(date);
        return true;
    }
    if (qobject_cast<QCheckBox *>(w) || qobject_cast<QRadioButton *>(w)) {
        QString s = v.toString().toLower();
        static_cast<QAbstractButton *>(w)->setChecked(v.type() == QVariant::Bool ? v.toBool() : (s == "1" || s == "true" || s == "yes" || s == "y"));
        return true;
    }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) {
        int i = c->findText(v.toString());
        if (i >= 0) c->setCurrentIndex(i);
        else if (c->isEditable()) c->setEditText(v.toString());
        else if (!v.toString().isEmpty()) { c->addItem(v.toString()); c->setCurrentIndex(c->count() - 1); }
        else c->setCurrentIndex(-1);
        return true;
    }
    if (QListWidget *l = qobject_cast<QListWidget *>(w)) {
        QList<QListWidgetItem *> found = l->findItems(v.toString(), Qt::MatchExactly);
        if (!found.isEmpty()) l->setCurrentItem(found.first());
        return true;
    }
    if (QSlider *s = qobject_cast<QSlider *>(w)) { s->setValue(v.toInt()); return true; }
    if (QProgressBar *p = qobject_cast<QProgressBar *>(w)) { p->setValue(v.toInt()); return true; }
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) { k->setValue(v); return true; }
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) { b->setHtml(v.toString()); return true; }
    if (TimerWidget *tw = qobject_cast<TimerWidget *>(w)) { if (v.toBool()) tw->timer()->start(); else tw->timer()->stop(); return true; }
    return false;
}

static bool applyText(QWidget *w, const QString &t);

void setValue(QWidget *w, const QVariant &v)
{
    if (!applyValue(w, v)) applyText(w, v.toString());
}

QString text(QWidget *w)
{
    { QString mt; if (ModernFactory::text(w, &mt)) return mt; }
    if (HyperlinkLabel *h = qobject_cast<HyperlinkLabel *>(w)) return h->linkText();
    if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) return g->title();
    if (qobject_cast<FilePicker *>(w) || qobject_cast<SpreadsheetWidget *>(w) || qobject_cast<TreeViewWidget *>(w)
        || qobject_cast<QDial *>(w) || qobject_cast<QLCDNumber *>(w)) return value(w).toString();
    if (QLabel *l = qobject_cast<QLabel *>(w)) return l->text();
    if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w)) return b->text();
    if (QGroupBox *g = qobject_cast<QGroupBox *>(w)) return g->title();
    if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) return c->title();
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) return k->valueText();
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) return b->toPlainText();
    if (qobject_cast<QLineEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QListWidget *>(w)
        || qobject_cast<QDateEdit *>(w) || qobject_cast<QAbstractSpinBox *>(w))
        return value(w).toString();
    if (QAbstractSpinBox *s = qobject_cast<QAbstractSpinBox *>(w)) return s->text();
    return QString();
}

static bool applyText(QWidget *w, const QString &t)
{
    if (ModernFactory::setText(w, t)) return true;
    if (HyperlinkLabel *h = qobject_cast<HyperlinkLabel *>(w)) { h->setLink(t, h->url()); return true; }
    if (GaugeWidget *g = qobject_cast<GaugeWidget *>(w)) { g->setTitle(t); return true; }
    if (QLabel *l = qobject_cast<QLabel *>(w)) { l->setText(t); return true; }
    if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w)) { b->setText(t); return true; }
    if (QGroupBox *g = qobject_cast<QGroupBox *>(w)) { g->setTitle(t); return true; }
    if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) { c->setTitle(t); return true; }
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) { k->setValueText(t); return true; }
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) { b->setHtml(t); return true; }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) { if (c->isEditable()) c->setEditText(t); else applyValue(w, t); return true; }
    return false;
}

void setText(QWidget *w, const QString &t)
{
    if (!applyText(w, t)) applyValue(w, t);
}

QVariantList items(QWidget *w)
{
    QVariantList out;
    if (ModernFactory::items(w, &out)) return out;
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) for (int i = 0; i < c->count(); ++i) out << c->itemText(i);
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) for (int i = 0; i < l->count(); ++i) out << l->item(i)->text();
    else if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) foreach (const QString &n, sw->sheetNames()) out << n;
    else if (TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(w)) {
        QList<QTreeWidgetItem *> stack;
        for (int i = tv->topLevelItemCount() - 1; i >= 0; --i) stack << tv->topLevelItem(i);
        while (!stack.isEmpty()) {
            QTreeWidgetItem *it = stack.takeLast();
            QStringList parts;
            for (QTreeWidgetItem *p = it; p; p = p->parent()) parts.prepend(p->text(0));
            out << parts.join(QLatin1Char('/'));
            for (int i = it->childCount() - 1; i >= 0; --i) stack << it->child(i);
        }
    }
    return out;
}

void setItems(QWidget *w, const QVariantList &items)
{
    if (ModernFactory::setItems(w, items)) return;
    QStringList s;
    foreach (const QVariant &v, items) s << v.toString();
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) {
        QString cur = c->currentText();
        bool b = c->blockSignals(true);
        c->clear();
        c->addItems(s);
        int i = c->findText(cur);
        c->setCurrentIndex(i >= 0 ? i : (c->count() ? 0 : -1));
        c->blockSignals(b);
    } else if (QListWidget *l = qobject_cast<QListWidget *>(w)) {
        bool b = l->blockSignals(true);
        l->clear();
        l->addItems(s);
        l->blockSignals(b);
    } else if (TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(w)) {
        tv->setPaths(s);
    }
}

void addItem(QWidget *w, const QVariant &item)
{
    { QVariantList cur; if (ModernFactory::items(w, &cur)) { cur << item; ModernFactory::setItems(w, cur); return; } }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->addItem(item.toString());
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->addItem(item.toString());
    else if (TreeViewWidget *tv = qobject_cast<TreeViewWidget *>(w)) {
        QStringList all;
        foreach (const QVariant &v, items(w)) all << v.toString();
        all << item.toString();
        tv->setPaths(all);
    }
    else if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) e->appendPlainText(item.toString());
}

void clear(QWidget *w)
{
    { QVariantList cur; if (ModernFactory::items(w, &cur)) { ModernFactory::setItems(w, QVariantList()); return; } }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->clear();
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->clear();
    else if (QTreeWidget *tw = qobject_cast<QTreeWidget *>(w)) tw->clear();
    else if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) sw->clearSheets();
    else if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) e->clear();
    else if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) e->clear();
    else if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) c->clear();
    else if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) b->clear();
    else if (QLabel *l = qobject_cast<QLabel *>(w)) l->clear();
}

int currentIndex(QWidget *w)
{
    { int mi = -1; if (ModernFactory::currentIndex(w, &mi)) return mi; }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) return c->currentIndex();
    if (QListWidget *l = qobject_cast<QListWidget *>(w)) return l->currentRow();
    if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) return sw->currentSheet();
    if (QTableView *t = qobject_cast<QTableView *>(w)) return t->currentIndex().isValid() ? t->currentIndex().row() : -1;
    return -1;
}

void setCurrentIndex(QWidget *w, int i)
{
    if (ModernFactory::setCurrentIndex(w, i)) return;
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->setCurrentIndex(i);
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->setCurrentRow(i);
    else if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w)) sw->setCurrentSheet(i);
    else if (QTableView *t = qobject_cast<QTableView *>(w)) { if (t->model()) t->selectRow(i); }
}

} // namespace WidgetAdapter

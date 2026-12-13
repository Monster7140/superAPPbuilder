#include "widgetfactory.h"
#include "chartwidget.h"
#include "widgetregistry.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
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
    struct B { const char *text; const char *tip; };
    const B nav[] = {{"|<", "First record"}, {"<", "Previous record"}, {">", "Next record"}, {">|", "Last record"}};
    QPushButton *buttons[4];
    for (int i = 0; i < 4; ++i) {
        buttons[i] = new QPushButton(QLatin1String(nav[i].text), this);
        buttons[i]->setToolTip(QLatin1String(nav[i].tip));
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

    if (t == QLatin1String("Label")) {
        QLabel *l = static_cast<QLabel *>(w);
        l->setText(PROP("text").toString());
        QString a = PROP("alignment").toString();
        l->setAlignment((a == QLatin1String("center") ? Qt::AlignHCenter : a == QLatin1String("right") ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        l->setWordWrap(PROP("wordWrap").toBool());
    } else if (QPushButton *b = qobject_cast<QPushButton *>(w)) {
        b->setText(PROP("text").toString());
    } else if (t == QLatin1String("LineEdit") || t == QLatin1String("SearchBox")) {
        QLineEdit *e = static_cast<QLineEdit *>(w);
        e->setText(PROP("text").toString());
        e->setPlaceholderText(PROP("placeholder").toString());
        e->setReadOnly(PROP("readOnly").toBool());
        e->setEchoMode(PROP("password").toBool() ? QLineEdit::Password : QLineEdit::Normal);
        if (t == QLatin1String("SearchBox")) e->setClearButtonEnabled(true);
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
        static_cast<ImageView *>(w)->setImagePath(PROP("path").toString(), PROP("scaled").toBool());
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
    } else if (t == QLatin1String("KpiCard")) {
        KpiCard *k = static_cast<KpiCard *>(w);
        k->setTitle(PROP("title").toString());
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
    }
    if (!css.isEmpty() || t != QLatin1String("KpiCard")) {
        // Keep factory default styles for special buttons unless the user overrides colors.
        bool special = t == QLatin1String("ExcelImport") || t == QLatin1String("ExcelExport") || t == QLatin1String("ReportButton");
        if (!(special && css.isEmpty()) && t != QLatin1String("Timer") && t != QLatin1String("Console"))
            w->setStyleSheet(css);
    }
#undef PROP
}

} // namespace WidgetFactory

// ---------------------------------------------------------------- Adapter
namespace WidgetAdapter {

QVariant value(QWidget *w)
{
    const QString t = WidgetFactory::typeOf(w);
    if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) return e->text();
    if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) return e->toPlainText();
    if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) return s->value();
    if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) return s->value();
    if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) return d->date().toString(Qt::ISODate);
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

void setValue(QWidget *w, const QVariant &v)
{
    if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) { e->setText(v.isNull() ? QString() : v.toString()); return; }
    if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) {
        if (WidgetFactory::typeOf(w) == QLatin1String("Console")) e->appendPlainText(v.toString());
        else e->setPlainText(v.isNull() ? QString() : v.toString());
        return;
    }
    if (QSpinBox *s = qobject_cast<QSpinBox *>(w)) { s->setValue(v.toInt()); return; }
    if (QDoubleSpinBox *s = qobject_cast<QDoubleSpinBox *>(w)) { s->setValue(v.toDouble()); return; }
    if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) {
        QDate date = v.type() == QVariant::Date ? v.toDate() : QDate::fromString(v.toString().left(10), Qt::ISODate);
        if (date.isValid()) d->setDate(date);
        return;
    }
    if (QCalendarWidget *c = qobject_cast<QCalendarWidget *>(w)) {
        QDate date = v.type() == QVariant::Date ? v.toDate() : QDate::fromString(v.toString().left(10), Qt::ISODate);
        if (date.isValid()) c->setSelectedDate(date);
        return;
    }
    if (qobject_cast<QCheckBox *>(w) || qobject_cast<QRadioButton *>(w)) {
        QString s = v.toString().toLower();
        static_cast<QAbstractButton *>(w)->setChecked(v.type() == QVariant::Bool ? v.toBool() : (s == "1" || s == "true" || s == "yes" || s == "y"));
        return;
    }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) {
        int i = c->findText(v.toString());
        if (i >= 0) c->setCurrentIndex(i);
        else if (c->isEditable()) c->setEditText(v.toString());
        else if (!v.toString().isEmpty()) { c->addItem(v.toString()); c->setCurrentIndex(c->count() - 1); }
        else c->setCurrentIndex(-1);
        return;
    }
    if (QListWidget *l = qobject_cast<QListWidget *>(w)) {
        QList<QListWidgetItem *> found = l->findItems(v.toString(), Qt::MatchExactly);
        if (!found.isEmpty()) l->setCurrentItem(found.first());
        return;
    }
    if (QSlider *s = qobject_cast<QSlider *>(w)) { s->setValue(v.toInt()); return; }
    if (QProgressBar *p = qobject_cast<QProgressBar *>(w)) { p->setValue(v.toInt()); return; }
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) { k->setValueText(v.toString()); return; }
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) { b->setHtml(v.toString()); return; }
    if (TimerWidget *tw = qobject_cast<TimerWidget *>(w)) { if (v.toBool()) tw->timer()->start(); else tw->timer()->stop(); return; }
    setText(w, v.toString());
}

QString text(QWidget *w)
{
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

void setText(QWidget *w, const QString &t)
{
    if (QLabel *l = qobject_cast<QLabel *>(w)) { l->setText(t); return; }
    if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w)) { b->setText(t); return; }
    if (QGroupBox *g = qobject_cast<QGroupBox *>(w)) { g->setTitle(t); return; }
    if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) { c->setTitle(t); return; }
    if (KpiCard *k = qobject_cast<KpiCard *>(w)) { k->setValueText(t); return; }
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) { b->setHtml(t); return; }
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) { if (c->isEditable()) c->setEditText(t); else setValue(w, t); return; }
    setValue(w, t);
}

QVariantList items(QWidget *w)
{
    QVariantList out;
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) for (int i = 0; i < c->count(); ++i) out << c->itemText(i);
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) for (int i = 0; i < l->count(); ++i) out << l->item(i)->text();
    return out;
}

void setItems(QWidget *w, const QVariantList &items)
{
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
    }
}

void addItem(QWidget *w, const QVariant &item)
{
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->addItem(item.toString());
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->addItem(item.toString());
    else if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) e->appendPlainText(item.toString());
}

void clear(QWidget *w)
{
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->clear();
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->clear();
    else if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) e->clear();
    else if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) e->clear();
    else if (ChartWidget *c = qobject_cast<ChartWidget *>(w)) c->clear();
    else if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w)) b->clear();
    else if (QLabel *l = qobject_cast<QLabel *>(w)) l->clear();
}

int currentIndex(QWidget *w)
{
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) return c->currentIndex();
    if (QListWidget *l = qobject_cast<QListWidget *>(w)) return l->currentRow();
    if (QTableView *t = qobject_cast<QTableView *>(w)) return t->currentIndex().isValid() ? t->currentIndex().row() : -1;
    return -1;
}

void setCurrentIndex(QWidget *w, int i)
{
    if (QComboBox *c = qobject_cast<QComboBox *>(w)) c->setCurrentIndex(i);
    else if (QListWidget *l = qobject_cast<QListWidget *>(w)) l->setCurrentRow(i);
    else if (QTableView *t = qobject_cast<QTableView *>(w)) { if (t->model()) t->selectRow(i); }
}

} // namespace WidgetAdapter

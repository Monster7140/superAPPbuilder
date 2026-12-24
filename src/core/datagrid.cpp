#include "datagrid.h"
#include "compat.h"
#include "csv.h"
#include "databinder.h"
#include "database.h"
#include "griddialogs.h"
#include "iconset.h"
#include "numberformat.h"
#include "sheetbuilder.h"

#include <QAction>
#include <QApplication>
#include <QCalendarWidget>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTimeEdit>
#include <QDesktopServices>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScrollBar>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlQueryModel>
#include <QSqlRecord>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QAbstractButton>
#include <QToolTip>
#include <QUrl>
#include <QWheelEvent>
#include <QtMath>

namespace {

QString gtr(const char *s) { return QCoreApplication::translate("Grid", s); }

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t), qRound(a.blue() + (b.blue() - a.blue()) * t));
}

const int kHeaderButton = 18;
const int kStatusHeight = 22;
const int kToolBarHeight = 32;

// The app's accent: style sheets give the views a pale highlight for selected cells
QColor accentColor() { return qApp->palette().color(QPalette::Highlight); }
const int kUndoSteps = 200;

} // namespace

// ---------------------------------------------------------------- header with filter buttons and sort arrows

class GridHeader : public QHeaderView {
public:
    GridHeader(DataGridView *grid, QWidget *parent) : QHeaderView(Qt::Horizontal, parent), m_grid(grid)
    {
        setSectionsClickable(true);
        setHighlightSections(true);
        setMouseTracking(true);
        setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        setContextMenuPolicy(Qt::DefaultContextMenu);
    }

protected:
    QRect buttonRect(int logical) const
    {
        const QRect r(sectionViewportPosition(logical), 0, sectionSize(logical), height());
        return QRect(r.right() - kHeaderButton, r.top(), kHeaderButton, r.height());
    }

    void paintSection(QPainter *p, const QRect &rect, int logical) const override
    {
        if (!rect.isValid()) return;
        QStyleOptionHeader opt;
        initStyleOption(&opt);
        opt.rect = rect;
        opt.section = logical;
        opt.state |= QStyle::State_Raised;
        const bool current = selectionModel() && selectionModel()->currentIndex().column() == logical;
        if (current) opt.state |= QStyle::State_On;
        const int visual = visualIndex(logical);
        opt.position = count() == 1 ? QStyleOptionHeader::OnlyOneSection : visual == 0 ? QStyleOptionHeader::Beginning
                       : visual == count() - 1 ? QStyleOptionHeader::End : QStyleOptionHeader::Middle;
        p->save();
        style()->drawControl(QStyle::CE_HeaderSection, &opt, p, this);
        p->restore();
        const GridColumn c = m_grid->column(logical);
        const bool filtered = m_grid->columnFilter(c.name).active();
        const QColor ink = palette().color(QPalette::ButtonText), accent = accentColor();
        QRect text = rect.adjusted(7, 0, -4, 0);
        const bool button = m_grid->filterButtons();
        if (button) {
            const QRect b = QRect(rect.right() - kHeaderButton, rect.top(), kHeaderButton, rect.height());
            text.setRight(b.left() - 1);
            const bool hot = m_hot == logical;
            if (hot) { p->fillRect(b.adjusted(1, 3, -2, -4), QColor(accent.red(), accent.green(), accent.blue(), 40)); }
            QColor ic = filtered || hot ? accent : ink;
            if (!filtered && !hot) ic.setAlpha(110);
            IconSet::paint(p, filtered ? QStringLiteral("funnel") : QStringLiteral("chevron-down"),
                           QRectF(b.center().x() - 5.5, b.center().y() - 5.5, 12, 12), ic, 2.4);
        }
        bool desc = false;
        const int pos = m_grid->sortPosition(logical, &desc);
        if (pos >= 0 && text.width() > 30) {
            IconSet::paint(p, desc ? QStringLiteral("arrow-down") : QStringLiteral("arrow-up"), QRectF(text.right() - 11, rect.center().y() - 5.5, 12, 12), accent, 2.4);
            text.setRight(text.right() - 13);
            if (pos > 0) {   // 2nd, 3rd... sort column
                QFont f = font();
                f.setPointSizeF(qMax(5.0, f.pointSizeF() * 0.75));
                p->setFont(f);
                p->setPen(accent);
                p->drawText(QRect(text.right() - 8, rect.top(), 9, rect.height()), Qt::AlignCenter, QString::number(pos + 1));
                text.setRight(text.right() - 9);
            }
        }
        QFont f = font();
        f.setBold(true);
        p->setFont(f);
        p->setPen(filtered ? accent : ink);
        const QString title = m_grid->columnTitle(logical) + (c.required ? QStringLiteral(" *") : QString());
        const int align = c.align == QLatin1String("center") ? Qt::AlignHCenter
                        : c.align == QLatin1String("right") || (c.align.isEmpty() && m_grid->isNumericColumn(logical)) ? Qt::AlignRight : Qt::AlignLeft;
        const QFontMetrics fm(f);
        if (sgabTextWidth(fm, title) > text.width()) p->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(title, Qt::ElideRight, text.width()));
        else p->drawText(text, align | Qt::AlignVCenter, title);
    }

    QSize sectionSizeFromContents(int logical) const override
    {
        QSize s = QHeaderView::sectionSizeFromContents(logical);
        QFont f = font();
        f.setBold(true);
        bool d = false;
        const GridColumn c = m_grid->column(logical);
        s.setWidth(sgabTextWidth(QFontMetrics(f), m_grid->columnTitle(logical)) + 16 + (c.required ? 8 : 0) + (m_grid->filterButtons() ? kHeaderButton : 0)
                   + (m_grid->sortPosition(logical, &d) >= 0 ? 14 : 0));
        return s;
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        m_pressed = -1;
        m_moved = false;
        const int l = logicalIndexAt(e->pos());
        if (e->button() == Qt::LeftButton && l >= 0) {
            if (m_grid->filterButtons() && !m_grid->isDesign() && buttonRect(l).contains(e->pos()) && cursor().shape() != Qt::SplitHCursor) {
                m_grid->showFilterMenu(l, viewport()->mapToGlobal(QPoint(buttonRect(l).right(), height())));
                return;
            }
            m_pressed = l;
            m_pressAt = e->pos();
        }
        QHeaderView::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int l = logicalIndexAt(e->pos());
        const int hot = l >= 0 && m_grid->filterButtons() && buttonRect(l).contains(e->pos()) ? l : -1;
        if (hot != m_hot) { m_hot = hot; viewport()->update(); }
        if (m_pressed >= 0 && (e->pos() - m_pressAt).manhattanLength() > 6) m_moved = true;
        QHeaderView::mouseMoveEvent(e);
    }

    void leaveEvent(QEvent *e) override { m_hot = -1; viewport()->update(); QHeaderView::leaveEvent(e); }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const int pressed = m_pressed;
        const bool resizing = cursor().shape() == Qt::SplitHCursor;
        m_pressed = -1;
        QHeaderView::mouseReleaseEvent(e);
        if (e->button() != Qt::LeftButton || pressed < 0 || m_moved || resizing || m_grid->isDesign()) return;
        if (logicalIndexAt(e->pos()) != pressed) return;
        if (e->modifiers() & Qt::ControlModifier) return;           // Ctrl+click only selects the column
        if (m_grid->isSortable()) m_grid->toggleSort(pressed, e->modifiers() & Qt::ShiftModifier);
    }

    void contextMenuEvent(QContextMenuEvent *e) override
    {
        const int l = logicalIndexAt(e->pos());
        if (l < 0 || m_grid->isDesign()) return;
        QMenu *m = m_grid->headerMenu(l);
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->popup(e->globalPos());
    }

    bool viewportEvent(QEvent *e) override
    {
        if (e->type() == QEvent::ToolTip) {
            QHelpEvent *h = static_cast<QHelpEvent *>(e);
            const int l = logicalIndexAt(h->pos());
            if (l < 0) return true;
            const GridColumn c = m_grid->column(l);
            QStringList t;
            t << m_grid->columnTitle(l);
            if (!c.formula.isEmpty()) t << gtr("Calculated: ") + '=' + c.formula;
            if (m_grid->columnFilter(c.name).active()) t << gtr("Filtered");
            QToolTip::showText(h->globalPos(), t.join('\n'), this);
            return true;
        }
        return QHeaderView::viewportEvent(e);
    }

private:
    DataGridView *m_grid;
    int m_hot = -1, m_pressed = -1;
    bool m_moved = false;
    QPoint m_pressAt;
};

// ---------------------------------------------------------------- cells

class GridDelegate : public QStyledItemDelegate {
public:
    explicit GridDelegate(DataGridView *grid) : QStyledItemDelegate(grid), m_grid(grid) {}

    void initStyleOption(QStyleOptionViewItem *o, const QModelIndex &i) const override
    {
        QStyledItemDelegate::initStyleOption(o, i);
        const GridColumn c = m_grid->column(i.column());
        const QString type = m_grid->columnType(i.column());
        o->features |= QStyleOptionViewItem::HasDisplay;
        QColor sectionColor;
        o->text = m_grid->displayText(i.row(), i.column(), &sectionColor);
        o->displayAlignment = Qt::AlignVCenter | (c.align == QLatin1String("center") ? Qt::AlignHCenter
            : c.align == QLatin1String("right") || (c.align.isEmpty() && NumberFormat::isNumber(i.data(Qt::EditRole))) ? Qt::AlignRight : Qt::AlignLeft);
        if (m_grid->zoom() != 100 && o->font.pointSizeF() > 0) {
            o->font.setPointSizeF(o->font.pointSizeF() * m_grid->zoom() / 100.0);
            o->fontMetrics = QFontMetrics(o->font);
        }
        if (type == QLatin1String("link")) { o->font.setUnderline(true); o->palette.setColor(QPalette::Text, o->palette.color(QPalette::Link)); }
        if (sectionColor.isValid()) o->palette.setColor(QPalette::Text, sectionColor);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &i) const override
    {
        QStyleOptionViewItem o = option;
        initStyleOption(&o, i);
        const QString type = m_grid->columnType(i.column());
        const DataGridView::Look look = m_grid->look(i.row(), i.column());
        const CellStyle &s = look.style;
        if (s.bold) o.font.setBold(true);
        if (s.italic) o.font.setItalic(true);
        if (s.underline) o.font.setUnderline(true);
        if (!s.color.isEmpty()) o.palette.setColor(QPalette::Text, QColor(s.color));
        const bool selected = o.state & QStyle::State_Selected;
        const QColor accent = accentColor();
        // Cell selections are a light tint (like Excel) so formats stay readable; whole-row mode keeps the solid colour.
        if (selected) o.palette.setColor(QPalette::HighlightedText, o.palette.color(QPalette::Text));
        const QColor base = o.palette.color(QPalette::Base);
        const bool isCurrent = m_grid->currentIndex() == i;

        if (!s.background.isEmpty()) p->fillRect(o.rect, QColor(s.background));
        else if (o.features & QStyleOptionViewItem::Alternate) p->fillRect(o.rect, o.palette.color(QPalette::AlternateBase));
        if (m_grid->isCurrentRowTinted(i.row()) && !selected) p->fillRect(o.rect, QColor(accent.red(), accent.green(), accent.blue(), 16));
        if (look.bar >= 0) {
            const QRect r = o.rect.adjusted(2, 3, -2, -3);
            const int w = qRound(r.width() * qBound(0.0, look.bar, 1.0));
            if (w > 0) p->fillRect(QRect(r.left(), r.top(), w, r.height()), mix(base, look.barColor, 0.55));
        }
        if (selected && !(isCurrent && m_grid->selectionBehavior() == QAbstractItemView::SelectItems))
            p->fillRect(o.rect, QColor(accent.red(), accent.green(), accent.blue(), 46));

        p->save();
        p->setClipRect(o.rect);
        p->setRenderHint(QPainter::Antialiasing);
        QRect tr = o.rect.adjusted(6, 0, -6, 0);
        const QVariant raw = i.data(Qt::EditRole);
        if (look.icon >= 0) {
            static const char *icons[] = {"arrow-down", "arrow-right", "arrow-up"};
            static const QRgb colors[] = {0xFFC8372D, 0xFFD69100, 0xFF1C8C4C};
            IconSet::paint(p, QLatin1String(icons[look.icon]), QRectF(tr.left(), o.rect.center().y() - 6, 13, 13), QColor(colors[look.icon]), 2.6);
            tr.setLeft(tr.left() + 17);
        }
        if (type == QLatin1String("checkbox")) {
            const QRectF b(o.rect.center().x() - 7, o.rect.center().y() - 7, 15, 15);
            const bool on = raw.toString() != QLatin1String("0") && !raw.toString().isEmpty() && raw.toString().compare(QLatin1String("false"), Qt::CaseInsensitive) != 0;
            p->setPen(QPen(on ? accent : mix(o.palette.color(QPalette::Text), base, 0.5), 1.4));
            p->setBrush(on ? QBrush(accent) : QBrush(Qt::NoBrush));
            p->drawRoundedRect(b, 3.5, 3.5);
            if (on) IconSet::paint(p, QStringLiteral("check"), b.adjusted(1.5, 1.5, -1.5, -1.5), Qt::white, 3.4);
        } else if (type == QLatin1String("stars") && !raw.isNull()) {
            const double v = raw.toDouble();
            for (int k = 0; k < 5; ++k) {
                p->save();
                p->translate(tr.left() + k * 16, o.rect.center().y() - 6.5);
                p->scale(14 / 24.0, 14 / 24.0);
                p->setPen(QPen(QColor(0xF5, 0x9E, 0x0B), 2));
                p->setBrush(k + 0.5 <= v ? QBrush(QColor(0xF5, 0x9E, 0x0B)) : QBrush(Qt::NoBrush));
                p->drawPath(IconSet::path(QStringLiteral("star")));
                p->restore();
            }
        } else if (type == QLatin1String("progress") && NumberFormat::isNumber(raw)) {
            const double v = raw.toDouble(), f = qBound(0.0, qAbs(v) <= 1.0 && m_grid->column(i.column()).format.contains('%') ? v : v / 100.0, 1.0);
            const QString label = m_grid->column(i.column()).format.isEmpty() ? NumberFormat::plain(raw) + '%' : o.text;
            const int lw = sgabTextWidth(QFontMetrics(o.font), QStringLiteral("100.0%")) + 4;
            const QRectF track(tr.left(), o.rect.center().y() - 3, qMax(10, tr.width() - lw), 7);
            p->setPen(Qt::NoPen);
            p->setBrush(mix(base, o.palette.color(QPalette::Text), 0.12));
            p->drawRoundedRect(track, 3.5, 3.5);
            if (f > 0) { p->setBrush(s.color.isEmpty() ? accent : QColor(s.color)); p->drawRoundedRect(QRectF(track.left(), track.top(), qMax(7.0, track.width() * f), 7), 3.5, 3.5); }
            p->setPen(o.palette.color(QPalette::Text));
            p->setFont(o.font);
            p->drawText(QRect(tr.right() - lw, tr.top(), lw, tr.height()), Qt::AlignRight | Qt::AlignVCenter, label);
        } else if (type == QLatin1String("badge") && !o.text.isEmpty()) {
            CellStyle look2 = s;
            if (look2.background.isEmpty()) {   // a steady colour per text
                static const QRegExp good("paid|done|complete[d]?|active|approved|yes|ok|closed|delivered|in stock", Qt::CaseInsensitive),
                    bad("late|overdue|failed|cancell?ed|rejected|blocked|error|no|critical|out of stock|high", Qt::CaseInsensitive),
                    wait("open|pending|waiting|draft|new|in progress|on hold|low|medium", Qt::CaseInsensitive);
                static const char *names[] = {"blue", "purple", "gray", "orange"};
                uint h = 0;
                for (int k = 0; k < o.text.size(); ++k) h = h * 31 + o.text.at(k).toLower().unicode();
                GridRule::namedStyle(QLatin1String(good.exactMatch(o.text) ? "green" : bad.exactMatch(o.text) ? "red" : wait.exactMatch(o.text) ? "yellow" : names[h % 4]), &look2);
            }
            const QFontMetrics fm(o.font);
            const int w = qMin(tr.width(), sgabTextWidth(fm, o.text) + 16), h = qMin(o.rect.height() - 4, fm.height() + 3);
            const int x = o.displayAlignment & Qt::AlignHCenter ? tr.center().x() - w / 2 : tr.left();
            const QRectF b(x, o.rect.center().y() - h / 2.0 + 0.5, w, h);
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(look2.background));
            p->drawRoundedRect(b, h / 2.0, h / 2.0);
            p->setPen(QColor(look2.color.isEmpty() ? QStringLiteral("#1A1D24") : look2.color));
            p->setFont(o.font);
            p->drawText(b, Qt::AlignCenter, fm.elidedText(o.text, Qt::ElideRight, w - 10));
        } else {
            const bool list = isCurrent && m_grid->canEdit(i.column()) && !m_grid->isDesign() && (!m_grid->column(i.column()).list.isEmpty() || !m_grid->column(i.column()).listFrom.isEmpty());
            if (list) {
                IconSet::paint(p, QStringLiteral("chevron-down"), QRectF(o.rect.right() - 15, o.rect.center().y() - 6, 13, 13), accent, 2.4);
                tr.setRight(tr.right() - 12);
            }
            p->setFont(o.font);
            p->setPen(o.palette.color(QPalette::Text));
            const QFontMetrics fm(o.font);
            if (m_grid->wordWrap()) p->drawText(tr, int(o.displayAlignment) | Qt::TextWordWrap, o.text);
            else {
                const QString line = o.text.contains('\n') ? QString(o.text).replace('\n', ' ') : o.text;
                // a number that does not fit must not look like a smaller number
                const bool tooWide = sgabTextWidth(fm, line) > tr.width() + 6;
                p->drawText(tr.adjusted(-3, 0, 3, 0), int(o.displayAlignment) | Qt::TextSingleLine,
                            tooWide && NumberFormat::isNumber(raw) ? QString(qMax(1, tr.width() / qMax(1, sgabTextWidth(fm, QStringLiteral("#")))), '#')
                                                                   : fm.elidedText(line, Qt::ElideRight, tr.width() + 6));
            }
        }
        p->restore();
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &i) const override
    {
        const QStringList choices = m_grid->choices(i.column());
        if (!choices.isEmpty()) {
            QComboBox *c = new QComboBox(parent);
            c->addItem(QString());
            c->addItems(choices);
            c->setMaxVisibleItems(14);
            c->setFrame(false);
            GridDelegate *self = const_cast<GridDelegate *>(this);
            connect(c, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), self, [self, c](int) { emit self->commitData(c); emit self->closeEditor(c); });
            return c;
        }
        if (m_grid->isDateColumn(i.column())) {
            QDateTime dt;
            const QVariant v = i.data(Qt::EditRole);
            if (v.toString().isEmpty() || (NumberFormat::toDateTime(v, &dt) && dt.time() == QTime(0, 0))) {
                QDateEdit *d = new QDateEdit(parent);
                d->setCalendarPopup(true);
                d->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
                d->setFrame(false);
                return d;
            }
        }
        QLineEdit *e = new QLineEdit(parent);
        e->setFrame(false);
        return e;
    }

    void setEditorData(QWidget *w, const QModelIndex &i) const override
    {
        const QVariant v = i.data(Qt::EditRole);
        if (QComboBox *c = qobject_cast<QComboBox *>(w)) {
            const QString t = NumberFormat::plain(v);
            int k = c->findText(t, Qt::MatchFixedString);
            if (k < 0 && !t.isEmpty()) { c->insertItem(1, t); k = 1; }
            c->setCurrentIndex(qMax(0, k));
            QMetaObject::invokeMethod(c, "showPopup", Qt::QueuedConnection);
        } else if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) {
            QDateTime dt;
            d->setDate(NumberFormat::toDateTime(v, &dt) ? dt.date() : QDate::currentDate());
        } else if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) {
            const bool percent = NumberFormat::isNumber(v) && m_grid->column(i.column()).format.contains('%');
            e->setText(percent ? NumberFormat::plain(v.toDouble() * 100) + '%' : NumberFormat::plain(v));
            if (NumberFormat::isNumber(v)) e->setAlignment(Qt::AlignRight);
            e->selectAll();
        }
    }

    void setModelData(QWidget *w, QAbstractItemModel *, const QModelIndex &i) const override
    {
        QVariant v;
        if (QComboBox *c = qobject_cast<QComboBox *>(w)) v = c->currentText();
        else if (QDateEdit *d = qobject_cast<QDateEdit *>(w)) v = d->date().toString(Qt::ISODate);
        else if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) {
            v = e->text();
            double n = 0;
            if (m_grid->column(i.column()).format.contains('%') && !e->text().contains('%') && NumberFormat::parseNumber(e->text(), &n)) v = e->text() + '%';
        }
        m_grid->commitEditor(i, v);
    }

    void updateEditorGeometry(QWidget *w, const QStyleOptionViewItem &o, const QModelIndex &) const override
    {
        w->setGeometry(o.rect.adjusted(0, 0, -1, -1));
    }

    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (e->type() == QEvent::KeyPress) {
            const int k = static_cast<QKeyEvent *>(e)->key();
            m_grid->editorFinished(k == Qt::Key_Return || k == Qt::Key_Enter);
        }
        return QStyledItemDelegate::eventFilter(o, e);
    }

private:
    DataGridView *m_grid;
};

// ---------------------------------------------------------------- frozen columns: a second view over the left edge

class GridFrozenView : public QTableView {
public:
    explicit GridFrozenView(DataGridView *grid) : QTableView(grid), m_grid(grid)
    {
        setHorizontalHeader(new GridHeader(grid, this));
        verticalHeader()->hide();
        setFocusPolicy(Qt::NoFocus);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(grid->verticalScrollMode());
        horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        connect(grid->verticalScrollBar(), &QScrollBar::valueChanged, verticalScrollBar(), &QScrollBar::setValue);
        connect(verticalScrollBar(), &QScrollBar::valueChanged, grid->verticalScrollBar(), &QScrollBar::setValue);
    }
    bool startEdit(const QModelIndex &i, EditTrigger t, QEvent *e) { return QTableView::edit(i, t, e); }
    void repaintCells() { viewport()->update(); horizontalHeader()->viewport()->update(); }

protected:
    bool edit(const QModelIndex &i, EditTrigger t, QEvent *e) override { return m_grid->edit(i, t, e); }
    void closeEditor(QWidget *w, QAbstractItemDelegate::EndEditHint h) override { QTableView::closeEditor(w, QAbstractItemDelegate::NoHint); m_grid->setFocus(); m_grid->closeEditor(0, h); }
    void contextMenuEvent(QContextMenuEvent *e) override
    {
        if (m_grid->isDesign()) return;
        QMenu *m = m_grid->cellMenu();
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->popup(e->globalPos());
    }
    void mousePressEvent(QMouseEvent *e) override { m_grid->setFocus(); QTableView::mousePressEvent(e); }
    void wheelEvent(QWheelEvent *e) override { QApplication::sendEvent(m_grid->viewport(), e); }
    void paintEvent(QPaintEvent *e) override
    {
        QTableView::paintEvent(e);
        QPainter p(viewport());
        p.setPen(QPen(palette().color(QPalette::Mid), 1.5));
        p.drawLine(viewport()->width() - 1, 0, viewport()->width() - 1, viewport()->height());
    }

private:
    DataGridView *m_grid;
};

// ---------------------------------------------------------------- totals row and status bar

class GridFooter : public QWidget {
public:
    explicit GridFooter(DataGridView *g) : QWidget(g), m_grid(g) { setMouseTracking(true); }

protected:
    int totalsHeight() const { return m_grid->showsTotals() ? height() - (m_grid->showsStatus() ? kStatusHeight : 0) : 0; }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QPalette pal = m_grid->palette();
        const QColor text = pal.color(QPalette::Text), accent = accentColor();
        const QRect vp = m_grid->viewport()->geometry();
        const int left = vp.left() - x(), th = totalsHeight();
        if (th > 0) {
            p.fillRect(0, 0, width(), th, mix(pal.color(QPalette::Base), accent, 0.07));
            p.setPen(QPen(mix(pal.color(QPalette::Base), accent, 0.6), 1.4));
            p.drawLine(0, 0, width(), 0);
            QFont f = m_grid->font();
            f.setBold(true);
            if (f.pointSizeF() > 0) f.setPointSizeF(f.pointSizeF() * m_grid->zoom() / 100.0);
            p.setFont(f);
            if (left > 14) { p.setPen(accent); IconSet::paint(&p, QStringLiteral("variable"), QRectF(left / 2 - 7, th / 2 - 7, 14, 14), accent, 2); }
            p.save();
            p.setClipRect(left, 0, vp.width(), th);
            const int frozen = frozenWidth();
            bool labelled = false;
            for (int pass = 0; pass < 2; ++pass) {
                // frozen columns last, over the scrolled ones
                if (pass == 0 && frozen > 0) p.setClipRect(left + frozen, 0, vp.width() - frozen, th);
                if (pass == 1) p.setClipRect(left, 0, frozen, th);
                for (int v = 0; v < m_grid->horizontalHeader()->count(); ++v) {
                    const int l = m_grid->horizontalHeader()->logicalIndex(v);
                    if (m_grid->isColumnHidden(l)) continue;
                    const bool fz = isFrozen(l);
                    if (fz != (pass == 1)) continue;
                    const int x0 = left + (fz ? frozenX(l) : m_grid->columnViewportPosition(l));
                    const QRect r(x0, 0, m_grid->columnWidth(l), th);
                    const QString t = m_grid->totalText(l);
                    const QRect tr = r.adjusted(6, 0, -6, 0);
                    p.setPen(text);
                    if (!t.isEmpty()) {
                        const GridColumn c = m_grid->column(l);
                        const int a = c.align == QLatin1String("center") ? Qt::AlignHCenter : m_grid->isNumericColumn(l) ? Qt::AlignRight : Qt::AlignLeft;
                        p.drawText(tr, a | Qt::AlignVCenter, QFontMetrics(f).elidedText(t, Qt::ElideRight, tr.width()));
                    } else if (!labelled && firstShown() == l) {
                        p.drawText(tr, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(f).elidedText(gtr("Total"), Qt::ElideRight, tr.width()));
                        labelled = true;
                    }
                    if (m_hover == l) { p.setPen(accent); p.drawRect(r.adjusted(0, 1, -1, -2)); }
                }
            }
            p.restore();
        }
        if (m_grid->showsStatus()) {
            const QRect r(0, th, width(), height() - th);
            p.fillRect(r, pal.color(QPalette::AlternateBase));
            p.setPen(mix(pal.color(QPalette::Base), text, 0.15));
            p.drawLine(0, th, width(), th);
            QFont f = m_grid->font();
            if (f.pointSizeF() > 0) f.setPointSizeF(qMax(6.0, f.pointSizeF() - 0.5));
            p.setFont(f);
            p.setPen(mix(pal.color(QPalette::Base), text, 0.7));
            const QString rows = m_grid->rowCountText(), stats = m_grid->statusText();
            p.drawText(r.adjusted(8, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, rows);
            const int used = sgabTextWidth(QFontMetrics(f), rows) + 24;
            p.drawText(r.adjusted(used, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, QFontMetrics(f).elidedText(stats, Qt::ElideLeft, qMax(0, r.width() - used - 8)));
        }
    }

    int columnAt(const QPoint &pos) const
    {
        if (pos.y() >= totalsHeight()) return -1;
        const int left = m_grid->viewport()->geometry().left() - x();
        for (int l = 0; l < m_grid->horizontalHeader()->count(); ++l)
            if (isFrozen(l) && pos.x() >= left + frozenX(l) && pos.x() < left + frozenX(l) + m_grid->columnWidth(l)) return l;
        return m_grid->columnAt(pos.x() - left);
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int l = m_grid->isDesign() ? -1 : columnAt(e->pos());
        if (l != m_hover) { m_hover = l; setCursor(l >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
    }
    void leaveEvent(QEvent *) override { m_hover = -1; update(); }
    void mousePressEvent(QMouseEvent *e) override
    {
        const int l = m_grid->isDesign() ? -1 : columnAt(e->pos());
        if (l >= 0) m_grid->showTotalsMenu(l, mapToGlobal(e->pos()));
    }

private:
    int firstShown() const
    {
        for (int v = 0; v < m_grid->horizontalHeader()->count(); ++v)
            if (!m_grid->isColumnHidden(m_grid->horizontalHeader()->logicalIndex(v))) return m_grid->horizontalHeader()->logicalIndex(v);
        return -1;
    }
    bool isFrozen(int logical) const { return frozenX(logical) >= 0; }
    int frozenWidth() const
    {
        int w = 0;
        for (int l = 0; l < m_grid->horizontalHeader()->count(); ++l) if (isFrozen(l)) w += m_grid->columnWidth(l);
        return w;
    }
    int frozenX(int logical) const
    {
        int n = m_grid->frozenColumns(), x0 = 0;
        for (int v = 0; v < m_grid->horizontalHeader()->count() && n > 0; ++v) {
            const int l = m_grid->horizontalHeader()->logicalIndex(v);
            if (m_grid->isColumnHidden(l)) continue;
            if (l == logical) return x0;
            x0 += m_grid->columnWidth(l);
            --n;
        }
        return -1;
    }
    DataGridView *m_grid;
    int m_hover = -1;
};

// ---------------------------------------------------------------- optional tool bar

class GridToolBar : public QWidget {
public:
    explicit GridToolBar(DataGridView *g) : QWidget(g), m_grid(g)
    {
        QHBoxLayout *l = new QHBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 4);
        l->setSpacing(2);
        m_add = button("plus", "Add row (Ctrl++)", [g]() { g->addRow(); });
        m_del = button("trash", "Delete the selected rows (Ctrl+-)", [g]() { g->deleteRows(g->selectedRows()); });
        gap();
        m_undo = button("undo-2", "Undo (Ctrl+Z)", [g]() { g->undo(); });
        m_redo = button("redo-2", "Redo (Ctrl+Y)", [g]() { g->redo(); });
        gap();
        button("copy", "Copy with headers (Ctrl+Shift+C)", [g]() { QApplication::clipboard()->setText(g->copyText(true)); });
        button("search", "Find and replace (Ctrl+F)", [g]() { g->showFind(false); });
        m_clear = button("funnel", "Clear all filters", [g]() { g->clearFilters(); });
        gap();
        button("variable", "Totals row", [g]() { g->setTotalsVisible(!g->showsTotals()); });
        m_custom = button("table-properties", "Columns, formats and rules", [g]() { g->showColumnSettings(); });
        button("file-down", "Export what is shown to Excel or CSV", [g]() {
            const QString path = QFileDialog::getSaveFileName(g, gtr("Export table"), g->tableName() + QStringLiteral(".xlsx"), gtr("Excel (*.xlsx);;CSV (*.csv)"));
            QString err;
            if (!path.isEmpty() && !g->exportTo(path, &err)) emit g->problem(err);
        });
        l->addStretch(1);
    }
    void sync(bool customize)
    {
        m_add->setEnabled(m_grid->isDesign() || m_grid->canAdd());
        m_del->setEnabled(m_grid->isDesign() || (m_grid->canDelete() && m_grid->currentIndex().isValid()));
        m_undo->setEnabled(!m_grid->undoText().isEmpty());
        m_redo->setEnabled(!m_grid->redoText().isEmpty());
        m_clear->setEnabled(m_grid->hasFilters());
        m_custom->setVisible(customize);
        IconSet::tint(this, m_grid->palette().color(QPalette::Text));
    }
private:
    template <class F> QToolButton *button(const char *icon, const char *tip, F f)
    {
        QToolButton *b = new QToolButton(this);
        b->setProperty("sgabIcon", QLatin1String(icon));
        b->setIconSize(QSize(16, 16));
        b->setToolTip(gtr(tip));
        b->setAccessibleName(gtr(tip));
        b->setAutoRaise(true);
        b->setFixedSize(28, 26);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, m_grid, f);
        layout()->addWidget(b);
        return b;
    }
    void gap() { static_cast<QHBoxLayout *>(layout())->addSpacing(8); }
    DataGridView *m_grid;
    QToolButton *m_add, *m_del, *m_undo, *m_redo, *m_clear, *m_custom;
};

// ---------------------------------------------------------------- the view

DataGridView::DataGridView(QWidget *parent) : QTableView(parent)
{
    m_header = new GridHeader(this, this);
    setHorizontalHeader(m_header);
    setItemDelegate(new GridDelegate(this));
    setSelectionBehavior(SelectItems);
    setSelectionMode(ExtendedSelection);
    setHorizontalScrollMode(ScrollPerPixel);
    m_header->setSectionsMovable(true);
    m_header->setStretchLastSection(true);
    m_header->setMinimumSectionSize(24);
    verticalHeader()->setDefaultSectionSize(m_rowHeight);
    verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    verticalHeader()->setDefaultAlignment(Qt::AlignCenter);
    setWordWrap(false);
    m_footer = new GridFooter(this);
    m_footer->hide();
    connect(m_header, &QHeaderView::sectionResized, this, [this](int l, int, int size) {
        if (m_frozen && !m_applying) { if (!m_frozen->isColumnHidden(l)) m_frozen->setColumnWidth(l, size); syncFrozen(); }
        m_footer->update();
        if (!m_applying) saveLayout();
    });
    connect(m_header, &QHeaderView::sectionMoved, this, [this](int, int, int) {
        if (m_applying) return;
        syncFrozen();
        m_footer->update();
        saveLayout();
        emit layoutChanged();
    });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this](int) { m_footer->update(); });
}

DataGridView::~DataGridView() {}

void DataGridView::setSource(Database *db, DataBinder *binder) { m_db = db; m_binder = binder; }
QString DataGridView::tableName() const { return property("sgabGridTable").toString(); }

QString DataGridView::source() const
{
    const QString t = tableName();
    if (!t.isEmpty()) return Database::quoteIdent(t);
    QString q = property("sgabGridQuery").toString().trimmed();
    while (q.endsWith(';')) q.chop(1);
    return '(' + q + ')';
}

QString DataGridView::shownSql() const
{
    QSqlQueryModel *m = qobject_cast<QSqlQueryModel *>(model());
    return m ? m->query().lastQuery() : QString();
}

void DataGridView::configure(const QVariantMap &p, bool design)
{
    m_design = design;
    m_editable = p.value(QStringLiteral("editable"), true).toBool();
    m_allowAdd = p.value(QStringLiteral("allowAdd"), true).toBool();
    m_allowDelete = p.value(QStringLiteral("allowDelete"), true).toBool();
    m_customize = p.value(QStringLiteral("allowCustomize"), true).toBool();
    m_sortable = p.value(QStringLiteral("sortable"), true).toBool();
    m_filterButtons = p.value(QStringLiteral("filterButtons"), true).toBool();
    m_status = p.value(QStringLiteral("showStatusBar"), false).toBool();
    m_remember = p.value(QStringLiteral("rememberLayout"), false).toBool() && !design;
    if (!m_layoutLoaded) m_totals = p.value(QStringLiteral("showTotals"), false).toBool();
    m_cellsMode = p.value(QStringLiteral("selectionMode"), QStringLiteral("cells")).toString() != QLatin1String("rows");
    m_wrap = p.value(QStringLiteral("wrapText"), false).toBool();
    m_rowHeight = qBound(14, p.value(QStringLiteral("rowHeight"), 24).toInt(), 200);
    setSelectionBehavior(m_cellsMode ? SelectItems : SelectRows);
    setAlternatingRowColors(p.value(QStringLiteral("alternatingRows"), true).toBool());
    setShowGrid(p.value(QStringLiteral("showGridLines"), true).toBool());
    verticalHeader()->setVisible(p.value(QStringLiteral("showRowNumbers"), true).toBool());
    setWordWrap(m_wrap);
    setEditTriggers(m_editable && !design ? DoubleClicked | EditKeyPressed | AnyKeyPressed : NoEditTriggers);
    m_header->setSectionsMovable(!design && m_customize);

    const QString cols = p.value(QStringLiteral("columnSettings")).toString(), rules = p.value(QStringLiteral("conditionalFormats")).toString(),
                  sort = p.value(QStringLiteral("sort")).toString();
    if (cols != m_columnsText) { m_columnsText = cols; m_columns = GridColumn::parse(cols); m_choiceCache.clear(); m_totalCache.clear(); }
    if (rules != m_rulesDesigned) { m_rulesDesigned = rules; m_rulesText = rules; m_rulesDirty = true; }
    if (sort != m_sortDesigned) {
        m_sortDesigned = sort;
        m_sort.clear();
        foreach (const QString &s, sort.split(',', SGAB_SKIP_EMPTY)) {
            const QString t = s.trimmed();
            const bool desc = t.endsWith(QLatin1String(" desc"), Qt::CaseInsensitive);
            const bool asc = t.endsWith(QLatin1String(" asc"), Qt::CaseInsensitive);
            m_sort << qMakePair(desc ? t.left(t.size() - 5).trimmed() : asc ? t.left(t.size() - 4).trimmed() : t, desc);
        }
        if (model()) applyFilterAndSort();
    }
    if (p.value(QStringLiteral("showToolbar"), false).toBool()) { if (!m_toolbar) m_toolbar = new GridToolBar(this); m_toolbar->show(); }
    else if (m_toolbar) { m_toolbar->deleteLater(); m_toolbar = 0; }
    m_frozenCount = qBound(0, p.value(QStringLiteral("frozenColumns"), 0).toInt(), 20);
    applyColumns();
    layoutParts();
}

void DataGridView::setModel(QAbstractItemModel *m)
{
    if (!m && m_frozen) { m_frozen->hide(); m_frozen->setModel(0); }
    QItemSelectionModel *old = selectionModel();
    QTableView::setModel(m);
    if (old && old != selectionModel() && old->parent() == this) old->deleteLater();
    if (!m) { m_names.clear(); m_types.clear(); m_keyColumn = -1; }
}

void DataGridView::modelAttached()
{
    m_names.clear();
    sourceChanged();
    if (m_remember && !m_layoutLoaded) loadLayout();
}

void DataGridView::sourceChanged()
{
    QSqlQueryModel *m = qobject_cast<QSqlQueryModel *>(model());
    m_rulesDirty = true;
    m_totalCache.clear();
    m_choiceCache.clear();
    if (!m) return;
    const QSqlRecord rec = m->record();
    QStringList names;
    for (int i = 0; i < rec.count(); ++i) names << rec.fieldName(i);
    if (names != m_names) {
        m_names = names;
        m_types.clear();
        m_keyColumn = -1;
        QHash<QString, QString> declared;
        const QString t = tableName();
        int keys = 0;
        QString key;
        if (m_db && !t.isEmpty()) foreach (const ColumnDef &c, m_db->columns(t)) {
            declared.insert(c.name.toLower(), c.type.toUpper());
            if (c.primaryKey) { ++keys; if (c.type.compare(QLatin1String("INTEGER"), Qt::CaseInsensitive) == 0) key = c.name; }
        }
        foreach (const QString &n, names) {
            QString ty = declared.value(n.toLower());
            if (t.isEmpty()) {   // query: look at the first value
                const QVariant v = m->rowCount() ? m->data(m->index(0, m_types.size()), Qt::EditRole) : QVariant();
                QDateTime dt;
                ty = NumberFormat::isNumber(v) ? QStringLiteral("REAL") : NumberFormat::toDateTime(v, &dt) ? QStringLiteral("DATE") : QStringLiteral("TEXT");
            }
            m_types << ty;
        }
        if (keys == 1 && !key.isEmpty()) m_keyColumn = names.indexOf(key);
        applyColumns();
        autoFitColumns();
    } else if (m_wrap && !m_design && m->rowCount() <= 2000) resizeRowsToContents();
    m_header->viewport()->update();
    m_footer->update();
    viewport()->update();
    if (m_frozen) m_frozen->repaintCells();
    if (m_toolbar) m_toolbar->sync(m_customize);
}

GridColumn &DataGridView::settings(const QString &name)
{
    for (int i = 0; i < m_columns.size(); ++i) if (m_columns.at(i).name.compare(name, Qt::CaseInsensitive) == 0) return m_columns[i];
    GridColumn c;
    c.name = name;
    // new settings are added in the order of the table, after the columns that were placed already
    m_columns << c;
    return m_columns.last();
}

GridColumn DataGridView::column(int l) const
{
    const QString n = m_names.value(l);
    foreach (const GridColumn &c, m_columns) if (c.name.compare(n, Qt::CaseInsensitive) == 0) { GridColumn r = c; r.name = n; return r; }
    GridColumn c;
    c.name = n;
    return c;
}

int DataGridView::columnIndex(const QString &name) const
{
    for (int i = 0; i < m_names.size(); ++i) if (m_names.at(i).compare(name, Qt::CaseInsensitive) == 0) return i;
    foreach (const GridColumn &c, m_columns) if (!c.title.isEmpty() && c.title.compare(name, Qt::CaseInsensitive) == 0)
        for (int i = 0; i < m_names.size(); ++i) if (m_names.at(i).compare(c.name, Qt::CaseInsensitive) == 0) return i;
    return -1;
}

QString DataGridView::columnTitle(int l) const { const GridColumn c = column(l); return c.title.isEmpty() ? c.name : c.title; }

bool DataGridView::isNumericColumn(int l) const
{
    const QString t = m_types.value(l);
    return t.contains(QLatin1String("INT")) || t.contains(QLatin1String("REAL")) || t.contains(QLatin1String("NUM")) || t.contains(QLatin1String("FLOA")) || t.contains(QLatin1String("DOUB")) || t.contains(QLatin1String("DEC"));
}

bool DataGridView::isDateColumn(int l) const { return column(l).type == QLatin1String("date") || m_types.value(l).startsWith(QLatin1String("DATE")); }

QString DataGridView::columnType(int l) const
{
    const QString t = column(l).type;
    if (!t.isEmpty()) return t == QLatin1String("bool") || t == QLatin1String("boolean") ? QStringLiteral("checkbox") : t == QLatin1String("rating") ? QStringLiteral("stars") : t;
    return isDateColumn(l) ? QStringLiteral("date") : m_types.value(l).startsWith(QLatin1String("BOOL")) ? QStringLiteral("checkbox")
           : isNumericColumn(l) ? QStringLiteral("number") : QStringLiteral("text");
}

QStringList DataGridView::choices(int l) const
{
    if (m_choiceCache.contains(l)) return m_choiceCache.value(l);
    const GridColumn c = column(l);
    QStringList out;
    foreach (const QString &s, c.list.split(',', SGAB_SKIP_EMPTY)) if (!s.trimmed().isEmpty()) out << s.trimmed();
    if (out.isEmpty() && c.listFrom.contains('.') && m_db) {
        const QString t = c.listFrom.section('.', 0, 0).trimmed(), f = c.listFrom.section('.', 1).trimmed();
        const QueryResult r = m_db->query(QStringLiteral("SELECT DISTINCT %1 FROM %2 WHERE %1 IS NOT NULL AND %1 <> '' ORDER BY 1 LIMIT 5000")
                                              .arg(Database::quoteIdent(f), Database::quoteIdent(t)));
        foreach (const QVariantList &row, r.rows) out << NumberFormat::plain(row.value(0));
    }
    m_choiceCache.insert(l, out);
    return out;
}

void DataGridView::setColumn(const GridColumn &cIn)
{
    GridColumn c = cIn;
    const int l = columnIndex(c.name);
    if (l >= 0) c.name = m_names.at(l);
    const QString oldFormula = settings(c.name).formula;
    settings(c.name) = c;
    m_choiceCache.clear();
    m_totalCache.clear();
    if (c.formula != oldFormula && !c.formula.isEmpty() && recalculate()) reread(QList<int>());
    applyColumns();
    saveLayout();
    emit layoutChanged();
}

void DataGridView::setColumns(const QList<GridColumn> &cols)
{
    m_columns = cols;
    m_choiceCache.clear();
    m_totalCache.clear();
    if (recalculate()) reread(QList<int>());
    applyColumns();
    saveLayout();
    emit layoutChanged();
}

QList<GridColumn> DataGridView::columns() const
{
    QList<GridColumn> out;
    for (int v = 0; v < m_header->count(); ++v) out << column(m_header->logicalIndex(v));
    return out;
}

void DataGridView::applyColumns()
{
    if (!model() || m_names.isEmpty()) return;
    m_applying = true;
    const bool showId = property("sgabShowId").toBool();
    int at = 0;
    // the id column stays first; then the columns in the order of the settings
    foreach (const GridColumn &c, m_columns) {
        const int l = columnIndex(c.name);
        if (l < 0) continue;
        if (m_columns.size() > 1 || !c.name.isEmpty()) {
            if (m_names.at(l) == QLatin1String("_id")) continue;
        }
        const int first = m_names.contains(QStringLiteral("_id")) ? 1 : 0;
        const int from = m_header->visualIndex(l), to = first + at++;
        // only a list that names several columns defines an order
        if (m_columns.size() >= m_names.size() - first && from != to && from >= 0) m_header->moveSection(from, to);
    }
    for (int l = 0; l < m_names.size(); ++l) {
        const GridColumn c = column(l);
        setColumnHidden(l, m_names.at(l) == QLatin1String("_id") ? !showId : c.hidden);
        if (c.width > 0) setColumnWidth(l, qRound(c.width * m_zoom / 100.0));
    }
    m_applying = false;
    verticalHeader()->setDefaultSectionSize(qMax(12, qRound(m_rowHeight * m_zoom / 100.0)));
    if (m_wrap && !m_design && model()->rowCount() <= 2000) resizeRowsToContents();
    setFrozenColumns(m_frozenCount);
    m_header->viewport()->update();
    viewport()->update();
    m_footer->update();
}

void DataGridView::autoFitColumns()
{
    if (!model()) return;
    m_applying = true;
    resizeColumnsToContents();
    for (int l = 0; l < m_names.size(); ++l) {
        const GridColumn c = column(l);
        if (c.width > 0) setColumnWidth(l, qRound(c.width * m_zoom / 100.0));
        else setColumnWidth(l, qMin(columnWidth(l) + 10, 260));
        if (c.width > 0) continue;
        if (columnType(l) == QLatin1String("progress")) setColumnWidth(l, qMax(columnWidth(l), 130));
        else if (columnType(l) == QLatin1String("stars")) setColumnWidth(l, qMax(columnWidth(l), 96));
    }
    m_applying = false;
    syncFrozen();
    m_footer->update();
}

QList<int> DataGridView::shownColumns() const
{
    QList<int> out;
    for (int v = 0; v < m_header->count(); ++v) if (!isColumnHidden(m_header->logicalIndex(v))) out << m_header->logicalIndex(v);
    return out;
}

// ---- parts around the table

void DataGridView::layoutParts()
{
    const int fw = frameWidth(), top = m_toolbar ? kToolBarHeight : 0, bottom = footerHeight();
    if (m_toolbar) { m_toolbar->setGeometry(fw + 4, fw, width() - 2 * fw - 8, top); m_toolbar->sync(m_customize); m_toolbar->raise(); }
    m_footer->setVisible(bottom > 0);
    updateGeometries();
}

int DataGridView::footerHeight() const { return (m_totals ? qRound(m_rowHeight * m_zoom / 100.0) + 2 : 0) + (m_status ? kStatusHeight : 0); }

void DataGridView::resizeEvent(QResizeEvent *e) { QTableView::resizeEvent(e); layoutParts(); }
void DataGridView::changeEvent(QEvent *e) { QTableView::changeEvent(e); if (e->type() == QEvent::StyleChange && m_footer) layoutParts(); }
// QTableView gives everything below the header to the cells. The toolbar above the header and the totals
// below the cells need room, so the margins, the headers and the scroll range are corrected afterwards.
void DataGridView::updateGeometries()
{
    if (m_inGeometry) return;
    m_inGeometry = true;
    const int scrolled = verticalScrollBar()->value();
    QTableView::updateGeometries();
    const int top = m_toolbar ? kToolBarHeight : 0, bottom = m_footer ? footerHeight() : 0;
    if (top || bottom) {
        QHeaderView *vh = verticalHeader();
        const int left = vh->isHidden() ? 0 : vh->width(), head = m_header->isHidden() ? 0 : m_header->height();
        setViewportMargins(left, head + top, 0, bottom);
        int page = 0, y = 0;
        const int rows = model() ? model()->rowCount() : 0;
        for (int r = rows - 1; r >= 0; --r) { y += rowHeight(r); if (y > viewport()->height()) break; ++page; }
        verticalScrollBar()->setRange(0, rows - qMax(page, rows ? 1 : 0));
        verticalScrollBar()->setPageStep(qMax(1, page));
        verticalScrollBar()->setValue(scrolled);
        const QRect vp = viewport()->geometry();
        vh->setGeometry(vp.left() - left, vp.top(), left, vp.height());
        m_header->setGeometry(vp.left(), vp.top() - head, vp.width(), head);
        m_footer->setGeometry(vp.left() - left, vp.bottom() + 1, vp.width() + left, bottom);      // above the scroll bar, if there is one
        m_footer->raise();
        foreach (QAbstractButton *b, findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly)) b->setGeometry(vp.left() - left, vp.top() - head, left, head);   // the corner
    }
    syncFrozen();
    m_inGeometry = false;
}

void DataGridView::setFrozenColumns(int n)
{
    m_frozenCount = qMax(0, n);
    if (!m_frozenCount || !model()) { if (m_frozen) { m_frozen->hide(); } return; }
    if (!m_frozen) {
        m_frozen = new GridFrozenView(this);
        m_frozen->setObjectName(QStringLiteral("sgabFrozenColumns"));
        m_frozen->setStyleSheet(QStringLiteral("#sgabFrozenColumns { border: 0; border-radius: 0; padding: 0; }"));
    }
    if (m_frozen->model() != model()) m_frozen->setModel(model());
    if (m_frozen->selectionModel() != selectionModel()) {
        QItemSelectionModel *own = m_frozen->selectionModel();
        m_frozen->setSelectionModel(selectionModel());
        if (own && own != selectionModel() && own->parent() == m_frozen) own->deleteLater();
    }
    m_frozen->setItemDelegate(itemDelegate());
    m_frozen->setSelectionBehavior(selectionBehavior());
    m_frozen->setSelectionMode(selectionMode());
    m_frozen->setEditTriggers(editTriggers());
    m_frozen->setAlternatingRowColors(alternatingRowColors());
    m_frozen->setShowGrid(showGrid());
    m_frozen->setWordWrap(wordWrap());
    m_frozen->verticalHeader()->setDefaultSectionSize(verticalHeader()->defaultSectionSize());
    syncFrozen();
}

void DataGridView::syncFrozen()
{
    if (!m_frozen || !m_frozenCount || !model() || m_applying) return;
    const QList<int> shown = shownColumns();
    m_applying = true;
    QHeaderView *fh = m_frozen->horizontalHeader();
    int w = 0;
    for (int v = 0; v < m_header->count(); ++v) {
        const int l = m_header->logicalIndex(v);
        if (fh->visualIndex(l) != v && fh->visualIndex(l) >= 0) fh->moveSection(fh->visualIndex(l), v);
        const bool fz = shown.indexOf(l) >= 0 && shown.indexOf(l) < m_frozenCount;
        if (m_frozen->isColumnHidden(l) == fz) m_frozen->setColumnHidden(l, !fz);
        if (fz) { if (m_frozen->columnWidth(l) != columnWidth(l)) m_frozen->setColumnWidth(l, columnWidth(l)); w += columnWidth(l); }
    }
    m_applying = false;
    const QRect vp = viewport()->geometry();
    const int hh = m_header->isHidden() ? 0 : m_header->height();
    fh->setFixedHeight(qMax(1, hh));
    m_frozen->setGeometry(vp.left(), vp.top() - hh, qMin(w, vp.width()), vp.height() + hh);
    if (m_wrap && model()->rowCount() <= 2000) for (int r = 0; r < model()->rowCount(); ++r) m_frozen->setRowHeight(r, rowHeight(r));
    m_frozen->verticalScrollBar()->setValue(verticalScrollBar()->value());
    m_frozen->show();
    m_frozen->raise();
}

void DataGridView::scrollTo(const QModelIndex &i, ScrollHint hint)
{
    if (!m_frozen || !m_frozenCount || !i.isValid()) { QTableView::scrollTo(i, hint); return; }
    const int at = shownColumns().indexOf(i.column());
    const int h = horizontalScrollBar()->value();
    QTableView::scrollTo(i, hint);
    if (at >= 0 && at < m_frozenCount) { horizontalScrollBar()->setValue(h); return; }
    const int hidden = m_frozen->width() - visualRect(i).left();   // do not leave the cell under the frozen part
    if (hidden > 0) horizontalScrollBar()->setValue(horizontalScrollBar()->value() - hidden);
}

void DataGridView::setTotalsVisible(bool on)
{
    m_totals = on;
    // a totals row without any total would look broken: start with sums of the number columns
    bool any = false;
    foreach (const GridColumn &c, m_columns) if (!c.total.isEmpty()) any = true;
    if (on && !any) foreach (int l, shownColumns()) if (isNumericColumn(l) && m_names.at(l) != QLatin1String("_id")) settings(m_names.at(l)).total = QStringLiteral("sum");
    m_totalCache.clear();
    layoutParts();
    updateGeometries();
    saveLayout();
}

void DataGridView::setZoom(int percent)
{
    percent = qBound(50, percent, 250);
    if (percent == m_zoom) return;
    const double k = double(percent) / m_zoom;
    m_zoom = percent;
    m_applying = true;
    for (int l = 0; l < m_header->count(); ++l) if (!isColumnHidden(l)) setColumnWidth(l, qRound(columnWidth(l) * k));
    m_applying = false;
    applyColumns();
    layoutParts();
}

// ---- sort and filter

QString DataGridView::orderSql() const
{
    QStringList p;
    typedef QPair<QString, bool> Sort;
    foreach (const Sort &s, m_sort) {
        const int l = columnIndex(s.first);
        const QString n = l >= 0 ? m_names.at(l) : s.first;
        if (l < 0 && !m_names.isEmpty()) continue;
        if (l < 0 && m_db && !tableName().isEmpty() && !m_db->columnNames(tableName(), true).contains(n, Qt::CaseInsensitive)) continue;
        // like Excel: empty cells last, text without regard to case
        const QString q = Database::quoteIdent(n);
        p << QStringLiteral("(%1 IS NULL OR %1 = '')").arg(q) << q + QStringLiteral(" COLLATE NOCASE") + (s.second ? QStringLiteral(" DESC") : QString());
    }
    return p.join(QStringLiteral(", "));
}

int DataGridView::sortPosition(int l, bool *descending) const
{
    for (int i = 0; i < m_sort.size(); ++i)
        if (columnIndex(m_sort.at(i).first) == l) { if (descending) *descending = m_sort.at(i).second; return i; }
    return -1;
}

QString DataGridView::sortSpec() const
{
    QStringList l;
    for (int i = 0; i < m_sort.size(); ++i) l << m_sort.at(i).first + (m_sort.at(i).second ? QStringLiteral(" desc") : QString());
    return l.join(QStringLiteral(", "));
}

void DataGridView::sortBy(const QString &spec)
{
    m_sort.clear();
    foreach (const QString &s, spec.split(',', SGAB_SKIP_EMPTY)) {
        QString t = s.trimmed();
        bool desc = false;
        if (t.endsWith(QLatin1String(" desc"), Qt::CaseInsensitive)) { desc = true; t.chop(5); }
        else if (t.endsWith(QLatin1String(" asc"), Qt::CaseInsensitive)) t.chop(4);
        const int l = columnIndex(t.trimmed());
        if (l >= 0) m_sort << qMakePair(m_names.at(l), desc);
        else emit problem(gtr("Sort: no column '%1'").arg(t.trimmed()));
    }
    applyFilterAndSort();
    saveLayout();
}

void DataGridView::toggleSort(int l, bool add)
{
    bool desc = false;
    const int pos = sortPosition(l, &desc);
    const QString n = m_names.value(l);
    if (n.isEmpty()) return;
    if (!add) {
        const bool only = pos >= 0 && m_sort.size() == 1;
        m_sort.clear();
        if (!only) m_sort << qMakePair(n, false);
        else if (!desc) m_sort << qMakePair(n, true);     // third click: original order again
    } else if (pos < 0) m_sort << qMakePair(n, false);
    else if (!desc) m_sort[pos].second = true;
    else m_sort.removeAt(pos);
    applyFilterAndSort();
    saveLayout();
}

QString DataGridView::filterSql(const QString &except) const
{
    QStringList parts;
    foreach (const QString &n, m_names) {
        if (n.compare(except, Qt::CaseInsensitive) == 0 || !m_filters.contains(n.toLower())) continue;
        const QString s = m_filters.value(n.toLower()).toSql(n, source(), isDateColumn(m_names.indexOf(n)));
        if (!s.isEmpty()) parts << '(' + s + ')';
    }
    return parts.join(QStringLiteral(" AND "));
}

void DataGridView::setColumnFilter(const QString &name, const GridFilter &f)
{
    const int l = columnIndex(name);
    if (l < 0) { emit problem(gtr("Filter: no column '%1'").arg(name)); return; }
    if (f.active()) m_filters.insert(m_names.at(l).toLower(), f);
    else m_filters.remove(m_names.at(l).toLower());
    applyFilterAndSort();
    emit filterChanged();
}

void DataGridView::clearFilters()
{
    if (m_filters.isEmpty()) return;
    m_filters.clear();
    applyFilterAndSort();
    emit filterChanged();
}

void DataGridView::applyFilterAndSort()
{
    if (m_binder) m_binder->setGridFilter(this, property("sgabGridFilter").toString());
}

QList<QPair<QString, int> > DataGridView::distinctValues(const QString &name, int *blanks, int limit) const
{
    QList<QPair<QString, int> > out;
    if (blanks) *blanks = 0;
    if (!m_db) return out;
    QStringList where;
    const QString own = property("sgabGridFilter").toString().trimmed(), search = property("sgabSearchFilter").toString(), others = filterSql(name);
    if (!own.isEmpty()) where << '(' + own + ')';
    if (!search.isEmpty()) where << search;
    if (!others.isEmpty()) where << others;
    const QString c = Database::quoteIdent(name), w = where.isEmpty() ? QString() : QStringLiteral(" WHERE ") + where.join(QStringLiteral(" AND "));
    const QueryResult r = m_db->query(QStringLiteral("SELECT CAST(%1 AS TEXT), COUNT(*) FROM ").arg(c) + source() + w
                                      + QStringLiteral(" GROUP BY %1 ORDER BY %1 LIMIT ").replace(QLatin1String("%1"), c) + QString::number(limit + 1));
    foreach (const QVariantList &row, r.rows) {
        const QString t = row.value(0).toString();
        if (t.isEmpty()) { if (blanks) *blanks += row.value(1).toInt(); }
        else if (!out.isEmpty() && out.last().first == t) out.last().second += row.value(1).toInt();
        else out << qMakePair(t, row.value(1).toInt());
    }
    return out;
}

// ---- values and looks

QVariant DataGridView::cellValue(int row, int col) const
{
    return model() ? model()->data(model()->index(row, col), Qt::EditRole) : QVariant();
}

QString DataGridView::displayText(int row, int col, QColor *color) const
{
    const QVariant v = cellValue(row, col);
    if (v.isNull()) return QString();
    const GridColumn c = column(col);
    if (c.format.isEmpty()) return NumberFormat::plain(v);
    return NumberFormat::format(v, c.format, color);
}

QVariant DataGridView::total(int l, const QString &fn) const
{
    QString f = (fn.isEmpty() ? column(l).total : fn).toLower();
    if (f == QLatin1String("average")) f = QStringLiteral("avg");
    if (f.isEmpty() || l < 0 || l >= m_names.size() || !m_db) return QVariant();
    const QString key = m_names.at(l) + '|' + f;
    if (m_totalCache.contains(key)) return m_totalCache.value(key);
    const QString c = Database::quoteIdent(m_names.at(l));
    const QString e = f == QLatin1String("distinct") ? QStringLiteral("COUNT(DISTINCT %1)").arg(c)
                    : f == QLatin1String("count") ? QStringLiteral("COUNT(NULLIF(%1, ''))").arg(c)
                    : f == QLatin1String("min") || f == QLatin1String("max") ? QStringLiteral("%1(NULLIF(%2, ''))").arg(f.toUpper(), c)
                    : f == QLatin1String("avg") ? QStringLiteral("AVG(NULLIF(%1, ''))").arg(c)
                    : f == QLatin1String("sum") ? QStringLiteral("SUM(%1)").arg(c) : QString();
    if (e.isEmpty()) return QVariant();
    const QVariant v = m_db->scalar(QStringLiteral("SELECT ") + e + QStringLiteral(" FROM (") + shownSql() + ')');
    m_totalCache.insert(key, v);
    return v;
}

QString DataGridView::totalText(int l) const
{
    const GridColumn c = column(l);
    const QVariant v = total(l);
    if (!v.isValid() || v.isNull()) return QString();
    if (c.total == QLatin1String("count") || c.total == QLatin1String("distinct")) return NumberFormat::format(v, QStringLiteral("#,##0"));
    if (!c.format.isEmpty()) return NumberFormat::format(v, c.format);
    if (columnType(l) == QLatin1String("progress") && c.total != QLatin1String("sum")) return NumberFormat::format(v, QStringLiteral("0")) + '%';
    return NumberFormat::isNumber(v) ? NumberFormat::format(v, v.toDouble() == std::floor(v.toDouble()) ? QStringLiteral("#,##0") : QStringLiteral("#,##0.00")) : NumberFormat::plain(v);
}

void DataGridView::setConditionalFormats(const QString &text)
{
    m_rulesText = text;
    m_rulesDirty = true;
    viewport()->update();
    if (m_frozen) m_frozen->repaintCells();
    saveLayout();
}

QStringList DataGridView::ruleErrors() const
{
    refreshRules();
    QStringList out;
    foreach (const GridRule &r, m_rules) if (!r.error.isEmpty()) out << r.text + QStringLiteral(": ") + r.error;
    return out;
}

void DataGridView::refreshRules() const
{
    if (!m_rulesDirty) return;
    m_rulesDirty = false;
    m_rules = GridRule::parseAll(m_rulesText, m_names);
    m_hits.clear();
    if (m_rules.isEmpty() || !m_db || !model()) return;
    const int rows = model()->rowCount();
    QStringList exprs;
    QList<int> ruleOf;
    const QStringList names = m_names;
    for (int i = 0; i < m_rules.size(); ++i) {
        GridRule &r = m_rules[i];
        m_hits << RuleHits();
        if (!r.error.isEmpty()) continue;
        QString sql;
        if (!r.formula.isEmpty()) {
            sql = SheetBuilder::formulaToSql(r.formula, 0, &r.error, [names](const QString &n) {
                foreach (const QString &c, names) if (c.compare(n, Qt::CaseInsensitive) == 0) return Database::quoteIdent(c);
                return QString();
            });
            if (!r.error.isEmpty()) continue;
        } else if (!r.condition.op.isEmpty()) sql = r.condition.toSql(r.column, source(), isDateColumn(m_names.indexOf(r.column)));
        if (r.kind != GridRule::Style) {
            const QueryResult q = m_db->query(QStringLiteral("SELECT MIN(%1), MAX(%1) FROM %2 WHERE typeof(%1) IN ('integer', 'real')").arg(Database::quoteIdent(r.column), source()));
            m_hits[i].low = q.rows.value(0).value(0).toDouble();
            m_hits[i].high = q.rows.value(0).value(1).toDouble();
        }
        if (sql.isEmpty()) { m_hits[i].rows = QBitArray(rows, true); continue; }
        m_hits[i].rows = QBitArray(rows);
        exprs << '(' + sql + ')';
        ruleOf << i;
    }
    if (exprs.isEmpty()) return;
    // With a key the hits are matched by id: an edited row stays visible until the next sort or filter.
    const bool byKey = m_keyColumn >= 0;
    const QString key = byKey ? Database::quoteIdent(m_names.at(m_keyColumn)) + QStringLiteral(", ") : QString();
    const QueryResult q = m_db->query(QStringLiteral("SELECT ") + key + exprs.join(QStringLiteral(", ")) + QStringLiteral(" FROM ") + (byKey ? source() : '(' + shownSql() + ')'));
    if (!q.ok()) { foreach (int i, ruleOf) m_rules[i].error = q.error; return; }
    QHash<qlonglong, int> rowOf;
    if (byKey) for (int r = 0; r < rows; ++r) rowOf.insert(cellValue(r, m_keyColumn).toLongLong(), r);
    for (int k = 0; k < q.rows.size(); ++k) {
        const QVariantList &v = q.rows.at(k);
        const int row = byKey ? rowOf.value(v.at(0).toLongLong(), -1) : k;
        if (row < 0 || row >= rows) continue;
        for (int j = 0; j < ruleOf.size(); ++j) if (v.at(j + (byKey ? 1 : 0)).toInt() != 0) m_hits[ruleOf.at(j)].rows.setBit(row);
    }
}

DataGridView::Look DataGridView::look(int row, int col) const
{
    Look out;
    refreshRules();
    for (int i = 0; i < m_rules.size(); ++i) {
        const GridRule &r = m_rules.at(i);
        if (!r.error.isEmpty() || row >= m_hits.at(i).rows.size() || !m_hits.at(i).rows.testBit(row)) continue;
        const bool here = !r.column.isEmpty() && r.column.compare(m_names.value(col), Qt::CaseInsensitive) == 0;
        if (r.kind == GridRule::Style) {
            if (!here && !r.wholeRow && !r.column.isEmpty()) continue;   // a formula rule without "row" also colours the row
            if (out.style.background.isEmpty()) out.style.background = r.style.background;
            if (out.style.color.isEmpty()) out.style.color = r.style.color;
            out.style.bold |= r.style.bold;
            out.style.italic |= r.style.italic;
            out.style.underline |= r.style.underline;
            continue;
        }
        const QVariant v = cellValue(row, col);
        if (!here || !NumberFormat::isNumber(v)) continue;
        const double lo = m_hits.at(i).low, hi = m_hits.at(i).high, d = v.toDouble();
        if (r.kind == GridRule::Bar) {
            const double from = qMin(0.0, lo);
            out.bar = hi > from ? (d - from) / (hi - from) : 0;
            out.barColor = r.colors.first();
        } else {
            const double t = hi > lo ? qBound(0.0, (d - lo) / (hi - lo), 1.0) : 0.5;
            if (r.kind == GridRule::Icons) out.icon = t < 1 / 3.0 ? 0 : t < 2 / 3.0 ? 1 : 2;
            else if (out.style.background.isEmpty()) {
                const QColor c = r.colors.size() == 2 ? mix(r.colors.at(0), r.colors.at(1), t)
                               : t < 0.5 ? mix(r.colors.at(0), r.colors.at(1), t * 2) : mix(r.colors.at(1), r.colors.at(2), t * 2 - 1);
                out.style.background = c.name();
                out.style.color = QStringLiteral("#1A1D24");
            }
        }
    }
    return out;
}

DataGridView::Stats DataGridView::selectionStats() const
{
    Stats s;
    if (!selectionModel()) return s;
    foreach (const QItemSelectionRange &r, selectionModel()->selection())
        for (int c = r.left(); c <= r.right(); ++c) {
            if (isColumnHidden(c)) continue;
            for (int row = r.top(); row <= r.bottom(); ++row) {
                if (++s.cells > 200000) return s;
                const QVariant v = cellValue(row, c);
                if (v.isNull() || v.toString().isEmpty()) continue;
                ++s.count;
                if (!NumberFormat::isNumber(v)) continue;
                const double d = v.toDouble();
                if (!s.numbers || d < s.minimum) s.minimum = d;
                if (!s.numbers || d > s.maximum) s.maximum = d;
                s.sum += d;
                ++s.numbers;
            }
        }
    return s;
}

QString DataGridView::rowCountText() const
{
    if (!model() || !m_db || m_design) return model() ? gtr("%1 rows").arg(NumberFormat::format(model()->rowCount(), QStringLiteral("#,##0"))) : QString();
    const int n = model()->rowCount();
    const QString shown = NumberFormat::format(n, QStringLiteral("#,##0"));
    if (!m_totalCache.contains(QStringLiteral("#all"))) m_totalCache.insert(QStringLiteral("#all"), m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM ") + source()));
    const int all = m_totalCache.value(QStringLiteral("#all")).toInt();
    return all > n ? gtr("%1 of %2 rows").arg(shown, NumberFormat::format(all, QStringLiteral("#,##0"))) : gtr("%1 rows").arg(shown);
}

QString DataGridView::statusText() const
{
    const Stats s = selectionStats();
    QStringList p;
    if (s.cells > 1) {
        // sums of one column use its format
        QString f = QStringLiteral("#,##0.##");
        const QRect r = selectedRange();
        if (r.width() == 1) { const GridColumn c = column(shownColumns().value(r.left())); if (!c.format.isEmpty() && !NumberFormat::isDatePattern(NumberFormat::resolve(c.format))) f = c.format; }
        if (s.numbers > 0) p << gtr("Average: %1").arg(NumberFormat::format(s.sum / s.numbers, f));
        p << gtr("Count: %1").arg(NumberFormat::format(s.count, QStringLiteral("#,##0")));
        if (s.numbers > 0) p << gtr("Min: %1").arg(NumberFormat::format(s.minimum, f)) << gtr("Max: %1").arg(NumberFormat::format(s.maximum, f)) << gtr("Sum: %1").arg(NumberFormat::format(s.sum, f));
    }
    if (m_zoom != 100) p << QStringLiteral("%1%").arg(m_zoom);
    return p.join(QStringLiteral("    "));
}

// ---- editing

bool DataGridView::canEdit(int l) const
{
    if (!m_editable || m_design || tableName().isEmpty() || !model()) return false;
    if (l < 0) return true;
    const GridColumn c = column(l);
    return !c.readOnly && c.formula.isEmpty() && l != m_keyColumn;
}
bool DataGridView::canAdd() const { return m_allowAdd && canEdit(); }
bool DataGridView::canDelete() const { return m_allowDelete && canEdit(); }

qlonglong DataGridView::rowId(int row) const
{
    if (!m_db || !model() || row < 0 || row >= model()->rowCount()) return -1;
    if (m_keyColumn >= 0) return cellValue(row, m_keyColumn).toLongLong();
    // no key column: the first row with exactly these values
    QStringList w;
    QVariantList p;
    for (int c = 0; c < m_names.size(); ++c) { w << Database::quoteIdent(m_names.at(c)) + QStringLiteral(" IS ?"); p << cellValue(row, c); }
    const QVariant v = m_db->scalar(QStringLiteral("SELECT rowid FROM ") + source() + QStringLiteral(" WHERE ") + w.join(QStringLiteral(" AND ")) + QStringLiteral(" LIMIT 1"), p);
    return v.isValid() ? v.toLongLong() : -1;
}

int DataGridView::rowOfId(qlonglong id) const
{
    if (!model()) return -1;
    if (m_keyColumn < 0) return -1;
    for (int r = 0; r < model()->rowCount(); ++r) if (cellValue(r, m_keyColumn).toLongLong() == id) return r;
    return -1;
}

QVariant DataGridView::parseInput(int l, const QString &textIn, int row, QString *error) const
{
    const QString text = textIn.trimmed();
    if (text.isEmpty()) return QVariant();
    if (text.startsWith('=') && text.size() > 1 && m_db) {   // calculated once, like typing =12*3.5 in Excel
        const QStringList names = m_names;
        QString err;
        const QString sql = SheetBuilder::formulaToSql(text, 0, &err, [names](const QString &n) {
            foreach (const QString &c, names) if (c.compare(n, Qt::CaseInsensitive) == 0) return Database::quoteIdent(c);
            return QString();
        });
        if (!err.isEmpty()) { if (error) *error = err; return QVariant(); }
        const QueryResult r = m_db->query(QStringLiteral("SELECT ") + sql + QStringLiteral(" FROM ") + source() + QStringLiteral(" WHERE rowid = %1").arg(rowId(row)));
        if (!r.ok()) { if (error) *error = r.error; return QVariant(); }
        return r.rows.value(0).value(0);
    }
    const QString type = columnType(l);
    if (type == QLatin1String("checkbox")) {
        const QString t = text.toLower();
        return t == QLatin1String("1") || t == QLatin1String("true") || t == QLatin1String("yes") || t == QLatin1String("x") || t == QLatin1String("y") || t == QLatin1String("on") ? 1 : 0;
    }
    if (isNumericColumn(l)) {
        double d = 0;
        if (!NumberFormat::parseNumber(text, &d)) { if (error) *error = gtr("%1 needs a number").arg(columnTitle(l)); return QVariant(); }
        if (d == std::floor(d) && qAbs(d) < 9e15) return qlonglong(d);
        return d;
    }
    if (isDateColumn(l)) {
        QDateTime dt;
        if (!NumberFormat::parseDate(text, &dt)) { if (error) *error = gtr("%1 needs a date, for example 2024-12-31").arg(columnTitle(l)); return QVariant(); }
        return NumberFormat::plain(dt);
    }
    return textIn;
}

QString DataGridView::validate(int l, QVariant *value, qlonglong id) const
{
    const GridColumn c = column(l);
    const QString t = NumberFormat::plain(*value), title = columnTitle(l);
    const QString custom = c.message;
#define FAIL(msg) return custom.isEmpty() ? (msg) : custom
    if (t.trimmed().isEmpty()) { if (c.required) FAIL(gtr("%1 is required").arg(title)); return QString(); }
    const QStringList list = choices(l);
    if (!list.isEmpty()) {
        QString hit;
        foreach (const QString &s, list) if (s.compare(t.trimmed(), Qt::CaseInsensitive) == 0) hit = s;
        if (hit.isEmpty()) FAIL(gtr("%1 must be one of: %2").arg(title, list.mid(0, 12).join(QStringLiteral(", ")) + (list.size() > 12 ? QStringLiteral("...") : QString())));
        if (value->type() == QVariant::String) *value = hit;
    }
    double v = 0, lim = 0;
    QDateTime dv, dl;
    for (int k = 0; k < 2; ++k) {
        const QString &m = k ? c.maximum : c.minimum;
        if (m.isEmpty()) continue;
        int cmp = 0;
        if (isDateColumn(l) && NumberFormat::parseDate(t, &dv)) {
            if (m.compare(QLatin1String("today"), Qt::CaseInsensitive) == 0) dl = QDateTime(QDate::currentDate(), QTime(0, 0));
            else if (!NumberFormat::parseDate(m, &dl)) continue;
            cmp = dv < dl ? -1 : dv > dl ? 1 : 0;
        } else if (NumberFormat::parseNumber(m, &lim)) {
            if (NumberFormat::isNumber(*value)) v = value->toDouble();
            else if (!NumberFormat::parseNumber(t, &v)) FAIL(gtr("%1 needs a number").arg(title));
            cmp = v < lim ? -1 : v > lim ? 1 : 0;
        }
        if (k == 0 && cmp < 0) FAIL(gtr("%1 must be at least %2").arg(title, m));
        if (k == 1 && cmp > 0) FAIL(gtr("%1 must be at most %2").arg(title, m));
    }
    if (c.maxLength > 0 && t.size() > c.maxLength) FAIL(gtr("%1 can have at most %2 characters").arg(title).arg(c.maxLength));
    if (!c.pattern.isEmpty() && !QRegExp(c.pattern).exactMatch(t)) FAIL(gtr("%1 does not have the right form").arg(title));
    if (c.unique && m_db) {
        const QVariant n = m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM ") + source() + QStringLiteral(" WHERE ") + Database::quoteIdent(c.name)
                                        + QStringLiteral(" = ? COLLATE NOCASE AND rowid <> ?"), QVariantList() << *value << id);
        if (n.toInt() > 0) FAIL(gtr("%1 '%2' is already used").arg(title, t));
    }
#undef FAIL
    return QString();
}

int DataGridView::setCells(const QList<Edit> &edits, const QString &what, bool parse, QString *error)
{
    Command c;
    c.text = what;
    QString first;
    int bad = 0;
    QSet<QString> uniques;
    QHash<int, qlonglong> ids;
    foreach (const Edit &e, edits) {
        if (!canEdit(e.column) || e.row < 0 || e.row >= model()->rowCount()) { ++bad; if (first.isEmpty()) first = gtr("%1 cannot be edited").arg(columnTitle(e.column)); continue; }
        QString err;
        QVariant v = e.value;
        if (parse && v.type() == QVariant::String) v = parseInput(e.column, v.toString(), e.row, &err);
        else if (v.type() == QVariant::Bool) v = v.toBool() ? 1 : 0;
        if (v.type() == QVariant::String && v.toString().isEmpty()) v = QVariant();
        if (!ids.contains(e.row)) ids.insert(e.row, rowId(e.row));
        const qlonglong id = ids.value(e.row);
        if (err.isEmpty()) err = validate(e.column, &v, id);
        if (err.isEmpty() && column(e.column).unique && !v.isNull()) {
            const QString k = QString::number(e.column) + '|' + v.toString().toLower();
            if (uniques.contains(k)) err = gtr("%1 '%2' is already used").arg(columnTitle(e.column), v.toString());
            uniques.insert(k);
        }
        if (id < 0 && err.isEmpty()) err = gtr("This row can no longer be found");
        if (!err.isEmpty()) { ++bad; if (first.isEmpty()) first = err; continue; }
        const QVariant before = cellValue(e.row, e.column);
        if (before.isNull() == v.isNull() && before.toString() == v.toString()) continue;
        CellChange ch;
        ch.id = id;
        ch.column = m_names.at(e.column);
        ch.before = before;
        ch.after = v;
        c.cells << ch;
    }
    if (bad) {
        if (bad > 1) first += gtr(" (%1 cells were left as they are)").arg(bad);
        if (error) *error = first;
    }
    if (c.cells.isEmpty()) return 0;
    const int n = c.cells.size();
    QHash<qlonglong, int> rowOf;
    for (QHash<int, qlonglong>::const_iterator it = ids.constBegin(); it != ids.constEnd(); ++it) rowOf.insert(it.value(), it.key());
    const QList<CellChange> cells = c.cells;
    QString err;
    if (!push(c, &err)) { if (error) *error = err; return 0; }
    if (n <= 500) foreach (const CellChange &ch, cells) emit cellEdited(rowOf.value(ch.id), ch.column, ch.after, ch.before);
    return n;
}

bool DataGridView::commitEditor(const QModelIndex &i, const QVariant &v)
{
    QString err;
    const QVariant old = cellValue(i.row(), i.column());
    if (v.toString() == NumberFormat::plain(old)) return true;
    setCells(QList<Edit>() << Edit{i.row(), i.column(), v}, gtr("typing"), true, &err);
    if (!err.isEmpty()) beep(err);
    return err.isEmpty();
}

void DataGridView::beep(const QString &msg)
{
    m_moveDown = false;
    if (isVisible()) {
        const QRect r = visualRect(currentIndex());
        QToolTip::showText(viewport()->mapToGlobal(r.bottomLeft()), msg, viewport(), QRect(), 4000);
    }
    emit problem(msg);
}

bool DataGridView::run(Command *c, bool forward, QString *error)
{
    const QString t = source();
    const bool tx = m_db->transaction();
    QueryResult r;
    const QList<RowData> &gone = forward ? c->removed : c->inserted;
    QList<RowData> &back = forward ? c->inserted : c->removed;
    foreach (const RowData &d, gone) { r = m_db->query(QStringLiteral("DELETE FROM ") + t + QStringLiteral(" WHERE rowid = ?"), QVariantList() << d.id); if (!r.ok()) break; }
    for (int i = 0; i < back.size() && r.ok(); ++i) {
        RowData &d = back[i];
        QStringList cols, marks;
        QVariantList p;
        if (d.id >= 0) { cols << QStringLiteral("rowid"); marks << QStringLiteral("?"); p << d.id; }
        for (QVariantMap::const_iterator it = d.values.constBegin(); it != d.values.constEnd(); ++it) {
            if (m_keyColumn >= 0 && it.key() == m_names.at(m_keyColumn)) continue;
            cols << Database::quoteIdent(it.key());
            marks << QStringLiteral("?");
            p << it.value();
        }
        r = m_db->query(QStringLiteral("INSERT INTO ") + t + (cols.isEmpty() ? QStringLiteral(" DEFAULT VALUES")
                            : QStringLiteral(" (") + cols.join(QStringLiteral(", ")) + QStringLiteral(") VALUES (") + marks.join(QStringLiteral(", ")) + ')'), p);
        if (r.ok()) d.id = r.lastInsertId.toLongLong();
    }
    for (int i = 0; i < c->cells.size() && r.ok(); ++i) {
        const CellChange &ch = c->cells.at(forward ? i : c->cells.size() - 1 - i);
        r = m_db->query(QStringLiteral("UPDATE ") + t + QStringLiteral(" SET ") + Database::quoteIdent(ch.column) + QStringLiteral(" = ? WHERE rowid = ?"),
                        QVariantList() << (forward ? ch.after : ch.before) << ch.id);
    }
    if (!r.ok()) {
        if (tx) m_db->rollback();
        if (error) *error = r.error;
        return false;
    }
    if (tx) m_db->commit();
    recalculate();
    return true;
}

bool DataGridView::push(Command c, QString *error)
{
    if (!m_db) return false;
    // rows to read again: only the changed ones when nothing was added or removed
    QList<int> rows;
    if (c.inserted.isEmpty() && c.removed.isEmpty() && m_keyColumn >= 0 && c.cells.size() <= 60) {
        QSet<qlonglong> ids;
        foreach (const CellChange &ch, c.cells) ids.insert(ch.id);
        foreach (qlonglong id, ids) rows << rowOfId(id);
        if (rows.contains(-1)) rows.clear();
    }
    if (!run(&c, true, error)) return false;
    m_undo << c;
    while (m_undo.size() > kUndoSteps) m_undo.removeFirst();
    m_redo.clear();
    reread(rows);
    return true;
}

bool DataGridView::undo()
{
    if (m_undo.isEmpty() || !canEdit()) return false;
    Command c = m_undo.takeLast();
    QString err;
    if (!run(&c, false, &err)) { beep(err); return false; }
    m_redo << c;
    reread(QList<int>());
    return true;
}

bool DataGridView::redo()
{
    if (m_redo.isEmpty() || !canEdit()) return false;
    Command c = m_redo.takeLast();
    QString err;
    if (!run(&c, true, &err)) { beep(err); return false; }
    m_undo << c;
    reread(QList<int>());
    return true;
}

QString DataGridView::undoText() const { return m_undo.isEmpty() ? QString() : m_undo.last().text; }
QString DataGridView::redoText() const { return m_redo.isEmpty() ? QString() : m_redo.last().text; }

void DataGridView::reread(const QList<int> &rows)
{
    const QRect sel = selectedRange();
    const QModelIndex cur = currentIndex();
    const int v = verticalScrollBar()->value(), h = horizontalScrollBar()->value();
    if (m_binder) m_binder->gridWritten(this, rows);
    sourceChanged();
    if (rows.isEmpty() && model() && cur.isValid() && model()->rowCount() > 0) {
        // the rows were read again: put the cursor and the selection back
        const int row = qMin(cur.row(), model()->rowCount() - 1);
        selectionModel()->setCurrentIndex(model()->index(row, cur.column()), QItemSelectionModel::NoUpdate);
        if (sel.isValid()) setRangeSelected(sel.top(), sel.left(), sel.height(), sel.width());
        verticalScrollBar()->setValue(v);
        horizontalScrollBar()->setValue(h);
    }
}

bool DataGridView::recalculate()
{
    const QString t = tableName();
    if (!m_db || m_design || t.isEmpty()) return false;
    bool changed = false;
    QStringList names = m_db->columnNames(t, true);
    // twice at most: a calculated column may use another one that is listed later
    for (int pass = 0; pass < 2; ++pass) {
        bool again = false;
        foreach (const GridColumn &c, m_columns) {
            if (c.formula.isEmpty()) continue;
            if (!names.contains(c.name, Qt::CaseInsensitive)) {
                const QueryResult r = m_db->query(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 REAL").arg(Database::quoteIdent(t), Database::quoteIdent(c.name)));
                if (!r.ok()) { emit problem(r.error); continue; }
                names << c.name;
                changed = true;
            }
            QString err;
            const QString sql = SheetBuilder::formulaToSql(c.formula, 0, &err, [names](const QString &n) {
                foreach (const QString &x, names) if (x.compare(n, Qt::CaseInsensitive) == 0) return Database::quoteIdent(x);
                return QString();
            });
            if (!err.isEmpty()) { if (pass == 0) emit problem(gtr("Formula of %1: %2").arg(c.name, err)); continue; }
            const QString col = Database::quoteIdent(c.name);
            const QueryResult r = m_db->query(QStringLiteral("UPDATE ") + Database::quoteIdent(t) + QStringLiteral(" SET ") + col + QStringLiteral(" = ") + sql
                                              + QStringLiteral(" WHERE ") + col + QStringLiteral(" IS NOT (") + sql + ')');
            if (!r.ok()) { if (pass == 0) emit problem(gtr("Formula of %1: %2").arg(c.name, r.error)); continue; }
            if (r.affected > 0) { changed = true; again = true; }
        }
        if (!again) break;
    }
    return changed;
}

QVariant DataGridView::addRow(const QVariantMap &values, QString *error)
{
    if (!canAdd()) { if (error) *error = gtr("Rows cannot be added here"); return QVariant(); }
    RowData d;
    d.id = -1;
    // A new row should stay visible: take over what the filters ask for.
    QRegExp simple(QStringLiteral("\\s*[\"\\[]?([\\w ]+)[\"\\]]?\\s*=\\s*'([^']*)'\\s*"));
    if (simple.exactMatch(property("sgabGridFilter").toString()) && columnIndex(simple.cap(1).trimmed()) >= 0) d.values.insert(m_names.at(columnIndex(simple.cap(1).trimmed())), simple.cap(2));
    for (QHash<QString, GridFilter>::const_iterator it = m_filters.constBegin(); it != m_filters.constEnd(); ++it) {
        const int l = columnIndex(it.key());
        if (l < 0 || !canEdit(l)) continue;
        if (it.value().useValues && it.value().values.size() == 1 && !it.value().blanks) d.values.insert(m_names.at(l), parseInput(l, it.value().values.first(), -1, 0));
        else if (it.value().condition.op == QLatin1String("=")) d.values.insert(m_names.at(l), parseInput(l, it.value().condition.a, -1, 0));
    }
    for (QVariantMap::const_iterator it = values.constBegin(); it != values.constEnd(); ++it) {
        const int l = columnIndex(it.key());
        if (l < 0) { if (error) *error = gtr("No column '%1'").arg(it.key()); return QVariant(); }
        QVariant v = it.value();
        QString err;
        if (v.type() == QVariant::String) v = parseInput(l, v.toString(), -1, &err);
        if (err.isEmpty()) err = validate(l, &v);
        if (!err.isEmpty()) { if (error) *error = err; return QVariant(); }
        d.values.insert(m_names.at(l), v);
    }
    Command c;
    c.text = gtr("add row");
    c.inserted << d;
    QString err;
    if (!run(&c, true, &err)) { if (error) *error = err; else beep(err); return QVariant(); }
    m_undo << c;
    m_redo.clear();
    reread(QList<int>());
    const qlonglong id = c.inserted.first().id;
    const int row = rowOfId(id);
    if (row >= 0) {
        int col = -1;
        foreach (int l, shownColumns()) if (col < 0 && canEdit(l)) col = l;
        const QModelIndex i = model()->index(row, qMax(0, col));
        setCurrentIndex(i);
        scrollTo(i);
    } else if (m_keyColumn >= 0) emit problem(gtr("The new row is hidden by the current filter"));
    emit rowAdded(id);
    return id;
}

QList<int> DataGridView::selectedRows() const
{
    QList<int> rows;
    if (!selectionModel()) return rows;
    QSet<int> set;
    foreach (const QItemSelectionRange &r, selectionModel()->selection()) for (int i = r.top(); i <= r.bottom(); ++i) set.insert(i);
    if (set.isEmpty() && currentIndex().isValid()) set.insert(currentIndex().row());
    rows = set.values();
    std::sort(rows.begin(), rows.end());
    return rows;
}

int DataGridView::duplicateRows()
{
    if (!canAdd()) return 0;
    Command c;
    c.text = gtr("duplicate rows");
    foreach (int row, selectedRows()) {
        RowData d;
        d.id = -1;
        for (int l = 0; l < m_names.size(); ++l) if (l != m_keyColumn) d.values.insert(m_names.at(l), column(l).unique ? QVariant() : cellValue(row, l));
        c.inserted << d;
    }
    const int n = c.inserted.size();
    QString err;
    if (!n || !push(c, &err)) { if (!err.isEmpty()) beep(err); return 0; }
    emit rowAdded(m_undo.last().inserted.last().id);
    return n;
}

int DataGridView::deleteRows(const QList<int> &rows)
{
    if (!canDelete() || rows.isEmpty()) return 0;
    Command c;
    c.text = gtr("delete rows");
    foreach (int row, rows) {
        RowData d;
        d.id = rowId(row);
        if (d.id < 0) continue;
        for (int l = 0; l < m_names.size(); ++l) d.values.insert(m_names.at(l), cellValue(row, l));
        c.removed << d;
    }
    const int n = c.removed.size();
    QString err;
    if (!n || !push(c, &err)) { if (!err.isEmpty()) beep(err); return 0; }
    emit rowsDeleted(n);
    return n;
}

// ---- ranges and the clipboard

QRect DataGridView::selectedRange() const
{
    if (!selectionModel()) return QRect();
    const QList<int> shown = shownColumns();
    QRect out;
    foreach (const QItemSelectionRange &r, selectionModel()->selection())
        for (int c = r.left(); c <= r.right(); ++c) {
            const int v = shown.indexOf(c);
            if (v >= 0) out |= QRect(v, r.top(), 1, r.height());
        }
    if (!out.isValid() && currentIndex().isValid() && shown.contains(currentIndex().column())) out = QRect(shown.indexOf(currentIndex().column()), currentIndex().row(), 1, 1);
    return out;
}

void DataGridView::setRangeSelected(int row, int col, int rows, int cols)
{
    if (!model() || !selectionModel()) return;
    const QList<int> shown = shownColumns();
    QItemSelection s;
    const int last = qMin(row + rows, model()->rowCount()) - 1;
    for (int v = col; v < col + cols && v < shown.size(); ++v)
        if (last >= row && v >= 0) s.select(model()->index(row, shown.at(v)), model()->index(last, shown.at(v)));
    selectionModel()->select(s, QItemSelectionModel::ClearAndSelect);
}

QString DataGridView::quotedCell(QString t)
{
    if (t.contains('\t') || t.contains('\n') || t.contains('"')) t = '"' + t.replace('"', QStringLiteral("\"\"")) + '"';
    return t;
}

QString DataGridView::copyText(bool headers) const
{
    const QRect r = selectedRange();
    if (!r.isValid() || !model()) return QString();
    const QList<int> shown = shownColumns();
    QString out;
    if (headers) {
        QStringList h;
        for (int v = r.left(); v <= r.right(); ++v) h << quotedCell(columnTitle(shown.at(v)));
        out += h.join('\t') + '\n';
    }
    QStringList lines;
    for (int row = r.top(); row <= r.bottom(); ++row) {
        if (!selectionModel()->rowIntersectsSelection(row, QModelIndex()) && r.height() > 1) continue;   // Ctrl-selected rows only
        QStringList l;
        for (int v = r.left(); v <= r.right(); ++v) l << quotedCell(NumberFormat::plain(cellValue(row, shown.at(v))));
        lines << l.join('\t');
    }
    return out + lines.join('\n') + (lines.size() > 1 ? QStringLiteral("\n") : QString());
}

QList<QStringList> DataGridView::splitCells(const QString &textIn)
{
    // tab-separated cells, quoted when they contain tabs, quotes or line breaks (what Excel puts on the clipboard)
    QList<QStringList> cells;
    QStringList line;
    QString cur, text = textIn;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace('\r', '\n');
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (quoted) {
            if (c == '"') { if (i + 1 < text.size() && text.at(i + 1) == '"') { cur += c; ++i; } else quoted = false; }
            else cur += c;
        } else if (c == '"' && cur.isEmpty()) quoted = true;
        else if (c == '\t') { line << cur; cur.clear(); }
        else if (c == '\n') { line << cur; cur.clear(); cells << line; line.clear(); }
        else cur += c;
    }
    if (!cur.isEmpty() || !line.isEmpty() || cells.isEmpty()) { line << cur; cells << line; }
    return cells;
}

int DataGridView::pasteText(const QString &textIn, QString *error)
{
    const QRect sel = selectedRange();
    if (!canEdit() || !sel.isValid() || textIn.isEmpty()) return 0;
    const QList<QStringList> cells = splitCells(textIn);
    int width = 0;
    foreach (const QStringList &l, cells) width = qMax(width, l.size());
    const QList<int> shown = shownColumns();
    // a selection that is a multiple of the copied block is filled with it, like in Excel
    int rows = cells.size(), cols = width;
    if (sel.height() % rows == 0 && sel.width() % cols == 0) { rows = sel.height(); cols = sel.width(); }
    QList<Edit> edits;
    Command more;
    more.text = gtr("paste");
    QString err;
    int skipped = 0;
    for (int r = 0; r < rows; ++r) {
        const QStringList &src = cells.at(r % cells.size());
        const int row = sel.top() + r;
        if (row < model()->rowCount()) {
            for (int c = 0; c < cols && sel.left() + c < shown.size(); ++c) edits << Edit{row, shown.at(sel.left() + c), src.value(c % width)};
        } else if (canAdd()) {
            RowData d;
            d.id = -1;
            for (int c = 0; c < cols && sel.left() + c < shown.size(); ++c) {
                const int l = shown.at(sel.left() + c);
                if (!canEdit(l)) continue;
                QString e;
                QVariant v = parseInput(l, src.value(c % width), -1, &e);
                if (e.isEmpty()) e = validate(l, &v);
                if (!e.isEmpty()) { ++skipped; if (err.isEmpty()) err = e; continue; }
                if (!v.isNull()) d.values.insert(m_names.at(l), v);
            }
            more.inserted << d;
        } else ++skipped;
    }
    const int before = m_undo.size();
    int n = setCells(edits, gtr("paste"), true, error);
    if (!more.inserted.isEmpty()) {
        const int added = more.inserted.size();
        QString e;
        if (push(more, &e)) {
            n += added * cols;
            if (m_undo.size() == before + 2) {   // one paste is one undo step
                const Command last = m_undo.takeLast();
                m_undo.last().inserted = last.inserted;
            }
            emit rowAdded(m_undo.last().inserted.last().id);
        } else if (error) *error = e;
    }
    if (skipped && error && error->isEmpty()) *error = err.isEmpty() ? gtr("%1 rows did not fit").arg(skipped) : err + gtr(" (%1 cells were left as they are)").arg(skipped);
    setRangeSelected(sel.top(), sel.left(), rows, cols);
    return n;
}

void DataGridView::clearCells()
{
    QList<Edit> edits;
    foreach (const QModelIndex &i, selectionModel() ? selectionModel()->selectedIndexes() : QModelIndexList())
        if (!isColumnHidden(i.column()) && canEdit(i.column())) edits << Edit{i.row(), i.column(), QVariant()};
    if (edits.isEmpty()) return;
    QString err;
    setCells(edits, gtr("clear"), false, &err);
    if (!err.isEmpty()) beep(err);
}

QVariant DataGridView::seriesValue(const QList<QVariant> &src, int i)
{
    const int n = src.size();
    if (i >= 0 && i < n) return src.at(i);
    const int wrapped = ((i % n) + n) % n;
    bool numbers = true, dates = true;
    QList<QDateTime> dt;
    foreach (const QVariant &v, src) {
        numbers = numbers && NumberFormat::isNumber(v);
        QDateTime d;
        dates = dates && NumberFormat::toDateTime(v, &d);
        dt << d;
    }
    if (numbers) {
        if (n == 1) return src.first();
        const double step = (src.last().toDouble() - src.first().toDouble()) / (n - 1), v = src.first().toDouble() + step * i;
        const double r = std::floor(v * 1e9 + 0.5) / 1e9;
        return r == std::floor(r) && qAbs(r) < 9e15 ? QVariant(qlonglong(r)) : QVariant(r);
    }
    if (dates) {
        const bool time = src.first().toString().size() > 10;
        // two dates a month (or a year) apart continue by months, anything else by days
        QDateTime out;
        const QDate a = dt.first().date(), b = n > 1 ? dt.at(1).date() : a;
        const int months = (b.year() - a.year()) * 12 + b.month() - a.month();
        if (n > 1 && a.day() == b.day() && months != 0) out = dt.first().addMonths(months * i);
        else out = dt.first().addSecs((n > 1 ? dt.first().secsTo(dt.at(1)) : 86400) * i);
        return time ? out.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : out.date().toString(Qt::ISODate);
    }
    const QString s = src.at(wrapped).toString();
    static const QStringList lists[] = {
        QStringList() << "Jan" << "Feb" << "Mar" << "Apr" << "May" << "Jun" << "Jul" << "Aug" << "Sep" << "Oct" << "Nov" << "Dec",
        QStringList() << "January" << "February" << "March" << "April" << "May" << "June" << "July" << "August" << "September" << "October" << "November" << "December",
        QStringList() << "Mon" << "Tue" << "Wed" << "Thu" << "Fri" << "Sat" << "Sun",
        QStringList() << "Monday" << "Tuesday" << "Wednesday" << "Thursday" << "Friday" << "Saturday" << "Sunday"};
    for (int k = 0; k < 4; ++k) {
        const int a = lists[k].indexOf(src.first().toString());
        const int b = n > 1 ? lists[k].indexOf(src.at(1).toString()) : a + 1;
        if (a < 0 || b < 0) continue;
        const int size = lists[k].size();
        return lists[k].at((((a + (b - a) * i) % size) + size) % size);
    }
    QRegExp tail(QStringLiteral("^(.*\\D)(\\d{1,9})$"));
    if (tail.exactMatch(s)) {   // Item 1, Item 2 -> Item 3
        QRegExp t2(tail);
        const int first = tail.cap(2).toInt();
        int step = 1;
        if (n > 1 && t2.exactMatch(src.at(1).toString())) { QRegExp t1(tail); t1.exactMatch(src.first().toString()); step = t2.cap(2).toInt() - t1.cap(2).toInt(); }
        return tail.cap(1) + QString::number(first + step * (i - wrapped)).rightJustified(tail.cap(2).startsWith('0') ? tail.cap(2).size() : 1, '0');
    }
    return src.at(wrapped);
}

void DataGridView::fillTo(const QRect &from, const QRect &to)
{
    if (!from.isValid() || !to.isValid() || from == to || !canEdit()) return;
    const QList<int> shown = shownColumns();
    const bool vertical = to.top() != from.top() || to.bottom() != from.bottom();
    QList<Edit> edits;
    if (vertical) {
        for (int v = from.left(); v <= from.right(); ++v) {
            QList<QVariant> src;
            for (int r = from.top(); r <= from.bottom(); ++r) src << cellValue(r, shown.value(v));
            for (int r = to.top(); r <= to.bottom(); ++r)
                if (r < from.top() || r > from.bottom()) edits << Edit{r, shown.value(v), seriesValue(src, r - from.top())};
        }
    } else {
        for (int r = from.top(); r <= from.bottom(); ++r) {
            QList<QVariant> src;
            for (int v = from.left(); v <= from.right(); ++v) src << cellValue(r, shown.value(v));
            for (int v = to.left(); v <= to.right(); ++v)
                if (v < from.left() || v > from.right()) edits << Edit{r, shown.value(v), seriesValue(src, v - from.left())};
        }
    }
    QString err;
    setCells(edits, gtr("fill"), false, &err);
    if (!err.isEmpty()) beep(err);
    setRangeSelected(to.top(), to.left(), to.height(), to.width());
}

void DataGridView::fill(bool down)
{
    // copies the first row (column) of the selection to the rest; one cell takes the value above (left)
    QRect r = selectedRange();
    if (!r.isValid() || !canEdit()) return;
    const QList<int> shown = shownColumns();
    if (down && r.height() == 1) { if (r.top() == 0) return; r.setTop(r.top() - 1); }
    if (!down && r.width() == 1) { if (r.left() == 0) return; r.setLeft(r.left() - 1); }
    QList<Edit> edits;
    for (int row = r.top(); row <= r.bottom(); ++row)
        for (int v = r.left(); v <= r.right(); ++v)
            if (down ? row > r.top() : v > r.left()) edits << Edit{row, shown.at(v), down ? cellValue(r.top(), shown.at(v)) : cellValue(row, shown.at(r.left()))};
    QString err;
    setCells(edits, gtr("fill"), false, &err);
    if (!err.isEmpty()) beep(err);
}

// ---- find

bool DataGridView::find(const QString &text, bool forward, bool whole, bool matchCase)
{
    const QList<int> shown = shownColumns();
    const int rows = model() ? model()->rowCount() : 0, n = rows * shown.size();
    if (!n || text.isEmpty()) return false;
    const Qt::CaseSensitivity cs = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    int at = currentIndex().isValid() ? currentIndex().row() * shown.size() + qMax(0, shown.indexOf(currentIndex().column())) : (forward ? -1 : n);
    for (int k = 0; k < n; ++k) {
        at = forward ? (at + 1) % n : (at - 1 + n) % n;
        const int row = at / shown.size(), col = shown.at(at % shown.size());
        const QString shownText = displayText(row, col), raw = NumberFormat::plain(cellValue(row, col));
        if (whole ? shownText.compare(text, cs) == 0 || raw.compare(text, cs) == 0 : shownText.contains(text, cs) || raw.contains(text, cs)) {
            setCurrentIndex(model()->index(row, col));
            scrollTo(currentIndex());
            return true;
        }
    }
    return false;
}

int DataGridView::replaceAll(const QString &text, const QString &with, bool whole, bool matchCase)
{
    if (text.isEmpty() || !canEdit()) return 0;
    const Qt::CaseSensitivity cs = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;
    QList<Edit> edits;
    foreach (int l, shownColumns()) {
        if (!canEdit(l)) continue;
        for (int r = 0; r < model()->rowCount(); ++r) {
            QString t = NumberFormat::plain(cellValue(r, l));
            if (whole ? t.compare(text, cs) != 0 : !t.contains(text, cs)) continue;
            edits << Edit{r, l, whole ? with : t.replace(text, with, cs)};
        }
    }
    QString err;
    const int n = setCells(edits, gtr("replace"), true, &err);
    if (!err.isEmpty()) beep(err);
    return n;
}

void DataGridView::showFind(bool replace)
{
    if (!m_find) m_find = new GridFindDialog(this, replace && canEdit());
    static_cast<GridFindDialog *>(m_find.data())->setReplaceVisible(replace && canEdit());
    m_find->show();
    m_find->raise();
    m_find->activateWindow();
}

// ---- export

SheetData DataGridView::toSheet() const
{
    SheetData s;
    s.name = tableName().isEmpty() ? QStringLiteral("Sheet1") : tableName();
    const QList<int> shown = shownColumns();
    QVariantList head;
    foreach (int l, shown) head << columnTitle(l);
    s.rows << head;
    const int rows = model() ? model()->rowCount() : 0;
    for (int r = 0; r < rows; ++r) {
        QVariantList row;
        for (int v = 0; v < shown.size(); ++v) {
            const int l = shown.at(v);
            QVariant x = cellValue(r, l);
            QDateTime dt;
            if (isDateColumn(l) && NumberFormat::toDateTime(x, &dt)) x = dt.time() == QTime(0, 0) ? QVariant(dt.date()) : QVariant(dt);
            row << x;
            CellStyle st = look(r, l).style;
            st.format = NumberFormat::resolve(column(l).format);
            st.align = column(l).align;
            if (!st.isDefault()) s.styles.insert(CellPos(r + 1, v), st);
        }
        s.rows << row;
    }
    for (int v = 0; v < shown.size(); ++v) s.columnWidths.insert(v, columnWidth(shown.at(v)));
    if (m_totals && rows > 0) {
        QVariantList t;
        for (int v = 0; v < shown.size(); ++v) {
            const int l = shown.at(v);
            const QString f = column(l).total;
            const QVariant x = total(l);
            t << (f.isEmpty() ? QVariant(v == 0 ? gtr("Total") : QString()) : x);
            CellStyle st;
            st.bold = true;
            st.border = true;
            if (f != QLatin1String("count") && f != QLatin1String("distinct")) st.format = NumberFormat::resolve(column(l).format);
            s.styles.insert(CellPos(rows + 1, v), st);
            static const char *fn[][2] = {{"sum", "SUM"}, {"avg", "AVERAGE"}, {"count", "COUNTA"}, {"min", "MIN"}, {"max", "MAX"}, {0, 0}};
            for (int k = 0; fn[k][0]; ++k) if (f == QLatin1String(fn[k][0]))
                s.formulas.insert(CellPos(rows + 1, v), QStringLiteral("%1(%2%3:%2%4)").arg(QLatin1String(fn[k][1]), Xlsx::columnName(v)).arg(2).arg(rows + 1));
        }
        s.rows << t;
    }
    return s;
}

bool DataGridView::exportTo(const QString &path, QString *error) const
{
    WorkbookData wb;
    wb.sheets << toSheet();
    if (path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)) return Csv::write(path, wb.sheets.first(), ',', error);
    return Xlsx::write(path, wb, true, error);
}

// ---- keyboard and mouse

void DataGridView::keyPressEvent(QKeyEvent *e)
{
    if (m_design || !model()) { QTableView::keyPressEvent(e); return; }
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier;
    const QModelIndex cur = currentIndex();
    const QList<int> shown = shownColumns();
    QString err;
    if (ctrl && shift && e->key() == Qt::Key_C) QApplication::clipboard()->setText(copyText(true));
    else if (e->matches(QKeySequence::Copy)) QApplication::clipboard()->setText(copyText(false));
    else if (e->matches(QKeySequence::Cut)) { QApplication::clipboard()->setText(copyText(false)); clearCells(); }
    else if (e->matches(QKeySequence::Paste)) { pasteText(QApplication::clipboard()->text(), &err); if (!err.isEmpty()) beep(err); }
    else if (e->matches(QKeySequence::Undo)) undo();
    else if (e->matches(QKeySequence::Redo) || (ctrl && e->key() == Qt::Key_Y)) redo();
    else if (ctrl && e->key() == Qt::Key_F) showFind(false);
    else if (ctrl && e->key() == Qt::Key_H) showFind(true);
    else if (ctrl && e->key() == Qt::Key_D) fill(true);
    else if (ctrl && e->key() == Qt::Key_R) fill(false);
    else if (ctrl && (e->key() == Qt::Key_Plus || (e->key() == Qt::Key_Equal && shift))) addRow();
    else if (ctrl && e->key() == Qt::Key_Minus) deleteRows(selectedRows());
    else if (ctrl && e->key() == Qt::Key_0) setZoom(100);
    else if (ctrl && e->key() == Qt::Key_Semicolon && cur.isValid()) commitEditor(cur, QDate::currentDate().toString(Qt::ISODate));
    else if (ctrl && e->key() == Qt::Key_Space && cur.isValid()) setRangeSelected(0, shown.indexOf(cur.column()), model()->rowCount(), 1);
    else if (shift && e->key() == Qt::Key_Space && cur.isValid()) setRangeSelected(cur.row(), 0, 1, shown.size());
    else if (ctrl && !shift && cur.isValid() && !shown.isEmpty() && (e->key() == Qt::Key_Down || e->key() == Qt::Key_Up || e->key() == Qt::Key_Left || e->key() == Qt::Key_Right))
        setCurrentIndex(model()->index(e->key() == Qt::Key_Down ? model()->rowCount() - 1 : e->key() == Qt::Key_Up ? 0 : cur.row(),
                                       e->key() == Qt::Key_Left ? shown.first() : e->key() == Qt::Key_Right ? shown.last() : cur.column()));
    else if ((e->modifiers() & Qt::AltModifier) && e->key() == Qt::Key_Down && cur.isValid()) {
        if (canEdit(cur.column()) && !choices(cur.column()).isEmpty()) edit(cur, EditKeyPressed, e);
        else showFilterMenu(cur.column(), viewport()->mapToGlobal(visualRect(cur).bottomRight()));
    }
    else if (e->key() == Qt::Key_Delete || (e->key() == Qt::Key_Backspace && !ctrl)) clearCells();
    else if (e->key() == Qt::Key_Space && cur.isValid() && columnType(cur.column()) == QLatin1String("checkbox") && canEdit(cur.column()))
        setCells(QList<Edit>() << Edit{cur.row(), cur.column(), parseInput(cur.column(), cellValue(cur.row(), cur.column()).toString(), cur.row(), 0).toInt() ? 0 : 1}, gtr("tick"), false);
    else if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && cur.isValid()) {
        if (!canEdit(cur.column())) emit cellActivated(cur.row(), m_names.value(cur.column()), cellValue(cur.row(), cur.column()));
        const int next = cur.row() + (shift ? -1 : 1);
        if (canEdit() && next >= 0 && next < model()->rowCount()) setCurrentIndex(model()->index(next, cur.column()));
    }
    else { QTableView::keyPressEvent(e); return; }
    e->accept();
}

bool DataGridView::edit(const QModelIndex &i, EditTrigger trigger, QEvent *event)
{
    if (!i.isValid() || !canEdit(i.column())) return false;
    const QString t = columnType(i.column());
    if (t == QLatin1String("checkbox") || (t == QLatin1String("stars") && trigger == DoubleClicked)) return false;
    // Ctrl / Alt combinations are commands, not text
    if (trigger == AnyKeyPressed && event && event->type() == QEvent::KeyPress && (static_cast<QKeyEvent *>(event)->modifiers() & (Qt::ControlModifier | Qt::AltModifier))
        && !(static_cast<QKeyEvent *>(event)->modifiers() & Qt::ControlModifier && static_cast<QKeyEvent *>(event)->modifiers() & Qt::AltModifier)) return false;
    const int at = shownColumns().indexOf(i.column());
    if (m_frozen && m_frozen->isVisible() && at >= 0 && at < m_frozenCount) return m_frozen->startEdit(i, trigger, event);
    return QTableView::edit(i, trigger, event);
}

void DataGridView::closeEditor(QWidget *w, QAbstractItemDelegate::EndEditHint hint)
{
    if (w) QTableView::closeEditor(w, hint);
    const bool down = m_moveDown && (hint == QAbstractItemDelegate::NoHint || hint == QAbstractItemDelegate::SubmitModelCache);
    m_moveDown = false;
    const QModelIndex c = currentIndex();
    if (down && c.isValid() && c.row() + 1 < model()->rowCount()) setCurrentIndex(model()->index(c.row() + 1, c.column()));
}

QRect DataGridView::fillHandle() const
{
    if (!m_cellsMode || !canEdit() || !model()) return QRect();
    const QRect r = selectedRange();
    const QList<int> shown = shownColumns();
    if (!r.isValid() || r.right() >= shown.size() || r.bottom() >= model()->rowCount()) return QRect();
    const QRect c = visualRect(model()->index(r.bottom(), shown.at(r.right())));
    if (m_frozen && m_frozen->isVisible() && c.right() < m_frozen->width()) return QRect();
    return QRect(c.right() - 4, c.bottom() - 4, 7, 7);
}

void DataGridView::mousePressEvent(QMouseEvent *e)
{
    if (!m_design && e->button() == Qt::LeftButton && fillHandle().adjusted(-2, -2, 2, 2).contains(e->pos())) {
        m_filling = true;
        m_fillFrom = m_fillTo = selectedRange();
        return;
    }
    if (e->button() == Qt::RightButton && selectionModel() && selectionModel()->isSelected(indexAt(e->pos()))) return;   // keep the range for the menu
    QTableView::mousePressEvent(e);
}

void DataGridView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_filling) {
        const QList<int> shown = shownColumns();
        const int row = qBound(0, rowAt(qBound(0, e->y(), viewport()->height() - 1)) < 0 ? model()->rowCount() - 1 : rowAt(qBound(0, e->y(), viewport()->height() - 1)), model()->rowCount() - 1);
        int col = shown.indexOf(columnAt(qBound(0, e->x(), viewport()->width() - 1)));
        if (col < 0) col = m_fillFrom.right();
        // one direction at a time: the one dragged further
        const QRect f = m_fillFrom;
        const int dy = row > f.bottom() ? row - f.bottom() : row < f.top() ? f.top() - row : 0, dx = col > f.right() ? col - f.right() : col < f.left() ? f.left() - col : 0;
        m_fillTo = dy >= dx ? QRect(QPoint(f.left(), qMin(f.top(), row)), QPoint(f.right(), qMax(f.bottom(), row))) : QRect(QPoint(qMin(f.left(), col), f.top()), QPoint(qMax(f.right(), col), f.bottom()));
        scrollTo(model()->index(row, shown.value(qMax(0, col))));
        viewport()->update();
        return;
    }
    viewport()->setCursor(!m_design && fillHandle().adjusted(-2, -2, 2, 2).contains(e->pos()) ? Qt::CrossCursor : Qt::ArrowCursor);
    QTableView::mouseMoveEvent(e);
}

void DataGridView::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_filling) {
        m_filling = false;
        const QRect from = m_fillFrom, to = m_fillTo;
        m_fillFrom = m_fillTo = QRect();
        fillTo(from, to);
        viewport()->update();
        return;
    }
    QTableView::mouseReleaseEvent(e);
    const QModelIndex i = indexAt(e->pos());
    if (m_design || e->button() != Qt::LeftButton || !i.isValid() || i != currentIndex() || selectionStats().cells != 1) return;
    const QString t = columnType(i.column());
    if (t == QLatin1String("link") && (e->modifiers() & Qt::ControlModifier)) { QDesktopServices::openUrl(QUrl::fromUserInput(cellValue(i.row(), i.column()).toString())); return; }
    if (!canEdit(i.column()) || e->modifiers() != Qt::NoModifier) return;
    const QRect r = visualRect(i);
    if (t == QLatin1String("checkbox") && qAbs(e->x() - r.center().x()) <= 12)
        setCells(QList<Edit>() << Edit{i.row(), i.column(), parseInput(i.column(), cellValue(i.row(), i.column()).toString(), i.row(), 0).toInt() ? 0 : 1}, gtr("tick"), false);
    else if (t == QLatin1String("stars") && e->x() - r.left() - 6 >= 0 && e->x() - r.left() - 6 < 80)
        setCells(QList<Edit>() << Edit{i.row(), i.column(), (e->x() - r.left() - 6) / 16 + 1}, gtr("rating"), false);
}

void DataGridView::mouseDoubleClickEvent(QMouseEvent *e)
{
    const QModelIndex i = indexAt(e->pos());
    if (!m_design && i.isValid() && e->button() == Qt::LeftButton && !canEdit(i.column())) emit cellActivated(i.row(), m_names.value(i.column()), cellValue(i.row(), i.column()));
    QTableView::mouseDoubleClickEvent(e);
}

void DataGridView::wheelEvent(QWheelEvent *e)
{
    if (!m_design && (e->modifiers() & Qt::ControlModifier)) { setZoom(m_zoom + (e->angleDelta().y() > 0 ? 10 : -10)); e->accept(); return; }
    QTableView::wheelEvent(e);
}

void DataGridView::contextMenuEvent(QContextMenuEvent *e)
{
    if (m_design || !model()) return;
    QMenu *m = cellMenu();
    m->setAttribute(Qt::WA_DeleteOnClose);
    m->popup(e->globalPos());
}

void DataGridView::paintEvent(QPaintEvent *e)
{
    QTableView::paintEvent(e);
    if (m_design || !m_cellsMode || !model() || !currentIndex().isValid()) return;
    const QList<int> shown = shownColumns();
    QPainter p(viewport());
    const QColor accent = accentColor();
    auto outline = [&](const QRect &r) {
        if (!r.isValid() || r.right() >= shown.size() || r.bottom() >= model()->rowCount()) return QRect();
        return visualRect(model()->index(r.top(), shown.at(r.left()))) | visualRect(model()->index(r.bottom(), shown.at(r.right())));
    };
    p.setPen(QPen(accent, 2));
    const QRect sel = outline(selectedRange());
    if (sel.isValid()) p.drawRect(sel.adjusted(0, 0, -1, -1));
    const QRect h = fillHandle();
    if (h.isValid()) { p.fillRect(h.adjusted(-1, -1, 1, 1), palette().color(QPalette::Base)); p.fillRect(h, accent); }
    if (m_filling) { p.setPen(QPen(accent, 1.5, Qt::DashLine)); p.drawRect(outline(m_fillTo).adjusted(0, 0, -1, -1)); }
}

void DataGridView::selectionChanged(const QItemSelection &a, const QItemSelection &b)
{
    QTableView::selectionChanged(a, b);
    viewport()->update();
    m_footer->update();
    if (m_frozen) m_frozen->repaintCells();
}

void DataGridView::currentChanged(const QModelIndex &c, const QModelIndex &p)
{
    QTableView::currentChanged(c, p);
    viewport()->update();
    m_header->viewport()->update();
    if (m_frozen) m_frozen->repaintCells();
    if (m_toolbar) m_toolbar->sync(m_customize);
}

// ---- menus

QMenu *DataGridView::cellMenu()
{
    QMenu *m = new QMenu(this);
    const QModelIndex i = currentIndex();
    const bool ed = canEdit();
    auto add = [m, this](const char *icon, const QString &text, const char *key, bool on) {
        QAction *a = m->addAction(IconSet::icon(QLatin1String(icon), palette().color(QPalette::Text)), text + (*key ? '\t' + QString::fromLatin1(key) : QString()));
        a->setEnabled(on);
        return a;
    };
    connect(add("copy", gtr("Copy"), "Ctrl+C", i.isValid()), &QAction::triggered, this, [this]() { QApplication::clipboard()->setText(copyText(false)); });
    connect(add("copy", gtr("Copy with headers"), "Ctrl+Shift+C", i.isValid()), &QAction::triggered, this, [this]() { QApplication::clipboard()->setText(copyText(true)); });
    if (ed) {
        connect(add("clipboard", gtr("Paste"), "Ctrl+V", i.isValid()), &QAction::triggered, this, [this]() {
            QString err;
            pasteText(QApplication::clipboard()->text(), &err);
            if (!err.isEmpty()) beep(err);
        });
        connect(add("delete", gtr("Clear cells"), "Del", i.isValid()), &QAction::triggered, this, [this]() { clearCells(); });
        connect(add("arrow-down", gtr("Fill down"), "Ctrl+D", i.isValid()), &QAction::triggered, this, [this]() { fill(true); });
        m->addSeparator();
        connect(add("undo-2", m_undo.isEmpty() ? gtr("Undo") : gtr("Undo %1").arg(undoText()), "Ctrl+Z", !m_undo.isEmpty()), &QAction::triggered, this, [this]() { undo(); });
        connect(add("redo-2", m_redo.isEmpty() ? gtr("Redo") : gtr("Redo %1").arg(redoText()), "Ctrl+Y", !m_redo.isEmpty()), &QAction::triggered, this, [this]() { redo(); });
        m->addSeparator();
        if (canAdd()) {
            connect(add("plus", gtr("Add row"), "Ctrl++", true), &QAction::triggered, this, [this]() { addRow(); });
            connect(add("files", gtr("Duplicate row(s)"), "", i.isValid()), &QAction::triggered, this, [this]() { duplicateRows(); });
        }
        if (canDelete()) connect(add("trash", gtr("Delete row(s)"), "Ctrl+-", i.isValid()), &QAction::triggered, this, [this]() { deleteRows(selectedRows()); });
    }
    m->addSeparator();
    if (i.isValid()) {
        const QString name = m_names.value(i.column()), text = NumberFormat::plain(cellValue(i.row(), i.column()));
        connect(add("funnel", gtr("Filter by this value"), "", true), &QAction::triggered, this, [this, name, text]() {
            GridFilter f;
            f.useValues = true;
            if (text.isEmpty()) f.blanks = true;
            else f.values << m_db->scalar(QStringLiteral("SELECT CAST(? AS TEXT)"), QVariantList() << cellValue(currentIndex().row(), currentIndex().column())).toString();
            setColumnFilter(name, f);
        });
    }
    connect(add("x", gtr("Clear all filters"), "", hasFilters()), &QAction::triggered, this, [this]() { clearFilters(); });
    connect(add("search", gtr("Find..."), "Ctrl+F", true), &QAction::triggered, this, [this]() { showFind(false); });
    return m;
}

QMenu *DataGridView::headerMenu(int l)
{
    QMenu *m = new QMenu(this);
    const GridColumn c = column(l);
    const QString name = c.name;
    auto add = [this](QMenu *to, const char *icon, const QString &text) { return to->addAction(IconSet::icon(QLatin1String(icon), palette().color(QPalette::Text)), text); };
    if (m_sortable) {
        connect(add(m, "arrow-up", gtr("Sort ascending")), &QAction::triggered, this, [this, name]() { sortBy(name); });
        connect(add(m, "arrow-down", gtr("Sort descending")), &QAction::triggered, this, [this, name]() { sortBy(name + QStringLiteral(" desc")); });
        if (!m_sort.isEmpty()) {
            if (sortPosition(l, 0) < 0) connect(add(m, "list-plus", gtr("Then sort by this column")), &QAction::triggered, this, [this, l]() { toggleSort(l, true); });
            connect(add(m, "x", gtr("Remove sorting")), &QAction::triggered, this, [this]() { sortBy(QString()); });
        }
    }
    connect(add(m, "funnel", gtr("Filter...")), &QAction::triggered, this, [this, l]() {
        showFilterMenu(l, m_header->viewport()->mapToGlobal(QPoint(m_header->sectionViewportPosition(l), m_header->height())));
    });
    if (m_filters.contains(name.toLower())) connect(add(m, "x", gtr("Clear this filter")), &QAction::triggered, this, [this, name]() { setColumnFilter(name, GridFilter()); });
    m->addSeparator();
    QMenu *totals = m->addMenu(IconSet::icon(QStringLiteral("variable"), palette().color(QPalette::Text)), gtr("Total"));
    static const char *fns[][2] = {{"", "None"}, {"sum", "Sum"}, {"avg", "Average"}, {"count", "Count"}, {"min", "Minimum"}, {"max", "Maximum"}, {"distinct", "Different values"}, {0, 0}};
    for (int k = 0; fns[k][0]; ++k) {
        const QString f = QLatin1String(fns[k][0]);
        QAction *a = totals->addAction(gtr(fns[k][1]));
        a->setCheckable(true);
        a->setChecked(c.total == f);
        connect(a, &QAction::triggered, this, [this, name, f]() {
            GridColumn x = column(name);
            x.total = f;
            setColumn(x);
            if (!f.isEmpty() && !m_totals) setTotalsVisible(true);
        });
    }
    if (m_customize) {
        QMenu *fmt = m->addMenu(IconSet::icon(QStringLiteral("hash"), palette().color(QPalette::Text)), gtr("Format"));
        QStringList formats = isDateColumn(l) ? QStringList() << "" << "yyyy-mm-dd" << "dd mmm yyyy" << "mm/dd/yyyy" << "dd.mm.yyyy" << "mmm yyyy" << "dddd"
                                              : QStringList() << "" << "#,##0" << "#,##0.00" << "$#,##0.00" << "$#,##0.00;[Red]-$#,##0.00" << "0%" << "0.0%" << "#,##0.0,\"K\"";
        const QVariant sample = isDateColumn(l) ? QVariant(QDate::currentDate()) : QVariant(-1234.5);
        foreach (const QString &f, formats) {
            QAction *a = fmt->addAction(f.isEmpty() ? gtr("General") : f + QStringLiteral("     ") + NumberFormat::format(f.contains('%') ? QVariant(0.256) : sample, f));
            a->setCheckable(true);
            a->setChecked(NumberFormat::resolve(c.format) == f);
            connect(a, &QAction::triggered, this, [this, name, f]() { GridColumn x = column(name); x.format = f; setColumn(x); });
        }
        QMenu *look = m->addMenu(IconSet::icon(QStringLiteral("palette"), palette().color(QPalette::Text)), gtr("Highlight"));
        auto rule = [this, look, name](const QString &label, const QString &line) {
            connect(look->addAction(label), &QAction::triggered, this, [this, line]() { setConditionalFormats(m_rulesText.trimmed().isEmpty() ? line : line + '\n' + m_rulesText); });
        };
        const QString q = '[' + name + ']';
        if (isNumericColumn(l)) {
            rule(gtr("Data bars"), q + QStringLiteral(" : bar blue"));
            rule(gtr("Colour scale"), q + QStringLiteral(" : scale red yellow green"));
            rule(gtr("Arrows"), q + QStringLiteral(" : icons"));
            rule(gtr("Top 10"), q + QStringLiteral(" top 10 : green"));
            rule(gtr("Above average"), q + QStringLiteral(" above average : green"));
            rule(gtr("Below average"), q + QStringLiteral(" below average : red"));
        }
        rule(gtr("Duplicates"), q + QStringLiteral(" duplicate : yellow"));
        rule(gtr("Empty cells"), q + QStringLiteral(" is blank : red"));
        look->addSeparator();
        QAction *clear = look->addAction(gtr("Remove the highlights of this column"));
        connect(clear, &QAction::triggered, this, [this, name]() {
            QStringList keep;
            foreach (const QString &line, m_rulesText.split('\n')) if (GridRule::parse(line, m_names).column.compare(name, Qt::CaseInsensitive) != 0) keep << line;
            setConditionalFormats(keep.join('\n').trimmed());
        });
        m->addSeparator();
        connect(add(m, "eye-off", gtr("Hide column")), &QAction::triggered, this, [this, name]() { GridColumn x = column(name); x.hidden = true; setColumn(x); });
        QMenu *hidden = 0;
        for (int k = 0; k < m_names.size(); ++k) {
            if (!column(k).hidden) continue;
            if (!hidden) hidden = m->addMenu(IconSet::icon(QStringLiteral("eye"), palette().color(QPalette::Text)), gtr("Show column"));
            const QString n = m_names.at(k);
            connect(hidden->addAction(columnTitle(k)), &QAction::triggered, this, [this, n]() { GridColumn x = column(n); x.hidden = false; setColumn(x); });
        }
        const int at = shownColumns().indexOf(l) + 1;
        connect(add(m, "pin", gtr("Freeze up to this column")), &QAction::triggered, this, [this, at]() { setFrozenColumns(at); saveLayout(); m_footer->update(); });
        if (m_frozenCount) connect(add(m, "x", gtr("Unfreeze columns")), &QAction::triggered, this, [this]() { setFrozenColumns(0); saveLayout(); m_footer->update(); });
        connect(add(m, "arrow-left-right", gtr("Fit column widths")), &QAction::triggered, this, [this]() { autoFitColumns(); });
        connect(add(m, "table-properties", gtr("Column settings...")), &QAction::triggered, this, [this]() { showColumnSettings(); });
    }
    return m;
}

void DataGridView::showTotalsMenu(int l, const QPoint &pos)
{
    QMenu *all = headerMenu(l);
    all->setAttribute(Qt::WA_DeleteOnClose);
    // the Total submenu of the header menu, on its own
    foreach (QAction *a, all->actions()) if (a->menu() && a->text() == gtr("Total")) { a->menu()->popup(pos); return; }
}

void DataGridView::showFilterMenu(int l, const QPoint &pos)
{
    if (l < 0 || l >= m_names.size()) return;
    GridFilterPopup *p = new GridFilterPopup(this, m_names.at(l), this);
    p->setAttribute(Qt::WA_DeleteOnClose);
    p->adjustSize();
    p->move(qMax(0, pos.x() - (isRightToLeft() ? 0 : 24)), pos.y());
    p->show();
}

void DataGridView::showColumnSettings()
{
    QStringList types;
    QStringList names;
    for (int l = 0; l < m_names.size(); ++l) if (m_names.at(l) != QLatin1String("_id")) { names << m_names.at(l); types << m_types.at(l); }
    QList<GridColumn> cols = columns();
    for (int i = cols.size() - 1; i >= 0; --i) if (cols.at(i).name == QLatin1String("_id")) cols.removeAt(i);
    GridColumnsDialog d(names, types, GridColumn::join(cols), m_rulesText, this);
    if (d.exec() != QDialog::Accepted) return;
    setColumns(GridColumn::parse(d.columnSettings()));
    setConditionalFormats(d.conditionalFormats());
}

// ---- the user's layout, kept in the app's database

void DataGridView::saveLayout()
{
    if (!m_remember || !m_db || m_applying || !m_layoutLoaded || objectName().isEmpty()) return;
    QList<GridColumn> cols = columns();
    for (int i = 0; i < cols.size(); ++i) { const int l = columnIndex(cols.at(i).name); if (l >= 0 && !isColumnHidden(l)) cols[i].width = qRound(columnWidth(l) * 100.0 / m_zoom); }
    QJsonObject o;
    o[QStringLiteral("designed")] = m_columnsText + '\n' + m_rulesDesigned + '\n' + m_sortDesigned;
    o[QStringLiteral("columns")] = GridColumn::join(cols);
    o[QStringLiteral("rules")] = m_rulesText;
    o[QStringLiteral("sort")] = sortSpec();
    o[QStringLiteral("frozen")] = m_frozenCount;
    o[QStringLiteral("totals")] = m_totals;
    m_db->query(QStringLiteral("CREATE TABLE IF NOT EXISTS _sgab_grid_layouts (grid TEXT PRIMARY KEY, layout TEXT)"));
    m_db->query(QStringLiteral("INSERT OR REPLACE INTO _sgab_grid_layouts (grid, layout) VALUES (?, ?)"),
                QVariantList() << objectName() + '/' + tableName() << QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void DataGridView::loadLayout()
{
    m_layoutLoaded = true;
    if (!m_db || !m_db->scalar(QStringLiteral("SELECT COUNT(*) FROM sqlite_master WHERE name = '_sgab_grid_layouts'")).toInt()) return;
    const QJsonObject o = QJsonDocument::fromJson(m_db->scalar(QStringLiteral("SELECT layout FROM _sgab_grid_layouts WHERE grid = ?"),
                                                               QVariantList() << objectName() + '/' + tableName()).toString().toUtf8()).object();
    // a layout saved for an older design of the app does not apply any more
    if (o.isEmpty() || o.value(QStringLiteral("designed")).toString() != m_columnsText + '\n' + m_rulesDesigned + '\n' + m_sortDesigned) return;
    m_layoutLoaded = false;   // do not write while reading
    m_columns = GridColumn::parse(o.value(QStringLiteral("columns")).toString());
    m_rulesText = o.value(QStringLiteral("rules")).toString();
    m_rulesDirty = true;
    m_totals = o.value(QStringLiteral("totals")).toBool();
    m_frozenCount = o.value(QStringLiteral("frozen")).toInt();
    applyColumns();
    layoutParts();
    const QString sort = o.value(QStringLiteral("sort")).toString();
    if (sort != sortSpec()) sortBy(sort);
    m_layoutLoaded = true;
}

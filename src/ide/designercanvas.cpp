#include "theme.h"
#include "designercanvas.h"
#include "databinder.h"
#include "database.h"
#include "widgetfactory.h"
#include "widgetregistry.h"
#include "widgetpalette.h"

#include <algorithm>
#include <cmath>
#include <QApplication>
#include <QClipboard>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOption>
#include <QToolButton>

static const char *kClipMime = "application/x-sgab-widgets";
static const int kMargin = 24;
static const int kGuideSnap = 6;      // how close an edge must come to a guide to stick to it

static bool isContainer(const QString &type)
{
    return type == QLatin1String("GroupBox") || type == QLatin1String("Panel");
}

// ---------------------------------------------------------------- page / surface / overlay

class DesignerPage : public QWidget {
public:
    explicit DesignerPage(DesignerCanvas *c) : QWidget(c), m_c(c)
    {
        setMouseTracking(true);
        setAutoFillBackground(true);
        applyTheme();
        QObject::connect(Theme::instance(), &Theme::changed, this, [this]() { applyTheme(); });
    }
    void applyTheme()
    {
        QPalette p = palette();
        p.setColor(QPalette::Window, Theme::color(QStringLiteral("canvas")));
        p.setColor(QPalette::WindowText, Theme::color(QStringLiteral("muted")));
        setPalette(p);
    }
    QRect grip() const;
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override { m_c->clearCursor(); }
private:
    DesignerCanvas *m_c;
};

class FormSurface : public QWidget {
public:
    explicit FormSurface(DesignerCanvas *c, QWidget *parent) : QWidget(parent), m_c(c)
    {
        setMouseTracking(true);
        setAcceptDrops(true);
        setFocusPolicy(Qt::NoFocus);
        setAutoFillBackground(true);
        Theme::markFormRoot(this);   // the user's form keeps its own (light) design in dark mode too
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        FormModel *f = m_c->form();
        p.fillRect(rect(), f && !f->background.isEmpty() ? QColor(f->background) : palette().color(QPalette::Window));
        if (m_c->m_grid) {
            p.setPen(QColor(0, 0, 0, 40));
            const int g = m_c->m_gridSize * 2;
            for (int x = g; x < width(); x += g)
                for (int y = g; y < height(); y += g) p.drawPoint(x, y);
        }
    }
    void mousePressEvent(QMouseEvent *e) override { m_c->surfacePress(e); }
    void mouseMoveEvent(QMouseEvent *e) override { m_c->trackCursor(e->pos()); m_c->surfaceMove(e); }
    void leaveEvent(QEvent *) override { m_c->clearCursor(); }
    void dragLeaveEvent(QDragLeaveEvent *) override { m_c->clearCursor(); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_c->surfaceRelease(e); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { m_c->surfaceDoubleClick(e); }
    void contextMenuEvent(QContextMenuEvent *e) override { m_c->contextMenu(e->pos(), e->globalPos()); }
    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (e->mimeData()->hasFormat(QStringLiteral(SGAB_WIDGET_MIME))) e->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent *e) override
    {
        m_c->trackCursor(e->pos());
        if (e->mimeData()->hasFormat(QStringLiteral(SGAB_WIDGET_MIME))) e->acceptProposedAction();
    }
    void dropEvent(QDropEvent *e) override
    {
        QString type = QString::fromUtf8(e->mimeData()->data(QStringLiteral(SGAB_WIDGET_MIME)));
        if (type.isEmpty()) return;
        e->acceptProposedAction();
        m_c->addWidget(type, e->pos());
        m_c->setFocus();
    }
private:
    DesignerCanvas *m_c;
};

class SelectionOverlay : public QWidget {
public:
    explicit SelectionOverlay(DesignerCanvas *c, QWidget *parent) : QWidget(parent), m_c(c)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        FormModel *f = m_c->form();
        if (!f) return;
        // hidden widgets and invisible components are hatched so they are easy to spot
        foreach (const WidgetItem &it, f->widgets) {
            if (!it.prop("visible", true).toBool() || it.type == QLatin1String("Timer")) {
                p.fillRect(it.geometry, QBrush(QColor(120, 120, 120, 60), Qt::BDiagPattern));
                p.setPen(QPen(QColor(120, 120, 120), 1, Qt::DashLine));
                p.drawRect(it.geometry.adjusted(0, 0, -1, -1));
            }
        }
        const QColor accent = Theme::color(QStringLiteral("accent"));
        if (m_c->m_rulers) paintGuides(p);
        p.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < m_c->m_selection.size(); ++i) {
            int idx = f->indexOf(m_c->m_selection.at(i));
            if (idx < 0) continue;
            const WidgetItem &it = f->widgets.at(idx);
            QRect r = it.geometry;
            p.setPen(QPen(accent, 1, i == 0 ? Qt::SolidLine : Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(-1, -1, 0, 0));
            for (int h = 0; h < 8; ++h) {
                QRect hr = DesignerCanvas::handleRect(r, h);
                p.setBrush(QColor(Qt::white));
                p.setPen(QPen(accent, i == 0 ? 1.6 : 1));
                p.drawRoundedRect(QRectF(hr).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
            }
            if (i == 0) {
                QString tag = QStringLiteral("%1  %2,%3  %4x%5")
                                  .arg(it.name, m_c->lengthText(r.x()), m_c->lengthText(r.y()), m_c->lengthText(r.width()), m_c->lengthText(r.height()));
                if (m_c->m_unit != RulerUnit::Pixels) tag += ' ' + RulerUnit::symbol(m_c->m_unit);
                QFont fnt = font();
                fnt.setPointSizeF(qMax(7.0, fnt.pointSizeF() - 1));
                p.setFont(fnt);
                QFontMetrics fm(fnt);
                QRect tr(r.left(), r.top() - fm.height() - 4, fm.boundingRect(tag).width() + 10, fm.height() + 2);
                if (tr.top() < 0) tr.moveTop(r.bottom() + 4);
                tr.adjust(0, -1, 4, 1);
                p.setPen(Qt::NoPen);
                p.setBrush(accent);
                p.drawRoundedRect(QRectF(tr), 4, 4);
                p.setPen(Qt::white);
                p.drawText(tr, Qt::AlignCenter, tag);
            }
        }
        if (m_c->m_mode == DesignerCanvas::Rubber) {
            p.setPen(QPen(accent, 1, Qt::DashLine));
            p.setBrush(QColor(0x2F, 0x6B, 0xED, 30));
            p.drawRect(m_c->m_rubber.normalized());
        }
        if (!m_c->m_measure.isNull()) paintMeasure(p);
    }
private:
    // a label that stays inside the form
    void paintTag(QPainter &p, const QPoint &at, const QString &text, const QColor &color)
    {
        const QFontMetrics fm(p.font());
        QRect r(at, QSize(fm.boundingRect(text).width() + 14, fm.height() + 4));
        r.moveLeft(qMax(0, qMin(r.left(), width() - r.width())));
        r.moveTop(qMax(0, qMin(r.top(), height() - r.height())));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(r), 4, 4);
        p.setPen(Qt::white);
        p.drawText(r, Qt::AlignCenter, text);
    }
    void paintGuides(QPainter &p)
    {
        const QColor color = DesignerCanvas::guideColor();
        foreach (int x, m_c->guides(Qt::Horizontal)) p.fillRect(x, 0, 1, height(), color);
        foreach (int y, m_c->guides(Qt::Vertical)) p.fillRect(0, y, width(), 1, color);
        if (m_c->m_mode != DesignerCanvas::GuideDrag || m_c->m_guideIndex < 0) return;
        const bool vertical = m_c->m_guideRuler == Qt::Horizontal;
        const int g = m_c->guides(m_c->m_guideRuler).value(m_c->m_guideIndex);
        paintTag(p, vertical ? QPoint(g + 6, m_c->m_cursor.y() + 12) : QPoint(m_c->m_cursor.x() + 12, g + 6),
                 QStringLiteral("%1 %2 %3").arg(vertical ? QStringLiteral("X") : QStringLiteral("Y"), m_c->lengthText(g),
                                                RulerUnit::symbol(m_c->m_unit)), color);
    }
    void paintMeasure(QPainter &p)
    {
        const QLineF l = m_c->m_measure;
        const QColor color = Theme::lightColor(QStringLiteral("danger"));
        const double w = qAbs(l.dx()), h = qAbs(l.dy());
        // the two sides of the triangle: horizontal and vertical distance
        p.setPen(QPen(color, 1, Qt::DashLine));
        p.drawLine(l.p1(), QPointF(l.x2(), l.y1()));
        p.drawLine(QPointF(l.x2(), l.y1()), l.p2());
        p.setPen(QPen(color, 1.6));
        p.drawLine(l);
        p.setBrush(QColor(Qt::white));
        p.drawEllipse(l.p1(), 3, 3);
        p.drawEllipse(l.p2(), 3, 3);
        const RulerUnit::Unit unit = m_c->m_unit;
        const QString diagonal = QString::number(RulerUnit::fromPixels(l.length(), unit), 'f', qMax(1, RulerUnit::decimals(unit)));
        const QString angle = QString::number(std::atan2(h, w) * 180.0 / 3.14159265358979, 'f', 1) + QChar(0xB0);
        paintTag(p, QPoint(int(l.x2()) + 10, int(l.y2()) + 10),
                 DesignerCanvas::tr("Width %1   Height %2   Diagonal %3 %4   %5")
                     .arg(m_c->lengthText(w), m_c->lengthText(h), diagonal, RulerUnit::symbol(unit), angle), color);
    }
    DesignerCanvas *m_c;
};

QRect DesignerPage::grip() const
{
    QRect s = m_c->m_surface->geometry();
    return QRect(s.right() - 2, s.bottom() - 2, 10, 10);
}

void DesignerPage::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRect s = m_c->m_surface->geometry();
    // dotted canvas, soft layered shadow under the form, and a caption chip
    QColor dot = Theme::color(QStringLiteral("muted"));
    dot.setAlpha(Theme::isDark() ? 38 : 46);
    p.setPen(QPen(dot, 1.4, Qt::SolidLine, Qt::RoundCap));
    for (int x = 12; x < width(); x += 20)
        for (int y = 12; y < height(); y += 20) p.drawPoint(x, y);
    p.setPen(Qt::NoPen);
    for (int i = 10; i >= 1; --i) {
        p.setBrush(QColor(15, 23, 42, Theme::isDark() ? 22 / i + 4 : 14 / i + 2));
        p.drawRoundedRect(QRectF(s).adjusted(-i * 0.8, -i * 0.4 + 2, i * 0.8, i * 1.1 + 2), 4 + i, 4 + i);
    }
    FormModel *f = m_c->form();
    if (f) {
        QFont bf = font();
        bf.setBold(true);
        QFontMetrics bfm(bf), fm(font());
        const QString name = f->title.isEmpty() || f->title == f->name ? f->name : QStringLiteral("%1  ·  %2").arg(f->name, f->title);
        QString size = QStringLiteral("%1 × %2").arg(m_c->lengthText(f->width), m_c->lengthText(f->height));
        if (m_c->m_unit != RulerUnit::Pixels) size += ' ' + RulerUnit::symbol(m_c->m_unit);
        int w = bfm.boundingRect(name).width() + fm.boundingRect(size).width() + 34;
        QRectF chip(s.left(), 3, w, kMargin - 7);
        p.setBrush(Theme::color(QStringLiteral("surface")));
        p.setPen(QPen(Theme::color(QStringLiteral("border")), 1));
        p.drawRoundedRect(chip, chip.height() / 2, chip.height() / 2);
        p.setFont(bf);
        p.setPen(Theme::color(QStringLiteral("text")));
        p.drawText(chip.adjusted(11, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, name);
        p.setFont(font());
        p.setPen(Theme::color(QStringLiteral("muted")));
        p.drawText(chip.adjusted(0, 0, -11, 0), Qt::AlignRight | Qt::AlignVCenter, size);
    }
    p.setBrush(Theme::color(QStringLiteral("accent")));
    p.setPen(QPen(Qt::white, 1.5));
    p.drawRoundedRect(QRectF(grip()).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
}

void DesignerPage::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && grip().adjusted(-3, -3, 3, 3).contains(e->pos())) {
        m_c->m_mode = DesignerCanvas::FormResize;
        m_c->m_pressPos = e->pos();
        m_c->m_formStartSize = m_c->m_surface->size();
        return;
    }
    // click on the empty page clears the selection
    m_c->setSelection(QStringList());
    m_c->setFocus();
}

void DesignerPage::mouseMoveEvent(QMouseEvent *e)
{
    m_c->trackCursor(e->pos() - m_c->m_surface->pos());
    if (m_c->m_mode == DesignerCanvas::FormResize) {
        FormModel *f = m_c->form();
        if (!f) return;
        QPoint d = e->pos() - m_c->m_pressPos;
        f->width = qMax(160, m_c->snap(m_c->m_formStartSize.width() + d.x()));
        f->height = qMax(120, m_c->snap(m_c->m_formStartSize.height() + d.y()));
        m_c->syncGeometry();
        m_c->m_dirty = true;
        emit m_c->formResized();
        return;
    }
    setCursor(grip().adjusted(-3, -3, 3, 3).contains(e->pos()) ? Qt::SizeFDiagCursor : Qt::ArrowCursor);
}

void DesignerPage::mouseReleaseEvent(QMouseEvent *)
{
    if (m_c->m_mode == DesignerCanvas::FormResize) {
        m_c->m_mode = DesignerCanvas::None;
        if (m_c->m_dirty) { m_c->m_dirty = false; emit m_c->changed(); }
    }
}

// ---------------------------------------------------------------- canvas

DesignerCanvas::DesignerCanvas(Project *project, const QString &formName, Database *db, QWidget *parent)
    : QScrollArea(parent), m_project(project), m_formName(formName), m_db(db)
{
    setFocusPolicy(Qt::StrongFocus);
    setWidgetResizable(false);
    setFrameShape(QFrame::NoFrame);
    m_page = new DesignerPage(this);
    m_surface = new FormSurface(this, m_page);
    m_surface->move(kMargin, kMargin);
    m_overlay = new SelectionOverlay(this, m_surface);
    setWidget(m_page);
    m_rulerTop = new DesignerRuler(Qt::Horizontal, this);
    m_rulerLeft = new DesignerRuler(Qt::Vertical, this);
    m_rulerCorner = new QToolButton(this);
    m_rulerCorner->setObjectName(QStringLiteral("rulerCorner"));
    m_rulerCorner->setFocusPolicy(Qt::NoFocus);
    m_rulerCorner->setText(RulerUnit::symbol(m_unit));
    m_rulerCorner->setToolTip(tr("Ruler units, guides and measuring"));
    m_rulerCorner->setStyleSheet(QStringLiteral("QToolButton { padding: 0; margin: 0; border: none; font-size: 10px; }"));
    connect(m_rulerCorner, &QToolButton::clicked, this, [this]() {
        QMenu menu(this);
        fillRulerMenu(&menu);
        menu.exec(m_rulerCorner->mapToGlobal(QPoint(0, m_rulerCorner->height())));
    });
    connect(Theme::instance(), &Theme::changed, this, [this]() { updateRulers(); });
    layoutRulers();
    if (m_db) m_binder = new DataBinder(m_db, true, this);
    rebuild();
}

DesignerCanvas::~DesignerCanvas()
{
    if (m_binder) m_binder->unbindAll();
}

FormModel *DesignerCanvas::form() const
{
    return m_project ? m_project->form(m_formName) : 0;
}

static void makeInert(QWidget *w)
{
    w->setAttribute(Qt::WA_TransparentForMouseEvents);
    w->setFocusPolicy(Qt::NoFocus);
    foreach (QObject *o, w->children())
        if (o->isWidgetType()) makeInert(static_cast<QWidget *>(o));
}

QWidget *DesignerCanvas::createPreview(const WidgetItem &item)
{
    QWidget *w = WidgetFactory::create(item, m_surface, true);
    if (m_binder) m_binder->bind(w, item);
    makeInert(w);
    w->show();
    return w;
}

void DesignerCanvas::rebuild()
{
    if (m_binder) m_binder->unbindAll();
    foreach (const QPointer<QWidget> &w, m_previews) if (w) delete w.data();
    m_previews.clear();
    FormModel *f = form();
    if (f) foreach (const WidgetItem &it, f->widgets) m_previews.insert(it.id, createPreview(it));
    QStringList keep;
    foreach (const QString &id, m_selection) if (f && f->indexOf(id) >= 0) keep << id;
    m_selection = keep;
    syncGeometry();
    restack();
}

void DesignerCanvas::refreshItem(const QString &id)
{
    FormModel *f = form();
    if (!f) return;
    int idx = f->indexOf(id);
    QPointer<QWidget> old = m_previews.value(id);
    if (old) {
        if (m_binder) m_binder->unbind(old.data());
        delete old.data();
    }
    m_previews.remove(id);
    if (idx >= 0) m_previews.insert(id, createPreview(f->widgets.at(idx)));
    restack();
    m_surface->update();
    m_overlay->update();
}

void DesignerCanvas::refreshData()
{
    // Rebinding picks up tables created after the canvas was built (e.g. by an import).
    rebuild();
}

void DesignerCanvas::syncGeometry()
{
    FormModel *f = form();
    if (!f) return;
    m_surface->resize(f->width, f->height);
    m_overlay->setGeometry(0, 0, f->width, f->height);
    m_page->resize(f->width + 2 * kMargin + 16, f->height + 2 * kMargin + 16);
    foreach (const WidgetItem &it, f->widgets) {
        QWidget *w = m_previews.value(it.id);
        if (w && w->geometry() != it.geometry) w->setGeometry(it.geometry);
    }
    m_page->update();
    m_surface->update();
    m_overlay->update();
    updateRulers();
}

void DesignerCanvas::restack()
{
    FormModel *f = form();
    if (!f) return;
    foreach (const WidgetItem &it, f->widgets) if (QWidget *w = m_previews.value(it.id)) w->raise();
    m_overlay->raise();
}

QList<WidgetItem *> DesignerCanvas::selectedItems() const
{
    QList<WidgetItem *> l;
    FormModel *f = form();
    if (!f) return l;
    foreach (const QString &id, m_selection) if (WidgetItem *it = f->find(id)) l << it;
    return l;
}

void DesignerCanvas::setSelection(const QStringList &ids)
{
    if (ids == m_selection) return;
    m_selection = ids;
    m_overlay->update();
    updateRulers();
    if (!ids.isEmpty()) {
        FormModel *f = form();
        int idx = f ? f->indexOf(ids.first()) : -1;
        if (idx >= 0) ensureVisible(f->widgets.at(idx).geometry.center().x() + kMargin, f->widgets.at(idx).geometry.center().y() + kMargin,
                                    f->widgets.at(idx).geometry.width() / 2 + 30, f->widgets.at(idx).geometry.height() / 2 + 30);
    }
    emit selectionChanged();
}

void DesignerCanvas::selectByName(const QString &name)
{
    FormModel *f = form();
    if (!f) return;
    foreach (const WidgetItem &it, f->widgets)
        if (it.name.compare(name, Qt::CaseInsensitive) == 0) { setSelection(QStringList() << it.id); return; }
}

void DesignerCanvas::selectAll()
{
    FormModel *f = form();
    if (!f) return;
    QStringList ids;
    foreach (const WidgetItem &it, f->widgets) ids << it.id;
    setSelection(ids);
}

int DesignerCanvas::snap(int v) const
{
    if (!m_snap) return v;
    return qRound(double(v) / m_gridSize) * m_gridSize;
}

void DesignerCanvas::setGridVisible(bool v)
{
    m_grid = v;
    m_surface->update();
}

QRect DesignerCanvas::handleRect(const QRect &r, int h)
{
    const int s = 6;
    int x = 0, y = 0;
    switch (h) {
    case 0: x = r.left(); y = r.top(); break;                 // top-left
    case 1: x = r.center().x(); y = r.top(); break;           // top
    case 2: x = r.right(); y = r.top(); break;                // top-right
    case 3: x = r.right(); y = r.center().y(); break;         // right
    case 4: x = r.right(); y = r.bottom(); break;             // bottom-right
    case 5: x = r.center().x(); y = r.bottom(); break;        // bottom
    case 6: x = r.left(); y = r.bottom(); break;              // bottom-left
    default: x = r.left(); y = r.center().y(); break;         // left
    }
    return QRect(x - s / 2, y - s / 2, s, s);
}

int DesignerCanvas::handleAt(const QPoint &pos) const
{
    QList<WidgetItem *> sel = selectedItems();
    if (sel.isEmpty()) return -1;
    for (int h = 0; h < 8; ++h)
        if (handleRect(sel.first()->geometry, h).adjusted(-3, -3, 3, 3).contains(pos)) return h;
    return -1;
}

WidgetItem *DesignerCanvas::itemAt(const QPoint &pos) const
{
    FormModel *f = form();
    if (!f) return 0;
    for (int i = f->widgets.size() - 1; i >= 0; --i)
        if (f->widgets.at(i).geometry.contains(pos)) return &f->widgets[i];
    return 0;
}

void DesignerCanvas::setItemGeometry(WidgetItem *item, const QRect &r)
{
    item->geometry = r;
    if (QWidget *w = m_previews.value(item->id)) w->setGeometry(r);
    updateRulers();
}

void DesignerCanvas::surfacePress(QMouseEvent *e)
{
    setFocus();
    FormModel *f = form();
    if (!f) return;
    m_pressPos = e->pos();
    m_dirty = false;
    if (m_measuring && e->button() == Qt::LeftButton) {
        m_mode = Measuring;
        const QPoint start = measurePoint(e->pos(), e->modifiers() & ~Qt::ShiftModifier);
        m_measure = QLineF(start, start);
        m_overlay->update();
        updateRulers();
        return;
    }
    if (e->button() == Qt::RightButton) {
        WidgetItem *it = itemAt(e->pos());
        if (it && !m_selection.contains(it->id)) setSelection(QStringList() << it->id);
        if (!it) setSelection(QStringList());
        return;   // context menu follows
    }
    if (e->button() != Qt::LeftButton) return;
    const bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);

    int h = m_selection.size() == 1 ? handleAt(e->pos()) : -1;
    if (h >= 0) {
        m_mode = Resizing;
        m_handle = h;
        m_startGeom.clear();
        WidgetItem *it = selectedItems().first();
        m_startGeom.insert(it->id, it->geometry);
        return;
    }
    WidgetItem *it = itemAt(e->pos());
    if (it) {
        QStringList sel = m_selection;
        if (ctrl) {
            if (sel.contains(it->id)) sel.removeAll(it->id);
            else sel << it->id;
            setSelection(sel);
            if (!sel.contains(it->id)) return;
        } else if (!sel.contains(it->id)) {
            setSelection(QStringList() << it->id);
        } else if (sel.first() != it->id) {
            sel.removeAll(it->id);
            sel.prepend(it->id);   // the clicked item becomes the primary (alignment reference)
            setSelection(sel);
        }
        m_mode = Moving;
        m_startGeom.clear();
        foreach (WidgetItem *s, selectedItems()) {
            m_startGeom.insert(s->id, s->geometry);
            // moving a group box / panel carries the widgets placed on it
            if (isContainer(s->type)) {
                foreach (const WidgetItem &o, f->widgets)
                    if (o.id != s->id && s->geometry.contains(o.geometry) && f->indexOf(o.id) > f->indexOf(s->id))
                        m_startGeom.insert(o.id, o.geometry);
            }
        }
        return;
    }
    // a guide can be picked up wherever no widget lies on it
    if (m_rulers) {
        foreach (Qt::Orientation o, QList<Qt::Orientation>() << Qt::Horizontal << Qt::Vertical) {
            const int g = guideAt(o, o == Qt::Horizontal ? e->pos().x() : e->pos().y(), 3);
            if (g >= 0) { beginGuideDrag(o, g); return; }
        }
    }
    m_mode = Rubber;
    m_rubber = QRect(e->pos(), QSize(1, 1));
    m_rubberBase = ctrl ? m_selection : QStringList();
    if (!ctrl) setSelection(QStringList());
}

void DesignerCanvas::surfaceMove(QMouseEvent *e)
{
    FormModel *f = form();
    if (!f) return;
    if (m_mode == GuideDrag) { dragGuide(e->pos(), e->modifiers()); return; }
    if (m_mode == Measuring) {
        m_measure.setP2(measurePoint(e->pos(), e->modifiers()));
        m_overlay->update();
        updateRulers();
        return;
    }
    if (m_mode == None && m_measuring) { m_surface->setCursor(Qt::CrossCursor); return; }
    if (m_mode == None) {
        int h = m_selection.size() == 1 ? handleAt(e->pos()) : -1;
        static const Qt::CursorShape shapes[8] = { Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
                                                    Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor };
        if (h >= 0) m_surface->setCursor(shapes[h]);
        else if (itemAt(e->pos())) m_surface->setCursor(Qt::SizeAllCursor);
        else if (m_rulers && guideAt(Qt::Horizontal, e->pos().x(), 3) >= 0) m_surface->setCursor(Qt::SplitHCursor);
        else if (m_rulers && guideAt(Qt::Vertical, e->pos().y(), 3) >= 0) m_surface->setCursor(Qt::SplitVCursor);
        else m_surface->setCursor(Qt::ArrowCursor);
        return;
    }
    QPoint d = e->pos() - m_pressPos;
    if (m_mode == Moving) {
        if (!m_dirty && d.manhattanLength() < QApplication::startDragDistance()) return;
        WidgetItem *primary = selectedItems().value(0);
        if (!primary) return;
        QRect pg = m_startGeom.value(primary->id);
        int nx = (e->modifiers() & Qt::AltModifier) ? pg.x() + d.x() : snap(pg.x() + d.x());
        int ny = (e->modifiers() & Qt::AltModifier) ? pg.y() + d.y() : snap(pg.y() + d.y());
        if (!(e->modifiers() & Qt::AltModifier)) {
            // the left, center or right (top, middle, bottom) of the widget sticks to a guide
            const QRect raw = pg.translated(d);
            int off = 0;
            if (guideOffset(Qt::Horizontal, QList<int>() << raw.x() << raw.x() + raw.width() << raw.x() + raw.width() / 2, &off)) nx = raw.x() + off;
            if (guideOffset(Qt::Vertical, QList<int>() << raw.y() << raw.y() + raw.height() << raw.y() + raw.height() / 2, &off)) ny = raw.y() + off;
        }
        int dx = nx - pg.x(), dy = ny - pg.y();
        for (QHash<QString, QRect>::const_iterator it = m_startGeom.constBegin(); it != m_startGeom.constEnd(); ++it)
            if (WidgetItem *w = f->find(it.key())) setItemGeometry(w, it.value().translated(dx, dy));
        m_dirty = true;
    } else if (m_mode == Resizing) {
        WidgetItem *it = selectedItems().value(0);
        if (!it) return;
        QRect r = m_startGeom.value(it->id);
        int l = r.left(), t = r.top(), rr = r.left() + r.width(), b = r.top() + r.height();
        const bool free = e->modifiers() & Qt::AltModifier;
        auto SX = [&](int v) { return free ? v : snapEdge(Qt::Horizontal, v); };
        auto SY = [&](int v) { return free ? v : snapEdge(Qt::Vertical, v); };
        if (m_handle == 0 || m_handle == 6 || m_handle == 7) l = SX(r.left() + d.x());
        if (m_handle == 2 || m_handle == 3 || m_handle == 4) rr = SX(r.left() + r.width() + d.x());
        if (m_handle == 0 || m_handle == 1 || m_handle == 2) t = SY(r.top() + d.y());
        if (m_handle == 4 || m_handle == 5 || m_handle == 6) b = SY(r.top() + r.height() + d.y());
        const int minSize = 8;
        if (rr - l < minSize) { if (m_handle == 0 || m_handle == 6 || m_handle == 7) l = rr - minSize; else rr = l + minSize; }
        if (b - t < minSize) { if (m_handle <= 2) t = b - minSize; else b = t + minSize; }
        setItemGeometry(it, QRect(l, t, rr - l, b - t));
        m_dirty = true;
    } else if (m_mode == Rubber) {
        m_rubber = QRect(m_pressPos, e->pos()).normalized();
        QStringList sel = m_rubberBase;
        foreach (const WidgetItem &it, f->widgets)
            if (m_rubber.intersects(it.geometry) && !sel.contains(it.id)) sel << it.id;
        m_selection = sel;
        updateRulers();
        emit selectionChanged();
    }
    m_overlay->update();
    if (m_mode == Moving || m_mode == Resizing) emit geometryChanging();
}

void DesignerCanvas::surfaceRelease(QMouseEvent *)
{
    if (m_mode == GuideDrag) { endGuideDrag(); return; }
    Mode m = m_mode;
    m_mode = None;
    if (m == Measuring && m_measure.p1() == m_measure.p2()) { m_measure = QLineF(); updateRulers(); }
    m_overlay->update();
    if ((m == Moving || m == Resizing) && m_dirty) {
        m_dirty = false;
        emit changed();
    }
}

void DesignerCanvas::surfaceDoubleClick(QMouseEvent *e)
{
    if (m_measuring) return;
    WidgetItem *it = itemAt(e->pos());
    if (!it) {
        FormModel *f = form();
        if (f) emit editHandlerRequested(f->name, QStringLiteral("load"));
        return;
    }
    const WidgetType *t = WidgetRegistry::instance().type(it->type);
    if (!t || t->events.isEmpty()) return;
    QString ev = t->events.contains(QStringLiteral("clicked")) ? QStringLiteral("clicked") : t->events.first();
    emit editHandlerRequested(it->name, ev);
}

QString DesignerCanvas::addWidget(const QString &type, const QPoint &posIn)
{
    FormModel *f = form();
    const WidgetType *t = WidgetRegistry::instance().type(type);
    if (!f || !t) return QString();
    WidgetItem item;
    item.id = Project::newId();
    item.type = type;
    item.name = m_project->uniqueWidgetName(type);
    item.props = t->defaults();
    QPoint pos = posIn;
    if (pos.x() < 0) {
        // place below the lowest widget in the visible area, or cascade
        int y = 16;
        foreach (const WidgetItem &w, f->widgets) y = qMax(y, w.geometry.bottom() + 12);
        if (y + t->defaultSize.height() > f->height) y = 16 + 12 * (f->widgets.size() % 10);
        pos = QPoint(16 + (y > f->height - 40 ? 12 * (f->widgets.size() % 10) : 0), y);
    }
    item.geometry = QRect(QPoint(snap(pos.x()), snap(pos.y())), t->defaultSize);
    if (item.geometry.right() > f->width) item.geometry.moveRight(f->width - 8);
    if (item.geometry.bottom() > f->height) item.geometry.moveBottom(f->height - 8);
    if (item.geometry.left() < 0) item.geometry.moveLeft(0);
    if (item.geometry.top() < 0) item.geometry.moveTop(0);
    if (item.props.contains(QStringLiteral("text")) && item.props.value(QStringLiteral("text")).toString() == t->displayName)
        item.props.insert(QStringLiteral("text"), item.name);
    if (isContainer(type)) f->widgets.prepend(item);
    else f->widgets << item;
    m_previews.insert(item.id, createPreview(item));
    restack();
    setSelection(QStringList() << item.id);
    emit changed();
    return item.id;
}

void DesignerCanvas::deleteSelection()
{
    FormModel *f = form();
    if (!f || m_selection.isEmpty()) return;
    foreach (const QString &id, m_selection) {
        int idx = f->indexOf(id);
        if (idx >= 0) f->widgets.removeAt(idx);
        QPointer<QWidget> w = m_previews.take(id);
        if (w) { if (m_binder) m_binder->unbind(w.data()); delete w.data(); }
    }
    m_selection.clear();
    m_overlay->update();
    updateRulers();
    emit selectionChanged();
    emit changed();
}

void DesignerCanvas::copySelection()
{
    QJsonArray arr;
    foreach (WidgetItem *it, selectedItems()) arr.append(it->toJson());
    if (arr.isEmpty()) return;
    QMimeData *mime = new QMimeData;
    QByteArray json = QJsonDocument(arr).toJson(QJsonDocument::Compact);
    mime->setData(QLatin1String(kClipMime), json);
    mime->setText(QString::fromUtf8(json));
    QApplication::clipboard()->setMimeData(mime);
}

void DesignerCanvas::cutSelection()
{
    copySelection();
    deleteSelection();
}

bool DesignerCanvas::clipboardHasWidgets()
{
    const QMimeData *m = QApplication::clipboard()->mimeData();
    return m && m->hasFormat(QLatin1String(kClipMime));
}

void DesignerCanvas::pasteItems(const QList<WidgetItem> &items, int offset)
{
    FormModel *f = form();
    if (!f || items.isEmpty()) return;
    QStringList ids;
    foreach (WidgetItem it, items) {
        it.id = Project::newId();
        bool taken = false;
        foreach (const QString &n, m_project->widgetNames()) if (n.compare(it.name, Qt::CaseInsensitive) == 0) taken = true;
        if (taken || it.name.isEmpty()) it.name = m_project->uniqueWidgetName(it.type);
        it.geometry.translate(offset, offset);
        if (it.props.contains(QStringLiteral("text")) && items.size() == 1 && it.props.value(QStringLiteral("text")).toString().isEmpty())
            it.props.insert(QStringLiteral("text"), it.name);
        if (isContainer(it.type)) f->widgets.prepend(it);
        else f->widgets << it;
        m_previews.insert(it.id, createPreview(it));
        ids << it.id;
    }
    restack();
    setSelection(ids);
    emit changed();
}

void DesignerCanvas::paste()
{
    const QMimeData *m = QApplication::clipboard()->mimeData();
    if (!m || !m->hasFormat(QLatin1String(kClipMime))) return;
    QJsonArray arr = QJsonDocument::fromJson(m->data(QLatin1String(kClipMime))).array();
    QList<WidgetItem> items;
    foreach (const QJsonValue &v, arr) items << WidgetItem::fromJson(v.toObject());
    pasteItems(items, 2 * m_gridSize);
}

void DesignerCanvas::duplicate()
{
    QList<WidgetItem> items;
    foreach (WidgetItem *it, selectedItems()) items << *it;
    pasteItems(items, 2 * m_gridSize);
}

void DesignerCanvas::align(AlignMode mode)
{
    QList<WidgetItem *> sel = selectedItems();
    if (sel.size() < 2 && mode != AlignHCenter && mode != AlignVCenter) return;
    FormModel *f = form();
    QRect ref = sel.first()->geometry;
    if (sel.size() == 1) ref = QRect(0, 0, f->width, f->height);   // center on the form
    if (mode == DistributeH || mode == DistributeV) {
        if (sel.size() < 3) return;
        QList<WidgetItem *> s = sel;
        if (mode == DistributeH) std::sort(s.begin(), s.end(), [](WidgetItem *a, WidgetItem *b) { return a->geometry.x() < b->geometry.x(); });
        else std::sort(s.begin(), s.end(), [](WidgetItem *a, WidgetItem *b) { return a->geometry.y() < b->geometry.y(); });
        int total = 0;
        foreach (WidgetItem *w, s) total += mode == DistributeH ? w->geometry.width() : w->geometry.height();
        int start = mode == DistributeH ? s.first()->geometry.left() : s.first()->geometry.top();
        int end = mode == DistributeH ? s.last()->geometry.left() + s.last()->geometry.width() : s.last()->geometry.top() + s.last()->geometry.height();
        double gap = double(end - start - total) / (s.size() - 1);
        double pos = start;
        foreach (WidgetItem *w, s) {
            QRect r = w->geometry;
            if (mode == DistributeH) { r.moveLeft(qRound(pos)); pos += r.width() + gap; }
            else { r.moveTop(qRound(pos)); pos += r.height() + gap; }
            setItemGeometry(w, r);
        }
    } else {
        for (int i = sel.size() == 1 ? 0 : 1; i < sel.size(); ++i) {
            QRect r = sel.at(i)->geometry;
            switch (mode) {
            case AlignLeft: r.moveLeft(ref.left()); break;
            case AlignRight: r.moveRight(ref.right()); break;
            case AlignTop: r.moveTop(ref.top()); break;
            case AlignBottom: r.moveBottom(ref.bottom()); break;
            case AlignHCenter: r.moveLeft(ref.center().x() - r.width() / 2); break;
            case AlignVCenter: r.moveTop(ref.center().y() - r.height() / 2); break;
            case SameWidth: r.setWidth(ref.width()); break;
            case SameHeight: r.setHeight(ref.height()); break;
            case SameSize: r.setSize(ref.size()); break;
            default: break;
            }
            setItemGeometry(sel.at(i), r);
        }
    }
    m_overlay->update();
    emit changed();
}

void DesignerCanvas::bringToFront()
{
    FormModel *f = form();
    if (!f || m_selection.isEmpty()) return;
    foreach (const QString &id, m_selection) {
        int idx = f->indexOf(id);
        if (idx >= 0) f->widgets.append(f->widgets.takeAt(idx));
    }
    restack();
    emit changed();
}

void DesignerCanvas::sendToBack()
{
    FormModel *f = form();
    if (!f || m_selection.isEmpty()) return;
    for (int i = m_selection.size() - 1; i >= 0; --i) {
        int idx = f->indexOf(m_selection.at(i));
        if (idx >= 0) f->widgets.prepend(f->widgets.takeAt(idx));
    }
    restack();
    emit changed();
}

void DesignerCanvas::nudge(int dx, int dy, bool resize)
{
    QList<WidgetItem *> sel = selectedItems();
    if (sel.isEmpty()) return;
    foreach (WidgetItem *it, sel) {
        QRect r = it->geometry;
        if (resize) { r.setWidth(qMax(8, r.width() + dx)); r.setHeight(qMax(8, r.height() + dy)); }
        else r.translate(dx, dy);
        setItemGeometry(it, r);
    }
    m_overlay->update();
    emit geometryChanging();
    emit changed();
}

void DesignerCanvas::keyPressEvent(QKeyEvent *e)
{
    int step = (e->modifiers() & Qt::ControlModifier) ? 1 : m_gridSize;
    bool resize = e->modifiers() & Qt::ShiftModifier;
    switch (e->key()) {
    case Qt::Key_Left: nudge(-step, 0, resize); return;
    case Qt::Key_Right: nudge(step, 0, resize); return;
    case Qt::Key_Up: nudge(0, -step, resize); return;
    case Qt::Key_Down: nudge(0, step, resize); return;
    case Qt::Key_Delete: case Qt::Key_Backspace: deleteSelection(); return;
    case Qt::Key_Escape:
        if (m_mode == GuideDrag) cancelGuideDrag();
        else if (m_measuring) setMeasuring(false);
        else setSelection(QStringList());
        return;
    case Qt::Key_Return: case Qt::Key_Enter: {
        QList<WidgetItem *> sel = selectedItems();
        if (sel.size() == 1) {
            const WidgetType *t = WidgetRegistry::instance().type(sel.first()->type);
            if (t && !t->events.isEmpty())
                emit editHandlerRequested(sel.first()->name, t->events.contains(QStringLiteral("clicked")) ? QStringLiteral("clicked") : t->events.first());
        }
        return;
    }
    default: break;
    }
    QScrollArea::keyPressEvent(e);
}

void DesignerCanvas::contextMenu(const QPoint &surfacePos, const QPoint &globalPos)
{
    Q_UNUSED(surfacePos);
    QMenu menu(this);
    QList<WidgetItem *> sel = selectedItems();
    if (sel.size() == 1) {
        const WidgetType *t = WidgetRegistry::instance().type(sel.first()->type);
        if (t && !t->events.isEmpty()) {
            QMenu *ev = menu.addMenu(tr("Go to event handler"));
            QString name = sel.first()->name;
            foreach (const QString &e, t->events)
                connect(ev->addAction(name + '_' + e), &QAction::triggered, this, [this, name, e]() { emit editHandlerRequested(name, e); });
            menu.addSeparator();
        }
    }
    if (!sel.isEmpty()) {
        connect(menu.addAction(tr("Cut")), &QAction::triggered, this, &DesignerCanvas::cutSelection);
        connect(menu.addAction(tr("Copy")), &QAction::triggered, this, &DesignerCanvas::copySelection);
    }
    QAction *pa = menu.addAction(tr("Paste"));
    pa->setEnabled(clipboardHasWidgets());
    connect(pa, &QAction::triggered, this, &DesignerCanvas::paste);
    if (!sel.isEmpty()) {
        connect(menu.addAction(tr("Duplicate")), &QAction::triggered, this, &DesignerCanvas::duplicate);
        connect(menu.addAction(tr("Delete")), &QAction::triggered, this, &DesignerCanvas::deleteSelection);
        menu.addSeparator();
        connect(menu.addAction(tr("Bring to front")), &QAction::triggered, this, &DesignerCanvas::bringToFront);
        connect(menu.addAction(tr("Send to back")), &QAction::triggered, this, &DesignerCanvas::sendToBack);
        QMenu *al = menu.addMenu(tr("Align"));
        struct { const char *text; AlignMode mode; int min; } aligns[] = {
            { "Left edges", AlignLeft, 2 }, { "Right edges", AlignRight, 2 }, { "Top edges", AlignTop, 2 }, { "Bottom edges", AlignBottom, 2 },
            { "Center horizontally", AlignHCenter, 1 }, { "Center vertically", AlignVCenter, 1 }, { "Same width", SameWidth, 2 },
            { "Same height", SameHeight, 2 }, { "Same size", SameSize, 2 }, { "Distribute horizontally", DistributeH, 3 },
            { "Distribute vertically", DistributeV, 3 } };
        for (unsigned i = 0; i < sizeof(aligns) / sizeof(aligns[0]); ++i) {
            QAction *a = al->addAction(tr(aligns[i].text));
            a->setEnabled(sel.size() >= aligns[i].min);
            AlignMode m = aligns[i].mode;
            connect(a, &QAction::triggered, this, [this, m]() { align(m); });
        }
    }
    menu.addSeparator();
    connect(menu.addAction(tr("Select all")), &QAction::triggered, this, &DesignerCanvas::selectAll);
    QAction *grid = menu.addAction(tr("Show grid"));
    grid->setCheckable(true);
    grid->setChecked(m_grid);
    connect(grid, &QAction::toggled, this, &DesignerCanvas::setGridVisible);
    if (m_rulers) fillRulerMenu(menu.addMenu(tr("Rulers and guides")));
    else connect(menu.addAction(tr("Show rulers")), &QAction::triggered, this, [this]() { setRulersVisible(true); });
    menu.exec(globalPos);
}

QImage DesignerCanvas::grabForm()
{
    QStringList sel = m_selection;
    m_selection.clear();
    bool g = m_grid;
    m_grid = false;
    m_overlay->hide();
    QImage img = m_surface->grab().toImage();
    m_overlay->show();
    m_grid = g;
    m_selection = sel;
    return img;
}

// ---------------------------------------------------------------- rulers, guides, measuring

void DesignerCanvas::layoutRulers()
{
    const int t = m_rulers ? int(DesignerRuler::Thickness) : 0;
    setViewportMargins(t, t, 0, 0);
    m_rulerTop->setVisible(m_rulers);
    m_rulerLeft->setVisible(m_rulers);
    m_rulerCorner->setVisible(m_rulers);
    m_rulerCorner->setGeometry(0, 0, t, t);
    m_rulerTop->setGeometry(t, 0, qMax(0, width() - t), t);
    m_rulerLeft->setGeometry(0, t, t, qMax(0, height() - t));
    updateRulers();
}

void DesignerCanvas::updateRulers()
{
    if (!m_rulers) return;
    m_rulerTop->update();
    m_rulerLeft->update();
}

void DesignerCanvas::resizeEvent(QResizeEvent *e)
{
    QScrollArea::resizeEvent(e);
    layoutRulers();
}

void DesignerCanvas::scrollContentsBy(int dx, int dy)
{
    QScrollArea::scrollContentsBy(dx, dy);
    updateRulers();
}

void DesignerCanvas::setRulersVisible(bool v)
{
    if (v == m_rulers) return;
    m_rulers = v;
    layoutRulers();
    m_overlay->update();
    emit rulersVisibleChanged(v);
}

void DesignerCanvas::setRulerUnit(RulerUnit::Unit u)
{
    if (u == m_unit) return;
    m_unit = u;
    m_rulerCorner->setText(RulerUnit::symbol(u));
    m_page->update();
    m_overlay->update();
    updateRulers();
    emit rulerUnitChanged(int(u));
}

void DesignerCanvas::setSnapToGuides(bool v)
{
    if (v == m_snapGuides) return;
    m_snapGuides = v;
    emit snapToGuidesChanged(v);
}

void DesignerCanvas::setMeasuring(bool v)
{
    if (v == m_measuring) return;
    m_measuring = v;
    m_measure = QLineF();
    if (m_mode == Measuring) m_mode = None;
    m_surface->setCursor(v ? Qt::CrossCursor : Qt::ArrowCursor);
    m_overlay->update();
    updateRulers();
    emit measuringChanged(v);
}

QString DesignerCanvas::lengthText(double px) const
{
    return RulerUnit::number(px, m_unit);
}

QPoint DesignerCanvas::toSurface(const QWidget *from, const QPoint &pos) const
{
    return m_surface->mapFromGlobal(from->mapToGlobal(pos));
}

int DesignerCanvas::rulerOrigin(Qt::Orientation ruler) const
{
    // the viewport and the ruler start at the same place
    const QPoint o = m_surface->mapTo(viewport(), QPoint(0, 0));
    return ruler == Qt::Horizontal ? o.x() : o.y();
}

bool DesignerCanvas::rulerSpan(Qt::Orientation ruler, int *from, int *to) const
{
    QRect r;
    if (m_measuring) {
        if (m_measure.isNull()) return false;
        const QPoint a = m_measure.p1().toPoint(), b = m_measure.p2().toPoint();
        r = QRect(qMin(a.x(), b.x()), qMin(a.y(), b.y()), qAbs(a.x() - b.x()), qAbs(a.y() - b.y()));
    } else {
        foreach (WidgetItem *it, selectedItems()) r = r.united(it->geometry);
        if (r.isEmpty()) return false;
    }
    *from = ruler == Qt::Horizontal ? r.x() : r.y();
    *to = *from + (ruler == Qt::Horizontal ? r.width() : r.height());
    return true;
}

bool DesignerCanvas::rulerCursor(Qt::Orientation ruler, int *pos) const
{
    *pos = ruler == Qt::Horizontal ? m_cursor.x() : m_cursor.y();
    return m_hasCursor;
}

void DesignerCanvas::trackCursor(const QPoint &surfacePos)
{
    m_cursor = surfacePos;
    m_hasCursor = true;
    updateRulers();
}

void DesignerCanvas::clearCursor()
{
    m_hasCursor = false;
    updateRulers();
}

QList<int> *DesignerCanvas::guideList(Qt::Orientation ruler) const
{
    FormModel *f = form();
    if (!f) return 0;
    return ruler == Qt::Horizontal ? &f->guidesX : &f->guidesY;
}

QList<int> DesignerCanvas::guides(Qt::Orientation ruler) const
{
    const QList<int> *l = guideList(ruler);
    return l ? *l : QList<int>();
}

int DesignerCanvas::guideAt(Qt::Orientation ruler, int pos, int tolerance) const
{
    const QList<int> l = guides(ruler);
    int best = -1;
    for (int i = 0; i < l.size(); ++i)
        if (qAbs(l.at(i) - pos) <= tolerance && (best < 0 || qAbs(l.at(i) - pos) < qAbs(l.at(best) - pos))) best = i;
    return best;
}

void DesignerCanvas::addGuide(Qt::Orientation ruler, int pos)
{
    FormModel *f = form();
    QList<int> *l = guideList(ruler);
    if (!l) return;
    pos = qBound(0, pos, ruler == Qt::Horizontal ? f->width : f->height);
    if (l->contains(pos)) return;
    *l << pos;
    m_overlay->update();
    updateRulers();
    emit changed();
}

void DesignerCanvas::removeGuide(Qt::Orientation ruler, int index)
{
    QList<int> *l = guideList(ruler);
    if (!l || index < 0 || index >= l->size()) return;
    l->removeAt(index);
    m_overlay->update();
    updateRulers();
    emit changed();
}

void DesignerCanvas::clearGuides()
{
    FormModel *f = form();
    if (!f || (f->guidesX.isEmpty() && f->guidesY.isEmpty())) return;
    f->guidesX.clear();
    f->guidesY.clear();
    m_overlay->update();
    updateRulers();
    emit changed();
}

void DesignerCanvas::beginGuideDrag(Qt::Orientation ruler, int index)
{
    m_mode = GuideDrag;
    m_guideRuler = ruler;
    m_guideIndex = index;
    m_guideGrabbed = index;
    m_guideStart = guides(ruler);
}

void DesignerCanvas::dragGuide(const QPoint &surfacePos, Qt::KeyboardModifiers mods)
{
    if (m_mode != GuideDrag) return;
    FormModel *f = form();
    QList<int> *l = guideList(m_guideRuler);
    if (!l) return;
    const bool horizontal = m_guideRuler == Qt::Horizontal;
    int pos = horizontal ? surfacePos.x() : surfacePos.y();
    if (mods & Qt::ShiftModifier) pos = RulerUnit::nearestTick(pos, m_unit);
    // outside the form, or back on the ruler it came from, there is no guide
    const bool onForm = pos >= 0 && pos <= (horizontal ? f->width : f->height) && pos + rulerOrigin(m_guideRuler) >= 0;
    *l = m_guideStart;
    if (m_guideGrabbed >= 0) l->removeAt(m_guideGrabbed);
    m_guideIndex = -1;
    if (onForm) {
        m_guideIndex = m_guideGrabbed >= 0 ? m_guideGrabbed : l->size();
        l->insert(m_guideIndex, pos);
    }
    m_overlay->update();
    updateRulers();
}

void DesignerCanvas::endGuideDrag()
{
    if (m_mode != GuideDrag) return;
    m_mode = None;
    QList<int> *l = guideList(m_guideRuler);
    // dropped exactly on another guide: one is enough
    if (l && m_guideIndex >= 0 && l->count(l->at(m_guideIndex)) > 1) l->removeAt(m_guideIndex);
    m_guideIndex = -1;
    m_overlay->update();
    updateRulers();
    if (l && *l != m_guideStart) emit changed();
}

void DesignerCanvas::cancelGuideDrag()
{
    if (QList<int> *l = guideList(m_guideRuler)) *l = m_guideStart;
    m_mode = None;
    m_guideIndex = -1;
    m_overlay->update();
    updateRulers();
}

void DesignerCanvas::askGuidePosition(Qt::Orientation ruler, int index, int pos)
{
    FormModel *f = form();
    QList<int> *l = guideList(ruler);
    if (!l) return;
    const bool horizontal = ruler == Qt::Horizontal;
    const int limit = horizontal ? f->width : f->height;
    const int start = index >= 0 ? l->at(index) : qBound(0, pos, limit);
    bool ok = false;
    const double v = QInputDialog::getDouble(this, index >= 0 ? tr("Move guide") : tr("Add guide"),
                                             (horizontal ? tr("Distance from the left edge (%1):") : tr("Distance from the top edge (%1):"))
                                                 .arg(RulerUnit::symbol(m_unit)),
                                             RulerUnit::fromPixels(start, m_unit), 0, RulerUnit::fromPixels(limit, m_unit),
                                             RulerUnit::decimals(m_unit), &ok);
    if (!ok) return;
    if (index < 0) { addGuide(ruler, RulerUnit::toPixels(v, m_unit)); return; }
    beginGuideDrag(ruler, index);
    (*l)[index] = qBound(0, RulerUnit::toPixels(v, m_unit), limit);
    endGuideDrag();
}

void DesignerCanvas::rulerMenu(Qt::Orientation ruler, int pos, const QPoint &globalPos)
{
    QMenu menu(this);
    const int index = guideAt(ruler, pos, 5);
    if (index >= 0) {
        connect(menu.addAction(tr("Move guide to...")), &QAction::triggered, this, [=]() { askGuidePosition(ruler, index, pos); });
        connect(menu.addAction(tr("Remove guide")), &QAction::triggered, this, [=]() { removeGuide(ruler, index); });
    } else {
        connect(menu.addAction(tr("Add guide here")), &QAction::triggered, this, [=]() { addGuide(ruler, pos); });
        connect(menu.addAction(tr("Add guide at...")), &QAction::triggered, this, [=]() { askGuidePosition(ruler, -1, pos); });
    }
    menu.addSeparator();
    fillRulerMenu(&menu);
    menu.exec(globalPos);
}

void DesignerCanvas::fillRulerMenu(QMenu *menu)
{
    foreach (RulerUnit::Unit u, RulerUnit::all()) {
        QAction *a = menu->addAction(RulerUnit::label(u));
        a->setCheckable(true);
        a->setChecked(u == m_unit);
        connect(a, &QAction::triggered, this, [this, u]() { setRulerUnit(u); });
    }
    menu->addSeparator();
    QAction *measure = menu->addAction(tr("Measure distances"));
    measure->setCheckable(true);
    measure->setChecked(m_measuring);
    connect(measure, &QAction::triggered, this, &DesignerCanvas::setMeasuring);
    QAction *snapTo = menu->addAction(tr("Snap to guides"));
    snapTo->setCheckable(true);
    snapTo->setChecked(m_snapGuides);
    connect(snapTo, &QAction::triggered, this, &DesignerCanvas::setSnapToGuides);
    QAction *clear = menu->addAction(tr("Remove all guides"));
    clear->setEnabled(!guides(Qt::Horizontal).isEmpty() || !guides(Qt::Vertical).isEmpty());
    connect(clear, &QAction::triggered, this, &DesignerCanvas::clearGuides);
    menu->addSeparator();
    connect(menu->addAction(tr("Hide rulers")), &QAction::triggered, this, [this]() { setRulersVisible(false); });
}

bool DesignerCanvas::guideOffset(Qt::Orientation ruler, const QList<int> &edges, int *offset) const
{
    if (!m_rulers || !m_snapGuides) return false;
    int best = kGuideSnap + 1;
    foreach (int g, guides(ruler))
        foreach (int edge, edges)
            if (qAbs(g - edge) < qAbs(best)) best = g - edge;
    if (qAbs(best) > kGuideSnap) return false;
    *offset = best;
    return true;
}

int DesignerCanvas::snapEdge(Qt::Orientation ruler, int v) const
{
    int off = 0;
    return guideOffset(ruler, QList<int>() << v, &off) ? v + off : snap(v);
}

QPoint DesignerCanvas::measurePoint(const QPoint &pos, Qt::KeyboardModifiers mods) const
{
    FormModel *f = form();
    if (!f) return pos;
    QPoint r = pos;
    if (!(mods & Qt::AltModifier)) {
        // stick to the edges of the form, of the widgets under the mouse and to the guides
        const int reach = 5;
        QList<int> xs = m_rulers ? f->guidesX : QList<int>(), ys = m_rulers ? f->guidesY : QList<int>();
        xs << 0 << f->width;
        ys << 0 << f->height;
        foreach (const WidgetItem &it, f->widgets) {
            const QRect g = it.geometry;
            if (!g.adjusted(-reach, -reach, reach, reach).contains(pos)) continue;
            xs << g.x() << g.x() + g.width();
            ys << g.y() << g.y() + g.height();
        }
        int dx = reach + 1, dy = reach + 1;
        foreach (int x, xs) if (qAbs(x - pos.x()) < qAbs(dx)) dx = x - pos.x();
        foreach (int y, ys) if (qAbs(y - pos.y()) < qAbs(dy)) dy = y - pos.y();
        if (qAbs(dx) <= reach) r.rx() += dx;
        if (qAbs(dy) <= reach) r.ry() += dy;
    }
    if (mods & Qt::ShiftModifier) {
        // straight: along the longer direction only
        const QPoint start = m_measure.p1().toPoint();
        if (qAbs(r.x() - start.x()) >= qAbs(r.y() - start.y())) r.setY(start.y());
        else r.setX(start.x());
    }
    return r;
}

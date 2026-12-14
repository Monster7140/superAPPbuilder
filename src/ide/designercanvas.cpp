#include "theme.h"
#include "designercanvas.h"
#include "databinder.h"
#include "database.h"
#include "widgetfactory.h"
#include "widgetregistry.h"
#include "widgetpalette.h"

#include <algorithm>
#include <QApplication>
#include <QClipboard>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QStyleOption>

static const char *kClipMime = "application/x-sgab-widgets";
static const int kMargin = 24;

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
    void mouseMoveEvent(QMouseEvent *e) override { m_c->surfaceMove(e); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_c->surfaceRelease(e); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { m_c->surfaceDoubleClick(e); }
    void contextMenuEvent(QContextMenuEvent *e) override { m_c->contextMenu(e->pos(), e->globalPos()); }
    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (e->mimeData()->hasFormat(QStringLiteral(SGAB_WIDGET_MIME))) e->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent *e) override
    {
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
                QString tag = QStringLiteral("%1  %2,%3  %4x%5").arg(it.name).arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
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
    }
private:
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
        const QString size = QStringLiteral("%1 × %2").arg(f->width).arg(f->height);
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
}

void DesignerCanvas::surfacePress(QMouseEvent *e)
{
    setFocus();
    FormModel *f = form();
    if (!f) return;
    m_pressPos = e->pos();
    m_dirty = false;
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
    m_mode = Rubber;
    m_rubber = QRect(e->pos(), QSize(1, 1));
    m_rubberBase = ctrl ? m_selection : QStringList();
    if (!ctrl) setSelection(QStringList());
}

void DesignerCanvas::surfaceMove(QMouseEvent *e)
{
    FormModel *f = form();
    if (!f) return;
    if (m_mode == None) {
        int h = m_selection.size() == 1 ? handleAt(e->pos()) : -1;
        static const Qt::CursorShape shapes[8] = { Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
                                                    Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor };
        if (h >= 0) m_surface->setCursor(shapes[h]);
        else if (itemAt(e->pos())) m_surface->setCursor(Qt::SizeAllCursor);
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
        auto S = [&](int v) { return free ? v : snap(v); };
        if (m_handle == 0 || m_handle == 6 || m_handle == 7) l = S(r.left() + d.x());
        if (m_handle == 2 || m_handle == 3 || m_handle == 4) rr = S(r.left() + r.width() + d.x());
        if (m_handle == 0 || m_handle == 1 || m_handle == 2) t = S(r.top() + d.y());
        if (m_handle == 4 || m_handle == 5 || m_handle == 6) b = S(r.top() + r.height() + d.y());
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
        emit selectionChanged();
    }
    m_overlay->update();
    if (m_mode == Moving || m_mode == Resizing) emit geometryChanging();
}

void DesignerCanvas::surfaceRelease(QMouseEvent *)
{
    Mode m = m_mode;
    m_mode = None;
    m_overlay->update();
    if ((m == Moving || m == Resizing) && m_dirty) {
        m_dirty = false;
        emit changed();
    }
}

void DesignerCanvas::surfaceDoubleClick(QMouseEvent *e)
{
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
    case Qt::Key_Escape: setSelection(QStringList()); return;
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

#include "theme.h"
#include "widgetpalette.h"
#include "widgetregistry.h"
#include "iconset.h"

#include <QAction>

#include <QDrag>
#include <QHeaderView>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QVBoxLayout>

PaletteTree::PaletteTree(QWidget *parent) : QTreeWidget(parent)
{
    setObjectName(QStringLiteral("palette"));
    setHeaderHidden(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setIconSize(QSize(24, 24));
    setIndentation(0);
    setRootIsDecorated(false);
    setAnimated(true);
    setUniformRowHeights(false);
    setFrameShape(QFrame::NoFrame);
    setExpandsOnDoubleClick(false);
    setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

void PaletteTree::startDrag(Qt::DropActions)
{
    QTreeWidgetItem *it = currentItem();
    if (!it || it->data(0, Qt::UserRole).toString().isEmpty()) return;
    QMimeData *mime = new QMimeData;
    mime->setData(QStringLiteral(SGAB_WIDGET_MIME), it->data(0, Qt::UserRole).toString().toUtf8());
    QDrag *drag = new QDrag(this);
    drag->setMimeData(mime);
    QPixmap pm(180, 36);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Theme::color(QStringLiteral("surface")));
    p.setPen(QPen(Theme::color(QStringLiteral("accent")), 1.5));
    p.drawRoundedRect(QRectF(1, 1, 178, 34), 9, 9);
    it->icon(0).paint(&p, QRect(7, 6, 24, 24));
    QFont f = p.font();
    f.setBold(true);
    p.setFont(f);
    p.setPen(Theme::color(QStringLiteral("text")));
    p.drawText(QRect(38, 0, 138, 36), Qt::AlignVCenter, it->text(0));
    p.end();
    drag->setPixmap(pm);
    drag->setHotSpot(QPoint(10, 10));
    drag->exec(Qt::CopyAction);
}

WidgetPalette::WidgetPalette(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(8, 2, 8, 4);
    l->setSpacing(6);
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("paletteSearch"));
    m_search->setPlaceholderText(tr("Search %1 widgets...").arg(WidgetRegistry::instance().types().size()));
    m_search->setClearButtonEnabled(true);
    m_searchIcon = m_search->addAction(IconSet::icon(QStringLiteral("search"), Theme::color(QStringLiteral("muted"))), QLineEdit::LeadingPosition);
    l->addWidget(m_search);
    m_tree = new PaletteTree(this);
    l->addWidget(m_tree, 1);

    const WidgetRegistry &reg = WidgetRegistry::instance();
    foreach (const QString &cat, reg.categories()) {
        int n = 0;
        foreach (const WidgetType &t, reg.types()) if (t.category == cat) ++n;
        QTreeWidgetItem *c = new QTreeWidgetItem(m_tree, QStringList() << QStringLiteral("%1   %2").arg(cat.toUpper()).arg(n));
        QFont f = c->font(0);
        f.setBold(true);
        f.setPointSizeF(qMax(7.0, f.pointSizeF() * 0.86));
        f.setLetterSpacing(QFont::PercentageSpacing, 106);
        c->setFont(0, f);
        c->setFlags(Qt::ItemIsEnabled);
        c->setData(0, Qt::UserRole + 1, cat);
        c->setSizeHint(0, QSize(10, 30));
        foreach (const WidgetType &t, reg.types()) {
            if (t.category != cat) continue;
            QTreeWidgetItem *it = new QTreeWidgetItem(c, QStringList() << t.displayName);
            it->setSizeHint(0, QSize(10, 32));
            it->setIcon(0, WidgetRegistry::icon(t));
            it->setData(0, Qt::UserRole, t.id);
            it->setToolTip(0, QStringLiteral("<b>%1</b><br>%2<br><i>%3</i>").arg(t.displayName, t.description,
                               tr("Drag onto the form or double-click to add")));
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        }
        c->setExpanded(true);
    }
    // a click on a category header folds it
    connect(m_tree, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem *it) {
        if (it->data(0, Qt::UserRole).toString().isEmpty() && it->childCount()) it->setExpanded(!it->isExpanded());
    });
    applyTheme();
    connect(Theme::instance(), &Theme::changed, this, [this]() { applyTheme(); });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        QString id = it->data(0, Qt::UserRole).toString();
        if (!id.isEmpty()) emit addRequested(id);
    });
    connect(m_search, SIGNAL(textChanged(QString)), this, SLOT(filter(QString)));
}

void WidgetPalette::filter(const QString &text)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *c = m_tree->topLevelItem(i);
        int visible = 0;
        for (int j = 0; j < c->childCount(); ++j) {
            QTreeWidgetItem *it = c->child(j);
            bool show = text.isEmpty() || it->text(0).contains(text, Qt::CaseInsensitive) || it->toolTip(0).contains(text, Qt::CaseInsensitive);
            it->setHidden(!show);
            if (show) ++visible;
        }
        c->setHidden(visible == 0);
        if (!text.isEmpty()) c->setExpanded(true);
    }
}

void WidgetPalette::applyTheme()
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) m_tree->topLevelItem(i)->setForeground(0, Theme::color(QStringLiteral("muted")));
    if (m_searchIcon) m_searchIcon->setIcon(IconSet::icon(QStringLiteral("search"), Theme::color(QStringLiteral("muted"))));
}

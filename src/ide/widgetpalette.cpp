#include "theme.h"
#include "widgetpalette.h"
#include "widgetregistry.h"

#include <QDrag>
#include <QHeaderView>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QVBoxLayout>

PaletteTree::PaletteTree(QWidget *parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setIconSize(QSize(22, 22));
    setIndentation(10);
    setRootIsDecorated(true);
    setAnimated(true);
    setUniformRowHeights(true);
}

void PaletteTree::startDrag(Qt::DropActions)
{
    QTreeWidgetItem *it = currentItem();
    if (!it || it->data(0, Qt::UserRole).toString().isEmpty()) return;
    QMimeData *mime = new QMimeData;
    mime->setData(QStringLiteral(SGAB_WIDGET_MIME), it->data(0, Qt::UserRole).toString().toUtf8());
    QDrag *drag = new QDrag(this);
    drag->setMimeData(mime);
    QPixmap pm(150, 28);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Theme::color(QStringLiteral("surface")));
    p.setPen(Theme::color(QStringLiteral("accent")));
    p.drawRoundedRect(QRectF(0.5, 0.5, 149, 27), 4, 4);
    it->icon(0).paint(&p, QRect(4, 3, 22, 22));
    p.setPen(Theme::color(QStringLiteral("text")));
    p.drawText(QRect(30, 0, 118, 28), Qt::AlignVCenter, it->text(0));
    p.end();
    drag->setPixmap(pm);
    drag->setHotSpot(QPoint(10, 10));
    drag->exec(Qt::CopyAction);
}

WidgetPalette::WidgetPalette(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *l = new QVBoxLayout(this);
    l->setContentsMargins(2, 2, 2, 2);
    l->setSpacing(2);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Filter widgets..."));
    m_search->setClearButtonEnabled(true);
    l->addWidget(m_search);
    m_tree = new PaletteTree(this);
    l->addWidget(m_tree, 1);

    const WidgetRegistry &reg = WidgetRegistry::instance();
    foreach (const QString &cat, reg.categories()) {
        QTreeWidgetItem *c = new QTreeWidgetItem(m_tree, QStringList() << cat);
        QFont f = c->font(0);
        f.setBold(true);
        c->setFont(0, f);
        c->setFlags(Qt::ItemIsEnabled);
        c->setForeground(0, QBrush());   // category rows: bold text in the theme colour
        foreach (const WidgetType &t, reg.types()) {
            if (t.category != cat) continue;
            QTreeWidgetItem *it = new QTreeWidgetItem(c, QStringList() << t.displayName);
            it->setIcon(0, WidgetRegistry::icon(t));
            it->setData(0, Qt::UserRole, t.id);
            it->setToolTip(0, QStringLiteral("<b>%1</b><br>%2<br><i>%3</i>").arg(t.displayName, t.description,
                               tr("Drag onto the form or double-click to add")));
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        }
        c->setExpanded(true);
    }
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

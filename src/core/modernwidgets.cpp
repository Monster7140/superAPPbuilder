#include "modernwidgets.h"
#include "compat.h"
#include "iconset.h"
#include "qrwidgets.h"

#include <QColorDialog>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QtMath>

// ---------------------------------------------------------------- helpers
namespace ModernUi {

QColor variantColor(const QString &variantIn, const QColor &fallback)
{
    const QString v = variantIn.trimmed().toLower();
    if (v.isEmpty() || v == QLatin1String("primary") || v == QLatin1String("accent")) return fallback.isValid() ? fallback : QColor(0x2F, 0x6B, 0xED);
    if (v == QLatin1String("success") || v == QLatin1String("green") || v == QLatin1String("ok")) return QColor(0x16, 0xA3, 0x4A);
    if (v == QLatin1String("warning") || v == QLatin1String("amber") || v == QLatin1String("orange")) return QColor(0xD9, 0x77, 0x06);
    if (v == QLatin1String("danger") || v == QLatin1String("error") || v == QLatin1String("red")) return QColor(0xDC, 0x26, 0x26);
    if (v == QLatin1String("info") || v == QLatin1String("cyan") || v == QLatin1String("teal")) return QColor(0x08, 0x91, 0xB2);
    if (v == QLatin1String("neutral") || v == QLatin1String("gray") || v == QLatin1String("grey") || v == QLatin1String("secondary")) return QColor(0x64, 0x74, 0x8B);
    if (v == QLatin1String("purple") || v == QLatin1String("violet")) return QColor(0x7C, 0x3A, 0xED);
    if (v == QLatin1String("pink")) return QColor(0xDB, 0x27, 0x77);
    if (v == QLatin1String("blue")) return QColor(0x2F, 0x6B, 0xED);
    if (v == QLatin1String("dark") || v == QLatin1String("black")) return QColor(0x1E, 0x29, 0x3B);
    QColor c(variantIn.trimmed());
    return c.isValid() ? c : (fallback.isValid() ? fallback : QColor(0x2F, 0x6B, 0xED));
}

QColor soft(const QColor &c, qreal alpha)
{
    return QColor::fromRgbF(1 - alpha + c.redF() * alpha, 1 - alpha + c.greenF() * alpha, 1 - alpha + c.blueF() * alpha);
}

QColor onColor(const QColor &bg)
{
    qreal l = 0.2126 * bg.redF() + 0.7152 * bg.greenF() + 0.0722 * bg.blueF();
    return l > 0.62 ? QColor(0x1D, 0x24, 0x33) : QColor(Qt::white);
}

QString initials(const QString &name)
{
    QStringList parts = name.split(QRegExp(QStringLiteral("[\\s._@-]+")), SGAB_SKIP_EMPTY);
    QString s;
    foreach (const QString &p, parts) {
        if (p.at(0).isLetterOrNumber()) s += p.at(0).toUpper();
        if (s.size() == 2) break;
    }
    if (s.isEmpty() && !name.trimmed().isEmpty()) s = name.trimmed().left(1).toUpper();
    return s;
}

QColor colorForText(const QString &text)
{
    static const QColor colors[] = {QColor(0x2F, 0x6B, 0xED), QColor(0x7C, 0x3A, 0xED), QColor(0xDB, 0x27, 0x77), QColor(0x08, 0x91, 0xB2),
                                    QColor(0x16, 0xA3, 0x4A), QColor(0xD9, 0x77, 0x06), QColor(0xE1, 0x1D, 0x48), QColor(0x0D, 0x94, 0x88),
                                    QColor(0x4F, 0x46, 0xE5), QColor(0xC0, 0x26, 0xD3)};
    uint h = 0;
    foreach (const QChar c, text.trimmed().toLower()) h = h * 31 + c.unicode();
    return colors[h % 10];
}

QStringList splitItems(const QVariant &v)
{
    if (v.type() == QVariant::StringList) return v.toStringList();
    if (v.type() == QVariant::List) {
        QStringList out;
        foreach (const QVariant &x, v.toList()) out << x.toString();
        return out;
    }
    QString s = v.toString();
    if (s.trimmed().isEmpty()) return QStringList();
    QStringList parts = s.contains(QLatin1Char('\n')) ? s.split(QLatin1Char('\n')) : s.contains(QLatin1Char(';')) ? s.split(QLatin1Char(';')) : s.split(QLatin1Char(','));
    QStringList out;
    foreach (const QString &p, parts) if (!p.trimmed().isEmpty()) out << p.trimmed();
    return out;
}

} // namespace ModernUi

using namespace ModernUi;

namespace {
inline qreal textW(const QFontMetricsF &fm, const QString &s)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    return fm.horizontalAdvance(s);
#else
    return fm.width(s);
#endif
}

QFont scaled(const QFont &f, qreal k, bool bold = false)
{
    QFont g = f;
    if (g.pointSizeF() > 0) g.setPointSizeF(g.pointSizeF() * k); else g.setPixelSize(qRound(g.pixelSize() * k));
    if (bold) g.setWeight(QFont::DemiBold);
    return g;
}

void shadow(QPainter &p, const QRectF &r, qreal radius, int elevation)
{
    if (elevation <= 0) return;
    p.save();
    p.setPen(Qt::NoPen);
    const int layers = 3 + elevation * 2;
    for (int i = layers; i >= 1; --i) {
        qreal grow = i * 0.9;
        QColor c(15, 23, 42, int((10 + elevation * 3) / qreal(i) + 1));
        p.setBrush(c);
        p.drawRoundedRect(r.adjusted(-grow * 0.6, -grow * 0.3, grow * 0.6, grow * 1.0).translated(0, elevation * 0.8), radius + grow * 0.5, radius + grow * 0.5);
    }
    p.restore();
}
} // namespace

// ---------------------------------------------------------------- ModernBase
ModernBase::ModernBase(QWidget *parent) : QWidget(parent), m_accent(0x2F, 0x6B, 0xED) {}

void ModernBase::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && rect().contains(e->pos())) emit clicked();
    QWidget::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Chips
ChipsWidget::ChipsWidget(QWidget *parent) : ModernBase(parent)
{
    setMouseTracking(true);
    setMinimumHeight(24);
}

void ChipsWidget::setItems(const QStringList &items)
{
    m_items.clear();
    foreach (const QString &s, items) if (!s.trimmed().isEmpty() && !m_items.contains(s.trimmed())) m_items << s.trimmed();
    QStringList keep;
    foreach (const QString &s, m_selected) if (m_items.contains(s)) keep << s;
    m_selected = keep;
    relayout();
}

void ChipsWidget::addItem(const QString &item)
{
    QString s = item.trimmed();
    if (s.isEmpty() || m_items.contains(s)) return;
    m_items << s;
    relayout();
    emit chipAdded(s);
    emit changed(valueText());
}

bool ChipsWidget::removeItem(const QString &item)
{
    if (!m_items.removeOne(item)) return false;
    m_selected.removeOne(item);
    relayout();
    emit chipRemoved(item);
    emit changed(valueText());
    return true;
}

void ChipsWidget::setSelectionMode(const QString &mode)
{
    m_mode = mode;
    if (m_mode == QLatin1String("single") && m_selected.size() > 1) m_selected = m_selected.mid(0, 1);
    if (m_mode == QLatin1String("none")) m_selected.clear();
    update();
}

void ChipsWidget::setSelected(const QStringList &sel)
{
    const QStringList before = m_selected;
    m_selected.clear();
    foreach (const QString &s, sel) if (m_items.contains(s.trimmed()) && !m_selected.contains(s.trimmed())) m_selected << s.trimmed();
    if (m_mode == QLatin1String("single") && m_selected.size() > 1) m_selected = m_selected.mid(0, 1);
    relayout();
    if (m_selected != before) emit changed(valueText());   // like a combo box set from code
}

void ChipsWidget::setEditable(bool e)
{
    if (e && !m_input) {
        m_input = new QLineEdit(this);
        m_input->setFrame(false);
        m_input->setPlaceholderText(tr("Add..."));
        m_input->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: none; padding: 0 2px; min-height: 0; }"));
        connect(m_input, &QLineEdit::returnPressed, this, [this]() {
            QString t = m_input->text();
            m_input->clear();
            foreach (const QString &s, t.split(QLatin1Char(','), SGAB_SKIP_EMPTY)) addItem(s);
        });
    }
    if (m_input) m_input->setVisible(e);
    relayout();
}

void ChipsWidget::setPlaceholder(const QString &p)
{
    if (m_input) m_input->setPlaceholderText(p.isEmpty() ? tr("Add...") : p);
}

QString ChipsWidget::valueText() const
{
    return (m_mode == QLatin1String("none") ? m_items : m_selected).join(QStringLiteral(", "));
}

void ChipsWidget::relayout()
{
    m_rects.clear();
    m_closeRects.clear();
    QFontMetricsF fm(font());
    const qreal h = qMax(22.0, fm.height() + 10);
    const qreal gap = 6;
    qreal x = 0, y = qMax(0.0, (height() - h) / 2);
    // several rows: start at the top
    qreal total = 0;
    const qreal check = m_mode == QLatin1String("none") ? 0 : 12;
    foreach (const QString &s, m_items) total += textW(fm, s) + 24 + (m_removable ? 16 : 0) + (m_selected.contains(s) ? check : 0) + gap;
    if (m_input && m_input->isVisible()) total += 90;
    if (total > width()) y = 0;
    foreach (const QString &s, m_items) {
        qreal w = textW(fm, s) + 24 + (m_removable ? 16 : 0) + (m_selected.contains(s) ? check : 0);
        if (x > 0 && x + w > width()) { x = 0; y += h + gap; }
        QRectF r(x + 0.5, y + 0.5, qMin<qreal>(w, width() - 1), h);
        m_rects << r;
        m_closeRects << (m_removable ? QRectF(r.right() - 22, r.top() + (h - 16) / 2, 16, 16) : QRectF());
        x += w + gap;
    }
    if (m_input && m_input->isVisible()) {
        if (x > 0 && x + 80 > width()) { x = 0; y += h + gap; }
        m_input->setGeometry(int(x), int(y), qMax(60, int(width() - x)), int(h));
    }
    update();
}

void ChipsWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFontMetricsF fm(font());
    const QColor a = accent();
    for (int i = 0; i < m_items.size() && i < m_rects.size(); ++i) {
        const QRectF r = m_rects.at(i);
        bool sel = m_selected.contains(m_items.at(i));
        bool hover = i == m_hover;
        QColor bg, border, fg;
        if (m_style == QLatin1String("filled") || sel) { bg = a; border = a; fg = onColor(a); }
        else if (m_style == QLatin1String("outline")) { bg = Qt::white; border = soft(a, 0.55); fg = a.darker(115); }
        else { bg = soft(a, 0.12); border = soft(a, 0.22); fg = a.darker(125); }
        if (hover && !sel) { bg = soft(a, 0.2); }
        if (hover && sel) bg = a.darker(110);
        p.setPen(QPen(border, 1));
        p.setBrush(bg);
        p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
        QRectF tr = r.adjusted(12, 0, m_removable ? -26 : -12, 0);
        if (sel && m_mode != QLatin1String("none")) {
            IconSet::paint(&p, QStringLiteral("check"), QRectF(r.left() + 8, r.center().y() - 6, 12, 12), fg, 2.6);
            tr.setLeft(r.left() + 22);
        }
        p.setPen(fg);
        p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(m_items.at(i), Qt::ElideRight, tr.width()));
        if (m_removable) IconSet::paint(&p, QStringLiteral("x"), m_closeRects.at(i).adjusted(2, 2, -2, -2), fg, 2.4);
    }
    if (m_items.isEmpty() && !(m_input && m_input->isVisible())) {
        p.setPen(mutedColor());
        p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, tr("(no tags)"));
    }
}

void ChipsWidget::mouseMoveEvent(QMouseEvent *e)
{
    int h = -1;
    for (int i = 0; i < m_rects.size(); ++i) if (m_rects.at(i).contains(e->pos())) h = i;
    if (h != m_hover) { m_hover = h; setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
}

void ChipsWidget::leaveEvent(QEvent *)
{
    m_hover = -1;
    update();
}

void ChipsWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    for (int i = 0; i < m_rects.size() && i < m_items.size(); ++i) {
        if (!m_rects.at(i).contains(e->pos())) continue;
        const QString chip = m_items.at(i);
        if (m_removable && m_closeRects.at(i).adjusted(-3, -3, 3, 3).contains(e->pos())) { removeItem(chip); return; }
        if (m_mode == QLatin1String("single")) {
            m_selected = m_selected.contains(chip) ? QStringList() : QStringList() << chip;
            relayout();
            emit changed(valueText());
        } else if (m_mode == QLatin1String("multi")) {
            if (m_selected.contains(chip)) m_selected.removeOne(chip); else m_selected << chip;
            QStringList ordered;
            foreach (const QString &s, m_items) if (m_selected.contains(s)) ordered << s;
            m_selected = ordered;
            relayout();
            emit changed(valueText());
        }
        update();
        emit chipClicked(chip);
        return;
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Badge
BadgeWidget::BadgeWidget(QWidget *parent) : ModernBase(parent) {}

void BadgeWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = scaled(font(), 0.92, true);
    p.setFont(f);
    QFontMetricsF fm(f);
    const QColor a = accent();
    const bool dot = m_style == QLatin1String("dot");
    const bool icon = !m_icon.isEmpty() && IconSet::has(IconSet::resolve(m_icon));
    qreal h = qMin<qreal>(height() - 1, fm.height() + 8);
    qreal w = textW(fm, m_textValue) + 20 + (dot ? 12 : 0) + (icon ? 16 : 0);
    w = qMin<qreal>(w, width() - 1);
    qreal x = m_align & Qt::AlignHCenter ? (width() - w) / 2 : m_align & Qt::AlignRight ? width() - w - 0.5 : 0.5;
    QRectF r(x, (height() - h) / 2, w, h);
    QColor bg, fg, border;
    if (m_style == QLatin1String("filled")) { bg = a; fg = onColor(a); border = a; }
    else if (m_style == QLatin1String("outline")) { bg = Qt::white; fg = a.darker(110); border = a; }
    else if (dot) { bg = Qt::white; fg = textColor(); border = QColor(0xDD, 0xE2, 0xEA); }
    else { bg = soft(a, 0.14); fg = a.darker(130); border = soft(a, 0.3); }
    if (m_text.isValid()) fg = m_text;
    p.setPen(QPen(border, 1));
    p.setBrush(bg);
    p.drawRoundedRect(r, h / 2, h / 2);
    qreal tx = r.left() + 10;
    if (dot) {
        p.setPen(Qt::NoPen);
        p.setBrush(a);
        p.drawEllipse(QPointF(tx + 3, r.center().y()), 3.5, 3.5);
        tx += 12;
    }
    if (icon) {
        IconSet::paint(&p, m_icon, QRectF(tx - 1, r.center().y() - 6.5, 13, 13), fg, 2.4);
        tx += 16;
    }
    p.setPen(fg);
    p.drawText(QRectF(tx, r.top(), r.right() - tx - 8, r.height()), Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(m_textValue, Qt::ElideRight, r.right() - tx - 8));
}

// ---------------------------------------------------------------- Card
CardWidget::CardWidget(QWidget *parent) : ModernBase(parent) {}

QRect CardWidget::contentRect() const
{
    return rect().adjusted(16, 16, -16, -16);
}

void CardWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal m = m_elevation > 0 ? 2 + m_elevation * 1.5 : 0.5;
    QRectF r = QRectF(rect()).adjusted(m, m * 0.6, -m, -m * 1.4);
    shadow(p, r, m_radius, m_elevation);
    QColor surface = m_surface.isValid() ? m_surface : QColor(Qt::white);
    const QColor a = accent();
    QPainterPath clip;
    clip.addRoundedRect(r, m_radius, m_radius);
    p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 1));
    p.setBrush(surface);
    p.drawPath(clip);
    p.save();
    p.setClipPath(clip);
    qreal top = r.top() + 16;
    if (m_header == QLatin1String("accentBar")) {
        p.fillRect(QRectF(r.left(), r.top(), r.width(), 4), a);
        top += 2;
    } else if (m_header == QLatin1String("tinted") || m_header == QLatin1String("banner")) {
        qreal hh = m_header == QLatin1String("banner") ? qMin<qreal>(r.height() * 0.45, 72) : qMin<qreal>(r.height(), 58);
        QLinearGradient g(r.topLeft(), r.topRight());
        if (m_header == QLatin1String("banner")) { g.setColorAt(0, a); g.setColorAt(1, a.lighter(135)); }
        else { g.setColorAt(0, soft(a, 0.16)); g.setColorAt(1, soft(a, 0.06)); }
        p.fillRect(QRectF(r.left(), r.top(), r.width(), hh), g);
        if (m_header == QLatin1String("banner")) top = r.top() + hh + 12;
    }
    p.restore();
    qreal left = r.left() + 16;
    const bool banner = m_header == QLatin1String("banner");
    QColor titleColor = textColor();
    if (!m_icon.isEmpty() && !banner) {
        QRectF ir(left, top, 36, 36);
        p.setPen(Qt::NoPen);
        p.setBrush(soft(a, 0.14));
        p.drawRoundedRect(ir, 10, 10);
        IconSet::paint(&p, m_icon, ir.adjusted(8, 8, -8, -8), a, 2.0);
        left += 48;
    } else if (!m_icon.isEmpty() && banner) {
        IconSet::paint(&p, m_icon, QRectF(r.left() + 16, r.top() + 14, 26, 26), onColor(a), 2.0);
    }
    QFont tf = scaled(font(), 1.12, true);
    QFontMetricsF tfm(tf);
    qreal y = top;
    if (!m_title.isEmpty()) {
        p.setFont(tf);
        p.setPen(titleColor);
        p.drawText(QRectF(left, y, r.right() - 16 - left, tfm.height()), Qt::AlignLeft | Qt::AlignVCenter, tfm.elidedText(m_title, Qt::ElideRight, r.right() - 16 - left));
        y += tfm.height() + 2;
    }
    if (!m_subtitle.isEmpty()) {
        QFont sf = font();
        p.setFont(sf);
        p.setPen(mutedColor());
        QFontMetricsF sfm(sf);
        p.drawText(QRectF(left, y, r.right() - 16 - left, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter, sfm.elidedText(m_subtitle, Qt::ElideRight, r.right() - 16 - left));
        y += sfm.height() + 4;
    }
    if (!m_body.isEmpty()) {
        p.setFont(font());
        p.setPen(textColor().lighter(130));
        qreal bl = m_icon.isEmpty() || banner ? r.left() + 16 : r.left() + 16;
        y = qMax(y + 6, m_icon.isEmpty() || banner ? y + 6 : top + 46);
        p.drawText(QRectF(bl, y, r.right() - 16 - bl, r.bottom() - 12 - y), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_body);
    }
}

// ---------------------------------------------------------------- Avatar
AvatarWidget::AvatarWidget(QWidget *parent) : ModernBase(parent) { m_accent = QColor(); }

void AvatarWidget::setImagePath(const QString &path)
{
    m_pix = path.isEmpty() ? QPixmap() : QPixmap(path);
    update();
}

void AvatarWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    qreal d = qMin(width(), height()) - 2;
    QRectF r(1, (height() - d) / 2, d, d);
    QPainterPath path;
    if (m_shape == QLatin1String("square")) path.addRoundedRect(r, d * 0.08, d * 0.08);
    else if (m_shape == QLatin1String("rounded")) path.addRoundedRect(r, d * 0.24, d * 0.24);
    else path.addEllipse(r);
    QColor c = m_accent.isValid() ? m_accent : colorForText(m_name);
    if (!m_pix.isNull()) {
        p.save();
        p.setClipPath(path);
        QPixmap s = m_pix.scaled(r.size().toSize() * 2, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        QRectF src((s.width() - r.width() * 2) / 2, (s.height() - r.height() * 2) / 2, r.width() * 2, r.height() * 2);
        p.drawPixmap(r, s, src);
        p.restore();
    } else {
        QLinearGradient g(r.topLeft(), r.bottomRight());
        g.setColorAt(0, c.lighter(118));
        g.setColorAt(1, c);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(path);
        QString ini = initials(m_name);
        QFont f = font();
        f.setPixelSize(qMax(8, int(d * (ini.size() > 1 ? 0.36 : 0.42))));
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(Qt::white);
        if (ini.isEmpty()) IconSet::paint(&p, QStringLiteral("user"), r.adjusted(d * 0.25, d * 0.25, -d * 0.25, -d * 0.25), Qt::white, 2.0);
        else p.drawText(r, Qt::AlignCenter, ini);
    }
    if (m_status != QLatin1String("none") && !m_status.isEmpty()) {
        QColor sc = m_status == QLatin1String("online") ? QColor(0x22, 0xC5, 0x5E) : m_status == QLatin1String("away") ? QColor(0xF5, 0x9E, 0x0B)
                  : m_status == QLatin1String("busy") ? QColor(0xEF, 0x44, 0x44) : QColor(0x94, 0xA3, 0xB8);
        qreal s = qMax(8.0, d * 0.26);
        QRectF sr(r.right() - s + (m_shape == QLatin1String("circle") ? -d * 0.02 : 2), r.bottom() - s + (m_shape == QLatin1String("circle") ? -d * 0.02 : 2), s, s);
        p.setPen(QPen(Qt::white, qMax(1.5, s * 0.18)));
        p.setBrush(sc);
        p.drawEllipse(sr);
    }
    if (m_showName && width() > d + 20) {
        qreal x = r.right() + 10;
        QFont nf = scaled(font(), 1.0, true);
        QFontMetricsF nfm(nf);
        QFontMetricsF sfm(font());
        qreal total = nfm.height() + (m_subtitle.isEmpty() ? 0 : sfm.height());
        qreal y = (height() - total) / 2;
        p.setFont(nf);
        p.setPen(textColor());
        p.drawText(QRectF(x, y, width() - x, nfm.height()), Qt::AlignLeft | Qt::AlignVCenter, nfm.elidedText(m_name, Qt::ElideRight, width() - x));
        if (!m_subtitle.isEmpty()) {
            p.setFont(font());
            p.setPen(mutedColor());
            p.drawText(QRectF(x, y + nfm.height(), width() - x, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter, sfm.elidedText(m_subtitle, Qt::ElideRight, width() - x));
        }
    }
}

// ---------------------------------------------------------------- Rating
RatingWidget::RatingWidget(QWidget *parent) : ModernBase(parent)
{
    m_accent = QColor(0xF5, 0x9E, 0x0B);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
}

void RatingWidget::setValue(double v)
{
    v = qBound(0.0, v, double(m_max));
    if (qFuzzyCompare(v + 1, m_value + 1)) return;
    m_value = v;
    update();
    emit changed(m_value);
}

double RatingWidget::valueAt(const QPoint &pos) const
{
    qreal s = qMin<qreal>(height(), (width() - (m_showValue ? 36 : 0)) / qreal(m_max));
    if (s <= 0) return 0;
    qreal x = pos.x() / s;
    if (x < 0) return 0;
    if (m_half) return qBound(0.5, qCeil(x * 2) / 2.0, double(m_max));
    return qBound(1.0, double(qCeil(x)), double(m_max));
}

void RatingWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    qreal s = qMin<qreal>(height(), (width() - (m_showValue ? 36 : 0)) / qreal(m_max));
    double shown = m_hover >= 0 ? m_hover : m_value;
    QPainterPath shape = IconSet::path(m_icon);
    if (shape.isEmpty()) shape = IconSet::path(QStringLiteral("star"));
    for (int i = 0; i < m_max; ++i) {
        QRectF r(i * s + s * 0.08, (height() - s) / 2 + s * 0.08, s * 0.84, s * 0.84);
        p.save();
        p.translate(r.topLeft());
        p.scale(r.width() / 24.0, r.height() / 24.0);
        QPainterPath filled = shape;
        filled.setFillRule(Qt::WindingFill);
        double frac = qBound(0.0, shown - i, 1.0);
        p.setPen(QPen(frac > 0 ? m_accent : QColor(0xCB, 0xD2, 0xDC), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(0xE9, 0xEC, 0xF1));
        p.drawPath(filled);
        if (frac > 0) {
            p.save();
            p.setClipRect(QRectF(0, 0, 24 * frac, 24));
            p.setBrush(m_accent);
            p.drawPath(filled);
            p.restore();
        }
        p.restore();
    }
    if (m_showValue) {
        QFont f = scaled(font(), 1.0, true);
        p.setFont(f);
        p.setPen(textColor());
        p.drawText(QRectF(m_max * s + 6, 0, width() - m_max * s - 6, height()), Qt::AlignVCenter | Qt::AlignLeft,
                   QString::number(shown, 'f', m_half ? 1 : 0));
    }
}

void RatingWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (m_readOnly || !isEnabled()) return;
    m_hover = valueAt(e->pos());
    update();
}

void RatingWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_readOnly && isEnabled() && e->button() == Qt::LeftButton) {
        double v = valueAt(e->pos());
        setValue(qFuzzyCompare(v, m_value) && !m_half ? v - 1 : v);   // clicking the same star again lowers it
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Steps
StepsWidget::StepsWidget(QWidget *parent) : ModernBase(parent) {}

void StepsWidget::setCurrent(int i)
{
    i = qBound(0, i, qMax(0, m_steps.size() - 1));
    if (i == m_current) return;
    m_current = i;
    update();
    emit changed(i, m_steps.value(i));
}

QRectF StepsWidget::stepRect(int i) const
{
    int n = qMax(1, m_steps.size());
    if (m_vertical) {
        qreal h = height() / qreal(n);
        return QRectF(0, i * h, width(), h);
    }
    qreal w = width() / qreal(n);
    return QRectF(i * w, 0, w, height());
}

void StepsWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int n = m_steps.size();
    if (n == 0) return;
    QFontMetricsF fm(font());
    qreal d = qMin<qreal>(28, m_vertical ? stepRect(0).height() - 6 : height() - fm.height() - 8);
    d = qMax<qreal>(16, d);
    const QColor a = accent(), idle(0xCB, 0xD2, 0xDC);
    QVector<QPointF> centers;
    for (int i = 0; i < n; ++i) {
        QRectF r = stepRect(i);
        centers << (m_vertical ? QPointF(d / 2 + 1, r.top() + d / 2 + 2) : QPointF(r.center().x(), d / 2 + 2));
    }
    for (int i = 0; i + 1 < n; ++i) {
        QPointF a1 = centers.at(i), b1 = centers.at(i + 1);
        QPointF s = m_vertical ? QPointF(a1.x(), a1.y() + d / 2 + 4) : QPointF(a1.x() + d / 2 + 6, a1.y());
        QPointF e = m_vertical ? QPointF(b1.x(), b1.y() - d / 2 - 4) : QPointF(b1.x() - d / 2 - 6, b1.y());
        p.setPen(QPen(i < m_current ? a : idle, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(s, e);
    }
    for (int i = 0; i < n; ++i) {
        QRectF c(centers.at(i) - QPointF(d / 2, d / 2), QSizeF(d, d));
        bool done = i < m_current, cur = i == m_current;
        if (cur) {
            p.setPen(Qt::NoPen);
            p.setBrush(soft(a, 0.18));
            p.drawEllipse(c.adjusted(-4, -4, 4, 4));
        }
        p.setPen(done || cur ? QPen(a, 2) : QPen(idle, 2));
        p.setBrush(done || cur ? a : QColor(Qt::white));
        p.drawEllipse(c);
        if (done) IconSet::paint(&p, QStringLiteral("check"), c.adjusted(d * 0.24, d * 0.24, -d * 0.24, -d * 0.24), Qt::white, 3.0);
        else {
            QFont f = font();
            f.setPixelSize(qMax(8, int(d * 0.45)));
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(cur ? Qt::white : mutedColor());
            p.drawText(c, Qt::AlignCenter, QString::number(i + 1));
        }
        QFont lf = scaled(font(), 1.0, cur);
        p.setFont(lf);
        p.setPen(cur ? textColor() : done ? textColor().lighter(140) : mutedColor());
        QRectF r = stepRect(i);
        QRectF tr = m_vertical ? QRectF(d + 12, c.top(), width() - d - 12, d) : QRectF(r.left() + 2, d + 8, r.width() - 4, fm.height() + 2);
        p.drawText(tr, (m_vertical ? Qt::AlignLeft : Qt::AlignHCenter) | Qt::AlignVCenter, QFontMetricsF(lf).elidedText(m_steps.at(i), Qt::ElideRight, tr.width()));
    }
}

void StepsWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_clickable && isEnabled() && e->button() == Qt::LeftButton)
        for (int i = 0; i < m_steps.size(); ++i) if (stepRect(i).contains(e->pos())) { setCurrent(i); break; }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Tab bar
TabBarWidget::TabBarWidget(QWidget *parent) : ModernBase(parent) { setMouseTracking(true); }

void TabBarWidget::setCurrent(int i)
{
    if (i < -1 || i >= m_items.size() || i == m_current) return;
    m_current = i;
    update();
    emit changed(i, m_items.value(i));
}

QVector<QRectF> TabBarWidget::rects() const
{
    QVector<QRectF> out;
    QFontMetricsF fm(scaled(font(), 1.0, true));
    if (m_style == QLatin1String("segmented")) {
        qreal w = (width() - 8) / qreal(qMax(1, m_items.size()));
        for (int i = 0; i < m_items.size(); ++i) out << QRectF(4 + i * w, 4, w, height() - 8);
        return out;
    }
    qreal x = m_style == QLatin1String("pills") ? 2 : 0;
    for (int i = 0; i < m_items.size(); ++i) {
        qreal w = textW(fm, m_items.at(i)) + (m_style == QLatin1String("pills") ? 28 : 32);
        out << QRectF(x, m_style == QLatin1String("pills") ? (height() - qMin<qreal>(height() - 4, fm.height() + 14)) / 2 : 0, w,
                      m_style == QLatin1String("pills") ? qMin<qreal>(height() - 4, fm.height() + 14) : height());
        x += w + (m_style == QLatin1String("pills") ? 6 : 0);
    }
    return out;
}

void TabBarWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QVector<QRectF> rs = rects();
    const QColor a = accent();
    QFont bf = scaled(font(), 1.0, true);
    if (m_style == QLatin1String("segmented")) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xEE, 0xF1, 0xF5));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    } else if (m_style != QLatin1String("pills")) {
        p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 1));
        p.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));
    }
    for (int i = 0; i < rs.size(); ++i) {
        const QRectF r = rs.at(i);
        bool cur = i == m_current, hover = i == m_hover;
        QColor fg = cur ? (m_style == QLatin1String("pills") ? onColor(a) : m_style == QLatin1String("segmented") ? textColor() : a) : hover ? textColor() : mutedColor();
        if (m_style == QLatin1String("segmented") && cur) {
            shadow(p, r.adjusted(1, 1, -1, -1), 8, 1);
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 8, 8);
        } else if (m_style == QLatin1String("pills")) {
            if (cur || hover) {
                p.setPen(Qt::NoPen);
                p.setBrush(cur ? a : soft(a, 0.1));
                p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
            }
        } else if (cur) {
            p.setPen(Qt::NoPen);
            p.setBrush(a);
            p.drawRoundedRect(QRectF(r.left() + 8, height() - 3, r.width() - 16, 3), 1.5, 1.5);
        } else if (hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xF1, 0xF4, 0xF8));
            p.drawRoundedRect(r.adjusted(2, 4, -2, -6), 6, 6);
        }
        p.setFont(cur ? bf : font());
        p.setPen(fg);
        p.drawText(r, Qt::AlignCenter, QFontMetricsF(p.font()).elidedText(m_items.at(i), Qt::ElideRight, r.width() - 8));
    }
}

void TabBarWidget::mouseMoveEvent(QMouseEvent *e)
{
    int h = -1;
    QVector<QRectF> rs = rects();
    for (int i = 0; i < rs.size(); ++i) if (rs.at(i).contains(e->pos())) h = i;
    if (h != m_hover) { m_hover = h; setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
}

void TabBarWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (isEnabled() && e->button() == Qt::LeftButton) {
        QVector<QRectF> rs = rects();
        for (int i = 0; i < rs.size(); ++i) if (rs.at(i).contains(e->pos())) { setCurrent(i); break; }
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Accordion
AccordionWidget::AccordionWidget(QWidget *parent) : ModernBase(parent) {}

void AccordionWidget::setSections(const QStringList &s)
{
    m_sections = s;
    QVector<bool> open(s.size(), false);
    for (int i = 0; i < s.size() && i < m_open.size(); ++i) open[i] = m_open.at(i);
    bool any = false;
    foreach (bool b, open) any = any || b;
    if (!any && !open.isEmpty()) open[0] = true;
    m_open = open;
    update();
}

void AccordionWidget::setOpen(int i)
{
    if (i < -1 || i >= m_sections.size()) return;
    for (int k = 0; k < m_open.size(); ++k) if (!m_multi || k == i) m_open[k] = (k == i) ? (m_multi ? !m_open[k] : true) : false;
    update();
    emit changed(i, i >= 0 ? m_sections.at(i).section(QLatin1Char('|'), 0, 0).trimmed() : QString());
}

int AccordionWidget::openIndex() const
{
    for (int i = 0; i < m_open.size(); ++i) if (m_open.at(i)) return i;
    return -1;
}

QVector<AccordionWidget::Geo> AccordionWidget::geometry() const
{
    QVector<Geo> out;
    QFontMetricsF fm(font());
    const qreal hh = fm.height() + 20;
    int nOpen = 0;
    foreach (bool b, m_open) if (b) ++nOpen;
    qreal free = height() - hh * m_sections.size() - 2;
    qreal bodyH = nOpen ? qMax<qreal>(0, free / nOpen) : 0;
    qreal y = 1;
    for (int i = 0; i < m_sections.size(); ++i) {
        Geo g;
        g.header = QRectF(1, y, width() - 2, hh);
        y += hh;
        g.body = m_open.value(i) ? QRectF(1, y, width() - 2, bodyH) : QRectF(1, y, width() - 2, 0);
        y += g.body.height();
        out << g;
    }
    return out;
}

void AccordionWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 1));
    p.setBrush(Qt::white);
    p.drawRoundedRect(outer, 10, 10);
    const QVector<Geo> gs = geometry();
    const QColor a = accent();
    for (int i = 0; i < gs.size(); ++i) {
        const Geo &g = gs.at(i);
        const QString title = m_sections.at(i).section(QLatin1Char('|'), 0, 0).trimmed();
        const QString body = m_sections.at(i).section(QLatin1Char('|'), 1).trimmed();
        bool open = m_open.value(i);
        if (i > 0) {
            p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 1));
            p.drawLine(QPointF(g.header.left(), g.header.top()), QPointF(g.header.right(), g.header.top()));
        }
        p.setFont(scaled(font(), 1.0, true));
        p.setPen(open ? a.darker(110) : textColor());
        p.drawText(g.header.adjusted(14, 0, -36, 0), Qt::AlignVCenter | Qt::AlignLeft, title);
        IconSet::paint(&p, open ? QStringLiteral("chevron-up") : QStringLiteral("chevron-down"),
                       QRectF(g.header.right() - 28, g.header.center().y() - 8, 16, 16), open ? a : mutedColor(), 2.2);
        if (open && g.body.height() > 4) {
            p.setFont(font());
            p.setPen(textColor().lighter(130));
            p.save();
            p.setClipRect(g.body);
            p.drawText(g.body.adjusted(14, 0, -14, -10), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, body);
            p.restore();
        }
    }
}

void AccordionWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (isEnabled() && e->button() == Qt::LeftButton) {
        const QVector<Geo> gs = geometry();
        for (int i = 0; i < gs.size(); ++i) {
            if (!gs.at(i).header.contains(e->pos())) continue;
            if (m_multi) setOpen(i);
            else if (!m_open.value(i)) setOpen(i);
            break;
        }
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Icon
IconWidget::IconWidget(QWidget *parent) : ModernBase(parent) {}

void IconWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    qreal d = qMin(width(), height()) - 1;
    QRectF r((width() - d) / 2, (height() - d) / 2, d, d);
    QColor c = accent();
    if (m_tile != QLatin1String("none") && !m_tile.isEmpty()) {
        p.setPen(Qt::NoPen);
        p.setBrush(m_tile == QLatin1String("solid") ? c : soft(c, 0.14));
        if (m_tile == QLatin1String("circle")) p.drawEllipse(r);
        else p.drawRoundedRect(r, d * 0.26, d * 0.26);
        if (m_tile == QLatin1String("solid")) c = onColor(c);
        r = r.adjusted(d * 0.22, d * 0.22, -d * 0.22, -d * 0.22);
    }
    if (IconSet::path(m_icon).isEmpty()) {
        p.setPen(QPen(QColor(0xCB, 0xD2, 0xDC), 1, Qt::DashLine));
        p.drawRect(r);
        return;
    }
    IconSet::paint(&p, m_icon, r, c, m_stroke);
}

// ---------------------------------------------------------------- Progress ring
ProgressRingWidget::ProgressRingWidget(QWidget *parent) : ModernBase(parent) {}

void ProgressRingWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    qreal d = qMin(width(), height()) - m_thickness - 2;
    QRectF r((width() - d) / 2, (height() - d) / 2, d, d);
    double span = m_max - m_min;
    double frac = span > 0 ? qBound(0.0, (m_value - m_min) / span, 1.0) : 0;
    p.setPen(QPen(QColor(0xE9, 0xEC, 0xF1), m_thickness, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(r, 0, 360 * 16);
    if (frac > 0) {
        QConicalGradient g(r.center(), 90);
        g.setColorAt(0, accent().lighter(125));
        g.setColorAt(1, accent());
        QPen pen(QBrush(accent()), m_thickness, Qt::SolidLine, Qt::RoundCap);
        p.setPen(pen);
        p.drawArc(r, 90 * 16, -int(frac * 360 * 16));
    }
    QString text = m_percent ? QString::number(frac * 100, 'f', m_decimals) + QStringLiteral("%")
                             : QString::number(m_value, 'f', m_decimals) + m_suffix;
    QFont f = font();
    f.setPixelSize(qMax(9, int(d * (m_title.isEmpty() ? 0.26 : 0.23))));
    f.setWeight(QFont::Bold);
    QFontMetricsF fm(f);
    QFont tf = font();
    tf.setPixelSize(qMax(8, int(d * 0.11)));
    QFontMetricsF tfm(tf);
    qreal total = fm.height() + (m_title.isEmpty() ? 0 : tfm.height());
    qreal y = r.center().y() - total / 2;
    p.setFont(f);
    p.setPen(textColor());
    p.drawText(QRectF(r.left(), y, r.width(), fm.height()), Qt::AlignCenter, text);
    if (!m_title.isEmpty()) {
        p.setFont(tf);
        p.setPen(mutedColor());
        p.drawText(QRectF(r.left() + m_thickness, y + fm.height(), r.width() - 2 * m_thickness, tfm.height()), Qt::AlignCenter,
                   tfm.elidedText(m_title, Qt::ElideRight, r.width() - 2 * m_thickness));
    }
}

// ---------------------------------------------------------------- Spinner
SpinnerWidget::SpinnerWidget(QWidget *parent) : ModernBase(parent)
{
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, [this]() { m_angle = (m_angle + 8) % 360; update(); });
}

void SpinnerWidget::setRunning(bool r)
{
    m_running = r;
    if (r && isVisible()) m_timer.start(); else m_timer.stop();
    update();
}

void SpinnerWidget::showEvent(QShowEvent *) { if (m_running) m_timer.start(); }
void SpinnerWidget::hideEvent(QHideEvent *) { m_timer.stop(); }

void SpinnerWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    qreal d = qMin<qreal>(height(), m_textValue.isEmpty() ? width() : height()) - 4;
    qreal th = qMax<qreal>(2.5, d * 0.11);
    QRectF r(m_textValue.isEmpty() ? (width() - d) / 2 : 2, (height() - d) / 2, d, d);
    r = r.adjusted(th / 2, th / 2, -th / 2, -th / 2);
    p.setPen(QPen(soft(accent(), 0.18), th, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(r, 0, 360 * 16);
    if (m_running) {
        p.setPen(QPen(accent(), th, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(r, -m_angle * 16, 100 * 16);
    }
    if (!m_textValue.isEmpty()) {
        p.setPen(textColor());
        p.drawText(QRectF(d + 12, 0, width() - d - 12, height()), Qt::AlignVCenter | Qt::AlignLeft, m_textValue);
    }
}

// ---------------------------------------------------------------- Alert
AlertWidget::AlertWidget(QWidget *parent) : ModernBase(parent) { setVariant(QStringLiteral("info")); }

void AlertWidget::setVariant(const QString &v)
{
    m_variant = v.isEmpty() ? QStringLiteral("info") : v;
    m_accent = variantColor(m_variant == QLatin1String("primary") ? QStringLiteral("primary") : m_variant);
    update();
}

QRectF AlertWidget::closeRect() const { return QRectF(width() - 30, 10, 20, 20); }

void AlertWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QColor a = accent();
    QColor bg, fg, border;
    if (m_style == QLatin1String("filled")) { bg = a; fg = onColor(a); border = a; }
    else if (m_style == QLatin1String("outline")) { bg = Qt::white; fg = textColor(); border = a; }
    else { bg = soft(a, 0.1); fg = textColor(); border = soft(a, 0.3); }
    p.setPen(QPen(border, 1));
    p.setBrush(bg);
    p.drawRoundedRect(r, 10, 10);
    if (m_style == QLatin1String("accentBar")) {
        QPainterPath clip;
        clip.addRoundedRect(r, 10, 10);
        p.save();
        p.setClipPath(clip);
        p.fillRect(QRectF(r.left(), r.top(), 4, r.height()), a);
        p.restore();
    }
    QString icon = m_icon;
    if (icon.isEmpty()) {
        const QString v = m_variant.toLower();
        icon = v == QLatin1String("success") ? QStringLiteral("circle-check") : v == QLatin1String("warning") ? QStringLiteral("triangle-exclamation-point")
             : v == QLatin1String("danger") || v == QLatin1String("error") ? QStringLiteral("circle-x") : QStringLiteral("info");
    }
    QColor ic = m_style == QLatin1String("filled") ? fg : a;
    IconSet::paint(&p, icon, QRectF(14, qMin<qreal>(14, (height() - 20) / 2.0), 20, 20), ic, 2.0);
    qreal left = 44, right = width() - (m_closable ? 40 : 14);
    QFont tf = scaled(font(), 1.0, true);
    QFontMetricsF tfm(tf);
    QFontMetricsF bfm(font());
    qreal y = 12;
    if (m_title.isEmpty() || m_textValue.isEmpty()) {
        qreal oneLine = (m_title.isEmpty() ? bfm : tfm).height();
        y = qMax<qreal>(8, (height() - oneLine) / 2);
        if (!m_textValue.isEmpty() && textW(bfm, m_textValue) > right - left) y = 12;
    }
    if (!m_title.isEmpty()) {
        p.setFont(tf);
        p.setPen(m_style == QLatin1String("filled") ? fg : a.darker(135));
        p.drawText(QRectF(left, y, right - left, tfm.height()), Qt::AlignLeft | Qt::AlignVCenter, tfm.elidedText(m_title, Qt::ElideRight, right - left));
        y += tfm.height() + 2;
    }
    if (!m_textValue.isEmpty()) {
        p.setFont(font());
        p.setPen(m_style == QLatin1String("filled") ? fg : textColor().lighter(125));
        p.drawText(QRectF(left, y, right - left, height() - y - 6), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_textValue);
    }
    if (m_closable) IconSet::paint(&p, QStringLiteral("x"), closeRect().adjusted(3, 3, -3, -3), m_style == QLatin1String("filled") ? fg : mutedColor(), 2.2);
}

void AlertWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_closable && e->button() == Qt::LeftButton && closeRect().adjusted(-4, -4, 4, 4).contains(e->pos())) {
        hide();
        emit closed();
        return;
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Breadcrumb
BreadcrumbWidget::BreadcrumbWidget(QWidget *parent) : ModernBase(parent) { setMouseTracking(true); }

QVector<QRectF> BreadcrumbWidget::rects() const
{
    QVector<QRectF> out;
    QFontMetricsF fm(scaled(font(), 1.0, true));
    qreal x = 0;
    for (int i = 0; i < m_items.size(); ++i) {
        qreal w = textW(fm, m_items.at(i)) + 8;
        out << QRectF(x, 0, w, height());
        x += w + 22;
    }
    return out;
}

void BreadcrumbWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QVector<QRectF> rs = rects();
    for (int i = 0; i < rs.size(); ++i) {
        bool last = i == rs.size() - 1;
        QFont f = last ? scaled(font(), 1.0, true) : font();
        if (i == m_hover && !last) f.setUnderline(true);
        p.setFont(f);
        p.setPen(last ? textColor() : i == m_hover ? accent() : mutedColor());
        p.drawText(rs.at(i), Qt::AlignVCenter | Qt::AlignLeft, m_items.at(i));
        if (!last) {
            QRectF sr(rs.at(i).right() + 3, height() / 2.0 - 7, 14, 14);
            if (m_sep == QLatin1String("slash")) { p.setPen(QColor(0xB0, 0xB8, 0xC4)); p.drawText(sr, Qt::AlignCenter, QStringLiteral("/")); }
            else if (m_sep == QLatin1String("dot")) { p.setPen(Qt::NoPen); p.setBrush(QColor(0xB0, 0xB8, 0xC4)); p.drawEllipse(sr.center(), 2, 2); }
            else IconSet::paint(&p, QStringLiteral("chevron-right"), sr, QColor(0xA0, 0xA8, 0xB4), 2.0);
        }
    }
}

void BreadcrumbWidget::mouseMoveEvent(QMouseEvent *e)
{
    int h = -1;
    QVector<QRectF> rs = rects();
    for (int i = 0; i + 1 < rs.size(); ++i) if (rs.at(i).contains(e->pos())) h = i;
    if (h != m_hover) { m_hover = h; setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
}

void BreadcrumbWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        QVector<QRectF> rs = rects();
        for (int i = 0; i < rs.size(); ++i) if (rs.at(i).contains(e->pos())) { emit itemClicked(i, m_items.at(i)); break; }
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Colour picker
ColorPickerWidget::ColorPickerWidget(QWidget *parent) : ModernBase(parent) { setCursor(Qt::PointingHandCursor); }

void ColorPickerWidget::setColor(const QColor &c)
{
    if (!c.isValid() || c == m_color) return;
    m_color = c;
    update();
    emit changed(m_color.name().toUpper());
}

void ColorPickerWidget::pick()
{
    QColor c = QColorDialog::getColor(m_color, window(), tr("Choose a colour"));
    if (c.isValid()) setColor(c);
}

void ColorPickerWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(QColor(0xC6, 0xCE, 0xDA), 1));
    p.setBrush(Qt::white);
    p.drawRoundedRect(r, 6, 6);
    qreal s = r.height() - 8;
    QRectF sw(r.left() + 4, r.top() + 4, m_showName ? s : r.width() - 8, s);
    p.setPen(QPen(m_color.darker(115), 1));
    p.setBrush(m_color);
    p.drawRoundedRect(sw, 4, 4);
    if (m_showName) {
        const bool icon = r.width() > 140;
        p.setPen(textColor());
        p.drawText(QRectF(sw.right() + 8, r.top(), r.right() - sw.right() - (icon ? 30 : 10), r.height()), Qt::AlignVCenter | Qt::AlignLeft, m_color.name().toUpper());
        if (icon) IconSet::paint(&p, QStringLiteral("palette"), QRectF(r.right() - 22, r.center().y() - 8, 16, 16), mutedColor(), 2.0);
    }
}

void ColorPickerWidget::mouseReleaseEvent(QMouseEvent *e)
{
    ModernBase::mouseReleaseEvent(e);
    if (m_interactive && isEnabled() && e->button() == Qt::LeftButton && rect().contains(e->pos())) pick();
}

// ---------------------------------------------------------------- Card list
namespace {
class CardListDelegate : public QStyledItemDelegate {
public:
    explicit CardListDelegate(CardListWidget *list) : QStyledItemDelegate(list), m_list(list) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(100, m_list->rowHeightHint()); }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        QRectF r = QRectF(opt.rect).adjusted(4, 3, -4, -3);
        QStringList f = index.data(Qt::UserRole).toStringList();
        const QString title = f.value(0), sub = f.value(1), value = f.value(2), icon = f.value(3);
        const QColor a = m_list->accent();
        bool sel = opt.state & QStyle::State_Selected, hover = opt.state & QStyle::State_MouseOver;
        p->setPen(QPen(sel ? soft(a, 0.45) : QColor(0xE6, 0xEA, 0xF0), 1));
        p->setBrush(sel ? soft(a, 0.1) : hover ? QColor(0xF8, 0xFA, 0xFC) : QColor(Qt::white));
        p->drawRoundedRect(r, 10, 10);
        qreal x = r.left() + 12;
        qreal d = qMin<qreal>(r.height() - 16, 36);
        QRectF lead(x, r.center().y() - d / 2, d, d);
        const QString mode = m_list->leading();
        if (mode == QLatin1String("avatar")) {
            QColor c = colorForText(title);
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawEllipse(lead);
            QFont af = opt.font;
            af.setPixelSize(int(d * 0.38));
            af.setWeight(QFont::DemiBold);
            p->setFont(af);
            p->setPen(Qt::white);
            p->drawText(lead, Qt::AlignCenter, initials(title));
            x += d + 12;
        } else if (mode == QLatin1String("icon")) {
            p->setPen(Qt::NoPen);
            p->setBrush(soft(a, 0.14));
            p->drawRoundedRect(lead, 9, 9);
            IconSet::paint(p, icon.isEmpty() ? QStringLiteral("file-text") : icon, lead.adjusted(d * 0.24, d * 0.24, -d * 0.24, -d * 0.24), a, 2.0);
            x += d + 12;
        } else if (mode == QLatin1String("number")) {
            QFont nf = opt.font;
            nf.setWeight(QFont::DemiBold);
            p->setFont(nf);
            p->setPen(a);
            p->drawText(lead, Qt::AlignCenter, QString::number(index.row() + 1));
            x += d + 8;
        }
        QFont tf = opt.font;
        tf.setWeight(QFont::DemiBold);
        QFontMetricsF tfm(tf), sfm(opt.font);
        qreal vw = value.isEmpty() ? 0 : textW(QFontMetricsF(tf), value) + 16;
        qreal right = r.right() - 12 - vw;
        qreal total = tfm.height() + (sub.isEmpty() ? 0 : sfm.height());
        qreal y = r.center().y() - total / 2;
        p->setFont(tf);
        p->setPen(QColor(0x1D, 0x24, 0x33));
        p->drawText(QRectF(x, y, right - x, tfm.height()), Qt::AlignLeft | Qt::AlignVCenter, tfm.elidedText(title, Qt::ElideRight, right - x));
        if (!sub.isEmpty()) {
            p->setFont(opt.font);
            p->setPen(QColor(0x66, 0x71, 0x85));
            p->drawText(QRectF(x, y + tfm.height(), right - x, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter, sfm.elidedText(sub, Qt::ElideRight, right - x));
        }
        if (!value.isEmpty()) {
            p->setFont(tf);
            p->setPen(a.darker(115));
            p->drawText(QRectF(right, r.top(), vw, r.height()), Qt::AlignRight | Qt::AlignVCenter, value);
        }
        p->restore();
    }
private:
    CardListWidget *m_list;
};
} // namespace

CardListWidget::CardListWidget(QWidget *parent) : QListWidget(parent)
{
    setItemDelegate(new CardListDelegate(this));
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setSpacing(0);
    setUniformItemSizes(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setStyleSheet(QStringLiteral("CardListWidget { background: transparent; border: none; } CardListWidget::item { border: none; background: transparent; }"));
    connect(this, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) emit rowSelected(row, item(row)->data(Qt::UserRole).toStringList().value(0));
    });
}

void CardListWidget::setRows(const QList<QStringList> &rows)
{
    blockSignals(true);
    clear();
    foreach (const QStringList &r, rows) {
        QListWidgetItem *it = new QListWidgetItem(r.value(0), this);
        it->setData(Qt::UserRole, r);
        it->setSizeHint(QSize(100, m_rowHeight));
    }
    blockSignals(false);
}

void CardListWidget::setItemsText(const QStringList &items)
{
    QList<QStringList> rows;
    foreach (const QString &s, items) {
        QStringList f;
        foreach (const QString &x, s.split(QLatin1Char('|'))) f << x.trimmed();
        rows << f;
    }
    setRows(rows);
}

QList<QStringList> CardListWidget::rows() const
{
    QList<QStringList> out;
    for (int i = 0; i < count(); ++i) out << item(i)->data(Qt::UserRole).toStringList();
    return out;
}

void CardListWidget::setRowHeight(int h)
{
    m_rowHeight = qBound(28, h, 200);
    for (int i = 0; i < count(); ++i) item(i)->setSizeHint(QSize(100, m_rowHeight));
    doItemsLayout();
}

QString CardListWidget::selectedTitle() const
{
    return currentItem() ? currentItem()->data(Qt::UserRole).toStringList().value(0) : QString();
}

// ---------------------------------------------------------------- App bar
AppBarWidget::AppBarWidget(QWidget *parent) : ModernBase(parent)
{
    m_accent = QColor(0x1E, 0x3A, 0x8A);
    setMouseTracking(true);
}

QVector<QRectF> AppBarWidget::actionRects() const
{
    QVector<QRectF> out;
    QFontMetricsF fm(scaled(font(), 1.0, true));
    qreal x = width() - 14;
    qreal h = qMin<qreal>(34, height() - 16);
    for (int i = m_actions.size() - 1; i >= 0; --i) {
        const QString text = m_actions.at(i).section(QLatin1Char('|'), 0, 0).trimmed();
        const QString icon = m_actions.at(i).section(QLatin1Char('|'), 1, 1).trimmed();
        qreal w = (text.isEmpty() ? 0 : textW(fm, text) + 24) + (icon.isEmpty() ? 0 : (text.isEmpty() ? h : 22));
        x -= w;
        out.prepend(QRectF(x, (height() - h) / 2, w, h));
        x -= 8;
    }
    return out;
}

void AppBarWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRectF r = QRectF(rect());
    const QColor a = accent();
    const bool light = m_style == QLatin1String("light");
    QPainterPath path;
    path.addRoundedRect(r, m_radius, m_radius);
    if (light) {
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawPath(path);
        p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 1));
        p.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));
    } else {
        QLinearGradient g(r.topLeft(), r.topRight());
        g.setColorAt(0, a);
        g.setColorAt(1, m_style == QLatin1String("gradient") ? QColor::fromHsv((a.hsvHue() + 28) % 360, qMin(255, a.hsvSaturation()), qMin(255, a.value() + 40)) : a);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(path);
    }
    QColor fg = m_text.isValid() ? m_text : light ? textColor() : onColor(a);
    QColor sub = fg;
    sub.setAlphaF(0.72);
    qreal x = 20;
    if (!m_icon.isEmpty()) {
        qreal d = qMin<qreal>(36, height() - 20);
        QRectF ir(x, (height() - d) / 2, d, d);
        p.setPen(Qt::NoPen);
        p.setBrush(light ? soft(a, 0.14) : QColor(255, 255, 255, 38));
        p.drawRoundedRect(ir, 10, 10);
        IconSet::paint(&p, m_icon, ir.adjusted(d * 0.22, d * 0.22, -d * 0.22, -d * 0.22), light ? a : fg, 2.0);
        x += d + 12;
    }
    QVector<QRectF> ar = actionRects();
    qreal right = ar.isEmpty() ? width() - 16 : ar.first().left() - 12;
    QFont tf = font();
    tf.setPixelSize(qBound(13, int(height() * 0.3), 24));
    tf.setWeight(QFont::Bold);
    QFontMetricsF tfm(tf), sfm(font());
    qreal total = tfm.height() + (m_subtitle.isEmpty() ? 0 : sfm.height());
    qreal y = (height() - total) / 2;
    p.setFont(tf);
    p.setPen(fg);
    p.drawText(QRectF(x, y, right - x, tfm.height()), Qt::AlignLeft | Qt::AlignVCenter, tfm.elidedText(m_title, Qt::ElideRight, right - x));
    if (!m_subtitle.isEmpty()) {
        p.setFont(font());
        p.setPen(light ? mutedColor() : sub);
        p.drawText(QRectF(x, y + tfm.height(), right - x, sfm.height()), Qt::AlignLeft | Qt::AlignVCenter, sfm.elidedText(m_subtitle, Qt::ElideRight, right - x));
    }
    QFont bf = scaled(font(), 1.0, true);
    for (int i = 0; i < ar.size(); ++i) {
        const QRectF br = ar.at(i);
        const QString text = m_actions.at(i).section(QLatin1Char('|'), 0, 0).trimmed();
        const QString icon = m_actions.at(i).section(QLatin1Char('|'), 1, 1).trimmed();
        bool primary = i == ar.size() - 1 && !text.isEmpty();
        QColor bbg = light ? (primary ? a : soft(a, i == m_hover ? 0.16 : 0.08)) : QColor(255, 255, 255, primary ? (i == m_hover ? 255 : 240) : (i == m_hover ? 60 : 34));
        QColor bfg = light ? (primary ? onColor(a) : a.darker(110)) : (primary ? a.darker(105) : fg);
        p.setPen(Qt::NoPen);
        p.setBrush(bbg);
        p.drawRoundedRect(br, 8, 8);
        qreal tx = br.left() + 12;
        if (!icon.isEmpty()) {
            QRectF ir = text.isEmpty() ? br.adjusted(br.height() * 0.26, br.height() * 0.26, -br.height() * 0.26, -br.height() * 0.26)
                                       : QRectF(tx - 2, br.center().y() - 8, 16, 16);
            IconSet::paint(&p, icon, ir, bfg, 2.0);
            tx += 20;
        }
        if (!text.isEmpty()) {
            p.setFont(bf);
            p.setPen(bfg);
            p.drawText(QRectF(tx, br.top(), br.right() - tx - 8, br.height()), Qt::AlignVCenter | Qt::AlignLeft, text);
        }
    }
}

void AppBarWidget::mouseMoveEvent(QMouseEvent *e)
{
    int h = -1;
    QVector<QRectF> ar = actionRects();
    for (int i = 0; i < ar.size(); ++i) if (ar.at(i).contains(e->pos())) h = i;
    if (h != m_hover) { m_hover = h; setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor); update(); }
}

void AppBarWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        QVector<QRectF> ar = actionRects();
        for (int i = 0; i < ar.size(); ++i)
            if (ar.at(i).contains(e->pos())) { emit actionClicked(m_actions.at(i).section(QLatin1Char('|'), 0, 0).trimmed()); return; }
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- Timeline
TimelineWidget::TimelineWidget(QWidget *parent) : ModernBase(parent) {}

void TimelineWidget::setItemsText(const QStringList &items)
{
    QList<QStringList> rows;
    foreach (const QString &s, items) {
        QStringList f;
        foreach (const QString &x, s.split(QLatin1Char('|'))) f << x.trimmed();
        rows << f;
    }
    setRows(rows);
}

void TimelineWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont tf = scaled(font(), 1.0, true);
    QFontMetricsF tfm(tf), sfm(font());
    const qreal rowH = tfm.height() + sfm.height() * 2 + 14;
    const QColor a = accent();
    for (int i = 0; i < m_rows.size(); ++i) {
        const QStringList &f = m_rows.at(i);
        qreal y = 4 + i * rowH;
        if (y > height()) break;
        if (i + 1 < m_rows.size()) {
            p.setPen(QPen(QColor(0xE3, 0xE8, 0xEF), 2));
            p.drawLine(QPointF(9, y + 14), QPointF(9, y + rowH + 2));
        }
        p.setPen(QPen(i == 0 ? a : QColor(0xCB, 0xD2, 0xDC), 2));
        p.setBrush(i == 0 ? a : QColor(Qt::white));
        p.drawEllipse(QPointF(9, y + 8), 5.5, 5.5);
        qreal x = 28;
        p.setFont(tf);
        p.setPen(textColor());
        QString time = f.value(1);
        qreal tw = time.isEmpty() ? 0 : textW(sfm, time) + 10;
        p.drawText(QRectF(x, y, width() - x - tw, tfm.height()), Qt::AlignLeft | Qt::AlignVCenter, tfm.elidedText(f.value(0), Qt::ElideRight, width() - x - tw));
        if (!time.isEmpty()) {
            p.setFont(font());
            p.setPen(mutedColor());
            p.drawText(QRectF(width() - tw, y, tw, tfm.height()), Qt::AlignRight | Qt::AlignVCenter, time);
        }
        if (!f.value(2).isEmpty()) {
            p.setFont(font());
            p.setPen(textColor().lighter(140));
            p.drawText(QRectF(x, y + tfm.height() + 2, width() - x, sfm.height() * 2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, f.value(2));
        }
    }
    if (m_rows.isEmpty()) {
        p.setPen(mutedColor());
        p.drawText(rect(), Qt::AlignCenter, tr("(no events)"));
    }
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        QFontMetricsF tfm(scaled(font(), 1.0, true)), sfm(font());
        const qreal rowH = tfm.height() + sfm.height() * 2 + 14;
        int i = int((e->pos().y() - 4) / rowH);
        if (i >= 0 && i < m_rows.size()) emit itemClicked(i, m_rows.at(i).value(0));
    }
    ModernBase::mouseReleaseEvent(e);
}

// ---------------------------------------------------------------- factory
#include "project.h"
#include "widgetfactory.h"
#include "widgetregistry.h"

namespace {
QVariant mprop(const WidgetItem &item, const char *key)
{
    const QString k = QLatin1String(key);
    if (item.props.contains(k)) return item.props.value(k);
    const WidgetType *wt = WidgetRegistry::instance().type(item.type);
    const PropDef *pd = wt ? wt->prop(k) : 0;
    return pd ? pd->def : QVariant();
}

QColor colorProp(const WidgetItem &item, const char *key, const QColor &fallback)
{
    QColor c(mprop(item, key).toString().trimmed());
    return c.isValid() ? c : fallback;
}

QStringList listOf(const QVariantList &items)
{
    QStringList s;
    foreach (const QVariant &v, items) s << v.toString();
    return s;
}
} // namespace

namespace ModernFactory {

bool isModern(const QString &t)
{
    static const QStringList types = QStringList() << "Tags" << "Badge" << "Avatar" << "Icon" << "Alert" << "ProgressRing" << "Spinner"
                                                   << "Timeline" << "Card" << "AppBar" << "TabBar" << "Steps" << "Breadcrumb" << "Accordion"
                                                   << "Rating" << "ColorPicker" << "CardList" << "QrCode" << "QrScanner";
    return types.contains(t);
}

QWidget *create(const QString &t, QWidget *parent)
{
    if (t == QLatin1String("Tags")) return new ChipsWidget(parent);
    if (t == QLatin1String("Badge")) return new BadgeWidget(parent);
    if (t == QLatin1String("Avatar")) return new AvatarWidget(parent);
    if (t == QLatin1String("Icon")) return new IconWidget(parent);
    if (t == QLatin1String("Alert")) return new AlertWidget(parent);
    if (t == QLatin1String("ProgressRing")) return new ProgressRingWidget(parent);
    if (t == QLatin1String("Spinner")) return new SpinnerWidget(parent);
    if (t == QLatin1String("Timeline")) return new TimelineWidget(parent);
    if (t == QLatin1String("Card")) return new CardWidget(parent);
    if (t == QLatin1String("AppBar")) return new AppBarWidget(parent);
    if (t == QLatin1String("TabBar")) return new TabBarWidget(parent);
    if (t == QLatin1String("Steps")) return new StepsWidget(parent);
    if (t == QLatin1String("Breadcrumb")) return new BreadcrumbWidget(parent);
    if (t == QLatin1String("Accordion")) return new AccordionWidget(parent);
    if (t == QLatin1String("Rating")) return new RatingWidget(parent);
    if (t == QLatin1String("ColorPicker")) return new ColorPickerWidget(parent);
    if (t == QLatin1String("CardList")) return new CardListWidget(parent);
    if (t == QLatin1String("QrCode")) return new QrCodeWidget(parent);
    if (t == QLatin1String("QrScanner")) return new QrScannerWidget(parent);
    return 0;
}

bool apply(QWidget *w, const WidgetItem &item, bool designMode, const QString &baseCss)
{
    const QString &t = item.type;
    if (!isModern(t)) return false;
    const QColor blue(0x2F, 0x6B, 0xED);
    // colours from the common Appearance properties
    QColor textColor(mprop(item, "textColor").toString());
    QColor background(mprop(item, "background").toString());
    if (ModernBase *mb = qobject_cast<ModernBase *>(w)) {
        mb->setTextColor(textColor.isValid() ? textColor : QColor());
        mb->setCursor(Qt::ArrowCursor);
    }
#define S(k) mprop(item, k).toString()
#define I(k) mprop(item, k).toInt()
#define D(k) mprop(item, k).toDouble()
#define B(k) mprop(item, k).toBool()
#define L(k) ModernUi::splitItems(mprop(item, k))
    if (t == QLatin1String("Tags")) {
        ChipsWidget *c = static_cast<ChipsWidget *>(w);
        c->setAccent(colorProp(item, "accent", blue));
        if (!w->property("sgabItemsFromDb").toBool()) c->setItems(L("items"));
        c->setSelectionMode(S("selectable"));
        c->setSelected(L("selected"));
        c->setRemovable(B("removable"));
        c->setEditable(B("editable"));
        c->setPlaceholder(S("placeholder"));
        c->setChipStyle(S("chipStyle"));
    } else if (t == QLatin1String("Badge")) {
        BadgeWidget *b = static_cast<BadgeWidget *>(w);
        b->setText(S("text"));
        b->setAccent(colorProp(item, "accent", variantColor(S("variant"))));
        b->setBadgeStyle(S("badgeStyle"));
        b->setIconName(S("icon"));
        const QString a = S("alignment");
        b->setAlignment(a == QLatin1String("center") ? Qt::AlignHCenter : a == QLatin1String("right") ? Qt::AlignRight : Qt::AlignLeft);
    } else if (t == QLatin1String("Avatar")) {
        AvatarWidget *a = static_cast<AvatarWidget *>(w);
        a->setName(S("text"));
        a->setSubtitle(S("subtitle"));
        QString path = S("imagePath");
        a->setImagePath(WidgetFactory::resolvePath(path));
        a->setShape(S("shape"));
        a->setStatus(S("status"));
        a->setShowName(B("showName"));
        a->setAccent(colorProp(item, "accent", QColor()));
    } else if (t == QLatin1String("Icon")) {
        IconWidget *ic = static_cast<IconWidget *>(w);
        ic->setIconName(S("icon"));
        ic->setAccent(colorProp(item, "accent", blue));
        ic->setTile(S("tile"));
        ic->setStroke(D("strokeWidth") > 0 ? D("strokeWidth") : 2.0);
    } else if (t == QLatin1String("Alert")) {
        AlertWidget *a = static_cast<AlertWidget *>(w);
        a->setTitle(S("title"));
        a->setText(S("text"));
        a->setVariant(S("variant"));
        a->setAlertStyle(S("alertStyle"));
        a->setClosable(B("closable"));
        a->setIconName(S("icon"));
    } else if (t == QLatin1String("ProgressRing")) {
        ProgressRingWidget *r = static_cast<ProgressRingWidget *>(w);
        r->setRange(D("minimum"), D("maximum"));
        r->setValue(D("value"));
        r->setTitle(S("title"));
        r->setShowPercent(B("showPercent"));
        r->setSuffix(S("suffix"));
        r->setDecimals(I("decimals"));
        r->setThickness(I("thickness"));
        r->setAccent(colorProp(item, "accent", blue));
    } else if (t == QLatin1String("Spinner")) {
        SpinnerWidget *s = static_cast<SpinnerWidget *>(w);
        s->setAccent(colorProp(item, "accent", blue));
        s->setText(S("text"));
        s->setRunning(B("running"));
    } else if (t == QLatin1String("Timeline")) {
        TimelineWidget *tl = static_cast<TimelineWidget *>(w);
        tl->setAccent(colorProp(item, "accent", blue));
        if (S("bindQuery").trimmed().isEmpty() || designMode) tl->setItemsText(L("items"));
    } else if (t == QLatin1String("Card")) {
        CardWidget *c = static_cast<CardWidget *>(w);
        c->setTitle(S("title"));
        c->setSubtitle(S("subtitle"));
        c->setBody(S("text"));
        c->setIconName(S("icon"));
        c->setElevation(I("elevation"));
        c->setRadius(I("radius"));
        c->setHeaderStyle(S("headerStyle"));
        c->setAccent(colorProp(item, "accent", blue));
        c->setSurface(background.isValid() ? background : QColor());
    } else if (t == QLatin1String("AppBar")) {
        AppBarWidget *a = static_cast<AppBarWidget *>(w);
        a->setTitle(S("title"));
        a->setSubtitle(S("subtitle"));
        a->setIconName(S("icon"));
        a->setActions(L("actions"));
        a->setBarStyle(S("barStyle"));
        a->setRadius(I("radius"));
        a->setAccent(colorProp(item, "accent", background.isValid() ? background : QColor(0x1E, 0x3A, 0x8A)));
    } else if (t == QLatin1String("TabBar")) {
        TabBarWidget *tb = static_cast<TabBarWidget *>(w);
        tb->blockSignals(true);
        if (!w->property("sgabItemsFromDb").toBool()) tb->setItems(L("items"));
        tb->setCurrent(qBound(-1, I("current"), tb->items().size() - 1));
        tb->blockSignals(false);
        tb->setTabStyle(S("tabStyle"));
        tb->setAccent(colorProp(item, "accent", blue));
    } else if (t == QLatin1String("Steps")) {
        StepsWidget *s = static_cast<StepsWidget *>(w);
        s->blockSignals(true);
        s->setSteps(L("items"));
        s->setCurrent(I("current"));
        s->blockSignals(false);
        s->setClickable(B("clickable") && !designMode);
        s->setVertical(S("orientation") == QLatin1String("vertical"));
        s->setAccent(colorProp(item, "accent", blue));
    } else if (t == QLatin1String("Breadcrumb")) {
        BreadcrumbWidget *b = static_cast<BreadcrumbWidget *>(w);
        QStringList parts = L("items");
        if (parts.size() == 1 && parts.first().contains(QLatin1Char('/'))) parts = parts.first().split(QLatin1Char('/'), SGAB_SKIP_EMPTY);
        b->setItems(parts);
        b->setSeparator(S("separator"));
        b->setAccent(colorProp(item, "accent", blue));
    } else if (t == QLatin1String("Accordion")) {
        AccordionWidget *a = static_cast<AccordionWidget *>(w);
        a->blockSignals(true);
        a->setAllowMultiple(B("allowMultiple"));
        a->setSections(L("items"));
        a->setOpen(I("open"));
        a->blockSignals(false);
        a->setAccent(colorProp(item, "accent", blue));
    } else if (t == QLatin1String("Rating")) {
        RatingWidget *r = static_cast<RatingWidget *>(w);
        r->blockSignals(true);
        r->setMaximum(qMax(1, I("maximum")));
        r->setAllowHalf(B("allowHalf"));
        r->setValue(D("value"));
        r->blockSignals(false);
        r->setReadOnly(B("readOnly") || designMode);
        r->setShowValue(B("showValue"));
        r->setIconName(S("shape").isEmpty() ? QStringLiteral("star") : S("shape"));
        r->setAccent(colorProp(item, "accent", QColor(0xF5, 0x9E, 0x0B)));
    } else if (t == QLatin1String("ColorPicker")) {
        ColorPickerWidget *c = static_cast<ColorPickerWidget *>(w);
        c->blockSignals(true);
        c->setColor(QColor(S("value")));
        c->blockSignals(false);
        c->setShowName(B("showName"));
        c->setInteractive(!designMode);
        c->setCursor(designMode ? Qt::ArrowCursor : Qt::PointingHandCursor);
    } else if (t == QLatin1String("CardList")) {
        CardListWidget *l = static_cast<CardListWidget *>(w);
        l->setAccent(colorProp(item, "accent", blue));
        l->setLeading(S("leading"));
        l->setRowHeight(I("rowHeight") > 0 ? I("rowHeight") : 60);
        l->setProperty("sgabPrefix", S("prefix"));
        if (S("bindQuery").trimmed().isEmpty() || designMode) l->setItemsText(L("items"));
    } else if (t == QLatin1String("QrCode")) {
        QrCodeWidget *q = static_cast<QrCodeWidget *>(w);
        QVariantMap o;
        foreach (const char *k, QList<const char *>() << "colorMode" << "codeColor" << "codeColor2" << "eyeColor" << "backColor" << "shape" << "logo" << "level")
            o.insert(QLatin1String(k), mprop(item, k));
        q->setDesignMode(designMode);
        q->setStyle(QrTools::styleFrom(o));
        const bool bound = !S("bindQuery").trimmed().isEmpty() || (!S("bindTable").trimmed().isEmpty() && !S("bindColumn").trimmed().isEmpty());
        q->setFormat(bound ? S("format") : QStringLiteral("{0}"));
        q->setText(S("text"));
        q->setCaption(S("caption"));
        const QString problem = designMode ? (q->problem().isEmpty() ? Qr::colorProblem(q->codeStyle()) : q->problem()) : QString();
        if (!problem.isEmpty()) q->setToolTip(problem);
    } else if (t == QLatin1String("QrScanner")) {
        QrScannerWidget *q = static_cast<QrScannerWidget *>(w);
        q->setDesignMode(designMode);
        q->setScannerAccent(colorProp(item, "accent", blue));
        q->setPlaceholder(S("placeholder"));
        q->setAllowPictures(B("allowPictures"));
        q->setBeep(B("beep"));
        q->setShowResult(B("showResult"));
        if (QrScannerWidget::cameraSupported()) {
            q->setAllowCamera(B("allowCamera"));
            q->setKeepScanning(B("keepScanning"));
            q->setAutoStart(B("autoStart"));
        }
    }
#undef S
#undef I
#undef D
#undef B
#undef L
    // the font settings of the Appearance group; colours are drawn by the widgets themselves
    QString css;
    if (t == QLatin1String("CardList")) css = QStringLiteral("CardListWidget { background: transparent; border: none; }");
    if (background.isValid() && t != QLatin1String("Card") && t != QLatin1String("AppBar") && t != QLatin1String("CardList"))
        w->setAutoFillBackground(true), w->setStyleSheet(QString());
    QString user = mprop(item, "styleSheet").toString();
    if (!user.isEmpty()) css += user;
    w->setStyleSheet(css);
    if (background.isValid() && t != QLatin1String("Card") && t != QLatin1String("AppBar")) {
        QPalette p = w->palette();
        p.setColor(QPalette::Window, background);
        w->setPalette(p);
        w->setAutoFillBackground(true);
    } else {
        w->setAutoFillBackground(false);
    }
    Q_UNUSED(baseCss);
    return true;
}

bool value(QWidget *w, QVariant *out)
{
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) { *out = c->valueText(); return true; }
    if (BadgeWidget *b = qobject_cast<BadgeWidget *>(w)) { *out = b->text(); return true; }
    if (AvatarWidget *a = qobject_cast<AvatarWidget *>(w)) { *out = a->name(); return true; }
    if (IconWidget *i = qobject_cast<IconWidget *>(w)) { *out = i->iconName(); return true; }
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { *out = a->text(); return true; }
    if (ProgressRingWidget *r = qobject_cast<ProgressRingWidget *>(w)) { *out = r->value(); return true; }
    if (SpinnerWidget *s = qobject_cast<SpinnerWidget *>(w)) { *out = s->isRunning(); return true; }
    if (TimelineWidget *t = qobject_cast<TimelineWidget *>(w)) { *out = t->rows().isEmpty() ? QString() : t->rows().first().value(0); return true; }
    if (CardWidget *c = qobject_cast<CardWidget *>(w)) { *out = c->title(); return true; }
    if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) { *out = a->title(); return true; }
    if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) { *out = t->currentText(); return true; }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) { *out = s->current(); return true; }
    if (BreadcrumbWidget *b = qobject_cast<BreadcrumbWidget *>(w)) { *out = b->items().join(QLatin1Char('/')); return true; }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) { *out = a->openIndex(); return true; }
    if (RatingWidget *r = qobject_cast<RatingWidget *>(w)) { *out = r->value(); return true; }
    if (ColorPickerWidget *c = qobject_cast<ColorPickerWidget *>(w)) { *out = c->color().name().toUpper(); return true; }
    if (CardListWidget *l = qobject_cast<CardListWidget *>(w)) { *out = l->selectedTitle(); return true; }
    if (QrCodeWidget *q = qobject_cast<QrCodeWidget *>(w)) { *out = q->text(); return true; }
    if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w)) { *out = q->value(); return true; }
    return false;
}

bool setValue(QWidget *w, const QVariant &v)
{
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) {
        QStringList l = ModernUi::splitItems(v);
        if (c->selectionMode() == QLatin1String("none")) c->setItems(l); else c->setSelected(l);
        return true;
    }
    if (BadgeWidget *b = qobject_cast<BadgeWidget *>(w)) { b->setText(v.toString()); return true; }
    if (AvatarWidget *a = qobject_cast<AvatarWidget *>(w)) { a->setName(v.toString()); return true; }
    if (IconWidget *i = qobject_cast<IconWidget *>(w)) { i->setIconName(v.toString()); return true; }
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { a->setText(v.toString()); a->show(); return true; }
    if (ProgressRingWidget *r = qobject_cast<ProgressRingWidget *>(w)) { r->setValue(v.toDouble()); return true; }
    if (SpinnerWidget *s = qobject_cast<SpinnerWidget *>(w)) {
        QString x = v.toString().toLower();
        s->setRunning(v.type() == QVariant::Bool ? v.toBool() : (x == QLatin1String("1") || x == QLatin1String("true") || x == QLatin1String("yes")));
        return true;
    }
    if (TimelineWidget *t = qobject_cast<TimelineWidget *>(w)) { t->setItemsText(ModernUi::splitItems(v)); return true; }
    if (CardWidget *c = qobject_cast<CardWidget *>(w)) { c->setTitle(v.toString()); return true; }
    if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) { a->setTitle(v.toString()); return true; }
    if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) {
        bool num = false;
        int i = v.toInt(&num);
        if (v.type() == QVariant::String) { i = t->items().indexOf(v.toString()); num = i >= 0; }
        if (num) t->setCurrent(i);
        return true;
    }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) {
        int i = v.type() == QVariant::String && s->steps().contains(v.toString()) ? s->steps().indexOf(v.toString()) : v.toInt();
        s->setCurrent(i);
        return true;
    }
    if (BreadcrumbWidget *b = qobject_cast<BreadcrumbWidget *>(w)) {
        QString s = v.toString();
        b->setItems(v.type() == QVariant::List || v.type() == QVariant::StringList ? ModernUi::splitItems(v) : s.split(QLatin1Char('/'), SGAB_SKIP_EMPTY));
        return true;
    }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) { a->setOpen(v.toInt()); return true; }
    if (RatingWidget *r = qobject_cast<RatingWidget *>(w)) { r->setValue(v.toDouble()); return true; }
    if (ColorPickerWidget *c = qobject_cast<ColorPickerWidget *>(w)) { c->setColor(QColor(v.toString())); return true; }
    if (QrCodeWidget *q = qobject_cast<QrCodeWidget *>(w)) { q->setText(v.toString()); return true; }
    if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w)) { q->setValue(v.toString()); return true; }
    if (CardListWidget *l = qobject_cast<CardListWidget *>(w)) {
        for (int i = 0; i < l->count(); ++i) if (l->item(i)->data(Qt::UserRole).toStringList().value(0) == v.toString()) { l->setCurrentRow(i); break; }
        return true;
    }
    return false;
}

bool text(QWidget *w, QString *out)
{
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { *out = a->text(); return true; }
    if (SpinnerWidget *s = qobject_cast<SpinnerWidget *>(w)) { *out = s->text(); return true; }
    if (CardWidget *c = qobject_cast<CardWidget *>(w)) { *out = c->title(); return true; }
    if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) { *out = a->title(); return true; }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) { *out = s->steps().value(s->current()); return true; }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) { *out = a->sections().value(a->openIndex()).section(QLatin1Char('|'), 0, 0); return true; }
    if (RatingWidget *r = qobject_cast<RatingWidget *>(w)) { *out = QString::number(r->value()); return true; }
    if (ProgressRingWidget *r = qobject_cast<ProgressRingWidget *>(w)) { *out = QString::number(r->value()); return true; }
    QVariant v;
    if (value(w, &v)) { *out = v.toString(); return true; }
    return false;
}

bool setText(QWidget *w, const QString &t)
{
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { a->setText(t); a->show(); return true; }
    if (SpinnerWidget *s = qobject_cast<SpinnerWidget *>(w)) { s->setText(t); return true; }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) { if (s->steps().contains(t)) s->setCurrent(s->steps().indexOf(t)); return true; }
    if (TabBarWidget *tb = qobject_cast<TabBarWidget *>(w)) { if (tb->items().contains(t)) tb->setCurrent(tb->items().indexOf(t)); return true; }
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) { c->setItems(ModernUi::splitItems(t)); return true; }
    if (isModern(WidgetFactory::typeOf(w))) return setValue(w, t);
    return false;
}

bool items(QWidget *w, QVariantList *out)
{
    QStringList l;
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) l = c->items();
    else if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) l = t->items();
    else if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) l = s->steps();
    else if (BreadcrumbWidget *b = qobject_cast<BreadcrumbWidget *>(w)) l = b->items();
    else if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) l = a->sections();
    else if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) l = a->actions();
    else if (CardListWidget *c = qobject_cast<CardListWidget *>(w)) { foreach (const QStringList &r, c->rows()) l << r.join(QLatin1Char('|')); }
    else if (TimelineWidget *t = qobject_cast<TimelineWidget *>(w)) { foreach (const QStringList &r, t->rows()) l << r.join(QLatin1Char('|')); }
    else return false;
    foreach (const QString &s, l) *out << s;
    return true;
}

bool setItems(QWidget *w, const QVariantList &its)
{
    const QStringList l = listOf(its);
    if (ChipsWidget *c = qobject_cast<ChipsWidget *>(w)) c->setItems(l);
    else if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) t->setItems(l);
    else if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) s->setSteps(l);
    else if (BreadcrumbWidget *b = qobject_cast<BreadcrumbWidget *>(w)) b->setItems(l);
    else if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) a->setSections(l);
    else if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) a->setActions(l);
    else if (CardListWidget *c = qobject_cast<CardListWidget *>(w)) c->setItemsText(l);
    else if (TimelineWidget *t = qobject_cast<TimelineWidget *>(w)) t->setItemsText(l);
    else return false;
    return true;
}

bool title(QWidget *w, QString *out)
{
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { *out = a->title(); return true; }
    if (CardWidget *c = qobject_cast<CardWidget *>(w)) { *out = c->title(); return true; }
    if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) { *out = a->title(); return true; }
    return false;
}

bool setTitle(QWidget *w, const QString &t)
{
    if (AlertWidget *a = qobject_cast<AlertWidget *>(w)) { a->setTitle(t); return true; }
    if (CardWidget *c = qobject_cast<CardWidget *>(w)) { c->setTitle(t); return true; }
    if (AppBarWidget *a = qobject_cast<AppBarWidget *>(w)) { a->setTitle(t); return true; }
    if (ProgressRingWidget *r = qobject_cast<ProgressRingWidget *>(w)) { r->setTitle(t); return true; }
    return false;
}

bool currentIndex(QWidget *w, int *out)
{
    if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) { *out = t->current(); return true; }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) { *out = s->current(); return true; }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) { *out = a->openIndex(); return true; }
    if (CardListWidget *c = qobject_cast<CardListWidget *>(w)) { *out = c->currentRow(); return true; }
    return false;
}

bool setCurrentIndex(QWidget *w, int i)
{
    if (TabBarWidget *t = qobject_cast<TabBarWidget *>(w)) { t->setCurrent(i); return true; }
    if (StepsWidget *s = qobject_cast<StepsWidget *>(w)) { s->setCurrent(i); return true; }
    if (AccordionWidget *a = qobject_cast<AccordionWidget *>(w)) { a->setOpen(i); return true; }
    if (CardListWidget *c = qobject_cast<CardListWidget *>(w)) { c->setCurrentRow(i); return true; }
    return false;
}

bool setRows(QWidget *w, const QVector<QVariantList> &rows)
{
    QList<QStringList> out;
    foreach (const QVariantList &r, rows) {
        QStringList f;
        foreach (const QVariant &v, r) {
            const bool num = v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong;
            if (num && f.size() >= 2) {
                // numbers after the title and subtitle: grouped digits and the widget's prefix ($ 12,400)
                const QLocale en(QLocale::English);
                double d = v.toDouble();
                QString t = qAbs(d - qRound64(d)) < 1e-9 ? en.toString(qlonglong(qRound64(d))) : en.toString(d, 'f', 2);
                f << w->property("sgabPrefix").toString() + t;
            } else if (v.type() == QVariant::Double) {
                double d = v.toDouble();
                f << (qAbs(d - qRound64(d)) < 1e-9 ? QString::number(qRound64(d)) : QString::number(d, 'f', 2));
            } else f << v.toString();
        }
        out << f;
    }
    if (CardListWidget *c = qobject_cast<CardListWidget *>(w)) { c->setRows(out); return true; }
    if (TimelineWidget *t = qobject_cast<TimelineWidget *>(w)) { t->setRows(out); return true; }
    return false;
}

} // namespace ModernFactory

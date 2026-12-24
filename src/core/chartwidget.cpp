#include "chartwidget.h"
#include "compat.h"
#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

ChartWidget::ChartWidget(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(80, 60);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
}

QColor ChartWidget::paletteColor(int i)
{
    static const char *colors[] = {"#3B6FF5", "#F59E0B", "#10B981", "#8B5CF6", "#EF4444", "#06B6D4", "#EAB308", "#475569", "#F97316", "#14B8A6"};
    return QColor(colors[i % 10]);
}

void ChartWidget::setData(const QStringList &labels, const QVector<QVector<double> > &series, const QStringList &seriesNames)
{
    m_labels = labels;
    m_series = series;
    m_seriesNames = seriesNames;
    update();
}

void ChartWidget::setRows(const QVariantList &rows, const QStringList &seriesNames)
{
    QStringList labels;
    QVector<QVector<double> > series;
    foreach (const QVariant &rv, rows) {
        QVariantList row = rv.toList();
        if (row.isEmpty() && rv.type() == QVariant::Map) {
            QVariantMap m = rv.toMap();
            row = m.values();
        }
        if (row.isEmpty()) continue;
        labels << row.at(0).toString();
        for (int i = 1; i < row.size(); ++i) {
            if (series.size() < i) series.resize(i);
            series[i - 1].resize(labels.size());
            series[i - 1][labels.size() - 1] = row.at(i).toDouble();
        }
    }
    for (int i = 0; i < series.size(); ++i) series[i].resize(labels.size());
    setData(labels, series, seriesNames);
}

void ChartWidget::clear()
{
    m_labels.clear();
    m_series.clear();
    update();
}

void ChartWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    render(p, rect());
}

void ChartWidget::mousePressEvent(QMouseEvent *e)
{
    for (int i = 0; i < m_hitRects.size() && i < m_labels.size(); ++i) {
        if (m_hitRects.at(i).contains(e->pos())) {
            emit clicked(m_labels.at(i), m_series.isEmpty() ? 0.0 : m_series.first().value(i));
            return;
        }
    }
    QWidget::mousePressEvent(e);
}

static QString shortNumber(double v)
{
    double a = qAbs(v);
    if (a >= 1e9) return QString::number(v / 1e9, 'f', 1) + "B";
    if (a >= 1e6) return QString::number(v / 1e6, 'f', 1) + "M";
    if (a >= 1e4) return QString::number(v / 1e3, 'f', 1) + "K";
    if (v == qFloor(v)) return QString::number(qint64(v));
    QString s = QString::number(v, 'f', 2);   // 8.50 -> 8.5
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    return s;
}

void ChartWidget::render(QPainter &p, const QRect &rect) const
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor("#E3E8EF"));
    p.setBrush(Qt::white);
    p.drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    m_hitRects.clear();

    QRect area = rect.adjusted(10, 8, -10, -8);
    QFont f = p.font();
    if (!m_title.isEmpty()) {
        QFont tf = f;
        tf.setBold(true);
        tf.setPointSizeF(f.pointSizeF() * 1.1);
        p.setFont(tf);
        p.setPen(QColor("#2c3e50"));
        QRect tr(area.left(), area.top(), area.width(), p.fontMetrics().height() + 4);
        p.drawText(tr, Qt::AlignHCenter | Qt::AlignVCenter, m_title);
        area.setTop(tr.bottom() + 4);
        p.setFont(f);
    }
    if (m_labels.isEmpty() || m_series.isEmpty()) {
        p.setPen(QColor("#95a5a6"));
        p.drawText(area, Qt::AlignCenter, QStringLiteral("No data"));
        p.restore();
        return;
    }
    QFontMetrics fm(p.font());
    const int n = m_labels.size();

    if (m_type == QLatin1String("pie")) {
        const QVector<double> &s = m_series.first();
        double total = 0;
        foreach (double v, s) total += qMax(0.0, v);
        int legendW = qMin(area.width() / 2, 160);
        int d = qMin(area.width() - legendW - 10, area.height());
        if (d < 20 || total <= 0) { p.restore(); return; }
        QRectF pie(area.left(), area.top() + (area.height() - d) / 2.0, d, d);
        double start = 90 * 16;
        for (int i = 0; i < n; ++i) {
            double v = qMax(0.0, s.value(i));
            int span = -int(qRound(v / total * 360 * 16));
            p.setPen(Qt::white);
            p.setBrush(paletteColor(i));
            p.drawPie(pie, int(start), span);
            if (m_showValues && v / total > 0.05) {
                double mid = (start + span / 2.0) / 16.0 * M_PI / 180.0;
                QPointF c = pie.center() + QPointF(qCos(mid) * d * 0.33, -qSin(mid) * d * 0.33);
                p.setPen(Qt::white);
                p.drawText(QRectF(c.x() - 30, c.y() - 10, 60, 20), Qt::AlignCenter, QString::number(100 * v / total, 'f', 0) + "%");
            }
            start += span;
        }
        int ly = area.top();
        for (int i = 0; i < n && ly + fm.height() < area.bottom(); ++i) {
            QRect lr(int(pie.right()) + 12, ly, legendW, fm.height());
            p.fillRect(QRect(lr.left(), lr.top() + 3, 10, 10), paletteColor(i));
            p.setPen(QColor("#2c3e50"));
            p.drawText(lr.adjusted(14, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(m_labels.at(i) + "  " + shortNumber(s.value(i)), Qt::ElideRight, legendW - 14));
            m_hitRects << QRectF(lr);
            ly += fm.height() + 3;
        }
        p.restore();
        return;
    }

    double maxV = 0, minV = 0;
    foreach (const QVector<double> &s, m_series)
        foreach (double v, s) { maxV = qMax(maxV, v); minV = qMin(minV, v); }
    if (maxV == minV) maxV = minV + 1;
    // Nice rounding of the axis
    double range = maxV - minV;
    double step = qPow(10, qFloor(log10(range / 4)));
    if (range / step > 8) step *= 2.5;
    if (range / step > 8) step *= 2;
    maxV = qCeil(maxV / step) * step;
    minV = qFloor(minV / step) * step;
    range = maxV - minV;

    const bool horizontal = m_type == QLatin1String("hbar");
    int labelSpace = horizontal ? qMin(area.width() / 3, 120) : fm.height() + 6;
    int axisSpace = 0;   // the widest number: 2.5 needs more room than 10
    for (double v = minV; v <= maxV + step / 2; v += step) axisSpace = qMax(axisSpace, sgabTextWidth(fm, shortNumber(v)) + 8);
    QRect plot;
    // horizontal bars: room on the right for the value after the longest bar and the last axis number
    const int valueSpace = qMax(sgabTextWidth(fm, shortNumber(maxV)) / 2 + 4, m_showValues ? sgabTextWidth(fm, shortNumber(maxV)) + 8 : 10);
    if (horizontal) plot = QRect(area.left() + labelSpace, area.top(), area.width() - labelSpace - valueSpace, area.height() - fm.height() - 4);
    else plot = QRect(area.left() + axisSpace, area.top() + 4, area.width() - axisSpace - 4, area.height() - labelSpace - 4);
    if (plot.width() < 10 || plot.height() < 10) { p.restore(); return; }

    // grid; on narrow horizontal charts only every 2nd (3rd...) axis number, so they never overlap
    p.setFont(f);
    int labelEvery = 1;
    if (horizontal) {
        const int ticks = qMax(1, int(qRound(range / step)));
        const int need = sgabTextWidth(fm, shortNumber(maxV)) + 8;
        while (labelEvery < ticks && plot.width() * labelEvery / ticks < need) ++labelEvery;
    }
    int tick = 0;
    for (double v = minV; v <= maxV + step / 2; v += step, ++tick) {
        p.setPen(QColor("#ecf0f1"));
        if (horizontal) {
            int x = plot.left() + int((v - minV) / range * plot.width());
            p.drawLine(x, plot.top(), x, plot.bottom());
            p.setPen(QColor("#7f8c8d"));
            if (tick % labelEvery == 0) p.drawText(QRect(x - 30, plot.bottom() + 2, 60, fm.height()), Qt::AlignCenter, shortNumber(v));
        } else {
            int y = plot.bottom() - int((v - minV) / range * plot.height());
            p.drawLine(plot.left(), y, plot.right(), y);
            p.setPen(QColor("#7f8c8d"));
            p.drawText(QRect(area.left(), y - fm.height() / 2, axisSpace - 4, fm.height()), Qt::AlignRight | Qt::AlignVCenter, shortNumber(v));
        }
    }
    const int ns = m_series.size();
    if (m_type == QLatin1String("line") || m_type == QLatin1String("area")) {
        double dx = n > 1 ? double(plot.width()) / (n - 1) : 0;
        for (int s = 0; s < ns; ++s) {
            QPolygonF poly;
            for (int i = 0; i < n; ++i)
                poly << QPointF(plot.left() + (n > 1 ? i * dx : plot.width() / 2.0),
                                plot.bottom() - (m_series[s].value(i) - minV) / range * plot.height());
            QColor c = paletteColor(s);
            if (m_type == QLatin1String("area")) {
                QPolygonF fill = poly;
                fill << QPointF(poly.last().x(), plot.bottom()) << QPointF(poly.first().x(), plot.bottom());
                QColor fc = c; fc.setAlpha(70);
                p.setPen(Qt::NoPen);
                p.setBrush(fc);
                p.drawPolygon(fill);
            }
            p.setPen(QPen(c, 2.2));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(poly);
            p.setBrush(c);
            for (int i = 0; i < poly.size(); ++i) {
                p.drawEllipse(poly.at(i), 3, 3);
                if (s == 0) m_hitRects << QRectF(poly.at(i).x() - 8, plot.top(), 16, plot.height());
                if (m_showValues && n <= 15) {
                    p.setPen(QColor("#2c3e50"));
                    p.drawText(QRectF(poly.at(i).x() - 30, poly.at(i).y() - fm.height() - 4, 60, fm.height()), Qt::AlignCenter, shortNumber(m_series[s].value(i)));
                    p.setPen(QPen(c, 2.2));
                }
            }
        }
        p.setPen(QColor("#7f8c8d"));
        int every = qMax(1, int(n * sgabTextWidth(fm, "MMMMMM") / qMax(1, plot.width())) + 1);
        for (int i = 0; i < n; i += every) {
            double x = plot.left() + (n > 1 ? i * dx : plot.width() / 2.0);
            const QString text = fm.elidedText(m_labels.at(i), Qt::ElideRight, 90);
            const double tw = sgabTextWidth(fm, text) + 2;
            const double left = qBound(double(area.left()), x - tw / 2, qMax(double(area.left()), area.right() - tw));   // the first and last label stay inside
            p.drawText(QRectF(left, plot.bottom() + 4, tw, fm.height()), Qt::AlignCenter, text);
        }
    } else {
        double slot = (horizontal ? plot.height() : plot.width()) / double(n);
        double barW = slot * 0.75 / ns;
        double zero = horizontal ? plot.left() + (0 - minV) / range * plot.width() : plot.bottom() - (0 - minV) / range * plot.height();
        for (int i = 0; i < n; ++i) {
            for (int s = 0; s < ns; ++s) {
                double v = m_series[s].value(i);
                QRectF bar;
                if (horizontal) {
                    double x = plot.left() + (v - minV) / range * plot.width();
                    double y = plot.top() + i * slot + slot * 0.125 + s * barW;
                    bar = QRectF(qMin(x, zero), y, qAbs(x - zero), barW);
                } else {
                    double y = plot.bottom() - (v - minV) / range * plot.height();
                    double x = plot.left() + i * slot + slot * 0.125 + s * barW;
                    bar = QRectF(x, qMin(y, zero), barW, qAbs(y - zero));
                }
                p.setPen(Qt::NoPen);
                p.setBrush(ns == 1 ? paletteColor(0) : paletteColor(s));
                p.drawRoundedRect(bar, qMin(4.0, qMin(bar.width(), bar.height()) / 2), qMin(4.0, qMin(bar.width(), bar.height()) / 2));
                if (s == 0) m_hitRects << (horizontal ? QRectF(plot.left(), plot.top() + i * slot, plot.width(), slot)
                                                      : QRectF(plot.left() + i * slot, plot.top(), slot, plot.height()));
                if (m_showValues && (horizontal ? slot > fm.height() : barW > sgabTextWidth(fm, "8888") * 0.8)) {
                    p.setPen(QColor("#2c3e50"));
                    if (horizontal) p.drawText(QRectF(bar.right() + 3, bar.top(), 70, bar.height()), Qt::AlignLeft | Qt::AlignVCenter, shortNumber(v));
                    else p.drawText(QRectF(bar.center().x() - 35, bar.top() - fm.height() - 1, 70, fm.height()), Qt::AlignCenter, shortNumber(v));
                }
            }
            p.setPen(QColor("#2c3e50"));
            if (horizontal) {
                p.drawText(QRectF(area.left(), plot.top() + i * slot, labelSpace - 6, slot), Qt::AlignRight | Qt::AlignVCenter,
                           fm.elidedText(m_labels.at(i), Qt::ElideRight, labelSpace - 6));
            } else {
                p.drawText(QRectF(plot.left() + i * slot, plot.bottom() + 4, slot, fm.height()), Qt::AlignCenter,
                           fm.elidedText(m_labels.at(i), Qt::ElideRight, int(slot)));
            }
        }
    }
    p.setPen(QColor("#95a5a6"));
    p.drawLine(plot.bottomLeft(), plot.bottomRight());
    p.drawLine(plot.bottomLeft(), plot.topLeft());
    if (ns > 1 && !m_seriesNames.isEmpty()) {
        int lx = plot.left() + 6;
        for (int s = 0; s < ns && s < m_seriesNames.size(); ++s) {
            p.fillRect(QRect(lx, plot.top() + 2, 10, 10), paletteColor(s));
            p.setPen(QColor("#2c3e50"));
            p.drawText(lx + 14, plot.top() + 11, m_seriesNames.at(s));
            lx += 24 + sgabTextWidth(fm, m_seriesNames.at(s));
        }
    }
    p.restore();
}

QImage ChartWidget::toImage(const QSize &size) const
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    render(p, QRect(QPoint(0, 0), size));
    return img;
}

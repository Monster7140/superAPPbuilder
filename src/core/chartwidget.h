#pragma once
#include <QWidget>
#include <QVector>
#include <QStringList>
#include <QImage>

// Lightweight chart (bar, horizontal bar, line, area, pie) painted with QPainter,
// so it works with every Qt 5 edition (no QtCharts dependency) and can render to images for reports.
class ChartWidget : public QWidget {
    Q_OBJECT
public:
    explicit ChartWidget(QWidget *parent = 0);

    void setChartType(const QString &t) { m_type = t; update(); }
    QString chartType() const { return m_type; }
    void setTitle(const QString &t) { m_title = t; update(); }
    QString title() const { return m_title; }
    void setShowValues(bool b) { m_showValues = b; update(); }

    // rows: [[label, value1, value2...], ...]; seriesNames optional
    void setData(const QStringList &labels, const QVector<QVector<double> > &series, const QStringList &seriesNames = QStringList());
    void setRows(const QVariantList &rows, const QStringList &seriesNames = QStringList());
    void clear();
    QStringList labels() const { return m_labels; }
    QVector<QVector<double> > series() const { return m_series; }

    void render(QPainter &p, const QRect &rect) const;
    QImage toImage(const QSize &size = QSize(640, 360)) const;
    static QColor paletteColor(int i);

signals:
    void clicked(const QString &label, double value);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;

private:
    QString m_type = QStringLiteral("bar");
    QString m_title;
    bool m_showValues = true;
    QStringList m_labels;
    QVector<QVector<double> > m_series;
    QStringList m_seriesNames;
    mutable QVector<QRectF> m_hitRects;
};

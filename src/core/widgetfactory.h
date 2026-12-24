#pragma once
#include "project.h"
#include <QFrame>
#include <QLabel>
#include <QTimer>
#include <QVariant>
#include <QWidget>

class QPushButton;

class KpiCard : public QFrame {
    Q_OBJECT
public:
    explicit KpiCard(QWidget *parent = 0);
    void setTitle(const QString &t);
    QString title() const;
    void setValueText(const QString &v);
    QString valueText() const;
    void setFormat(const QString &prefix, const QString &suffix, int decimals) { m_prefix = prefix; m_suffix = suffix; m_decimals = decimals; }
    void setValue(const QVariant &v);   // a number gets the prefix, suffix and decimals of the card; text is shown as it is
    void setAccent(const QColor &c);
signals:
    void clicked();
protected:
    void mousePressEvent(QMouseEvent *) override;
private:
    QLabel *m_title;
    QLabel *m_value;
    QString m_prefix, m_suffix;
    int m_decimals = 0;
};

class RecordNavigator : public QWidget {
    Q_OBJECT
public:
    explicit RecordNavigator(QWidget *parent = 0);
    void setStatus(const QString &s);
    void setEditButtonsVisible(bool v);
signals:
    void first();
    void previous();
    void next();
    void last();
    void addNew();
    void remove();
    void save();
private:
    QLabel *m_status;
    QList<QPushButton *> m_editButtons;
};

class ImageView : public QLabel {
    Q_OBJECT
public:
    explicit ImageView(QWidget *parent = 0) : QLabel(parent) { setAlignment(Qt::AlignCenter); }
    void setImagePath(const QString &path, bool scaled);
    QString imagePath() const { return m_path; }
signals:
    void clicked();
protected:
    void mousePressEvent(QMouseEvent *) override { emit clicked(); }
    void resizeEvent(QResizeEvent *) override;
private:
    QString m_path;
    bool m_scaled = true;
    QPixmap m_pix;
};

// Design-time placeholder for the invisible Timer component; owns the real QTimer at run time.
class TimerWidget : public QLabel {
    Q_OBJECT
public:
    explicit TimerWidget(QWidget *parent = 0);
    QTimer *timer() { return &m_timer; }
private:
    QTimer m_timer;
};

namespace WidgetFactory {

// Creates the real Qt widget for an item. In design mode widgets are inert previews.
QWidget *create(const WidgetItem &item, QWidget *parent, bool designMode);
void applyProperties(QWidget *w, const WidgetItem &item, bool designMode);
QString typeOf(const QObject *w);
// Relative file paths (Spreadsheet, Image...) are resolved against the project's folder.
void setBaseDir(const QString &dir);
QString baseDir();
QString resolvePath(const QString &path);

} // namespace WidgetFactory

// Uniform value access used by data binding and the script API.
namespace WidgetAdapter {
QVariant value(QWidget *w);
void setValue(QWidget *w, const QVariant &v);
QString text(QWidget *w);
void setText(QWidget *w, const QString &t);
QVariantList items(QWidget *w);
void setItems(QWidget *w, const QVariantList &items);
void addItem(QWidget *w, const QVariant &item);
void clear(QWidget *w);
int currentIndex(QWidget *w);
void setCurrentIndex(QWidget *w, int i);
}

#pragma once
#include <QColor>
#include <QIcon>
#include <QList>
#include <QSize>
#include <QStringList>
#include <QVariant>

// Property editor types: string, text, int, double, bool, color, enum, list, table, column, sql, form, widget, file
struct PropDef {
    QString name;
    QString type;
    QVariant def;
    QStringList options;
    QString group;
    QString tip;
};

struct WidgetType {
    QString id;
    QString displayName;
    QString category;
    QString glyph;          // short symbol used to draw the palette icon
    QString description;
    QSize defaultSize;
    QList<PropDef> props;   // type-specific + common
    QStringList events;     // script events: clicked, changed, selected, ...
    const PropDef *prop(const QString &name) const;
    QVariantMap defaults() const;
};

class WidgetRegistry {
public:
    static const WidgetRegistry &instance();
    const QList<WidgetType> &types() const { return m_types; }
    const WidgetType *type(const QString &id) const;
    QStringList categories() const;
    static QIcon icon(const WidgetType &t);
    static QString iconName(const QString &type);        // Lucide icon of a widget type
    static QColor categoryColor(const QString &category);

private:
    WidgetRegistry();
    QList<WidgetType> m_types;
};

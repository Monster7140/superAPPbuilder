#include <QJsonArray>
#include <QRegExp>
#include "formcode.h"
#include "widgetregistry.h"

#include <QJSEngine>
#include <QJSValueIterator>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStringList>

namespace FormCode {

static QString js(const QVariant &v)
{
    // JSON is valid JavaScript for strings, numbers, booleans and arrays
    QJsonValue jv = QJsonValue::fromVariant(v);
    if (jv.isString()) {
        QJsonDocument d(QJsonArray() << jv);
        QString s = QString::fromUtf8(d.toJson(QJsonDocument::Compact));
        return s.mid(1, s.size() - 2);
    }
    if (jv.isArray()) return QString::fromUtf8(QJsonDocument(jv.toArray()).toJson(QJsonDocument::Compact));
    if (jv.isBool()) return jv.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (jv.isDouble()) {
        double d = jv.toDouble();
        return d == qRound64(d) ? QString::number(qRound64(d)) : QString::number(d, 'g', 12);
    }
    return QStringLiteral("null");
}

static bool sameValue(const QVariant &a, const QVariant &b)
{
    if (a.type() == QVariant::StringList || b.type() == QVariant::StringList || a.type() == QVariant::List || b.type() == QVariant::List)
        return a.toStringList() == b.toStringList();
    if ((a.type() == QVariant::Bool) != (b.type() == QVariant::Bool)) return a.toBool() == b.toBool() && a.toString() == b.toString();
    bool okA, okB;
    double da = a.toDouble(&okA), db = b.toDouble(&okB);
    if (okA && okB && a.type() != QVariant::String && b.type() != QVariant::String) return da == db;
    return a.toString() == b.toString();
}

static QString key(const QString &k)
{
    static const QRegExp ident(QStringLiteral("[A-Za-z_$][A-Za-z0-9_$]*"));
    return ident.exactMatch(k) ? k : js(k);
}

QString generate(const FormModel &f)
{
    QStringList out;
    out << QStringLiteral("// Layout code of form \"%1\". It is generated from the designer and stays in sync both ways:").arg(f.name)
        << QStringLiteral("// move or edit widgets in the designer and this code is rewritten; edit this code (loops and variables")
        << QStringLiteral("// are fine) and press Apply layout (Ctrl+Return) to rebuild the form. Syntax:")
        << QStringLiteral("//   add(type, name, x, y, width, height, { property: value, ... });")
        << QString();
    QStringList fp;
    fp << QStringLiteral("title: %1").arg(js(f.title)) << QStringLiteral("width: %1").arg(f.width) << QStringLiteral("height: %1").arg(f.height);
    if (!f.background.isEmpty()) fp << QStringLiteral("background: %1").arg(js(f.background));
    if (!f.isPage()) fp << QStringLiteral("opensAs: %1").arg(js(f.opensAs));
    if (!f.icon.isEmpty()) fp << QStringLiteral("icon: %1").arg(js(f.icon));
    if (!f.menuGroup.isEmpty()) fp << QStringLiteral("menuGroup: %1").arg(js(f.menuGroup));
    if (!f.inMenu.isEmpty()) fp << QStringLiteral("inMenu: %1").arg(js(f.inMenu));
    if (!f.resizable) fp << QStringLiteral("resizable: false");
    if (!f.acceptButton.isEmpty()) fp << QStringLiteral("acceptButton: %1").arg(js(f.acceptButton));
    if (!f.cancelButton.isEmpty()) fp << QStringLiteral("cancelButton: %1").arg(js(f.cancelButton));
    out << QStringLiteral("form({ %1 });").arg(fp.join(QStringLiteral(", "))) << QString();
    foreach (const WidgetItem &w, f.widgets) {
        const WidgetType *t = WidgetRegistry::instance().type(w.type);
        QStringList props;
        QStringList keys = w.props.keys();
        // registry order first, then anything else
        QStringList ordered;
        if (t) foreach (const PropDef &p, t->props) if (keys.contains(p.name)) ordered << p.name;
        foreach (const QString &k, keys) if (!ordered.contains(k)) ordered << k;
        foreach (const QString &k, ordered) {
            QVariant v = w.props.value(k);
            const PropDef *pd = t ? t->prop(k) : 0;
            if (pd && sameValue(v, pd->def)) continue;
            if (!v.isValid() || (v.type() == QVariant::String && v.toString().isEmpty() && (!pd || pd->def.toString().isEmpty()))) continue;
            props << QStringLiteral("%1: %2").arg(key(k), js(v));
        }
        QString line = QStringLiteral("add(%1, %2, %3, %4, %5, %6").arg(js(w.type), js(w.name)).arg(w.geometry.x()).arg(w.geometry.y())
                           .arg(w.geometry.width()).arg(w.geometry.height());
        if (!props.isEmpty()) line += QStringLiteral(", { %1 }").arg(props.join(QStringLiteral(", ")));
        out << line + QStringLiteral(");");
    }
    return out.join('\n') + '\n';
}

bool apply(const QString &code, FormModel &form, QString *error, int *errorLine)
{
    QJSEngine engine;
    QJSValue r = engine.evaluate(QStringLiteral(
        "var __form = {}; var __widgets = [];\n"
        "function form(o) { __form = o || {}; }\n"
        "function add(type, name, x, y, w, h, props) {\n"
        "  if (typeof type === 'object') { var o = type; __widgets.push({type: o.type, name: o.name, x: o.x|0, y: o.y|0, w: (o.width||o.w)|0, h: (o.height||o.h)|0, props: o, objectForm: true}); return; }\n"
        "  __widgets.push({type: type, name: name, x: x|0, y: y|0, w: w|0, h: h|0, props: props || {}});\n"
        "}\n"), QStringLiteral("formcode-prelude"));
    Q_UNUSED(r);
    QJSValue res = engine.evaluate(code, QStringLiteral("layout"), 1);
    if (res.isError()) {
        if (error) *error = res.toString();
        if (errorLine) *errorLine = res.property(QStringLiteral("lineNumber")).toInt();
        return false;
    }
    QVariantMap fo = engine.globalObject().property(QStringLiteral("__form")).toVariant().toMap();
    QVariantList wl = engine.globalObject().property(QStringLiteral("__widgets")).toVariant().toList();

    QList<WidgetItem> widgets;
    QStringList names;
    for (int i = 0; i < wl.size(); ++i) {
        QVariantMap m = wl.at(i).toMap();
        QString type = m.value(QStringLiteral("type")).toString();
        const WidgetType *t = WidgetRegistry::instance().type(type);
        if (!t) {
            foreach (const WidgetType &c, WidgetRegistry::instance().types())
                if (c.displayName.compare(type, Qt::CaseInsensitive) == 0 || c.id.compare(type, Qt::CaseInsensitive) == 0) t = &c;
        }
        if (!t) { if (error) *error = QStringLiteral("add() #%1: unknown widget type '%2'").arg(i + 1).arg(type); return false; }
        QString name = m.value(QStringLiteral("name")).toString().trimmed();
        if (!QRegExp(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")).exactMatch(name)) {
            if (error) *error = QStringLiteral("add() #%1: invalid widget name '%2' (letters, digits and _)").arg(i + 1).arg(name);
            return false;
        }
        if (names.contains(name.toLower())) { if (error) *error = QStringLiteral("Widget name '%1' is used twice").arg(name); return false; }
        names << name.toLower();
        WidgetItem item;
        item.type = t->id;
        item.name = name;
        int w = m.value(QStringLiteral("w")).toInt(), h = m.value(QStringLiteral("h")).toInt();
        item.geometry = QRect(m.value(QStringLiteral("x")).toInt(), m.value(QStringLiteral("y")).toInt(),
                              w > 0 ? w : t->defaultSize.width(), h > 0 ? h : t->defaultSize.height());
        item.props = t->defaults();
        QVariantMap props = m.value(QStringLiteral("props")).toMap();
        if (m.value(QStringLiteral("objectForm")).toBool())
            foreach (const QString &k, QStringList() << "type" << "name" << "x" << "y" << "w" << "h" << "width" << "height")
                props.remove(k);
        for (QVariantMap::const_iterator it = props.constBegin(); it != props.constEnd(); ++it) {
            QVariant v = it.value();
            const PropDef *pd = t->prop(it.key());
            if (pd && pd->type == QLatin1String("list")) v = v.toStringList();
            else if (pd && pd->type == QLatin1String("int")) v = v.toInt();
            else if (pd && pd->type == QLatin1String("bool")) v = v.toBool();
            item.props.insert(it.key(), v);
        }
        // keep the id of an existing widget with the same name
        foreach (const WidgetItem &old, form.widgets)
            if (old.name.compare(name, Qt::CaseInsensitive) == 0) item.id = old.id;
        if (item.id.isEmpty()) item.id = Project::newId();
        widgets << item;
    }
    if (fo.contains(QStringLiteral("title"))) form.title = fo.value(QStringLiteral("title")).toString();
    if (fo.value(QStringLiteral("width")).toInt() > 0) form.width = fo.value(QStringLiteral("width")).toInt();
    if (fo.value(QStringLiteral("height")).toInt() > 0) form.height = fo.value(QStringLiteral("height")).toInt();
    form.background = fo.value(QStringLiteral("background")).toString();
    form.opensAs = FormModel::openMode(fo.value(QStringLiteral("opensAs")).toString());
    form.icon = fo.value(QStringLiteral("icon")).toString();
    form.menuGroup = fo.value(QStringLiteral("menuGroup")).toString();
    form.inMenu = fo.value(QStringLiteral("inMenu")).toString();
    form.resizable = fo.value(QStringLiteral("resizable"), true).toBool();
    form.acceptButton = fo.value(QStringLiteral("acceptButton")).toString();
    form.cancelButton = fo.value(QStringLiteral("cancelButton")).toString();
    form.widgets = widgets;
    return true;
}

} // namespace FormCode

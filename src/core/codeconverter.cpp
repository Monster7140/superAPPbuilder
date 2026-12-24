#include "codeconverter.h"
#include "transpiler.h"

#include <QFile>
#include <QJSEngine>
#include <QJSValueIterator>
#include <QSet>
#include <QVariantMap>

static void initSgabConverterResources() { Q_INIT_RESOURCE(resources); }

namespace CodeConverter {

static QString readResource(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

static QStringList globalNames(QJSEngine &e)
{
    QStringList names;
    QJSValue keys = e.evaluate(QStringLiteral("Object.getOwnPropertyNames(this)"));
    const int n = keys.property(QStringLiteral("length")).toInt();
    for (int i = 0; i < n; ++i) names << keys.property(quint32(i)).toString();
    return names;
}

// Names the JavaScript runtime (prelude) adds for VBA, C#, Java, C++ and R code: Python reaches
// them through js.<name>.
static QStringList runtimeGlobals()
{
    static QStringList cached;
    if (!cached.isEmpty()) return cached;
    QJSEngine plain;
    QSet<QString> builtins;
    foreach (const QString &n, globalNames(plain)) builtins.insert(n);
    QJSEngine e;
    e.evaluate(Transpiler::prelude());
    foreach (const QString &n, globalNames(e))
        if (!builtins.contains(n) && !n.startsWith(QLatin1String("__"))) cached << n;
    cached << QStringLiteral("String") << QStringLiteral("Math") << QStringLiteral("Number") << QStringLiteral("Date") << QStringLiteral("JSON");
    return cached;
}

static QJSEngine *converterEngine(QString *error)
{
    static QJSEngine *engine = 0;
    if (engine) return engine;
    initSgabConverterResources();
    QJSEngine *e = new QJSEngine;
    QJSValue r = e->evaluate(readResource(QStringLiteral(":/sgab/acorn.js")), QStringLiteral("acorn.js"));
    if (!r.isError()) r = e->evaluate(readResource(QStringLiteral(":/sgab/convert.js")), QStringLiteral("convert.js"));
    if (r.isError()) {
        if (error) *error = QStringLiteral("The converter could not start: %1 (line %2)").arg(r.toString()).arg(r.property(QStringLiteral("lineNumber")).toInt());
        delete e;
        return 0;
    }
    engine = e;
    return engine;
}

Result convert(const QString &code, const QString &from, const QString &to, const QStringList &knownNames, const QString &moduleName)
{
    Result res;
    if (from == to) {
        res.ok = true;
        res.code = code;
        return res;
    }
    QString err;
    QJSEngine *e = converterEngine(&err);
    if (!e) {
        res.error = err;
        return res;
    }
    QString js;
    if (from != QLatin1String("javascript") && from != QLatin1String("python")) {
        Transpiler::Result t = Transpiler::toJavaScript(code, from, knownNames);
        if (!t.ok()) {
            res.error = QStringLiteral("The %1 code has errors, fix them first:\n%2").arg(from, t.errors.join(QLatin1Char('\n')));
            return res;
        }
        js = t.js;
    }
    QJSValue args = e->newObject();
    args.setProperty(QStringLiteral("source"), code);
    args.setProperty(QStringLiteral("js"), js);
    args.setProperty(QStringLiteral("from"), from);
    args.setProperty(QStringLiteral("to"), to);
    args.setProperty(QStringLiteral("module"), moduleName);
    args.setProperty(QStringLiteral("known"), e->toScriptValue(QVariant(knownNames)));
    args.setProperty(QStringLiteral("jsGlobals"), e->toScriptValue(QVariant(runtimeGlobals())));
    QJSValue fn = e->globalObject().property(QStringLiteral("__Convert")).property(QStringLiteral("convert"));
    QJSValue r = fn.call(QJSValueList() << args);
    if (r.isError()) {
        res.error = r.toString();
        return res;
    }
    QVariantMap m = r.toVariant().toMap();
    res.ok = m.value(QStringLiteral("ok")).toBool();
    res.code = m.value(QStringLiteral("code")).toString();
    res.error = m.value(QStringLiteral("error")).toString();
    foreach (const QVariant &w, m.value(QStringLiteral("warnings")).toList()) res.warnings << w.toString();
    return res;
}

} // namespace CodeConverter

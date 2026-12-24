#include "scripthost.h"
#include "compat.h"
#include "pythonbridge.h"
#include "runtime.h"
#include "scriptapi.h"
#include "transpiler.h"
#include "widgetfactory.h"

#include <QJSValueIterator>
#include <QSet>

static void initSgabResources() { Q_INIT_RESOURCE(resources); }

static QObject *resolveTarget(void *ctx, const QString &target)
{
    return static_cast<ScriptHost *>(ctx)->apiObject(target);
}

// Python's js.<path>(args): a function (or value) of the JavaScript runtime.
static bool callJs(void *ctx, const QString &path, const QVariantList &args, QVariant *result, QString *error)
{
    QJSEngine *e = static_cast<ScriptHost *>(ctx)->engine();
    QJSValue self = e->globalObject(), v = self;
    foreach (const QString &part, path.split(QLatin1Char('.'), SGAB_SKIP_EMPTY)) {
        self = v;
        v = v.property(part);
        if (v.isUndefined()) {
            *error = QStringLiteral("js.%1 does not exist").arg(path);
            return false;
        }
    }
    if (!v.isCallable()) {
        *result = v.toVariant();
        return true;
    }
    QJSValueList jsArgs;
    // R functions: names, tables, dates and functions keep their meaning on the way (see rlang.js)
    const QJSValue rlang = path.startsWith(QLatin1String("RLang.")) ? self : QJSValue();
    foreach (const QVariant &a, args) {
        const QJSValue x = e->toScriptValue(a);
        jsArgs << (rlang.isObject() ? rlang.property(QStringLiteral("fromPython")).call(QJSValueList() << x) : x);
    }
    QJSValue r = v.callWithInstance(self, jsArgs);
    if (r.isError()) {
        *error = r.toString();
        return false;
    }
    if (rlang.isObject()) r = rlang.property(QStringLiteral("toPython")).call(QJSValueList() << r);
    *result = r.toVariant();
    return true;
}

ScriptHost::ScriptHost(AppRuntime *runtime, QObject *parent) : QObject(parent), m_rt(runtime)
{
    initSgabResources();
    m_engine = new QJSEngine(this);
    m_engine->installExtensions(QJSEngine::ConsoleExtension);
    m_app = new AppApi(runtime, this);
    m_db = new DbApi(runtime, this);
    m_excel = new ExcelApi(runtime, this);
    m_analysis = new AnalysisApi(runtime, this);
    m_report = new ReportApi(runtime, this);
    m_auth = new AuthApi(runtime, this);
    m_qr = new QrApi(runtime, this);
    QJSValue g = m_engine->globalObject();
    g.setProperty(QStringLiteral("app"), m_engine->newQObject(m_app));
    g.setProperty(QStringLiteral("db"), m_engine->newQObject(m_db));
    g.setProperty(QStringLiteral("excel"), m_engine->newQObject(m_excel));
    g.setProperty(QStringLiteral("analysis"), m_engine->newQObject(m_analysis));
    g.setProperty(QStringLiteral("report"), m_engine->newQObject(m_report));
    g.setProperty(QStringLiteral("auth"), m_engine->newQObject(m_auth));
    g.setProperty(QStringLiteral("qr"), m_engine->newQObject(m_qr));
    QJSValue r = m_engine->evaluate(Transpiler::prelude(), QStringLiteral("prelude.js"));
    if (r.isError()) qWarning("SGAB prelude error: %s", qPrintable(formatJsError(r)));
}

ScriptHost::~ScriptHost()
{
    if (m_python) m_python->stop();
}

QString ScriptHost::formatJsError(const QJSValue &error)
{
    QString file = error.property(QStringLiteral("fileName")).toString();
    int line = error.property(QStringLiteral("lineNumber")).toInt();
    QString msg = error.toString();
    if (!file.isEmpty() && line > 0) return QStringLiteral("%1 (%2, line %3)").arg(msg, file).arg(line);
    if (line > 0) return QStringLiteral("%1 (line %2)").arg(msg).arg(line);
    return msg;
}

WidgetProxy *ScriptHost::proxy(const QString &name)
{
    const QString key = name.toLower();
    if (m_proxies.contains(key)) return m_proxies.value(key);
    QWidget *w = m_rt->widget(name);
    if (!w) {
        emit output(QStringLiteral("app.widget: no widget named '%1'").arg(name), true);
        return 0;
    }
    const WidgetItem *item = m_rt->item(name);
    WidgetProxy *p = new WidgetProxy(m_rt, w, item ? item->name : name, WidgetFactory::typeOf(w), this);
    m_proxies.insert(key, p);
    return p;
}

void ScriptHost::registerWidget(const QString &name)
{
    m_proxies.remove(name.toLower());
    WidgetProxy *p = proxy(name);
    if (p && !name.isEmpty()) m_engine->globalObject().setProperty(name, m_engine->newQObject(p));
}

void ScriptHost::unregisterWidget(const QString &name)
{
    WidgetProxy *p = m_proxies.take(name.toLower());
    m_engine->globalObject().deleteProperty(name);
    Q_UNUSED(p);   // owned by the engine wrapper / this object; the widget pointer inside is guarded
}

FormProxy *ScriptHost::formProxy(const QString &name)
{
    const QString key = name.toLower();
    if (m_formProxies.contains(key)) return m_formProxies.value(key);
    QWidget *f = m_rt->form(name);
    if (!f) return 0;
    FormProxy *p = new FormProxy(m_rt, f->objectName(), this);
    m_formProxies.insert(key, p);
    return p;
}

bool ScriptHost::suspendPython() { return m_python && m_python->suspend(); }
void ScriptHost::resumePython() { if (m_python) m_python->resume(); }
bool ScriptHost::isPythonCalling() const { return m_python && m_python->isCalling(); }

QObject *ScriptHost::apiObject(const QString &target)
{
    if (target == QLatin1String("app")) return m_app;
    if (target == QLatin1String("db")) return m_db;
    if (target == QLatin1String("excel")) return m_excel;
    if (target == QLatin1String("analysis")) return m_analysis;
    if (target == QLatin1String("report")) return m_report;
    if (target == QLatin1String("auth")) return m_auth;
    if (target == QLatin1String("qr")) return m_qr;
    if (target.startsWith(QLatin1String("f:"))) return formProxy(target.mid(2));
    if (target.startsWith(QLatin1String("w:"))) return m_rt->widget(target.mid(2)) ? proxy(target.mid(2)) : 0;
    return 0;
}

void ScriptHost::collectJsHandlers(const QSet<QString> &before)
{
    QJSValueIterator it(m_engine->globalObject());
    while (it.hasNext()) {
        it.next();
        if (before.contains(it.name()) || !it.value().isCallable()) continue;
        m_jsHandlers.insert(Transpiler::handlerKey(it.name()), it.name());
        m_jsHandlers.insert(it.name().toLower(), it.name());
    }
}

bool ScriptHost::load(const QList<ScriptModule> &modules, QStringList *errors)
{
    bool ok = true;
    // Widgets are globals in JavaScript (by exact name).
    QJSValue g = m_engine->globalObject();
    QStringList names = m_rt->widgetNames();
    foreach (const QString &n, names) {
        WidgetProxy *p = proxy(n);
        if (p) g.setProperty(n, m_engine->newQObject(p));
    }
    // and forms: OrderDialog.show()
    const QStringList formNames = m_rt->formNames();
    foreach (const QString &n, formNames)
        if (!g.hasProperty(n)) if (FormProxy *p = formProxy(n)) g.setProperty(n, m_engine->newQObject(p));
    QSet<QString> before;
    {
        QJSValueIterator it(g);
        while (it.hasNext()) { it.next(); before.insert(it.name()); }
    }
    QStringList known = names;
    foreach (const QString &f, m_rt->formNames()) known << f;

    QVariantList pyModules;
    foreach (const ScriptModule &m, modules) {
        if (m.code.trimmed().isEmpty()) continue;
        if (m.language == QLatin1String("python")) {
            QVariantMap pm;
            pm["name"] = m.name;
            pm["code"] = m.code;
            pyModules << pm;
            continue;
        }
        Transpiler::Result tr = Transpiler::toJavaScript(m.code, m.language, known);
        m_translated.insert(m.name, tr.js);
        foreach (const QString &w, tr.warnings) emit output(QStringLiteral("[%1] warning: %2").arg(m.name, w), false);
        if (!tr.ok()) {
            foreach (const QString &e, tr.errors) {
                QString msg = QStringLiteral("[%1] %2").arg(m.name, e);
                emit output(msg, true);
                if (errors) *errors << msg;
            }
            ok = false;
            continue;
        }
        QJSValue r = m_engine->evaluate(tr.js, m.name + QStringLiteral(" (") + Project::languageLabel(m.language) + ')', 1);
        if (r.isError()) {
            QString msg = QStringLiteral("[%1] %2").arg(m.name, formatJsError(r));
            emit output(msg, true);
            if (errors) *errors << msg;
            ok = false;
        }
    }
    collectJsHandlers(before);

    if (!pyModules.isEmpty()) {
        m_python = new PythonBridge(this);
        m_python->setResolver(&resolveTarget, this);
        m_python->setJsCaller(&callJs);
        connect(m_python, SIGNAL(output(QString,bool)), this, SIGNAL(output(QString,bool)));
        QString err;
        if (!m_python->start(pyModules, names, &err, formNames)) {
            emit output(err, true);
            if (errors) *errors << err;
            ok = false;
        } else if (m_python->waitForReady()) {
            foreach (const QString &h, m_python->handlers()) {
                m_pyHandlers.insert(Transpiler::handlerKey(h), h);
                m_pyHandlers.insert(h.toLower(), h);
            }
        } else {
            QString e = QStringLiteral("Python did not start in time.");
            emit output(e, true);
            if (errors) *errors << e;
            ok = false;
        }
    }
    return ok;
}

bool ScriptHost::hasHandler(const QString &widget, const QString &event) const
{
    const QString key = Transpiler::handlerKey(widget + '_' + event);
    return m_jsHandlers.contains(key) || m_pyHandlers.contains(key);
}

QStringList ScriptHost::handlerNames() const
{
    QStringList out;
    QSet<QString> seen;
    foreach (const QString &v, m_jsHandlers.values()) if (!seen.contains(v)) { seen.insert(v); out << v; }
    foreach (const QString &v, m_pyHandlers.values()) if (!seen.contains(v)) { seen.insert(v); out << v; }
    out.sort();
    return out;
}

// Calls a script function through a JavaScript try/catch wrapper. The result is undefined or the
// thrown error. This keeps error reporting identical on every Qt version: older QJSEngine
// versions (Qt 5.9) could report an exception that the script itself had already caught.
QJSValue ScriptHost::invoke(QJSValue fn, const QJSValueList &args)
{
    QJSValue wrapper = m_engine->globalObject().property(QStringLiteral("__sgabInvoke"));
    if (!wrapper.isCallable()) return fn.call(args);
    const bool wasOpen = m_rt->database()->inTransaction();
    QJSValue arr = m_engine->newArray(args.size());
    for (int i = 0; i < args.size(); ++i) arr.setProperty(i, args.at(i));
    QJSValue r = wrapper.call(QJSValueList() << fn << arr);
    // a handler that failed between db.begin() and db.commit(): undo it, or nothing would be saved from now on
    if (r.isError() && !wasOpen && m_rt->database()->inTransaction()) m_db->rollback();
    return r;
}

bool ScriptHost::dispatch(const QString &widget, const QString &event, const QVariantList &args)
{
    const QString key = Transpiler::handlerKey(widget + '_' + event);
    bool handled = false;
    if (m_jsHandlers.contains(key)) {
        QJSValue fn = m_engine->globalObject().property(m_jsHandlers.value(key));
        QJSValueList jsArgs;
        foreach (const QVariant &a, args) jsArgs << m_engine->toScriptValue(a);
        QJSValue r = invoke(fn, jsArgs);
        m_engine->evaluate(QStringLiteral("if (typeof __flush === 'function') __flush();"));
        if (r.isError()) emit output(QStringLiteral("Error in %1(): %2").arg(m_jsHandlers.value(key), formatJsError(r)), true);
        handled = true;
    }
    if (m_pyHandlers.contains(key) && m_python) {
        m_python->callHandler(m_pyHandlers.value(key), args);
        handled = true;
    }
    return handled;
}

bool ScriptHost::callFunction(const QString &name, const QVariantList &args)
{
    const QString key = name.toLower();
    if (m_jsHandlers.contains(key)) {
        QJSValue fn = m_engine->globalObject().property(m_jsHandlers.value(key));
        QJSValueList jsArgs;
        foreach (const QVariant &a, args) jsArgs << m_engine->toScriptValue(a);
        QJSValue r = invoke(fn, jsArgs);
        m_engine->evaluate(QStringLiteral("if (typeof __flush === 'function') __flush();"));
        if (r.isError()) { emit output(QStringLiteral("Error in %1(): %2").arg(name, formatJsError(r)), true); return false; }
        return true;
    }
    if (m_pyHandlers.contains(key) && m_python) {
        m_python->callHandler(m_pyHandlers.value(key), args);
        return true;
    }
    return false;
}

QString ScriptHost::evaluate(const QString &code, const QString &language, bool *ok)
{
    if (ok) *ok = true;
    if (language == QLatin1String("python")) {
        if (!m_python) {
            m_python = new PythonBridge(this);
            m_python->setResolver(&resolveTarget, this);
            m_python->setJsCaller(&callJs);
            connect(m_python, SIGNAL(output(QString,bool)), this, SIGNAL(output(QString,bool)));
            QString err;
            if (!m_python->start(QVariantList(), m_rt->widgetNames(), &err, m_rt->formNames()) || !m_python->waitForReady()) {
                emit output(err, true);
                if (ok) *ok = false;
                return err;
            }
        }
        m_python->execute(code);
        m_python->waitForIdle();
        return QString();
    }
    QStringList known = m_rt->widgetNames();
    Transpiler::Result tr = Transpiler::toJavaScript(code, language, known);
    if (!tr.ok()) {
        if (ok) *ok = false;
        return tr.errors.join('\n');
    }
    QSet<QString> before;
    {
        QJSValueIterator it(m_engine->globalObject());
        while (it.hasNext()) { it.next(); before.insert(it.name()); }
    }
    QJSValue r = m_engine->evaluate(tr.js, QStringLiteral("immediate"), 1);
    m_engine->evaluate(QStringLiteral("if (typeof __flush === 'function') __flush();"));
    collectJsHandlers(before);
    if (r.isError()) {
        if (ok) *ok = false;
        return formatJsError(r);
    }
    if (r.isUndefined()) return QString();
    QJSValue strFn = m_engine->globalObject().property(QStringLiteral("__str"));
    if (language == QLatin1String("r")) strFn = m_engine->globalObject().property(QStringLiteral("RLang")).property(QStringLiteral("show"));   // [1] 1 2 3
    return strFn.isCallable() ? strFn.call(QJSValueList() << r).toString() : r.toString();
}

bool ScriptHost::waitForPython(int timeoutMs)
{
    return m_python ? m_python->waitForIdle(timeoutMs) : true;
}

bool ScriptHost::hasFunction(const QString &name) const
{
    const QString key = name.toLower();
    return m_jsHandlers.contains(key) || m_pyHandlers.contains(key);
}

QList<QPair<QString, QString> > ScriptHost::macros(const QList<ScriptModule> &modules)
{
    QList<QPair<QString, QString> > out;
    foreach (const ScriptModule &m, modules) {
        QRegExp re;
        if (m.language == QLatin1String("vba")) re = QRegExp(QStringLiteral("^\\s*(?:Public\\s+|Private\\s+)?(?:Sub|Function)\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*(?:\\(\\s*\\))?\\s*(?:As\\s+\\w+)?\\s*$"), Qt::CaseInsensitive);
        else if (m.language == QLatin1String("python")) re = QRegExp(QStringLiteral("^def\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(\\s*\\)\\s*:"));
        else if (m.language == QLatin1String("javascript")) re = QRegExp(QStringLiteral("^\\s*function\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(\\s*\\)"));
        else if (m.language == QLatin1String("r")) re = QRegExp(QStringLiteral("^([A-Za-z.][A-Za-z0-9._]*)\\s*(?:<-|=)\\s*(?:function\\s*|\\\\)\\(\\s*\\)"));
        else re = QRegExp(QStringLiteral("^\\s*(?:public\\s+|static\\s+|private\\s+)*void\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*\\(\\s*\\)"));
        foreach (const QString &line, m.code.split('\n')) {
            QString l = line;
            if (l.endsWith('\r')) l.chop(1);
            if (re.indexIn(l) >= 0 && !re.cap(1).startsWith(QLatin1String("__"))) out << qMakePair(m.name, m.language == QLatin1String("r") ? re.cap(1).replace('.', '_') : re.cap(1));
        }
    }
    return out;
}

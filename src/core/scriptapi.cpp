#include "scriptapi.h"
#include "modernwidgets.h"
#include "qrwidgets.h"
#include "compat.h"
#include "widgetregistry.h"
#include "analyzer.h"
#include "chartwidget.h"
#include "databinder.h"
#include "extrawidgets.h"
#include "datagrid.h"
#include "formulaengine.h"
#include "numberformat.h"
#include "tablemanager.h"
#include "importer.h"
#include "sheetbuilder.h"
#include "runtime.h"
#include "scripthost.h"
#include "widgetfactory.h"
#include "xlsx.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJSValue>
#include <QJsonDocument>
#include <QMetaMethod>
#include <QStandardPaths>
#include <QTableView>
#include <QTextBrowser>
#include <QWidget>

namespace ScriptApi {

QVariant normalize(const QVariant &v)
{
    if (v.userType() == qMetaTypeId<QJSValue>()) {
        QJSValue js = v.value<QJSValue>();
        if (js.isUndefined() || js.isNull()) return QVariant();
        return normalize(js.toVariant());
    }
    if (v.type() == QVariant::List) {
        QVariantList out;
        foreach (const QVariant &x, v.toList()) out << normalize(x);
        return out;
    }
    if (v.type() == QVariant::Map) {
        QVariantMap out;
        QVariantMap in = v.toMap();
        for (QVariantMap::const_iterator it = in.constBegin(); it != in.constEnd(); ++it) out.insert(it.key(), normalize(it.value()));
        return out;
    }
    return v;
}

QVariantList toList(const QVariant &vIn)
{
    QVariant v = normalize(vIn);
    if (!v.isValid() || v.isNull()) return QVariantList();
    if (v.type() == QVariant::List) return v.toList();
    if (v.type() == QVariant::StringList) {
        QVariantList out;
        foreach (const QString &s, v.toStringList()) out << s;
        return out;
    }
    return QVariantList() << v;
}

// Rows travel through QVariantMap, which sorts its keys. The column order of recent queries is kept
// here, so a table, chart or Excel sheet made from db.query() rows has the columns as they were selected.
static QList<QStringList> &recentColumns()
{
    static QList<QStringList> l;
    return l;
}

void rememberColumns(const QStringList &columns)
{
    QList<QStringList> &l = recentColumns();
    l.removeAll(columns);
    l.prepend(columns);
    while (l.size() > 40) l.removeLast();
}

QStringList orderedKeys(const QVariantMap &row)
{
    const QStringList keys = row.keys();
    foreach (const QStringList &columns, recentColumns()) {
        bool all = !columns.isEmpty() && columns.size() <= keys.size();
        for (int i = 0; all && i < columns.size(); ++i) all = row.contains(columns.at(i));
        if (!all) continue;
        QStringList out = columns;
        out.removeDuplicates();
        foreach (const QString &k, keys) if (!out.contains(k)) out << k;   // added by the script
        return out;
    }
    return keys;
}

void tabular(const QVariant &value, QStringList *columns, QList<QVariantList> *rows)
{
    const QVariant v = normalize(value);
    if (v.type() == QVariant::Map && v.toMap().contains(QStringLiteral("columns")) && v.toMap().contains(QStringLiteral("rows"))) {   // db.table()
        *columns = v.toMap().value(QStringLiteral("columns")).toStringList();
        foreach (const QVariant &r, toList(v.toMap().value(QStringLiteral("rows")))) *rows << toList(r);
        return;
    }
    const QVariantList list = toList(v);
    foreach (const QVariant &r, list) {
        if (r.type() != QVariant::Map) continue;
        const QVariantMap m = r.toMap();
        if (columns->isEmpty()) *columns = orderedKeys(m);
        else foreach (const QString &k, m.keys()) if (!columns->contains(k)) *columns << k;
    }
    foreach (const QVariant &r, list) {
        if (r.type() != QVariant::Map) { *rows << toList(r); continue; }
        const QVariantMap m = r.toMap();
        QVariantList row;
        foreach (const QString &c, *columns) row << m.value(c);
        *rows << row;
    }
}

static bool isNumber(const QVariant &v)
{
    return v.type() == QVariant::Int || v.type() == QVariant::LongLong || v.type() == QVariant::Double;
}

QVariantList chartRows(const QVariant &value, QStringList *series)
{
    QStringList columns;
    QList<QVariantList> rows;
    tabular(value, &columns, &rows);
    QVariantList out;
    if (columns.isEmpty()) {
        foreach (const QVariantList &r, rows) out << QVariant(r);
        return out;
    }
    // {label, value} objects, or the first column (a text column when the order is not known) against the numbers
    int label = columns.indexOf(QStringLiteral("label"));
    QList<int> values;
    if (label >= 0 && columns.contains(QStringLiteral("value"))) values << columns.indexOf(QStringLiteral("value"));
    if (values.isEmpty()) {
        const QVariantList first = rows.value(0);
        label = 0;
        QStringList sorted = columns;
        sorted.sort();
        if (sorted == columns && isNumber(first.value(0)))
            for (int i = 1; i < first.size(); ++i) if (!isNumber(first.at(i)) && !first.at(i).isNull()) { label = i; break; }
        for (int i = 0; i < columns.size(); ++i) {
            bool number = false;
            foreach (const QVariantList &r, rows) if (isNumber(r.value(i))) { number = true; break; }
            if (i != label && number) values << i;
        }
        if (values.isEmpty() && columns.size() > 1) values << (label == 0 ? 1 : 0);
        if (series) foreach (int i, values) *series << columns.at(i);
    }
    foreach (const QVariantList &r, rows) {
        QVariantList row;
        row << r.value(label);
        foreach (int i, values) row << r.value(i);
        out << QVariant(row);
    }
    return out;
}

bool invoke(QObject *target, const QString &method, const QVariantList &args, QVariant *result, QString *error)
{
    if (!target) { if (error) *error = QStringLiteral("No such object"); return false; }
    const QMetaObject *mo = target->metaObject();
    QMetaMethod found;
    bool nameFound = false;
    for (int i = 0; i < mo->methodCount(); ++i) {
        QMetaMethod m = mo->method(i);
        if (m.access() != QMetaMethod::Public || m.methodType() == QMetaMethod::Signal) continue;
        if (QString::fromLatin1(m.name()) != method) continue;
        nameFound = true;
        if (m.parameterCount() == args.size()) { found = m; break; }
    }
    if (!found.isValid()) {
        // Property access fallback: obj.prop / obj.prop = v
        if (!nameFound && args.isEmpty() && mo->indexOfProperty(method.toLatin1()) >= 0) {
            if (result) *result = target->property(method.toLatin1());
            return true;
        }
        if (error) *error = nameFound ? QStringLiteral("%1() does not take %2 argument(s)").arg(method).arg(args.size())
                                      : QStringLiteral("Unknown method '%1'").arg(method);
        return false;
    }
    for (int i = 0; i < found.parameterCount(); ++i) {
        if (found.parameterType(i) != QMetaType::QVariant) {
            if (error) *error = QStringLiteral("%1(): unsupported parameter type").arg(method);
            return false;
        }
    }
    QVariant a[10];
    for (int i = 0; i < args.size() && i < 10; ++i) a[i] = args.at(i);
    QGenericArgument ga[10];
    for (int i = 0; i < 10; ++i) ga[i] = i < args.size() ? Q_ARG(QVariant, a[i]) : QGenericArgument();
    bool ok;
    const int rt = found.returnType();
    if (rt == QMetaType::QVariant) {
        QVariant r;
        ok = found.invoke(target, Qt::DirectConnection, Q_RETURN_ARG(QVariant, r), ga[0], ga[1], ga[2], ga[3], ga[4], ga[5], ga[6], ga[7], ga[8], ga[9]);
        if (result) *result = r;
    } else if (rt == QMetaType::Bool) {
        bool r = false;
        ok = found.invoke(target, Qt::DirectConnection, Q_RETURN_ARG(bool, r), ga[0], ga[1], ga[2], ga[3], ga[4], ga[5], ga[6], ga[7], ga[8], ga[9]);
        if (result) *result = r;
    } else if (rt == QMetaType::QObjectStar) {
        QObject *r = 0;
        ok = found.invoke(target, Qt::DirectConnection, Q_RETURN_ARG(QObject *, r), ga[0], ga[1], ga[2], ga[3], ga[4], ga[5], ga[6], ga[7], ga[8], ga[9]);
        if (result) *result = r ? QVariant(r->property("name").toString()) : QVariant();
    } else {
        ok = found.invoke(target, Qt::DirectConnection, ga[0], ga[1], ga[2], ga[3], ga[4], ga[5], ga[6], ga[7], ga[8], ga[9]);
        if (result) *result = QVariant();
    }
    if (!ok && error) *error = QStringLiteral("Call to %1() failed").arg(method);
    return ok;
}

} // namespace ScriptApi

using ScriptApi::normalize;
using ScriptApi::toList;

static QString str(const QVariant &v) { return normalize(v).toString(); }

// ---------------------------------------------------------------- app
void AppApi::print(const QVariant &text) { m_rt->print(str(text)); }
void AppApi::message(const QVariant &text, const QVariant &title) { m_rt->message(str(text), str(title)); }
bool AppApi::confirm(const QVariant &text, const QVariant &title) { return m_rt->confirm(str(text), str(title)); }
QVariant AppApi::input(const QVariant &prompt, const QVariant &def, const QVariant &title)
{
    bool ok = false;
    QString r = m_rt->input(str(prompt), str(def), str(title), &ok);
    return ok ? QVariant(r) : QVariant();
}
QObject *AppApi::widget(const QVariant &name) { return m_rt->scripts() ? m_rt->scripts()->proxy(str(name)) : 0; }
QVariant AppApi::widgets() { return m_rt->widgetNames(); }
bool AppApi::runMacro(const QVariant &name) { return m_rt->runMacro(str(name)); }

QObject *AppApi::createWidget(const QVariant &type, const QVariant &name, const QVariant &x, const QVariant &y, const QVariant &w,
                              const QVariant &h, const QVariant &props, const QVariant &form)
{
    // Also accepts a single options object: app.createWidget({type: 'Button', name: 'b', x: 10, y: 10, text: 'Go'})
    QVariant t = normalize(type);
    QVariantMap p = normalize(props).toMap();
    QString tn, nm, fm = str(form);
    QRect g;
    if (t.type() == QVariant::Map) {
        QVariantMap o = t.toMap();
        tn = o.take(QStringLiteral("type")).toString();
        nm = o.take(QStringLiteral("name")).toString();
        fm = o.take(QStringLiteral("form")).toString();
        int gx = o.take(QStringLiteral("x")).toInt(), gy = o.take(QStringLiteral("y")).toInt();
        int gw = o.contains(QStringLiteral("width")) ? o.take(QStringLiteral("width")).toInt() : o.take(QStringLiteral("w")).toInt();
        int gh = o.contains(QStringLiteral("height")) ? o.take(QStringLiteral("height")).toInt() : o.take(QStringLiteral("h")).toInt();
        g = QRect(gx, gy, gw > 0 ? gw : -1, gh > 0 ? gh : -1);
        p = o;
    } else {
        tn = str(type);
        nm = str(name);
        int gw = normalize(w).toInt(), gh = normalize(h).toInt();
        g = QRect(normalize(x).toInt(), normalize(y).toInt(), gw > 0 ? gw : -1, gh > 0 ? gh : -1);
    }
    QString err;
    const WidgetType *wt = WidgetRegistry::instance().type(tn);
    QRect geom = g;
    if (g.width() <= 0 || g.height() <= 0) {
        QSize def = wt ? wt->defaultSize : QSize(120, 28);
        geom = QRect(g.topLeft(), QSize(g.width() > 0 ? g.width() : def.width(), g.height() > 0 ? g.height() : def.height()));
    }
    QWidget *created = m_rt->createWidget(tn, nm, geom, p, fm, &err);
    if (!created) { m_rt->reportError(QStringLiteral("app.createWidget: ") + err); return 0; }
    return m_rt->scripts() ? m_rt->scripts()->proxy(created->objectName()) : 0;
}

bool AppApi::removeWidget(const QVariant &name) { return m_rt->removeWidget(str(name)); }

bool AppApi::setProperty(const QVariant &widget, const QVariant &property, const QVariant &value)
{
    WidgetProxy *p = m_rt->scripts() ? m_rt->scripts()->proxy(str(widget)) : 0;
    if (!p) return false;
    p->set(property, value);
    return true;
}

QVariant AppApi::getProperty(const QVariant &widget, const QVariant &property)
{
    WidgetProxy *p = m_rt->scripts() ? m_rt->scripts()->proxy(str(widget)) : 0;
    return p ? p->get(property) : QVariant();
}

QVariant AppApi::widgetTypes()
{
    QVariantList l;
    foreach (const WidgetType &t, WidgetRegistry::instance().types()) l << t.id;
    return l;
}

QVariant AppApi::properties(const QVariant &widgetOrType)
{
    QString n = str(widgetOrType);
    const WidgetType *t = WidgetRegistry::instance().type(n);
    if (t) {
        QVariantMap m;
        foreach (const PropDef &p, t->props) m.insert(p.name, p.def);
        return m;
    }
    WidgetProxy *p = m_rt->scripts() ? m_rt->scripts()->proxy(n) : 0;
    return p ? p->properties() : QVariant();
}
QVariant AppApi::forms() { return m_rt->formNames(); }
void AppApi::showForm(const QVariant &name, const QVariant &data) { m_rt->showForm(str(name), normalize(data)); }
QVariant AppApi::openDialog(const QVariant &name, const QVariant &data) { return m_rt->openDialog(str(name), normalize(data)); }
bool AppApi::openWindow(const QVariant &name, const QVariant &data) { return m_rt->openWindow(str(name), normalize(data)); }
bool AppApi::closeForm(const QVariant &result, const QVariant &name) { return m_rt->closeForm(normalize(result), str(name)); }
void AppApi::keepOpen() { m_rt->keepOpen(); }
bool AppApi::isOpen(const QVariant &name) { return m_rt->isFormOpen(str(name)); }
QVariant AppApi::openForms() { return m_rt->openForms(); }
bool AppApi::goBack() { return m_rt->go(-1); }
bool AppApi::goForward() { return m_rt->go(1); }
bool AppApi::canGoBack() { return m_rt->canGo(-1); }
bool AppApi::canGoForward() { return m_rt->canGo(1); }
QVariant AppApi::currentForm() { return m_rt->currentForm(); }
QVariant AppApi::openFile(const QVariant &filter, const QVariant &title) { return m_rt->openFile(str(filter), str(title)); }
QVariant AppApi::saveFile(const QVariant &filter, const QVariant &defaultName) { return m_rt->saveFile(str(filter), str(defaultName)); }
void AppApi::setStatus(const QVariant &text) { m_rt->setStatus(str(text)); }
void AppApi::setTitle(const QVariant &text)
{
    if (m_rt->dialogParent()) m_rt->dialogParent()->window()->setWindowTitle(str(text));
}

QVariant FormProxy::show(const QVariant &data)
{
    foreach (const FormModel &m, m_rt->project().forms) if (m.name == m_name) { if (m.opensAs == QLatin1String("dialog") && !m_rt->isPage(m_name)) return showDialog(data); }
    m_rt->showForm(m_name, normalize(data));
    return QVariant();
}
QVariant FormProxy::showDialog(const QVariant &data) { return m_rt->openDialog(m_name, normalize(data)); }
bool FormProxy::close(const QVariant &result) { return m_rt->closeForm(normalize(result), m_name); }
QVariant FormProxy::isOpen() { return m_rt->isPage(m_name) ? m_rt->currentForm() == m_name : m_rt->isFormOpen(m_name); }
QVariant FormProxy::getTitle() { return m_rt->formTitle(m_name); }
void FormProxy::setTitle(const QVariant &title) { m_rt->setFormTitle(m_name, str(title)); }
QVariant FormProxy::get(const QVariant &property) { return this->property(str(property).toLatin1()); }
void FormProxy::set(const QVariant &property, const QVariant &value)
{
    const QString p = str(property).toLower();
    if (p == QLatin1String("title") || p == QLatin1String("caption") || p == QLatin1String("text")) setTitle(value);
    else m_rt->reportError(QStringLiteral("%1.%2: a form has only the property title").arg(m_name, str(property)));
}

void AppApi::refresh() { if (m_rt->binder()) m_rt->binder()->refreshAll(); }
void AppApi::quit() { m_rt->quit(); }
QVariant AppApi::now() { return QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")); }
QVariant AppApi::today() { return QDate::currentDate().toString(Qt::ISODate); }
QVariant AppApi::appDir() { return sgabAppDir(); }
QVariant AppApi::dataDir()
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return d.isEmpty() ? QDir::homePath() : d;
}
QVariant AppApi::tempDir() { return QDir::tempPath(); }
QVariant AppApi::name() { return m_rt->project().name; }
void AppApi::processEvents() { QCoreApplication::processEvents(); }

QVariant AppApi::currentUser() { return m_rt->currentUser().name; }
QVariant AppApi::currentRole() { return m_rt->currentUser().role; }
bool AppApi::isLoggedIn() { return m_rt->isSignedIn(); }
void AppApi::logout() { m_rt->logout(); }

// ---------------------------------------------------------------- auth
// ---------------------------------------------------------------- qr
QVariant QrApi::readAll(const QVariant &path)
{
    m_lastError.clear();
    QVariantList out;
    const QImage i = QrTools::loadPicture(WidgetFactory::resolvePath(normalize(path).toString()), &m_lastError);
    if (i.isNull()) return out;
    foreach (const Qr::Found &f, Qr::read(i)) out << f.text;
    if (out.isEmpty()) m_lastError = tr("There is no QR code in this picture, or it is too blurred to read.");
    return out;
}

QVariant QrApi::read(const QVariant &path)
{
    m_lastError.clear();
    const QImage i = QrTools::loadPicture(WidgetFactory::resolvePath(normalize(path).toString()), &m_lastError);
    if (i.isNull()) return QString();
    const QVector<Qr::Found> found = Qr::read(i, false);
    if (!found.isEmpty()) return found.first().text;
    m_lastError = tr("There is no QR code in this picture, or it is too blurred to read.");
    return QString();
}

QVariant QrApi::scan(const QVariant &title)
{
    m_lastError.clear();
    return m_rt->scanQr(normalize(title).toString());
}

bool QrApi::save(const QVariant &text, const QVariant &path, const QVariant &options)
{
    m_lastError.clear();
    const QVariant o = normalize(options);
    QVariantMap m = o.toMap();
    if (o.type() == QVariant::String) m.insert(QStringLiteral("colorMode"), o);
    const int size = m.value(QStringLiteral("size"), 1024).toInt();
    if (QrTools::save(normalize(text).toString(), QrTools::styleFrom(m), normalize(path).toString(), size, &m_lastError)) return true;
    m_rt->reportError(QStringLiteral("qr.save: %1").arg(m_lastError));
    return false;
}

bool AuthApi::done(bool ok, const QString &err)
{
    m_lastError = ok ? QString() : err;
    if (!ok && !err.isEmpty()) m_rt->print(QStringLiteral("auth: ") + err);
    return ok;
}

QVariant AuthApi::currentUser() { return m_rt->currentUser().name; }
QVariant AuthApi::currentRole() { return m_rt->currentUser().role; }
QVariant AuthApi::currentFullName() { const Auth::User u = m_rt->currentUser(); return u.fullName.isEmpty() ? u.name : u.fullName; }
QVariant AuthApi::isLoggedIn() { return m_rt->isSignedIn(); }
QVariant AuthApi::admin() { return m_rt->currentUser().isAdmin(); }
QVariant AuthApi::loginRequired() { return m_rt->loginRequired(); }
bool AuthApi::hasRole(const QVariant &role) { return m_rt->hasRole(role.toString()); }
bool AuthApi::canOpen(const QVariant &form) { return m_rt->canOpenForm(form.toString()); }

bool AuthApi::login(const QVariant &user, const QVariant &password)
{
    QString err;
    return done(m_rt->login(user.toString(), password.toString(), &err), err);
}

void AuthApi::logout() { m_rt->logout(); }

bool AuthApi::loginWithFace()
{
    QString err;
    const bool ok = m_rt->loginWithKey(Auth::FaceKey, &err);
    m_lastError = ok ? QString() : err;
    return ok;
}

bool AuthApi::loginWithFingerprint()
{
    QString err;
    const bool ok = m_rt->loginWithKey(Auth::FingerprintKey, &err);
    m_lastError = ok ? QString() : err;
    return ok;
}

void AuthApi::setUpSignIn() { m_rt->promptSignInKeys(); }
bool AuthApi::hasFace(const QVariant &user) { return m_rt->hasKey(Auth::FaceKey, user.toString()); }
bool AuthApi::hasFingerprint(const QVariant &user) { return m_rt->hasKey(Auth::FingerprintKey, user.toString()); }

bool AuthApi::changePassword(const QVariant &current, const QVariant &password)
{
    QString err;
    return done(m_rt->changePassword(current.toString(), password.toString(), password.toString(), &err), err);
}

bool AuthApi::addUser(const QVariant &user, const QVariant &password, const QVariant &role, const QVariant &fullName)
{
    QString err;
    Auth::UserStore st(m_rt->database());
    st.ensure();
    const QString r = role.toString().trimmed().isEmpty() ? QStringLiteral("user") : role.toString();
    return done(st.addUser(user.toString(), password.toString(), r, fullName.toString(), m_rt->project().minPasswordLength, &err), err);
}

bool AuthApi::removeUser(const QVariant &user)
{
    QString err;
    if (m_rt->currentUser().name.compare(user.toString().trimmed(), Qt::CaseInsensitive) == 0) return done(false, QStringLiteral("You cannot remove the signed-in account."));
    return done(Auth::UserStore(m_rt->database()).removeUser(user.toString(), &err), err);
}

bool AuthApi::setPassword(const QVariant &user, const QVariant &password, const QVariant &mustChange)
{
    QString err;
    return done(Auth::UserStore(m_rt->database()).setPassword(user.toString(), password.toString(), m_rt->project().minPasswordLength, &err, mustChange.toBool()), err);
}

bool AuthApi::setRole(const QVariant &user, const QVariant &role)
{
    QString err;
    return done(Auth::UserStore(m_rt->database()).setRole(user.toString(), role.toString(), &err), err);
}

bool AuthApi::setActive(const QVariant &user, const QVariant &active)
{
    QString err;
    return done(Auth::UserStore(m_rt->database()).setActive(user.toString(), active.toBool(), &err), err);
}

bool AuthApi::unlock(const QVariant &user) { return done(Auth::UserStore(m_rt->database()).unlock(user.toString()), QStringLiteral("No such user.")); }

QVariant AuthApi::users()
{
    QVariantList out;
    foreach (const Auth::User &u, Auth::UserStore(m_rt->database()).users()) out << u.toMap();
    return out;
}

QVariant AuthApi::userInfo(const QVariant &user)
{
    Auth::User u = Auth::UserStore(m_rt->database()).user(user.toString());
    return u.isValid() ? QVariant(u.toMap()) : QVariant();
}

QVariant AuthApi::userCount() { return Auth::UserStore(m_rt->database()).count(); }
QVariant AuthApi::history(const QVariant &max) { return Auth::UserStore(m_rt->database()).history(max.isValid() ? max.toInt() : 100); }
QVariant AuthApi::checkPassword(const QVariant &password, const QVariant &user)
{
    return Auth::passwordProblem(password.toString(), user.toString(), m_rt->project().minPasswordLength);
}

// ---------------------------------------------------------------- db
static QVariantList params(const QVariant &p)
{
    QVariant v = normalize(p);
    if (!v.isValid() || v.isNull()) return QVariantList();
    if (v.type() == QVariant::List) return v.toList();
    return QVariantList() << v;
}

QVariant DbApi::query(const QVariant &sql, const QVariant &p)
{
    QueryResult r = m_rt->database()->query(str(sql), params(p));
    m_lastError = r.error;
    if (!r.ok()) { m_rt->reportError(QStringLiteral("db.query: ") + r.error); return QVariantList(); }
    ScriptApi::rememberColumns(r.columns);
    m_queryColumns = r.columns;
    return r.toMaps();
}

QVariant DbApi::rows(const QVariant &sql, const QVariant &p)
{
    QueryResult r = m_rt->database()->query(str(sql), params(p));
    m_lastError = r.error;
    if (!r.ok()) { m_rt->reportError(QStringLiteral("db.rows: ") + r.error); return QVariantList(); }
    return r.toArrays();
}

QVariant DbApi::table(const QVariant &sql, const QVariant &p)
{
    QueryResult r = m_rt->database()->query(str(sql), params(p));
    m_lastError = r.error;
    QVariantMap m;
    m["columns"] = r.columns;
    m["rows"] = r.toArrays();
    m["error"] = r.error;
    return m;
}

QVariant DbApi::scalar(const QVariant &sql, const QVariant &p)
{
    QueryResult r = m_rt->database()->query(str(sql), params(p));
    m_lastError = r.error;
    if (!r.ok()) { m_rt->reportError(QStringLiteral("db.scalar: ") + r.error); return QVariant(); }
    return r.rows.isEmpty() || r.rows.first().isEmpty() ? QVariant() : r.rows.first().first();
}

QVariant DbApi::exec(const QVariant &sql, const QVariant &p)
{
    QueryResult r = m_rt->database()->exec(str(sql), params(p));
    m_lastError = r.error;
    if (!r.ok()) { m_rt->reportError(QStringLiteral("db.exec: ") + r.error); return -1; }
    return r.affected;
}

QVariant DbApi::insert(const QVariant &table, const QVariant &values)
{
    QVariant id = m_rt->database()->insertRow(str(table), normalize(values).toMap());
    if (!id.isValid()) { m_lastError = m_rt->database()->lastError(); m_rt->reportError(QStringLiteral("db.insert: ") + m_lastError); }
    return id;
}

QVariant DbApi::update(const QVariant &table, const QVariant &values, const QVariant &where, const QVariant &p)
{
    int n = m_rt->database()->updateRows(str(table), normalize(values).toMap(), str(where), params(p));
    if (n < 0) { m_lastError = m_rt->database()->lastError(); m_rt->reportError(QStringLiteral("db.update: ") + m_lastError); }
    return n;
}

QVariant DbApi::remove(const QVariant &table, const QVariant &where, const QVariant &p)
{
    int n = m_rt->database()->deleteRows(str(table), str(where), params(p));
    if (n < 0) { m_lastError = m_rt->database()->lastError(); m_rt->reportError(QStringLiteral("db.remove: ") + m_lastError); }
    return n;
}

QVariant DbApi::tables() { return m_rt->database()->tables(); }
QVariant DbApi::columns(const QVariant &table) { return m_rt->database()->columnNames(str(table)); }

QVariant DbApi::count(const QVariant &table, const QVariant &where)
{
    QString sql = QStringLiteral("SELECT COUNT(*) FROM %1").arg(Database::quoteIdent(str(table)));
    if (!str(where).trimmed().isEmpty()) sql += QStringLiteral(" WHERE ") + str(where);
    return m_rt->database()->scalar(sql);
}

bool DbApi::hasTable(const QVariant &table) { return m_rt->database()->hasTable(str(table)); }

bool DbApi::createTable(const QVariant &table, const QVariant &columns)
{
    QVariant c = normalize(columns);
    QStringList defs;
    defs << QStringLiteral("\"_id\" INTEGER PRIMARY KEY AUTOINCREMENT");
    if (c.type() == QVariant::Map) {
        QVariantMap m = c.toMap();
        for (QVariantMap::const_iterator it = m.constBegin(); it != m.constEnd(); ++it)
            defs << Database::quoteIdent(it.key()) + ' ' + it.value().toString();
    } else {
        foreach (const QVariant &v, toList(c)) defs << Database::quoteIdent(v.toString()) + QStringLiteral(" TEXT");
    }
    QueryResult r = m_rt->database()->exec(QStringLiteral("CREATE TABLE IF NOT EXISTS %1 (%2)").arg(Database::quoteIdent(str(table)), defs.join(", ")));
    m_lastError = r.error;
    if (!r.ok()) m_rt->reportError(QStringLiteral("db.createTable: ") + r.error);
    return r.ok();
}

bool DbApi::dropTable(const QVariant &table) { return m_rt->database()->dropTable(str(table)); }
bool DbApi::begin() { return !m_rt->database()->inTransaction() && m_rt->database()->transaction(); }
bool DbApi::commit() { bool ok = m_rt->database()->commit(); m_rt->database()->notifyChanged(); return ok; }
bool DbApi::rollback() { bool ok = m_rt->database()->rollback(); m_rt->database()->notifyChanged(); return ok; }
QVariant DbApi::current(const QVariant &table) { return m_rt->binder() ? m_rt->binder()->currentRecord(str(table)) : QVariantMap(); }
void DbApi::setCurrent(const QVariant &table, const QVariant &row) { if (m_rt->binder()) m_rt->binder()->setCurrentRow(str(table), normalize(row).toInt()); }
QVariant DbApi::lastError() { return m_lastError; }
QVariant DbApi::path() { return m_rt->database()->path(); }

static SheetDefinition defFrom(const QVariant &v)
{
    QVariant n = normalize(v);
    if (n.type() == QVariant::String) return SheetDefinition::fromJson(QJsonDocument::fromJson(n.toString().toUtf8()).object());
    return SheetDefinition::fromVariant(n);
}

QVariant DbApi::buildSheet(const QVariant &definition)
{
    SheetDefinition d = defFrom(definition);
    int n = SheetBuilder::build(*m_rt->database(), d, &m_lastError);
    if (n < 0) { m_rt->reportError(QStringLiteral("db.buildSheet: ") + m_lastError); return QVariant(); }
    m_lastError.clear();
    if (m_rt->binder()) m_rt->binder()->refreshAll();
    return n;
}

QVariant DbApi::previewSheet(const QVariant &definition, const QVariant &maxRows)
{
    QVariant m = normalize(maxRows);
    QueryResult r = SheetBuilder::preview(*m_rt->database(), defFrom(definition), m.isValid() && !m.isNull() ? m.toInt() : 200, &m_lastError);
    if (!r.ok()) { m_rt->reportError(QStringLiteral("db.previewSheet: ") + r.error); return QVariantList(); }
    return r.toMaps();
}

QVariant DbApi::rebuildSheet(const QVariant &name)
{
    int n = SheetBuilder::rebuild(*m_rt->database(), str(name), &m_lastError);
    if (n < 0) { m_rt->reportError(QStringLiteral("db.rebuildSheet: ") + m_lastError); return QVariant(); }
    if (m_rt->binder()) m_rt->binder()->refreshAll();
    return n;
}

QVariant DbApi::rebuildSheets()
{
    QStringList errors;
    int n = SheetBuilder::rebuildAll(*m_rt->database(), &errors);
    foreach (const QString &e, errors) m_rt->reportError(QStringLiteral("db.rebuildSheets: ") + e);
    if (m_rt->binder()) m_rt->binder()->refreshAll();
    return n;
}

QVariant DbApi::customSheets()
{
    QVariantList out;
    foreach (const SheetDefinition &d, SheetBuilder::definitions(*m_rt->database())) out << d.toJson().toVariantMap();
    return out;
}

bool DbApi::removeSheet(const QVariant &name, const QVariant &dropTable)
{
    return SheetBuilder::removeDefinition(*m_rt->database(), str(name), normalize(dropTable).toBool());
}

QVariant DbApi::formulaSql(const QVariant &formula)
{
    QString sql = SheetBuilder::formulaToSql(str(formula), 0, &m_lastError);
    if (sql.isEmpty()) m_rt->reportError(QStringLiteral("db.formulaSql: ") + m_lastError);
    return sql;
}

// ---------------------------------------------------------------- excel
static QVariant cellForScript(const QVariant &v)
{
    if (v.type() == QVariant::Date) return v.toDate().toString(Qt::ISODate);
    if (v.type() == QVariant::DateTime) return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    return v;
}

static const SheetData *pickSheet(const WorkbookData &wb, const QString &sheet)
{
    if (wb.sheets.isEmpty()) return 0;
    if (sheet.isEmpty()) return &wb.sheets.first();
    bool isIndex = false;
    int idx = sheet.toInt(&isIndex);
    if (isIndex && idx >= 0 && idx < wb.sheets.size()) return &wb.sheets.at(idx);
    return wb.sheet(sheet);
}

QVariant ExcelApi::sheets(const QVariant &path)
{
    WorkbookData wb;
    if (!Importer::readAny(str(path), wb, &m_lastError)) { m_rt->reportError(QStringLiteral("excel.sheets: ") + m_lastError); return QVariantList(); }
    return wb.sheetNames();
}

QVariant ExcelApi::read(const QVariant &path, const QVariant &sheet)
{
    WorkbookData wb;
    if (!Importer::readAny(str(path), wb, &m_lastError)) { m_rt->reportError(QStringLiteral("excel.read: ") + m_lastError); return QVariantList(); }
    const SheetData *s = pickSheet(wb, str(sheet));
    if (!s) { m_lastError = QStringLiteral("Sheet not found: ") + str(sheet); m_rt->reportError(m_lastError); return QVariantList(); }
    QVariantList rows;
    const int cols = s->columnCount();
    foreach (const QVariantList &r, s->rows) {
        QVariantList row;
        for (int c = 0; c < cols; ++c) row << cellForScript(c < r.size() ? r.at(c) : QVariant());
        rows << QVariant(row);
    }
    return rows;
}

QVariant ExcelApi::readObjects(const QVariant &path, const QVariant &sheet)
{
    WorkbookData wb;
    if (!Importer::readAny(str(path), wb, &m_lastError)) { m_rt->reportError(QStringLiteral("excel.readObjects: ") + m_lastError); return QVariantList(); }
    const SheetData *s = pickSheet(wb, str(sheet));
    if (!s) return QVariantList();
    int header = Importer::detectHeaderRow(*s);
    int cols = s->columnCount();
    QStringList names = Importer::makeColumnNames(header >= 0 ? s->rows.value(header) : QVariantList(), cols);
    QVariantList out;
    for (int r = header + 1; r < s->rows.size(); ++r) {
        QVariantMap m;
        bool any = false;
        for (int c = 0; c < cols; ++c) {
            QVariant v = s->cell(r, c);
            if (v.isValid() && !v.toString().isEmpty()) any = true;
            m.insert(names.at(c), cellForScript(v));
        }
        if (any) out << m;
    }
    return out;
}

QVariant ExcelApi::importFile(const QVariant &path, const QVariant &options)
{
    QVariantMap o = normalize(options).toMap();
    QStringList sheets;
    foreach (const QVariant &s, toList(o.value("sheets"))) sheets << s.toString();
    QString err;
    QStringList tables = m_rt->importExcel(str(path), sheets, o.value("prefix").toString(), o.value("mode").toString() != QLatin1String("append"), &err);
    m_lastError = err;
    return tables;
}

QVariant ExcelApi::importSheet(const QVariant &path, const QVariant &sheet, const QVariant &table, const QVariant &headerRow)
{
    WorkbookData wb;
    if (!Importer::readAny(str(path), wb, &m_lastError)) { m_rt->reportError(QStringLiteral("excel.importSheet: ") + m_lastError); return QVariant(); }
    const SheetData *s = pickSheet(wb, str(sheet));
    if (!s) { m_lastError = QStringLiteral("Sheet not found: ") + str(sheet); m_rt->reportError(m_lastError); return QVariant(); }
    ImportOptions opts;
    opts.tableName = str(table);
    QVariant hr = normalize(headerRow);
    if (hr.isValid() && !hr.isNull()) opts.headerRow = hr.toInt() - 1;   // 1-based in scripts, like Excel
    ImportResult r = Importer::importSheet(*m_rt->database(), *s, opts, str(path));
    if (!r.ok()) { m_lastError = r.error; m_rt->reportError(QStringLiteral("excel.importSheet: ") + r.error); return QVariant(); }
    return r.rows;
}

bool ExcelApi::exportTable(const QVariant &table, const QVariant &path)
{
    bool ok = Importer::exportTables(*m_rt->database(), QStringList() << str(table), str(path), &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.exportTable: ") + m_lastError);
    return ok;
}

bool ExcelApi::exportTables(const QVariant &tables, const QVariant &path)
{
    QStringList t;
    foreach (const QVariant &v, toList(tables)) t << v.toString();
    if (t.isEmpty()) t = m_rt->database()->tables();
    bool ok = Importer::exportTables(*m_rt->database(), t, str(path), &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.exportTables: ") + m_lastError);
    return ok;
}

bool ExcelApi::exportQuery(const QVariant &sql, const QVariant &path, const QVariant &sheetName)
{
    QString err;
    SheetData s = Importer::queryToSheet(*m_rt->database(), str(sql), str(sheetName).isEmpty() ? QStringLiteral("Query") : str(sheetName), &err);
    if (!err.isEmpty()) { m_lastError = err; m_rt->reportError(QStringLiteral("excel.exportQuery: ") + err); return false; }
    WorkbookData wb;
    wb.sheets << s;
    bool ok = Importer::writeWorkbook(str(path), wb, &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.exportQuery: ") + m_lastError);
    return ok;
}

bool ExcelApi::exportSource(const QVariant &sourceFile, const QVariant &path)
{
    bool ok = Importer::exportSource(*m_rt->database(), str(sourceFile), str(path), &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.exportSource: ") + m_lastError);
    return ok;
}

static SheetData rowsToSheet(const QVariant &rowsV, const QString &name)
{
    SheetData s;
    s.name = name;
    QStringList columns;
    QList<QVariantList> rows;
    ScriptApi::tabular(rowsV, &columns, &rows);
    if (!columns.isEmpty()) {
        QVariantList header;
        foreach (const QString &c, columns) header << c;
        s.rows << header;
    }
    foreach (const QVariantList &r, rows) s.rows << r;
    return s;
}

bool ExcelApi::write(const QVariant &path, const QVariant &rows, const QVariant &sheetName)
{
    WorkbookData wb;
    wb.sheets << rowsToSheet(rows, str(sheetName).isEmpty() ? QStringLiteral("Sheet1") : str(sheetName));
    bool ok = Importer::writeWorkbook(str(path), wb, &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.write: ") + m_lastError);
    return ok;
}

bool ExcelApi::writeSheets(const QVariant &path, const QVariant &sheets)
{
    WorkbookData wb;
    const QVariant v = normalize(sheets);
    // [[name, rows], ...] keeps the order of the sheets (scripts pass {name: rows}, see prelude.js)
    if (v.type() == QVariant::List) foreach (const QVariant &p, v.toList()) wb.sheets << rowsToSheet(toList(p).value(1), toList(p).value(0).toString());
    QVariantMap m = v.toMap();
    for (QVariantMap::const_iterator it = m.constBegin(); it != m.constEnd(); ++it) wb.sheets << rowsToSheet(it.value(), it.key());
    bool ok = Importer::writeWorkbook(str(path), wb, &m_lastError);
    if (!ok) m_rt->reportError(QStringLiteral("excel.writeSheets: ") + m_lastError);
    return ok;
}

QVariant ExcelApi::sources() { return m_rt->database()->sources(); }

// ---------------------------------------------------------------- analysis
QVariant AnalysisApi::describe(const QVariant &table) { return Analyzer::analyze(*m_rt->database(), str(table)).toMap(); }

QVariant AnalysisApi::column(const QVariant &table, const QVariant &column)
{
    TableAnalysis a = Analyzer::analyze(*m_rt->database(), str(table));
    foreach (const ColumnStats &s, a.columns) if (s.name.compare(str(column), Qt::CaseInsensitive) == 0) return s.toMap();
    return QVariantMap();
}

QVariant AnalysisApi::recommendations(const QVariant &table)
{
    QStringList out;
    foreach (const Recommendation &r, Analyzer::analyze(*m_rt->database(), str(table)).recommendations)
        out << QStringLiteral("[%1] %2%3").arg(r.severity.toUpper(), r.column.isEmpty() ? QString() : r.column + QStringLiteral(": "), r.message);
    return out;
}

QVariant AnalysisApi::insights(const QVariant &table) { return Analyzer::analyze(*m_rt->database(), str(table)).insights; }

QVariant AnalysisApi::correlation(const QVariant &table, const QVariant &a, const QVariant &b)
{
    QueryResult r = m_rt->database()->query(QStringLiteral("SELECT %1, %2 FROM %3 WHERE %1 IS NOT NULL AND %2 IS NOT NULL")
                                                .arg(Database::quoteIdent(str(a)), Database::quoteIdent(str(b)), Database::quoteIdent(str(table))));
    QVector<double> x, y;
    foreach (const QVariantList &row, r.rows) { x << row.at(0).toDouble(); y << row.at(1).toDouble(); }
    return Analyzer::pearson(x, y);
}

QVariant AnalysisApi::groupBy(const QVariant &table, const QVariant &column, const QVariant &valueColumn, const QVariant &func)
{
    QueryResult r = Analyzer::groupBy(*m_rt->database(), str(table), str(column), str(valueColumn).isEmpty() ? QStringLiteral("*") : str(valueColumn),
                                      str(func).isEmpty() ? QStringLiteral("SUM") : str(func), 1000);
    if (!r.ok()) m_rt->reportError(QStringLiteral("analysis.groupBy: ") + r.error);
    return r.toMaps();
}

QVariant AnalysisApi::outliers(const QVariant &table, const QVariant &column)
{
    TableAnalysis a = Analyzer::analyze(*m_rt->database(), str(table));
    foreach (const ColumnStats &s, a.columns) {
        if (s.name.compare(str(column), Qt::CaseInsensitive) != 0 || s.kind != QLatin1String("numeric")) continue;
        double iqr = s.q3 - s.q1;
        QueryResult r = m_rt->database()->query(QStringLiteral("SELECT * FROM %1 WHERE %2 < ? OR %2 > ?").arg(Database::quoteIdent(str(table)), Database::quoteIdent(s.name)),
                                                QVariantList() << s.q1 - 1.5 * iqr << s.q3 + 1.5 * iqr);
        return r.toMaps();
    }
    return QVariantList();
}

QVariant AnalysisApi::html(const QVariant &table) { return Analyzer::htmlForTable(Analyzer::analyze(*m_rt->database(), str(table))); }

// ---------------------------------------------------------------- report
void ReportApi::clear() { m_rt->report().clear(); }
void ReportApi::title(const QVariant &text) { m_rt->report().setTitle(str(text)); }
void ReportApi::heading(const QVariant &text, const QVariant &level) { m_rt->report().heading(str(text), normalize(level).isValid() ? normalize(level).toInt() : 2); }
void ReportApi::text(const QVariant &text) { m_rt->report().text(str(text)); }
void ReportApi::html(const QVariant &h) { m_rt->report().html(str(h)); }
void ReportApi::kpi(const QVariant &label, const QVariant &value)
{
    QVariant v = normalize(value);
    QString s = (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) ? Analyzer::formatNumber(v.toDouble()) : v.toString();
    m_rt->report().kpi(str(label), s);
}
void ReportApi::table(const QVariant &rowsOrSql, const QVariant &caption)
{
    QVariant v = normalize(rowsOrSql);
    if (v.type() == QVariant::String) m_rt->report().tableFromSql(v.toString(), str(caption));
    else {
        QStringList columns;
        QList<QVariantList> rows;
        ScriptApi::tabular(v, &columns, &rows);
        if (columns.isEmpty() && !rows.isEmpty()) foreach (const QVariant &h, rows.takeFirst()) columns << h.toString();   // 2D array: titles first
        m_rt->report().table(columns, rows.toVector(), str(caption));
    }
}
void ReportApi::chart(const QVariant &rowsOrSql, const QVariant &type, const QVariant &title)
{
    QVariant v = normalize(rowsOrSql);
    QString t = str(type).isEmpty() ? QStringLiteral("bar") : str(type);
    if (v.type() == QVariant::String) { m_rt->report().chartFromSql(v.toString(), t, str(title)); return; }
    QStringList series;
    const QVariantList rows = ScriptApi::chartRows(v, &series);
    m_rt->report().chart(rows, t, str(title), series);
}
void ReportApi::analysis(const QVariant &table, const QVariant &charts)
{
    bool c = normalize(charts).isValid() ? normalize(charts).toBool() : true;
    if (str(table).isEmpty()) m_rt->report().fullAnalysis(QStringList(), c);
    else m_rt->report().analysis(str(table), c);
}
void ReportApi::overview() { m_rt->report().overview(); }
void ReportApi::show() { m_rt->showReport(m_rt->report()); }
void ReportApi::showIn(const QVariant &widgetName)
{
    QTextBrowser *b = qobject_cast<QTextBrowser *>(m_rt->widget(str(widgetName)));
    if (!b) { m_rt->reportError(QStringLiteral("report.showIn: '%1' is not a Report View").arg(str(widgetName))); return; }
    ReportWindow::loadInto(b, m_rt->report());
}
bool ReportApi::saveHtml(const QVariant &path) { QString e; bool ok = m_rt->report().saveHtml(str(path), &e); if (!ok) m_rt->reportError(e); return ok; }
bool ReportApi::savePdf(const QVariant &path) { QString e; bool ok = m_rt->report().savePdf(str(path), &e); if (!ok) m_rt->reportError(e); return ok; }
QVariant ReportApi::toHtml() { return m_rt->report().toHtml(true); }

// ---------------------------------------------------------------- widget proxy
WidgetProxy::WidgetProxy(AppRuntime *rt, QWidget *w, const QString &name, const QString &type, QObject *parent)
    : QObject(parent), m_rt(rt), m_w(w), m_name(name), m_type(type)
{
}

#define REQUIRE_W(ret) if (!w()) { m_rt->reportError(QStringLiteral("Widget '%1' no longer exists").arg(m_name)); return ret; }

QVariant WidgetProxy::get(const QVariant &property)
{
    QString p = str(property);
    QString l = p.toLower();
    if (l == "text") return getText();
    if (l == "value") return getValue();
    if (l == "checked") return isChecked();
    if (l == "enabled") return isEnabled();
    if (l == "visible") return isVisible();
    if (l == "items") return getItems();
    if (l == "currentindex") return getCurrentIndex();
    if (l == "currenttext") return getCurrentText();
    if (l == "title") return getTitle();
    if (l == "html") return getHtml();
    if (l == "name") return m_name;
    if (l == "type") return m_type;
    // derived properties of the modern widgets, the same for every language (Python reads through get)
    if (l == "selected" && m_type == QLatin1String("Tags")) return getValue();
    if (l == "current" && (m_type == QLatin1String("TabBar") || m_type == QLatin1String("Steps") || m_type == QLatin1String("Accordion"))) return getCurrentIndex();
    if (l == "running" && m_type == QLatin1String("Spinner")) return getValue();
    REQUIRE_W(QVariant());
    QVariant v = m_rt->widgetProperty(m_name, p);
    if (v.isValid()) return v;
    return w()->property(p.toLatin1());
}

void WidgetProxy::set(const QVariant &property, const QVariant &value)
{
    QString p = str(property);
    QString l = p.toLower();
    if (l == "text") setText(value);
    else if (l == "value") setValue(value);
    else if (l == "checked") setChecked(value);
    else if (l == "enabled") setEnabled(value);
    else if (l == "visible") setVisible(value);
    else if (l == "items") setItems(value);
    else if (l == "currentindex") setCurrentIndex(value);
    else if (l == "title") setTitle(value);
    else if (l == "html") setHtml(value);
    else if (l == "current" && (m_type == QLatin1String("TabBar") || m_type == QLatin1String("Steps") || m_type == QLatin1String("Accordion"))) setCurrentIndex(value);
    else {
        REQUIRE_W();
        // any designer property (fontSize, bindQuery, chartType, x, width...) or, failing that, a Qt property
        if (!m_rt->setWidgetProperty(m_name, p, normalize(value))) w()->setProperty(p.toLatin1(), normalize(value));
    }
}

QVariant WidgetProxy::getText() { REQUIRE_W(QVariant()); return WidgetAdapter::text(w()); }
void WidgetProxy::writeBack()
{
    QWidget *wd = w();
    if (!wd || !m_rt || !m_rt->binder()) return;
    const QString table = wd->property("sgabBindTable").toString();
    const QString column = wd->property("sgabBindColumn").toString();
    if (table.isEmpty() || column.isEmpty()) return;
    if (m_type == QLatin1String("Label") || m_type == QLatin1String("QrCode") || m_type == QLatin1String("DataGrid") || m_type == QLatin1String("RecordNavigator")) return;
    if (m_rt->binder()->currentRow(table) < 0) return;
    m_rt->binder()->setField(table, column, WidgetAdapter::value(wd));
}

void WidgetProxy::remember(const char *key, const QVariant &value) { m_rt->rememberProperty(m_name, QLatin1String(key), value); }
void WidgetProxy::setText(const QVariant &v) { REQUIRE_W(); WidgetAdapter::setText(w(), str(v)); remember("text", str(v)); writeBack(); }
QVariant WidgetProxy::getValue() { REQUIRE_W(QVariant()); return WidgetAdapter::value(w()); }
void WidgetProxy::setValue(const QVariant &v) { REQUIRE_W(); WidgetAdapter::setValue(w(), normalize(v)); remember("value", normalize(v)); writeBack(); }
QVariant WidgetProxy::isChecked()
{
    REQUIRE_W(false);
    QAbstractButton *b = qobject_cast<QAbstractButton *>(w());
    return b ? b->isChecked() : false;
}
void WidgetProxy::setChecked(const QVariant &v) { REQUIRE_W(); if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w())) { b->setChecked(normalize(v).toBool()); remember("checked", normalize(v).toBool()); writeBack(); } }
QVariant WidgetProxy::isEnabled() { REQUIRE_W(false); return w()->isEnabled(); }
void WidgetProxy::setEnabled(const QVariant &v) { REQUIRE_W(); w()->setEnabled(normalize(v).toBool()); remember("enabled", normalize(v).toBool()); }
QVariant WidgetProxy::isVisible() { REQUIRE_W(false); return !w()->isHidden(); }
void WidgetProxy::setVisible(const QVariant &v) { REQUIRE_W(); w()->setVisible(normalize(v).toBool()); remember("visible", normalize(v).toBool()); }
QVariant WidgetProxy::getItems() { REQUIRE_W(QVariantList()); return WidgetAdapter::items(w()); }
void WidgetProxy::setItems(const QVariant &items) { REQUIRE_W(); WidgetAdapter::setItems(w(), toList(items)); remember("items", toList(items)); }
void WidgetProxy::addItem(const QVariant &item) { REQUIRE_W(); WidgetAdapter::addItem(w(), normalize(item)); }
void WidgetProxy::clear() { REQUIRE_W(); WidgetAdapter::clear(w()); }
QVariant WidgetProxy::count()
{
    REQUIRE_W(0);
    if (QTableView *v = qobject_cast<QTableView *>(w())) return v->model() ? v->model()->rowCount() : 0;
    return WidgetAdapter::items(w()).size();
}
QVariant WidgetProxy::getCurrentIndex() { REQUIRE_W(-1); return WidgetAdapter::currentIndex(w()); }
void WidgetProxy::setCurrentIndex(const QVariant &i) { REQUIRE_W(); WidgetAdapter::setCurrentIndex(w(), normalize(i).toInt()); }
QVariant WidgetProxy::getCurrentText() { REQUIRE_W(QVariant()); return WidgetAdapter::value(w()).toString(); }
QVariant WidgetProxy::getTitle()
{
    REQUIRE_W(QVariant());
    if (KpiCard *k = qobject_cast<KpiCard *>(w())) return k->title();
    if (ChartWidget *c = qobject_cast<ChartWidget *>(w())) return c->title();
    QString mt;
    if (ModernFactory::title(w(), &mt)) return mt;
    const WidgetType *wt = WidgetRegistry::instance().type(m_type);
    if (wt && wt->prop(QStringLiteral("title"))) return m_rt->widgetProperty(m_name, QStringLiteral("title"));
    return WidgetAdapter::text(w());
}
void WidgetProxy::setTitle(const QVariant &t)
{
    REQUIRE_W();
    if (KpiCard *k = qobject_cast<KpiCard *>(w())) k->setTitle(str(t));
    else if (ChartWidget *c = qobject_cast<ChartWidget *>(w())) c->setTitle(str(t));
    else if (!ModernFactory::setTitle(w(), str(t))) {
        const WidgetType *wt = WidgetRegistry::instance().type(m_type);
        if (wt && wt->prop(QStringLiteral("title"))) { m_rt->setWidgetProperty(m_name, QStringLiteral("title"), str(t)); return; }
        WidgetAdapter::setText(w(), str(t));
    }
    remember("title", str(t));
}
QVariant WidgetProxy::getHtml()
{
    REQUIRE_W(QVariant());
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w())) return b->toHtml();
    return WidgetAdapter::text(w());
}
void WidgetProxy::setHtml(const QVariant &h)
{
    REQUIRE_W();
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w())) b->setHtml(str(h));
    else WidgetAdapter::setText(w(), str(h));
    remember("html", str(h));
}
void WidgetProxy::append(const QVariant &text)
{
    REQUIRE_W();
    if (QTextBrowser *b = qobject_cast<QTextBrowser *>(w())) b->append(str(text));
    else WidgetAdapter::addItem(w(), str(text));
}

QVariant WidgetProxy::selectedRow()
{
    REQUIRE_W(QVariant());
    DataBinder *b = m_rt->binder();
    if (!b) return QVariantMap();
    if (qobject_cast<QTableView *>(w())) return b->gridRow(w(), b->gridSelectedRow(w()));
    QString table = w()->property("sgabBindTable").toString();
    return table.isEmpty() ? QVariant(QVariantMap()) : QVariant(b->currentRecord(table));
}
QVariant WidgetProxy::selectedIndex() { REQUIRE_W(-1); return m_rt->binder() ? m_rt->binder()->gridSelectedRow(w()) : -1; }
QVariant WidgetProxy::rows()
{
    REQUIRE_W(QVariantList());
    if (qobject_cast<SpreadsheetWidget *>(w())) return sheetRows();
    if (PivotTableWidget *pv = qobject_cast<PivotTableWidget *>(w())) return pv->pivotRows();
    return m_rt->binder() ? m_rt->binder()->gridRows(w()) : QVariantList();
}

// ---------------------------------------------------------------- spreadsheet

// ---------------------------------------------------------------- data grid

static DataGridView *gridOf(QWidget *w)
{
    if (TableManagerWidget *t = qobject_cast<TableManagerWidget *>(w)) return t->grid();
    return qobject_cast<DataGridView *>(w);
}

#define REQUIRE_GRID(ret) REQUIRE_W(ret) DataGridView *g = gridOf(w()); \
    if (!g) { m_rt->reportError(QStringLiteral("%1 is not a Data Grid").arg(m_name)); return ret; }

static int gridColumn(DataGridView *g, const QVariant &c)
{
    const QVariant v = normalize(c);
    if (v.type() == QVariant::String) return g->columnIndex(v.toString());
    // numbers count the columns shown, from 1
    int n = v.toInt();
    foreach (const GridColumn &x, g->columns()) if (!g->isColumnHidden(g->columnIndex(x.name)) && --n == 0) return g->columnIndex(x.name);
    return -1;
}

#define REQUIRE_COLUMN(c, ret) const int col = gridColumn(g, c); \
    if (col < 0) { m_rt->reportError(QStringLiteral("%1: no column '%2'").arg(m_name, str(c))); return ret; }

QVariant WidgetProxy::selectedRows()
{
    REQUIRE_GRID(QVariantList());
    QVariantList out;
    foreach (int r, g->selectedRows()) out << m_rt->binder()->gridRow(g, r);
    return out;
}
void WidgetProxy::sortBy(const QVariant &order) { REQUIRE_GRID(); g->sortBy(str(order)); }
void WidgetProxy::clearFilters() { REQUIRE_GRID(); g->clearFilters(); }
void WidgetProxy::filterColumn(const QVariant &column, const QVariant &what)
{
    REQUIRE_GRID();
    REQUIRE_COLUMN(column, );
    const QVariant v = normalize(what);
    GridFilter f;
    if (v.type() == QVariant::List || v.type() == QVariant::StringList) {
        f.useValues = true;
        foreach (const QVariant &x, toList(v)) {
            if (x.isNull() || x.toString().isEmpty()) f.blanks = true;
            else if (x.type() == QVariant::Double || x.type() == QVariant::Int || x.type() == QVariant::LongLong) {
                f.values << NumberFormat::plain(x);
                if (g->isNumericColumn(col) && !f.values.last().contains('.')) f.values << f.values.last() + QStringLiteral(".0");   // REAL columns
            } else f.values << x.toString();
        }
    } else if (!v.toString().trimmed().isEmpty() && !GridCondition::parse(v.toString(), &f.condition)) {
        f.condition.op = QStringLiteral("=");
        f.condition.a = v.toString();
    }
    g->setColumnFilter(g->columnNames().at(col), f);
}
QVariant WidgetProxy::column(const QVariant &column)
{
    REQUIRE_GRID(QVariantMap());
    REQUIRE_COLUMN(column, QVariantMap());
    const GridColumn c = g->column(col);
    QVariantMap m;
    m.insert(QStringLiteral("name"), c.name);
    foreach (const QString &k, GridColumn::keys()) m.insert(k, c.get(k));
    return m;
}
void WidgetProxy::setColumn(const QVariant &column, const QVariant &settings)
{
    REQUIRE_GRID();
    const QVariantMap m = normalize(settings).toMap();
    GridColumn c;
    const int col = gridColumn(g, column);
    if (col >= 0) c = g->column(col);
    else if (m.contains(QStringLiteral("formula"))) c.name = str(column);   // a new calculated column
    else { m_rt->reportError(QStringLiteral("%1: no column '%2'").arg(m_name, str(column))); return; }
    for (QVariantMap::const_iterator it = m.constBegin(); it != m.constEnd(); ++it)
        if (!c.set(it.key(), it.value())) m_rt->reportError(QStringLiteral("%1.setColumn: unknown setting '%2' (%3)").arg(m_name, it.key(), GridColumn::keys().join(QStringLiteral(", "))));
    g->setColumn(c);
}
void WidgetProxy::highlight(const QVariant &rule)
{
    REQUIRE_GRID();
    const QString line = str(rule).trimmed();
    if (line.isEmpty()) { g->setConditionalFormats(QString()); return; }
    const GridRule r = GridRule::parse(line, g->columnNames());
    if (!r.error.isEmpty()) { m_rt->reportError(QStringLiteral("%1.highlight: %2").arg(m_name, r.error)); return; }
    if (g->conditionalFormats().split('\n').contains(line)) return;
    g->setConditionalFormats(g->conditionalFormats().trimmed().isEmpty() ? line : g->conditionalFormats() + '\n' + line);
}
QVariant WidgetProxy::total(const QVariant &column, const QVariant &function)
{
    REQUIRE_GRID(QVariant());
    REQUIRE_COLUMN(column, QVariant());
    QString f = str(function);
    if (f.isEmpty() && g->column(col).total.isEmpty()) f = QStringLiteral("sum");
    return g->total(col, f);
}
QVariant WidgetProxy::addRow(const QVariant &values)
{
    REQUIRE_GRID(QVariant());
    QString err;
    const QVariant id = g->addRow(normalize(values).toMap(), &err);
    if (!err.isEmpty()) m_rt->reportError(QStringLiteral("%1.addRow: %2").arg(m_name, err));
    return id;
}
QVariant WidgetProxy::deleteSelected() { REQUIRE_GRID(0); return g->deleteRows(g->selectedRows()); }
bool WidgetProxy::undo()
{
    REQUIRE_W(false);
    if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w())) return sw->undo();
    REQUIRE_GRID(false);
    return g->undo();
}
bool WidgetProxy::redo()
{
    REQUIRE_W(false);
    if (SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w())) return sw->redo();
    REQUIRE_GRID(false);
    return g->redo();
}
bool WidgetProxy::find(const QVariant &text) { REQUIRE_GRID(false); return g->find(str(text)); }
QVariant WidgetProxy::replaceAll(const QVariant &text, const QVariant &with) { REQUIRE_GRID(0); return g->replaceAll(str(text), str(with)); }
bool WidgetProxy::exportTo(const QVariant &path)
{
    REQUIRE_GRID(false);
    QString err;
    if (g->exportTo(str(path), &err)) return true;
    m_rt->reportError(QStringLiteral("%1.exportTo: %2").arg(m_name, err));
    return false;
}

#define REQUIRE_SHEET(ret) REQUIRE_W(ret) SpreadsheetWidget *sw = qobject_cast<SpreadsheetWidget *>(w()); \
    if (!sw) { m_rt->reportError(QStringLiteral("%1 is not a Spreadsheet").arg(m_name)); return ret; }

static int sheetArg(SpreadsheetWidget *sw, const QVariant &sheet)
{
    QVariant v = normalize(sheet);
    if (!v.isValid() || v.isNull()) return sw->currentSheet();
    if (v.type() == QVariant::Double || v.type() == QVariant::Int || v.type() == QVariant::LongLong) {
        int i = v.toInt() - 1;   // Worksheets(1) is the first sheet, like Excel
        return i >= 0 && i < sw->sheetCount() ? i : -1;
    }
    bool ok = false;
    int n = v.toString().toInt(&ok);
    if (ok && sw->sheetIndex(v.toString()) < 0) return n - 1 >= 0 && n - 1 < sw->sheetCount() ? n - 1 : -1;
    return sw->sheetIndex(v.toString());
}

static int colArg(const QVariant &c)
{
    QVariant v = normalize(c);
    if (v.type() == QVariant::String) {
        bool ok = false;
        int n = v.toString().toInt(&ok);
        if (ok) return n - 1;
        int r = 0, col = -1;
        if (Xlsx::parseCellRef(v.toString().trimmed().toUpper() + QStringLiteral("1"), r, col)) return col;
        return -1;
    }
    return v.toInt() - 1;
}

// (row, col, ...) with 1-based numbers, or ("B3", ...): returns the remaining arguments in rest
static bool cellArgs(const QVariant &a, const QVariant &b, int &row, int &col, bool *usedB)
{
    QVariant va = normalize(a);
    if (va.type() == QVariant::String && Xlsx::parseCellRef(va.toString().trimmed().toUpper(), row, col)) { *usedB = false; return true; }
    row = va.toInt() - 1;
    col = colArg(b);
    *usedB = true;
    return row >= 0 && col >= 0;
}

bool WidgetProxy::load(const QVariant &paths, const QVariant &sheetsV)
{
    if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w())) return q->openPicture(WidgetFactory::resolvePath(str(paths)));
    REQUIRE_SHEET(false);
    QVariant p = normalize(paths);
    QString joined = p.type() == QVariant::List || p.type() == QVariant::StringList ? p.toStringList().join(QLatin1Char(';')) : p.toString();
    QVariant sv = normalize(sheetsV);
    QString sheetsJoined = sv.type() == QVariant::List || sv.type() == QVariant::StringList ? sv.toStringList().join(QLatin1Char(',')) : sv.toString();
    m_rt->setWidgetProperty(m_name, QStringLiteral("sheet"), sheetsJoined);
    m_rt->setWidgetProperty(m_name, QStringLiteral("filePath"), joined);
    if (!sw->toolTip().isEmpty() && sw->sheetCount() == 0) { m_rt->reportError(QStringLiteral("%1.load: %2").arg(m_name, sw->toolTip())); return false; }
    return sw->sheetCount() > 0;
}

QVariant WidgetProxy::sheets() { REQUIRE_SHEET(QVariant()); return sw->sheetNames(); }
QVariant WidgetProxy::files() { REQUIRE_SHEET(QVariant()); return sw->files(); }
QVariant WidgetProxy::currentSheet() { REQUIRE_SHEET(QVariant()); return sw->sheetNames().value(sw->currentSheet()); }

void WidgetProxy::selectSheet(const QVariant &sheet)
{
    REQUIRE_SHEET();
    int i = sheetArg(sw, sheet);
    if (i < 0) { m_rt->reportError(QStringLiteral("%1: no sheet %2").arg(m_name, str(sheet))); return; }
    sw->setCurrentSheet(i);
}

QVariant WidgetProxy::formula(const QVariant &a, const QVariant &b, const QVariant &sheet)
{
    REQUIRE_SHEET(QVariant());
    int r = 0, c = 0;
    bool usedB = false;
    if (!cellArgs(a, b, r, c, &usedB)) { m_rt->reportError(QStringLiteral("%1.formula: invalid cell").arg(m_name)); return QVariant(); }
    return sw->formula(sheetArg(sw, usedB ? sheet : b), r, c);
}

QVariant WidgetProxy::shiftFormula(const QVariant &formula, const QVariant &rows, const QVariant &columns)
{
    return FormulaEngine::shifted(str(formula), normalize(rows).toInt(), normalize(columns).toInt());
}

void WidgetProxy::setFormat(const QVariant &range, const QVariant &format, const QVariant &sheet)
{
    REQUIRE_SHEET();
    const QList<QRect> r = FormulaEngine::references(str(range).toUpper());
    const int s = sheetArg(sw, sheet);
    if (r.isEmpty() || s < 0) { m_rt->reportError(QStringLiteral("%1.setFormat: '%2' is no range such as B2:B9").arg(m_name, str(range))); return; }
    const QVariantMap look = normalize(format).toMap();
    // whole columns end where the data ends
    const QRect used = r.first() & QRect(0, 0, qMax(sw->columnCount(s), 1), qMax(sw->rowCount(s), 1));
    const QRect area = r.first().width() > 1000 || r.first().height() > 100000 ? used : r.first();
    for (int row = area.top(); row <= area.bottom(); ++row) for (int c = area.left(); c <= area.right(); ++c) {
        CellStyle st = sw->cellStyle(s, row, c);
        if (look.isEmpty()) st.format = NumberFormat::resolve(str(format));
        else for (QVariantMap::const_iterator it = look.constBegin(); it != look.constEnd(); ++it) {
            const QString k = it.key().toLower();
            if (k == QLatin1String("format")) st.format = NumberFormat::resolve(it.value().toString());
            else if (k == QLatin1String("bold")) st.bold = it.value().toBool();
            else if (k == QLatin1String("italic")) st.italic = it.value().toBool();
            else if (k == QLatin1String("underline")) st.underline = it.value().toBool();
            else if (k == QLatin1String("color")) st.color = QColor(it.value().toString()).name();
            else if (k == QLatin1String("background")) st.background = QColor(it.value().toString()).name();
            else if (k == QLatin1String("align")) st.align = it.value().toString().toLower();
            else { m_rt->reportError(QStringLiteral("%1.setFormat: unknown setting '%2' (format, bold, italic, underline, color, background, align)").arg(m_name, it.key())); return; }
        }
        sw->setCellStyle(s, QRect(c, row, 1, 1), st);
    }
}

QVariant WidgetProxy::cell(const QVariant &a, const QVariant &b, const QVariant &sheet)
{
    if (DataGridView *g = gridOf(w())) {
        const int row = normalize(a).toInt() - 1;
        REQUIRE_COLUMN(b, QVariant());
        return g->model() && row >= 0 && row < g->model()->rowCount() ? g->cellValue(row, col) : QVariant();
    }
    REQUIRE_SHEET(QVariant());
    int r = 0, c = 0;
    bool usedB = false;
    if (!cellArgs(a, b, r, c, &usedB)) { m_rt->reportError(QStringLiteral("%1.cell: invalid cell").arg(m_name)); return QVariant(); }
    int s = sheetArg(sw, usedB ? sheet : b);
    return cellForScript(sw->cell(s, r, c));
}

void WidgetProxy::setCell(const QVariant &a, const QVariant &b, const QVariant &c3, const QVariant &sheet)
{
    if (DataGridView *g = gridOf(w())) {
        const int row = normalize(a).toInt() - 1;
        REQUIRE_COLUMN(b, );
        QString err;
        if (!g->model() || row < 0 || row >= g->model()->rowCount()) err = QStringLiteral("no row %1").arg(row + 1);
        else g->setCells(QList<DataGridView::Edit>() << DataGridView::Edit{ row, col, normalize(c3) }, QStringLiteral("change"), normalize(c3).type() == QVariant::String, &err);
        if (!err.isEmpty()) m_rt->reportError(QStringLiteral("%1.setCell: %2").arg(m_name, err));
        return;
    }
    REQUIRE_SHEET();
    int r = 0, c = 0;
    bool usedB = false;
    if (!cellArgs(a, b, r, c, &usedB)) { m_rt->reportError(QStringLiteral("%1.setCell: invalid cell").arg(m_name)); return; }
    QVariant value = normalize(usedB ? c3 : b);
    int s = sheetArg(sw, usedB ? sheet : c3);
    if (s < 0) { if (sw->sheetCount() == 0) { sw->addSheet(QStringLiteral("Sheet1")); s = 0; } else return; }
    if (value.type() == QVariant::Int || value.type() == QVariant::LongLong) value = value.toDouble();
    sw->setCell(s, r, c, value);
}

QVariant WidgetProxy::rowCount(const QVariant &sheet)
{
    if (DataGridView *g = gridOf(w())) return g->model() ? g->model()->rowCount() : 0;
    REQUIRE_SHEET(0); 
    return sw->rowCount(sheetArg(sw, sheet));
}
QVariant WidgetProxy::columnCount(const QVariant &sheet)
{
    if (DataGridView *g = gridOf(w())) return g->columnNames().size();
    REQUIRE_SHEET(0); 
    return sw->columnCount(sheetArg(sw, sheet));
}

QVariant WidgetProxy::sheetRows(const QVariant &sheet)
{
    REQUIRE_SHEET(QVariantList());
    SheetData d = sw->sheetData(sheetArg(sw, sheet));
    QVariantList out;
    foreach (const QVariantList &row, d.rows) {
        QVariantList r;
        foreach (const QVariant &v, row) r << cellForScript(v);
        out << QVariant(r);
    }
    return out;
}

void WidgetProxy::addSheet(const QVariant &name, const QVariant &rowsV)
{
    REQUIRE_SHEET();
    QVector<QVariantList> rows;
    foreach (const QVariantList &r, rowsToSheet(rowsV, QString()).rows) rows << r;
    sw->addSheet(str(name).isEmpty() ? QStringLiteral("Sheet%1").arg(sw->sheetCount() + 1) : str(name), rows);
}

bool WidgetProxy::save(const QVariant &path)
{
    if (QrCodeWidget *q = qobject_cast<QrCodeWidget *>(w())) {
        QString why;
        if (q->save(str(path), &why)) return true;
        m_rt->reportError(QStringLiteral("%1.save: %2").arg(m_name, why));
        return false;
    }
    REQUIRE_SHEET(false);
    QString err;
    QString p = str(path);
    if (p.isEmpty() && sw->files().size() == 1 && sw->files().first().endsWith(QLatin1String(".xlsx"), Qt::CaseInsensitive)) p = sw->files().first();
    if (p.isEmpty()) { m_rt->reportError(QStringLiteral("%1.save: no file name").arg(m_name)); return false; }
    if (!sw->save(p, &err)) { m_rt->reportError(QStringLiteral("%1.save: %2").arg(m_name, err)); return false; }
    return true;
}

QVariant WidgetProxy::toTable(const QVariant &table, const QVariant &sheet, const QVariant &headerRow)
{
    REQUIRE_SHEET(QVariant());
    int s = sheetArg(sw, sheet);
    if (s < 0) { m_rt->reportError(QStringLiteral("%1.toTable: no such sheet").arg(m_name)); return QVariant(); }
    ImportOptions opts;
    opts.tableName = str(table);
    QVariant hr = normalize(headerRow);
    if (hr.isValid() && !hr.isNull()) opts.headerRow = hr.toInt() - 1;
    ImportResult r = Importer::importSheet(*m_rt->database(), sw->sheetData(s), opts, sw->sheetFile(s));
    if (!r.ok()) { m_rt->reportError(QStringLiteral("%1.toTable: %2").arg(m_name, r.error)); return QVariant(); }
    if (m_rt->binder()) m_rt->binder()->refreshAll();
    return r.rows;
}
QVariant WidgetProxy::current()
{
    REQUIRE_W(QVariantMap());
    DataBinder *b = m_rt->binder();
    if (!b) return QVariantMap();
    QString table = b->gridTable(w());
    if (table.isEmpty()) table = w()->property("sgabBindTable").toString();
    if (table.isEmpty()) return selectedRow();
    return b->currentRecord(table);
}
void WidgetProxy::setQuery(const QVariant &sql) { REQUIRE_W(); if (m_rt->binder()) m_rt->binder()->setGridQuery(w(), str(sql)); }
void WidgetProxy::setTable(const QVariant &table) { REQUIRE_W(); if (TableManagerWidget *t = qobject_cast<TableManagerWidget *>(w())) { t->refresh(); t->setCurrentTable(str(table)); return; } if (m_rt->binder()) m_rt->binder()->setGridTable(w(), str(table)); }
void WidgetProxy::setFilter(const QVariant &where) { REQUIRE_W(); if (m_rt->binder()) m_rt->binder()->setGridFilter(w(), str(where)); }
void WidgetProxy::refresh() { REQUIRE_W(); if (m_rt->binder()) m_rt->binder()->refreshWidget(w()); }
void WidgetProxy::next()
{
    REQUIRE_W();
    DataBinder *b = m_rt->binder();
    QString t = b ? (b->gridTable(w()).isEmpty() ? w()->property("sgabBindTable").toString() : b->gridTable(w())) : QString();
    if (!t.isEmpty()) b->setCurrentRow(t, b->currentRow(t) + 1);
}
void WidgetProxy::previous()
{
    REQUIRE_W();
    DataBinder *b = m_rt->binder();
    QString t = b ? (b->gridTable(w()).isEmpty() ? w()->property("sgabBindTable").toString() : b->gridTable(w())) : QString();
    if (!t.isEmpty()) b->setCurrentRow(t, qMax(0, b->currentRow(t) - 1));
}
void WidgetProxy::setData(const QVariant &rowsV, const QVariant &seriesNames)
{
    REQUIRE_W();
    ChartWidget *c = qobject_cast<ChartWidget *>(w());
    if (!c) { m_rt->reportError(QStringLiteral("%1.setData: not a chart").arg(m_name)); return; }
    QStringList series;
    const QVariantList rows = ScriptApi::chartRows(rowsV, &series);
    QStringList names;
    foreach (const QVariant &n, toList(seriesNames)) names << n.toString();
    c->setRows(rows, names.isEmpty() ? series : names);
}
void WidgetProxy::setChartType(const QVariant &type) { REQUIRE_W(); if (ChartWidget *c = qobject_cast<ChartWidget *>(w())) c->setChartType(str(type)); }
void WidgetProxy::start(const QVariant &intervalMs)
{
    REQUIRE_W();
    if (TimerWidget *t = qobject_cast<TimerWidget *>(w())) {
        if (normalize(intervalMs).isValid()) t->timer()->setInterval(qMax(10, normalize(intervalMs).toInt()));
        t->timer()->start();
    } else if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w())) q->start();
}
void WidgetProxy::stop()
{
    REQUIRE_W();
    if (TimerWidget *t = qobject_cast<TimerWidget *>(w())) t->timer()->stop();
    else if (QrScannerWidget *q = qobject_cast<QrScannerWidget *>(w())) q->stop();
}
void WidgetProxy::setStyle(const QVariant &css) { set(QStringLiteral("styleSheet"), css); }
void WidgetProxy::setColor(const QVariant &color) { set(QStringLiteral("textColor"), color); }
void WidgetProxy::setBackground(const QVariant &color) { set(QStringLiteral("background"), color); }
void WidgetProxy::move(const QVariant &x, const QVariant &y) { set(QStringLiteral("x"), x); set(QStringLiteral("y"), y); }
void WidgetProxy::resize(const QVariant &wd, const QVariant &h) { set(QStringLiteral("width"), wd); set(QStringLiteral("height"), h); }
void WidgetProxy::remove() { m_rt->removeWidget(m_name); }
QVariant WidgetProxy::properties()
{
    QVariantMap m;
    const WidgetType *t = WidgetRegistry::instance().type(m_type);
    if (t) foreach (const PropDef &p, t->props) m.insert(p.name, m_rt->widgetProperty(m_name, p.name));
    foreach (const QString &k, QStringList() << "x" << "y" << "width" << "height") m.insert(k, m_rt->widgetProperty(m_name, k));
    return m;
}
void WidgetProxy::focus() { REQUIRE_W(); w()->setFocus(); }
void WidgetProxy::click() { REQUIRE_W(); if (QAbstractButton *b = qobject_cast<QAbstractButton *>(w())) b->click(); }

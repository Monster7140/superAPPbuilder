#include "project.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

QVariant WidgetItem::prop(const QString &key, const QVariant &def) const
{
    return props.contains(key) ? props.value(key) : def;
}

QJsonObject WidgetItem::toJson() const
{
    QJsonObject o;
    o["id"] = id;
    o["type"] = type;
    o["name"] = name;
    o["x"] = geometry.x();
    o["y"] = geometry.y();
    o["w"] = geometry.width();
    o["h"] = geometry.height();
    o["props"] = QJsonObject::fromVariantMap(props);
    return o;
}

WidgetItem WidgetItem::fromJson(const QJsonObject &o)
{
    WidgetItem w;
    w.id = o.value("id").toString();
    if (w.id.isEmpty()) w.id = Project::newId();
    w.type = o.value("type").toString();
    w.name = o.value("name").toString();
    w.geometry = QRect(o.value("x").toInt(), o.value("y").toInt(), o.value("w").toInt(100), o.value("h").toInt(30));
    w.props = o.value("props").toObject().toVariantMap();
    return w;
}

int FormModel::indexOf(const QString &id) const
{
    for (int i = 0; i < widgets.size(); ++i) if (widgets.at(i).id == id) return i;
    return -1;
}

WidgetItem *FormModel::find(const QString &id)
{
    int i = indexOf(id);
    return i < 0 ? 0 : &widgets[i];
}

static QJsonArray intsToJson(const QList<int> &l)
{
    QJsonArray a;
    foreach (int v, l) a << v;
    return a;
}

static QList<int> intsFromJson(const QJsonValue &v)
{
    QList<int> l;
    foreach (const QJsonValue &i, v.toArray()) if (i.isDouble()) l << i.toInt();
    return l;
}

QJsonObject FormModel::toJson() const
{
    QJsonObject o;
    o["name"] = name;
    o["title"] = title;
    o["width"] = width;
    o["height"] = height;
    o["background"] = background;
    if (!roles.trimmed().isEmpty()) o["roles"] = roles.trimmed();
    if (!guidesX.isEmpty() || !guidesY.isEmpty()) {
        QJsonObject g;
        g["x"] = intsToJson(guidesX);
        g["y"] = intsToJson(guidesY);
        o["guides"] = g;
    }
    QJsonArray arr;
    foreach (const WidgetItem &w, widgets) arr << w.toJson();
    o["widgets"] = arr;
    return o;
}

FormModel FormModel::fromJson(const QJsonObject &o)
{
    FormModel f;
    f.name = o.value("name").toString(QStringLiteral("MainForm"));
    f.title = o.value("title").toString(f.name);
    f.width = o.value("width").toInt(900);
    f.height = o.value("height").toInt(600);
    f.background = o.value("background").toString();
    f.roles = o.value("roles").toString();
    f.guidesX = intsFromJson(o.value("guides").toObject().value("x"));
    f.guidesY = intsFromJson(o.value("guides").toObject().value("y"));
    foreach (const QJsonValue &v, o.value("widgets").toArray()) f.widgets << WidgetItem::fromJson(v.toObject());
    return f;
}

QJsonObject ScriptModule::toJson() const
{
    QJsonObject o;
    o["name"] = name;
    o["language"] = language;
    o["code"] = code;
    return o;
}

ScriptModule ScriptModule::fromJson(const QJsonObject &o)
{
    ScriptModule s;
    s.name = o.value("name").toString(QStringLiteral("Main"));
    s.language = o.value("language").toString(QStringLiteral("javascript"));
    s.code = o.value("code").toString();
    return s;
}

Project::Project() {}

Project Project::createDefault()
{
    Project p;
    FormModel f;
    p.forms << f;
    p.startForm = f.name;
    ScriptModule s;
    s.code = QStringLiteral(
        "// JavaScript module. Widgets are available by name, plus: app, db, excel, analysis, report.\n"
        "// Event handlers are named <widgetName>_<event>, e.g. function btnLoad_clicked() { ... }\n"
        "\n"
        "function MainForm_load() {\n"
        "    print(\"App started. Tables: \" + db.tables().join(\", \"));\n"
        "}\n");
    p.scripts << s;
    return p;
}

QJsonObject Project::toJson() const
{
    QJsonObject o;
    o["format"] = QStringLiteral("sgab-project");
    o["formatVersion"] = 1;
    o["name"] = name;
    o["version"] = version;
    o["author"] = author;
    o["database"] = database;
    o["startForm"] = startForm;
    o["showFormTabs"] = showFormTabs;
    if (!stretchForms) o["stretchForms"] = false;
    o["showConsole"] = showConsole;
    o["aiAssistant"] = aiAssistant;
    if (loginRequired || !loginForm.isEmpty()) {
        QJsonObject l;
        l["required"] = loginRequired;
        l["form"] = loginForm;
        l["minPasswordLength"] = minPasswordLength;
        l["allowSignUp"] = allowSignUp;
        l["signUpRole"] = signUpRole;
        l["autoSignOutMinutes"] = autoSignOutMinutes;
        o["login"] = l;
    }
    QJsonArray fa, sa;
    foreach (const FormModel &f, forms) fa << f.toJson();
    foreach (const ScriptModule &s, scripts) sa << s.toJson();
    o["forms"] = fa;
    o["scripts"] = sa;
    return o;
}

QByteArray Project::toBytes() const
{
    return QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
}

Project Project::fromJson(const QJsonObject &o)
{
    Project p;
    p.name = o.value("name").toString(QStringLiteral("My App"));
    p.version = o.value("version").toString(QStringLiteral("1.0"));
    p.author = o.value("author").toString();
    p.database = o.value("database").toString();
    p.startForm = o.value("startForm").toString();
    p.showFormTabs = o.value("showFormTabs").toBool(true);
    p.stretchForms = o.value("stretchForms").toBool(true);
    p.showConsole = o.value("showConsole").toBool(false);
    p.aiAssistant = o.value("aiAssistant").toBool(true);
    const QJsonObject l = o.value("login").toObject();
    p.loginRequired = l.value("required").toBool(false);
    p.loginForm = l.value("form").toString();
    p.minPasswordLength = qBound(4, l.value("minPasswordLength").toInt(8), 64);
    p.allowSignUp = l.value("allowSignUp").toBool(false);
    p.signUpRole = l.value("signUpRole").toString(QStringLiteral("user"));
    p.autoSignOutMinutes = qBound(0, l.value("autoSignOutMinutes").toInt(0), 1440);
    foreach (const QJsonValue &v, o.value("forms").toArray()) p.forms << FormModel::fromJson(v.toObject());
    foreach (const QJsonValue &v, o.value("scripts").toArray()) p.scripts << ScriptModule::fromJson(v.toObject());
    if (p.forms.isEmpty()) p.forms << FormModel();
    if (p.startForm.isEmpty()) p.startForm = p.forms.first().name;
    return p;
}

bool Project::fromBytes(const QByteArray &bytes, Project &out, QString *error)
{
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (doc.isNull() || !doc.isObject()) {
        if (error) *error = QStringLiteral("Invalid project file: %1").arg(err.errorString());
        return false;
    }
    out = fromJson(doc.object());
    return true;
}

bool Project::save(const QString &path, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QString absDb = databasePath();
    filePath = QFileInfo(path).absoluteFilePath();
    if (!absDb.isEmpty()) setDatabasePath(absDb);
    f.write(toBytes());
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

bool Project::load(const QString &path, Project &out, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    if (!fromBytes(f.readAll(), out, error)) return false;
    out.filePath = QFileInfo(path).absoluteFilePath();
    return true;
}

QString Project::databasePath() const
{
    if (database.isEmpty() || database == QLatin1String(":memory:")) return database;
    if (QFileInfo(database).isAbsolute() || filePath.isEmpty()) return database;
    return QFileInfo(QFileInfo(filePath).absoluteDir(), database).absoluteFilePath();
}

void Project::setDatabasePath(const QString &abs)
{
    if (filePath.isEmpty() || abs.isEmpty() || abs == QLatin1String(":memory:")) { database = abs; return; }
    QDir dir = QFileInfo(filePath).absoluteDir();
    QString rel = dir.relativeFilePath(abs);
    database = rel.startsWith(QLatin1String("..")) ? abs : rel;
}

FormModel *Project::form(const QString &name)
{
    for (int i = 0; i < forms.size(); ++i) if (forms[i].name == name) return &forms[i];
    return 0;
}

const WidgetItem *Project::findWidgetByName(const QString &name, QString *formName) const
{
    foreach (const FormModel &f, forms)
        for (int i = 0; i < f.widgets.size(); ++i)
            if (f.widgets.at(i).name.compare(name, Qt::CaseInsensitive) == 0) {
                if (formName) *formName = f.name;
                return &f.widgets.at(i);
            }
    return 0;
}

QStringList Project::widgetNames() const
{
    QStringList n;
    foreach (const FormModel &f, forms) foreach (const WidgetItem &w, f.widgets) n << w.name;
    return n;
}

QString Project::uniqueWidgetName(const QString &type) const
{
    static const char *prefixes[][2] = {
        {"Label", "lbl"}, {"Button", "btn"}, {"LineEdit", "txt"}, {"TextEdit", "memo"}, {"SpinBox", "spn"},
        {"DoubleSpinBox", "num"}, {"CheckBox", "chk"}, {"RadioButton", "opt"}, {"ComboBox", "cbo"}, {"ListBox", "lst"},
        {"DateEdit", "dte"}, {"Calendar", "cal"}, {"Slider", "sld"}, {"ProgressBar", "prg"}, {"GroupBox", "grp"},
        {"Panel", "pnl"}, {"Line", "line"}, {"Image", "img"}, {"DataGrid", "grid"}, {"TableManager", "tables"}, {"RecordNavigator", "nav"},
        {"Chart", "chart"}, {"KpiCard", "kpi"}, {"SearchBox", "search"}, {"ExcelImport", "btnImport"},
        {"ExcelExport", "btnExport"}, {"ReportButton", "btnReport"}, {"ReportView", "report"}, {"Console", "console"},
        {"Timer", "timer"}, {"AiAssistant", "aiAssistant"}, {"Spreadsheet", "sheet"}, {"PivotTable", "pivot"},
        {"TreeView", "tree"}, {"Gauge", "gauge"}, {"LcdNumber", "lcd"}, {"Dial", "dial"}, {"TimeEdit", "tme"},
        {"DateTimeEdit", "dtm"}, {"ToggleSwitch", "tgl"}, {"FilePicker", "file"}, {"Hyperlink", "link"},
        {"Tags", "tags"}, {"Badge", "badge"}, {"Avatar", "av"}, {"Icon", "ico"}, {"Alert", "alert"}, {"ProgressRing", "ring"},
        {"Spinner", "busy"}, {"Timeline", "tl"}, {"Card", "card"}, {"AppBar", "bar"}, {"TabBar", "tab"}, {"Steps", "steps"},
        {"Breadcrumb", "crumb"}, {"Accordion", "acc"}, {"Rating", "rate"}, {"ColorPicker", "clr"}, {"CardList", "list"}, {"QrCode", "qrc"}, {"QrScanner", "scan"},
        {"LoginPanel", "loginPanel"}, {"UserManager", "userManager"}, {"UserMenu", "userMenu"}, {0, 0}};
    QString prefix = QStringLiteral("w");
    for (int i = 0; prefixes[i][0]; ++i)
        if (type == QLatin1String(prefixes[i][0])) { prefix = QLatin1String(prefixes[i][1]); break; }
    QSet<QString> used;
    foreach (const QString &n, widgetNames()) used.insert(n.toLower());
    foreach (const FormModel &f, forms) used.insert(f.name.toLower());
    for (int i = 1;; ++i) {
        QString c = prefix + QString::number(i);
        if (!used.contains(c.toLower())) return c;
    }
}

QString Project::uniqueFormName(const QString &base) const
{
    QSet<QString> used;
    foreach (const FormModel &f, forms) used.insert(f.name.toLower());
    foreach (const QString &n, widgetNames()) used.insert(n.toLower());
    for (int i = 1;; ++i) {
        QString c = base + QString::number(i);
        if (!used.contains(c.toLower())) return c;
    }
}

QString Project::newId()
{
    return QUuid::createUuid().toString().mid(1, 8);
}

QStringList Project::languages()
{
    return QStringList() << "javascript" << "python" << "vba" << "csharp" << "java" << "cpp" << "r";
}

QString Project::languageLabel(const QString &id)
{
    if (id == QLatin1String("javascript")) return QStringLiteral("JavaScript");
    if (id == QLatin1String("python")) return QStringLiteral("Python");
    if (id == QLatin1String("vba")) return QStringLiteral("VBA");
    if (id == QLatin1String("csharp")) return QStringLiteral("C#");
    if (id == QLatin1String("java")) return QStringLiteral("Java");
    if (id == QLatin1String("cpp")) return QStringLiteral("C++");
    if (id == QLatin1String("r")) return QStringLiteral("R");
    return id;
}

WidgetItem *FormModel::findByName(const QString &name)
{
    for (int i = 0; i < widgets.size(); ++i)
        if (widgets.at(i).name.compare(name, Qt::CaseInsensitive) == 0) return &widgets[i];
    return 0;
}

QStringList Project::roles() const
{
    QStringList r = QStringList() << QStringLiteral("admin") << QStringLiteral("user");
    if (!signUpRole.trimmed().isEmpty() && !r.contains(signUpRole.trimmed().toLower())) r << signUpRole.trimmed().toLower();
    foreach (const FormModel &f, forms)
        foreach (const QString &x, f.roles.split(QLatin1Char(',')))
            if (!x.trimmed().isEmpty() && !r.contains(x.trimmed().toLower())) r << x.trimmed().toLower();
    return r;
}

bool Project::hasWidget(const QString &type) const
{
    foreach (const FormModel &f, forms)
        foreach (const WidgetItem &w, f.widgets)
            if (w.type == type) return true;
    return false;
}

QStringList Project::dataTables(const QStringList &all) const
{
    QStringList texts;
    foreach (const FormModel &f, forms)
        foreach (const WidgetItem &w, f.widgets) {
            if (w.type == QLatin1String("AiAssistant")) continue;
            for (QVariantMap::const_iterator it = w.props.constBegin(); it != w.props.constEnd(); ++it)
                if (it.value().type() == QVariant::String) texts << it.value().toString();
        }
    foreach (const ScriptModule &m, scripts) texts << m.code;
    const QString text = texts.join(QLatin1Char('\n'));
    QStringList used;
    foreach (const QString &t, all) {
        QRegularExpression re(QStringLiteral("(^|[^\\w])%1($|[^\\w])").arg(QRegularExpression::escape(t)), QRegularExpression::CaseInsensitiveOption);
        if (re.match(text).hasMatch()) used << t;
    }
    return used.isEmpty() ? all : used;
}

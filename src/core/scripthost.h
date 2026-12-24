#pragma once
#include "project.h"
#include <QHash>
#include <QJSEngine>
#include <QObject>
#include <QPointer>

class AppRuntime;
class AppApi;
class DbApi;
class ExcelApi;
class AnalysisApi;
class ReportApi;
class AuthApi;
class QrApi;
class WidgetProxy;
class FormProxy;
class PythonBridge;

// Hosts all script modules of a project:
//  * JavaScript runs natively in QJSEngine;
//  * VBA, C#, Java and C++ are translated to JavaScript (Transpiler) and run in the same engine,
//    so modules in different languages share globals and can call each other;
//  * Python runs in a local Python 3 process through PythonBridge.
// Events are dispatched to handlers named <widget>_<event> (case-insensitive, VB/.NET style
// aliases such as btnSave_Click are accepted).
class ScriptHost : public QObject {
    Q_OBJECT
public:
    explicit ScriptHost(AppRuntime *runtime, QObject *parent = 0);
    ~ScriptHost();

    bool load(const QList<ScriptModule> &modules, QStringList *errors = 0);
    bool hasHandler(const QString &widget, const QString &event) const;
    bool dispatch(const QString &widget, const QString &event, const QVariantList &args = QVariantList());
    bool callFunction(const QString &name, const QVariantList &args = QVariantList());
    bool hasFunction(const QString &name) const;
    // Parameterless Subs/functions of the modules (macros), as "Module: Name" pairs
    static QList<QPair<QString, QString> > macros(const QList<ScriptModule> &modules);

    // Evaluates code in the running engine (immediate window / tests). Returns the result as text.
    QString evaluate(const QString &code, const QString &language = QStringLiteral("javascript"), bool *ok = 0);
    QJSEngine *engine() { return m_engine; }
    PythonBridge *python() { return m_python; }
    WidgetProxy *proxy(const QString &name);
    void registerWidget(const QString &name);     // a widget created by code becomes a global
    void unregisterWidget(const QString &name);
    QObject *apiObject(const QString &target);
    FormProxy *formProxy(const QString &name);
    // While a handler written in Python waits for a dialog, Python may run other handlers.
    // suspendPython() is true when it did something; then call resumePython() afterwards.
    bool suspendPython();
    void resumePython();
    bool isPythonCalling() const;                  // Python code waits for an answer of the app right now
    QStringList handlerNames() const;
    QString translatedSource(const QString &moduleName) const { return m_translated.value(moduleName); }
    bool waitForPython(int timeoutMs = 30000);

    static QString formatJsError(const QJSValue &error);

signals:
    void output(const QString &text, bool isError);

private:
    void collectJsHandlers(const QSet<QString> &before);
    QJSValue invoke(QJSValue fn, const QJSValueList &args);

    AppRuntime *m_rt;
    QJSEngine *m_engine;
    AppApi *m_app;
    DbApi *m_db;
    ExcelApi *m_excel;
    AnalysisApi *m_analysis;
    ReportApi *m_report;
    AuthApi *m_auth;
    QrApi *m_qr;
    PythonBridge *m_python = 0;
    QHash<QString, WidgetProxy *> m_proxies;      // lower-case name
    QHash<QString, FormProxy *> m_formProxies;    // lower-case name
    QHash<QString, QString> m_jsHandlers;         // handler key -> function name
    QHash<QString, QString> m_pyHandlers;         // handler key -> function name
    QHash<QString, QString> m_translated;         // module -> JS
};

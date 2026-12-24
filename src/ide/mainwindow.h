#pragma once
#include "project.h"
#include "appspec.h"
#include <functional>
#include <QMainWindow>
class QActionGroup;
#include <QPointer>
#include "runtime.h"
#include "theme.h"

class CodePanel;
class LayoutCodePanel;
class DataPanel;
class AiPanel;
class AiDesignerDialog;
class Database;
class DesignerCanvas;
class PropertyEditor;
class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
class QMenu;
class QPlainTextEdit;
class QSplitter;
class QTabWidget;
class QTreeWidget;
class WidgetPalette;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

    bool openProject(const QString &path);
    Project &project() { return m_project; }
    Database *database() const { return m_db; }
    DesignerCanvas *currentCanvas() const;
    DesignerCanvas *canvas(const QString &formName) const;
    CodePanel *codePanel() const { return m_code; }
    void discardChanges() { m_dirty = false; }   // e.g. after documentation screenshots
    LayoutCodePanel *layoutCodePanel() const { return m_layout; }
    QTabWidget *codeTabs() const { return m_codeTabs; }
    DataPanel *dataPanel() const { return m_data; }
    QTabWidget *mainTabs() const { return m_mainTabs; }
    AiPanel *aiPanel() const { return m_ai; }
    RuntimeWindow *runningApp() const { return m_running.data(); }
    void showFormTab(const QString &formName);
    void setDesignSplit(int designer, int code);
    void resetLayout();                    // docks back to their default sizes
    void setThemeMode(Theme::Mode m);      // applies and remembers light / dark / Windows

    // AI app designer: adds (or replaces) a form and its code module; undoable as one step.
    bool applyAiDesign(const AppSpec::Compiled &design, const QString &language, const QString &replacingForm, QString *error = 0);
    bool undoAiDesign();
    bool canUndoAiDesign() const { return !m_aiUndo.isEmpty(); }
    AiDesignerDialog *aiDesigner();                 // created on first use

    // Sign-in: adds a "Login" form with a Login Panel and turns "Require sign-in" on. With
    // adminUser set (tests, screenshots) the first administrator is created without a dialog.
    QString addLoginScreen(bool askForAdmin = true, const QString &adminUser = QString(), const QString &adminPassword = QString());

public slots:
    void newProject();
    void openProjectDialog();
    bool saveProject();
    bool saveProjectAs();
    void importExcel();
    RuntimeWindow *runApp();
    bool checkScripts();
    void exportExe();
    void undo();
    void redo();
    void addForm() { addFormOfKind(QStringLiteral("page")); }
    void addDialogForm() { addFormOfKind(QStringLiteral("dialog")); }
    void addWindowForm() { addFormOfKind(QStringLiteral("window")); }
    void removeForm();
    void projectSettings();
    void manageUsers();
    void addLoginScreenAction() { addLoginScreen(true); }
    void editHandler(const QString &widget, const QString &event);
    bool applyLayoutCode();
    void showMacros();
    void showAiDesigner();                       // for the current form when it was made by the AI, else a new form
    QDialog *buildMacrosDialog();          // the Macros window (not shown)
    void showMacroCode(const QString &module, const QString &name);
    bool runMacro(const QString &name);          // designer <- layout code
    void refreshLayoutCode(bool force = false);  // designer -> layout code

protected:
    void closeEvent(QCloseEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private slots:
    void onCanvasChanged();
    void onSelectionChanged();
    void onWidgetPropertyChanged(const QString &key, const QVariant &value);
    void onFormPropertyChanged(const QString &key, const QVariant &value);
    void onObjectTreeSelection();
    void onDataChanged();
    void appendOutput(const QString &text, bool isError);
    void runImmediate();
    void updateActions();
    void showQuickStart();
    void showReference();
    void about();

private:
    void createActions();
    void addFormOfKind(const QString &opensAs);     // page, dialog, window: preselected in the "Add form" window
    void updateDocksForPage();
    void createDocks();
    void loadIntoUi();
    void rebuildFormTabs();
    void updateObjectTree();
    void updateCompletions();
    void openDatabase(const QString &path);
    void resetUndo();
    void pushUndo();
    QByteArray snapshot() const;
    void restore(const QByteArray &state);
    void setDirty(bool d);
    bool maybeSave();
    void addRecent(const QString &path);
    void updateRecentMenu();
    void renameInCode(const QString &oldName, const QString &newName);
    void stopScratch();
    QString newTempDatabase();

    Project m_project;
    Database *m_db;
    QString m_tempDb;
    bool m_dirty = false;
    bool m_restoring = false;

    QTabWidget *m_mainTabs;
    QSplitter *m_designSplit;
    QTabWidget *m_formTabs;
    CodePanel *m_code;
    QTabWidget *m_codeTabs;
    LayoutCodePanel *m_layout;
    bool m_layoutApplying = false;
    bool applyPendingLayout();
    DataPanel *m_data;
    AiPanel *m_ai;
    WidgetPalette *m_palette;
    QTreeWidget *m_objects;
    PropertyEditor *m_props;
    QPlainTextEdit *m_output;
    QLineEdit *m_immediate;
    QComboBox *m_immLang;
    QLabel *m_statusDb;
    QLabel *m_projectChip = 0;
    QActionGroup *m_navGroup = 0;
    QMenu *m_recentMenu;

    QList<QByteArray> m_aiUndo;                  // whole projects (forms + scripts) before each applied AI design
    AiDesignerDialog *m_aiDesigner = 0;
    QList<QByteArray> m_undo;
    int m_undoIndex = -1;

    QPointer<RuntimeWindow> m_running;
    AppRuntime *m_scratch = 0;

    QAction *m_actUndo, *m_actRedo, *m_actCut, *m_actCopy, *m_actPaste, *m_actDuplicate, *m_actDelete;
    QAction *m_actGrid;
    QAction *m_actRulers = 0, *m_actSnapGuides = 0, *m_actMeasure = 0;
    QActionGroup *m_rulerUnits = 0;
    void applyRulerSettings(DesignerCanvas *c);
    void eachCanvas(const std::function<void(DesignerCanvas *)> &f);
    QAction *m_actTheme;
    QActionGroup *m_themeActions;
    void updateThemeAction();
    void refreshThemeIcons();
    QList<QAction *> m_selectionActions;
};

#include "mainwindow.h"
#include "codeeditor.h"
#include "codepanel.h"
#include "formcode.h"
#include "sheetbuilder.h"
#include "layoutcodepanel.h"
#include "database.h"
#include "datapanel.h"
#include "aipanel.h"
#include "aidesignerdialog.h"
#include "codeconverter.h"
#include "designercanvas.h"
#include "exportexedialog.h"
#include "importdialog.h"
#include "propertyeditor.h"
#include "pythonbridge.h"
#include "runtime.h"
#include "scripthost.h"
#include "transpiler.h"
#include "widgetfactory.h"
#include "widgetpalette.h"
#include "widgetregistry.h"
#include "auth.h"
#include "loginwidgets.h"
#include <QGroupBox>
#include <QSpinBox>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QTime>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidget>
#include <QScopedPointer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegExp>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QActionGroup>

#include "icons.h"
#include "theme.h"

#ifndef SGAB_VERSION
#define SGAB_VERSION "1.0.0"
#endif

// Tool bar and menu icons follow the theme: each action remembers its icon name.
static QAction *iconed(QAction *a, const char *name)
{
    a->setProperty("sgabIcon", QString::fromLatin1(name));
    a->setIcon(Icons::get(QString::fromLatin1(name)));
    return a;
}

// A dock's content inside a rounded card, under a modern title bar (icon, title, optional count).
static QWidget *dockCard(QDockWidget *dock, QWidget *content, const char *icon, const QString &title)
{
    QWidget *bar = new QWidget(dock);
    bar->setObjectName(QStringLiteral("dockTitle"));
    QHBoxLayout *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(10, 8, 6, 6);
    bl->setSpacing(7);
    QLabel *ic = new QLabel(bar);
    ic->setObjectName(QStringLiteral("dockTitleIcon"));
    ic->setProperty("sgabIcon", QString::fromLatin1(icon));
    ic->setPixmap(Icons::get(QString::fromLatin1(icon)).pixmap(16, 16));
    QLabel *tl = new QLabel(title, bar);
    tl->setObjectName(QStringLiteral("dockTitleText"));
    bl->addWidget(ic);
    bl->addWidget(tl);
    bl->addStretch(1);
    dock->setTitleBarWidget(bar);
    QFrame *card = new QFrame(dock);
    card->setObjectName(QStringLiteral("card"));
    QVBoxLayout *cl = new QVBoxLayout(card);
    cl->setContentsMargins(1, 6, 1, 6);
    cl->setSpacing(0);
    content->setParent(card);
    cl->addWidget(content);
    return card;
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowIcon(Icons::logo());
    m_db = new Database(this);

    m_mainTabs = new QTabWidget(this);
    m_mainTabs->setObjectName(QStringLiteral("mainTabs"));
    m_mainTabs->setDocumentMode(true);
    m_mainTabs->tabBar()->hide();   // pages are switched from the navigation rail
    m_designSplit = new QSplitter(Qt::Vertical, m_mainTabs);
    m_formTabs = new QTabWidget(m_designSplit);
    m_formTabs->setObjectName(QStringLiteral("formTabs"));
    m_formTabs->setTabPosition(QTabWidget::North);
    m_formTabs->setMovable(false);
    m_codeTabs = new QTabWidget(m_designSplit);
    m_codeTabs->setTabPosition(QTabWidget::South);
    m_codeTabs->setDocumentMode(true);
    m_code = new CodePanel(m_codeTabs);
    m_layout = new LayoutCodePanel(m_codeTabs);
    m_codeTabs->addTab(m_code, tr("Scripts (7 languages)"));
    m_codeTabs->addTab(m_layout, tr("Layout code (two-way)"));
    m_designSplit->addWidget(m_formTabs);
    m_designSplit->addWidget(m_codeTabs);
    m_designSplit->setStretchFactor(0, 3);
    m_designSplit->setStretchFactor(1, 2);
    m_data = new DataPanel(m_mainTabs);
    m_mainTabs->addTab(m_designSplit, Icons::get(QStringLiteral("designer")), tr("Designer + Code"));
    m_mainTabs->addTab(m_data, Icons::get(QStringLiteral("data")), tr("Data (SQLite)"));
    m_ai = new AiPanel(m_db, m_mainTabs);
    m_mainTabs->addTab(m_ai, Icons::get(QStringLiteral("assistant")), tr("AI Assistant"));
    setCentralWidget(m_mainTabs);

    createDocks();
    createActions();

    statusBar()->setObjectName(QStringLiteral("appStatus"));
    statusBar()->setSizeGripEnabled(false);
    m_statusDb = new QLabel(this);
    m_statusDb->setObjectName(QStringLiteral("statusPill"));
    statusBar()->addPermanentWidget(m_statusDb);

    connect(m_formTabs, &QTabWidget::currentChanged, this, [this]() {
        if (!m_restoring && m_layout->hasPendingEdits()) applyPendingLayout();
        onSelectionChanged(); updateActions(); refreshLayoutCode();
    });
    connect(m_layout, &LayoutCodePanel::applyRequested, this, [this]() { applyLayoutCode(); });
    connect(m_layout, &LayoutCodePanel::reloadRequested, this, [this]() { refreshLayoutCode(true); });
    connect(m_code, SIGNAL(modified()), this, SLOT(updateActions()));
    connect(m_code, &CodePanel::modified, this, [this]() { if (!m_restoring) { setDirty(true); stopScratch(); } });
    connect(m_code, SIGNAL(checkRequested()), this, SLOT(checkScripts()));
    connect(m_code, SIGNAL(runRequested()), this, SLOT(runApp()));
    connect(m_data, SIGNAL(dataChanged()), this, SLOT(onDataChanged()));
    connect(m_db, &Database::dataChanged, this, [this]() {
        m_statusDb->setText(tr("Database: %1  |  %2 table(s)").arg(QFileInfo(m_db->path()).fileName()).arg(m_db->tables().size()));
    });
    connect(QApplication::clipboard(), SIGNAL(dataChanged()), this, SLOT(updateActions()));

    QSettings s;
    restoreGeometry(s.value(QStringLiteral("mainGeometry")).toByteArray());
    restoreState(s.value(QStringLiteral("mainState")).toByteArray());
    if (!s.contains(QStringLiteral("mainGeometry"))) {
        resize(1440, 900);
        resetLayout();
    }
    m_designSplit->setSizes(QList<int>() << 560 << 300);
    newProject();
}

MainWindow::~MainWindow()
{
    stopScratch();
}

void MainWindow::createDocks()
{
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowTabbedDocks);
    QDockWidget *pd = new QDockWidget(tr("Widgets"), this);
    pd->setObjectName(QStringLiteral("dockWidgets"));
    m_palette = new WidgetPalette(pd);
    m_palette->setMinimumWidth(200);
    pd->setWidget(dockCard(pd, m_palette, "widgets", tr("Widgets")));
    addDockWidget(Qt::LeftDockWidgetArea, pd);
    connect(m_palette, &WidgetPalette::addRequested, this, [this](const QString &type) {
        m_mainTabs->setCurrentIndex(0);
        if (DesignerCanvas *c = currentCanvas()) { c->addWidget(type); c->setFocus(); }
    });

    QDockWidget *od = new QDockWidget(tr("Objects"), this);
    od->setObjectName(QStringLiteral("dockObjects"));
    m_objects = new QTreeWidget(od);
    m_objects->setHeaderLabels(QStringList() << tr("Name") << tr("Type"));
    m_objects->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_objects->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_objects->setIconSize(QSize(18, 18));
    m_objects->setMinimumWidth(250);
    m_objects->setObjectName(QStringLiteral("objectTree"));
    m_objects->setFrameShape(QFrame::NoFrame);
    od->setWidget(dockCard(od, m_objects, "objects", tr("Objects")));
    addDockWidget(Qt::RightDockWidgetArea, od);
    connect(m_objects, SIGNAL(itemSelectionChanged()), this, SLOT(onObjectTreeSelection()));

    QDockWidget *prd = new QDockWidget(tr("Properties"), this);
    prd->setObjectName(QStringLiteral("dockProperties"));
    m_props = new PropertyEditor(prd);
    m_props->setMinimumWidth(270);
    prd->setWidget(dockCard(prd, m_props, "properties", tr("Properties")));
    addDockWidget(Qt::RightDockWidgetArea, prd);
    connect(m_props, SIGNAL(widgetPropertyChanged(QString,QVariant)), this, SLOT(onWidgetPropertyChanged(QString,QVariant)));
    connect(m_props, SIGNAL(formPropertyChanged(QString,QVariant)), this, SLOT(onFormPropertyChanged(QString,QVariant)));
    connect(m_props, SIGNAL(editHandlerRequested(QString,QString)), this, SLOT(editHandler(QString,QString)));
    resizeDocks(QList<QDockWidget *>() << od << prd, QList<int>() << 200 << 500, Qt::Vertical);

    QDockWidget *outd = new QDockWidget(tr("Output"), this);
    outd->setObjectName(QStringLiteral("dockOutput"));
    m_output = new QPlainTextEdit(outd);
    m_output->setReadOnly(true);
    m_output->setMaximumBlockCount(10000);
    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::TypeWriter);
    m_output->setFont(mono);
    m_output->viewport()->installEventFilter(this);
    m_output->setToolTip(tr("Double-click an error line to jump to the code"));
    m_output->setObjectName(QStringLiteral("outputLog"));
    m_output->setFrameShape(QFrame::NoFrame);
    outd->setWidget(dockCard(outd, m_output, "output", tr("Output")));
    addDockWidget(Qt::BottomDockWidgetArea, outd);

    QDockWidget *imd = new QDockWidget(tr("Immediate"), this);
    imd->setObjectName(QStringLiteral("dockImmediate"));
    QWidget *iw = new QWidget(imd);
    QHBoxLayout *il = new QHBoxLayout(iw);
    il->setContentsMargins(4, 4, 4, 4);
    m_immLang = new QComboBox(iw);
    foreach (const QString &l, Project::languages()) m_immLang->addItem(Project::languageLabel(l), l);
    m_immediate = new QLineEdit(iw);
    m_immediate->setFont(mono);
    m_immediate->setPlaceholderText(tr("Evaluate code against the app, e.g.  db.count('Sales')   or   lblTotal.text = 'Hi'   (Enter)"));
    QPushButton *go = new QPushButton(tr("Evaluate"), iw);
    il->addWidget(m_immLang);
    il->addWidget(m_immediate, 1);
    il->addWidget(go);
    imd->setWidget(dockCard(imd, iw, "immediate", tr("Immediate")));
    addDockWidget(Qt::BottomDockWidgetArea, imd);
    tabifyDockWidget(outd, imd);
    outd->raise();
    connect(m_immediate, SIGNAL(returnPressed()), this, SLOT(runImmediate()));
    connect(go, SIGNAL(clicked()), this, SLOT(runImmediate()));
}

void MainWindow::createActions()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction *aNew = iconed(file->addAction(tr("&New project"), this, SLOT(newProject()), QKeySequence::New), "new");
    QAction *aOpen = iconed(file->addAction(tr("&Open project..."), this, SLOT(openProjectDialog()), QKeySequence::Open), "open");
    m_recentMenu = file->addMenu(tr("Open &recent"));
    QMenu *examples = file->addMenu(tr("Open &example"));
    QDir exDir(QCoreApplication::applicationDirPath());
    QStringList exPaths;
    foreach (const QString &d, QStringList() << "examples" << "../examples" << "../../examples" << "../share/sgab/examples")
        if (QDir(exDir.filePath(d)).exists()) { exPaths << QDir(exDir.filePath(d)).canonicalPath(); }
    exPaths.removeDuplicates();
    foreach (const QString &d, exPaths)
        foreach (const QString &f, QDir(d).entryList(QStringList() << QStringLiteral("*.sgab"), QDir::Files)) {
            QString path = QDir(d).filePath(f);
            connect(examples->addAction(f), &QAction::triggered, this, [this, path]() { if (maybeSave()) openProject(path); });
        }
    examples->setEnabled(!examples->actions().isEmpty());
    QAction *aSave = iconed(file->addAction(tr("&Save"), this, SLOT(saveProject()), QKeySequence::Save), "save");
    file->addAction(tr("Save &as..."), this, SLOT(saveProjectAs()), QKeySequence::SaveAs);
    file->addSeparator();
    QAction *aImport = iconed(file->addAction(tr("&Import Excel..."), this, SLOT(importExcel()), QKeySequence(Qt::CTRL + Qt::Key_I)), "excel");
    file->addAction(tr("Export data to Excel..."), m_data, SLOT(exportTables()));
    file->addAction(tr("Export data back to the source workbook..."), m_data, SLOT(exportSource()));
    file->addSeparator();
    QAction *aExe = iconed(file->addAction(tr("Export app as &executable..."), this, SLOT(exportExe()), QKeySequence(Qt::CTRL + Qt::Key_E)), "exe");
    file->addAction(tr("Project &settings..."), this, SLOT(projectSettings()));
    file->addSeparator();
    file->addAction(tr("E&xit"), this, SLOT(close()), QKeySequence::Quit);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    m_actUndo = iconed(edit->addAction(tr("&Undo"), this, SLOT(undo()), QKeySequence::Undo), "undo");
    m_actRedo = iconed(edit->addAction(tr("&Redo"), this, SLOT(redo()), QKeySequence::Redo), "redo");
    edit->addSeparator();
    m_actCut = edit->addAction(tr("Cu&t"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->cutSelection(); }, QKeySequence::Cut);
    m_actCopy = edit->addAction(tr("&Copy"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->copySelection(); updateActions(); }, QKeySequence::Copy);
    m_actPaste = edit->addAction(tr("&Paste"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->paste(); }, QKeySequence::Paste);
    m_actDuplicate = edit->addAction(tr("D&uplicate"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->duplicate(); }, QKeySequence(Qt::CTRL + Qt::Key_D));
    m_actDelete = edit->addAction(tr("&Delete"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->deleteSelection(); }, QKeySequence::Delete);
    edit->addAction(tr("Select &all widgets"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->selectAll(); }, QKeySequence::SelectAll);
    // Designer shortcuts only apply while the designer has focus, so text editors keep theirs.
    foreach (QAction *a, QList<QAction *>() << m_actCut << m_actCopy << m_actPaste << m_actDuplicate << m_actDelete << edit->actions().last())
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    foreach (QAction *a, QList<QAction *>() << m_actCut << m_actCopy << m_actPaste << m_actDuplicate << m_actDelete << edit->actions().last())
        m_formTabs->addAction(a);
    m_actUndo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_actRedo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_formTabs->addAction(m_actUndo);
    m_formTabs->addAction(m_actRedo);
    m_selectionActions << m_actCut << m_actCopy << m_actDuplicate << m_actDelete;

    QMenu *form = menuBar()->addMenu(tr("F&orm"));
    QAction *aAddForm = iconed(form->addAction(tr("&Add form..."), this, SLOT(addForm())), "addform");
    form->addAction(tr("Add pop-up &dialog..."), this, SLOT(addDialogForm()));
    form->addAction(tr("Add &window..."), this, SLOT(addWindowForm()));
    form->addAction(tr("&Remove form"), this, SLOT(removeForm()));
    iconed(form->addAction(tr("Add &login screen (sign-in)"), this, SLOT(addLoginScreenAction())), "lock");
    form->addSeparator();
    QMenu *align = form->addMenu(tr("Al&ign"));
    struct { const char *text; DesignerCanvas::AlignMode mode; const char *key; } al[] = {
        { "Left edges", DesignerCanvas::AlignLeft, "Ctrl+Shift+Left" }, { "Right edges", DesignerCanvas::AlignRight, "Ctrl+Shift+Right" },
        { "Top edges", DesignerCanvas::AlignTop, "Ctrl+Shift+Up" }, { "Bottom edges", DesignerCanvas::AlignBottom, "Ctrl+Shift+Down" },
        { "Center horizontally", DesignerCanvas::AlignHCenter, "" }, { "Center vertically", DesignerCanvas::AlignVCenter, "" },
        { "Same width", DesignerCanvas::SameWidth, "" }, { "Same height", DesignerCanvas::SameHeight, "" }, { "Same size", DesignerCanvas::SameSize, "" },
        { "Distribute horizontally", DesignerCanvas::DistributeH, "" }, { "Distribute vertically", DesignerCanvas::DistributeV, "" } };
    for (unsigned i = 0; i < sizeof(al) / sizeof(al[0]); ++i) {
        DesignerCanvas::AlignMode m = al[i].mode;
        QAction *a = align->addAction(tr(al[i].text), this, [this, m]() { if (DesignerCanvas *c = currentCanvas()) c->align(m); });
        if (*al[i].key) { a->setShortcut(QKeySequence(QString::fromLatin1(al[i].key))); a->setShortcutContext(Qt::WidgetWithChildrenShortcut); m_formTabs->addAction(a); }
        m_selectionActions << a;
    }
    QAction *aAiDesign = iconed(form->addAction(tr("&Design with AI..."), this, SLOT(showAiDesigner()),
                                         QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_D)), "ai");
    aAiDesign->setIconText(tr("Design with AI"));
    aAiDesign->setToolTip(tr("Design with AI (Ctrl+Shift+D): describe a form in your own words and get it built, connected to your data, with working code"));
    QAction *aAiUndo = form->addAction(tr("Undo last AI design"), this, [this]() { undoAiDesign(); });
#ifdef SGAB_NO_LLM
    // the no-LLM edition has no "Design with AI" (the AI data assistant is built in)
    aAiDesign->setShortcut(QKeySequence());
    aAiDesign->setVisible(false);
    aAiDesign->setEnabled(false);
    aAiUndo->setVisible(false);
#else
    Q_UNUSED(aAiUndo);
#endif
    form->addSeparator();
    m_selectionActions << form->addAction(tr("Bring to &front"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->bringToFront(); });
    m_selectionActions << form->addAction(tr("Send to &back"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->sendToBack(); });
    form->addSeparator();
    m_actGrid = form->addAction(tr("Show &grid"));
    m_actGrid->setCheckable(true);
    m_actGrid->setChecked(true);
    connect(m_actGrid, &QAction::toggled, this, [this](bool v) {
        for (int i = 0; i < m_formTabs->count(); ++i) if (DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i))) c->setGridVisible(v);
    });
    QAction *snap = form->addAction(tr("&Snap to grid"));
    snap->setCheckable(true);
    snap->setChecked(true);
    connect(snap, &QAction::toggled, this, [this](bool v) {
        for (int i = 0; i < m_formTabs->count(); ++i) if (DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i))) c->setSnapToGrid(v);
    });
    form->addSeparator();
    QSettings rs;
    m_actRulers = form->addAction(tr("Show r&ulers"));
    m_actRulers->setCheckable(true);
    m_actRulers->setChecked(rs.value(QStringLiteral("designer/rulers"), true).toBool());
    m_actRulers->setShortcut(QKeySequence(Qt::CTRL + Qt::ALT + Qt::Key_R));
    connect(m_actRulers, &QAction::toggled, this, [this](bool v) {
        QSettings().setValue(QStringLiteral("designer/rulers"), v);
        eachCanvas([v](DesignerCanvas *c) { c->setRulersVisible(v); });
    });
    QMenu *units = form->addMenu(tr("Ruler un&its"));
    m_rulerUnits = new QActionGroup(this);
    const RulerUnit::Unit savedUnit = RulerUnit::fromSymbol(rs.value(QStringLiteral("designer/rulerUnit")).toString());
    foreach (RulerUnit::Unit u, RulerUnit::all()) {
        QAction *a = units->addAction(RulerUnit::label(u));
        a->setCheckable(true);
        a->setData(int(u));
        a->setChecked(u == savedUnit);
        m_rulerUnits->addAction(a);
        connect(a, &QAction::toggled, this, [this, u](bool on) {
            if (!on) return;
            QSettings().setValue(QStringLiteral("designer/rulerUnit"), RulerUnit::symbol(u));
            eachCanvas([u](DesignerCanvas *c) { c->setRulerUnit(u); });
        });
    }
    m_actSnapGuides = form->addAction(tr("Snap to gui&des"));
    m_actSnapGuides->setCheckable(true);
    m_actSnapGuides->setChecked(rs.value(QStringLiteral("designer/snapGuides"), true).toBool());
    connect(m_actSnapGuides, &QAction::toggled, this, [this](bool v) {
        QSettings().setValue(QStringLiteral("designer/snapGuides"), v);
        eachCanvas([v](DesignerCanvas *c) { c->setSnapToGuides(v); });
    });
    m_actMeasure = form->addAction(tr("&Measure distances"));
    m_actMeasure->setCheckable(true);
    m_actMeasure->setShortcut(QKeySequence(Qt::CTRL + Qt::ALT + Qt::Key_M));
    connect(m_actMeasure, &QAction::toggled, this, [this](bool v) {
        eachCanvas([v](DesignerCanvas *c) { c->setMeasuring(v); });
        if (v) statusBar()->showMessage(tr("Drag on the form to measure. Shift keeps the line straight, Alt turns off snapping, Esc ends measuring."));
        else statusBar()->clearMessage();
    });
    form->addAction(tr("Remove all guides"), this, [this]() { if (DesignerCanvas *c = currentCanvas()) c->clearGuides(); });

    QMenu *run = menuBar()->addMenu(tr("&Run"));
    QAction *aRun = iconed(run->addAction(tr("&Run app"), this, SLOT(runApp()), QKeySequence(Qt::Key_F5)), "run");
    QAction *aCheck = iconed(run->addAction(tr("&Check scripts"), this, SLOT(checkScripts()), QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_B)), "check");
    QAction *aMacros = iconed(run->addAction(tr("&Macros..."), this, SLOT(showMacros()), QKeySequence(Qt::ALT + Qt::Key_F8)), "macros");
    aMacros->setIconText(tr("Macros"));
    aMacros->setToolTip(tr("Macros (Alt+F8): run, edit or create VBA macros that work on your sheets"));
    run->addAction(tr("Clear output"), m_output, SLOT(clear()));
    QString py = PythonBridge::findPython();
    QAction *pyInfo = run->addAction(py.isEmpty() ? tr("Python: not found (Python modules disabled)") : tr("Python: %1").arg(QDir::toNativeSeparators(py)));
    pyInfo->setEnabled(false);

    QMenu *data = menuBar()->addMenu(tr("&Data"));
    data->addAction(tr("&Import Excel..."), this, SLOT(importExcel()));
    data->addAction(tr("&Browse tables"), this, [this]() { m_mainTabs->setCurrentWidget(m_data); });
    data->addAction(tr("Design &custom sheet..."), this, [this]() { m_mainTabs->setCurrentWidget(m_data); m_data->designSheet(); });
    data->addAction(tr("&Rebuild custom sheets"), this, [this]() {
        QStringList errors;
        int n = SheetBuilder::rebuildAll(*m_db, &errors);
        appendOutput(tr("Rebuilt %1 custom sheet(s)").arg(n), false);
        foreach (const QString &e, errors) appendOutput(e, true);
        onDataChanged();
    });
    data->addAction(tr("&Users and sign-in..."), this, SLOT(manageUsers()));
    data->addAction(tr("&Analysis report"), m_data, SLOT(fullReport()));
    data->addAction(tr("Export to &Excel..."), m_data, SLOT(exportTables()));

    QMenu *view = menuBar()->addMenu(tr("&View"));
    foreach (QDockWidget *d, findChildren<QDockWidget *>()) view->addAction(d->toggleViewAction());
    view->addSeparator();
    view->addAction(tr("Designer + Code"), this, [this]() { m_mainTabs->setCurrentIndex(0); }, QKeySequence(Qt::CTRL + Qt::Key_1));
    view->addAction(tr("Data"), this, [this]() { m_mainTabs->setCurrentIndex(1); }, QKeySequence(Qt::CTRL + Qt::Key_2));
    view->addAction(tr("AI Assistant"), this, [this]() { m_mainTabs->setCurrentWidget(m_ai); }, QKeySequence(Qt::CTRL + Qt::Key_3));
    view->addAction(tr("Code only"), this, [this]() { m_mainTabs->setCurrentIndex(0); m_designSplit->setSizes(QList<int>() << 0 << 1); });
    view->addAction(tr("Designer only"), this, [this]() { m_mainTabs->setCurrentIndex(0); m_designSplit->setSizes(QList<int>() << 1 << 0); });
    view->addAction(tr("Designer and code"), this, [this]() { m_mainTabs->setCurrentIndex(0); m_designSplit->setSizes(QList<int>() << 3 << 2); });
    view->addAction(tr("Reset window layout"), this, [this]() { resetLayout(); });
    view->addSeparator();
    QMenu *themeMenu = view->addMenu(tr("&Theme"));
    QActionGroup *themes = new QActionGroup(this);
    struct { const char *text; Theme::Mode mode; } tm[] = { { "&Light", Theme::Light }, { "&Dark", Theme::Dark }, { "Same as &Windows", Theme::System } };
    for (unsigned i = 0; i < sizeof(tm) / sizeof(tm[0]); ++i) {
        Theme::Mode m = tm[i].mode;
        QAction *a = themeMenu->addAction(tr(tm[i].text), this, [this, m]() { setThemeMode(m); });
        a->setCheckable(true);
        a->setChecked(Theme::mode() == m);
        a->setData(int(m));
        themes->addAction(a);
    }
    m_themeActions = themes;
    m_actTheme = new QAction(this);
    m_actTheme->setShortcut(QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_T));
    connect(m_actTheme, &QAction::triggered, this, [this]() { setThemeMode(Theme::isDark() ? Theme::Light : Theme::Dark); });
    themeMenu->addSeparator();
    themeMenu->addAction(m_actTheme);

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&Quick start"), this, SLOT(showQuickStart()), QKeySequence::HelpContents);
    help->addAction(tr("&Scripting reference"), this, SLOT(showReference()));
    help->addAction(tr("&About"), this, SLOT(about()));

    menuBar()->setObjectName(QStringLiteral("appMenu"));
    // ---- header bar: brand, file actions, the main commands as labelled buttons, Run as the primary action
    QToolBar *tb = addToolBar(tr("Main"));
    tb->setObjectName(QStringLiteral("header"));
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->setIconSize(QSize(18, 18));
    tb->setToolButtonStyle(Qt::ToolButtonIconOnly);
    QLabel *logo = new QLabel(tb);
    logo->setObjectName(QStringLiteral("brandLogo"));
    logo->setPixmap(Icons::logo().pixmap(28, 28));
    logo->setContentsMargins(4, 0, 4, 0);
    tb->addWidget(logo);
    QLabel *brand = new QLabel(tr("App Builder"), tb);
    brand->setObjectName(QStringLiteral("brandName"));
    tb->addWidget(brand);
    m_projectChip = new QLabel(tb);
    m_projectChip->setObjectName(QStringLiteral("projectChip"));
    tb->addWidget(m_projectChip);
    tb->addSeparator();
    tb->addAction(aNew);
    tb->addAction(aOpen);
    tb->addAction(aSave);
    tb->addSeparator();
    tb->addAction(m_actUndo);
    tb->addAction(m_actRedo);
    tb->addSeparator();
    auto labelled = [tb](QAction *a, const char *objectName) {
        QToolButton *b = qobject_cast<QToolButton *>(tb->widgetForAction(a));
        if (!b) return;
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        if (objectName) b->setObjectName(QLatin1String(objectName));
    };
    tb->addAction(aAddForm);
    labelled(aAddForm, 0);
    tb->addAction(aImport);
    labelled(aImport, 0);
    tb->addAction(aMacros);
    labelled(aMacros, 0);
    tb->addAction(aCheck);
    labelled(aCheck, 0);
    QWidget *spacer = new QWidget(tb);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);
    // the tool bar copies of AI design and Run carry white icons on their coloured buttons
    QAction *tbAi = new QAction(Icons::get(QStringLiteral("ai"), Qt::white), tr("Design with AI"), this);
    tbAi->setToolTip(aAiDesign->toolTip());
    tbAi->setProperty("sgabWhiteIcon", QStringLiteral("ai"));
    connect(tbAi, &QAction::triggered, aAiDesign, &QAction::trigger);
#ifndef SGAB_NO_LLM
    tb->addAction(tbAi);
    labelled(tbAi, "aiAction");
#endif
    tb->addAction(aExe);
    labelled(aExe, "softAction");
    QAction *tbRun = new QAction(Icons::get(QStringLiteral("run"), Qt::white), tr("Run"), this);
    tbRun->setToolTip(tr("Run the app (F5)"));
    tbRun->setProperty("sgabWhiteIcon", QStringLiteral("run"));
    connect(tbRun, &QAction::triggered, aRun, &QAction::trigger);
    tb->addAction(tbRun);
    labelled(tbRun, "primaryAction");
    tb->addSeparator();
    tb->addAction(m_actTheme);
    aNew->setIconText(tr("New"));
    aOpen->setIconText(tr("Open"));
    aSave->setIconText(tr("Save"));
    aAddForm->setIconText(tr("Add form"));
    aImport->setIconText(tr("Import Excel"));
    aCheck->setIconText(tr("Check"));
    aRun->setIconText(tr("Run (F5)"));
    aExe->setIconText(tr("Export .exe"));
    m_actUndo->setIconText(tr("Undo"));
    m_actRedo->setIconText(tr("Redo"));
    // a little air between the icon and the label of the labelled buttons
    foreach (QAction *a, QList<QAction *>() << aAddForm << aImport << aMacros << aCheck << tbAi << aExe << tbRun)
        a->setIconText(QStringLiteral(" ") + a->iconText().trimmed());
    aNew->setToolTip(tr("New project (Ctrl+N)"));
    aOpen->setToolTip(tr("Open project (Ctrl+O)"));
    aSave->setToolTip(tr("Save (Ctrl+S)"));
    m_actUndo->setToolTip(tr("Undo (Ctrl+Z)"));
    m_actRedo->setToolTip(tr("Redo (Ctrl+Y)"));

    // ---- navigation rail: the main pages
    QToolBar *rail = new QToolBar(tr("Navigation"), this);
    rail->setObjectName(QStringLiteral("navRail"));
    rail->setMovable(false);
    rail->setFloatable(false);
    rail->setIconSize(QSize(22, 22));
    rail->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    addToolBar(Qt::LeftToolBarArea, rail);
    m_navGroup = new QActionGroup(this);
    m_navGroup->setExclusive(true);
    struct Nav { const char *icon; const char *text; const char *tip; };
    const Nav navs[] = {{"designer", "Design", "Designer, code and layout code (Ctrl+1)"}, {"data", "Data", "Tables, imports and custom sheets (Ctrl+2)"},
                        {"assistant", "AI", "AI data assistant (Ctrl+3)"}};
    for (int i = 0; i < 3; ++i) {
        QAction *a = rail->addAction(Icons::get(QString::fromLatin1(navs[i].icon)), tr(navs[i].text));
        a->setProperty("sgabIcon", QString::fromLatin1(navs[i].icon));
        a->setToolTip(tr(navs[i].tip));
        a->setCheckable(true);
        a->setChecked(i == 0);
        m_navGroup->addAction(a);
        QWidget *page = i == 0 ? static_cast<QWidget *>(m_designSplit) : i == 1 ? static_cast<QWidget *>(m_data) : static_cast<QWidget *>(m_ai);
        connect(a, &QAction::triggered, this, [this, page]() { m_mainTabs->setCurrentWidget(page); });
    }
    QWidget *railSpacer = new QWidget(rail);
    railSpacer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    rail->addWidget(railSpacer);
    QAction *railRun = rail->addAction(Icons::get(QStringLiteral("run")), tr("Run"));
    railRun->setProperty("sgabIcon", QStringLiteral("run"));
    railRun->setToolTip(tr("Run the app (F5)"));
    connect(railRun, &QAction::triggered, aRun, &QAction::trigger);
    QAction *railHelp = rail->addAction(Icons::get(QStringLiteral("help")), tr("Help"));
    railHelp->setProperty("sgabIcon", QStringLiteral("help"));
    connect(railHelp, &QAction::triggered, this, [this]() { showQuickStart(); });
    connect(m_mainTabs, &QTabWidget::currentChanged, this, [this](int i) {
        if (i >= 0 && i < m_navGroup->actions().size()) m_navGroup->actions().at(i)->setChecked(true);
        updateDocksForPage();
    });
    updateThemeAction();
    connect(Theme::instance(), &Theme::changed, this, [this]() { refreshThemeIcons(); });
    updateRecentMenu();
}

void MainWindow::setThemeMode(Theme::Mode m)
{
    Theme::saveMode(m);
    Theme::apply(m);
}

void MainWindow::updateThemeAction()
{
    bool dark = Theme::isDark();
    m_actTheme->setText(dark ? tr("Switch to light mode") : tr("Switch to dark mode"));
    m_actTheme->setIconText(dark ? tr("Light mode") : tr("Dark mode"));
    m_actTheme->setToolTip(tr("%1 (Ctrl+Shift+T). View > Theme also follows the Windows setting.").arg(m_actTheme->text()));
    m_actTheme->setIcon(Icons::get(dark ? QStringLiteral("sun") : QStringLiteral("moon")));
    foreach (QAction *a, m_themeActions->actions()) a->setChecked(a->data().toInt() == int(Theme::mode()));
}

void MainWindow::refreshThemeIcons()
{
    foreach (QAction *a, findChildren<QAction *>()) {
        QString n = a->property("sgabIcon").toString();
        if (!n.isEmpty()) a->setIcon(Icons::get(n));
    }
    foreach (QAction *a, findChildren<QAction *>()) {
        QString n = a->property("sgabWhiteIcon").toString();
        if (!n.isEmpty()) a->setIcon(Icons::get(n, Qt::white));
    }
    foreach (QLabel *l, findChildren<QLabel *>(QStringLiteral("dockTitleIcon")))
        l->setPixmap(Icons::get(l->property("sgabIcon").toString()).pixmap(16, 16));
    if (QLabel *logo = findChild<QLabel *>(QStringLiteral("brandLogo"))) logo->setPixmap(Icons::logo().pixmap(28, 28));
    m_mainTabs->setTabIcon(0, Icons::get(QStringLiteral("designer")));
    m_mainTabs->setTabIcon(1, Icons::get(QStringLiteral("data")));
    m_mainTabs->setTabIcon(m_mainTabs->indexOf(m_ai), Icons::get(QStringLiteral("assistant")));
    for (int i = 0; i < m_objects->topLevelItemCount(); ++i) m_objects->topLevelItem(i)->setIcon(0, Icons::get(QStringLiteral("form")));
    updateThemeAction();
}

// The widget palette, object list and properties belong to the designer: on the Data and AI pages
// they step aside so the page gets the whole width, and come back on the Design page.
void MainWindow::updateDocksForPage()
{
    const bool design = m_mainTabs->currentIndex() == 0;
    static const char *names[] = {"dockWidgets", "dockObjects", "dockProperties", 0};
    for (int i = 0; names[i]; ++i) {
        QDockWidget *d = findChild<QDockWidget *>(QLatin1String(names[i]));
        if (!d || d->isFloating()) continue;
        if (!design) {
            if (d->isVisible()) { d->setProperty("sgabAutoHidden", true); d->hide(); }
        } else if (d->property("sgabAutoHidden").toBool()) {
            d->setProperty("sgabAutoHidden", false);
            d->show();
        }
    }
}

void MainWindow::resetLayout()
{
    QList<QDockWidget *> docks = findChildren<QDockWidget *>();
    QList<QDockWidget *> side;
    QList<int> widths;
    foreach (QDockWidget *d, docks) {
        if (!d->isFloating()) d->show();
        if (dockWidgetArea(d) == Qt::LeftDockWidgetArea) { side << d; widths << 220; }
        if (dockWidgetArea(d) == Qt::RightDockWidgetArea) { side << d; widths << 340; }
    }
    resizeDocks(side, widths, Qt::Horizontal);
    foreach (QDockWidget *d, docks)
        if (dockWidgetArea(d) == Qt::BottomDockWidgetArea) resizeDocks(QList<QDockWidget *>() << d, QList<int>() << 130, Qt::Vertical);
}

// ---------------------------------------------------------------- project lifecycle

QString MainWindow::newTempDatabase()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    return QDir(dir).filePath(QStringLiteral("sgab_unsaved_%1.db").arg(Project::newId()));
}

void MainWindow::openDatabase(const QString &path)
{
    // canvases and the data panel hold models on the old connection
    while (m_formTabs->count()) { QWidget *w = m_formTabs->widget(0); m_formTabs->removeTab(0); delete w; }
    m_data->setDatabase(0);
    stopScratch();
    m_db->close();
    if (path.isEmpty()) return;
    if (!m_db->open(path)) appendOutput(tr("Could not open database %1: %2").arg(path, m_db->lastError()), true);
    m_data->setDatabase(m_db);
    emit m_db->dataChanged(QString());
}

void MainWindow::newProject()
{
    if (!maybeSave()) return;
    if (!m_tempDb.isEmpty()) { QString old = m_tempDb; m_tempDb.clear(); m_db->close(); QFile::remove(old); }
    m_project = Project::createDefault();
    m_tempDb = newTempDatabase();
    openDatabase(m_tempDb);
    loadIntoUi();
    setDirty(false);
    appendOutput(tr("New project. Import Excel workbooks (Ctrl+I), drag widgets onto the form, write code below, then press F5."), false);
}

void MainWindow::openProjectDialog()
{
    if (!maybeSave()) return;
    QSettings s;
    QString path = QFileDialog::getOpenFileName(this, tr("Open project"), s.value(QStringLiteral("lastProjectDir")).toString(),
                                                tr("App Builder projects (*.sgab);;All files (*)"));
    if (!path.isEmpty()) openProject(path);
}

bool MainWindow::openProject(const QString &path)
{
    Project p;
    QString err;
    if (!Project::load(path, p, &err)) {
        QMessageBox::warning(this, tr("Open project"), err);
        return false;
    }
    if (!m_tempDb.isEmpty()) { QString old = m_tempDb; m_tempDb.clear(); m_db->close(); QFile::remove(old); }
    m_project = p;
    QString db = m_project.databasePath();
    bool fixed = false;
    if (db.isEmpty()) {
        QFileInfo fi(path);
        db = fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".db"));
        m_project.setDatabasePath(db);
        fixed = true;
    }
    if (!QFileInfo::exists(db)) appendOutput(tr("Database %1 was not found; a new empty database was created.").arg(QDir::toNativeSeparators(db)), true);
    openDatabase(db);
    loadIntoUi();
    setDirty(fixed);
    addRecent(path);
    QSettings().setValue(QStringLiteral("lastProjectDir"), QFileInfo(path).absolutePath());
    appendOutput(tr("Opened %1 (%2 form(s), %3 module(s), %4 table(s)).").arg(QDir::toNativeSeparators(path)).arg(m_project.forms.size())
                     .arg(m_project.scripts.size()).arg(m_db->tables().size()), false);
    return true;
}

bool MainWindow::saveProject()
{
    if (!applyPendingLayout()) return false;
    if (m_project.filePath.isEmpty() || !m_tempDb.isEmpty()) return saveProjectAs();
    m_code->commit();
    QString err;
    if (!m_project.save(m_project.filePath, &err)) { QMessageBox::warning(this, tr("Save"), err); return false; }
    setDirty(false);
    statusBar()->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(m_project.filePath)), 4000);
    return true;
}

bool MainWindow::saveProjectAs()
{
    QSettings s;
    QString suggested = m_project.filePath.isEmpty()
        ? QDir(s.value(QStringLiteral("lastProjectDir"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString())
              .filePath(QString(m_project.name).replace(QRegExp(QStringLiteral("[^A-Za-z0-9_\\-]+")), QStringLiteral("_")) + QStringLiteral(".sgab"))
        : m_project.filePath;
    QString path = QFileDialog::getSaveFileName(this, tr("Save project"), suggested, tr("App Builder projects (*.sgab)"));
    if (path.isEmpty()) return false;
    if (!path.endsWith(QLatin1String(".sgab"), Qt::CaseInsensitive)) path += QStringLiteral(".sgab");
    m_code->commit();
    QFileInfo fi(path);
    QString currentDb = m_db->path();
    QString newDb = fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".db"));
    if (QFileInfo(currentDb).absoluteFilePath() != QFileInfo(newDb).absoluteFilePath()) {
        // the project gets its own copy of the database next to the project file
        QString target = newDb;
        int n = 2;
        while (QFileInfo::exists(target)) target = fi.absoluteDir().filePath(QStringLiteral("%1_%2.db").arg(fi.completeBaseName()).arg(n++));
        QString selFormName = m_formTabs->tabText(m_formTabs->currentIndex());
        openDatabase(QString());   // closes the connection so the file can be copied safely
        if (!QFile::copy(currentDb, target)) {
            openDatabase(currentDb);
            loadIntoUi();
            QMessageBox::warning(this, tr("Save"), tr("Could not copy the database to %1").arg(target));
            return false;
        }
        if (!m_tempDb.isEmpty() && currentDb == m_tempDb) { QFile::remove(m_tempDb); m_tempDb.clear(); }
        newDb = target;
        m_project.filePath = path;
        m_project.setDatabasePath(newDb);
        openDatabase(newDb);
        loadIntoUi();
        showFormTab(selFormName);
    } else {
        m_project.filePath = path;
        m_project.setDatabasePath(newDb);
    }
    m_project.filePath = path;
    m_project.setDatabasePath(m_db->path());
    QString err;
    if (!m_project.save(path, &err)) { QMessageBox::warning(this, tr("Save"), err); return false; }
    m_tempDb.clear();
    addRecent(path);
    s.setValue(QStringLiteral("lastProjectDir"), fi.absolutePath());
    setDirty(false);
    statusBar()->showMessage(tr("Saved %1 (database %2)").arg(QDir::toNativeSeparators(path), QFileInfo(m_db->path()).fileName()), 5000);
    return true;
}

bool MainWindow::maybeSave()
{
    if (!m_dirty) return true;
    QMessageBox::StandardButton b = QMessageBox::question(this, tr("Unsaved changes"), tr("Save changes to \"%1\"?").arg(m_project.name),
                                                          QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (b == QMessageBox::Cancel) return false;
    if (b == QMessageBox::Save) return saveProject();
    return true;
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!maybeSave()) { e->ignore(); return; }
    if (m_running) m_running->close();
    stopScratch();
    QSettings s;
    s.setValue(QStringLiteral("mainGeometry"), saveGeometry());
    s.setValue(QStringLiteral("mainState"), saveState());
    while (m_formTabs->count()) { QWidget *w = m_formTabs->widget(0); m_formTabs->removeTab(0); delete w; }
    m_data->setDatabase(0);
    m_db->close();
    if (!m_tempDb.isEmpty()) QFile::remove(m_tempDb);
    e->accept();
}

void MainWindow::setDirty(bool d)
{
    m_dirty = d;
    setWindowModified(d);
#ifdef SGAB_NO_LLM
    static const QString product = QStringLiteral("Super GUI App Builder (no-LLM edition)");
#else
    static const QString product = QStringLiteral("Super GUI App Builder");
#endif
    setWindowTitle(QStringLiteral("%1%2 - %3[*]").arg(m_project.name,
                   m_project.filePath.isEmpty() ? tr(" (unsaved)") : QStringLiteral(" - ") + QFileInfo(m_project.filePath).fileName(), product));
    setWindowModified(d);
    if (m_projectChip) m_projectChip->setText((d ? QStringLiteral("\u25CF  ") : QString()) + m_project.name);
}

void MainWindow::addRecent(const QString &path)
{
    QSettings s;
    QStringList r = s.value(QStringLiteral("recent")).toStringList();
    r.removeAll(path);
    r.prepend(path);
    while (r.size() > 10) r.removeLast();
    s.setValue(QStringLiteral("recent"), r);
    updateRecentMenu();
}

void MainWindow::updateRecentMenu()
{
    m_recentMenu->clear();
    foreach (const QString &p, QSettings().value(QStringLiteral("recent")).toStringList()) {
        if (!QFileInfo::exists(p)) continue;
        connect(m_recentMenu->addAction(QDir::toNativeSeparators(p)), &QAction::triggered, this, [this, p]() { if (maybeSave()) openProject(p); });
    }
    m_recentMenu->setEnabled(!m_recentMenu->actions().isEmpty());
}

// ---------------------------------------------------------------- UI sync

void MainWindow::loadIntoUi()
{
    WidgetFactory::setBaseDir(m_project.filePath.isEmpty() ? QString() : QFileInfo(m_project.filePath).absolutePath());
    m_restoring = true;
    m_props->setContext(&m_project, m_db);
    m_code->setProject(&m_project);
    rebuildFormTabs();
    m_data->refresh();
    updateObjectTree();
    updateCompletions();
    resetUndo();
    m_restoring = false;
    onSelectionChanged();
    updateActions();
    refreshLayoutCode(true);
    emit m_db->dataChanged(QString());
}

void MainWindow::rebuildFormTabs()
{
    int cur = m_formTabs->currentIndex();
    while (m_formTabs->count()) { QWidget *w = m_formTabs->widget(0); m_formTabs->removeTab(0); delete w; }
    foreach (const FormModel &f, m_project.forms) {
        DesignerCanvas *c = new DesignerCanvas(&m_project, f.name, m_db, m_formTabs);
        c->setGridVisible(m_actGrid ? m_actGrid->isChecked() : true);
        applyRulerSettings(c);
        m_formTabs->addTab(c, f.name);
        connect(c, SIGNAL(changed()), this, SLOT(onCanvasChanged()));
        connect(c, SIGNAL(selectionChanged()), this, SLOT(onSelectionChanged()));
        connect(c, &DesignerCanvas::geometryChanging, m_props, &PropertyEditor::updateGeometryFields);
        connect(c, &DesignerCanvas::formResized, this, [this]() { if (currentCanvas() && currentCanvas()->selection().isEmpty()) m_props->refresh(); });
        connect(c, SIGNAL(editHandlerRequested(QString,QString)), this, SLOT(editHandler(QString,QString)));
    }
    if (cur >= 0 && cur < m_formTabs->count()) m_formTabs->setCurrentIndex(cur);
}

// The rulers look the same on every form; a change from a canvas' own menu goes through the
// actions of the Form menu to the other forms and the settings.
void MainWindow::applyRulerSettings(DesignerCanvas *c)
{
    c->setRulersVisible(m_actRulers->isChecked());
    if (QAction *a = m_rulerUnits->checkedAction()) c->setRulerUnit(RulerUnit::Unit(a->data().toInt()));
    c->setSnapToGuides(m_actSnapGuides->isChecked());
    c->setMeasuring(m_actMeasure->isChecked());
    connect(c, &DesignerCanvas::rulersVisibleChanged, m_actRulers, &QAction::setChecked);
    connect(c, &DesignerCanvas::snapToGuidesChanged, m_actSnapGuides, &QAction::setChecked);
    connect(c, &DesignerCanvas::measuringChanged, m_actMeasure, &QAction::setChecked);
    connect(c, &DesignerCanvas::rulerUnitChanged, this, [this](int unit) {
        foreach (QAction *a, m_rulerUnits->actions()) if (a->data().toInt() == unit) a->setChecked(true);
    });
}

void MainWindow::eachCanvas(const std::function<void(DesignerCanvas *)> &f)
{
    for (int i = 0; i < m_formTabs->count(); ++i)
        if (DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i))) f(c);
}

DesignerCanvas *MainWindow::currentCanvas() const
{
    return qobject_cast<DesignerCanvas *>(m_formTabs->currentWidget());
}

DesignerCanvas *MainWindow::canvas(const QString &formName) const
{
    for (int i = 0; i < m_formTabs->count(); ++i) {
        DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i));
        if (c && c->formName().compare(formName, Qt::CaseInsensitive) == 0) return c;
    }
    return 0;
}

void MainWindow::showFormTab(const QString &formName)
{
    if (DesignerCanvas *c = canvas(formName)) m_formTabs->setCurrentWidget(c);
}

void MainWindow::setDesignSplit(int designer, int code)
{
    m_designSplit->setSizes(QList<int>() << designer << code);
}

void MainWindow::updateObjectTree()
{
    m_objects->blockSignals(true);
    m_objects->clear();
    DesignerCanvas *cur = currentCanvas();
    foreach (const FormModel &f, m_project.forms) {
        QTreeWidgetItem *fi = new QTreeWidgetItem(m_objects, QStringList() << f.name << (f.isPage() ? tr("Form") : f.opensAs == QLatin1String("dialog") ? tr("Dialog") : tr("Window")));
        fi->setData(0, Qt::UserRole, f.name);
        fi->setIcon(0, Icons::get(QStringLiteral("form")));
        QFont fnt = fi->font(0);
        fnt.setBold(true);
        fi->setFont(0, fnt);
        for (int i = f.widgets.size() - 1; i >= 0; --i) {
            const WidgetItem &w = f.widgets.at(i);
            const WidgetType *t = WidgetRegistry::instance().type(w.type);
            QTreeWidgetItem *wi = new QTreeWidgetItem(fi, QStringList() << w.name << (t ? t->displayName : w.type));
            wi->setData(0, Qt::UserRole, f.name);
            wi->setData(1, Qt::UserRole, w.id);
            if (t) wi->setIcon(0, WidgetRegistry::icon(*t));
            if (cur && cur->formName() == f.name && cur->selection().contains(w.id)) wi->setSelected(true);
        }
        fi->setExpanded(true);
    }
    m_objects->blockSignals(false);
}

void MainWindow::updateCompletions()
{
    QStringList names = m_project.widgetNames();
    foreach (const FormModel &f, m_project.forms) names << f.name;
    if (m_db->isOpen()) names << m_db->tables();
    m_code->setCompletionNames(names);
    QMap<QString, QString> types;
    QStringList forms;
    foreach (const FormModel &f, m_project.forms) {
        forms << f.name;
        foreach (const WidgetItem &w, f.widgets) types.insert(w.name, w.type);
    }
    m_code->setCodeContext(types, forms, m_db->isOpen() ? m_db->tables() : QStringList());
}

void MainWindow::onCanvasChanged()
{
    pushUndo();
    updateObjectTree();
    m_props->updateGeometryFields();
    if (DesignerCanvas *c = currentCanvas()) if (c->selection().isEmpty()) m_props->refresh();
    updateCompletions();
}

void MainWindow::onSelectionChanged()
{
    DesignerCanvas *c = currentCanvas();
    if (!c) { m_props->showItems(QString(), QStringList()); return; }
    m_props->showItems(c->formName(), c->selection());
    // mirror the selection in the object tree
    m_objects->blockSignals(true);
    for (int i = 0; i < m_objects->topLevelItemCount(); ++i) {
        QTreeWidgetItem *fi = m_objects->topLevelItem(i);
        fi->setSelected(c->selection().isEmpty() && fi->data(0, Qt::UserRole).toString() == c->formName());
        for (int j = 0; j < fi->childCount(); ++j) {
            QTreeWidgetItem *wi = fi->child(j);
            bool sel = fi->data(0, Qt::UserRole).toString() == c->formName() && c->selection().contains(wi->data(1, Qt::UserRole).toString());
            wi->setSelected(sel);
            if (sel) m_objects->scrollToItem(wi);
        }
    }
    m_objects->blockSignals(false);
    QList<WidgetItem *> sel = c->selectedItems();
    if (sel.size() == 1) statusBar()->showMessage(QStringLiteral("%1 (%2)  x=%3 y=%4  %5 x %6").arg(sel.first()->name, sel.first()->type)
                                                      .arg(sel.first()->geometry.x()).arg(sel.first()->geometry.y())
                                                      .arg(sel.first()->geometry.width()).arg(sel.first()->geometry.height()));
    updateActions();
}

void MainWindow::onObjectTreeSelection()
{
    QList<QTreeWidgetItem *> items = m_objects->selectedItems();
    if (items.isEmpty()) return;
    QString form = items.first()->data(0, Qt::UserRole).toString();
    showFormTab(form);
    DesignerCanvas *c = currentCanvas();
    if (!c) return;
    QStringList ids;
    foreach (QTreeWidgetItem *it, items) {
        QString id = it->data(1, Qt::UserRole).toString();
        if (!id.isEmpty() && it->data(0, Qt::UserRole).toString() == form) ids << id;
    }
    m_mainTabs->setCurrentIndex(0);
    c->setSelection(ids);
}

void MainWindow::updateActions()
{
    DesignerCanvas *c = currentCanvas();
    bool sel = c && !c->selection().isEmpty();
    foreach (QAction *a, m_selectionActions) a->setEnabled(sel);
    m_actPaste->setEnabled(c && DesignerCanvas::clipboardHasWidgets());
    m_actUndo->setEnabled(m_undoIndex > 0);
    m_actRedo->setEnabled(m_undoIndex >= 0 && m_undoIndex < m_undo.size() - 1);
}

// ---------------------------------------------------------------- undo (designer + settings; code has its own undo)

QByteArray MainWindow::snapshot() const
{
    QJsonObject o = m_project.toJson();
    o.remove(QStringLiteral("scripts"));
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

void MainWindow::resetUndo()
{
    m_undo.clear();
    m_undo << snapshot();
    m_undoIndex = 0;
    updateActions();
}

void MainWindow::pushUndo()
{
    if (m_restoring) return;
    QByteArray s = snapshot();
    if (m_undoIndex >= 0 && m_undoIndex < m_undo.size() && m_undo.at(m_undoIndex) == s) return;
    while (m_undo.size() > m_undoIndex + 1) m_undo.removeLast();
    m_undo << s;
    if (m_undo.size() > 200) m_undo.removeFirst();
    m_undoIndex = m_undo.size() - 1;
    setDirty(true);
    stopScratch();
    updateActions();
    refreshLayoutCode();
}

void MainWindow::restore(const QByteArray &state)
{
    m_code->commit();
    QJsonObject o = QJsonDocument::fromJson(state).object();
    Project p = Project::fromJson(o);
    p.scripts = m_project.scripts;
    p.filePath = m_project.filePath;
    p.database = m_project.database;
    QString form = currentCanvas() ? currentCanvas()->formName() : QString();
    QStringList sel = currentCanvas() ? currentCanvas()->selection() : QStringList();
    m_restoring = true;
    m_project = p;
    rebuildFormTabs();
    showFormTab(form);
    if (DesignerCanvas *c = currentCanvas()) c->setSelection(sel);
    updateObjectTree();
    m_restoring = false;
    onSelectionChanged();
    setDirty(true);
    stopScratch();
    updateActions();
    refreshLayoutCode(true);
}

// ---------------------------------------------------------------- two-way layout code

void MainWindow::refreshLayoutCode(bool force)
{
    DesignerCanvas *c = currentCanvas();
    const FormModel *f = c ? m_project.form(c->formName()) : 0;
    if (!f) { m_layout->showForm(QString(), QString()); return; }
    if (m_layoutApplying) { m_layout->setPending(false); return; }   // keep the user's own code text
    if (!force && m_layout->hasPendingEdits() && m_layout->formName() == f->name) return;
    m_layout->showForm(f->name, FormCode::generate(*f));
}

bool MainWindow::applyLayoutCode()
{
    QString formName = m_layout->formName();
    int idx = -1;
    for (int i = 0; i < m_project.forms.size(); ++i) if (m_project.forms.at(i).name == formName) idx = i;
    if (idx < 0) return false;
    FormModel f = m_project.forms.at(idx);
    QString err;
    int line = 0;
    if (!FormCode::apply(m_layout->code(), f, &err, &line)) {
        m_layout->showError(err, line);
        appendOutput(tr("Layout code of %1: %2").arg(formName, line > 0 ? tr("line %1: %2").arg(line).arg(err) : err), true);
        return false;
    }
    QStringList sel = currentCanvas() ? currentCanvas()->selection() : QStringList();
    m_project.forms[idx] = f;
    m_restoring = true;
    rebuildFormTabs();
    showFormTab(formName);
    if (DesignerCanvas *c = currentCanvas()) c->setSelection(sel);
    m_restoring = false;
    updateObjectTree();
    updateCompletions();
    onSelectionChanged();
    m_layoutApplying = true;
    pushUndo();
    m_layoutApplying = false;
    m_layout->setPending(false);
    statusBar()->showMessage(tr("Layout code applied to form %1: %2 widget(s)").arg(formName).arg(f.widgets.size()), 4000);
    return true;
}

bool MainWindow::applyPendingLayout()
{
    if (!m_layout->hasPendingEdits()) return true;
    if (applyLayoutCode()) return true;
    m_mainTabs->setCurrentWidget(m_designSplit);
    m_codeTabs->setCurrentWidget(m_layout);
    QMessageBox::warning(this, tr("Layout code"), tr("The layout code of form \"%1\" has an error and was not applied. "
                                                    "Fix it or press \"Reload from designer\".").arg(m_layout->formName()));
    return false;
}

void MainWindow::undo()
{
    if (m_undoIndex <= 0) return;
    --m_undoIndex;
    restore(m_undo.at(m_undoIndex));
}

void MainWindow::redo()
{
    if (m_undoIndex >= m_undo.size() - 1) return;
    ++m_undoIndex;
    restore(m_undo.at(m_undoIndex));
}

// ---------------------------------------------------------------- property edits

void MainWindow::renameInCode(const QString &oldName, const QString &newName)
{
    m_code->commit();
    int changed = 0;
    QRegExp re(QStringLiteral("\\b%1(?=(_[A-Za-z]+)?\\b)").arg(QRegExp::escape(oldName)));
    for (int i = 0; i < m_project.scripts.size(); ++i) {
        QString code = m_project.scripts[i].code;
        QString updated = code;
        updated.replace(re, newName);
        if (updated != code) { m_project.scripts[i].code = updated; ++changed; }
    }
    if (changed) {
        QString cur = m_code->currentModule();
        m_restoring = true;
        m_code->setProject(&m_project);
        m_code->selectModule(cur);
        m_restoring = false;
        appendOutput(tr("Renamed %1 to %2 in %3 script module(s).").arg(oldName, newName).arg(changed), false);
    }
}

void MainWindow::onWidgetPropertyChanged(const QString &key, const QVariant &value)
{
    DesignerCanvas *c = currentCanvas();
    if (!c) return;
    QList<WidgetItem *> sel = c->selectedItems();
    if (sel.isEmpty()) return;
    if (key == QLatin1String("name")) {
        QString n = value.toString().trimmed();
        WidgetItem *it = sel.first();
        if (n.isEmpty() || n == it->name) return;
        if (!QRegExp(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")).exactMatch(n)) { QMessageBox::warning(this, tr("Rename"), tr("Use letters, digits and _ only.")); m_props->refresh(); return; }
        foreach (const QString &other, m_project.widgetNames())
            if (other.compare(n, Qt::CaseInsensitive) == 0) { QMessageBox::warning(this, tr("Rename"), tr("\"%1\" is already used.").arg(n)); m_props->refresh(); return; }
        foreach (const FormModel &f, m_project.forms)
            if (f.name.compare(n, Qt::CaseInsensitive) == 0) { QMessageBox::warning(this, tr("Rename"), tr("\"%1\" is a form name.").arg(n)); m_props->refresh(); return; }
        QString old = it->name;
        // keep the default caption in sync when it was the old name
        if (it->props.value(QStringLiteral("text")).toString() == old) it->props.insert(QStringLiteral("text"), n);
        it->name = n;
        if (FormModel *own = c->form()) {
            if (own->acceptButton.compare(old, Qt::CaseInsensitive) == 0) own->acceptButton = n;
            if (own->cancelButton.compare(old, Qt::CaseInsensitive) == 0) own->cancelButton = n;
        }
        // widgets referring to the old name (search box target grid, QR scanner target)
        foreach (const FormModel &f, m_project.forms) Q_UNUSED(f);
        for (int fi = 0; fi < m_project.forms.size(); ++fi)
            for (int wi = 0; wi < m_project.forms[fi].widgets.size(); ++wi) {
                WidgetItem &w = m_project.forms[fi].widgets[wi];
                if (w.props.value(QStringLiteral("targetGrid")).toString() == old) w.props.insert(QStringLiteral("targetGrid"), n);
                if (w.props.value(QStringLiteral("target")).toString() == old) w.props.insert(QStringLiteral("target"), n);
            }
        renameInCode(old, n);
        c->refreshItem(it->id);
        pushUndo();
        updateObjectTree();
        updateCompletions();
        QTimer::singleShot(0, m_props, SLOT(refresh()));
        return;
    }
    foreach (WidgetItem *it, sel) {
        QRect g = it->geometry;
        if (key == QLatin1String("x")) g.moveLeft(value.toInt());
        else if (key == QLatin1String("y")) g.moveTop(value.toInt());
        else if (key == QLatin1String("width")) g.setWidth(qMax(4, value.toInt()));
        else if (key == QLatin1String("height")) g.setHeight(qMax(4, value.toInt()));
        else it->props.insert(key, value);
        it->geometry = g;
        c->refreshItem(it->id);
    }
    pushUndo();
    if (key == QLatin1String("bindTable") || key == QLatin1String("action")) QTimer::singleShot(0, m_props, SLOT(refresh()));
}

void MainWindow::onFormPropertyChanged(const QString &key, const QVariant &value)
{
    DesignerCanvas *c = currentCanvas();
    if (!c) return;
    FormModel *f = c->form();
    if (!f) return;
    if (key == QLatin1String("name")) {
        QString n = value.toString().trimmed();
        if (n.isEmpty() || n == f->name) return;
        bool clash = !QRegExp(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")).exactMatch(n);
        foreach (const FormModel &o, m_project.forms) if (o.name.compare(n, Qt::CaseInsensitive) == 0) clash = true;
        foreach (const QString &w, m_project.widgetNames()) if (w.compare(n, Qt::CaseInsensitive) == 0) clash = true;
        if (clash) { QMessageBox::warning(this, tr("Rename form"), tr("\"%1\" is not a valid, unused name.").arg(n)); m_props->refresh(); return; }
        QString old = f->name;
        f->name = n;
        if (m_project.startForm == old) m_project.startForm = n;
        if (m_project.loginForm == old) m_project.loginForm = n;
        // buttons that show the form
        for (int fi = 0; fi < m_project.forms.size(); ++fi)
            for (int wi = 0; wi < m_project.forms[fi].widgets.size(); ++wi) {
                QVariantMap &props = m_project.forms[fi].widgets[wi].props;
                if (props.value(QStringLiteral("action")).toString() == QLatin1String("showForm") &&
                    props.value(QStringLiteral("actionArg")).toString().compare(old, Qt::CaseInsensitive) == 0) props.insert(QStringLiteral("actionArg"), n);
            }
        c->setFormName(n);
        m_formTabs->setTabText(m_formTabs->currentIndex(), n);
        renameInCode(old, n);
        QTimer::singleShot(0, m_props, SLOT(refresh()));
    } else if (key == QLatin1String("title")) f->title = value.toString();
    else if (key == QLatin1String("width")) f->width = qMax(100, value.toInt());
    else if (key == QLatin1String("height")) f->height = qMax(100, value.toInt());
    else if (key == QLatin1String("background")) f->background = value.toString();
    else if (key == QLatin1String("opensAs")) {
        f->opensAs = FormModel::openMode(value.toString());
        if (!f->isPage() && m_project.firstPage() == f->name)
            appendOutput(tr("%1 is the only page or the start form, so it still opens in the main window.").arg(f->name), false);
        QTimer::singleShot(0, m_props, SLOT(refresh()));       // the window properties come and go
    } else if (key == QLatin1String("resizable")) f->resizable = value.toBool();
    else if (key == QLatin1String("acceptButton")) f->acceptButton = value.toString();
    else if (key == QLatin1String("cancelButton")) f->cancelButton = value.toString();
    else if (key == QLatin1String("icon")) f->icon = value.toString();
    else if (key == QLatin1String("menuGroup")) f->menuGroup = value.toString().trimmed();
    else if (key == QLatin1String("inMenu")) f->inMenu = value.toString() == QLatin1String("auto") ? QString() : value.toString();
    else if (key == QLatin1String("roles")) {
        QStringList r;
        foreach (const QString &x, value.toString().split(QLatin1Char(','))) if (!x.trimmed().isEmpty()) r << x.trimmed().toLower();
        f->roles = r.join(QStringLiteral(", "));
    }
    c->syncGeometry();
    pushUndo();
    updateObjectTree();
}

void MainWindow::addFormOfKind(const QString &opensAs)
{
    QDialog d(this);
    d.setWindowTitle(tr("Add form"));
    QFormLayout *l = new QFormLayout(&d);
    QLineEdit *edit = new QLineEdit(&d);
    edit->setObjectName(QStringLiteral("formName"));
    QComboBox *kind = new QComboBox(&d);
    kind->setObjectName(QStringLiteral("formKind"));
    kind->addItem(tr("Page: shown in the main window"), QStringLiteral("page"));
    kind->addItem(tr("Pop-up dialog: with OK and Cancel, the app waits for it"), QStringLiteral("dialog"));
    kind->addItem(tr("Window: stays open next to the main window"), QStringLiteral("window"));
    kind->setCurrentIndex(qMax(0, kind->findData(opensAs)));
    auto suggest = [this](const QString &k) {
        return m_project.uniqueFormName(k == QLatin1String("dialog") ? QStringLiteral("Dialog") : k == QLatin1String("window") ? QStringLiteral("Window") : QStringLiteral("Form"));
    };
    edit->setText(suggest(kind->currentData().toString()));
    edit->selectAll();
    connect(kind, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), &d, [edit, kind, suggest](int) {
        if (!edit->isModified()) edit->setText(suggest(kind->currentData().toString()));
    });
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, SIGNAL(accepted()), &d, SLOT(accept()));
    connect(bb, SIGNAL(rejected()), &d, SLOT(reject()));
    l->addRow(tr("Form name"), edit);
    l->addRow(tr("Opens as"), kind);
    l->addRow(bb);
    if (d.exec() != QDialog::Accepted) return;
    const QString name = edit->text().trimmed();
    if (name.isEmpty()) return;
    bool clash = !QRegExp(QStringLiteral("[A-Za-z_][A-Za-z0-9_]*")).exactMatch(name);
    foreach (const FormModel &o, m_project.forms) if (o.name.compare(name, Qt::CaseInsensitive) == 0) clash = true;
    foreach (const QString &w, m_project.widgetNames()) if (w.compare(name, Qt::CaseInsensitive) == 0) clash = true;
    if (clash) { QMessageBox::warning(this, tr("Add form"), tr("\"%1\" is not a valid, unused name.").arg(name)); return; }
    FormModel f;
    f.name = name;
    f.title = name;
    f.opensAs = kind->currentData().toString();
    if (f.isPage()) {
        if (!m_project.forms.isEmpty()) { f.width = m_project.forms.first().width; f.height = m_project.forms.first().height; }
    } else {
        f.width = f.opensAs == QLatin1String("dialog") ? 440 : 640;
        f.height = f.opensAs == QLatin1String("dialog") ? 280 : 420;
    }
    if (f.opensAs == QLatin1String("dialog")) {
        // ready to use: OK (Enter) returns "ok" to app.openDialog, Cancel (Esc) returns nothing
        const QStringList used = m_project.widgetNames();
        const char *def[][3] = { { "OK", "primary", "ok" }, { "Cancel", "outline", "" } };
        for (int i = 0; i < 2; ++i) {
            WidgetItem w;
            w.id = Project::newId();
            w.type = QStringLiteral("Button");
            w.name = QStringLiteral("btn") + name + QString::fromLatin1(def[i][0]);
            for (int n = 2; used.contains(w.name, Qt::CaseInsensitive); ++n) w.name = QStringLiteral("btn%1%2%3").arg(name, QString::fromLatin1(def[i][0])).arg(n);
            w.geometry = QRect(f.width - 112 * (2 - i) - 12, f.height - 48, 104, 32);
            w.props.insert(QStringLiteral("text"), i ? tr("Cancel") : tr("OK"));
            w.props.insert(QStringLiteral("variant"), QString::fromLatin1(def[i][1]));
            w.props.insert(QStringLiteral("action"), QStringLiteral("closeForm"));
            w.props.insert(QStringLiteral("actionArg"), QString::fromLatin1(def[i][2]));
            (i ? f.cancelButton : f.acceptButton) = w.name;
            f.widgets << w;
        }
    }
    m_project.forms << f;
    rebuildFormTabs();
    m_formTabs->setCurrentIndex(m_formTabs->count() - 1);
    m_mainTabs->setCurrentIndex(0);
    pushUndo();
    updateObjectTree();
}

void MainWindow::removeForm()
{
    DesignerCanvas *c = currentCanvas();
    if (!c) return;
    if (m_project.forms.size() <= 1) { QMessageBox::information(this, tr("Remove form"), tr("An app needs at least one form.")); return; }
    if (QMessageBox::question(this, tr("Remove form"), tr("Remove form \"%1\" and all its widgets?").arg(c->formName())) != QMessageBox::Yes) return;
    for (int i = 0; i < m_project.forms.size(); ++i)
        if (m_project.forms.at(i).name == c->formName()) { m_project.forms.removeAt(i); break; }
    if (m_project.form(m_project.startForm) == 0) m_project.startForm = m_project.forms.first().name;
    rebuildFormTabs();
    pushUndo();
    updateObjectTree();
}

void MainWindow::projectSettings()
{
    QDialog d(this);
    d.setWindowTitle(tr("Project settings"));
    QFormLayout *f = new QFormLayout(&d);
    QLineEdit *name = new QLineEdit(m_project.name, &d);
    QLineEdit *version = new QLineEdit(m_project.version, &d);
    QLineEdit *author = new QLineEdit(m_project.author, &d);
    QComboBox *start = new QComboBox(&d);
    foreach (const FormModel &fm, m_project.forms) start->addItem(fm.name);
    start->setCurrentIndex(qMax(0, start->findText(m_project.startForm)));
    QComboBox *nav = new QComboBox(&d);
    nav->setObjectName(QStringLiteral("navigation"));
    nav->addItem(tr("Tabs"), QStringLiteral("tabs"));
    nav->addItem(tr("Sidebar at the left"), QStringLiteral("sidebar"));
    nav->addItem(tr("Menu at the top, with drop-down menus"), QStringLiteral("menu"));
    nav->addItem(tr("None (only the app's own buttons and code)"), QStringLiteral("none"));
    nav->setCurrentIndex(qMax(0, nav->findData(m_project.navigation)));
    nav->setToolTip(tr("Shared by every page. The icon, the group and the place of a page are in the form's properties."));
    QCheckBox *history = new QCheckBox(tr("Back and Forward buttons, like a web browser"), &d);
    history->setChecked(m_project.historyButtons);
    QLineEdit *navColor = new QLineEdit(m_project.navigationColor, &d);
    navColor->setPlaceholderText(tr("#2563EB; empty = the colour of the theme"));
    QCheckBox *stretchForms = new QCheckBox(tr("Stretch the forms to fill larger windows"), &d);
    stretchForms->setChecked(m_project.stretchForms);
    QCheckBox *console = new QCheckBox(tr("Show the output console at run time"), &d);
    console->setChecked(m_project.showConsole);
    QCheckBox *ai = new QCheckBox(tr("Add an \"AI Assistant\" menu to the app (not needed when a form has an AI Assistant widget)"), &d);
    ai->setChecked(m_project.aiAssistant);
    // sign-in
    QGroupBox *login = new QGroupBox(tr("Sign-in"), &d);
    QFormLayout *lf = new QFormLayout(login);
    QCheckBox *loginReq = new QCheckBox(tr("Require sign-in: only the login form can be seen until someone signs in"), login);
    loginReq->setChecked(m_project.loginRequired);
    QComboBox *loginForm = new QComboBox(login);
    loginForm->addItem(tr("(built-in sign-in screen)"), QString());
    foreach (const FormModel &fm, m_project.forms) loginForm->addItem(fm.name, fm.name);
    loginForm->setCurrentIndex(qMax(0, loginForm->findData(m_project.loginForm)));
    QSpinBox *minLen = new QSpinBox(login);
    minLen->setRange(4, 64);
    minLen->setValue(m_project.minPasswordLength);
    minLen->setSuffix(tr(" characters"));
    QCheckBox *signUp = new QCheckBox(tr("People may create their own account on the login screen"), login);
    signUp->setChecked(m_project.allowSignUp);
    QLineEdit *signUpRole = new QLineEdit(m_project.signUpRole, login);
    QSpinBox *idle = new QSpinBox(login);
    idle->setRange(0, 1440);
    idle->setValue(m_project.autoSignOutMinutes);
    idle->setSpecialValueText(tr("never"));
    idle->setSuffix(tr(" minutes without activity"));
    QPushButton *usersBtn = new QPushButton(tr("Users..."), login);
    connect(usersBtn, &QPushButton::clicked, this, &MainWindow::manageUsers);
    lf->addRow(QString(), loginReq);
    lf->addRow(tr("Login form"), loginForm);
    lf->addRow(tr("Minimum password length"), minLen);
    lf->addRow(QString(), signUp);
    lf->addRow(tr("Role of new sign-ups"), signUpRole);
    lf->addRow(tr("Sign out after"), idle);
    lf->addRow(tr("Accounts"), usersBtn);
    QLabel *db = new QLabel(QDir::toNativeSeparators(m_db->path()), &d);
    db->setTextInteractionFlags(Qt::TextSelectableByMouse);
    db->setWordWrap(true);
    f->addRow(tr("App name"), name);
    f->addRow(tr("Version"), version);
    f->addRow(tr("Author"), author);
    f->addRow(tr("Start form"), start);
    f->addRow(tr("Navigation"), nav);
    f->addRow(QString(), history);
    f->addRow(tr("Navigation colour"), navColor);
    f->addRow(QString(), stretchForms);
    f->addRow(QString(), console);
    f->addRow(QString(), ai);
    f->addRow(login);
    f->addRow(tr("Database"), db);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, SIGNAL(accepted()), &d, SLOT(accept()));
    connect(bb, SIGNAL(rejected()), &d, SLOT(reject()));
    f->addRow(bb);
    d.resize(480, d.sizeHint().height());
    if (d.exec() != QDialog::Accepted) return;
    m_project.name = name->text().trimmed().isEmpty() ? m_project.name : name->text().trimmed();
    m_project.version = version->text().trimmed();
    m_project.author = author->text().trimmed();
    m_project.startForm = start->currentText();
    m_project.navigation = nav->currentData().toString();
    m_project.historyButtons = history->isChecked();
    m_project.navigationColor = QColor(navColor->text().trimmed()).isValid() ? navColor->text().trimmed() : QString();
    m_project.stretchForms = stretchForms->isChecked();
    m_project.showConsole = console->isChecked();
    m_project.aiAssistant = ai->isChecked();
    m_project.loginRequired = loginReq->isChecked();
    m_project.loginForm = loginForm->currentData().toString();
    m_project.minPasswordLength = minLen->value();
    m_project.allowSignUp = signUp->isChecked();
    m_project.signUpRole = signUpRole->text().trimmed().toLower() == QLatin1String("admin") ? QStringLiteral("user")
                         : (signUpRole->text().trimmed().isEmpty() ? QStringLiteral("user") : signUpRole->text().trimmed().toLower());
    m_project.autoSignOutMinutes = idle->value();
    pushUndo();
    setDirty(true);
}

void MainWindow::manageUsers()
{
    if (!m_db || !m_db->isOpen()) return;
    QDialog d(this);
    d.setWindowTitle(tr("Users and sign-in"));
    QVBoxLayout *l = new QVBoxLayout(&d);
    QLabel *info = new QLabel(tr("These accounts are stored in the app's database and go into the exported program. "
                                 "Passwords are kept only as salted PBKDF2-SHA256 hashes. %1")
                                  .arg(m_project.loginRequired ? tr("Sign-in is required (Project settings).")
                                                               : tr("Sign-in is off: turn it on in Project settings or with Form > Add login screen.")), &d);
    info->setWordWrap(true);
    l->addWidget(info);
    UserManagerWidget *um = new UserManagerWidget(&d);
    um->setRoles(m_project.roles());
    Auth::User designer;
    designer.name = QStringLiteral("(designer)");
    designer.role = QStringLiteral("admin");
    um->setContext(m_db, [designer]() { return designer; }, m_project.minPasswordLength);
    l->addWidget(um, 1);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    l->addWidget(bb);
    d.resize(780, 480);
    d.exec();
}

QString MainWindow::addLoginScreen(bool askForAdmin, const QString &adminUser, const QString &adminPassword)
{
    if (!applyPendingLayout()) return QString();
    // an app that already has a login form: turn sign-in on and show it
    foreach (const FormModel &f, m_project.forms)
        foreach (const WidgetItem &w, f.widgets)
            if (w.type == QLatin1String("LoginPanel")) {
                m_project.loginRequired = true;
                m_project.loginForm = f.name;
                showFormTab(f.name);
                pushUndo();
                setDirty(true);
                appendOutput(tr("Sign-in is required; the login form is %1.").arg(f.name), false);
                return f.name;
            }
    FormModel f;
    f.name = m_project.form(QStringLiteral("Login")) || m_project.findWidgetByName(QStringLiteral("Login"))
                 ? m_project.uniqueFormName(QStringLiteral("Login")) : QStringLiteral("Login");
    f.title = tr("Sign in");
    const FormModel *start = 0;
    for (int i = 0; i < m_project.forms.size(); ++i) if (m_project.forms.at(i).name == m_project.startForm) start = &m_project.forms.at(i);
    if (!start && !m_project.forms.isEmpty()) start = &m_project.forms.first();
    if (start) { f.width = start->width; f.height = start->height; }
    f.background = QStringLiteral("#EEF2F7");
    const WidgetType *wt = WidgetRegistry::instance().type(QStringLiteral("LoginPanel"));
    WidgetItem panel;
    panel.id = Project::newId();
    panel.type = QStringLiteral("LoginPanel");
    panel.name = m_project.uniqueWidgetName(QStringLiteral("LoginPanel"));
    panel.props = wt ? wt->defaults() : QVariantMap();
    panel.props[QStringLiteral("title")] = m_project.name;
    panel.props[QStringLiteral("subtitle")] = tr("Sign in to continue.");
    QSize sz = wt ? wt->defaultSize : QSize(380, 430);
    if (Auth::keysSupported()) {
        panel.props[QStringLiteral("faceSignIn")] = true;
        panel.props[QStringLiteral("fingerprintSignIn")] = true;
        sz.setHeight(qMin(500, f.height - 16));
    }
    panel.geometry = QRect(qMax(8, (f.width - sz.width()) / 2), qMax(8, (f.height - sz.height()) / 2 - 10), sz.width(), sz.height());
    f.widgets << panel;
    WidgetItem foot;
    foot.id = Project::newId();
    foot.type = QStringLiteral("Label");
    foot.name = m_project.uniqueWidgetName(QStringLiteral("Label"));
    if (const WidgetType *lt = WidgetRegistry::instance().type(foot.type)) foot.props = lt->defaults();
    foot.props[QStringLiteral("text")] = tr("Protected app: your password is never stored, only a salted hash of it.");
    foot.props[QStringLiteral("alignment")] = QStringLiteral("center");
    foot.props[QStringLiteral("textColor")] = QStringLiteral("#64748B");
    foot.geometry = QRect(panel.geometry.x() - 40, panel.geometry.bottom() + 14, sz.width() + 80, 22);
    f.widgets << foot;
    m_project.forms << f;
    m_project.loginRequired = true;
    m_project.loginForm = f.name;
    rebuildFormTabs();
    showFormTab(f.name);
    pushUndo();
    setDirty(true);
    updateObjectTree();
    appendOutput(tr("Added the login form %1 and turned on \"Require sign-in\". Roles per form: the form's \"roles\" property. "
                    "Add a User Menu widget to a form so people can sign out.").arg(f.name), false);
    if (Auth::keysSupported())
        appendOutput(tr("People can also sign in with their face (webcam) or fingerprint (Windows Hello): they set it up after their first sign-in. "
                        "Turn it off with the login panel's faceSignIn and fingerprintSignIn properties."), false);

    // the first administrator
    Auth::UserStore store(m_db);
    store.ensure();
    if (store.count() == 0) {
        QString err;
        if (!adminUser.isEmpty()) {
            if (!store.addUser(adminUser, adminPassword, QStringLiteral("admin"), QString(), m_project.minPasswordLength, &err)) appendOutput(err, true);
        } else if (askForAdmin) {
            QDialog d(this);
            d.setWindowTitle(tr("Create the administrator account"));
            QFormLayout *fl = new QFormLayout(&d);
            QLabel *why = new QLabel(tr("The administrator signs in first and can add the other users (Data > Users and sign-in, or a User Manager widget). "
                                        "If you skip this, the first person who starts the app creates it."), &d);
            why->setWordWrap(true);
            fl->addRow(why);
            QLineEdit *u = new QLineEdit(QStringLiteral("admin"), &d), *full = new QLineEdit(&d), *p1 = new QLineEdit(&d), *p2 = new QLineEdit(&d);
            p1->setEchoMode(QLineEdit::Password);
            p2->setEchoMode(QLineEdit::Password);
            fl->addRow(tr("User name"), u);
            fl->addRow(tr("Full name"), full);
            fl->addRow(tr("Password"), p1);
            fl->addRow(tr("Repeat password"), p2);
            QLabel *e = new QLabel(&d);
            e->setStyleSheet(QStringLiteral("color:#B91C1C"));
            e->setWordWrap(true);
            fl->addRow(e);
            QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
            bb->button(QDialogButtonBox::Cancel)->setText(tr("Skip"));
            fl->addRow(bb);
            connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
            connect(bb, &QDialogButtonBox::accepted, &d, [&]() {
                if (p1->text() != p2->text()) { e->setText(tr("The two passwords are not the same.")); return; }
                QString er;
                if (!store.addUser(u->text(), p1->text(), QStringLiteral("admin"), full->text(), m_project.minPasswordLength, &er)) { e->setText(er); return; }
                d.accept();
            });
            if (d.exec() == QDialog::Accepted) appendOutput(tr("Created the administrator account %1.").arg(u->text().trimmed()), false);
        }
    }
    return f.name;
}

void MainWindow::editHandler(const QString &widget, const QString &event)
{
    // a button that runs a macro: double-click opens the macro's code
    const WidgetItem *wi = m_project.findWidgetByName(widget);
    if (wi && event == QLatin1String("clicked") && wi->prop("action").toString() == QLatin1String("runMacro")
        && !wi->prop("actionArg").toString().isEmpty()) {
        showMacroCode(QString(), wi->prop("actionArg").toString());
        return;
    }
    m_mainTabs->setCurrentIndex(0);
    QList<int> sizes = m_designSplit->sizes();
    if (sizes.size() == 2 && sizes.at(1) < 120) m_designSplit->setSizes(QList<int>() << 3 * (sizes.at(0) + sizes.at(1)) / 5 << 2 * (sizes.at(0) + sizes.at(1)) / 5);
    m_code->insertHandler(widget, event);
    setDirty(true);
}

// ---------------------------------------------------------------- data

void MainWindow::importExcel()
{
    m_mainTabs->setCurrentWidget(m_data);
    m_data->importExcel();
}

void MainWindow::onDataChanged()
{
    for (int i = 0; i < m_formTabs->count(); ++i)
        if (DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i))) c->refreshData();
    updateCompletions();
    m_props->refresh();
    emit m_db->dataChanged(QString());
}

// ---------------------------------------------------------------- run, check, immediate

void MainWindow::appendOutput(const QString &text, bool isError)
{
    QString line = QStringLiteral("[%1] %2").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), text);
    if (isError) m_output->appendHtml(QStringLiteral("<span style='color:%1'>%2</span>").arg(Theme::hex(QStringLiteral("danger")), line.toHtmlEscaped().replace('\n', QStringLiteral("<br>"))));
    else m_output->appendPlainText(line);
    if (isError) if (QDockWidget *d = qobject_cast<QDockWidget *>(m_output->parentWidget())) d->raise();
}

bool MainWindow::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_output->viewport() && e->type() == QEvent::MouseButtonDblClick) {
        QString line = m_output->textCursor().block().text();
        QRegExp re(QStringLiteral("\\[([^\\]]+)\\].*line (\\d+)"));
        int idx = line.indexOf(QRegExp(QStringLiteral("\\]\\s")));
        QString rest = idx >= 0 ? line.mid(idx + 2) : line;   // drop the time stamp
        if (re.indexIn(rest) >= 0) {
            QString module = re.cap(1);
            foreach (const ScriptModule &m, m_project.scripts)
                if (m.name.compare(module, Qt::CaseInsensitive) == 0) {
                    m_mainTabs->setCurrentIndex(0);
                    m_code->showError(m.name, re.cap(2).toInt());
                    return true;
                }
        }
    }
    return QMainWindow::eventFilter(o, e);
}

RuntimeWindow *MainWindow::runApp()
{
    if (!applyPendingLayout()) return 0;
    m_code->commit();
    if (m_running) { m_running->close(); m_running = 0; }
    stopScratch();
    Project p = m_project;
    p.setDatabasePath(m_db->path());
    AppRuntime *rt = new AppRuntime(p);
    connect(rt, SIGNAL(output(QString,bool)), this, SLOT(appendOutput(QString,bool)));
    appendOutput(tr("Running %1 ...").arg(p.name), false);
    QString err;
    if (!rt->start(&err)) {
        appendOutput(tr("Could not start the app: %1").arg(err), true);
        delete rt;
        return 0;
    }
    RuntimeWindow *w = new RuntimeWindow(rt);
    w->setWindowIcon(windowIcon());
    m_running = w;
    connect(w, &QObject::destroyed, this, [this]() {
        appendOutput(tr("App closed."), false);
        m_data->refresh();
        for (int i = 0; i < m_formTabs->count(); ++i)
            if (DesignerCanvas *c = qobject_cast<DesignerCanvas *>(m_formTabs->widget(i))) c->refreshData();
    });
    w->show();
    w->raise();
    w->activateWindow();
    return w;
}

bool MainWindow::checkScripts()
{
    m_code->commit();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    Project p = m_project;
    p.setDatabasePath(m_db->path());
    AppRuntime rt(p);
    rt.setHeadless(true);
    QString err;
    QStringList errors;
    bool ok = rt.start(&err, QString(), false);
    if (ok) ok = rt.scripts()->load(p.scripts, &errors);
    QStringList handlers = ok || !errors.isEmpty() ? rt.scripts()->handlerNames() : QStringList();
    // handlers whose widget does not exist are probably typos
    QStringList known = p.widgetNames();
    foreach (const FormModel &f, p.forms) known << f.name;
    known << QStringLiteral("app");
    QStringList unknown;
    foreach (const QString &h, handlers) {
        QString w = h.section('_', 0, 0);
        bool found = false;
        foreach (const QString &k, known) if (k.compare(w, Qt::CaseInsensitive) == 0) found = true;
        if (!found) unknown << h;
    }
    rt.stop();
    QApplication::restoreOverrideCursor();
    if (!err.isEmpty()) appendOutput(err, true);
    foreach (const QString &e, errors) appendOutput(e, true);
    if (!unknown.isEmpty()) appendOutput(tr("Note: these functions look like handlers of widgets that do not exist: %1").arg(unknown.join(QStringLiteral(", "))), false);
    if (ok && errors.isEmpty()) appendOutput(tr("Check passed: %1 module(s), %2 event handler(s): %3").arg(p.scripts.size()).arg(handlers.size())
                                                 .arg(handlers.join(QStringLiteral(", "))), false);
    else if (!errors.isEmpty()) {
        QRegExp re(QStringLiteral("^\\[([^\\]]+)\\].*line (\\d+)"));
        if (re.indexIn(errors.first()) >= 0) m_code->showError(re.cap(1), re.cap(2).toInt());
    }
    return ok && errors.isEmpty();
}

void MainWindow::stopScratch()
{
    if (m_scratch) { m_scratch->stop(); delete m_scratch; m_scratch = 0; }
}

void MainWindow::runImmediate()
{
    QString code = m_immediate->text().trimmed();
    if (code.isEmpty()) return;
    QString lang = m_immLang->currentData().toString();
    AppRuntime *rt = m_running ? m_running->runtime() : 0;
    if (!rt) {
        if (!m_scratch) {
            m_code->commit();
            Project p = m_project;
            p.setDatabasePath(m_db->path());
            m_scratch = new AppRuntime(p);
            connect(m_scratch, SIGNAL(output(QString,bool)), this, SLOT(appendOutput(QString,bool)));
            QString err;
            if (!m_scratch->start(&err)) { appendOutput(err, true); delete m_scratch; m_scratch = 0; return; }
            appendOutput(tr("(Immediate: using a background instance of the app. Press F5 to evaluate against the visible app.)"), false);
        }
        rt = m_scratch;
    }
    appendOutput(QStringLiteral("> ") + code, false);
    bool ok = true;
    QString result = rt->scripts()->evaluate(code, lang, &ok);
    if (!result.isEmpty() && result != QLatin1String("undefined")) appendOutput(result, !ok);
    m_immediate->selectAll();
}

void MainWindow::exportExe()
{
    m_code->commit();
    if (!checkScripts() && QMessageBox::question(this, tr("Export"), tr("The scripts have errors (see Output). Export anyway?")) != QMessageBox::Yes) return;
    Project p = m_project;
    p.setDatabasePath(m_db->path());
    ExportExeDialog d(p, m_db->path(), this);
    d.exec();
}

// ---------------------------------------------------------------- help

static QString helpCss()
{
    return Theme::html(QStringLiteral("<style>body{font-family:'Segoe UI',sans-serif;font-size:10pt;color:@@text@@} h1{color:@@accent@@} h2{color:@@text@@;border-bottom:1px solid @@border@@}"
                          "code,pre{background:@@surface2@@;font-family:Consolas,monospace} td,th{padding:3px 8px;border-bottom:1px solid @@border@@} th{background:@@surface2@@;text-align:left}"
                          "a{color:@@link@@}</style>"));
}

static void showHtml(QWidget *parent, const QString &title, const QString &html)
{
    QDialog *d = new QDialog(parent);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(title);
    d->resize(860, 680);
    QVBoxLayout *l = new QVBoxLayout(d);
    QTextBrowser *b = new QTextBrowser(d);
    b->setHtml(helpCss() + html);
    l->addWidget(b);
    QDialogButtonBox *bb = new QDialogButtonBox(QDialogButtonBox::Close, d);
    QObject::connect(bb, SIGNAL(rejected()), d, SLOT(close()));
    l->addWidget(bb);
    d->show();
}

void MainWindow::showQuickStart()
{
    showHtml(this, tr("Quick start"), tr(
        "<h1>Build an Excel management app in 5 steps</h1>"
        "<ol>"
        "<li><b>Import your workbooks</b> (Ctrl+I). Every ticked sheet becomes a SQLite table. Title rows above the header are skipped "
        "automatically, column names are cleaned up and types (number, date, text) are detected. Use <i>Append</i> to merge monthly files.</li>"
        "<li><b>Design the screen</b>: drag widgets from the <i>Widgets</i> panel onto the form. Move with the mouse or arrow keys, "
        "resize with the handles, align with the right-click menu. Set properties on the right: e.g. a <i>Data Grid</i>'s <code>bindTable</code>, "
        "a <i>KPI Card</i>'s <code>bindQuery</code> (<code>SELECT SUM(Amount) FROM Sales</code>), a <i>Chart</i>'s query.</li>"
        "<li><b>Write code</b> in the code panel in JavaScript, Python, VBA, C#, Java, C++ or R. Double-click a widget to create its "
        "event handler; use <i>Code blocks</i> for ready-made Excel, database, chart and report code.</li>"
        "<li><b>Run</b> (F5). Widgets stay synchronized with the database: editing a grid updates bound text boxes, KPI cards and charts. "
        "Use <i>Check</i> to find script errors, and the <i>Immediate</i> window to try code.</li>"
        "<li><b>Export</b> the app as an executable (Ctrl+E). It contains the forms, scripts and data and works offline.</li>"
        "</ol>"
        "<h2>Pop-up dialogs and several windows</h2><ol>"
        "<li><b>Form &gt; Add pop-up dialog</b> makes a form with OK and Cancel. Drag the fields onto it.</li>"
        "<li>On the page, add a button and set <code>action</code> to <i>showForm</i> and <code>actionArg</code> to the dialog. No code is needed.</li>"
        "<li>To use what was typed, open it from code in any language: <code>if (app.openDialog('Dialog1') == 'ok') { ... txtName.text ... }</code></li>"
        "</ol><p>Set a form's <code>opensAs</code> to <i>window</i> for a second window that stays open. "
        "<b>Project settings &gt; Navigation</b> gives the app a sidebar or a menu at the top, with Back and Forward, like a website.</p>"
        "<h2>Everything works offline</h2><p>No internet connection is used: Excel files are read and written by the builder itself "
        "(no Excel installation needed), data lives in a local SQLite file, Python modules use the local Python 3.</p>"
        "<h2>Keyboard</h2><table><tr><td>F5</td><td>Run app</td></tr><tr><td>Ctrl+Shift+B</td><td>Check scripts</td></tr>"
        "<tr><td>Arrows / Ctrl+Arrows</td><td>Move selection by grid / 1 px</td></tr><tr><td>Shift+Arrows</td><td>Resize selection</td></tr>"
        "<tr><td>Ctrl+C / V / D / Del</td><td>Copy / paste / duplicate / delete widgets</td></tr><tr><td>Alt+drag</td><td>Move without snapping</td></tr>"
        "<tr><td>Ctrl+Alt+R / Ctrl+Alt+M</td><td>Show or hide the rulers / measure distances on the form</td></tr>"
        "<tr><td>Drag from a ruler</td><td>Add a guide line that widgets snap to (Shift: on the ruler's ticks)</td></tr>"
        "<tr><td>Enter / double-click</td><td>Go to the widget's event handler</td></tr><tr><td>Ctrl+Space</td><td>Code completion</td></tr></table>"));
}

void MainWindow::showReference()
{
    showHtml(this, tr("Scripting reference"), tr(
        "<h1>Scripting reference</h1>"
        "<p>All languages see the same objects. Widgets are available by their name.</p>"
        "<h2>Event handlers</h2><p>Name a function <code>&lt;widget&gt;_&lt;event&gt;</code>: <code>btnSave_clicked</code>, "
        "<code>cboRegion_changed(value)</code>, <code>grid1_selected(row)</code>, <code>MainForm_load</code>, <code>app_start</code>. "
        "VB / .NET style names such as <code>btnSave_Click</code> work too.</p>"
        "<h2>app</h2><table><tr><td><code>print(...)</code>, <code>app.message(text)</code>, <code>app.confirm(text)</code>, <code>app.input(prompt, default)</code></td></tr>"
        "<tr><td><code>app.openFile(filter)</code>, <code>app.saveFile(filter, name)</code>, <code>app.showForm(name, data)</code>, <code>app.setStatus(text)</code>, <code>app.refresh()</code>, <code>app.quit()</code></td></tr></table>"
        "<h2>Pages, windows and dialogs</h2><p>The property <code>opensAs</code> of a form decides: <i>page</i> (in the main window), <i>window</i> (stays open next to it) or "
        "<i>dialog</i> (a pop-up; the app waits). All seven languages use the same calls.</p>"
        "<table><tr><td><code>app.openDialog(name, data)</code> opens a pop-up, waits and returns its result (nothing when cancelled); <code>app.openWindow(name, data)</code> opens a window and goes on</td></tr>"
        "<tr><td><code>app.closeForm(result)</code> closes the dialog or window whose code runs; <code>app.keepOpen()</code> stops it from closing</td></tr>"
        "<tr><td><code>CustomerDialog.show(data)</code>, <code>CustomerDialog.close(result)</code>, <code>CustomerDialog.title</code>: every form is an object too</td></tr>"
        "<tr><td>Events: <code>CustomerDialog_opened(data)</code>, <code>CustomerDialog_closing()</code>, <code>CustomerDialog_closed(result)</code></td></tr>"
        "<tr><td><code>app.goBack()</code>, <code>app.goForward()</code>, <code>app.canGoBack()</code>, <code>app.isOpen(name)</code>, <code>app.openForms()</code></td></tr></table>"
        "<p>Without code: a button's <code>action</code> can be <code>showForm</code>, <code>closeForm</code>, <code>back</code> or <code>forward</code>.</p>"
        "<h2>db (SQLite)</h2><table><tr><td><code>db.query(sql, [params])</code> rows as objects; <code>db.rows(sql)</code> rows as arrays; <code>db.scalar(sql)</code></td></tr>"
        "<tr><td><code>db.exec(sql, [params])</code>, <code>db.insert(table, {..})</code>, <code>db.update(table, {..}, where, [params])</code>, <code>db.remove(table, where, [params])</code></td></tr>"
        "<tr><td><code>db.tables()</code>, <code>db.columns(t)</code>, <code>db.count(t)</code>, <code>db.createTable(t, {col: type})</code>, <code>db.begin()/commit()/rollback()</code>, <code>db.current(t)</code></td></tr></table>"
        "<h2>excel</h2><table><tr><td><code>excel.sheets(path)</code>, <code>excel.read(path, sheet)</code>, <code>excel.readObjects(path, sheet)</code></td></tr>"
        "<tr><td><code>excel.importFile(path, {mode, sheets, prefix})</code>, <code>excel.importSheet(path, sheet, table)</code></td></tr>"
        "<tr><td><code>excel.exportTable(t, path)</code>, <code>excel.exportTables([..], path)</code>, <code>excel.exportQuery(sql, path, sheet)</code>, "
        "<code>excel.write(path, rows, sheet)</code>, <code>excel.writeSheets(path, {sheet: rows})</code>, <code>excel.exportSource(src, path)</code></td></tr></table>"
        "<h2>analysis</h2><table><tr><td><code>analysis.describe(t)</code>, <code>analysis.column(t, c)</code>, <code>analysis.recommendations(t)</code>, "
        "<code>analysis.insights(t)</code>, <code>analysis.correlation(t, a, b)</code>, <code>analysis.groupBy(t, group, value, func)</code>, <code>analysis.outliers(t, c)</code></td></tr></table>"
        "<h2>report</h2><table><tr><td><code>report.clear()</code>, <code>report.title(t)</code>, <code>report.heading(t)</code>, <code>report.text(t)</code>, "
        "<code>report.kpi(label, value)</code>, <code>report.table(sqlOrRows)</code>, <code>report.chart(sqlOrRows, type, title)</code>, "
        "<code>report.analysis(t)</code>, <code>report.overview()</code>, <code>report.show()</code>, <code>report.showIn(reportView)</code>, "
        "<code>report.saveHtml(path)</code>, <code>report.savePdf(path)</code></td></tr></table>"
        "<h2>Widgets</h2><table><tr><td><code>w.text</code>, <code>w.value</code>, <code>w.checked</code>, <code>w.enabled</code>, <code>w.visible</code>, "
        "<code>w.items</code>, <code>w.setItems([..])</code>, <code>w.addItem(x)</code>, <code>w.clear()</code></td></tr>"
        "<tr><td>Grids: <code>setTable(t)</code>, <code>setQuery(sql)</code>, <code>setFilter(where)</code>, <code>selectedRow()</code>, <code>rows()</code>, <code>refresh()</code>, <code>sortBy('Amount desc')</code>, <code>filterColumn('Amount', '> 100')</code>, <code>setColumn('Amount', {format: '$#,##0.00', total: 'sum'})</code>, <code>highlight('Amount > 1000 : green')</code>, <code>total('Amount')</code>, <code>addRow({...})</code>, <code>undo()</code>, <code>exportTo(path)</code></td></tr>"
        "<tr><td>Charts: <code>setData(rows)</code>, <code>setQuery(sql)</code>, <code>setChartType('pie')</code>; Timer: <code>start()</code>, <code>stop()</code></td></tr></table>"
        "<h2>Languages</h2><table><tr><th>Language</th><th>How it runs</th></tr>"
        "<tr><td>JavaScript</td><td>Natively (ECMAScript 5 on Qt 5.7, newer syntax on newer Qt).</td></tr>"
        "<tr><td>Python</td><td>Local Python 3 interpreter, any installed package can be imported.</td></tr>"
        "<tr><td>VBA</td><td>Translated: Sub/Function, Dim, If/ElseIf, For/For Each/Do/While, Select Case, With, MsgBox, Format, string functions, Collection, Dictionary, On Error GoTo / Resume Next.</td></tr>"
        "<tr><td>C#, Java, C++</td><td>Translated scripting subset: methods/functions, variables, loops, switch, try/catch, List/Dictionary/ArrayList/HashMap/vector/map, "
        "Console/System.out/cout. User-defined classes, generics/templates and pointers are not supported.</td></tr>"
        "<tr><td>R</td><td>Translated, no R installation needed: functions, vectors, lists, data frames, sapply/lapply/tapply/aggregate/merge, paste/sprintf/regular expressions, dates, statistics, tryCatch. "
        "Members with $: <code>db$query(sql)</code>, <code>lblTotal$text &lt;- \"...\"</code>. Packages (library), plots and matrices are not supported.</td></tr></table>"));
}

void MainWindow::about()
{
    QMessageBox::about(this, tr("About Super GUI App Builder"),
                       tr("<h3>Super GUI App Builder %1</h3><p>Design apps that manage Excel data through SQLite, script them in "
                          "JavaScript, Python, VBA, C#, Java, C++ or R, analyze and report, and export stand-alone executables. Works fully offline.</p>"
#ifdef SGAB_NO_LLM
                          "<p><b>No-LLM edition:</b> the AI data assistant is a built-in analysis engine (statistics, rules, pattern matching); "
                          "no language model is used or needed.</p>"
#endif
                          "<p>Qt %2</p>").arg(QStringLiteral(SGAB_VERSION), QString::fromLatin1(qVersion())));
}

// ---------------------------------------------------------------- macros (like Excel's Alt+F8)

bool MainWindow::runMacro(const QString &name)
{
    RuntimeWindow *rw = m_running ? m_running.data() : runApp();
    if (!rw) return false;
    bool ok = rw->runtime()->runMacro(name);
    appendOutput(ok ? tr("Macro %1 finished.").arg(name) : tr("Macro %1 failed (see messages above).").arg(name), !ok);
    return ok;
}

QDialog *MainWindow::buildMacrosDialog()
{
    m_code->commit();
    QList<QPair<QString, QString> > macros = ScriptHost::macros(m_project.scripts);
    QDialog *dlg = new QDialog(this);
    dlg->setWindowTitle(tr("Macros"));
    dlg->resize(520, 380);
    QVBoxLayout *v = new QVBoxLayout(dlg);
    QLabel *info = new QLabel(tr("Macros work like Excel macros, on the sheets of your app: Spreadsheet tabs and tables / custom sheets. "
                                 "Run one, edit its code, or attach it to a button (action = runMacro, actionArg = name)."), dlg);
    info->setWordWrap(true);
    v->addWidget(info);
    QListWidget *list = new QListWidget(dlg);
    list->setObjectName(QStringLiteral("macroList"));
    for (int i = 0; i < macros.size(); ++i) {
        const ScriptModule *mod = 0;
        foreach (const ScriptModule &m, m_project.scripts) if (m.name == macros.at(i).first) mod = &m;
        QListWidgetItem *it = new QListWidgetItem(QStringLiteral("%1    (module %2, %3)").arg(macros.at(i).second, macros.at(i).first,
                                                   mod ? Project::languageLabel(mod->language) : QString()), list);
        it->setData(Qt::UserRole, macros.at(i).second);
        it->setData(Qt::UserRole + 1, macros.at(i).first);
        if (mod && mod->language == QLatin1String("vba")) { QFont f = it->font(); f.setBold(true); it->setFont(f); }
    }
    if (list->count()) list->setCurrentRow(0);
    v->addWidget(list, 1);
    QDialogButtonBox *bb = new QDialogButtonBox(dlg);
    QPushButton *runB = bb->addButton(tr("Run"), QDialogButtonBox::AcceptRole);
    QPushButton *editB = bb->addButton(tr("Edit"), QDialogButtonBox::ActionRole);
    QPushButton *newB = bb->addButton(tr("New VBA macro"), QDialogButtonBox::ActionRole);
    bb->addButton(QDialogButtonBox::Close);
    v->addWidget(bb);
    runB->setEnabled(list->count() > 0);
    editB->setEnabled(list->count() > 0);
    connect(bb, SIGNAL(rejected()), dlg, SLOT(reject()));
    connect(runB, SIGNAL(clicked()), dlg, SLOT(accept()));
    connect(list, SIGNAL(itemDoubleClicked(QListWidgetItem*)), dlg, SLOT(accept()));
    connect(editB, &QPushButton::clicked, dlg, [dlg]() { dlg->setProperty("macroAction", QStringLiteral("edit")); dlg->accept(); });
    connect(newB, &QPushButton::clicked, dlg, [dlg]() { dlg->setProperty("macroAction", QStringLiteral("new")); dlg->accept(); });
    return dlg;
}

void MainWindow::showMacroCode(const QString &module, const QString &name)
{
    m_mainTabs->setCurrentWidget(m_designSplit);
    m_codeTabs->setCurrentWidget(m_code);
    QList<int> sizes = m_designSplit->sizes();
    if (sizes.size() == 2 && sizes.at(1) < 200) m_designSplit->setSizes(QList<int>() << (sizes.at(0) + sizes.at(1)) / 2 << (sizes.at(0) + sizes.at(1)) / 2);
    QString mod = module;
    if (mod.isEmpty())
    {
        QList<QPair<QString, QString> > all = ScriptHost::macros(m_project.scripts);
        for (int i = 0; i < all.size(); ++i)
            if (all.at(i).second.compare(name, Qt::CaseInsensitive) == 0) mod = all.at(i).first;
    }
    if (mod.isEmpty()) return;
    m_code->selectModule(mod);
    QStringList lines = m_code->editor()->toPlainText().split('\n');
    for (int i = 0; i < lines.size(); ++i)
        if (lines.at(i).contains(QRegExp(QStringLiteral("\\b(Sub|Function|function|def|void)\\s+%1\\b").arg(QRegExp::escape(name)), Qt::CaseInsensitive))) {
            QTextCursor c(m_code->editor()->document()->findBlockByNumber(i));
            m_code->editor()->setTextCursor(c);
            m_code->editor()->centerCursor();
            m_code->editor()->setFocus();
            break;
        }
}

void MainWindow::showMacros()
{
    QDialog *d = buildMacrosDialog();
    QDialog &dlg = *d;
    QListWidget *list = d->findChild<QListWidget *>(QStringLiteral("macroList"));
    QScopedPointer<QDialog> holder(d);
    if (dlg.exec() != QDialog::Accepted) return;
    QString action = dlg.property("macroAction").toString();
    if (action == QLatin1String("new")) {
        bool ok = false;
        QString n = QInputDialog::getText(this, tr("New VBA macro"), tr("Macro name:"), QLineEdit::Normal, QStringLiteral("Macro1"), &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        int mi = -1;
        for (int i = 0; i < m_project.scripts.size(); ++i) if (m_project.scripts.at(i).language == QLatin1String("vba")) { mi = i; break; }
        if (mi < 0) {
            ScriptModule m;
            m.language = QStringLiteral("vba");
            m.name = QStringLiteral("Macros");
            m_project.scripts << m;
            mi = m_project.scripts.size() - 1;
        }
        m_project.scripts[mi].code += QStringLiteral("\nSub %1()\n    ' Worksheets(\"Name\") is a Spreadsheet tab or a table (custom sheets too)\n"
                                                     "    Dim ws\n    Set ws = ActiveSheet\n    ws.Range(\"A1\").Value = \"Hello\"\nEnd Sub\n").arg(n);
        QString modName = m_project.scripts.at(mi).name;
        m_code->setProject(&m_project);
        m_code->selectModule(modName);
        m_codeTabs->setCurrentWidget(m_code);
        m_mainTabs->setCurrentWidget(m_designSplit);
        setDirty(true);
        return;
    }
    QListWidgetItem *it = list->currentItem();
    if (!it) return;
    QString name = it->data(Qt::UserRole).toString();
    if (action == QLatin1String("edit")) {
        showMacroCode(it->data(Qt::UserRole + 1).toString(), name);
        return;
    }
    runMacro(name);
}

// ---------------------------------------------------------------- AI app designer

AiDesignerDialog *MainWindow::aiDesigner()
{
    if (!m_aiDesigner) m_aiDesigner = new AiDesignerDialog(this, this);
    return m_aiDesigner;
}

void MainWindow::showAiDesigner()
{
#ifdef SGAB_NO_LLM
    return;   // not part of the no-LLM edition
#endif
    if (!applyPendingLayout()) return;
    m_code->commit();
    AiDesignerDialog *d = aiDesigner();
    d->refreshSetup();
    // continue with the current form when the AI made it; otherwise start a new one
    DesignerCanvas *c = currentCanvas();
    QString form;
    if (c) foreach (const ScriptModule &m, m_project.scripts) if (m.name.compare(AppSpec::moduleName(c->formName()), Qt::CaseInsensitive) == 0) form = c->formName();
    if (!d->isVisible()) d->startFor(form);
    d->show();
    d->raise();
    d->activateWindow();
}

bool MainWindow::applyAiDesign(const AppSpec::Compiled &design, const QString &language, const QString &replacingForm, QString *error)
{
    if (!design.ok || design.form.widgets.isEmpty()) { if (error) *error = tr("There is no design to apply."); return false; }
    if (!applyPendingLayout()) { if (error) *error = tr("The layout code has an error; fix it first."); return false; }
    m_code->commit();
    // the code module in the chosen language
    QString code = design.code;
    const QString module = AppSpec::moduleName(design.form.name);
    QString lang = language.isEmpty() ? QStringLiteral("javascript") : language;
    if (lang != QLatin1String("javascript")) {
        QStringList names = m_project.widgetNames();
        foreach (const WidgetItem &w, design.form.widgets) names << w.name;
        CodeConverter::Result r = CodeConverter::convert(code, QStringLiteral("javascript"), lang, names, module);
        if (r.ok) code = r.code;
        else { appendOutput(tr("AI design: the code could not be converted to %1 (%2); it is kept in JavaScript.").arg(Project::languageLabel(lang), r.error), true); lang = QStringLiteral("javascript"); }
    }
    m_aiUndo << m_project.toBytes();
    if (m_aiUndo.size() > 30) m_aiUndo.removeFirst();

    int at = -1;
    for (int i = 0; i < m_project.forms.size(); ++i)
        if (!replacingForm.isEmpty() && m_project.forms.at(i).name.compare(replacingForm, Qt::CaseInsensitive) == 0) at = i;
    FormModel f = design.form;
    if (at >= 0) {
        // keep widget ids of widgets whose name did not change (selection, undo)
        const FormModel &old = m_project.forms.at(at);
        for (int i = 0; i < f.widgets.size(); ++i)
            foreach (const WidgetItem &o, old.widgets) if (o.name.compare(f.widgets.at(i).name, Qt::CaseInsensitive) == 0) f.widgets[i].id = o.id;
        if (m_project.startForm == old.name) m_project.startForm = f.name;
        f.guidesX = old.guidesX;
        f.guidesY = old.guidesY;
        // the way the form opens and its place in the menu stay
        f.opensAs = old.opensAs;
        f.resizable = old.resizable;
        f.icon = old.icon;
        f.menuGroup = old.menuGroup;
        f.inMenu = old.inMenu;
        f.roles = old.roles;
        if (f.findByName(old.acceptButton)) f.acceptButton = old.acceptButton;
        if (f.findByName(old.cancelButton)) f.cancelButton = old.cancelButton;
        m_project.forms[at] = f;
    } else {
        m_project.forms << f;
    }
    // one AI module per form
    for (int i = m_project.scripts.size() - 1; i >= 0; --i) {
        const QString n = m_project.scripts.at(i).name;
        if (n.compare(module, Qt::CaseInsensitive) == 0 || (!replacingForm.isEmpty() && n.compare(AppSpec::moduleName(replacingForm), Qt::CaseInsensitive) == 0))
            m_project.scripts.removeAt(i);
    }
    ScriptModule m;
    m.name = module;
    m.language = lang;
    m.code = code;
    m_project.scripts << m;
    bool loginScreen = false;
    foreach (const WidgetItem &w, f.widgets) if (w.type == QLatin1String("LoginPanel")) loginScreen = true;
    if (loginScreen) {
        m_project.loginRequired = true;
        m_project.loginForm = f.name;
        appendOutput(tr("Sign-in is now required: %1 is the login form. Create the first account in Data > Users and sign-in "
                        "(or the first person who starts the app creates the administrator).").arg(f.name), false);
    }

    m_restoring = true;
    rebuildFormTabs();
    showFormTab(f.name);
    m_code->setProject(&m_project);
    m_code->selectModule(module);
    m_restoring = false;
    m_mainTabs->setCurrentIndex(0);
    updateObjectTree();
    updateCompletions();
    onSelectionChanged();
    pushUndo();
    setDirty(true);
    refreshLayoutCode(true);
    appendOutput(tr("AI design applied: form %1 (%2 widgets)%3.").arg(f.name).arg(f.widgets.size())
                     .arg(tr(", code in module %1 (%2)").arg(module, Project::languageLabel(lang))), false);
    return true;
}

bool MainWindow::undoAiDesign()
{
    if (m_aiUndo.isEmpty()) return false;
    Project p;
    if (!Project::fromBytes(m_aiUndo.takeLast(), p)) return false;
    p.filePath = m_project.filePath;
    p.database = m_project.database;
    QString form = currentCanvas() ? currentCanvas()->formName() : QString();
    m_restoring = true;
    m_project = p;
    rebuildFormTabs();
    showFormTab(form);
    m_code->setProject(&m_project);
    m_restoring = false;
    updateObjectTree();
    updateCompletions();
    onSelectionChanged();
    pushUndo();
    setDirty(true);
    refreshLayoutCode(true);
    appendOutput(tr("Undid the last AI design."), false);
    return true;
}

#pragma once
#include "project.h"
#include <QDialog>

class QCheckBox;
class QLineEdit;
class QPlainTextEdit;

// Builds a stand-alone executable of the user's app: runtime player + project + database
// payload, plus (optionally) the Qt runtime files and a bundled Python, copied from the
// IDE's own folder so the result runs on PCs without Qt and without internet access.
class ExportExeDialog : public QDialog {
    Q_OBJECT
public:
    ExportExeDialog(const Project &project, const QString &databasePath, QWidget *parent = 0);
    static QString playerPath();
    static QString launcherPath();   // empty when the single-file launcher is not next to the builder
    // Non-interactive export used by the dialog and by the command line (--export-exe).
    // singleFile: one program file that carries the Qt runtime (and Python if the app uses it)
    // inside; otherwise the program plus the runtime files in its folder.
    static bool exportApp(const Project &project, const QString &databasePath, const QString &outPath, bool includeDb, bool copyRuntime,
                          bool copyPython, QStringList *log, QString *error, bool singleFile = false, bool includeAi = false);
    // Copies the AI pack (llama-server + models) into a hidden "ai" folder next to the exported program.
    static bool copyAiPack(const QString &outDir, QStringList *log);
    static qint64 aiPackSizeMB();

public slots:
    void accept() override;

private slots:
    void browse();

private:
    Project m_project;
    QString m_dbPath;
    QLineEdit *m_name;
    QLineEdit *m_out;
    QCheckBox *m_includeDb;
    QCheckBox *m_runtime;
    QCheckBox *m_python;
    QCheckBox *m_single;
    QCheckBox *m_ai;
    QPlainTextEdit *m_log;
};

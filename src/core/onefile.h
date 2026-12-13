#pragma once
#include <QByteArray>
#include <QList>
#include <QString>

// Builds a single-file program: the small native launcher (src/launcher) followed by a
// compressed bundle of every file the app needs (player with the app payload, Qt DLLs and
// plugins, C++ runtime, optional Python). See src/launcher/launcher.cpp for the format.
namespace OneFile {

enum Flags { MainProgram = 1, Executable = 2 };

struct Entry {
    QString path;        // relative path inside the bundle, '/' separated
    QString source;      // file to read, or empty when data is given
    QByteArray data;
    quint32 flags = 0;
};

// Adds every file under dir (recursively) with paths prefixed by prefix ("" or "python/").
void addDirectory(QList<Entry> &entries, const QString &dir, const QString &prefix);

bool build(const QString &launcherPath, const QString &outPath, const QString &appName, const QList<Entry> &entries,
           QString *stamp = 0, QString *error = 0);

// Reads the bundle back (used by the tests): file paths and their unpacked contents.
bool read(const QString &path, QString *appName, QList<Entry> *entries, QString *error = 0);

} // namespace OneFile

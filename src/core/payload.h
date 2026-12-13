#pragma once
#include "project.h"
#include <QByteArray>
#include <QString>

// Exported apps are the runtime player binary with the project (and optionally its SQLite
// database) appended as a ZIP payload, followed by an 8-byte length and an 8-byte magic.
// Executables ignore trailing data, so the result is still a normal .exe / ELF binary.
namespace Payload {

struct Content {
    Project project;
    QByteArray database;    // may be empty
    bool valid = false;
};

QByteArray pack(const Project &project, const QByteArray &database);
bool unpack(const QByteArray &payload, Content &out, QString *error = 0);
bool appendToExecutable(const QString &playerPath, const QString &outPath, const Project &project,
                        const QString &databasePath, QString *error = 0);
bool readFromExecutable(const QString &exePath, Content &out, QString *error = 0);

} // namespace Payload

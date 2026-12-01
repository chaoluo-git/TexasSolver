#ifndef USERFOLDERS_H
#define USERFOLDERS_H

#include <QDir>
#include <QStandardPaths>
#include <QString>

// Folder for user files, e.g. userFilesFolder("parameters") or userFilesFolder("ranges").
// A macOS app started from Finder runs in "/", so on macOS the folders live in
// ~/Documents/TexasSolver (created on demand; an empty name returns that folder).
// On other platforms they stay relative to the working directory, as before.
inline QString userFilesFolder(const QString &name = QString())
{
#ifdef Q_OS_MAC
    QString base = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (base.isEmpty()) base = QDir::homePath();
    const QString folder = base + "/TexasSolver" + (name.isEmpty() ? QString() : "/" + name);
    QDir().mkpath(folder);
    return folder;
#else
    return name.isEmpty() ? QDir::currentPath() : QDir::current().filePath(name);
#endif
}

#endif // USERFOLDERS_H

#ifndef PROGRAMFILE_HPP
#define PROGRAMFILE_HPP

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>

//! A file that ships beside the program (`credits/…`, `assistant/…`), by its path there. On Linux the program may be
//! started through a link (/usr/bin/platemaker, an AppImage's AppRun), and Qt then may name the link's folder: the
//! file itself is asked for.
[[nodiscard]] inline QString programFile(const QString& path)
{
#ifdef Q_OS_LINUX
    const QString folder = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalPath();
#else
    const QString folder = QCoreApplication::applicationDirPath();
#endif
    return QDir(folder).filePath(path);
}

#endif // PROGRAMFILE_HPP

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QtCore/qt_windows.h>

#include <iterator>

namespace KFenetre
{
// This search path belongs to the current process. Qt keeps its normal "windows" theme key.
inline void addPlatformThemePath()
{
    wchar_t imagePath[32768];
    const DWORD length = GetModuleFileNameW(nullptr, imagePath, static_cast<DWORD>(std::size(imagePath)));
    if (length == 0 || length >= std::size(imagePath)) {
        return;
    }

    const QFileInfo exe(QString::fromWCharArray(imagePath, static_cast<qsizetype>(length)));
    QCoreApplication::addLibraryPath(exe.dir().absoluteFilePath(QStringLiteral("../plugins/kfenetre-apps")));
}
}

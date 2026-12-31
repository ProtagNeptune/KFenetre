// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <functional>

/// Read access to the index of Windows Search. Nothing here writes, logs or starts the search service.
namespace SearchIndex
{
/// The words of a text typed by the user. They contain only letters, digits and combining marks: Windows does not escape
/// quotes when it turns a search into SQL, so this is what keeps the text from changing the query.
QStringList words(const QString &text);

/// Whether the search service (WSearch) is running.
bool isAvailable();

/// Paths ("C:/dir/file.ext") of the files on this computer whose names contain words that start with each of `words`,
/// newest first, at most `limit`. Folders and shortcuts are left out. Takes a few seconds at worst, so call it in a worker
/// thread. All COM objects are created and released in this call. `isWanted` is asked between the steps.
QStringList findFiles(const QStringList &words, int limit, const std::function<bool()> &isWanted);
}

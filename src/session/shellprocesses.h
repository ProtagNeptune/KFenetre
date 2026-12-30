// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>

namespace kfenetre
{

/// What a process started by the Plasma session is, so that ending the session does not close the user's apps.
/// Everything launched from Plasma (Dolphin, Notepad, a terminal...) ends up in the session's job object.
enum class SessionProcess {
    Shell, ///< Plasma itself: always stopped.
    Support, ///< Shared KDE services (D-Bus, KIO...): stopped unless a KDE app that needs them is still open.
    KdeApp, ///< An app from KFenetre's own runtime, such as Dolphin: left open.
    OtherApp, ///< Any other program: left open.
};

/// Classifies a process of the session's job object by its full path. `runtimeBin` is KFenetre's runtime\bin directory;
/// both may use either slash and any (ASCII) case. Plasma's own programs are recognised by name alone: recovery must
/// stop them even if Windows reports their directory in another form (junction, short name). The directory only
/// separates KDE services and apps from other programs.
SessionProcess classifySessionProcess(const std::string &path, const std::string &runtimeBin);

} // namespace kfenetre

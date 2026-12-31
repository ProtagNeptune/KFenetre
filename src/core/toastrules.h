// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace kfenetre
{

/// Rules of kfenetre-toastmirror, which shows the notifications of Windows programs in Plasma. Pure (no OS calls), so
/// that they can be unit-tested anywhere. None of them ever sees the text of a notification.

/// "Mail|Discord" -> {"Mail", "Discord"}. Spaces around the names and empty names are dropped.
std::vector<std::wstring> splitPrograms(const std::wstring &list);
std::wstring joinPrograms(const std::vector<std::wstring> &programs);

/// Whether the user excluded this program, by the name Windows shows or by its AppUserModelID (for a Store app also
/// the part before the '!'). Case does not matter for ASCII letters.
bool isExcludedProgram(const std::vector<std::wstring> &excluded, const std::wstring &appId, const std::wstring &name);

/// Whether the notification comes from a KDE program of this package: those talk to Plasma directly.
/// SnoreToast uses the name of the application as AppUserModelID, Windows itself uses the path of the program.
bool isKdeProgram(const std::wstring &appId, const std::wstring &runtimeBin, const std::function<bool(const std::wstring &)> &fileExists);

/// Whether the id can be put between quotes on a command line.
bool isSafeAppId(const std::wstring &appId);

/// Decides which notifications are new and which ones are gone, from the full list Windows returns each time.
class ToastLedger
{
public:
    struct Toast {
        std::uint32_t id = 0;
        std::int64_t created = 0; ///< in units of 100 ns
    };

    struct Changes {
        std::vector<std::uint32_t> added;
        std::vector<std::uint32_t> removed; ///< may contain ids that were never shown
        bool waiting = false; ///< there are new ones, but nobody to show them: ask again later
    };

    /// The first call after the start or a reset() takes everything as old: nothing is replayed. An id is reported as
    /// added at most once while it stays in the list. Without a notification server, new ones wait for up to 2 minutes.
    Changes update(const std::vector<Toast> &current, std::int64_t now, bool serverPresent);
    void reset();

private:
    std::set<std::uint32_t> m_known;
    bool m_first = true;
};

} // namespace kfenetre

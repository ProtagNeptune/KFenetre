// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>
#include <vector>

namespace kfenetre
{

/// kfenetre-ctl command line. Pure (no OS calls) so it can be unit-tested anywhere.
struct CtlCommand {
    enum class Verb {
        None,
        Status,
        Start,
        Stop,
        Restore,
        Dump,
        Notifications,
        Help,
    };

    Verb verb = Verb::None;
    std::string mode; ///< start: hybrid | hidden, empty = as chosen in the options
    std::string out; ///< dump: write the report to this file instead of stdout
    std::string action = "status"; ///< notifications: status | on | off | exclude | include
    std::string program; ///< notifications exclude, include: name or AppUserModelID
    std::string error;

    static CtlCommand parse(const std::vector<std::string> &args);
};

} // namespace kfenetre

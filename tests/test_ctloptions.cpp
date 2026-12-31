// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "ctloptions.h"

using kfenetre::CtlCommand;
using Verb = CtlCommand::Verb;

int main()
{
    CHECK(CtlCommand::parse({}).verb == Verb::Help);
    CHECK(CtlCommand::parse({"help"}).verb == Verb::Help);
    CHECK(CtlCommand::parse({"status"}).verb == Verb::Status);
    CHECK(CtlCommand::parse({"stop"}).verb == Verb::Stop);
    CHECK(CtlCommand::parse({"restore"}).verb == Verb::Restore);
    {
        const auto c = CtlCommand::parse({"start"});
        CHECK(c.verb == Verb::Start && c.error.empty() && c.mode == "hybrid");
    }
    {
        const auto c = CtlCommand::parse({"start", "--mode", "hidden"});
        CHECK(c.verb == Verb::Start && c.error.empty() && c.mode == "hidden");
    }
    {
        const auto c = CtlCommand::parse({"dump", "--out", "report.txt"});
        CHECK(c.verb == Verb::Dump && c.error.empty() && c.out == "report.txt");
    }
    CHECK(!CtlCommand::parse({"start", "--mode", "replace"}).error.empty());
    CHECK(!CtlCommand::parse({"start", "--mode"}).error.empty());
    CHECK(!CtlCommand::parse({"status", "--mode", "hidden"}).error.empty()); // --mode is only for start
    CHECK(!CtlCommand::parse({"dump", "--mode", "hidden"}).error.empty());
    CHECK(!CtlCommand::parse({"frobnicate"}).error.empty());
    {
        const auto c = CtlCommand::parse({"notifications"});
        CHECK(c.verb == Verb::Notifications && c.error.empty() && c.action == "status");
    }
    {
        const auto c = CtlCommand::parse({"notifications", "on"});
        CHECK(c.verb == Verb::Notifications && c.error.empty() && c.action == "on");
    }
    {
        const auto c = CtlCommand::parse({"notifications", "exclude", "My Mail"});
        CHECK(c.error.empty() && c.action == "exclude" && c.program == "My Mail");
    }
    CHECK(!CtlCommand::parse({"notifications", "maybe"}).error.empty());
    CHECK(!CtlCommand::parse({"notifications", "on", "now"}).error.empty());
    CHECK(!CtlCommand::parse({"notifications", "exclude"}).error.empty());
    CHECK(!CtlCommand::parse({"notifications", "exclude", "My", "Mail"}).error.empty());
    CHECK(!CtlCommand::parse({"notifications", "include", "a|b"}).error.empty());
    return kfResult();
}

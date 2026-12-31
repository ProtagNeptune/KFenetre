// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "sessionoptions.h"

using kfenetre::SessionOptions;

int main()
{
    {
        const auto o = SessionOptions::parse({});
        CHECK(o.error.empty());
        CHECK(o.mode == SessionOptions::Mode::Hidden);
        CHECK(!o.modeGiven);
        CHECK(o.maxCrashes == 3);
        CHECK(o.windowSeconds == 30);
        CHECK(!o.autostart);
    }
    {
        const auto o = SessionOptions::parse({"--mode", "hidden", "--launcher", "C:/x/launch.cmd", "--max-crashes", "5", "--window", "60"});
        CHECK(o.error.empty());
        CHECK(o.mode == SessionOptions::Mode::Hidden);
        CHECK(o.launcher == "C:/x/launch.cmd");
        CHECK(o.maxCrashes == 5);
        CHECK(o.windowSeconds == 60);
    }
    CHECK(SessionOptions::parse({"--mode", "hidden", "--autostart"}).autostart);
    CHECK(SessionOptions::parse({"--help"}).help);
    CHECK(SessionOptions::parse({"--mode", "hybrid"}).mode == SessionOptions::Mode::Hybrid);
    CHECK(SessionOptions::parse({"--mode", "hybrid"}).modeGiven);
    CHECK(!SessionOptions::parse({"--mode", "replace"}).error.empty());
    CHECK(!SessionOptions::parse({"--mode"}).error.empty());
    CHECK(!SessionOptions::parse({"--max-crashes", "0"}).error.empty());
    CHECK(!SessionOptions::parse({"--max-crashes", "abc"}).error.empty());
    CHECK(!SessionOptions::parse({"--bogus"}).error.empty());
    return kfResult();
}

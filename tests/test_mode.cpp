// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "mode.h"

using namespace kfenetre;

int main()
{
    CHECK(parseMode("hidden") == Mode::Hidden);
    CHECK(parseMode("HIDDEN") == Mode::Hidden);
    CHECK(parseMode("hybrid") == Mode::Hybrid);
    CHECK(parseMode("") == Mode::Hybrid);
    CHECK(parseMode("garbage") == Mode::Hybrid);
    CHECK(std::string(modeName(Mode::Hidden)) == "hidden");
    CHECK(std::string(modeName(Mode::Hybrid)) == "hybrid");
    return kfResult();
}

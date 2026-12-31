// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "toastrules.h"

using namespace kfenetre;

int main()
{
    const std::int64_t second = 10000000;
    const std::int64_t now = 1000 * second;

    // Programs the user excluded.
    CHECK(splitPrograms(L"").empty());
    CHECK(splitPrograms(L" | |").empty());
    CHECK((splitPrograms(L"Mail| Discord ") == std::vector<std::wstring>{L"Mail", L"Discord"}));
    CHECK(joinPrograms(splitPrograms(L"Mail| Discord ")) == L"Mail|Discord");
    CHECK(isExcludedProgram({L"mail"}, L"Some.App_123!Mail", L"Mail"));
    CHECK(isExcludedProgram({L"some.app_123"}, L"Some.App_123!Mail", L"Mail"));
    CHECK(isExcludedProgram({L"Some.App_123!Mail"}, L"some.app_123!mail", L""));
    CHECK(!isExcludedProgram({L"mail"}, L"Other.App_123!Chat", L"Mail Two"));
    CHECK(!isExcludedProgram({}, L"", L""));
    CHECK(!isExcludedProgram({L"mail"}, L"", L""));

    // KDE programs of this package.
    const std::wstring bin = L"C:\\KFenetre\\runtime\\bin";
    const auto exists = [&bin](const std::wstring &path) {
        return path == bin + L"\\dolphin.exe";
    };
    CHECK(isKdeProgram(L"dolphin", bin, exists));
    CHECK(isKdeProgram(L"org.kde.kate", bin, exists));
    CHECK(isKdeProgram(L"c:/kfenetre/Runtime/bin/anything.exe", bin + L"\\", exists));
    CHECK(!isKdeProgram(L"C:\\KFenetre\\runtime\\bin2\\other.exe", bin, exists));
    CHECK(!isKdeProgram(L"firefox", bin, exists));
    CHECK(!isKdeProgram(L"..\\dolphin", bin, exists));
    CHECK(!isKdeProgram(L"", bin, exists));

    // Ids that go on a command line.
    CHECK(isSafeAppId(L"Some.App_123!Mail"));
    CHECK(isSafeAppId(L"{6D809377-6AF0-444B-8957-A3773F02200E}\\Some Program\\app.exe"));
    CHECK(!isSafeAppId(L"a\" --other"));
    CHECK(!isSafeAppId(L"a\\"));
    CHECK(!isSafeAppId(L""));

    // Nothing that was there at the start is replayed, and nothing is shown twice.
    ToastLedger l;
    auto c = l.update({{1, now}, {2, now}}, now, true);
    CHECK(c.added.empty() && c.removed.empty());
    c = l.update({{1, now}, {2, now}, {3, now}}, now, true);
    CHECK(c.added == std::vector<std::uint32_t>{3} && c.removed.empty());
    c = l.update({{1, now}, {2, now}, {3, now}}, now, true);
    CHECK(c.added.empty() && c.removed.empty());
    c = l.update({{2, now}, {4, now}, {4, now}}, now, true);
    CHECK(c.added == std::vector<std::uint32_t>{4});
    CHECK((c.removed == std::vector<std::uint32_t>{1, 3}));

    // Without a server, new ones wait, but not forever.
    c = l.update({{2, now}, {4, now}, {5, now}}, now, false);
    CHECK(c.added.empty() && c.removed.empty() && c.waiting);
    c = l.update({{2, now}, {4, now}, {5, now}}, now + 30 * second, true);
    CHECK(c.added == std::vector<std::uint32_t>{5} && !c.waiting);
    c = l.update({{6, now}}, now + 180 * second, true);
    CHECK(c.added.empty() && !c.waiting);

    // After access was taken away and given back, everything counts as old again.
    l.reset();
    c = l.update({{7, now}}, now, true);
    CHECK(c.added.empty() && c.removed.empty());
    return kfResult();
}

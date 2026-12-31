// SPDX-FileCopyrightText: 2026 KFenetre contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Makes, changes and removes a real account of this PC with kfenetre-accounts.exe. Only for a computer that is thrown
// away afterwards (the CI runner): it does nothing without the word --change-this-pc, and ctest does not run it.
//   test_accounts <kfenetre-accounts.exe> --change-this-pc
#include "accountsclient_win.h"

#include <lm.h>

#include <cstdio>

namespace
{
int failures = 0;
const wchar_t account[] = L"kf test user";

void check(bool ok, const char *what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    failures += !ok;
}

void checkCode(DWORD code, DWORD wanted, const char *what)
{
    std::printf("%s: %s (%lu)\n", code == wanted ? "ok" : "FAILED", what, code);
    failures += code != wanted;
}

std::wstring fullName()
{
    LPBYTE data = nullptr;
    if (NetUserGetInfo(nullptr, account, 10, &data)) {
        return L"(no account)";
    }
    const std::wstring name(reinterpret_cast<const USER_INFO_10 *>(data)->usri10_full_name);
    NetApiBufferFree(data);
    return name;
}

std::wstring sidOf(const wchar_t *name)
{
    LPBYTE data = nullptr;
    if (NetUserGetInfo(nullptr, name, 23, &data)) {
        return {};
    }
    LPWSTR text = nullptr;
    std::wstring sid;
    if (ConvertSidToStringSidW(reinterpret_cast<const USER_INFO_23 *>(data)->usri23_user_sid, &text)) {
        sid = text;
        LocalFree(text);
    }
    NetApiBufferFree(data);
    return sid;
}

bool inGroup(const wchar_t *group)
{
    LPBYTE data = nullptr;
    DWORD count = 0;
    DWORD total = 0;
    if (NetUserGetLocalGroups(nullptr, account, 0, 0, &data, MAX_PREFERRED_LENGTH, &count, &total)) {
        return false;
    }
    bool found = false;
    for (DWORD i = 0; i < count; ++i) {
        found |= !_wcsicmp(reinterpret_cast<const LOCALGROUP_USERS_INFO_0 *>(data)[i].lgrui0_name, group);
    }
    NetApiBufferFree(data);
    return found;
}

std::wstring randomPassword()
{
    GUID guid;
    wchar_t text[40] = {};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, 40)) {
        return {};
    }
    return std::wstring(L"Kf-") + text;
}
}

int wmain(int argc, wchar_t **argv)
{
    if (argc != 3 || std::wstring(argv[2]) != L"--change-this-pc") {
        std::puts("This test changes the accounts of the computer. Read the first lines of its source.");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring program = argv[1];
    const std::wstring first = randomPassword();
    const std::wstring second = randomPassword();
    const auto change = [&](const kfenetre::AccountsRequest &request) {
        return kfenetre::changeAccounts(nullptr, program, request);
    };

    if (!sidOf(account).empty()) {
        std::puts("The test account exists already.");
        return 2;
    }
    checkCode(change({L"create", account, L"Zo\u00e9 Test", L"standard", first}), NERR_Success, "make a standard account");
    check(fullName() == L"Zo\u00e9 Test", "it has its full name");
    check(inGroup(L"Users") && !inGroup(L"Administrators"), "it is a standard user");
    checkCode(change({L"create", account, L"", L"standard", first}), NERR_UserExists, "the same account a second time");
    check(fullName() == L"Zo\u00e9 Test", "the account is still there after that");

    const std::wstring sid = sidOf(account);
    checkCode(change({L"change", sid, L"keep", L"", L"admin"}), NERR_Success, "make it an administrator");
    check(inGroup(L"Administrators"), "it is an administrator");
    checkCode(change({L"change", sid, L"name", L"Other name", L"standard"}), NERR_Success, "change the name and the type together");
    check(fullName() == L"Other name" && inGroup(L"Users") && !inGroup(L"Administrators"), "both have changed");

    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(computer, &length);
    checkCode(NetUserChangePassword(computer, account, second.c_str(), second.c_str()), ERROR_INVALID_PASSWORD, "a wrong current password");
    checkCode(NetUserChangePassword(computer, account, first.c_str(), second.c_str()), NERR_Success, "change the password");
    HANDLE token = nullptr;
    check(LogonUserW(account, L".", second.c_str(), LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &token), "sign in with the new password");
    if (token) {
        CloseHandle(token);
    }

    // The administrator that Windows has made always has the number 500
    const std::wstring builtIn = sid.substr(0, sid.rfind(L'-')) + L"-500";
    checkCode(change({L"change", builtIn, L"name", L"x", L"keep"}), ERROR_ACCESS_DENIED, "a built-in account");
    checkCode(change({L"change", L"S-1-5-32-544", L"keep", L"", L"standard"}), ERROR_ACCESS_DENIED, "a group");
    checkCode(change({L"change", sid, L"keep", L"", L"other"}), ERROR_INVALID_PARAMETER, "an unknown type");
    checkCode(change({L"remove", sid}), ERROR_INVALID_PARAMETER, "an unknown request");
    check(change({L"create", L"a/b", L"", L"standard", first}) != 0, "a name that Windows does not allow");

    checkCode(NetUserDel(nullptr, account), NERR_Success, "remove the test account");
    std::printf("%d failed\n", failures);
    return failures ? 1 : 0;
}

// SPDX-FileCopyrightText: 2026 KFenetre contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// kfenetre-accounts: makes one change to the accounts of this PC, with administrator rights, and ends.
// System Settings starts it (src/core/accountsclient_win.h) and Windows asks the user first. What to do comes from a pipe.
// The exit code is the result: a Windows error code, or one of the network functions (NERR_...).
//
// It never removes an account that it did not just create, and never touches Windows' built-in accounts.
// It has no window and uses only Windows' own libraries, loaded from System32 (see CMakeLists.txt).
#include "accountsclient_win.h"

#include <lm.h>

#include <iterator>

namespace
{
using kfenetre::AccountsRequest;
using kfenetre::UniqueHandle;

template<typename T>
struct NetBuffer {
    T *data = nullptr;
    NetBuffer() = default;
    NetBuffer(const NetBuffer &) = delete;
    NetBuffer &operator=(const NetBuffer &) = delete;
    ~NetBuffer()
    {
        if (data) {
            NetApiBufferFree(data);
        }
    }
    LPBYTE *out()
    {
        return reinterpret_cast<LPBYTE *>(&data);
    }
};

struct Sid {
    alignas(SID) BYTE bytes[SECURITY_MAX_SID_SIZE] = {};
    PSID get()
    {
        return bytes;
    }
};

bool validPipeId(const std::wstring &id)
{
    return id.size() == kfenetre::AccountsPipeIdLength && id.find_first_not_of(L"0123456789abcdef") == std::wstring::npos;
}

DWORD readRequest(const std::wstring &id, AccountsRequest &request)
{
    // SECURITY_IDENTIFICATION: the program that made the pipe cannot act with the rights of this one
    const UniqueHandle pipe(CreateFileW((std::wstring(kfenetre::AccountsPipePrefix) + id).c_str(),
                                        GENERIC_READ,
                                        0,
                                        nullptr,
                                        OPEN_EXISTING,
                                        SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
                                        nullptr));
    if (pipe.get() == INVALID_HANDLE_VALUE) {
        return GetLastError();
    }
    wchar_t buffer[kfenetre::AccountsRequestBytes / sizeof(wchar_t)] = {};
    DWORD bytes = 0;
    while (bytes < sizeof(wchar_t) || bytes < (size_t(buffer[0]) + 1) * sizeof(wchar_t)) {
        DWORD now = 0;
        if (bytes == sizeof(buffer)) {
            return ERROR_INVALID_DATA;
        }
        if (!ReadFile(pipe.get(), reinterpret_cast<BYTE *>(buffer) + bytes, DWORD(sizeof(buffer)) - bytes, &now, nullptr)) {
            return GetLastError();
        }
        bytes += now;
    }
    std::wstring field;
    for (size_t i = 1; i <= buffer[0]; ++i) {
        if (buffer[i]) {
            field += buffer[i];
        } else {
            request.push_back(field);
            field.clear();
        }
    }
    SecureZeroMemory(buffer, sizeof(buffer));
    return field.empty() ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

bool wellKnownGroup(WELL_KNOWN_SID_TYPE type, Sid &sid, std::wstring &name)
{
    DWORD size = sizeof(sid.bytes);
    if (!CreateWellKnownSid(type, nullptr, sid.get(), &size)) {
        return false;
    }
    wchar_t account[GNLEN + 1] = {};
    wchar_t domain[DNLEN + 256] = {};
    DWORD accountLength = DWORD(std::size(account));
    DWORD domainLength = DWORD(std::size(domain));
    SID_NAME_USE use;
    if (!LookupAccountSidW(nullptr, sid.get(), account, &accountLength, domain, &domainLength, &use)) {
        return false;
    }
    name = account; // it depends on the language of Windows
    return true;
}

DWORD addToGroup(WELL_KNOWN_SID_TYPE type, PSID user)
{
    Sid sid;
    std::wstring group;
    if (!wellKnownGroup(type, sid, group)) {
        return GetLastError();
    }
    LOCALGROUP_MEMBERS_INFO_0 member{user};
    const DWORD error = NetLocalGroupAddMembers(nullptr, group.c_str(), 0, reinterpret_cast<LPBYTE>(&member), 1);
    return error == ERROR_MEMBER_IN_ALIAS ? ERROR_SUCCESS : error;
}

/// The local account with this SID. Refuses groups, accounts of a domain and the built-in accounts.
DWORD findAccount(const std::wstring &text, Sid &sid, std::wstring &name)
{
    PSID converted = nullptr;
    if (!ConvertStringSidToSidW(text.c_str(), &converted)) {
        return GetLastError();
    }
    const bool copied = CopySid(sizeof(sid.bytes), sid.get(), converted);
    LocalFree(converted);
    if (!copied) {
        return ERROR_INVALID_SID;
    }
    const DWORD rid = *GetSidSubAuthority(sid.get(), DWORD(*GetSidSubAuthorityCount(sid.get()) - 1));
    if (rid < 1000) { // Windows gives numbers from 1000 to the accounts that people make
        return ERROR_ACCESS_DENIED;
    }
    wchar_t account[UNLEN + 1] = {};
    wchar_t domain[DNLEN + 256] = {};
    DWORD accountLength = DWORD(std::size(account));
    DWORD domainLength = DWORD(std::size(domain));
    SID_NAME_USE use;
    if (!LookupAccountSidW(nullptr, sid.get(), account, &accountLength, domain, &domainLength, &use)) {
        return GetLastError();
    }
    if (use != SidTypeUser) {
        return NERR_UserNotFound;
    }
    NetBuffer<USER_INFO_23> info;
    const DWORD error = NetUserGetInfo(nullptr, account, 23, info.out());
    if (error) {
        return error;
    }
    if (!EqualSid(info.data->usri23_user_sid, sid.get())) {
        return NERR_UserNotFound; // an account of a domain with the same name
    }
    name = account;
    return ERROR_SUCCESS;
}

/// Whether another local account that can sign in is an administrator
DWORD anotherAdministrator(PSID user, const std::wstring &group, bool &found)
{
    found = false;
    NetBuffer<LOCALGROUP_MEMBERS_INFO_1> members;
    DWORD count = 0;
    DWORD total = 0;
    const DWORD error = NetLocalGroupGetMembers(nullptr, group.c_str(), 1, members.out(), MAX_PREFERRED_LENGTH, &count, &total, nullptr);
    if (error) {
        return error;
    }
    for (DWORD i = 0; i < count && !found; ++i) {
        const auto &member = members.data[i];
        if (member.lgrmi1_sidusage != SidTypeUser || EqualSid(member.lgrmi1_sid, user)) {
            continue;
        }
        NetBuffer<USER_INFO_23> info;
        found = !NetUserGetInfo(nullptr, member.lgrmi1_name, 23, info.out()) && EqualSid(info.data->usri23_user_sid, member.lgrmi1_sid)
            && !(info.data->usri23_flags & UF_ACCOUNTDISABLE);
    }
    return ERROR_SUCCESS;
}

DWORD setFullName(const std::wstring &account, const std::wstring &fullName)
{
    USER_INFO_1011 info{const_cast<LPWSTR>(fullName.c_str())};
    return NetUserSetInfo(nullptr, account.c_str(), 1011, reinterpret_cast<LPBYTE>(&info), nullptr);
}

DWORD createAccount(const std::wstring &account, const std::wstring &fullName, bool administrator, const std::wstring &password)
{
    if (account.empty() || password.empty()) {
        return ERROR_INVALID_PARAMETER;
    }
    if (account.size() > 20) {
        return NERR_BadUsername;
    }
    USER_INFO_1 info{};
    info.usri1_name = const_cast<LPWSTR>(account.c_str());
    info.usri1_password = const_cast<LPWSTR>(password.c_str());
    info.usri1_priv = USER_PRIV_USER;
    // Like the accounts made in Windows Settings: the password does not expire after 42 days
    info.usri1_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT | UF_DONT_EXPIRE_PASSWD;
    DWORD error = NetUserAdd(nullptr, 1, reinterpret_cast<LPBYTE>(&info), nullptr);
    if (error) {
        return error;
    }
    if (!fullName.empty()) {
        error = setFullName(account, fullName);
    }
    if (!error) {
        NetBuffer<USER_INFO_23> made;
        error = NetUserGetInfo(nullptr, account.c_str(), 23, made.out());
        if (!error) {
            error = addToGroup(WinBuiltinUsersSid, made.data->usri23_user_sid);
        }
        if (!error && administrator) {
            error = addToGroup(WinBuiltinAdministratorsSid, made.data->usri23_user_sid);
        }
    }
    if (error) {
        NetUserDel(nullptr, account.c_str()); // made a moment ago, nobody has used it
    }
    return error;
}

DWORD changeType(PSID user, bool administrator)
{
    if (administrator) {
        return addToGroup(WinBuiltinAdministratorsSid, user);
    }
    Sid groupSid;
    std::wstring group;
    if (!wellKnownGroup(WinBuiltinAdministratorsSid, groupSid, group)) {
        return GetLastError();
    }
    bool another = false;
    DWORD error = anotherAdministrator(user, group, another);
    if (error) {
        return error;
    }
    if (!another) {
        return NERR_LastAdmin;
    }
    // Without any group, an account cannot sign in
    error = addToGroup(WinBuiltinUsersSid, user);
    if (error) {
        return error;
    }
    LOCALGROUP_MEMBERS_INFO_0 member{user};
    error = NetLocalGroupDelMembers(nullptr, group.c_str(), 0, reinterpret_cast<LPBYTE>(&member), 1);
    return error == ERROR_MEMBER_NOT_IN_ALIAS ? ERROR_SUCCESS : error;
}

DWORD changeAccount(const std::wstring &user, bool rename, const std::wstring &fullName, const std::wstring &type)
{
    Sid sid;
    std::wstring account;
    DWORD error = findAccount(user, sid, account);
    if (error) {
        return error;
    }
    if (rename) {
        NetBuffer<USER_INFO_24> online;
        if (!NetUserGetInfo(nullptr, account.c_str(), 24, online.out()) && online.data->usri24_internet_identity) {
            return ERROR_NOT_SUPPORTED; // the name comes from the Microsoft account
        }
    }
    if (type != L"keep") {
        error = changeType(sid.get(), type == L"admin");
        if (error) {
            return error;
        }
    }
    return rename ? setFullName(account, fullName) : DWORD(ERROR_SUCCESS);
}

DWORD run(const std::wstring &id)
{
    if (!validPipeId(id)) {
        return ERROR_INVALID_PARAMETER;
    }
    AccountsRequest request;
    const DWORD error = readRequest(id, request);
    if (error) {
        return error;
    }
    const auto known = [](const std::wstring &type) {
        return type == L"admin" || type == L"standard";
    };
    if (request.size() == 5 && request[0] == L"create" && known(request[3])) {
        const DWORD result = createAccount(request[1], request[2], request[3] == L"admin", request[4]);
        SecureZeroMemory(request[4].data(), request[4].size() * sizeof(wchar_t));
        return result;
    }
    if (request.size() == 5 && request[0] == L"change" && (request[2] == L"name" || request[2] == L"keep")
        && (known(request[4]) || request[4] == L"keep")) {
        return changeAccount(request[1], request[2] == L"name", request[3], request[4]);
    }
    return ERROR_INVALID_PARAMETER;
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int)
{
    const DWORD result = run(arguments ? arguments : L"");
    AllowSetForegroundWindow(ASFW_ANY); // the window of the user who asked comes back to the front
    return int(result);
}

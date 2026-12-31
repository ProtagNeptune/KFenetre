// SPDX-FileCopyrightText: 2026 KFenetre contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Starts kfenetre-accounts.exe with administrator rights for one change to the accounts of this PC, and tells it what
// to do. Used by the Users page of System Settings (plasma-workspace, kcms/users/windows) and by its test.
//
// Windows asks the user before every change. The request goes through a pipe, not the command line, because other
// programs can read command lines and a request can contain a password.
#pragma once

#include <windows.h>

#include <objbase.h>
#include <sddl.h>
#include <shellapi.h>

#include <cwchar>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace kfenetre
{
constexpr wchar_t AccountsPipePrefix[] = L"\\\\.\\pipe\\kfenetre-accounts-";
constexpr size_t AccountsPipeIdLength = 32; // hexadecimal digits
constexpr DWORD AccountsRequestBytes = 4096; // more than any request needs

// The first field says what to do:
//   create  name  full name  admin|standard  password
//   change  SID   name|keep  full name  admin|standard|keep
// In the pipe, every field ends with a zero. The first character is the number of characters after it.
using AccountsRequest = std::vector<std::wstring>;

struct HandleCloser {
    void operator()(HANDLE h) const
    {
        if (h && h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
};
using UniqueHandle = std::unique_ptr<std::remove_pointer_t<HANDLE>, HandleCloser>;

inline std::wstring currentUserSid()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) {
        return {};
    }
    const UniqueHandle token(raw);
    DWORD size = 0;
    GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    LPWSTR text = nullptr;
    if (!size || !GetTokenInformation(token.get(), TokenUser, buffer.data(), size, &size)
        || !ConvertSidToStringSidW(reinterpret_cast<const TOKEN_USER *>(buffer.data())->User.Sid, &text)) {
        return {};
    }
    const std::wstring sid(text);
    LocalFree(text);
    return sid;
}

/// Makes the change and waits for it. Returns a Windows error code, or one of the network functions (NERR_...).
/// ERROR_CANCELLED: the user said no to Windows' question. Do not call it on the thread of the user interface.
inline DWORD changeAccounts(HWND window, const std::wstring &program, const AccountsRequest &request)
{
    std::wstring message(1, L'\0');
    for (const auto &field : request) {
        if (field.find(L'\0') != std::wstring::npos) {
            return ERROR_INVALID_PARAMETER;
        }
        message += field;
        message += L'\0';
    }
    const DWORD bytes = DWORD(message.size() * sizeof(wchar_t));
    struct Wipe {
        std::wstring &text;
        ~Wipe()
        {
            SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t));
        }
    } wipe{message};
    if (request.empty() || bytes > AccountsRequestBytes) {
        return ERROR_INVALID_PARAMETER;
    }
    message[0] = wchar_t(message.size() - 1);

    GUID guid;
    if (FAILED(CoCreateGuid(&guid))) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    wchar_t id[AccountsPipeIdLength + 1] = {};
    const auto raw = reinterpret_cast<const BYTE *>(&guid);
    for (size_t i = 0; i < sizeof(guid); ++i) {
        swprintf_s(id + i * 2, 3, L"%02x", raw[i]);
    }

    // Only this user and administrators: on a standard account, the helper runs as the administrator who allowed it.
    const std::wstring sid = currentUserSid();
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (sid.empty()
        || !ConvertStringSecurityDescriptorToSecurityDescriptorW((L"D:P(A;;GA;;;" + sid + L")(A;;GR;;;BA)").c_str(), SDDL_REVISION_1, &descriptor, nullptr)) {
        return ERROR_ACCESS_DENIED;
    }
    SECURITY_ATTRIBUTES security{sizeof(security), descriptor, FALSE};
    const UniqueHandle pipe(CreateNamedPipeW((std::wstring(AccountsPipePrefix) + id).c_str(),
                                             PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
                                             PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                             1,
                                             AccountsRequestBytes,
                                             0,
                                             0,
                                             &security));
    const DWORD pipeError = GetLastError();
    LocalFree(descriptor);
    if (pipe.get() == INVALID_HANDLE_VALUE) {
        return pipeError;
    }

    const UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) {
        return GetLastError();
    }
    OVERLAPPED io{};
    io.hEvent = event.get();
    bool connected = false;
    if (!ConnectNamedPipe(pipe.get(), &io)) {
        const DWORD error = GetLastError();
        if (error == ERROR_PIPE_CONNECTED) {
            connected = true;
        } else if (error != ERROR_IO_PENDING) {
            return error;
        }
    }
    // Windows must not write to `io` after this function has ended
    struct Finish {
        HANDLE pipe;
        OVERLAPPED &io;
        ~Finish()
        {
            DWORD ignored = 0;
            if (CancelIoEx(pipe, &io)) {
                GetOverlappedResult(pipe, &io, &ignored, TRUE);
            }
        }
    } finish{pipe.get(), io};

    SHELLEXECUTEINFOW start{};
    start.cbSize = sizeof(start);
    start.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    start.hwnd = window;
    start.lpVerb = L"runas";
    start.lpFile = program.c_str();
    start.lpParameters = id;
    start.nShow = SW_HIDE;
    if (!ShellExecuteExW(&start)) {
        return GetLastError();
    }
    const UniqueHandle process(start.hProcess);
    if (!process) {
        return ERROR_GEN_FAILURE;
    }

    if (!connected) {
        const HANDLE either[] = {event.get(), process.get()};
        const DWORD which = WaitForMultipleObjects(2, either, FALSE, 60000);
        if (which == WAIT_OBJECT_0 + 1) { // it ended without asking what to do
            DWORD code = ERROR_GEN_FAILURE;
            GetExitCodeProcess(process.get(), &code);
            return code ? code : ERROR_GEN_FAILURE;
        }
        if (which != WAIT_OBJECT_0) {
            return ERROR_TIMEOUT;
        }
    }
    // Nobody else gets the request
    ULONG client = 0;
    if (!GetNamedPipeClientProcessId(pipe.get(), &client) || client != GetProcessId(process.get())) {
        return ERROR_ACCESS_DENIED;
    }
    ResetEvent(event.get());
    DWORD written = 0;
    if (!WriteFile(pipe.get(), message.data(), bytes, nullptr, &io) && GetLastError() != ERROR_IO_PENDING) {
        return GetLastError();
    }
    if (WaitForSingleObject(event.get(), 10000) != WAIT_OBJECT_0 || !GetOverlappedResult(pipe.get(), &io, &written, FALSE) || written != bytes) {
        return ERROR_WRITE_FAULT;
    }

    DWORD code = ERROR_GEN_FAILURE;
    if (WaitForSingleObject(process.get(), 60000) != WAIT_OBJECT_0) {
        return ERROR_TIMEOUT;
    }
    // After its question, Windows may activate the window behind ours. The helper has allowed this.
    if (window && GetForegroundWindow() != window) {
        SetForegroundWindow(window);
    }
    return GetExitCodeProcess(process.get(), &code) ? code : GetLastError();
}
}

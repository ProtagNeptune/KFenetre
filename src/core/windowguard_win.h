// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "hiddenwindows_win.h"

#include <windows.h>

#include <cwchar>
#include <string>
#include <vector>

namespace kfenetre
{

/// A second, tiny process (kfenetre-ctl) that shows the window again if kfenetre-wm ends or hangs while it has hidden one.
/// Without a living guard, kfenetre-wm hides nothing.
class WindowGuard
{
public:
    static constexpr wchar_t kArgument[] = L"--guard-windows";

    explicit WindowGuard(std::wstring program)
        : m_program(std::move(program))
    {
        SECURITY_ATTRIBUTES inherited{sizeof(inherited), nullptr, TRUE};
        m_hiding = CreateEventW(&inherited, TRUE, FALSE, nullptr);
        m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &inherited, PAGE_READWRITE, 0, sizeof(LONG), nullptr);
        m_beat = m_mapping ? static_cast<LONG *>(MapViewOfFile(m_mapping, FILE_MAP_WRITE, 0, 0, sizeof(LONG))) : nullptr;
        DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &m_self, SYNCHRONIZE, TRUE, 0);
    }

    ~WindowGuard()
    {
        if (m_guard) {
            TerminateProcess(m_guard, 0); // nothing is hidden any more
            CloseHandle(m_guard);
        }
        if (m_beat) {
            UnmapViewOfFile(m_beat);
        }
        for (const HANDLE handle : {m_mapping, m_hiding, m_self}) {
            if (handle) {
                CloseHandle(handle);
            }
        }
    }
    WindowGuard(const WindowGuard &) = delete;
    WindowGuard &operator=(const WindowGuard &) = delete;

    /// Starts the guard if there is none
    bool isReady()
    {
        if (m_guard && WaitForSingleObject(m_guard, 0) == WAIT_TIMEOUT) {
            return true;
        }
        if (m_guard) {
            CloseHandle(m_guard);
            m_guard = nullptr;
        }
        return m_beat && m_hiding && m_self && start();
    }

    /// Before the first window is hidden, and after the last one is back
    void setHiding(bool hiding)
    {
        beat();
        hiding ? SetEvent(m_hiding) : ResetEvent(m_hiding);
    }

    /// At least once a second while a window is hidden
    void beat()
    {
        InterlockedIncrement(m_beat);
    }

    /// The guard process. `arguments` are the ones after kArgument.
    static int run(const wchar_t *const *arguments, int count)
    {
        if (count != 3) {
            return 2;
        }
        const auto handle = [arguments](int i) {
            return reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(std::wcstoull(arguments[i], nullptr, 16)));
        };
        const HANDLE process = handle(0);
        const HANDLE hiding = handle(1);
        const auto *const beat = static_cast<const volatile LONG *>(MapViewOfFile(handle(2), FILE_MAP_READ, 0, 0, sizeof(LONG)));
        if (!beat) {
            return 2;
        }
        const HANDLE both[] = {process, hiding};
        constexpr int kPatience = 12; // quarters of a second
        while (WaitForMultipleObjects(2, both, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            LONG last = *beat;
            int still = 0;
            while (WaitForSingleObject(hiding, 0) == WAIT_OBJECT_0 && WaitForSingleObject(process, 250) == WAIT_TIMEOUT) {
                const LONG now = *beat;
                still = now == last ? still + 1 : 0;
                last = now;
                if (still >= kPatience && still % kPatience == 0) {
                    HiddenWindow::showAll(); // it hangs
                }
            }
        }
        for (int i = 0; i < 120 && !HiddenWindow::showAll(); ++i) { // Explorer may be starting just now
            Sleep(500);
        }
        return 0;
    }

private:
    bool start()
    {
        wchar_t command[1024];
        const int length = std::swprintf(command, std::size(command), L"\"%ls\" %ls %llx %llx %llx", m_program.c_str(), kArgument, static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(m_self)),
                                         static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(m_hiding)), static_cast<unsigned long long>(reinterpret_cast<UINT_PTR>(m_mapping)));
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<char> memory(size);
        const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.data());
        if (length <= 0 || !InitializeProcThreadAttributeList(list, 1, 0, &size)) {
            return false;
        }
        HANDLE handles[] = {m_self, m_hiding, m_mapping}; // only these, not our log and our windows
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.lpAttributeList = list;
        PROCESS_INFORMATION process{};
        const bool started = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles), nullptr, nullptr)
            && CreateProcessW(m_program.c_str(), command, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process);
        DeleteProcThreadAttributeList(list);
        if (started) {
            CloseHandle(process.hThread);
            m_guard = process.hProcess;
        }
        return started;
    }

    std::wstring m_program;
    HANDLE m_self = nullptr;
    HANDLE m_hiding = nullptr;
    HANDLE m_mapping = nullptr;
    LONG *m_beat = nullptr;
    HANDLE m_guard = nullptr;
};

} // namespace kfenetre

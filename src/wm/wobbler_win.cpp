// SPDX-License-Identifier: GPL-2.0-or-later
#include "wobbler_win.h"

#include "livepicture_win.h"
#include "windowguard_win.h"

#include <memory>

namespace kfenetre::wm
{

namespace
{
constexpr UINT kStart = WM_APP + 1;
constexpr UINT kRelease = WM_APP + 2;
constexpr double kLongest = 3000; ///< milliseconds after the user let go. The movement normally ends in less than one second.

double now()
{
    static const double perMillisecond = [] {
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        return double(frequency.QuadPart) / 1000;
    }();
    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    return double(counter.QuadPart) / perMillisecond;
}

/// The user wants no animations, or they would cost too much here
bool isUnwanted()
{
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    SYSTEM_POWER_STATUS power{};
    return !animations || GetSystemMetrics(SM_REMOTESESSION) || (GetSystemPowerStatus(&power) && power.SystemStatusFlag == 1);
}

std::wstring guardProgram()
{
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
    return path.substr(0, path.find_last_of(L"\\/") + 1) + L"kfenetre-ctl.exe";
}

class Effect
{
public:
    explicit Effect(int level)
        : m_mesh(level)
        , m_guard(guardProgram())
    {
        m_guard.isReady(); // starts it now, so that the first window does not have to wait for it
    }
    ~Effect()
    {
        finish();
    }

    bool isValid() const
    {
        return m_picture.isValid();
    }
    bool isActive() const
    {
        return m_window != nullptr;
    }

    void start(HWND window)
    {
        POINT pointer{};
        GetCursorPos(&pointer);
        if (window != m_window) {
            finish();
            if (!IsWindow(window) || IsIconic(window) || isUnwanted() || HiddenWindow::isHidden(window) || !m_guard.isReady() || !m_picture.show(window)) {
                m_picture.hide();
                return;
            }
            m_window = window;
            const Rect rect = m_picture.sourceRect();
            m_mesh.reset(rect);
            m_picture.bend(m_mesh);
            m_picture.commit();
            m_picture.waitForCommit(); // the picture is there before the window goes
            m_guard.setHiding(true);
            if (!HiddenWindow::hide(window)) {
                finish();
                return;
            }
            m_last = now();
        }
        m_released = 0;
        m_mesh.grab(pointer.x, pointer.y, m_picture.sourceRect());
    }

    void release(HWND window)
    {
        if (window == m_window && m_window) {
            m_mesh.release();
            m_released = now();
        }
    }

    void tick()
    {
        m_guard.beat();
        if (!IsWindow(m_window) || !IsWindowVisible(m_window) || IsIconic(m_window) || (m_released > 0 && now() - m_released > kLongest)) {
            finish();
            return;
        }
        // Another size, for example because it was maximized: the same movement with a new picture
        if (!m_picture.fits() && !m_picture.show(m_window)) {
            finish();
            return;
        }
        const double time = now();
        const bool moving = m_mesh.advance(time - m_last, m_picture.sourceRect());
        m_last = time;
        if (!moving) {
            finish();
            return;
        }
        m_picture.bend(m_mesh);
        m_picture.commit();
    }

private:
    void finish()
    {
        if (!m_window) {
            return;
        }
        if (IsWindow(m_window) && m_picture.isValid()) { // exactly over the window
            m_mesh.reset(m_picture.sourceRect());
            m_picture.bend(m_mesh);
            m_picture.commit();
            for (int i = 0; i < 20 && !HiddenWindow::show(m_window); ++i) {
                Sleep(50);
            }
            m_picture.waitForCommit();
            DwmFlush();
        }
        m_picture.hide();
        if (!HiddenWindow::isHidden(m_window)) { // otherwise the guard goes on trying
            m_guard.setHiding(false);
        }
        m_window = nullptr;
    }

    LivePicture m_picture;
    WobblyMesh m_mesh;
    WindowGuard m_guard;
    HWND m_window = nullptr;
    double m_last = 0;
    double m_released = 0;
};

/// The next time that Windows puts a picture together
void waitForNextFrame()
{
    static const auto wait = reinterpret_cast<DWORD(WINAPI *)(UINT, const HANDLE *, DWORD)>(
        reinterpret_cast<void *>(GetProcAddress(LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), "DCompositionWaitForCompositorClock")));
    if (!wait || wait(0, nullptr, 50) == WAIT_FAILED) {
        Sleep(8);
    }
}
} // namespace

Wobbler::Wobbler(int level)
{
    const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    m_thread = std::thread(&Wobbler::run, this, level, ready);
    m_threadId = GetThreadId(m_thread.native_handle());
    WaitForSingleObject(ready, INFINITE); // messages get lost before its queue exists
    CloseHandle(ready);
}

Wobbler::~Wobbler()
{
    PostThreadMessageW(m_threadId, WM_QUIT, 0, 0);
    m_thread.join();
}

void Wobbler::start(HWND window)
{
    PostThreadMessageW(m_threadId, kStart, WPARAM(window), 0);
}

void Wobbler::release(HWND window)
{
    PostThreadMessageW(m_threadId, kRelease, WPARAM(window), 0);
}

void Wobbler::run(int level, HANDLE ready)
{
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    SetEvent(ready);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    struct Com { // for HiddenWindow: once for the whole thread is faster
        Com() { CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); }
        ~Com() { CoUninitialize(); }
    } com;
    Effect effect(level);
    for (;;) {
        while (effect.isActive() ? PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) : GetMessageW(&message, nullptr, 0, 0) >= 0) {
            if (message.message == WM_QUIT) {
                return;
            }
            if (message.message == kStart) {
                effect.start(HWND(message.wParam));
            } else if (message.message == kRelease) {
                effect.release(HWND(message.wParam));
            } else {
                DispatchMessageW(&message);
            }
        }
        waitForNextFrame();
        if (effect.isActive()) {
            effect.tick();
        }
    }
}

} // namespace kfenetre::wm

// SPDX-License-Identifier: LGPL-2.0-or-later
// kfenetre-globalaccel: host for KDE's global shortcut daemon (KGlobalAccelD) on Windows.
// KDE normally gets key events from KWin or the X server; here a WH_KEYBOARD_LL hook feeds them in and
// swallows a key only when it belongs to an active shortcut.
//
// Windows sends every key of the session through the hook and waits for its answer, so the hook has a thread of its
// own that does nothing else. That thread knows the active shortcuts (GlobalKeyEngine) and decides alone. The main
// thread runs KGlobalAccelD, which reads and writes files, talks D-Bus and starts programs. It only ever hears about
// keys that belong to a shortcut. Other keys are not passed on, stored or logged.

#include "globalkeys.h"

#include <kglobalacceld.h>

#include <KConfig>
#include <KConfigGroup>

#include <QApplication>
#include <QChar>
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QDebug>
#include <QKeySequence>
#include <QTimer>

#include <array>
#include <cstdio>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "sessionconfig_win.h"
#include "sessionmutex_win.h"
#undef interface // objbase.h: clashes with QDBusConnection::interface()

namespace
{
namespace keys = kfenetre::keys;
using kfenetre::GlobalKeyEngine;
using kfenetre::KeyDecision;
using kfenetre::KeyNames;
using SequenceSet = std::set<GlobalKeyEngine::Sequence>;

static_assert(keys::Shift == int(Qt::ShiftModifier) && keys::Control == int(Qt::ControlModifier) && keys::Alt == int(Qt::AltModifier)
              && keys::Meta == int(Qt::MetaModifier));
static_assert(keys::Escape == int(Qt::Key_Escape) && keys::Tab == int(Qt::Key_Tab) && keys::Return == int(Qt::Key_Return)
              && keys::Delete == int(Qt::Key_Delete) && keys::Pause == int(Qt::Key_Pause) && keys::Print == int(Qt::Key_Print)
              && keys::Home == int(Qt::Key_Home) && keys::Left == int(Qt::Key_Left) && keys::Up == int(Qt::Key_Up)
              && keys::Right == int(Qt::Key_Right) && keys::Down == int(Qt::Key_Down) && keys::MetaKey == int(Qt::Key_Meta)
              && keys::F4 == int(Qt::Key_F4));

constexpr ULONG_PTR kOwnInput = 0x4B46454E; // marks the keys this program sends
constexpr UINT kSequencesMessage = WM_APP + 1; // lParam: SequenceSet *, owned by the receiver
constexpr DWORD kCheckHookMs = 30'000;
constexpr DWORD kSilenceMs = 60'000;

// ---- hook thread -------------------------------------------------------------------------------------------------

struct Layout {
    std::array<KeyNames, 256> names;
    bool hasAltGr = false;
};

HHOOK g_hook = nullptr;
GlobalKeyEngine g_engine;
std::map<HKL, Layout> g_layouts;
DWORD g_lastEventAt = 0;
DWORD g_installedAt = 0;
// set before the thread starts
QObject *g_mainThread = nullptr;
void (*g_dispatch)(const KeyDecision &) = nullptr;
bool g_acceptInjected = false; // KFENETRE_ACCEPT_INJECTED=1: lets automated tests drive shortcuts

/// Presses and releases an unassigned key. Windows opens the Start menu when Win is released and nothing else was
/// pressed meanwhile, and programs open their menu bar the same way for Alt. A key that the hook swallowed does not
/// count as pressed, so without this Win+1 would also open the Start menu.
void sendMaskKey()
{
    INPUT in[2] = {};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = 0xFF;
    in[0].ki.dwExtraInfo = in[1].ki.dwExtraInfo = kOwnInput;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

/// Keys that mean the same in every layout.
KeyNames fixedNames(DWORD vk, bool extended)
{
    const auto numpad = [](int key) {
        KeyNames names;
        names.base = key | int(Qt::KeypadModifier); // how System Settings records it
        names.fallback = key;
        return names;
    };
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        return numpad(Qt::Key_0 + int(vk - VK_NUMPAD0));
    }
    KeyNames names;
    if (vk >= VK_F1 && vk <= VK_F24) {
        names.base = Qt::Key_F1 + int(vk - VK_F1);
        return names;
    }
    switch (vk) {
    case VK_ADD: return numpad(Qt::Key_Plus);
    case VK_SUBTRACT: return numpad(Qt::Key_Minus);
    case VK_MULTIPLY: return numpad(Qt::Key_Asterisk);
    case VK_DIVIDE: return numpad(Qt::Key_Slash);
    case VK_RETURN:
        if (extended) {
            names = numpad(Qt::Key_Enter);
            names.fallback = Qt::Key_Return;
            return names;
        }
        names.base = Qt::Key_Return;
        break;
    case VK_SPACE: names.base = Qt::Key_Space; break;
    case VK_ESCAPE: names.base = Qt::Key_Escape; break;
    case VK_TAB: names.base = Qt::Key_Tab; break;
    case VK_BACK: names.base = Qt::Key_Backspace; break;
    case VK_DELETE: names.base = Qt::Key_Delete; break;
    case VK_INSERT: names.base = Qt::Key_Insert; break;
    case VK_HOME: names.base = Qt::Key_Home; break;
    case VK_END: names.base = Qt::Key_End; break;
    case VK_PRIOR: names.base = Qt::Key_PageUp; break;
    case VK_NEXT: names.base = Qt::Key_PageDown; break;
    case VK_LEFT: names.base = Qt::Key_Left; break;
    case VK_RIGHT: names.base = Qt::Key_Right; break;
    case VK_UP: names.base = Qt::Key_Up; break;
    case VK_DOWN: names.base = Qt::Key_Down; break;
    case VK_SNAPSHOT: names.base = Qt::Key_Print; break;
    case VK_PAUSE: names.base = Qt::Key_Pause; break;
    case VK_SCROLL: names.base = Qt::Key_ScrollLock; break;
    case VK_APPS: names.base = Qt::Key_Menu; break;
    case VK_VOLUME_MUTE: names.base = Qt::Key_VolumeMute; break;
    case VK_VOLUME_DOWN: names.base = Qt::Key_VolumeDown; break;
    case VK_VOLUME_UP: names.base = Qt::Key_VolumeUp; break;
    case VK_MEDIA_PLAY_PAUSE: names.base = Qt::Key_MediaTogglePlayPause; break;
    case VK_MEDIA_STOP: names.base = Qt::Key_MediaStop; break;
    case VK_MEDIA_NEXT_TRACK: names.base = Qt::Key_MediaNext; break;
    case VK_MEDIA_PREV_TRACK: names.base = Qt::Key_MediaPrevious; break;
    default: break;
    }
    return names;
}

int upperKey(unsigned character)
{
    return int(QChar::toUpper(char32_t(character)));
}

/// Reads what is printed on the keys. MapVirtualKeyEx and VkKeyScanEx only look things up, unlike ToUnicode, which
/// would eat the accent of a dead key that the user is typing.
Layout readLayout(HKL hkl)
{
    Layout layout;
    for (UINT vk = 1; vk < layout.names.size(); ++vk) {
        if (fixedNames(vk, false).base) {
            continue;
        }
        KeyNames &names = layout.names[vk];
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
            names.fallback = int(vk); // Qt::Key_A.. / Key_0.. share ASCII codes
        }
        const UINT character = MapVirtualKeyExW(vk, MAPVK_VK_TO_CHAR, hkl) & 0xFFFF; // the top bit marks a dead key
        if (character > ' ') {
            names.base = upperKey(character);
        }
    }
    const auto scan = [&layout, hkl](unsigned first, unsigned last) {
        for (unsigned character = first; character <= last; ++character) {
            const SHORT found = VkKeyScanExW(WCHAR(character), hkl);
            if (found == -1) {
                continue;
            }
            const unsigned vk = LOBYTE(found);
            const unsigned state = HIBYTE(found); // 1 Shift, 2 Ctrl, 4 Alt
            if ((state & 6) == 6) {
                layout.hasAltGr = true;
            }
            if (fixedNames(vk, false).base) {
                continue;
            }
            KeyNames &names = layout.names[vk];
            const int key = upperKey(character);
            if (state == 1 && !names.shifted && key != names.base) {
                names.shifted = key;
            } else if (state == 0 && character > 0x7F && names.base == names.fallback) {
                names.base = key; // Cyrillic, Greek...: MapVirtualKeyEx only gives the Latin letter
            }
        }
    };
    scan(0x21, 0x17F); // Latin
    scan(0x370, 0x4FF); // Greek, Cyrillic
    for (KeyNames &names : layout.names) {
        if (names.shifted == names.base) {
            names.shifted = 0; // a capital letter: Win+Shift+A is not Win+A
        }
    }
    return layout;
}

/// The layout of the window that gets the keys. Windows can have a different one in each window.
const Layout &currentLayout()
{
    const HWND window = GetForegroundWindow();
    HKL hkl = GetKeyboardLayout(window ? GetWindowThreadProcessId(window, nullptr) : 0);
    if (!hkl) {
        hkl = GetKeyboardLayout(0);
    }
    auto it = g_layouts.find(hkl);
    if (it == g_layouts.end()) {
        it = g_layouts.emplace(hkl, readLayout(hkl)).first; // a few milliseconds, once per layout
    }
    return it->second;
}

bool isDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

LRESULT CALLBACK keyboardProc(int code, WPARAM wp, LPARAM lp)
{
    if (code != HC_ACTION) {
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    const auto &kb = *reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
    g_lastEventAt = GetTickCount();
    if (kb.dwExtraInfo == kOwnInput && (kb.flags & LLKHF_INJECTED)) {
        return CallNextHookEx(nullptr, code, wp, lp);
    }

    kfenetre::KeyPress key;
    key.vk = kb.vkCode;
    key.down = (kb.flags & LLKHF_UP) == 0;
    key.injected = (kb.flags & LLKHF_INJECTED) && !g_acceptInjected;
    key.timeMs = kb.time;
    // The hook runs before Windows updates this state, so it is the state before this event.
    key.leftMeta = isDown(VK_LWIN);
    key.rightMeta = isDown(VK_RWIN);
    key.shift = isDown(VK_SHIFT);
    key.control = isDown(VK_CONTROL);
    key.alt = isDown(VK_MENU);
    if (key.down && !key.injected) {
        key.names = fixedNames(kb.vkCode, (kb.flags & LLKHF_EXTENDED) != 0);
        if (key.leftMeta || key.rightMeta || key.control || key.alt) {
            const Layout &layout = currentLayout();
            key.altGr = layout.hasAltGr && isDown(VK_RMENU);
            if (!key.names.base && kb.vkCode < layout.names.size()) {
                key.names = layout.names[kb.vkCode];
            }
        }
    }

    const KeyDecision decision = g_engine.onKey(key);
    if (decision.mask) {
        sendMaskKey(); // enters this function again, so the engine must be done with this key
    }
    if (decision.event != KeyDecision::Event::None) {
        QMetaObject::invokeMethod(
            g_mainThread,
            [decision] {
                g_dispatch(decision);
            },
            Qt::QueuedConnection);
    }
    return decision.swallow ? 1 : CallNextHookEx(nullptr, code, wp, lp);
}

void installHook()
{
    // New one first, so that a failure keeps the old one. No key can arrive in between: both use this thread.
    if (HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, GetModuleHandleW(nullptr), 0)) {
        if (g_hook) {
            UnhookWindowsHookEx(g_hook);
        }
        g_hook = hook;
    } else {
        qWarning() << "kfenetre-globalaccel: keyboard hook failed" << GetLastError();
    }
    g_installedAt = GetTickCount();
}

/// Windows removes a hook that was too slow several times (a PC short of memory, a debugger) without telling anyone.
/// When the PC is in use but no key arrives for a minute, the user may simply be using the mouse, but setting the
/// hook again costs nothing.
void checkHook()
{
    const DWORD now = GetTickCount();
    LASTINPUTINFO input{};
    input.cbSize = sizeof(input);
    const bool inUse = GetLastInputInfo(&input) && now - input.dwTime < kCheckHookMs;
    if (!g_hook || (inUse && now - g_lastEventAt > kSilenceMs && now - g_installedAt > kSilenceMs)) {
        installHook();
    }
}

void hookThread(std::promise<DWORD> ready)
{
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // creates the message queue
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); // every key waits for this thread
    g_lastEventAt = GetTickCount();
    currentLayout();
    installHook();
    SetTimer(nullptr, 0, kCheckHookMs, nullptr);
    ready.set_value(GetCurrentThreadId());
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!msg.hwnd && msg.message == kSequencesMessage) {
            const std::unique_ptr<SequenceSet> sequences(reinterpret_cast<SequenceSet *>(msg.lParam));
            g_engine.setSequences(std::move(*sequences));
        } else if (!msg.hwnd && msg.message == WM_TIMER) {
            checkHook();
        } else {
            DispatchMessageW(&msg);
        }
    }
    if (g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
}

// ---- main thread -------------------------------------------------------------------------------------------------

KGlobalAccelD *g_daemon = nullptr;

void dispatch(const KeyDecision &decision)
{
    if (!g_daemon || decision.chords.empty()) {
        return;
    }
    const int chord = decision.chords.back();
    switch (decision.event) {
    case KeyDecision::Event::None:
        break;
    case KeyDecision::Event::MetaTap:
        // As KWin reports it: the modifier-only shortcut triggers on the release
        g_daemon->keyEvent(Qt::Key_Meta, ShortcutKeyState::Pressed);
        g_daemon->keyEvent(int(Qt::Key_Meta) | int(Qt::MetaModifier), ShortcutKeyState::Released);
        break;
    case KeyDecision::Event::Pressed:
        g_daemon->keyEvent(0, ShortcutKeyState::Pressed); // forget earlier keys: the sequence is complete
        for (const int part : decision.chords) {
            g_daemon->keyEvent(part, ShortcutKeyState::Pressed);
        }
        break;
    case KeyDecision::Event::Repeated:
        g_daemon->keyEvent(chord, ShortcutKeyState::Repeated);
        break;
    case KeyDecision::Event::Released:
        g_daemon->keyEvent(chord, ShortcutKeyState::Released);
        break;
    }
}

bool belongsToWindows(const QKeySequence &sequence)
{
    static const kfenetre::Mode mode = kfenetre::currentMode();
    if (sequence.count() != 1) {
        return false;
    }
    const int chord = sequence[0].toCombined();
    // The option can change while this program runs
    return kfenetre::belongsToWindows(chord, mode) && !(kfenetre::belongsToWindowManager(chord) && kfenetre::SessionConfig::windowManager());
}

/// Earlier builds saved Plasma's shortcuts as "none" when plasmashell started faster than this program, and took some
/// of Windows' combinations. Forget those entries once, so that plasmashell registers them again.
void repairOldDefaults()
{
    KConfig own(QStringLiteral("kfenetrerc"), KConfig::SimpleConfig);
    KConfigGroup state = own.group(QStringLiteral("Shortcuts"));
    if (state.readEntry("OldDefaultsRepaired", false)) {
        return;
    }
    KConfig config(QStringLiteral("kglobalshortcutsrc"), KConfig::SimpleConfig);
    KConfigGroup shell = config.group(QStringLiteral("plasmashell"));
    const QStringList names = shell.keyList();
    for (const QString &name : names) {
        const QStringList entry = shell.readEntry(name, QStringList());
        if (entry.size() != 3) { // active, default, title
            continue;
        }
        if (entry.at(0) == QLatin1String("none") || belongsToWindows(QKeySequence::fromString(entry.at(0), QKeySequence::PortableText))) {
            shell.deleteEntry(name);
        }
    }
    config.sync();
    state.writeEntry("OldDefaultsRepaired", true);
    own.sync();
}

/// Ends the program right after main, once all objects in main are gone. Otherwise Windows ends the D-Bus thread of Qt first,
/// then a static object of a KDE library waits for that thread forever, and the dead program keeps its place on the bus.
struct EndAfterMain {
    int code = 0;
    ~EndAfterMain()
    {
        std::fflush(nullptr);
        TerminateProcess(GetCurrentProcess(), UINT(code));
    }
};
}

int main(int argc, char **argv)
{
    if (!kfenetre::claimSessionInstance(kfenetre::kGlobalAccelInstance)) {
        return 1;
    }
    EndAfterMain end; // before all other objects, so that it goes last
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setQuitLockEnabled(false); // or the end of the first job, such as starting KRunner, would end this program
    app.setApplicationName(QStringLiteral("kglobalaccel"));

    repairOldDefaults();

    KGlobalAccelD daemon;
    daemon.setSystemShortcutFilter([](const QKeySequence &sequence) {
        return belongsToWindows(sequence);
    });
    if (!daemon.init()) {
        qCritical() << "kfenetre-globalaccel: could not register org.kde.kglobalaccel (is another instance running?)";
        end.code = 1;
        return end.code;
    }
    g_daemon = &daemon;

    QObject mainThread; // events of the hook arrive here
    g_mainThread = &mainThread;
    g_dispatch = &dispatch;
    g_acceptInjected = qEnvironmentVariableIntValue("KFENETRE_ACCEPT_INJECTED") != 0;
    std::promise<DWORD> ready;
    std::future<DWORD> started = ready.get_future();
    std::thread hook(hookThread, std::move(ready));
    const DWORD hookThreadId = started.get();

    // Give the hook thread the shortcuts now, and again after every change (once for a group of changes)
    QTimer publish;
    publish.setSingleShot(true);
    publish.setInterval(0);
    QObject::connect(&publish, &QTimer::timeout, &publish, [&daemon, hookThreadId] {
        auto sequences = std::make_unique<SequenceSet>();
        const QList<QKeySequence> active = daemon.activeKeySequences();
        for (const QKeySequence &sequence : active) {
            GlobalKeyEngine::Sequence chords;
            for (int i = 0; i < sequence.count(); ++i) {
                chords.push_back(sequence[i].toCombined());
            }
            if (!chords.empty()) {
                sequences->insert(std::move(chords));
            }
        }
        if (PostThreadMessageW(hookThreadId, kSequencesMessage, 0, reinterpret_cast<LPARAM>(sequences.get()))) {
            sequences.release();
        }
    });
    QObject::connect(&daemon, &KGlobalAccelD::activeKeySequencesChanged, &publish, qOverload<>(&QTimer::start));
    publish.start();

    // plasmashell and kfenetre-wm take back their shortcuts when they quit, but not when they crash. Without them, the keys must
    // reach Windows: Win must open the Start menu, and Win and an arrow key must snap. They register them again when they are back.
    const QString shellService = QStringLiteral("org.kde.plasmashell");
    const QString windowManagerService = QStringLiteral("org.kfenetre.WindowManager");
    QDBusServiceWatcher watcher;
    watcher.setConnection(QDBusConnection::sessionBus());
    watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    watcher.setWatchedServices({shellService, windowManagerService});
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceUnregistered, &daemon, [&daemon, shellService](const QString &service) {
        const QString component = service == shellService ? QStringLiteral("plasmashell") : QStringLiteral("kwin");
        const QList<QStringList> actions = daemon.allActionsForComponent({component, QString(), QString(), QString()});
        for (const QStringList &action : actions) {
            daemon.setInactive(action);
        }
        qInfo().noquote() << "kfenetre-globalaccel:" << service << "left the bus: its shortcuts are off";
    });

    end.code = app.exec();

    PostThreadMessageW(hookThreadId, WM_QUIT, 0, 0);
    hook.join();
    g_daemon = nullptr;
    return end.code;
}

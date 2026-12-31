// SPDX-License-Identifier: GPL-2.0-or-later
// See toastmirror.h for the origin and the privacy rules.
#include "toastmirror.h"

#include "toastrules.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QMetaObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

// After all Qt headers: Qt D-Bus removes the macro "interface", which the headers of COM need
#include "toastconfig_win.h"
#include <windows.h>
#include <unknwn.h>
#include <shlobj.h>
#include <shobjidl_core.h>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>

#undef interface // COM defines it as "struct", but QDBusConnection has a function with this name

#include <chrono>
#include <iterator>
#include <utility>

namespace wun = winrt::Windows::UI::Notifications;
namespace wunm = winrt::Windows::UI::Notifications::Management;
namespace wss = winrt::Windows::Storage::Streams;

// The image-data hint of the notification specification: (iiibiiay)
struct SpecImage {
    int width = 0;
    int height = 0;
    int rowStride = 0;
    bool hasAlpha = true;
    int bitsPerSample = 8;
    int channels = 4;
    QByteArray data;
};
Q_DECLARE_METATYPE(SpecImage)

QDBusArgument &operator<<(QDBusArgument &arg, const SpecImage &image)
{
    arg.beginStructure();
    arg << image.width << image.height << image.rowStride << image.hasAlpha << image.bitsPerSample << image.channels << image.data;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SpecImage &image)
{
    arg.beginStructure();
    arg >> image.width >> image.height >> image.rowStride >> image.hasAlpha >> image.bitsPerSample >> image.channels >> image.data;
    arg.endStructure();
    return arg;
}

namespace
{
using namespace std::chrono_literals;

constexpr auto tick = 1s; // how often the cheap checks run
constexpr auto fullReadInterval = 10s; // the list is read at least this often
constexpr auto blindReadInterval = 3s; // the same when the file times below cannot be used
constexpr auto retryInterval = 10s;
constexpr auto undecidedInterval = 2s;
constexpr int undecidedChecks = 30; // about a minute to answer the question of Windows, if it asks one

QString serviceName()
{
    return QStringLiteral("org.freedesktop.Notifications");
}

QString servicePath()
{
    return QStringLiteral("/org/freedesktop/Notifications");
}

QString toQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), qsizetype(s.size()));
}

std::wstring exeDir()
{
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
    return path.substr(0, path.find_last_of(L"\\/"));
}

bool fileExists(const std::wstring &path)
{
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/// Time and size of a file, to notice changes. Zero if there is none.
quint64 fileStamp(const std::wstring &path)
{
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (path.empty() || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) {
        return 0;
    }
    const quint64 time = (quint64(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
    return time ^ (quint64(d.nFileSizeLow) << 20);
}

/// Reading the list costs Windows about 100 ms of processor time, so do it when Windows wrote to its own store of
/// notifications. Only the time and size of these undocumented files are looked at, they are never opened; if they
/// tell nothing, the regular reads still find every notification, later. The idea comes from winshell (enpaze).
quint64 storeStamp()
{
    wchar_t base[MAX_PATH * 2] = {};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, DWORD(std::size(base)));
    if (n == 0 || n >= std::size(base)) {
        return 0;
    }
    const std::wstring db = std::wstring(base, n) + L"\\Microsoft\\Windows\\Notifications\\wpndatabase.db";
    const quint64 store = fileStamp(db);
    const quint64 wal = fileStamp(db + L"-wal");
    return store || wal ? store * 31 + wal : 0;
}

QImage loadLogo(const winrt::Windows::ApplicationModel::AppDisplayInfo &info)
{
    try {
        const wss::RandomAccessStreamReference ref = info.GetLogo({64.0f, 64.0f});
        if (!ref) {
            return {};
        }
        const wss::IRandomAccessStreamWithContentType stream = ref.OpenReadAsync().get();
        const quint64 size = stream.Size();
        if (size == 0 || size > 4 * 1024 * 1024) {
            return {};
        }
        wss::DataReader reader(stream);
        const uint32_t loaded = reader.LoadAsync(uint32_t(size)).get();
        std::vector<uint8_t> bytes(loaded);
        reader.ReadBytes(bytes);
        QImage image;
        if (!image.loadFromData(bytes.data(), int(bytes.size()))) {
            return {};
        }
        if (image.width() > 256 || image.height() > 256) {
            image = image.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return image;
    } catch (...) {
        return {};
    }
}

QVariant imageHint(const QImage &logo)
{
    const QImage image = logo.convertToFormat(QImage::Format_RGBA8888);
    SpecImage s;
    s.width = image.width();
    s.height = image.height();
    s.rowStride = int(image.bytesPerLine());
    s.data = QByteArray(reinterpret_cast<const char *>(image.constBits()), image.sizeInBytes());
    return QVariant::fromValue(s);
}

/// Title and text. Buttons, pictures and the click target of a toast are not available to a listener.
void readText(const wun::UserNotification &n, ToastData &data)
{
    const wun::Notification notification = n.Notification();
    const wun::NotificationVisual visual = notification ? notification.Visual() : nullptr;
    if (!visual) {
        return;
    }
    wun::NotificationBinding binding = visual.GetBinding(wun::KnownNotificationBindings::ToastGeneric());
    if (!binding) { // the older templates
        const auto bindings = visual.Bindings();
        if (bindings && bindings.Size() > 0) {
            binding = bindings.GetAt(0);
        }
    }
    if (!binding) {
        return;
    }
    QStringList lines;
    for (const auto &element : binding.GetTextElements()) {
        const QString line = toQString(element.Text());
        if (!line.trimmed().isEmpty()) {
            lines.append(line);
        }
    }
    if (!lines.isEmpty()) {
        data.title = lines.takeFirst();
        data.body = lines.join(u'\n').toHtmlEscaped(); // Plasma reads markup in the body, not in the title
    }
}

/// Whether the shell can open this program by its AppUserModelID
bool canOpen(const QString &appId)
{
    const std::wstring id = appId.toStdWString();
    if (!kfenetre::isSafeAppId(id)) {
        return false;
    }
    winrt::com_ptr<IShellItem> item;
    return SUCCEEDED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, id.c_str(), IID_PPV_ARGS(item.put())));
}

/// kfenetre-appsync --launch also starts the programs of Plasma's launcher and brings their window to the front.
void openProgram(const QString &appId)
{
    const std::wstring id = appId.toStdWString();
    const std::wstring exe = exeDir() + L"\\kfenetre-appsync.exe";
    if (!kfenetre::isSafeAppId(id) || !fileExists(exe)) {
        return;
    }
    // The click went to Plasma, not to us. The process that sent the last input may put a window in the foreground,
    // and may pass that right on. 0xE8 is an unassigned key.
    INPUT input[2] = {};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = 0xE8;
    input[1] = input[0];
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, input, sizeof(INPUT));

    std::wstring cmd = L"\"" + exe + L"\" --launch \"" + id + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}
} // namespace

// ---- main thread --------------------------------------------------------------------------------------------------

ToastMirror::ToastMirror(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<SpecImage>();

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(serviceName(), servicePath(), serviceName(), QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint,QString)));
    bus.connect(serviceName(), servicePath(), serviceName(), QStringLiteral("NotificationClosed"), this, SLOT(onNotificationClosed(uint,uint)));

    auto *watcher = new QDBusServiceWatcher(serviceName(), bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &newOwner) {
        // another server counts its notifications from 1 again: the old numbers must not be used any more
        m_shown.clear();
        setServerPresent(!newOwner.isEmpty());
    });
    setServerPresent(bus.interface()->isServiceRegistered(serviceName()).value());

    // the bus ends with the session
    auto *busCheck = new QTimer(this);
    connect(busCheck, &QTimer::timeout, this, [] {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QCoreApplication::quit();
        }
    });
    busCheck->start(5000);

    requestAccess();
}

ToastMirror::~ToastMirror()
{
    {
        const std::lock_guard<std::mutex> g(m_lock);
        m_quit = true;
    }
    m_wake.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

/// Windows shows its question, if any, only when asked from a thread with a message loop.
void ToastMirror::requestAccess()
{
    try {
        const auto listener = wunm::UserNotificationListener::Current();
        if (listener.GetAccessStatus() != wunm::UserNotificationListenerAccessStatus::Allowed) {
            // The worker reads the answer, and also notices when the user changes it later in the Windows settings
            const auto request = listener.RequestAccessAsync();
        }
    } catch (...) {
        qWarning("kfenetre-toastmirror: could not ask Windows for access to notifications");
    }
    m_worker = std::thread([this] {
        workerLoop();
    });
}

void ToastMirror::setServerPresent(bool present)
{
    m_serverPresent = present;
    if (present) {
        if (m_noAccessPending) {
            showNoAccess();
        }
        wake();
    }
}

void ToastMirror::show(const QList<ToastData> &toasts)
{
    for (const ToastData &t : toasts) {
        QVariantMap hints;
        // always normal: "critical" would get through Plasma's "do not disturb"
        hints.insert(QStringLiteral("urgency"), QVariant::fromValue(uchar(1)));
        if (!t.logo.isNull()) {
            hints.insert(QStringLiteral("image-data"), imageHint(t.logo));
        }
        QStringList actions;
        if (canOpen(t.appId)) {
            actions << QStringLiteral("default") << i18nc("toast", "Open");
        }
        QDBusMessage call = QDBusMessage::createMethodCall(serviceName(), servicePath(), serviceName(), QStringLiteral("Notify"));
        call << t.appName << uint(0) << QString() << (t.title.isEmpty() ? t.appName : t.title) << t.body << actions << hints << int(-1);

        m_shown.insert(t.id, Shown{0, t.appId, false});
        auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
        connect(reply, &QDBusPendingCallWatcher::finished, this, [this, id = t.id](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusPendingReply<uint> answer = *w;
            const auto it = m_shown.find(id);
            if (it == m_shown.end()) {
                return;
            }
            if (answer.isError() || answer.value() == 0) {
                // Plasma refuses the same text twice within a second. Do not try again: it could show up twice.
                m_shown.erase(it);
                return;
            }
            if (it->gone) {
                m_shown.erase(it);
                closeInPlasma(answer.value());
                return;
            }
            it->plasmaId = answer.value();
        });
    }
}

void ToastMirror::closeInPlasma(uint plasmaId)
{
    QDBusMessage call = QDBusMessage::createMethodCall(serviceName(), servicePath(), serviceName(), QStringLiteral("CloseNotification"));
    call << plasmaId;
    QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

/// These are gone from Windows: read, dismissed there, or withdrawn by their program.
void ToastMirror::withdraw(const QList<quint32> &ids)
{
    for (const quint32 id : ids) {
        const auto it = m_shown.find(id);
        if (it == m_shown.end()) {
            continue;
        }
        if (it->plasmaId == 0) {
            it->gone = true;
            continue;
        }
        const uint plasmaId = it->plasmaId;
        m_shown.erase(it);
        closeInPlasma(plasmaId);
    }
}

void ToastMirror::withdrawAll()
{
    withdraw(m_shown.keys());
}

quint32 ToastMirror::windowsId(uint plasmaId) const
{
    for (auto it = m_shown.cbegin(); it != m_shown.cend(); ++it) {
        if (plasmaId != 0 && it->plasmaId == plasmaId) {
            return it.key();
        }
    }
    return 0;
}

void ToastMirror::onActionInvoked(uint plasmaId, const QString &action)
{
    const quint32 id = windowsId(plasmaId);
    if (id == 0 || action != QLatin1String("default")) {
        return;
    }
    const QString appId = m_shown.take(id).appId;
    openProgram(appId);
    removeFromWindows(id);
    closeInPlasma(plasmaId);
}

void ToastMirror::onNotificationClosed(uint plasmaId, uint reason)
{
    const quint32 id = windowsId(plasmaId);
    if (id == 0 || reason == 1) { // expired: it stays in Plasma's history, so it is not gone yet
        return;
    }
    m_shown.remove(id);
    if (reason == 2) { // the user closed it
        removeFromWindows(id);
    }
}

void ToastMirror::removeFromWindows(quint32 id)
{
    {
        const std::lock_guard<std::mutex> g(m_lock);
        m_toRemove.push_back(id);
    }
    m_wake.notify_all();
}

void ToastMirror::showNoAccess()
{
    if (!m_serverPresent) {
        m_noAccessPending = true;
        return;
    }
    m_noAccessPending = false;
    QDBusMessage call = QDBusMessage::createMethodCall(serviceName(), servicePath(), serviceName(), QStringLiteral("Notify"));
    call << QStringLiteral("KFenetre") << uint(0) << QStringLiteral("dialog-information")
         << i18nc("toast", "Windows notifications are not shown in Plasma")
         << i18nc("toast", "Windows does not give access to them. Allow it in the Windows settings, under Privacy & security, Notifications.").toHtmlEscaped()
         << QStringList() << QVariantMap() << int(-1);
    QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

// ---- worker thread ------------------------------------------------------------------------------------------------

void ToastMirror::wake()
{
    {
        const std::lock_guard<std::mutex> g(m_lock);
        m_changed = true;
    }
    m_wake.notify_all();
}

unsigned long ToastMirror::accessStatus()
{
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        const auto listener = wunm::UserNotificationListener::Current();
        switch (listener.GetAccessStatus()) {
        case wunm::UserNotificationListenerAccessStatus::Allowed:
            return kfenetre::ToastAccessAllowed + listener.GetNotificationsAsync(wun::NotificationKinds::Toast).get().Size();
        case wunm::UserNotificationListenerAccessStatus::Denied:
            return kfenetre::ToastAccessDenied;
        default:
            return kfenetre::ToastAccessUndecided;
        }
    } catch (...) {
        return kfenetre::ToastAccessError;
    }
}

void ToastMirror::workerLoop()
{
    using Clock = std::chrono::steady_clock;
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    {
        const std::wstring runtimeBin = exeDir();
        const std::wstring configFile = kfenetre::ToastConfig::file();
        quint64 configStamp = fileStamp(configFile);
        kfenetre::ToastConfig config = kfenetre::ToastConfig::read();
        kfenetre::ToastLedger ledger;
        QHash<QString, QImage> logos;
        wunm::UserNotificationListener listener{nullptr};
        winrt::event_token changedToken{};
        bool subscribed = false;
        bool triedSubscribe = false;
        bool toldNoAccess = false;
        int undecided = 0;
        bool waiting = false; // new ones, but no notification server
        bool again = false; // read once more at the next tick, in case the files changed before the list did
        quint64 lastStamp = 0;
        Clock::time_point lastRead{};

        for (;;) {
            std::vector<quint32> toRemove;
            bool changed = false;
            {
                const std::lock_guard<std::mutex> g(m_lock);
                if (m_quit) {
                    break;
                }
                toRemove.swap(m_toRemove);
                changed = std::exchange(m_changed, false);
            }

            if (const quint64 stamp = fileStamp(configFile); stamp != configStamp) {
                configStamp = stamp;
                config = kfenetre::ToastConfig::read();
            }
            if (!config.enabled) {
                QMetaObject::invokeMethod(this, [this] {
                    withdrawAll();
                    // give the messages to Plasma time to leave, and the answers of Plasma to arrive
                    QTimer::singleShot(500, qApp, &QCoreApplication::quit);
                }, Qt::QueuedConnection);
                break;
            }

            std::chrono::milliseconds pause = tick;
            try {
                if (!listener) {
                    listener = wunm::UserNotificationListener::Current();
                }
                const auto access = listener.GetAccessStatus();
                if (access != wunm::UserNotificationListenerAccessStatus::Allowed) {
                    // Without access the list is empty, which must not be taken for "all gone, start again"
                    ledger.reset();
                    const bool denied = access == wunm::UserNotificationListenerAccessStatus::Denied || ++undecided > undecidedChecks;
                    pause = denied ? retryInterval : undecidedInterval;
                    if (denied && !toldNoAccess) {
                        toldNoAccess = true;
                        QMetaObject::invokeMethod(this, [this] {
                            withdrawAll();
                            showNoAccess();
                        }, Qt::QueuedConnection);
                    }
                } else {
                    toldNoAccess = false;
                    undecided = 0;
                    if (!triedSubscribe) {
                        // Refused with 0x80070490 for a program without package identity. It only saves waiting.
                        triedSubscribe = true;
                        try {
                            changedToken = listener.NotificationChanged(
                                [this](const wunm::UserNotificationListener &, const wun::UserNotificationChangedEventArgs &) {
                                    wake();
                                });
                            subscribed = true;
                        } catch (...) {
                        }
                    }
                    for (const quint32 id : toRemove) {
                        try {
                            listener.RemoveNotification(id);
                        } catch (...) { // already gone
                        }
                    }

                    const quint64 stamp = storeStamp();
                    const auto now = Clock::now();
                    const bool stampChanged = stamp != lastStamp;
                    const bool due = changed || again || stampChanged || (waiting && m_serverPresent)
                        || now - lastRead >= (stamp ? Clock::duration(fullReadInterval) : Clock::duration(blindReadInterval));
                    if (due) {
                        again = stampChanged;
                        lastStamp = stamp;
                        lastRead = now;

                        const auto list = listener.GetNotificationsAsync(wun::NotificationKinds::Toast).get();
                        std::vector<kfenetre::ToastLedger::Toast> current;
                        std::vector<wun::UserNotification> items;
                        for (const auto &n : list) {
                            try {
                                current.push_back({n.Id(), n.CreationTime().time_since_epoch().count()});
                                items.push_back(n);
                            } catch (...) { // one bad notification must not hide the others
                            }
                        }
                        const auto changes = ledger.update(current, winrt::clock::now().time_since_epoch().count(), m_serverPresent);
                        waiting = changes.waiting;

                        QList<ToastData> added;
                        for (const std::uint32_t id : changes.added) {
                            for (const auto &n : items) {
                                try {
                                    if (n.Id() != id) {
                                        continue;
                                    }
                                    ToastData data;
                                    data.id = id;
                                    winrt::Windows::ApplicationModel::AppDisplayInfo display{nullptr};
                                    try {
                                        if (const auto info = n.AppInfo()) {
                                            data.appId = toQString(info.AppUserModelId());
                                            display = info.DisplayInfo();
                                            if (display) {
                                                data.appName = toQString(display.DisplayName());
                                            }
                                        }
                                    } catch (...) { // some programs have no such information
                                    }
                                    // Decide before reading the text. A program that cannot be identified could be an
                                    // excluded one.
                                    const std::wstring appId = data.appId.toStdWString();
                                    const std::wstring appName = data.appName.toStdWString();
                                    if (kfenetre::isKdeProgram(appId, runtimeBin, fileExists)
                                        || kfenetre::isExcludedProgram(config.excluded, appId, appName)
                                        || (appId.empty() && appName.empty() && !config.excluded.empty())) {
                                        break;
                                    }
                                    if (data.appName.isEmpty()) {
                                        data.appName = data.appId.isEmpty() ? QStringLiteral("Windows") : data.appId;
                                    }
                                    readText(n, data);
                                    if (display) {
                                        auto logo = logos.find(data.appId);
                                        if (logo == logos.end()) {
                                            logo = logos.insert(data.appId, loadLogo(display));
                                        }
                                        data.logo = *logo;
                                    }
                                    added.append(data);
                                } catch (...) {
                                }
                                break;
                            }
                        }

                        const QList<quint32> removed(changes.removed.cbegin(), changes.removed.cend());
                        if (!added.isEmpty() || !removed.isEmpty()) {
                            QMetaObject::invokeMethod(this, [this, added, removed] {
                                withdraw(removed);
                                show(added);
                            }, Qt::QueuedConnection);
                        }
                    }
                }
            } catch (...) {
                // the notification service of Windows was restarted, for example
                listener = nullptr;
                subscribed = false;
                triedSubscribe = false;
                pause = retryInterval;
            }

            std::unique_lock<std::mutex> g(m_lock);
            m_wake.wait_for(g, pause, [this] {
                return m_quit || m_changed || !m_toRemove.empty();
            });
        }

        if (subscribed) {
            try {
                listener.NotificationChanged(changedToken);
            } catch (...) {
            }
        }
    }
    winrt::uninit_apartment();
}

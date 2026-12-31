/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later

    The IPolicyConfig declaration, the application names and the icon lookup are adapted from windowsplugin
    (audioutil.cpp, audiosessionmodel.cpp) of the MKKrisz plasma-windows project.
*/
#include "volumeworker.h"

#include "notifier.h"

#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTimer>

#include <windows.h>

#include <objbase.h>

#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propidl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winver.h>
#include <wrl/client.h>

#include <atomic>
#include <cwchar>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
// Not in the SDK. Sound settings and every "switch audio device" tool use this interface; unchanged since Windows 7.
struct DeviceShareMode;

MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown
{
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX **) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX *, WAVEFORMATEX *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode *) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY &, PROPVARIANT *) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

const CLSID kPolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
const IID kPolicyConfigIid = {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}};
// PKEY_Device_FriendlyName, "Speakers (Realtek(R) Audio)", and PKEY_Device_DeviceDesc, "Speakers"
const PROPERTYKEY kFriendlyName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
const PROPERTYKEY kDeviceDesc = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 2};

class EndpointCallback final : public IAudioEndpointVolumeCallback
{
public:
    explicit EndpointCallback(std::shared_ptr<Notifier> notifier)
        : m_notifier(std::move(notifier))
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (!object) {
            return E_POINTER;
        }
        if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(IAudioEndpointVolumeCallback))) {
            *object = static_cast<IAudioEndpointVolumeCallback *>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++m_references;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_references;
        if (left == 0) {
            delete this;
        }
        return left;
    }

    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override
    {
        m_notifier->notify();
        return S_OK;
    }

private:
    std::atomic<ULONG> m_references{1};
    std::shared_ptr<Notifier> m_notifier;
};

class DeviceCallback final : public IMMNotificationClient
{
public:
    explicit DeviceCallback(std::shared_ptr<Notifier> notifier)
        : m_notifier(std::move(notifier))
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (!object) {
            return E_POINTER;
        }
        if (IsEqualIID(iid, __uuidof(IUnknown)) || IsEqualIID(iid, __uuidof(IMMNotificationClient))) {
            *object = static_cast<IMMNotificationClient *>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++m_references;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_references;
        if (left == 0) {
            delete this;
        }
        return left;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override
    {
        m_notifier->notify();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override
    {
        m_notifier->notify();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override
    {
        m_notifier->notify();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override
    {
        m_notifier->notify();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override
    {
        return S_OK;
    }

private:
    std::atomic<ULONG> m_references{1};
    std::shared_ptr<Notifier> m_notifier;
};

// Takes over a string that Windows allocated with CoTaskMemAlloc.
QString takeString(LPWSTR raw)
{
    if (!raw) {
        return {};
    }
    const QString result = QString::fromWCharArray(raw);
    CoTaskMemFree(raw);
    return result;
}

QString deviceId(IMMDevice *device)
{
    LPWSTR raw = nullptr;
    return SUCCEEDED(device->GetId(&raw)) ? takeString(raw) : QString();
}

QString deviceProperty(IMMDevice *device, const PROPERTYKEY &key)
{
    ComPtr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) {
        return {};
    }
    QString result;
    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(store->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal) {
        result = QString::fromWCharArray(value.pwszVal);
    }
    PropVariantClear(&value);
    return result;
}

QString processPath(DWORD pid)
{
    QString path;
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buffer[1024];
        DWORD size = DWORD(std::size(buffer));
        if (QueryFullProcessImageNameW(process, 0, buffer, &size)) {
            path = QString::fromWCharArray(buffer, int(size));
        }
        CloseHandle(process);
    }
    return path;
}

// The FileDescription of an exe, such as "Mozilla Firefox".
QString fileDescription(const std::wstring &path)
{
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) {
        return {};
    }
    std::vector<char> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) {
        return {};
    }
    struct Translation {
        WORD language;
        WORD codePage;
    };
    void *found = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", &found, &length) || !found || length < sizeof(Translation)) {
        return {};
    }
    const Translation translation = *static_cast<const Translation *>(found);
    wchar_t key[64];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", unsigned(translation.language), unsigned(translation.codePage));
    found = nullptr;
    if (!VerQueryValueW(data.data(), key, &found, &length) || !found || length == 0) {
        return {};
    }
    return QString::fromWCharArray(static_cast<const wchar_t *>(found)).trimmed();
}

QImage fileIcon(const std::wstring &path)
{
    HICON icon = nullptr;
    if (FAILED(SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, MAKELONG(64, 16))) || !icon) {
        return {};
    }
    const QImage image = QImage::fromHICON(icon);
    DestroyIcon(icon);
    return image;
}

// Session names can be resource references such as "@%SystemRoot%\System32\AudioSrv.Dll,-202".
QString resolveName(const QString &name)
{
    if (!name.startsWith(QLatin1Char('@'))) {
        return name;
    }
    wchar_t buffer[512];
    const std::wstring source = name.toStdWString();
    return SUCCEEDED(SHLoadIndirectString(source.c_str(), buffer, UINT(std::size(buffer)), nullptr)) ? QString::fromWCharArray(buffer) : QString();
}

int toPercent(float level)
{
    return qBound(0, qRound(level * 100.0f), 100);
}
}

struct VolumeWorker::Private {
    struct Endpoint {
        ComPtr<IMMDevice> device;
        ComPtr<IAudioEndpointVolume> volume;
        ComPtr<IAudioSessionManager2> sessions;
        ComPtr<IAudioEndpointVolumeCallback> callback;
        QString name;
        QString description;
    };
    // ComPtr overloads operator&, so it must not be a QHash value by itself.
    struct Session {
        ComPtr<ISimpleAudioVolume> volume;
    };
    struct Application {
        QString name;
        QImage icon;
    };

    bool comReady = false;
    bool detailed = false;
    bool sent = false;
    QTimer *poll = nullptr;
    QTimer *kick = nullptr;
    std::shared_ptr<Notifier> notifier;
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMNotificationClient> deviceCallback;
    QHash<QString, Endpoint> endpoints;
    QHash<QString, Session> streams;
    QHash<QString, Application> applications;
    AudioState state;

    bool ensureEnumerator();
    void dropEndpoint(const QString &id);
    void readDevices(EDataFlow flow, QList<AudioEntry> &entries, QSet<QString> &seen);
    void readStreams(QList<AudioEntry> &entries);
    const Application &application(const QString &path);
};

bool VolumeWorker::Private::ensureEnumerator()
{
    if (enumerator) {
        return true;
    }
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
        enumerator.Reset();
        return false;
    }
    deviceCallback.Attach(new DeviceCallback(notifier));
    if (FAILED(enumerator->RegisterEndpointNotificationCallback(deviceCallback.Get()))) {
        deviceCallback.Reset();
    }
    return true;
}

void VolumeWorker::Private::dropEndpoint(const QString &id)
{
    const Endpoint endpoint = endpoints.take(id);
    if (endpoint.volume && endpoint.callback) {
        endpoint.volume->UnregisterControlChangeNotify(endpoint.callback.Get());
    }
}

void VolumeWorker::Private::readDevices(EDataFlow flow, QList<AudioEntry> &entries, QSet<QString> &seen)
{
    ComPtr<IMMDeviceCollection> collection;
    UINT count = 0;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection)) || !collection || FAILED(collection->GetCount(&count))) {
        return;
    }
    QString defaultId;
    ComPtr<IMMDevice> defaultDevice;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &defaultDevice)) && defaultDevice) {
        defaultId = deviceId(defaultDevice.Get());
    }
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(i, &device)) || !device) {
            continue;
        }
        const QString id = deviceId(device.Get());
        if (id.isEmpty()) {
            continue;
        }
        if (!endpoints.contains(id)) {
            Endpoint fresh;
            fresh.device = device;
            if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(fresh.volume.GetAddressOf()))) || !fresh.volume) {
                continue;
            }
            fresh.name = deviceProperty(device.Get(), kFriendlyName);
            fresh.description = deviceProperty(device.Get(), kDeviceDesc);
            if (fresh.description.isEmpty()) {
                fresh.description = fresh.name;
            }
            fresh.callback.Attach(new EndpointCallback(notifier));
            if (FAILED(fresh.volume->RegisterControlChangeNotify(fresh.callback.Get()))) {
                fresh.callback.Reset();
            }
            endpoints.insert(id, fresh);
        }
        const Endpoint endpoint = endpoints.value(id);
        float level = 0.0f;
        BOOL mute = FALSE;
        if (FAILED(endpoint.volume->GetMasterVolumeLevelScalar(&level)) || FAILED(endpoint.volume->GetMute(&mute))) {
            dropEndpoint(id); // the device went away or was reset; the next pass opens it again
            continue;
        }
        seen.insert(id);
        AudioEntry entry;
        entry.id = id;
        entry.name = endpoint.name;
        entry.description = endpoint.description;
        entry.percent = toPercent(level);
        entry.muted = mute != FALSE;
        entry.isDefault = id == defaultId;
        entries.append(entry);
    }
}

auto VolumeWorker::Private::application(const QString &path) -> const Application &
{
    auto it = applications.find(path);
    if (it == applications.end()) {
        Application info;
        const std::wstring native = path.toStdWString();
        info.name = fileDescription(native);
        if (info.name.isEmpty()) {
            info.name = QFileInfo(path).completeBaseName();
        }
        info.icon = fileIcon(native);
        it = applications.insert(path, info);
    }
    return it.value();
}

void VolumeWorker::Private::readStreams(QList<AudioEntry> &entries)
{
    streams.clear();
    for (const AudioEntry &output : std::as_const(state.outputs)) {
        const auto endpoint = endpoints.find(output.id);
        if (endpoint == endpoints.end()) {
            continue;
        }
        if (!endpoint->sessions
            && FAILED(endpoint->device->Activate(__uuidof(IAudioSessionManager2),
                                                 CLSCTX_ALL,
                                                 nullptr,
                                                 reinterpret_cast<void **>(endpoint->sessions.GetAddressOf())))) {
            continue;
        }
        ComPtr<IAudioSessionEnumerator> sessions;
        int count = 0;
        if (!endpoint->sessions || FAILED(endpoint->sessions->GetSessionEnumerator(&sessions)) || !sessions || FAILED(sessions->GetCount(&count))) {
            continue;
        }
        for (int i = 0; i < count; ++i) {
            ComPtr<IAudioSessionControl> base;
            ComPtr<IAudioSessionControl2> control;
            ComPtr<ISimpleAudioVolume> volume;
            if (FAILED(sessions->GetSession(i, &base)) || !base || FAILED(base.As(&control)) || FAILED(base.As(&volume))) {
                continue;
            }
            AudioSessionState sessionState = AudioSessionStateExpired;
            if (FAILED(control->GetState(&sessionState)) || sessionState == AudioSessionStateExpired) {
                continue;
            }
            AudioEntry entry;
            entry.systemSounds = control->IsSystemSoundsSession() == S_OK;
            DWORD pid = 0;
            control->GetProcessId(&pid);
            if (entry.systemSounds ? !output.isDefault : pid == 0) {
                continue;
            }
            LPWSTR raw = nullptr;
            if (FAILED(control->GetSessionInstanceIdentifier(&raw))) {
                continue;
            }
            entry.id = takeString(raw);
            float level = 0.0f;
            BOOL mute = FALSE;
            if (entry.id.isEmpty() || streams.contains(entry.id) || FAILED(volume->GetMasterVolume(&level)) || FAILED(volume->GetMute(&mute))) {
                continue;
            }
            entry.percent = toPercent(level);
            entry.muted = mute != FALSE;
            if (!entry.systemSounds) {
                raw = nullptr;
                if (SUCCEEDED(control->GetDisplayName(&raw))) {
                    entry.name = resolveName(takeString(raw));
                }
                const QString path = processPath(pid);
                if (!path.isEmpty()) {
                    const Application &info = application(path);
                    entry.icon = info.icon;
                    if (entry.name.isEmpty()) {
                        entry.name = info.name;
                    }
                }
                if (entry.name.isEmpty()) {
                    entry.name = QString::number(pid);
                }
            }
            streams.insert(entry.id, Session{volume});
            entries.append(entry);
        }
    }
}

VolumeWorker::VolumeWorker()
    : d(std::make_unique<Private>())
{
}

VolumeWorker::~VolumeWorker()
{
    if (d->notifier) {
        d->notifier->detach();
    }
    const QStringList ids = d->endpoints.keys();
    for (const QString &id : ids) {
        d->dropEndpoint(id);
    }
    d->streams.clear();
    if (d->enumerator && d->deviceCallback) {
        d->enumerator->UnregisterEndpointNotificationCallback(d->deviceCallback.Get());
    }
    d->deviceCallback.Reset();
    d->enumerator.Reset();
    if (d->comReady) {
        CoUninitialize();
    }
}

void VolumeWorker::start()
{
    d->comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    d->notifier = std::make_shared<Notifier>([this] {
        QMetaObject::invokeMethod(this, &VolumeWorker::scheduleRefresh, Qt::QueuedConnection);
    });
    d->kick = new QTimer(this);
    d->kick->setSingleShot(true);
    d->kick->setInterval(30);
    connect(d->kick, &QTimer::timeout, this, &VolumeWorker::refresh);
    d->poll = new QTimer(this);
    connect(d->poll, &QTimer::timeout, this, &VolumeWorker::refresh);
    d->poll->start(15000);
    refresh();
}

void VolumeWorker::setDetailed(bool detailed)
{
    d->detailed = detailed;
    d->poll->start(detailed ? 1000 : 15000);
    refresh();
}

void VolumeWorker::scheduleRefresh()
{
    if (!d->kick->isActive()) {
        d->kick->start();
    }
}

void VolumeWorker::refresh()
{
    AudioState fresh;
    if (d->ensureEnumerator()) {
        QSet<QString> seen;
        d->readDevices(eRender, fresh.outputs, seen);
        d->readDevices(eCapture, fresh.inputs, seen);
        const QStringList known = d->endpoints.keys();
        for (const QString &id : known) {
            if (!seen.contains(id)) {
                d->dropEndpoint(id);
            }
        }
        const AudioState previous = d->state;
        d->state = fresh;
        if (d->detailed) {
            d->readStreams(d->state.streams);
        } else {
            d->state.streams = previous.streams;
        }
        if (d->sent && d->state == previous) {
            return;
        }
    } else if (d->sent) {
        return;
    }
    d->sent = true;
    Q_EMIT stateChanged(d->state);
}

void VolumeWorker::setPercent(int kind, const QString &id, int percent)
{
    const float level = float(qBound(0, percent, 100)) / 100.0f;
    if (kind == Stream) {
        if (const ComPtr<ISimpleAudioVolume> volume = d->streams.value(id).volume) {
            volume->SetMasterVolume(level, nullptr);
            volume->SetMute(percent <= 0 ? TRUE : FALSE, nullptr);
        }
    } else if (const ComPtr<IAudioEndpointVolume> volume = d->endpoints.value(id).volume) {
        volume->SetMasterVolumeLevelScalar(level, nullptr);
        volume->SetMute(percent <= 0 ? TRUE : FALSE, nullptr);
    }
    // Always answer, so that the slider and the switch show the real state even if Windows refused.
    d->sent = false;
    scheduleRefresh();
}

void VolumeWorker::setMuted(int kind, const QString &id, bool muted)
{
    const BOOL mute = muted ? TRUE : FALSE;
    if (kind == Stream) {
        if (const ComPtr<ISimpleAudioVolume> volume = d->streams.value(id).volume) {
            volume->SetMute(mute, nullptr);
        }
    } else if (const ComPtr<IAudioEndpointVolume> volume = d->endpoints.value(id).volume) {
        volume->SetMute(mute, nullptr);
    }
    // Always answer, so that the slider and the switch show the real state even if Windows refused.
    d->sent = false;
    scheduleRefresh();
}

void VolumeWorker::setDefault(const QString &id)
{
    ComPtr<IPolicyConfig> config;
    if (SUCCEEDED(CoCreateInstance(kPolicyConfigClient, nullptr, CLSCTX_ALL, kPolicyConfigIid, reinterpret_cast<void **>(config.GetAddressOf()))) && config) {
        const std::wstring wide = id.toStdWString();
        for (const ERole role : {eConsole, eMultimedia, eCommunications}) {
            config->SetDefaultEndpoint(wide.c_str(), role);
        }
    }
    scheduleRefresh();
}

#include "moc_volumeworker.cpp"

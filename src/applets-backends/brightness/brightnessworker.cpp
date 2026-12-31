/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "brightnessworker.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMetaObject>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cwchar>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>

#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>

#include <physicalmonitorenumerationapi.h>

#include <highlevelmonitorconfigurationapi.h>

using Microsoft::WRL::ComPtr;

namespace
{

// Milliseconds
constexpr int flushDelay = 50;
constexpr int settleDelay = 300;
constexpr int failedWriteDelay = 500;
constexpr int ddcRetryDelay = 100;
constexpr long wmiTimeout = 5000;

constexpr QLatin1StringView panelPrefix("wmi:");
constexpr QLatin1StringView monitorPrefix("ddc:");

template<size_t size>
QString fromBuffer(const WCHAR (&buffer)[size])
{
    return QString::fromWCharArray(buffer, qsizetype(wcsnlen(buffer, size)));
}

// WMI, for the built-in screen

struct BstrDeleter {
    void operator()(OLECHAR *text) const
    {
        SysFreeString(text);
    }
};
using Bstr = std::unique_ptr<OLECHAR, BstrDeleter>;

Bstr makeBstr(const wchar_t *text)
{
    return Bstr(SysAllocString(text));
}

class Variant
{
public:
    Variant()
    {
        VariantInit(&m_value);
    }

    ~Variant()
    {
        VariantClear(&m_value);
    }

    Variant(const Variant &) = delete;
    Variant &operator=(const Variant &) = delete;

    VARIANT *get()
    {
        return &m_value;
    }

    // The value, or VT_EMPTY if the object has no such property.
    void read(IWbemClassObject *object, const wchar_t *property)
    {
        VariantClear(&m_value);
        if (FAILED(object->Get(property, 0, &m_value, nullptr, nullptr))) {
            VariantClear(&m_value);
        }
    }

    BSTR bstr() const
    {
        return m_value.vt == VT_BSTR ? m_value.bstrVal : nullptr;
    }

    QString toString() const
    {
        const BSTR text = bstr();
        return text ? QString::fromWCharArray(text, qsizetype(SysStringLen(text))) : QString();
    }

    std::optional<int> toInt() const
    {
        switch (m_value.vt) {
        case VT_UI1:
            return int(m_value.bVal);
        case VT_I4:
            return int(m_value.lVal);
        default:
            return std::nullopt;
        }
    }

    bool toBool() const
    {
        return m_value.vt == VT_BOOL && m_value.boolVal != VARIANT_FALSE;
    }

private:
    VARIANT m_value;
};

// WMI has to act as the user. The process-wide COM security belongs to plasmashell, so it is set for each proxy.
HRESULT allowImpersonation(IUnknown *proxy)
{
    return CoSetProxyBlanket(proxy,
                             RPC_C_AUTHN_WINNT,
                             RPC_C_AUTHZ_NONE,
                             nullptr,
                             RPC_C_AUTHN_LEVEL_CALL,
                             RPC_C_IMP_LEVEL_IMPERSONATE,
                             nullptr,
                             EOAC_NONE);
}

HRESULT connectToWmi(ComPtr<IWbemServices> &services)
{
    ComPtr<IWbemLocator> locator;
    HRESULT result = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(locator.GetAddressOf()));
    if (FAILED(result)) {
        return result;
    }
    const Bstr path = makeBstr(L"ROOT\\WMI");
    ComPtr<IWbemServices> connection;
    result = locator->ConnectServer(path.get(),
                                    nullptr,
                                    nullptr,
                                    nullptr,
                                    WBEM_FLAG_CONNECT_USE_MAX_WAIT,
                                    nullptr,
                                    nullptr,
                                    connection.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }
    result = allowImpersonation(connection.Get());
    if (SUCCEEDED(result)) {
        services = connection;
    }
    return result;
}

// Calls visit(instance) for the instances of a class until it returns false.
template<typename Visitor>
HRESULT forEachInstance(IWbemServices *services, const std::wstring &className, Visitor visit)
{
    const std::wstring text = L"SELECT * FROM " + className;
    const Bstr language = makeBstr(L"WQL");
    const Bstr query = makeBstr(text.c_str());
    ComPtr<IEnumWbemClassObject> instances;
    HRESULT result = services->ExecQuery(language.get(),
                                         query.get(),
                                         WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_ENSURE_LOCATABLE,
                                         nullptr,
                                         instances.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }
    // If this fails, so does Next().
    allowImpersonation(instances.Get());

    while (true) {
        ComPtr<IWbemClassObject> instance;
        ULONG count = 0;
        result = instances->Next(wmiTimeout, 1, instance.GetAddressOf(), &count);
        if (FAILED(result)) {
            return result;
        }
        if (result == WBEM_S_TIMEDOUT) {
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        if (count == 0 || !visit(instance.Get())) {
            return S_OK;
        }
    }
}

// instancePath is the __PATH of a WmiMonitorBrightnessMethods instance.
HRESULT callSetBrightness(IWbemServices *services, BSTR instancePath, int percent)
{
    if (!instancePath) {
        return WBEM_E_INVALID_OBJECT_PATH;
    }
    const Bstr className = makeBstr(L"WmiMonitorBrightnessMethods");
    const Bstr methodName = makeBstr(L"WmiSetBrightness");

    // Only the class knows the parameters, its instances do not.
    ComPtr<IWbemClassObject> methodsClass;
    HRESULT result = services->GetObject(className.get(), 0, nullptr, methodsClass.GetAddressOf(), nullptr);
    if (FAILED(result)) {
        return result;
    }
    ComPtr<IWbemClassObject> signature;
    result = methodsClass->GetMethod(methodName.get(), 0, signature.GetAddressOf(), nullptr);
    if (FAILED(result)) {
        return result;
    }
    if (!signature) {
        return WBEM_E_INVALID_METHOD;
    }
    ComPtr<IWbemClassObject> parameters;
    result = signature->SpawnInstance(0, parameters.GetAddressOf());
    if (FAILED(result)) {
        return result;
    }

    // WMI takes a uint32 as VT_I4 and a uint8 as VT_UI1; other types give a type mismatch.
    Variant timeout;
    timeout.get()->vt = VT_I4;
    timeout.get()->lVal = 1; // seconds
    result = parameters->Put(L"Timeout", 0, timeout.get(), 0);
    if (FAILED(result)) {
        return result;
    }
    Variant brightness;
    brightness.get()->vt = VT_UI1;
    brightness.get()->bVal = BYTE(percent);
    result = parameters->Put(L"Brightness", 0, brightness.get(), 0);
    if (FAILED(result)) {
        return result;
    }

    ComPtr<IWbemClassObject> output;
    result = services->ExecMethod(instancePath, methodName.get(), 0, nullptr, parameters.Get(), output.GetAddressOf(), nullptr);
    if (FAILED(result)) {
        return result;
    }
    if (output) {
        Variant returnValue;
        returnValue.read(output.Get(), L"ReturnValue");
        if (returnValue.toInt().value_or(0) != 0) {
            return WBEM_E_FAILED;
        }
    }
    return S_OK;
}

// DDC/CI, for external screens

struct Target {
    QString path;
    QString name;
    bool builtIn = false;
};

bool isBuiltIn(DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY technology)
{
    switch (technology) {
    case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL:
    case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED:
    case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED:
    case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS:
        return true;
    default:
        return false;
    }
}

// The connected screens by GDI device name (\\.\DISPLAY1). Mirrored screens share one.
QHash<QString, QList<Target>> readTargets()
{
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result = ERROR_INSUFFICIENT_BUFFER;
    // The number of paths can grow between the two calls.
    for (int attempt = 0; attempt < 3 && result == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        UINT32 pathCount = 0;
        UINT32 modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) {
            return {};
        }
        paths.resize(pathCount);
        modes.resize(modeCount);
        result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (result == ERROR_SUCCESS) {
            paths.resize(pathCount);
        }
    }
    if (result != ERROR_SUCCESS) {
        return {};
    }

    QHash<QString, QList<Target>> targets;
    for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) {
            continue;
        }
        DISPLAYCONFIG_TARGET_DEVICE_NAME target = {};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) {
            continue;
        }
        targets[fromBuffer(source.viewGdiDeviceName)].append(Target{
            fromBuffer(target.monitorDevicePath),
            fromBuffer(target.monitorFriendlyDeviceName).trimmed(),
            isBuiltIn(target.outputTechnology),
        });
    }
    return targets;
}

BOOL CALLBACK appendMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM list)
{
    reinterpret_cast<std::vector<HMONITOR> *>(list)->push_back(monitor);
    return TRUE;
}

// A display change makes these handles invalid, so they only live for one round of reads or writes.
class PhysicalMonitors
{
public:
    explicit PhysicalMonitors(HMONITOR monitor)
    {
        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0) {
            return;
        }
        m_monitors.resize(count);
        if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, m_monitors.data())) {
            m_monitors.clear();
        }
    }

    ~PhysicalMonitors()
    {
        if (!m_monitors.empty()) {
            DestroyPhysicalMonitors(DWORD(m_monitors.size()), m_monitors.data());
        }
    }

    PhysicalMonitors(const PhysicalMonitors &) = delete;
    PhysicalMonitors &operator=(const PhysicalMonitors &) = delete;

    qsizetype size() const
    {
        return qsizetype(m_monitors.size());
    }

    HANDLE handle(qsizetype index) const
    {
        return m_monitors[size_t(index)].hPhysicalMonitor;
    }

    QString description(qsizetype index) const
    {
        return fromBuffer(m_monitors[size_t(index)].szPhysicalMonitorDescription).trimmed();
    }

private:
    std::vector<PHYSICAL_MONITOR> m_monitors;
};

// Calls visit(id, name, handle) for every monitor that may support DDC/CI. The handle is only valid during the call.
template<typename Visitor>
void forEachMonitor(bool skipBuiltIn, Visitor visit)
{
    const QHash<QString, QList<Target>> targets = readTargets();
    std::vector<HMONITOR> monitors;
    EnumDisplayMonitors(nullptr, nullptr, appendMonitor, reinterpret_cast<LPARAM>(&monitors));

    for (HMONITOR monitor : monitors) {
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) {
            continue;
        }
        const QString gdiName = fromBuffer(info.szDevice);
        const QList<Target> all = targets.value(gdiName);
        QList<Target> wanted;
        for (const Target &target : all) {
            if (!skipBuiltIn || !target.builtIn) {
                wanted.append(target);
            }
        }
        if (wanted.isEmpty() && !all.isEmpty()) {
            continue;
        }

        const PhysicalMonitors physical(monitor);
        for (qsizetype i = 0; i < physical.size(); ++i) {
            Target target;
            if (wanted.size() == 1) {
                // If the built-in screen is mirrored here too, it does not answer DDC/CI.
                target = wanted.first();
            } else if (physical.size() == all.size()) {
                target = all.at(i);
                if (skipBuiltIn && target.builtIn) {
                    continue;
                }
            } else if (physical.size() == wanted.size()) {
                target = wanted.at(i);
            }
            const QString device = target.path.isEmpty() ? gdiName : target.path;
            const QString id = monitorPrefix + device + u'#' + QString::number(i);
            const QString name = target.name.isEmpty() ? physical.description(i) : target.name;
            visit(id, name, physical.handle(i));
        }
    }
}

// Monitors choose their own scale; it is often, but not always, 0 to 100.
struct Range {
    DWORD minimum = 0;
    DWORD maximum = 0;

    int toPercent(DWORD value) const
    {
        const quint64 span = maximum - minimum;
        const quint64 offset = std::clamp<DWORD>(value, minimum, maximum) - minimum;
        return int((offset * 100 + span / 2) / span);
    }

    DWORD fromPercent(int percent) const
    {
        const quint64 span = maximum - minimum;
        return minimum + DWORD((span * quint64(percent) + 50) / 100);
    }
};

struct Reading {
    Range range;
    DWORD value = 0;
};

std::optional<Reading> readMonitor(HANDLE handle)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (attempt > 0) {
            QThread::msleep(ddcRetryDelay);
        }
        Reading reading;
        if (GetMonitorBrightness(handle, &reading.range.minimum, &reading.value, &reading.range.maximum)
            && reading.range.maximum > reading.range.minimum) {
            return reading;
        }
    }
    return std::nullopt;
}

bool writeMonitor(HANDLE handle, DWORD value)
{
    if (SetMonitorBrightness(handle, value)) {
        return true;
    }
    QThread::msleep(ddcRetryDelay);
    return SetMonitorBrightness(handle, value);
}

} // namespace

struct BrightnessWorker::Private {
    explicit Private(BrightnessWorker *worker)
        : refreshTimer(worker)
        , flushTimer(worker)
    {
        refreshTimer.setSingleShot(true);
        flushTimer.setSingleShot(true);
    }

    template<typename Operation>
    HRESULT withWmi(Operation operation);
    QList<BrightnessEntry> readPanels();
    bool writePanel(const QString &instanceName, int percent);
    void publish(BrightnessWorker *worker, QList<BrightnessEntry> displays);

    // Children of the worker, so that they move to its thread with it
    QTimer refreshTimer;
    QTimer flushTimer;

    bool comInitialized = false;
    ComPtr<IWbemServices> services;
    bool hasPanel = false;
    QHash<QString, Range> ranges;

    QHash<QString, int> pending;
    QElapsedTimer lastWrite;
    // What the UI shows: the last list sent, with the changes it has asked for since. Unset before the first one.
    std::optional<QList<BrightnessEntry>> shown;
};

// Runs operation(services). The connection breaks when the WMI service restarts, so a failure is tried again on a new
// one.
template<typename Operation>
HRESULT BrightnessWorker::Private::withWmi(Operation operation)
{
    HRESULT result = E_FAIL;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!services) {
            result = connectToWmi(services);
            if (FAILED(result)) {
                return result;
            }
        }
        result = operation(services.Get());
        // "Not supported" is the normal answer on a PC without a built-in screen.
        if (SUCCEEDED(result) || result == WBEM_E_NOT_SUPPORTED) {
            return result;
        }
        services.Reset();
    }
    return result;
}

QList<BrightnessEntry> BrightnessWorker::Private::readPanels()
{
    QList<BrightnessEntry> panels;
    withWmi([&panels](IWbemServices *wmi) {
        panels.clear();
        return forEachInstance(wmi, L"WmiMonitorBrightness", [&panels](IWbemClassObject *instance) {
            Variant active;
            active.read(instance, L"Active");
            Variant instanceName;
            instanceName.read(instance, L"InstanceName");
            Variant brightness;
            brightness.read(instance, L"CurrentBrightness");
            const QString panel = instanceName.toString();
            const std::optional<int> percent = brightness.toInt();
            if (active.toBool() && !panel.isEmpty() && percent) {
                const QString id = panelPrefix + panel;
                panels.append(BrightnessEntry{id, QString(), std::clamp<int>(*percent, 0, 100), true});
            }
            return true;
        });
    });
    return panels;
}

bool BrightnessWorker::Private::writePanel(const QString &instanceName, int percent)
{
    const HRESULT result = withWmi([&instanceName, percent](IWbemServices *wmi) -> HRESULT {
        HRESULT written = WBEM_E_NOT_FOUND;
        const HRESULT listed = forEachInstance(wmi, L"WmiMonitorBrightnessMethods", [&](IWbemClassObject *instance) {
            Variant name;
            name.read(instance, L"InstanceName");
            if (name.toString().compare(instanceName, Qt::CaseInsensitive) != 0) {
                return true;
            }
            Variant path;
            path.read(instance, L"__PATH");
            written = callSetBrightness(wmi, path.bstr(), percent);
            return false;
        });
        return FAILED(listed) ? listed : written;
    });
    return SUCCEEDED(result);
}

void BrightnessWorker::Private::publish(BrightnessWorker *worker, QList<BrightnessEntry> displays)
{
    // The values just read are older than the ones still waiting to be written.
    for (BrightnessEntry &display : displays) {
        display.percent = pending.value(display.id, display.percent);
    }
    if (shown && *shown == displays) {
        return;
    }
    shown = displays;
    Q_EMIT worker->displaysChanged(displays);
}

BrightnessWorker::BrightnessWorker()
    : d(std::make_unique<Private>(this))
{
    connect(&d->refreshTimer, &QTimer::timeout, this, &BrightnessWorker::refresh);
    connect(&d->flushTimer, &QTimer::timeout, this, &BrightnessWorker::flush);
}

BrightnessWorker::~BrightnessWorker()
{
    // All COM objects have to be gone before COM is.
    d->services.Reset();
    if (d->comInitialized) {
        CoUninitialize();
    }
}

void BrightnessWorker::start()
{
    d->comInitialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    refresh();
}

void BrightnessWorker::scheduleRefresh(int milliseconds)
{
    d->refreshTimer.start(std::max<int>(milliseconds, 0));
}

void BrightnessWorker::setPercent(const QString &id, int percent)
{
    const int wanted = std::clamp<int>(percent, 0, 100);
    d->pending.insert(id, wanted);
    if (d->shown) {
        for (BrightnessEntry &display : *d->shown) {
            if (display.id == id) {
                display.percent = wanted;
            }
        }
    }
    // Not restarted, so that the screen follows while the slider moves.
    if (!d->flushTimer.isActive()) {
        d->flushTimer.start(flushDelay);
    }
}

void BrightnessWorker::refresh()
{
    // Writes go first, and a monitor can report its old value for a moment after one.
    if (!d->pending.isEmpty() || (d->lastWrite.isValid() && d->lastWrite.elapsed() < settleDelay)) {
        scheduleRefresh(settleDelay);
        return;
    }

    QList<BrightnessEntry> displays = d->readPanels();
    d->hasPanel = !displays.isEmpty();
    d->ranges.clear();
    forEachMonitor(d->hasPanel, [this, &displays](const QString &id, const QString &name, HANDLE handle) {
        if (const std::optional<Reading> reading = readMonitor(handle)) {
            d->ranges.insert(id, reading->range);
            displays.append(BrightnessEntry{id, name, reading->range.toPercent(reading->value), false});
        }
    });

    // Reading can take seconds. Queued, this runs after any setPercent() that arrived in the meantime.
    QMetaObject::invokeMethod(
        this,
        [this, displays] {
            d->publish(this, displays);
        },
        Qt::QueuedConnection);
}

void BrightnessWorker::flush()
{
    QHash<QString, int> monitors;
    bool failed = false;
    const QHash<QString, int> pending = std::exchange(d->pending, QHash<QString, int>());
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        if (!it.key().startsWith(panelPrefix)) {
            monitors.insert(it.key(), it.value());
        } else if (!d->writePanel(it.key().sliced(panelPrefix.size()), it.value())) {
            failed = true;
        }
    }

    if (!monitors.isEmpty()) {
        forEachMonitor(d->hasPanel, [this, &monitors](const QString &id, const QString &, HANDLE handle) {
            if (!monitors.contains(id)) {
                return;
            }
            if (!d->ranges.contains(id)) {
                const std::optional<Reading> reading = readMonitor(handle);
                if (!reading) {
                    return;
                }
                d->ranges.insert(id, reading->range);
            }
            if (writeMonitor(handle, d->ranges.value(id).fromPercent(monitors.value(id)))) {
                monitors.remove(id);
            }
        });
        // What is left could not be written, or is no longer connected.
        failed = failed || !monitors.isEmpty();
    }

    d->lastWrite.start();
    // A refresh that is already planned also shows the true value.
    if (failed && !d->refreshTimer.isActive()) {
        scheduleRefresh(failedWriteDelay);
    }
}

#include "moc_brightnessworker.cpp"

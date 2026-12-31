// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
// Sensors of org.kde.ksystemstats1 from Windows. The sensor ids, units and value types are those of the ksystemstats
// plugins (cpu, memory, disks, network, osinfo), because the stock widgets and presets ask for them by id.
// Everything here works for a standard user. It reads counters of the whole system only: no process, window or file names.

#include "sysstats.h"

#include <KLocalizedString>

#include <QDBusConnection>
#include <QVarLengthArray>

#include <algorithm>
#include <cstring>
#include <iterator>

#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <powrprof.h>
#include <winioctl.h>

namespace
{
const int FrameMs = 500; // KSysGuard::BackendUpdateInterval
const int SlowFrames = 10; // drive list and free space: every 5 seconds
const qint64 IdleRefreshMs = 2000;

// NtQuerySystemInformation: classes and layouts as documented in winternl.h / the Windows SDK
typedef LONG(WINAPI *NtQuerySystemInformationFn)(ULONG, PVOID, ULONG, PULONG);
const ULONG ClassProcessorPerformance = 8; // SystemProcessorPerformanceInformation
const ULONG ClassPageFile = 18; // SystemPageFileInformation
struct ProcessorPerformance {
    LARGE_INTEGER idleTime;
    LARGE_INTEGER kernelTime;
    LARGE_INTEGER userTime;
    LARGE_INTEGER reserved1[2];
    ULONG reserved2;
};
struct PageFile {
    ULONG nextEntryOffset;
    ULONG totalSize; // pages
    ULONG totalInUse; // pages
    ULONG peakUsage;
    USHORT nameLength; // UNICODE_STRING, never read
    USHORT nameMaximumLength;
    PWSTR nameBuffer;
};
// CallNtPowerInformation(ProcessorInformation): the SDK documents this layout but has no header for it
struct ProcessorPower {
    ULONG number;
    ULONG maxMhz;
    ULONG currentMhz;
    ULONG mhzLimit;
    ULONG maxIdleState;
    ULONG currentIdleState;
};

double percent(double part, double whole)
{
    return whole > 0 ? std::clamp(100.0 * part / whole, 0.0, 100.0) : 0.0;
}

// The sensor texts are those of KDE's ksystemstats plugins (same domain, context and English text), so that KDE's
// translations are used. Our catalog (po/kfenetre.po) is installed under that name too, see po/CMakeLists.txt.
// A sensor of a device is shown as "<device> <name>", as in the plugins (KSysGuard::SensorProperty::setPrefix).
constexpr const char *Plugins = "ksystemstats_plugins";

QString withPrefix(const QString &prefix, const QString &name)
{
    return prefix + QLatin1Char(' ') + name;
}

// a sensor id part: ASCII letters, digits, '-' and '_' only
QString idPart(const QString &text)
{
    QString out;
    for (const QChar c : text) {
        const ushort u = c.unicode();
        const bool keep = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '-' || u == '_';
        out += keep ? c : QChar(u'_');
    }
    return out;
}
}

SysStats::SysStats(QObject *parent)
    : QObject(parent)
{
    // never show "there is no disk in the drive"
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        m_ntQuery = reinterpret_cast<void *>(GetProcAddress(ntdll, "NtQuerySystemInformation"));
    }
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    m_pageSize = si.dwPageSize;
    m_clock.start();

    m_groups.insert(QStringLiteral("cpu"), i18nd(Plugins, "CPUs"));
    m_groups.insert(QStringLiteral("cpu/all"), i18ndc(Plugins, "@title", "All"));
    m_groups.insert(QStringLiteral("memory"), i18ndc(Plugins, "@title", "Memory"));
    m_groups.insert(QStringLiteral("memory/physical"), i18ndc(Plugins, "@title", "Physical Memory"));
    m_groups.insert(QStringLiteral("disk"), i18nd(Plugins, "Disks"));
    m_groups.insert(QStringLiteral("disk/all"), i18ndc(Plugins, "@title", "All Disks"));
    m_groups.insert(QStringLiteral("network"), i18ndc(Plugins, "@title", "Network Devices"));
    m_groups.insert(QStringLiteral("network/all"), i18ndc(Plugins, "@title", "All Network Devices"));
    m_groups.insert(QStringLiteral("os"), i18ndc(Plugins, "@title", "Operating System"));
    m_groups.insert(QStringLiteral("os/system"), i18ndc(Plugins, "@title", "System"));

    setupCpu();
    setupMemory();
    setupDiskTotals();
    setupNetworkTotals();
    add(QStringLiteral("os/system/uptime"), i18ndc(Plugins, "@title", "Uptime"), i18ndc(Plugins, "@title", "Uptime"), QMetaType::Double, KSysGuard::UnitTime);

    // first values, and the counters that the rates start from
    sampleCpu();
    sampleMemory();
    sampleDriveList(false);
    sampleDisks();
    sampleNetwork(false);
    sampleOs();
    std::fill(std::begin(m_previous), std::end(m_previous), qint64(0));

    m_watcher.setConnection(QDBusConnection::sessionBus());
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &SysStats::clientGone);

    m_timer.setInterval(FrameMs);
    m_timer.setTimerType(Qt::CoarseTimer);
    connect(&m_timer, &QTimer::timeout, this, &SysStats::frame);
}

// ---- D-Bus side ----------------------------------------------------------------------------------------------------

QHash<QString, KSysGuard::SensorInfo> SysStats::allSensors()
{
    refreshIfIdle();
    QHash<QString, KSysGuard::SensorInfo> all;
    for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it) {
        KSysGuard::SensorInfo info;
        info.name = it.value();
        all.insert(it.key(), info);
    }
    for (auto it = m_sensors.cbegin(); it != m_sensors.cend(); ++it) {
        all.insert(it.key(), it.value().info);
    }
    return all;
}

QHash<QString, KSysGuard::SensorInfo> SysStats::sensors(const QStringList &ids)
{
    refreshIfIdle();
    QHash<QString, KSysGuard::SensorInfo> found;
    for (const QString &id : ids) {
        const auto it = m_sensors.constFind(id);
        if (it != m_sensors.cend()) {
            found.insert(id, it.value().info);
        }
    }
    return found;
}

KSysGuard::SensorDataList SysStats::sensorData(const QStringList &ids)
{
    refreshIfIdle();
    KSysGuard::SensorDataList data;
    for (const QString &id : ids) {
        const auto it = m_sensors.constFind(id);
        if (it != m_sensors.cend() && it.value().value.isValid()) {
            data << KSysGuard::SensorData(id, it.value().value);
        }
    }
    return data;
}

void SysStats::subscribe(const QString &client, const QStringList &ids)
{
    if (client.isEmpty() || ids.isEmpty()) {
        return;
    }
    if (!m_clients.contains(client)) {
        m_watcher.addWatchedService(client);
    }
    QHash<QString, int> &wanted = m_clients[client];
    for (const QString &id : ids) {
        ++wanted[id];
    }
    updateActive();
}

void SysStats::unsubscribe(const QString &client, const QStringList &ids)
{
    const auto it = m_clients.find(client);
    if (it == m_clients.end()) {
        return;
    }
    for (const QString &id : ids) {
        const auto wanted = it.value().find(id);
        if (wanted != it.value().end() && --wanted.value() <= 0) {
            it.value().erase(wanted);
        }
    }
    if (it.value().isEmpty()) {
        clientGone(client);
    } else {
        updateActive();
    }
}

void SysStats::clientGone(const QString &service)
{
    if (m_clients.remove(service)) {
        m_watcher.removeWatchedService(service);
    }
    updateActive();
}

// Which kinds of sensors somebody wants, and whether to measure at all
void SysStats::updateActive()
{
    static const QString prefixes[SubsystemCount] = {
        QStringLiteral("cpu/"),
        QStringLiteral("memory/"),
        QStringLiteral("disk/"),
        QStringLiteral("network/"),
        QStringLiteral("os/"),
    };
    bool active[SubsystemCount] = {};
    bool any = false;
    for (auto client = m_clients.cbegin(); client != m_clients.cend(); ++client) {
        for (auto id = client.value().cbegin(); id != client.value().cend(); ++id) {
            for (int s = 0; s < SubsystemCount; ++s) {
                if (id.key().startsWith(prefixes[s])) {
                    active[s] = true;
                    any = true;
                }
            }
        }
    }
    for (int s = 0; s < SubsystemCount; ++s) {
        if (!active[s]) {
            m_previous[s] = 0; // its rates start again later
        }
        m_active[s] = active[s];
    }
    if (any && !m_timer.isActive()) {
        m_frames = 0;
        frame(); // values now, and the start of the rates
        m_timer.start();
    } else if (!any && m_timer.isActive()) {
        m_timer.stop();
        // nothing is measured from here on: a rate kept now would be an old number later
        for (auto it = m_sensors.begin(); it != m_sensors.end(); ++it) {
            const KSysGuard::Unit unit = it.value().info.unit;
            if (unit == KSysGuard::UnitByteRate || unit == KSysGuard::UnitBitRate || (unit == KSysGuard::UnitPercent && it.key().startsWith(QLatin1String("cpu/")))) {
                it.value().value = QVariant();
            }
        }
    }
}

void SysStats::frame()
{
    if (m_active[Cpu]) {
        sampleCpu();
    }
    if (m_active[Memory]) {
        sampleMemory();
    }
    if (m_active[Disk]) {
        if (m_frames % SlowFrames == 0) {
            sampleDriveList(true);
        }
        sampleDisks();
    }
    if (m_active[Network]) {
        sampleNetwork(true);
    }
    if (m_active[Os]) {
        sampleOs();
    }
    ++m_frames;

    // like the ksystemstats daemon: each client gets its own sensors, as a signal sent to it alone
    for (auto client = m_clients.cbegin(); client != m_clients.cend(); ++client) {
        KSysGuard::SensorDataList data;
        for (auto id = client.value().cbegin(); id != client.value().cend(); ++id) {
            const auto it = m_sensors.constFind(id.key());
            if (it != m_sensors.cend() && it.value().value.isValid()) {
                data << KSysGuard::SensorData(id.key(), it.value().value);
            }
        }
        if (data.isEmpty()) {
            continue;
        }
        QDBusMessage message = QDBusMessage::createTargetedSignal(client.key(),
                                                                  QStringLiteral("/org/kde/ksystemstats1"),
                                                                  QStringLiteral("org.kde.ksystemstats1"),
                                                                  QStringLiteral("newSensorData"));
        message.setArguments({QVariant::fromValue(data)});
        QDBusConnection::sessionBus().send(message);
    }
}

// Without subscribers nothing is measured. A list or a single value asked for then gets fresh numbers (not rates).
void SysStats::refreshIfIdle()
{
    if (m_timer.isActive()) {
        return;
    }
    const qint64 now = m_clock.elapsed();
    if (m_lastIdleRefresh && now - m_lastIdleRefresh < IdleRefreshMs) {
        return;
    }
    m_lastIdleRefresh = now ? now : 1;
    sampleMemory();
    sampleDriveList(true);
    sampleNetwork(true);
    sampleOs();
    m_previous[Network] = 0;
}

// Seconds since this kind of sensor was measured last, 0 if its rates have to start again
double SysStats::elapsed(Subsystem s)
{
    const qint64 now = std::max<qint64>(m_clock.nsecsElapsed(), 1);
    const double seconds = m_previous[s] ? double(now - m_previous[s]) / 1e9 : 0.0;
    m_previous[s] = now;
    return seconds;
}

void SysStats::add(const QString &id, const QString &name, const QString &shortName, QMetaType::Type type, KSysGuard::Unit unit, qreal max)
{
    Sensor sensor;
    sensor.info.name = name;
    sensor.info.shortName = shortName;
    sensor.info.variantType = static_cast<QVariant::Type>(type);
    sensor.info.unit = unit;
    sensor.info.min = 0;
    sensor.info.max = max;
    m_sensors.insert(id, sensor);
}

void SysStats::set(const QString &id, const QVariant &value)
{
    const auto it = m_sensors.find(id);
    if (it != m_sensors.end()) {
        it.value().value = value;
    }
}

void SysStats::removeObject(const QString &prefix, bool announce)
{
    QStringList gone;
    for (auto it = m_sensors.cbegin(); it != m_sensors.cend(); ++it) {
        if (it.key().startsWith(prefix)) {
            gone << it.key();
        }
    }
    for (const QString &id : std::as_const(gone)) {
        m_sensors.remove(id);
        if (announce) {
            Q_EMIT sensorRemoved(id);
        }
    }
    m_groups.remove(prefix.chopped(1));
}

// ---- CPU -----------------------------------------------------------------------------------------------------------

void SysStats::setupCpu()
{
    // packages and physical cores
    int packages = 0;
    int physicalCores = 0;
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (length) {
        QVarLengthArray<char, 4096> buffer(static_cast<qsizetype>(length));
        if (GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length)) {
            DWORD offset = 0;
            while (offset + sizeof(DWORD) * 2 <= length) {
                const auto *entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buffer.constData() + offset);
                if (!entry->Size) {
                    break;
                }
                if (entry->Relationship == RelationProcessorPackage) {
                    ++packages;
                } else if (entry->Relationship == RelationProcessorCore) {
                    ++physicalCores;
                }
                offset += entry->Size;
            }
        }
    }

    // logical processors: as many as the per-processor times list (the processor group this process runs in)
    int logical = 0;
    if (m_ntQuery) {
        const DWORD all = std::max<DWORD>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), 1);
        QVarLengthArray<ProcessorPerformance, 64> times(static_cast<qsizetype>(all));
        ULONG got = 0;
        const auto query = reinterpret_cast<NtQuerySystemInformationFn>(m_ntQuery);
        if (query(ClassProcessorPerformance, times.data(), ULONG(all * sizeof(ProcessorPerformance)), &got) >= 0) {
            logical = int(got / sizeof(ProcessorPerformance));
        }
    }

    const QString all = QStringLiteral("cpu/all/");
    add(all + QStringLiteral("usage"), i18ndc(Plugins, "@title", "Total Usage"), i18ndc(Plugins, "@title, Short for 'Total Usage'", "Usage"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(all + QStringLiteral("system"), i18ndc(Plugins, "@title", "System Usage"), i18ndc(Plugins, "@title, Short for 'System Usage'", "System"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(all + QStringLiteral("user"), i18ndc(Plugins, "@title", "User Usage"), i18ndc(Plugins, "@title, Short for 'User Usage'", "User"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(all + QStringLiteral("cpuCount"), i18ndc(Plugins, "@title", "Number of CPUs"), i18ndc(Plugins, "@title, Short fort 'Number of CPUs'", "CPUs"), QMetaType::UInt, KSysGuard::UnitNone);
    add(all + QStringLiteral("coreCount"), i18ndc(Plugins, "@title", "Number of Cores"), i18ndc(Plugins, "@title, Short fort 'Number of Cores'", "Cores"), QMetaType::UInt, KSysGuard::UnitNone);
    add(all + QStringLiteral("averageFrequency"), i18ndc(Plugins, "@title", "Average CPU Frequency"), i18ndc(Plugins, "@title, Short for 'Average CPU Frequency'", "Average Frequency"), QMetaType::Double, KSysGuard::UnitMegaHertz);
    add(all + QStringLiteral("maximumFrequency"), i18ndc(Plugins, "@title", "Maximum CPU Frequency"), i18ndc(Plugins, "@title, Short for 'Maximum CPU Frequency'", "Max Frequency"), QMetaType::Double, KSysGuard::UnitMegaHertz);
    add(all + QStringLiteral("minimumFrequency"), i18ndc(Plugins, "@title", "Minimum CPU Frequency"), i18ndc(Plugins, "@title, Short for 'Minimum CPU Frequency'", "Min Frequency"), QMetaType::Double, KSysGuard::UnitMegaHertz);
    if (packages > 0) {
        set(all + QStringLiteral("cpuCount"), uint(packages));
    }
    if (physicalCores > 0) {
        set(all + QStringLiteral("coreCount"), uint(physicalCores));
    }

    m_cores.resize(logical);
    for (int i = 0; i < logical; ++i) {
        const QString object = QStringLiteral("cpu/cpu%1").arg(i);
        const QString name = i18ndc(Plugins, "@title", "Core %1", i + 1);
        m_groups.insert(object, name);
        Core &core = m_cores[i];
        core.usage = object + QStringLiteral("/usage");
        core.system = object + QStringLiteral("/system");
        core.user = object + QStringLiteral("/user");
        core.frequency = object + QStringLiteral("/frequency");
        add(core.usage, withPrefix(name, i18ndc(Plugins, "@title", "Total Usage")), name, QMetaType::Double, KSysGuard::UnitPercent, 100);
        add(core.system, withPrefix(name, i18ndc(Plugins, "@title", "System Usage")), name, QMetaType::Double, KSysGuard::UnitPercent, 100);
        add(core.user, withPrefix(name, i18ndc(Plugins, "@title", "User Usage")), name, QMetaType::Double, KSysGuard::UnitPercent, 100);
        add(core.frequency, withPrefix(name, i18ndc(Plugins, "@title", "Current Frequency")), name, QMetaType::Double, KSysGuard::UnitMegaHertz);
    }
}

void SysStats::sampleCpu()
{
    const int count = int(m_cores.size());
    if (!m_ntQuery || count == 0) {
        return;
    }
    const DWORD all = std::max<DWORD>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), DWORD(count));
    QVarLengthArray<ProcessorPerformance, 64> times(static_cast<qsizetype>(all));
    ULONG got = 0;
    const auto query = reinterpret_cast<NtQuerySystemInformationFn>(m_ntQuery);
    if (query(ClassProcessorPerformance, times.data(), ULONG(all * sizeof(ProcessorPerformance)), &got) < 0) {
        return;
    }
    const int have = std::min(count, int(got / sizeof(ProcessorPerformance)));
    const bool rates = elapsed(Cpu) > 0;

    CpuTimes sum;
    for (int i = 0; i < have; ++i) {
        CpuTimes now;
        now.idle = quint64(times[i].idleTime.QuadPart);
        now.kernel = quint64(times[i].kernelTime.QuadPart);
        now.user = quint64(times[i].userTime.QuadPart);
        sum.idle += now.idle;
        sum.kernel += now.kernel;
        sum.user += now.user;
        Core &core = m_cores[i];
        if (rates) {
            const double idle = double(now.idle - core.prev.idle);
            const double kernel = double(now.kernel - core.prev.kernel);
            const double user = double(now.user - core.prev.user);
            const double total = kernel + user;
            if (total > 0) {
                set(core.usage, percent(total - idle, total));
                set(core.system, percent(kernel - idle, total));
                set(core.user, percent(user, total));
            }
        }
        core.prev = now;
    }
    if (rates) {
        const double idle = double(sum.idle - m_allPrev.idle);
        const double kernel = double(sum.kernel - m_allPrev.kernel);
        const double user = double(sum.user - m_allPrev.user);
        const double total = kernel + user;
        if (total > 0) {
            set(QStringLiteral("cpu/all/usage"), percent(total - idle, total));
            set(QStringLiteral("cpu/all/system"), percent(kernel - idle, total));
            set(QStringLiteral("cpu/all/user"), percent(user, total));
        }
    }
    m_allPrev = sum;

    // frequency, as the power manager of Windows reports it
    QVarLengthArray<ProcessorPower, 64> power(static_cast<qsizetype>(all));
    if (CallNtPowerInformation(ProcessorInformation, nullptr, 0, power.data(), ULONG(all * sizeof(ProcessorPower))) == 0) {
        double total = 0;
        double lowest = 0;
        double highest = 0;
        int counted = 0;
        for (int i = 0; i < have; ++i) {
            const double mhz = double(power[i].currentMhz);
            if (mhz <= 0) {
                continue;
            }
            set(m_cores[i].frequency, mhz);
            total += mhz;
            lowest = counted ? std::min(lowest, mhz) : mhz;
            highest = std::max(highest, mhz);
            ++counted;
        }
        if (counted) {
            set(QStringLiteral("cpu/all/averageFrequency"), total / counted);
            set(QStringLiteral("cpu/all/minimumFrequency"), lowest);
            set(QStringLiteral("cpu/all/maximumFrequency"), highest);
        }
    }
}

// ---- memory --------------------------------------------------------------------------------------------------------

void SysStats::setupMemory()
{
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    const qreal total = GlobalMemoryStatusEx(&status) ? qreal(status.ullTotalPhys) : 0;
    const QString physical = QStringLiteral("memory/physical/");
    add(physical + QStringLiteral("total"), i18ndc(Plugins, "@title", "Total Physical Memory"), i18ndc(Plugins, "@title, Short for 'Total Physical Memory'", "Total"), QMetaType::ULongLong, KSysGuard::UnitByte);
    add(physical + QStringLiteral("used"), i18ndc(Plugins, "@title", "Used Physical Memory"), i18ndc(Plugins, "@title, Short for 'Used Physical Memory'", "Used"), QMetaType::ULongLong, KSysGuard::UnitByte, total);
    add(physical + QStringLiteral("free"), i18ndc(Plugins, "@title", "Free Physical Memory"), i18ndc(Plugins, "@title, Short for 'Free Physical Memory'", "Free"), QMetaType::ULongLong, KSysGuard::UnitByte, total);
    add(physical + QStringLiteral("usedPercent"), i18ndc(Plugins, "@title", "Used Physical Memory Percentage"), i18ndc(Plugins, "@title, Short for 'Used Physical Memory'", "Used"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(physical + QStringLiteral("freePercent"), i18ndc(Plugins, "@title", "Free Physical Memory Percentage"), i18ndc(Plugins, "@title, Short for 'Free Physical Memory'", "Free"), QMetaType::Double, KSysGuard::UnitPercent, 100);
}

void SysStats::sampleMemory()
{
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status) && status.ullTotalPhys) {
        const quint64 total = status.ullTotalPhys;
        const quint64 available = std::min<quint64>(status.ullAvailPhys, total);
        set(QStringLiteral("memory/physical/total"), total);
        set(QStringLiteral("memory/physical/used"), total - available);
        set(QStringLiteral("memory/physical/free"), available);
        set(QStringLiteral("memory/physical/usedPercent"), percent(double(total - available), double(total)));
        set(QStringLiteral("memory/physical/freePercent"), percent(double(available), double(total)));
    }

    // page files: size and use of all of them together
    if (!m_ntQuery) {
        return;
    }
    QVarLengthArray<char, 2048> buffer(2048);
    ULONG got = 0;
    const auto query = reinterpret_cast<NtQuerySystemInformationFn>(m_ntQuery);
    LONG status2 = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        memset(buffer.data(), 0, size_t(buffer.size()));
        got = 0;
        status2 = query(ClassPageFile, buffer.data(), ULONG(buffer.size()), &got);
        if (status2 != LONG(0xC0000004)) { // STATUS_INFO_LENGTH_MISMATCH
            break;
        }
        buffer.resize(buffer.size() * 4);
    }
    if (status2 < 0 || got < sizeof(PageFile)) {
        return; // no page file, or not told
    }
    quint64 totalPages = 0;
    quint64 usedPages = 0;
    ULONG offset = 0;
    while (offset + sizeof(PageFile) <= got && offset + sizeof(PageFile) <= ULONG(buffer.size())) {
        const auto *file = reinterpret_cast<const PageFile *>(buffer.constData() + offset);
        totalPages += file->totalSize;
        usedPages += file->totalInUse;
        if (!file->nextEntryOffset) {
            break;
        }
        offset += file->nextEntryOffset;
    }
    if (!totalPages) {
        return;
    }
    const QString swap = QStringLiteral("memory/swap/");
    const quint64 total = totalPages * m_pageSize;
    const quint64 used = std::min(usedPages, totalPages) * m_pageSize;
    if (!m_hasSwap) {
        m_hasSwap = true;
        m_groups.insert(QStringLiteral("memory/swap"), i18ndc(Plugins, "@title", "Swap Memory"));
        add(swap + QStringLiteral("total"), i18ndc(Plugins, "@title", "Total Swap Memory"), i18ndc(Plugins, "@title, Short for 'Total Swap Memory'", "Total"), QMetaType::ULongLong, KSysGuard::UnitByte);
        add(swap + QStringLiteral("used"), i18ndc(Plugins, "@title", "Used Swap Memory"), i18ndc(Plugins, "@title, Short for 'Used Swap Memory'", "Used"), QMetaType::ULongLong, KSysGuard::UnitByte, qreal(total));
        add(swap + QStringLiteral("free"), i18ndc(Plugins, "@title", "Free Swap Memory"), i18ndc(Plugins, "@title, Short for 'Free Swap Memory'", "Free"), QMetaType::ULongLong, KSysGuard::UnitByte, qreal(total));
        add(swap + QStringLiteral("usedPercent"), i18ndc(Plugins, "@title", "Used Swap Memory Percentage"), i18ndc(Plugins, "@title, Short for 'Used Swap Memory'", "Used"), QMetaType::Double, KSysGuard::UnitPercent, 100);
        add(swap + QStringLiteral("freePercent"), i18ndc(Plugins, "@title", "Free Swap Memory Percentage"), i18ndc(Plugins, "@title, Short for 'Free Swap Memory'", "Free"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    }
    set(swap + QStringLiteral("total"), total);
    set(swap + QStringLiteral("used"), used);
    set(swap + QStringLiteral("free"), total - used);
    set(swap + QStringLiteral("usedPercent"), percent(double(used), double(total)));
    set(swap + QStringLiteral("freePercent"), percent(double(total - used), double(total)));
}

// ---- disks ---------------------------------------------------------------------------------------------------------

void SysStats::setupDiskTotals()
{
    const QString all = QStringLiteral("disk/all/");
    add(all + QStringLiteral("total"), i18ndc(Plugins, "@title", "Total Space"), i18ndc(Plugins, "@title Short for 'Total Space'", "Total"), QMetaType::ULongLong, KSysGuard::UnitByte);
    add(all + QStringLiteral("used"), i18ndc(Plugins, "@title", "Used Space"), i18ndc(Plugins, "@title Short for 'Used Space'", "Used"), QMetaType::ULongLong, KSysGuard::UnitByte);
    add(all + QStringLiteral("free"), i18ndc(Plugins, "@title", "Free Space"), i18ndc(Plugins, "@title Short for 'Free Space'", "Free"), QMetaType::ULongLong, KSysGuard::UnitByte);
    add(all + QStringLiteral("usedPercent"), i18ndc(Plugins, "@title", "Percentage Used"), i18ndc(Plugins, "@title, Short for `Percentage Used", "Used"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(all + QStringLiteral("freePercent"), i18ndc(Plugins, "@title", "Percentage Free"), i18ndc(Plugins, "@title, Short for `Percentage Free", "Free"), QMetaType::Double, KSysGuard::UnitPercent, 100);
    add(all + QStringLiteral("read"), i18ndc(Plugins, "@title", "Read Rate"), i18ndc(Plugins, "@title Short for 'Read Rate'", "Read"), QMetaType::Double, KSysGuard::UnitByteRate);
    add(all + QStringLiteral("write"), i18ndc(Plugins, "@title", "Write Rate"), i18ndc(Plugins, "@title Short for 'Write Rate'", "Write"), QMetaType::Double, KSysGuard::UnitByteRate);
}

// Fixed drives with a letter, and how full they are
void SysStats::sampleDriveList(bool announce)
{
    const DWORD letters = GetLogicalDrives();
    quint64 allTotal = 0;
    quint64 allFree = 0;
    for (char letter = 'A'; letter <= 'Z'; ++letter) {
        const wchar_t root[] = {wchar_t(letter), L':', L'\\', 0};
        ULARGE_INTEGER callerFree, total, free;
        const bool present = (letters & (1u << (letter - 'A'))) && GetDriveTypeW(root) == DRIVE_FIXED
            && GetDiskFreeSpaceExW(root, &callerFree, &total, &free) && total.QuadPart > 0;
        auto it = m_drives.find(letter);
        if (!present) {
            if (it != m_drives.end()) {
                removeObject(it.value().prefix, announce);
                m_drives.erase(it);
            }
            continue;
        }
        if (it == m_drives.end()) {
            Drive drive;
            const QString object = QStringLiteral("disk/") + QLatin1Char(letter);
            const QString name = QString(QLatin1Char(letter)) + QLatin1Char(':');
            drive.prefix = object + QLatin1Char('/');
            m_groups.insert(object, name);
            const qreal size = qreal(total.QuadPart);
            add(drive.prefix + QStringLiteral("name"), i18ndc(Plugins, "@title", "Name"), i18ndc(Plugins, "@title", "Name"), QMetaType::QString, KSysGuard::UnitNone);
            add(drive.prefix + QStringLiteral("total"), withPrefix(name, i18ndc(Plugins, "@title", "Total Space")), name, QMetaType::ULongLong, KSysGuard::UnitByte);
            add(drive.prefix + QStringLiteral("used"), withPrefix(name, i18ndc(Plugins, "@title", "Used Space")), name, QMetaType::ULongLong, KSysGuard::UnitByte, size);
            add(drive.prefix + QStringLiteral("free"), withPrefix(name, i18ndc(Plugins, "@title", "Free Space")), name, QMetaType::ULongLong, KSysGuard::UnitByte, size);
            add(drive.prefix + QStringLiteral("usedPercent"), withPrefix(name, i18ndc(Plugins, "@title", "Percentage Used")), name, QMetaType::Double, KSysGuard::UnitPercent, 100);
            add(drive.prefix + QStringLiteral("freePercent"), withPrefix(name, i18ndc(Plugins, "@title", "Percentage Free")), name, QMetaType::Double, KSysGuard::UnitPercent, 100);
            add(drive.prefix + QStringLiteral("read"), withPrefix(name, i18ndc(Plugins, "@title", "Read Rate")), name, QMetaType::Double, KSysGuard::UnitByteRate);
            add(drive.prefix + QStringLiteral("write"), withPrefix(name, i18ndc(Plugins, "@title", "Write Rate")), name, QMetaType::Double, KSysGuard::UnitByteRate);
            set(drive.prefix + QStringLiteral("name"), name);
            it = m_drives.insert(letter, drive);
            if (announce) {
                for (const char *property : {"name", "total", "used", "free", "usedPercent", "freePercent", "read", "write"}) {
                    Q_EMIT sensorAdded(drive.prefix + QLatin1String(property));
                }
            }
        }
        Drive &drive = it.value();
        drive.total = total.QuadPart;
        drive.free = std::min<quint64>(free.QuadPart, total.QuadPart);
        allTotal += drive.total;
        allFree += drive.free;
        set(drive.prefix + QStringLiteral("total"), drive.total);
        set(drive.prefix + QStringLiteral("used"), drive.total - drive.free);
        set(drive.prefix + QStringLiteral("free"), drive.free);
        set(drive.prefix + QStringLiteral("usedPercent"), percent(double(drive.total - drive.free), double(drive.total)));
        set(drive.prefix + QStringLiteral("freePercent"), percent(double(drive.free), double(drive.total)));
    }
    set(QStringLiteral("disk/all/total"), allTotal);
    set(QStringLiteral("disk/all/used"), allTotal - allFree);
    set(QStringLiteral("disk/all/free"), allFree);
    set(QStringLiteral("disk/all/usedPercent"), percent(double(allTotal - allFree), double(allTotal)));
    set(QStringLiteral("disk/all/freePercent"), percent(double(allFree), double(allTotal)));
}

// Bytes read and written per second, from the counters Windows keeps for each volume. The volume is opened without
// any access right (enough for this request, and allowed for standard users) and closed again at once, so that this
// never keeps a drive from being removed.
void SysStats::sampleDisks()
{
    const double seconds = elapsed(Disk);
    double allRead = 0;
    double allWrite = 0;
    bool anyRate = false;
    for (auto it = m_drives.begin(); it != m_drives.end(); ++it) {
        Drive &drive = it.value();
        const wchar_t device[] = {L'\\', L'\\', L'.', L'\\', wchar_t(it.key()), L':', 0};
        HANDLE volume = CreateFileW(device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (volume == INVALID_HANDLE_VALUE) {
            drive.primed = false;
            continue;
        }
        DISK_PERFORMANCE counters;
        DWORD returned = 0;
        const bool ok = DeviceIoControl(volume, IOCTL_DISK_PERFORMANCE, nullptr, 0, &counters, sizeof(counters), &returned, nullptr);
        CloseHandle(volume);
        if (!ok) {
            drive.primed = false;
            continue;
        }
        drive.hasCounters = true;
        const quint64 read = quint64(counters.BytesRead.QuadPart);
        const quint64 written = quint64(counters.BytesWritten.QuadPart);
        if (drive.primed && seconds > 0 && read >= drive.read && written >= drive.written) {
            const double readRate = double(read - drive.read) / seconds;
            const double writeRate = double(written - drive.written) / seconds;
            set(drive.prefix + QStringLiteral("read"), readRate);
            set(drive.prefix + QStringLiteral("write"), writeRate);
            allRead += readRate;
            allWrite += writeRate;
            anyRate = true;
        }
        drive.read = read;
        drive.written = written;
        drive.primed = true;
    }
    if (anyRate) {
        set(QStringLiteral("disk/all/read"), allRead);
        set(QStringLiteral("disk/all/write"), allWrite);
    }
}

// ---- network -------------------------------------------------------------------------------------------------------

void SysStats::setupNetworkTotals()
{
    const QString all = QStringLiteral("network/all/");
    add(all + QStringLiteral("download"), i18ndc(Plugins, "@title", "Download Rate"), i18ndc(Plugins, "@title Short for Download Rate", "Download"), QMetaType::Double, KSysGuard::UnitByteRate);
    add(all + QStringLiteral("upload"), i18ndc(Plugins, "@title", "Upload Rate"), i18ndc(Plugins, "@title Short for Upload Rate", "Upload"), QMetaType::Double, KSysGuard::UnitByteRate);
    add(all + QStringLiteral("downloadBits"), i18ndc(Plugins, "@title", "Download Rate"), i18ndc(Plugins, "@title Short for Download Rate", "Download"), QMetaType::Double, KSysGuard::UnitBitRate);
    add(all + QStringLiteral("uploadBits"), i18ndc(Plugins, "@title", "Upload Rate"), i18ndc(Plugins, "@title Short for Upload Rate", "Upload"), QMetaType::Double, KSysGuard::UnitBitRate);
    add(all + QStringLiteral("totalDownload"), i18ndc(Plugins, "@title", "Total Downloaded"), i18ndc(Plugins, "@title Short for Total Downloaded", "Downloaded"), QMetaType::ULongLong, KSysGuard::UnitByte);
    add(all + QStringLiteral("totalUpload"), i18ndc(Plugins, "@title", "Total Uploaded"), i18ndc(Plugins, "@title Short for Total Uploaded", "Uploaded"), QMetaType::ULongLong, KSysGuard::UnitByte);
}

// Real network adapters (Ethernet, Wi-Fi, mobile): virtual adapters carry the same traffic a second time, and are left out
void SysStats::sampleNetwork(bool announce)
{
    PMIB_IF_TABLE2 table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR || !table) {
        return;
    }
    const double seconds = elapsed(Network);
    for (auto it = m_adapters.begin(); it != m_adapters.end(); ++it) {
        it.value().seen = false;
    }
    double allDown = 0;
    double allUp = 0;
    quint64 allIn = 0;
    quint64 allOut = 0;
    bool anyRate = false;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2 &row = table->Table[i];
        if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || !row.InterfaceAndOperStatusFlags.HardwareInterface || row.InterfaceAndOperStatusFlags.FilterInterface) {
            continue;
        }
        const quint64 key = row.InterfaceLuid.Value;
        auto it = m_adapters.find(key);
        if (it == m_adapters.end()) {
            const QString alias = QString::fromWCharArray(row.Alias);
            QString id = idPart(alias);
            if (id.isEmpty() || id == QLatin1String("all") || m_groups.contains(QStringLiteral("network/") + id)) {
                id += QLatin1Char('_') + QString::number(row.InterfaceIndex);
            }
            Adapter adapter;
            const QString object = QStringLiteral("network/") + id;
            adapter.prefix = object + QLatin1Char('/');
            m_groups.insert(object, alias);
            add(adapter.prefix + QStringLiteral("download"), withPrefix(alias, i18ndc(Plugins, "@title", "Download Rate")), alias, QMetaType::Double, KSysGuard::UnitByteRate);
            add(adapter.prefix + QStringLiteral("upload"), withPrefix(alias, i18ndc(Plugins, "@title", "Upload Rate")), alias, QMetaType::Double, KSysGuard::UnitByteRate);
            add(adapter.prefix + QStringLiteral("downloadBits"), withPrefix(alias, i18ndc(Plugins, "@title", "Download Rate")), alias, QMetaType::Double, KSysGuard::UnitBitRate);
            add(adapter.prefix + QStringLiteral("uploadBits"), withPrefix(alias, i18ndc(Plugins, "@title", "Upload Rate")), alias, QMetaType::Double, KSysGuard::UnitBitRate);
            add(adapter.prefix + QStringLiteral("totalDownload"), withPrefix(alias, i18ndc(Plugins, "@title", "Total Downloaded")), alias, QMetaType::ULongLong, KSysGuard::UnitByte);
            add(adapter.prefix + QStringLiteral("totalUpload"), withPrefix(alias, i18ndc(Plugins, "@title", "Total Uploaded")), alias, QMetaType::ULongLong, KSysGuard::UnitByte);
            it = m_adapters.insert(key, adapter);
            if (announce) {
                for (const char *property : {"download", "upload", "downloadBits", "uploadBits", "totalDownload", "totalUpload"}) {
                    Q_EMIT sensorAdded(adapter.prefix + QLatin1String(property));
                }
            }
        }
        Adapter &adapter = it.value();
        adapter.seen = true;
        const quint64 in = row.InOctets;
        const quint64 out = row.OutOctets;
        allIn += in;
        allOut += out;
        if (adapter.primed && seconds > 0 && in >= adapter.in && out >= adapter.out) {
            const double down = double(in - adapter.in) / seconds;
            const double up = double(out - adapter.out) / seconds;
            set(adapter.prefix + QStringLiteral("download"), down);
            set(adapter.prefix + QStringLiteral("upload"), up);
            set(adapter.prefix + QStringLiteral("downloadBits"), down * 8);
            set(adapter.prefix + QStringLiteral("uploadBits"), up * 8);
            allDown += down;
            allUp += up;
            anyRate = true;
        }
        set(adapter.prefix + QStringLiteral("totalDownload"), in);
        set(adapter.prefix + QStringLiteral("totalUpload"), out);
        adapter.in = in;
        adapter.out = out;
        adapter.primed = true;
    }
    FreeMibTable(table);

    for (auto it = m_adapters.begin(); it != m_adapters.end();) {
        if (it.value().seen) {
            ++it;
        } else {
            removeObject(it.value().prefix, announce);
            it = m_adapters.erase(it);
        }
    }
    set(QStringLiteral("network/all/totalDownload"), allIn);
    set(QStringLiteral("network/all/totalUpload"), allOut);
    if (anyRate || (seconds > 0 && m_adapters.isEmpty())) {
        set(QStringLiteral("network/all/download"), allDown);
        set(QStringLiteral("network/all/upload"), allUp);
        set(QStringLiteral("network/all/downloadBits"), allDown * 8);
        set(QStringLiteral("network/all/uploadBits"), allUp * 8);
    }
}

// ---- system --------------------------------------------------------------------------------------------------------

void SysStats::sampleOs()
{
    set(QStringLiteral("os/system/uptime"), double(GetTickCount64() / 1000));
}

// ---- adaptor -------------------------------------------------------------------------------------------------------

SysStatsAdaptor::SysStatsAdaptor(SysStats *parent)
    : QDBusAbstractAdaptor(parent)
    , m_stats(parent)
{
    // sensorAdded and sensorRemoved of SysStats go out as signals of this interface
    setAutoRelaySignals(true);
}

QHash<QString, KSysGuard::SensorInfo> SysStatsAdaptor::allSensors()
{
    return m_stats->allSensors();
}

QHash<QString, KSysGuard::SensorInfo> SysStatsAdaptor::sensors(const QStringList &sensorsIds)
{
    return m_stats->sensors(sensorsIds);
}

void SysStatsAdaptor::subscribe(const QStringList &sensorIds, const QDBusMessage &message)
{
    m_stats->subscribe(message.service(), sensorIds);
}

void SysStatsAdaptor::unsubscribe(const QStringList &sensorIds, const QDBusMessage &message)
{
    m_stats->unsubscribe(message.service(), sensorIds);
}

KSysGuard::SensorDataList SysStatsAdaptor::sensorData(const QStringList &sensorIds)
{
    return m_stats->sensorData(sensorIds);
}

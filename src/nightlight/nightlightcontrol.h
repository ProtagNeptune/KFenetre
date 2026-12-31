/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "nightlightrecord.h"

#include <functional>

/*
 * Reads and changes Night light of Windows. No Qt and no Windows headers here: the registry is behind Store.
 *
 * Windows has no function for it. explorer.exe watches the values of the current user and applies a newer one.
 */
namespace kfenetre::nightlight
{

enum class Key {
    State, ///< on or off now
    Settings, ///< schedule and color temperature
};

enum class ReadResult {
    Ok,
    Missing,
    Failed,
};

/// Where the values are. The real one is RegistryStore, the tests have their own.
class Store
{
public:
    virtual ~Store() = default;

    virtual ReadResult read(Key key, Bytes &data) = 0;
    virtual ReadResult readCloud(Key key, Bytes &data) = 0;
    /// The copies "per device" (per computer) that newer versions of Windows also have. False when they cannot be listed.
    virtual bool readPerDevice(Key key, std::vector<Bytes> &data) = 0;
    /// Changes an existing value, never creates one.
    virtual bool write(Key key, const Bytes &data) = 0;

    virtual std::uint32_t windowsBuild() = 0;
    /// The current time as FILETIME (UTC).
    virtual std::uint64_t fileTime() = 0;
    virtual void wait(int milliseconds) = 0;
};

enum class Access {
    Writable,
    ReadOnly, ///< the values are right, but it is not proven that this version of Windows takes changes
    NotUsedYet, ///< Windows writes complete values only after Night light was used once
    NotAvailable, ///< Windows says that the hardware or the driver cannot do it
    Unknown, ///< not readable, the values mean nothing
};

struct Snapshot {
    Access access = Access::Unknown;
    State state;
    Settings settings;
};

/// Only what is set is changed.
struct Change {
    std::optional<bool> on;
    std::optional<bool> scheduled;
    std::optional<bool> sunsetToSunrise;
    std::optional<Time> switchOn;
    std::optional<Time> switchOff;
    std::optional<int> kelvin;
};

/// The builds of Windows 11 on which others have proven that a change of these values is applied.
bool isProvenBuild(std::uint32_t build);

class Control
{
public:
    explicit Control(Store &store);

    Snapshot read();

    /**
     * Writes, reads again, and puts the old value back if Windows did not take the new one.
     * Takes up to two seconds: not for the thread of the user interface.
     */
    bool apply(const Change &change);

private:
    using EditFunction = std::function<Edit(Record &)>;

    bool update(Key key, const EditFunction &edit, int milliseconds);
    bool refreshColor();
    std::uint64_t unixTime();

    Store &m_store;
    std::uint64_t m_highestStamp[2] = {0, 0};
};

} // namespace kfenetre::nightlight

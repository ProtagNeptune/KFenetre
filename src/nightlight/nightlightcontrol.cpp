/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "nightlightcontrol.h"

#include <algorithm>
#include <iterator>

namespace kfenetre::nightlight
{

namespace
{

// Windows takes back what it does not accept within about 70 ms
constexpr int VerifyTime = 150;
// How long Windows itself keeps the preview on after a click on its slider
constexpr int PreviewTime = 60;
// Windows switches by itself when the schedule changes
constexpr int SettleTime = 400;

std::size_t indexOf(Key key)
{
    return key == Key::State ? 0 : 1;
}

/// The record, if every byte is understood and it would be written again in the same way.
std::optional<Record> parseExact(const Bytes &data)
{
    std::optional<Record> record = Record::parse(data);
    if (record && record->encode() != data) {
        return std::nullopt;
    }
    return record;
}

} // namespace

bool isProvenBuild(std::uint32_t build)
{
    // 23H2, 24H2, 26H2. The sources are in the header of patch 0061.
    // Not 25H2 (26200): three projects write there, but one saw Windows ignore the values and its own switch stop working.
    constexpr std::uint32_t proven[] = {22631, 26100, 26300};
    return std::find(std::begin(proven), std::end(proven), build) != std::end(proven);
}

Control::Control(Store &store)
    : m_store(store)
{
}

Snapshot Control::read()
{
    Snapshot snapshot;

    Bytes stateData;
    Bytes settingsData;
    const ReadResult stateResult = m_store.read(Key::State, stateData);
    const ReadResult settingsResult = m_store.read(Key::Settings, settingsData);
    if (stateResult == ReadResult::Failed || settingsResult == ReadResult::Failed) {
        return snapshot;
    }
    if (stateResult == ReadResult::Missing || settingsResult == ReadResult::Missing) {
        snapshot.access = Access::NotUsedYet;
        return snapshot;
    }

    std::optional<Record> stateRecord = parseExact(stateData);
    std::optional<Record> settingsRecord = parseExact(settingsData);
    if (!stateRecord || !settingsRecord) {
        return snapshot;
    }

    bool writable = isProvenBuild(m_store.windowsBuild());

    // Windows also has a copy for this computer, which the versions known today do not use. If one is newer and says
    // something else, this Windows does use it: show that one, and change nothing.
    const auto checkPerDevice = [this, &writable](Key key, std::optional<Record> &record) {
        std::vector<Bytes> copies;
        if (!m_store.readPerDevice(key, copies)) {
            writable = false;
            return;
        }
        for (const Bytes &data : copies) {
            const std::optional<Record> copy = parseExact(data);
            if (!copy) {
                writable = false;
            } else if (copy->stamp() > record->stamp() && !copy->sameContent(*record)) {
                writable = false;
                record = copy;
            }
        }
    };
    checkPerDevice(Key::State, stateRecord);
    checkPerDevice(Key::Settings, settingsRecord);

    const std::optional<State> state = stateRecord->state();
    const std::optional<Settings> settings = settingsRecord->settings();
    if (!state || !settings) {
        return snapshot;
    }
    snapshot.state = *state;
    snapshot.settings = *settings;

    for (const Key key : {Key::State, Key::Settings}) {
        Bytes cloud;
        const ReadResult result = m_store.readCloud(key, cloud);
        if (result == ReadResult::Failed || (result == ReadResult::Ok && !parseCloudStamp(cloud))) {
            writable = false;
        }
    }

    if (!state->available) {
        snapshot.access = Access::NotAvailable;
    } else if (!stateRecord->hasContent() || !settingsRecord->hasContent() || state->changedAt == 0) {
        snapshot.access = Access::NotUsedYet;
    } else if (!writable || stateRecord->isDerived() || settingsRecord->isDerived()) {
        snapshot.access = Access::ReadOnly;
    } else {
        snapshot.access = Access::Writable;
    }
    return snapshot;
}

std::uint64_t Control::unixTime()
{
    constexpr std::uint64_t ticksPerSecond = 10000000;
    constexpr std::uint64_t secondsBefore1970 = 11644473600;
    const std::uint64_t seconds = m_store.fileTime() / ticksPerSecond;
    return seconds > secondsBefore1970 ? seconds - secondsBefore1970 : 0;
}

bool Control::update(Key key, const EditFunction &edit, int milliseconds)
{
    Bytes oldData;
    if (m_store.read(key, oldData) != ReadResult::Ok) {
        return false;
    }
    const std::optional<Record> oldRecord = parseExact(oldData);
    if (!oldRecord) {
        return false;
    }

    Record record = *oldRecord;
    switch (edit(record)) {
    case Edit::Unchanged:
        return true;
    case Edit::Refused:
        return false;
    case Edit::Changed:
        break;
    }

    std::uint64_t cloudStamp = 0;
    Bytes cloudData;
    const ReadResult cloudResult = m_store.readCloud(key, cloudData);
    if (cloudResult == ReadResult::Ok) {
        const std::optional<std::uint64_t> stamp = parseCloudStamp(cloudData);
        if (!stamp) {
            return false;
        }
        cloudStamp = *stamp;
    } else if (cloudResult == ReadResult::Failed) {
        return false;
    }

    std::uint64_t &highest = m_highestStamp[indexOf(key)];
    record.setStamp(nextStamp(unixTime(), oldRecord->stamp(), cloudStamp, highest));
    const Bytes newData = record.encode();

    // The new value must be one that this parser reads back
    const std::optional<Record> check = parseExact(newData);
    if (!check || check->stamp() != record.stamp() || !check->sameContent(record)) {
        return false;
    }

    // Written by Windows or another program in the meantime
    Bytes currentData;
    if (m_store.read(key, currentData) != ReadResult::Ok || currentData != oldData) {
        return false;
    }

    if (!m_store.write(key, newData)) {
        return false;
    }
    highest = record.stamp();
    m_store.wait(milliseconds);

    const ReadResult result = m_store.read(key, currentData);
    if (result == ReadResult::Ok) {
        if (currentData == newData) {
            return true;
        }
        if (std::optional<Record> current = parseExact(currentData)) {
            // Windows wrote it again itself. Fine if it kept the change; if not, its value is the one that counts.
            return edit(*current) == Edit::Unchanged;
        }
    }

    // Not readable any more: put the old content back. It needs a newer time, or Windows would ignore it.
    Record restored = *oldRecord;
    restored.setStamp(nextStamp(unixTime(), oldRecord->stamp(), cloudStamp, highest));
    if (m_store.write(key, restored.encode())) {
        highest = restored.stamp();
    }
    return false;
}

/// Windows can miss a new color temperature while the light is on. It does what a click on the slider of Windows does:
/// the preview goes on and off again.
bool Control::refreshColor()
{
    const auto setPreview = [](bool on) {
        return [on](Record &record) {
            std::optional<Settings> settings = record.settings();
            if (!settings) {
                return Edit::Refused;
            }
            settings->previewing = on;
            return record.setSettings(*settings);
        };
    };
    const bool started = update(Key::Settings, setPreview(true), PreviewTime);
    // Also when the start seems to have failed: the preview must not stay on
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (update(Key::Settings, setPreview(false), VerifyTime)) {
            return started;
        }
    }
    return false;
}

bool Control::apply(const Change &change)
{
    const Snapshot before = read();
    if (before.access != Access::Writable) {
        return false;
    }

    const auto editSettings = [&change](Record &record) {
        std::optional<Settings> settings = record.settings();
        if (!settings) {
            return Edit::Refused;
        }
        settings->scheduled = change.scheduled.value_or(settings->scheduled);
        settings->sunsetToSunrise = change.sunsetToSunrise.value_or(settings->sunsetToSunrise);
        settings->switchOn = change.switchOn.value_or(settings->switchOn);
        settings->switchOff = change.switchOff.value_or(settings->switchOff);
        if (change.kelvin) {
            settings->kelvin = change.kelvin;
        }
        return record.setSettings(*settings);
    };
    if (!update(Key::Settings, editSettings, VerifyTime)) {
        return false;
    }

    const bool scheduleChanged = change.scheduled || change.sunsetToSunrise || change.switchOn || change.switchOff;
    if (scheduleChanged) {
        m_store.wait(SettleTime);
    }

    if (change.on) {
        const bool on = *change.on;
        const auto editState = [this, on](Record &record) {
            return record.setOn(on, m_store.fileTime());
        };
        if (!update(Key::State, editState, VerifyTime)) {
            return false;
        }
    }

    if (change.kelvin && change.kelvin != before.settings.kelvin) {
        const Snapshot now = read();
        if (now.access == Access::Writable && now.state.on) {
            if (now.state.on != before.state.on) {
                m_store.wait(SettleTime);
            }
            return refreshColor();
        }
    }
    return true;
}

} // namespace kfenetre::nightlight

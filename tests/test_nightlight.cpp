// SPDX-License-Identifier: GPL-2.0-or-later
// Night light of Windows: the binary values and the way they are changed. All values here are invented.
#include "check.h"
#include "nightlightcontrol.h"

#include <functional>
#include <string>

using namespace kfenetre::nightlight;

namespace
{

Bytes hex(const std::string &text)
{
    Bytes out;
    int high = -1;
    for (const char c : text) {
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) {
            continue;
        }
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<std::uint8_t>(high * 16 + digit));
            high = -1;
        }
    }
    return out;
}

// Written at 1750000000, changed by the user at FILETIME 134000000000000000
const Bytes StateOff = hex("43 42 01 00 0A 02 01 00 2A 06 80 C3 BB C2 06 2A 2B 0E 13 43 42 01 00 D0 0A 02 C6 14 80 80 9C FF A3 89 84 EE 01 00 00 00 00");
const Bytes StateOn = hex("43 42 01 00 0A 02 01 00 2A 06 80 C3 BB C2 06 2A 2B 0E 15 43 42 01 00 10 00 D0 0A 02 C6 14 80 80 9C FF A3 89 84 EE 01 00 00 00 00");
// The same as StateOff, one second later, with the end mark of a base struct
const Bytes StateOffPerDevice =
    hex("43 42 01 00 0A 02 01 00 2A 06 81 C3 BB C2 06 2A 2B 0E 14 43 42 01 00 D0 0A 02 C6 14 80 80 9C FF A3 89 84 EE 01 01 00 00 00 00");
const Bytes StateOnPerDevice =
    hex("43 42 01 00 0A 02 01 00 2A 06 81 C3 BB C2 06 2A 2B 0E 16 43 42 01 00 10 00 D0 0A 02 C6 14 80 80 9C FF A3 89 84 EE 01 01 00 00 00 00");
const Bytes NeverUsed = hex("43 42 01 00 0A 02 01 00 2A 2A 00 00 00");
// No schedule; the hours are chosen: 21:00 to 7:00; 4000 K
const Bytes SettingsPlain =
    hex("43 42 01 00 0A 02 01 00 2A 06 80 C3 BB C2 06 2A 2B 0E 1C 43 42 01 00 C2 0A 00 CA 14 0E 15 00 CA 1E 0E 07 00 CF 28 C0 3E CA 32 00 CA 3C 00 00 00 00 00");
// Schedule with the sun, 21:30 to 0:00, 2700 K, sunset 19:23, sunrise 7:12, and two fields that nobody knows (80: bool, 300: string)
const Bytes SettingsRich =
    hex("43 42 01 00 0A 02 01 00 2A 06 80 C3 BB C2 06 2A 2B 0E 2D 43 42 01 00 02 01 CA 14 0E 15 2E 1E 00 CA 1E 00 CF 28 98 2A CA 32 0E 13 2E 17 00 "
        "CA 3C 0E 07 2E 0C 00 C2 50 01 E9 2C 01 03 61 62 63 00 00 00 00");
const Bytes CloudOld = hex("43 42 01 00 0A 00 26 80 C3 BB C2 06 00");

constexpr std::uint64_t WrittenAt = 1750000000;
constexpr std::uint64_t NowUnix = 1755526500;
constexpr std::uint64_t NowFileTime = 134000001000000000;

class TestStore : public Store
{
public:
    Bytes state = StateOff;
    Bytes settings = SettingsPlain;
    Bytes stateCloud = CloudOld;
    Bytes settingsCloud = CloudOld;
    std::vector<Bytes> statePerDevice;
    std::vector<Bytes> settingsPerDevice;
    std::uint32_t build = 26100;
    int stateWrites = 0;
    std::vector<Bytes> settingsWritten;
    /// What Windows does after a write
    std::function<void(Key)> windows;

    ReadResult read(Key key, Bytes &data) override
    {
        data = key == Key::State ? state : settings;
        return data.empty() ? ReadResult::Missing : ReadResult::Ok;
    }
    ReadResult readCloud(Key key, Bytes &data) override
    {
        data = key == Key::State ? stateCloud : settingsCloud;
        return data.empty() ? ReadResult::Missing : ReadResult::Ok;
    }
    bool readPerDevice(Key key, std::vector<Bytes> &data) override
    {
        data = key == Key::State ? statePerDevice : settingsPerDevice;
        return true;
    }
    bool write(Key key, const Bytes &data) override
    {
        if (key == Key::State) {
            state = data;
            ++stateWrites;
        } else {
            settings = data;
            settingsWritten.push_back(data);
        }
        if (windows) {
            windows(key);
        }
        return true;
    }
    std::uint32_t windowsBuild() override
    {
        return build;
    }
    std::uint64_t fileTime() override
    {
        return NowFileTime;
    }
    void wait(int) override
    {
    }
};

void testParser()
{
    const std::optional<Record> off = Record::parse(StateOff);
    CHECK(off.has_value());
    if (off) {
        CHECK(off->stamp() == WrittenAt);
        CHECK(off->hasContent() && !off->isDerived());
        const std::optional<State> state = off->state();
        CHECK(state && !state->on && state->changedByUser && state->available && state->changedAt == 134000000000000000);
    }
    const std::optional<Record> on = Record::parse(StateOn);
    CHECK(on && on->state() && on->state()->on);

    const std::optional<Record> perDevice = Record::parse(StateOffPerDevice);
    CHECK(perDevice && perDevice->isDerived() && perDevice->stamp() == WrittenAt + 1);
    CHECK(perDevice && off && on && perDevice->sameContent(*off) && !perDevice->sameContent(*on));

    const std::optional<Record> neverUsed = Record::parse(NeverUsed);
    CHECK(neverUsed && !neverUsed->hasContent() && neverUsed->stamp() == 0);
    CHECK(neverUsed && neverUsed->state() && !neverUsed->state()->on);

    const std::optional<Record> rich = Record::parse(SettingsRich);
    CHECK(rich.has_value());
    if (rich && rich->settings()) {
        const Settings settings = *rich->settings();
        CHECK(settings.scheduled && settings.sunsetToSunrise && !settings.previewing);
        CHECK((settings.switchOn == Time{21, 30} && settings.switchOff == Time{0, 0}));
        CHECK((settings.sunset == Time{19, 23} && settings.sunrise == Time{7, 12}));
        CHECK(settings.kelvin && *settings.kelvin == 2700);
    } else {
        CHECK(false);
    }

    for (const Bytes &data : {StateOff, StateOn, StateOffPerDevice, StateOnPerDevice, NeverUsed, SettingsPlain, SettingsRich}) {
        const std::optional<Record> record = Record::parse(data);
        CHECK(record && record->encode() == data);
        // Cut off anywhere, or with something behind it
        for (std::size_t size = 0; size < data.size(); ++size) {
            CHECK(!Record::parse(Bytes(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(size))));
        }
        Bytes longer = data;
        longer.push_back(0);
        CHECK(!Record::parse(longer));
        // A damaged byte must never crash
        for (std::size_t i = 0; i < data.size(); ++i) {
            for (int bit = 0; bit < 8; ++bit) {
                Bytes damaged = data;
                damaged[i] = static_cast<std::uint8_t>(damaged[i] ^ (1 << bit));
                if (const std::optional<Record> result = Record::parse(damaged)) {
                    result->state();
                    result->settings();
                    result->encode();
                }
            }
        }
    }

    // Another version, another type of a known field, impossible values
    Bytes changed = StateOff;
    changed[2] = 2;
    CHECK(!Record::parse(changed));
    changed = SettingsPlain;
    changed[29] = 24; // 24:00
    CHECK(Record::parse(changed) && !Record::parse(changed)->settings());
    CHECK(!Record::parse(CloudOld));

    CHECK(parseCloudStamp(CloudOld) == std::optional<std::uint64_t>(WrittenAt));
    CHECK(!parseCloudStamp(StateOff));
    CHECK(!parseCloudStamp({}));
}

void testWriter()
{
    std::optional<Record> record = Record::parse(StateOff);
    CHECK(record && record->setOn(false, 1) == Edit::Unchanged && record->encode() == StateOff);
    CHECK(record && record->setOn(true, 134000000000000000) == Edit::Changed && record->encode() == StateOn);
    CHECK(record && record->setOn(false, 134000000000000000) == Edit::Changed && record->encode() == StateOff);

    record = Record::parse(StateOffPerDevice);
    CHECK(record && record->setOn(true, 1) == Edit::Refused);
    record = Record::parse(NeverUsed);
    CHECK(record && record->setOn(true, 1) == Edit::Refused);

    // There and back again gives the same bytes, with the unknown fields
    record = Record::parse(SettingsRich);
    if (record && record->settings()) {
        const Settings before = *record->settings();
        CHECK(record->setSettings(before) == Edit::Unchanged);
        Settings settings = before;
        settings.scheduled = false;
        settings.sunsetToSunrise = false;
        settings.switchOn = {0, 5};
        settings.switchOff = {6, 0};
        settings.kelvin = 6500;
        settings.previewing = true;
        CHECK(record->setSettings(settings) == Edit::Changed);
        const std::optional<Record> again = Record::parse(record->encode());
        CHECK(again && again->settings());
        if (again && again->settings()) {
            const Settings read = *again->settings();
            CHECK(!read.scheduled && !read.sunsetToSunrise && read.previewing);
            CHECK((read.switchOn == Time{0, 5} && read.switchOff == Time{6, 0} && read.kelvin == std::optional<int>(6500)));
            CHECK((read.sunset == Time{19, 23} && read.sunrise == Time{7, 12}));
        }
        CHECK(record->setSettings(before) == Edit::Changed && record->encode() == SettingsRich);

        settings.kelvin = 1000;
        CHECK(record->setSettings(settings) == Edit::Refused);
        settings.kelvin = 4000;
        settings.switchOn = {24, 0};
        CHECK(record->setSettings(settings) == Edit::Refused);
        CHECK(record->encode() == SettingsRich);
    } else {
        CHECK(false);
    }

    CHECK(nextStamp(100, 50, 60, 0) == 100);
    CHECK(nextStamp(100, 100, 0, 0) == 102);
    CHECK(nextStamp(100, 50, 200, 0) == 202);
    CHECK(nextStamp(100, 50, 60, 300) == 302);
}

void testAccess()
{
    const auto accessOf = [](TestStore &store) {
        return Control(store).read().access;
    };

    TestStore store;
    CHECK(accessOf(store) == Access::Writable);
    for (const std::uint32_t build : {22000u, 26101u, 26200u, 28000u, 0u}) {
        store.build = build;
        CHECK(accessOf(store) == Access::ReadOnly);
    }

    store = TestStore();
    store.state = NeverUsed;
    CHECK(accessOf(store) == Access::NotUsedYet);
    store.state.clear();
    CHECK(accessOf(store) == Access::NotUsedYet);
    store.state = hex("43 42 01 00 00");
    CHECK(accessOf(store) == Access::Unknown);

    // The hardware cannot do it (field 30 = false)
    store.state = hex("43 42 01 00 0A 02 01 00 2A 06 80 C3 BB C2 06 2A 2B 0E 08 43 42 01 00 C2 1E 00 00 00 00 00");
    CHECK(accessOf(store) == Access::NotAvailable);

    // The copy for this computer: the same content is fine, also when it is newer; another content is not
    store = TestStore();
    store.statePerDevice = {StateOffPerDevice};
    CHECK(accessOf(store) == Access::Writable);
    store.statePerDevice = {StateOnPerDevice};
    CHECK(accessOf(store) == Access::ReadOnly);
    CHECK(Control(store).read().state.on);
    store.state = hex("43 42 01 00 0A 02 01 00 2A 06 82 C3 BB C2 06 2A 2B 0E 13 43 42 01 00 D0 0A 02 C6 14 80 80 9C FF A3 89 84 EE 01 00 00 00 00");
    CHECK(accessOf(store) == Access::Writable);
    store.statePerDevice = {hex("43 42 01 00")};
    CHECK(accessOf(store) == Access::ReadOnly);

    store = TestStore();
    store.settingsCloud = StateOff;
    CHECK(accessOf(store) == Access::ReadOnly);
    store.settingsCloud.clear();
    CHECK(accessOf(store) == Access::Writable);
}

void testApply()
{
    Change turnOn;
    turnOn.on = true;

    {
        TestStore store;
        CHECK(Control(store).apply(turnOn));
        const std::optional<Record> record = Record::parse(store.state);
        CHECK(record && record->stamp() == NowUnix && record->state()->on && record->state()->changedAt == NowFileTime);
        CHECK(store.settings == SettingsPlain && store.stateWrites == 1);
    }
    {
        // Nothing to do, nothing written
        TestStore store;
        store.state = StateOn;
        CHECK(Control(store).apply(turnOn) && Control(store).apply(Change()));
        CHECK(store.state == StateOn && store.stateWrites == 0 && store.settingsWritten.empty());
    }
    {
        TestStore store;
        store.build = 28000;
        CHECK(!Control(store).apply(turnOn));
        CHECK(store.stateWrites == 0);
    }
    {
        // Windows puts its own value back
        TestStore store;
        store.windows = [&store](Key) {
            store.state = StateOff;
        };
        CHECK(!Control(store).apply(turnOn));
        CHECK(store.state == StateOff && store.stateWrites == 1);
    }
    {
        // The value is damaged after the write: the old content comes back with a newer time
        TestStore store;
        store.windows = [&store](Key) {
            if (store.stateWrites == 1) {
                store.state = {1, 2, 3};
            }
        };
        CHECK(!Control(store).apply(turnOn));
        const std::optional<Record> record = Record::parse(store.state);
        CHECK(record && record->sameContent(*Record::parse(StateOff)) && record->stamp() == NowUnix + 2);
    }
    {
        // Windows writes the wanted state again itself
        TestStore store;
        store.windows = [&store](Key) {
            store.state = StateOn;
        };
        CHECK(Control(store).apply(turnOn));
    }
    {
        // Several changes at once keep the fields nobody knows, and the time is always newer
        TestStore store;
        store.settings = SettingsRich;
        store.state = StateOn;
        Change change;
        change.scheduled = false;
        change.kelvin = 3000;
        change.on = false;
        CHECK(Control(store).apply(change));
        const std::optional<Record> record = Record::parse(store.settings);
        CHECK(record && !record->settings()->scheduled && *record->settings()->kelvin == 3000);
        CHECK(!Record::parse(store.state)->state()->on);
        const Bytes unknown = hex("C2 50 01 E9 2C 01 03 61 62 63 00 00 00 00");
        CHECK(Bytes(store.settings.end() - static_cast<std::ptrdiff_t>(unknown.size()), store.settings.end()) == unknown);
        CHECK(store.settingsWritten.size() == 1);
    }
    {
        // A new color while the light is on: written, then the preview goes on and off
        TestStore store;
        store.state = StateOn;
        Change change;
        change.kelvin = 2700;
        CHECK(Control(store).apply(change));
        CHECK(store.settingsWritten.size() == 3);
        if (store.settingsWritten.size() == 3) {
            std::uint64_t last = 0;
            const bool preview[] = {false, true, false};
            for (std::size_t i = 0; i < 3; ++i) {
                const std::optional<Record> record = Record::parse(store.settingsWritten[i]);
                CHECK(record && record->stamp() > last && record->settings()->previewing == preview[i] && *record->settings()->kelvin == 2700);
                last = record ? record->stamp() : last;
            }
        }
    }
}

} // namespace

int main()
{
    testParser();
    testWriter();
    testAccess();
    testApply();
    return kfResult();
}

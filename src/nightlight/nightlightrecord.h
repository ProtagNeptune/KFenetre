/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

/*
 * The two values in which Windows keeps Night light. No Qt and no Windows headers here, so that it can be tested alone.
 *
 * A value is a Bond "Compact Binary" version 1 document, "CB" 01 00, then:
 *   field 0: struct { 0: bool = true }
 *   field 1: struct { 0: uint64 time of the last write (Unix seconds)
 *                     1: struct { 1: list<int8> = the record, a second document of the same kind } }
 *
 * Record "state":     0: int32 (0 = on, absent or 1 = off), 10: int32 (1 = changed by the user, 0 = by the schedule),
 *                     20: uint64 (FILETIME of the last change), 30: bool (false = not available with this hardware)
 * Record "settings":  0: bool schedule on, 10: bool (true or absent = sunset to sunrise, false = the hours below),
 *                     20 and 30: hours to switch on and off, 40: int16 color temperature in kelvin,
 *                     50 and 60: sunset and sunrise that Windows found, 70: bool preview while the slider moves
 *
 * The parser reads every field, also those it does not know, and keeps their bytes as they are.
 */
namespace kfenetre::nightlight
{

using Bytes = std::vector<std::uint8_t>;

struct Time {
    int hour = 0;
    int minute = 0;

    bool operator==(const Time &other) const
    {
        return hour == other.hour && minute == other.minute;
    }
    bool operator!=(const Time &other) const
    {
        return !(*this == other);
    }
};

struct State {
    bool on = false;
    bool changedByUser = false;
    std::uint64_t changedAt = 0; ///< FILETIME, 0 when Night light was never used
    bool available = true;
};

struct Settings {
    bool scheduled = false;
    bool sunsetToSunrise = true;
    Time switchOn;
    Time switchOff;
    std::optional<int> kelvin; ///< absent: the default of Windows
    Time sunset;
    Time sunrise;
    bool previewing = false;
};

constexpr int MinimumKelvin = 1200;
constexpr int MaximumKelvin = 6500;

/// A field with its bytes: the header (type and number) and the value.
struct Field {
    std::uint16_t id = 0;
    std::uint8_t type = 0;
    Bytes header;
    Bytes value;
};

struct Struct {
    std::vector<Field> fields; ///< in ascending order
    std::optional<Bytes> derived; ///< what follows the fields of a base struct, up to the end
};

enum class Edit {
    Unchanged, ///< already as wanted
    Changed,
    Refused, ///< this record cannot be changed safely
};

class Record
{
public:
    /// Nothing when a single byte is not understood.
    static std::optional<Record> parse(const Bytes &data);
    Bytes encode() const;

    /// Unix seconds, 0 when absent.
    std::uint64_t stamp() const;
    void setStamp(std::uint64_t seconds);

    /// False for the short value that Windows writes before Night light was ever used.
    bool hasContent() const;
    /// True for the "per device" records, which have an end mark of a base struct.
    bool isDerived() const;
    bool sameContent(const Record &other) const;

    /// Nothing when a known field has another type or an impossible value.
    std::optional<State> state() const;
    std::optional<Settings> settings() const;

    /// Switch as the button of Windows does. @p fileTime is the current time.
    Edit setOn(bool on, std::uint64_t fileTime);
    /// Write only the fields that are different. The times of the sun are never written.
    Edit setSettings(const Settings &wanted);

private:
    Struct m_outer;
    Struct m_container;
    Struct m_wrapper;
    std::optional<Struct> m_content;
    std::uint64_t m_stamp = 0;
};

/// The value of the same name under "Cloud": only the time of the last write that Windows itself made.
std::optional<std::uint64_t> parseCloudStamp(const Bytes &data);

/// Windows ignores or takes back a write that is not newer than the last one, and itself goes on by two seconds.
std::uint64_t nextStamp(std::uint64_t now, std::uint64_t previous, std::uint64_t cloud, std::uint64_t ownHighest);

} // namespace kfenetre::nightlight

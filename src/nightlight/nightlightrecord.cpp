/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "nightlightrecord.h"

#include <algorithm>

namespace kfenetre::nightlight
{

namespace
{

// Types of Bond
enum Type : std::uint8_t {
    TypeStop = 0,
    TypeStopBase = 1,
    TypeBool = 2,
    TypeUInt8 = 3,
    TypeUInt16 = 4,
    TypeUInt32 = 5,
    TypeUInt64 = 6,
    TypeFloat = 7,
    TypeDouble = 8,
    TypeString = 9,
    TypeStruct = 10,
    TypeList = 11,
    TypeSet = 12,
    TypeMap = 13,
    TypeInt8 = 14,
    TypeInt16 = 15,
    TypeInt32 = 16,
    TypeInt64 = 17,
    TypeWString = 18,
};

// Fields of the envelope
constexpr std::uint16_t OuterMetadata = 0;
constexpr std::uint16_t OuterContainer = 1;
constexpr std::uint16_t ContainerStamp = 0;
constexpr std::uint16_t ContainerWrapper = 1;
constexpr std::uint16_t WrapperContent = 1;

// Fields of the state
constexpr std::uint16_t StateActive = 0;
constexpr std::uint16_t StateSource = 10;
constexpr std::uint16_t StateChangedAt = 20;
constexpr std::uint16_t StateAvailable = 30;

// Fields of the settings
constexpr std::uint16_t SettingsScheduled = 0;
constexpr std::uint16_t SettingsSunsetToSunrise = 10;
constexpr std::uint16_t SettingsSwitchOn = 20;
constexpr std::uint16_t SettingsSwitchOff = 30;
constexpr std::uint16_t SettingsKelvin = 40;
constexpr std::uint16_t SettingsSunset = 50;
constexpr std::uint16_t SettingsSunrise = 60;
constexpr std::uint16_t SettingsPreviewing = 70;

// Fields of a time
constexpr std::uint16_t TimeHour = 0;
constexpr std::uint16_t TimeMinute = 1;

const Bytes Magic = {0x43, 0x42, 0x01, 0x00};
constexpr std::size_t MaximumSize = 4096;
constexpr int MaximumDepth = 8;
// Far beyond any real clock, and far from an overflow when seconds are added
constexpr std::uint64_t MaximumStamp = std::uint64_t(1) << 40;

class Reader
{
public:
    explicit Reader(const Bytes &data, std::size_t position = 0)
        : m_data(data)
        , m_position(position)
    {
    }

    bool atEnd() const
    {
        return m_position == m_data.size();
    }

    std::size_t position() const
    {
        return m_position;
    }

    Bytes since(std::size_t start) const
    {
        return Bytes(m_data.begin() + static_cast<std::ptrdiff_t>(start), m_data.begin() + static_cast<std::ptrdiff_t>(m_position));
    }

    bool byte(std::uint8_t &out)
    {
        if (atEnd()) {
            return false;
        }
        out = m_data[m_position++];
        return true;
    }

    bool skip(std::uint64_t count)
    {
        if (count > m_data.size() - m_position) {
            return false;
        }
        m_position += static_cast<std::size_t>(count);
        return true;
    }

    /// Seven bits per byte, the lowest first
    bool number(std::uint64_t &out, std::uint64_t maximum)
    {
        out = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            std::uint8_t part = 0;
            if (!byte(part)) {
                return false;
            }
            const std::uint64_t bits = part & 0x7F;
            if (shift == 63 && bits > 1) {
                return false;
            }
            out |= bits << shift;
            if ((part & 0x80) == 0) {
                return out <= maximum;
            }
        }
        return false;
    }

    bool structure(Struct &out, int depth)
    {
        if (depth > MaximumDepth) {
            return false;
        }
        int last = -1;
        while (true) {
            const std::size_t start = m_position;
            std::uint8_t head = 0;
            if (!byte(head)) {
                return false;
            }
            const std::uint8_t type = static_cast<std::uint8_t>(head & 0x1F);
            const std::uint8_t shortId = static_cast<std::uint8_t>(head >> 5);

            if (type == TypeStop) {
                return shortId == 0;
            }
            if (type == TypeStopBase) {
                if (shortId != 0) {
                    return false;
                }
                const std::size_t derivedStart = m_position;
                Struct derived;
                if (!structure(derived, depth + 1)) {
                    return false;
                }
                out.derived = since(derivedStart);
                return true;
            }

            Field field;
            field.type = type;
            field.id = shortId;
            if (shortId >= 6) {
                std::uint8_t low = 0;
                std::uint8_t high = 0;
                if (!byte(low) || (shortId == 7 && !byte(high))) {
                    return false;
                }
                field.id = static_cast<std::uint16_t>(low | (high << 8));
                // Windows always takes the shortest form
                if (field.id <= 5 || (shortId == 7 && field.id <= 0xFF)) {
                    return false;
                }
            }
            if (int(field.id) <= last) {
                return false;
            }
            last = field.id;
            field.header = since(start);

            const std::size_t valueStart = m_position;
            if (!value(type, depth)) {
                return false;
            }
            field.value = since(valueStart);
            out.fields.push_back(field);
        }
    }

    bool value(std::uint8_t type, int depth)
    {
        std::uint64_t number64 = 0;
        switch (type) {
        case TypeBool:
        case TypeUInt8:
        case TypeInt8:
            return skip(1);
        case TypeUInt16:
        case TypeInt16:
            return number(number64, 0xFFFF);
        case TypeUInt32:
        case TypeInt32:
            return number(number64, 0xFFFFFFFF);
        case TypeUInt64:
        case TypeInt64:
            return number(number64, UINT64_MAX);
        case TypeFloat:
            return skip(4);
        case TypeDouble:
            return skip(8);
        case TypeString:
            return number(number64, 0xFFFFFFFF) && skip(number64);
        case TypeWString:
            return number(number64, 0xFFFFFFFF) && skip(number64 * 2);
        case TypeStruct: {
            Struct nested;
            return structure(nested, depth + 1);
        }
        case TypeList:
        case TypeSet:
            return items(1, depth);
        case TypeMap:
            return items(2, depth);
        default:
            return false;
        }
    }

private:
    bool items(int typesPerItem, int depth)
    {
        if (depth > MaximumDepth) {
            return false;
        }
        std::uint8_t types[2] = {0, 0};
        for (int i = 0; i < typesPerItem; ++i) {
            if (!byte(types[i]) || types[i] < TypeBool || types[i] > TypeWString) {
                return false;
            }
        }
        std::uint64_t count = 0;
        if (!number(count, 0xFFFFFFFF)) {
            return false;
        }
        // Every value has at least one byte, so this ends with the data
        for (std::uint64_t i = 0; i < count; ++i) {
            for (int j = 0; j < typesPerItem; ++j) {
                if (!value(types[j], depth + 1)) {
                    return false;
                }
            }
        }
        return true;
    }

    const Bytes &m_data;
    std::size_t m_position;
};

void append(Bytes &to, const Bytes &data)
{
    to.insert(to.end(), data.begin(), data.end());
}

Bytes encodeNumber(std::uint64_t number)
{
    Bytes out;
    do {
        const std::uint8_t part = static_cast<std::uint8_t>(number & 0x7F);
        number >>= 7;
        out.push_back(static_cast<std::uint8_t>(part | (number != 0 ? 0x80 : 0)));
    } while (number != 0);
    return out;
}

Bytes encodeStruct(const Struct &data)
{
    Bytes out;
    for (const Field &field : data.fields) {
        append(out, field.header);
        append(out, field.value);
    }
    if (data.derived) {
        out.push_back(TypeStopBase);
        append(out, *data.derived);
    } else {
        out.push_back(TypeStop);
    }
    return out;
}

/// A struct that fills @p data to the end
std::optional<Struct> decodeStruct(const Bytes &data, std::size_t start = 0)
{
    Struct out;
    Reader reader(data, start);
    if (!reader.structure(out, 0) || !reader.atEnd()) {
        return std::nullopt;
    }
    return out;
}

std::optional<Struct> decodeDocument(const Bytes &data)
{
    if (data.size() > MaximumSize || data.size() < Magic.size() || !std::equal(Magic.begin(), Magic.end(), data.begin())) {
        return std::nullopt;
    }
    return decodeStruct(data, Magic.size());
}

const Field *find(const Struct &data, std::uint16_t id)
{
    for (const Field &field : data.fields) {
        if (field.id == id) {
            return &field;
        }
    }
    return nullptr;
}

void set(Struct &data, std::uint16_t id, std::uint8_t type, const Bytes &value)
{
    Field field;
    field.id = id;
    field.type = type;
    field.value = value;
    if (id <= 5) {
        field.header = {static_cast<std::uint8_t>((id << 5) | type)};
    } else if (id <= 0xFF) {
        field.header = {static_cast<std::uint8_t>(0xC0 | type), static_cast<std::uint8_t>(id)};
    } else {
        field.header = {static_cast<std::uint8_t>(0xE0 | type), static_cast<std::uint8_t>(id & 0xFF), static_cast<std::uint8_t>(id >> 8)};
    }

    auto place = data.fields.begin();
    while (place != data.fields.end() && place->id < id) {
        ++place;
    }
    if (place != data.fields.end() && place->id == id) {
        *place = field;
    } else {
        data.fields.insert(place, field);
    }
}

void remove(Struct &data, std::uint16_t id)
{
    data.fields.erase(std::remove_if(data.fields.begin(),
                                     data.fields.end(),
                                     [id](const Field &field) {
                                         return field.id == id;
                                     }),
                      data.fields.end());
}

std::optional<std::uint64_t> toUnsigned(const Field &field)
{
    std::uint64_t number = 0;
    Reader reader(field.value);
    if (field.type != TypeUInt64 || !reader.number(number, UINT64_MAX)) {
        return std::nullopt;
    }
    return number;
}

/// int16 and int32: 0, -1, 1, -2, 2 ... are written as 0, 1, 2, 3, 4 ...
std::optional<int> toSigned(const Field &field, std::uint8_t type)
{
    std::uint64_t number = 0;
    Reader reader(field.value);
    if (field.type != type || !reader.number(number, 0xFFFFFFFF)) {
        return std::nullopt;
    }
    const std::int64_t half = static_cast<std::int64_t>(number >> 1);
    return static_cast<int>((number & 1) != 0 ? -half - 1 : half);
}

Bytes encodeSigned(int number)
{
    const std::int64_t wide = number;
    return encodeNumber(static_cast<std::uint64_t>(wide < 0 ? -2 * wide - 1 : 2 * wide));
}

std::optional<bool> toBool(const Field &field)
{
    if (field.type != TypeBool || field.value.size() != 1 || field.value[0] > 1) {
        return std::nullopt;
    }
    return field.value[0] == 1;
}

/// Reads a number of a time. Leaves @p out alone when the field is absent.
bool readTimePart(const Struct &data, std::uint16_t id, int maximum, int &out)
{
    const Field *field = find(data, id);
    if (!field) {
        return true;
    }
    if (field->type != TypeInt8 || field->value.size() != 1 || field->value[0] > maximum) {
        return false;
    }
    out = field->value[0];
    return true;
}

std::optional<Time> toTime(const Field &field)
{
    if (field.type != TypeStruct) {
        return std::nullopt;
    }
    const std::optional<Struct> data = decodeStruct(field.value);
    Time time;
    if (!data || data->derived || !readTimePart(*data, TimeHour, 23, time.hour) || !readTimePart(*data, TimeMinute, 59, time.minute)) {
        return std::nullopt;
    }
    return time;
}

bool isValid(const Time &time)
{
    return time.hour >= 0 && time.hour <= 23 && time.minute >= 0 && time.minute <= 59;
}

/// Values that are the default (0) are left out, as Windows does.
void setTime(Struct &data, std::uint16_t id, const Time &time)
{
    Struct value;
    if (const Field *field = find(data, id)) {
        if (const std::optional<Struct> old = decodeStruct(field->value)) {
            value = *old;
        }
    }
    const auto setPart = [&value](std::uint16_t part, int number) {
        if (number == 0) {
            remove(value, part);
        } else {
            set(value, part, TypeInt8, {static_cast<std::uint8_t>(number)});
        }
    };
    setPart(TimeHour, time.hour);
    setPart(TimeMinute, time.minute);
    set(data, id, TypeStruct, encodeStruct(value));
}

} // namespace

std::optional<Record> Record::parse(const Bytes &data)
{
    const std::optional<Struct> outer = decodeDocument(data);
    if (!outer || outer->derived) {
        return std::nullopt;
    }
    Record record;
    record.m_outer = *outer;

    const Field *metadata = find(record.m_outer, OuterMetadata);
    if (!metadata || metadata->type != TypeStruct || metadata->value != Bytes{0x02, 0x01, 0x00}) {
        return std::nullopt;
    }

    const Field *containerField = find(record.m_outer, OuterContainer);
    if (!containerField || containerField->type != TypeStruct) {
        return std::nullopt;
    }
    const std::optional<Struct> container = decodeStruct(containerField->value);
    if (!container || container->derived) {
        return std::nullopt;
    }
    record.m_container = *container;

    if (const Field *stampField = find(record.m_container, ContainerStamp)) {
        const std::optional<std::uint64_t> stamp = toUnsigned(*stampField);
        if (!stamp || *stamp > MaximumStamp) {
            return std::nullopt;
        }
        record.m_stamp = *stamp;
    }

    const Field *wrapperField = find(record.m_container, ContainerWrapper);
    if (!wrapperField || wrapperField->type != TypeStruct) {
        return std::nullopt;
    }
    const std::optional<Struct> wrapper = decodeStruct(wrapperField->value);
    if (!wrapper || wrapper->derived) {
        return std::nullopt;
    }
    record.m_wrapper = *wrapper;

    if (const Field *contentField = find(record.m_wrapper, WrapperContent)) {
        if (contentField->type != TypeList) {
            return std::nullopt;
        }
        std::uint8_t itemType = 0;
        std::uint64_t count = 0;
        Reader reader(contentField->value);
        if (!reader.byte(itemType) || itemType != TypeInt8 || !reader.number(count, MaximumSize)
            || count != contentField->value.size() - reader.position()) {
            return std::nullopt;
        }
        const Bytes content(contentField->value.begin() + static_cast<std::ptrdiff_t>(reader.position()), contentField->value.end());
        record.m_content = decodeDocument(content);
        if (!record.m_content) {
            return std::nullopt;
        }
    }
    return record;
}

Bytes Record::encode() const
{
    Struct wrapper = m_wrapper;
    if (m_content) {
        Bytes content = Magic;
        append(content, encodeStruct(*m_content));
        Bytes list = {TypeInt8};
        append(list, encodeNumber(content.size()));
        append(list, content);
        set(wrapper, WrapperContent, TypeList, list);
    }

    Struct container = m_container;
    if (m_stamp != 0) {
        set(container, ContainerStamp, TypeUInt64, encodeNumber(m_stamp));
    }
    set(container, ContainerWrapper, TypeStruct, encodeStruct(wrapper));

    Struct outer = m_outer;
    set(outer, OuterContainer, TypeStruct, encodeStruct(container));

    Bytes out = Magic;
    append(out, encodeStruct(outer));
    return out;
}

std::uint64_t Record::stamp() const
{
    return m_stamp;
}

void Record::setStamp(std::uint64_t seconds)
{
    m_stamp = seconds;
}

bool Record::hasContent() const
{
    return m_content.has_value();
}

bool Record::isDerived() const
{
    return m_content && m_content->derived;
}

bool Record::sameContent(const Record &other) const
{
    if (!m_content || !other.m_content) {
        return m_content.has_value() == other.m_content.has_value();
    }
    // An empty derived struct adds nothing
    const Bytes nothing = {TypeStop};
    if (m_content->derived.value_or(nothing) != other.m_content->derived.value_or(nothing)) {
        return false;
    }
    return std::equal(m_content->fields.begin(),
                      m_content->fields.end(),
                      other.m_content->fields.begin(),
                      other.m_content->fields.end(),
                      [](const Field &a, const Field &b) {
                          return a.header == b.header && a.value == b.value;
                      });
}

std::optional<State> Record::state() const
{
    State state;
    if (!m_content) {
        return state;
    }
    if (const Field *field = find(*m_content, StateActive)) {
        const std::optional<int> value = toSigned(*field, TypeInt32);
        if (!value || *value < 0 || *value > 1) {
            return std::nullopt;
        }
        state.on = *value == 0;
    }
    if (const Field *field = find(*m_content, StateSource)) {
        const std::optional<int> value = toSigned(*field, TypeInt32);
        if (!value || *value < 0 || *value > 1) {
            return std::nullopt;
        }
        state.changedByUser = *value == 1;
    }
    if (const Field *field = find(*m_content, StateChangedAt)) {
        const std::optional<std::uint64_t> value = toUnsigned(*field);
        if (!value) {
            return std::nullopt;
        }
        state.changedAt = *value;
    }
    if (const Field *field = find(*m_content, StateAvailable)) {
        const std::optional<bool> value = toBool(*field);
        if (!value) {
            return std::nullopt;
        }
        state.available = *value;
    }
    return state;
}

std::optional<Settings> Record::settings() const
{
    Settings settings;
    if (!m_content) {
        return settings;
    }

    const auto readBool = [this](std::uint16_t id, bool &out) {
        const Field *field = find(*m_content, id);
        if (!field) {
            return true;
        }
        const std::optional<bool> value = toBool(*field);
        if (value) {
            out = *value;
        }
        return value.has_value();
    };
    const auto readTime = [this](std::uint16_t id, Time &out) {
        const Field *field = find(*m_content, id);
        if (!field) {
            return true;
        }
        const std::optional<Time> value = toTime(*field);
        if (value) {
            out = *value;
        }
        return value.has_value();
    };

    if (!readBool(SettingsScheduled, settings.scheduled) || !readBool(SettingsSunsetToSunrise, settings.sunsetToSunrise)
        || !readBool(SettingsPreviewing, settings.previewing) || !readTime(SettingsSwitchOn, settings.switchOn)
        || !readTime(SettingsSwitchOff, settings.switchOff) || !readTime(SettingsSunset, settings.sunset) || !readTime(SettingsSunrise, settings.sunrise)) {
        return std::nullopt;
    }

    if (const Field *field = find(*m_content, SettingsKelvin)) {
        const std::optional<int> value = toSigned(*field, TypeInt16);
        if (!value || *value < MinimumKelvin || *value > MaximumKelvin) {
            return std::nullopt;
        }
        settings.kelvin = *value;
    }
    return settings;
}

Edit Record::setOn(bool on, std::uint64_t fileTime)
{
    const std::optional<State> current = state();
    if (!current || !hasContent() || isDerived() || !current->available) {
        return Edit::Refused;
    }
    if (current->on == on) {
        return Edit::Unchanged;
    }
    if (on) {
        set(*m_content, StateActive, TypeInt32, encodeSigned(0));
    } else {
        remove(*m_content, StateActive);
    }
    set(*m_content, StateSource, TypeInt32, encodeSigned(1));
    set(*m_content, StateChangedAt, TypeUInt64, encodeNumber(fileTime));
    return Edit::Changed;
}

Edit Record::setSettings(const Settings &wanted)
{
    const std::optional<Settings> current = settings();
    if (!current || !hasContent() || isDerived() || !isValid(wanted.switchOn) || !isValid(wanted.switchOff)
        || (wanted.kelvin && (*wanted.kelvin < MinimumKelvin || *wanted.kelvin > MaximumKelvin))) {
        return Edit::Refused;
    }

    Edit result = Edit::Unchanged;
    // Windows leaves out what is the default
    const auto changeBool = [this, &result](std::uint16_t id, bool from, bool to, bool defaultValue) {
        if (from == to) {
            return;
        }
        if (to == defaultValue) {
            remove(*m_content, id);
        } else {
            set(*m_content, id, TypeBool, {static_cast<std::uint8_t>(to ? 1 : 0)});
        }
        result = Edit::Changed;
    };
    changeBool(SettingsScheduled, current->scheduled, wanted.scheduled, false);
    changeBool(SettingsSunsetToSunrise, current->sunsetToSunrise, wanted.sunsetToSunrise, true);
    changeBool(SettingsPreviewing, current->previewing, wanted.previewing, false);
    if (current->switchOn != wanted.switchOn) {
        setTime(*m_content, SettingsSwitchOn, wanted.switchOn);
        result = Edit::Changed;
    }
    if (current->switchOff != wanted.switchOff) {
        setTime(*m_content, SettingsSwitchOff, wanted.switchOff);
        result = Edit::Changed;
    }
    if (wanted.kelvin && wanted.kelvin != current->kelvin) {
        set(*m_content, SettingsKelvin, TypeInt16, encodeSigned(*wanted.kelvin));
        result = Edit::Changed;
    }
    return result;
}

std::optional<std::uint64_t> parseCloudStamp(const Bytes &data)
{
    const std::optional<Struct> outer = decodeDocument(data);
    if (!outer || outer->derived) {
        return std::nullopt;
    }
    const Field *metadata = find(*outer, 0);
    const Field *stampField = find(*outer, 1);
    if (!metadata || metadata->type != TypeStruct || !stampField) {
        return std::nullopt;
    }
    const std::optional<std::uint64_t> stamp = toUnsigned(*stampField);
    if (!stamp || *stamp > MaximumStamp) {
        return std::nullopt;
    }
    return stamp;
}

std::uint64_t nextStamp(std::uint64_t now, std::uint64_t previous, std::uint64_t cloud, std::uint64_t ownHighest)
{
    return std::max(now, std::max(previous, std::max(cloud, ownHighest)) + 2);
}

} // namespace kfenetre::nightlight

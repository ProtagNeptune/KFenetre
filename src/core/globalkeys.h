// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "metakey.h"
#include "shortcutpolicy.h"

#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace kfenetre
{

/// What a physical key is called in the current keyboard layout. Values are Qt key codes, 0 = none.
struct KeyNames {
    int base = 0; ///< Without Shift: '&' for the first key of the digit row on a French keyboard, '1' on an American one
    int shifted = 0; ///< With Shift, if it is a different character and not just the capital letter: '1' or '!'
    int fallback = 0; ///< Letter or digit of the virtual key code, whatever the layout prints: '1' on both
};

/// The names under which a key press can be registered as a shortcut, best one first. Unused places are 0.
/// Win + the '1' key has to find "Meta+1" on every layout, but System Settings on a French keyboard may also have
/// recorded it as "Meta+&", and Win+Shift with it as "Meta+1".
inline std::array<int, 4> chordCandidates(const KeyNames &names, int modifiers)
{
    std::array<int, 4> result{};
    std::size_t count = 0;
    const auto add = [&result, &count](int chord) {
        for (std::size_t i = 0; i < count; ++i) {
            if (result[i] == chord) {
                return;
            }
        }
        result[count++] = chord;
    };
    if (names.base) {
        add(names.base | modifiers);
    }
    if (names.fallback) {
        add(names.fallback | modifiers);
    }
    if (names.shifted && (modifiers & keys::Shift)) {
        add(names.shifted | (modifiers & ~keys::Shift));
        add(names.shifted | modifiers);
    }
    return result;
}

/// One event from the keyboard hook. The modifier fields are the state of the keyboard before the event.
struct KeyPress {
    unsigned vk = 0; ///< Windows virtual key code
    bool down = false;
    bool injected = false; ///< made by a program, not by a keyboard
    unsigned timeMs = 0; ///< may wrap around
    bool leftMeta = false;
    bool rightMeta = false;
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool altGr = false; ///< the right Alt key is down and the layout uses it as AltGr
    KeyNames names;
};

struct KeyDecision {
    enum class Event {
        None,
        MetaTap, ///< Win tapped alone
        Pressed, ///< chords = the whole sequence of the shortcut
        Repeated, ///< chords = its last chord
        Released, ///< chords = its last chord
    };
    bool swallow = false; ///< hide the event from Windows and the other programs
    bool mask = false; ///< send a dummy key, so that releasing Win or Alt does not open the Start menu or a menu bar
    Event event = Event::None;
    std::vector<int> chords;
};

/// Decides what to do with every key, for the thread of the keyboard hook. It only knows the active shortcuts and never
/// waits for anything. Keys that are not part of a shortcut are neither kept nor reported.
class GlobalKeyEngine
{
public:
    using Sequence = std::vector<int>;

    /// The sequences that trigger a shortcut right now.
    void setSequences(std::set<Sequence> sequences)
    {
        sequences_ = std::move(sequences);
        pending_.clear();
    }

    KeyDecision onKey(const KeyPress &k)
    {
        KeyDecision d;
        // Events are missed while an administrator's window, the lock screen or a UAC prompt has the focus.
        meta_.sync(k.leftMeta, k.rightMeta);
        if (k.injected) {
            if (k.down) {
                meta_.spoil(); // another program made a combination out of Win, or wants no Start menu
            }
            return d;
        }

        const bool isMeta = k.vk == kLeftWin || k.vk == kRightWin;
        const MetaKeyTracker::Key metaKey = k.vk == kLeftWin ? MetaKeyTracker::Key::LeftMeta
            : k.vk == kRightWin                              ? MetaKeyTracker::Key::RightMeta
                                                             : MetaKeyTracker::Key::Other;
        const bool tap = meta_.onKey(metaKey, k.down) == MetaKeyTracker::Action::Tap;
        if (isMeta) {
            // The Win key itself always reaches Windows, so it cannot get stuck there.
            if (tap && !k.shift && !k.control && !k.alt && sequences_.count(Sequence{keys::MetaKey}) != 0) {
                d.event = KeyDecision::Event::MetaTap;
                d.mask = true;
                d.chords = {keys::MetaKey};
            }
            return d;
        }
        if (isModifier(k.vk)) {
            return d;
        }

        auto held = swallowed_.find(k.vk);
        if (!k.down) {
            if (held != swallowed_.end()) { // Windows never saw the press
                d.swallow = true;
                d.event = KeyDecision::Event::Released;
                d.chords = {held->second.chord};
                swallowed_.erase(held);
            }
            return d;
        }

        const int modifiers = (k.shift ? keys::Shift : 0) | (k.control ? keys::Control : 0) | (k.alt ? keys::Alt : 0)
            | (k.leftMeta || k.rightMeta ? keys::Meta : 0);
        if (isReserved(k.vk, modifiers)) {
            pending_.clear();
            if (held != swallowed_.end()) {
                swallowed_.erase(held);
            }
            return d;
        }
        if (held != swallowed_.end()) {
            if (k.timeMs - held->second.lastMs <= kRepeatGapMs) {
                // Auto-repeat. Never let it through, not even after Win was released first: it would type characters.
                held->second.lastMs = k.timeMs;
                d.swallow = true;
                if (held->second.modifiers == modifiers) {
                    d.event = KeyDecision::Event::Repeated;
                    d.chords = {held->second.chord};
                }
                return d;
            }
            swallowed_.erase(held); // its release went to another desktop; this is a new press
        }

        if (k.altGr) {
            pending_.clear();
            return d; // typing a character such as @, which Windows reports as Ctrl+Alt
        }
        if (!(modifiers & ~keys::Shift) && k.names.base < keys::FirstSpecial) {
            pending_.clear();
            return d; // ordinary typing
        }

        const std::array<int, 4> candidates = chordCandidates(k.names, modifiers);
        for (;;) {
            for (const int chord : candidates) {
                const Sequence sequence = extended(chord);
                if (chord && sequences_.count(sequence) != 0) {
                    pending_.clear();
                    swallowed_[k.vk] = {chord, modifiers, k.timeMs};
                    d.swallow = true;
                    d.mask = (modifiers & (keys::Meta | keys::Alt)) != 0;
                    d.event = KeyDecision::Event::Pressed;
                    d.chords = sequence;
                    return d;
                }
            }
            for (const int chord : candidates) {
                Sequence sequence = extended(chord);
                if (chord && isPrefix(sequence)) {
                    pending_ = std::move(sequence); // first part of a longer shortcut: like KDE, let the program have it too
                    return d;
                }
            }
            if (pending_.empty()) {
                return d;
            }
            pending_.clear(); // not the continuation: maybe the start of another shortcut
        }
    }

private:
    static constexpr unsigned kDelete = 0x2E;
    static constexpr unsigned kLeftWin = 0x5B;
    static constexpr unsigned kRightWin = 0x5C;
    /// Windows' longest delay before the first repeat is one second.
    static constexpr unsigned kRepeatGapMs = 1200;

    struct Held {
        int chord = 0;
        int modifiers = 0;
        unsigned lastMs = 0;
    };

    static bool isModifier(unsigned vk)
    {
        return (vk >= 0x10 && vk <= 0x12) || (vk >= 0xA0 && vk <= 0xA5);
    }

    /// Never taken, whatever System Settings says. Virtual keys, because Windows compares these too.
    static bool isReserved(unsigned vk, int modifiers)
    {
        return (vk == 'E' && modifiers == (keys::Control | keys::Alt | keys::Shift)) // gets Explorer back (kfenetre-session)
            || (vk == 'L' && modifiers == keys::Meta) // locks even if a hook swallows it, so do not do two things
            || (vk == kDelete && (modifiers & (keys::Control | keys::Alt)) == (keys::Control | keys::Alt));
    }

    Sequence extended(int chord) const
    {
        Sequence s = pending_;
        s.push_back(chord);
        return s;
    }

    bool isPrefix(const Sequence &s) const
    {
        // Sequences that start with s come right after it.
        const auto it = sequences_.upper_bound(s);
        if (it == sequences_.end() || it->size() <= s.size()) {
            return false;
        }
        for (std::size_t i = 0; i < s.size(); ++i) {
            if ((*it)[i] != s[i]) {
                return false;
            }
        }
        return true;
    }

    std::set<Sequence> sequences_;
    MetaKeyTracker meta_;
    Sequence pending_; ///< Only ever the beginning of a registered shortcut
    std::map<unsigned, Held> swallowed_; ///< Keys that triggered a shortcut and are still down
};

} // namespace kfenetre

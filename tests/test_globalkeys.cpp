// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "globalkeys.h"

using namespace kfenetre;
using Event = KeyDecision::Event;

namespace
{
constexpr unsigned kLeftWin = 0x5B;
constexpr unsigned kF1 = 0x70;
constexpr int F1 = 0x01000030;
constexpr unsigned kDelete = 0x2E;

/// A keyboard: keeps the modifier state that Windows would report.
struct Keyboard {
    GlobalKeyEngine engine;
    KeyPress state;
    unsigned now = 1000;

    KeyDecision key(unsigned vk, bool down, KeyNames names = {})
    {
        now += 10;
        KeyPress k = state;
        k.vk = vk;
        k.down = down;
        k.names = names;
        k.timeMs = now;
        return engine.onKey(k);
    }
    KeyDecision win(bool down)
    {
        const KeyDecision d = key(kLeftWin, down);
        state.leftMeta = down;
        return d;
    }
};

// American and French (AZERTY) keyboards
const KeyNames usOne{'1', '!', '1'};
const KeyNames frOne{'&', '1', '1'};
const KeyNames letterE{'E', 0, 'E'};
const KeyNames letterL{'L', 0, 'L'};
const KeyNames frSemicolon{';', '.', 0};
const KeyNames cyrillicF{0x424, 0, 'A'};

bool has(const std::array<int, 4> &candidates, int chord)
{
    for (const int c : candidates) {
        if (c == chord) {
            return true;
        }
    }
    return false;
}
}

int main()
{
    {   // Win+1 on both layouts, however it was recorded
        CHECK(has(chordCandidates(usOne, keys::Meta), keys::Meta | '1'));
        CHECK(has(chordCandidates(frOne, keys::Meta), keys::Meta | '1'));
        CHECK(has(chordCandidates(frOne, keys::Meta), keys::Meta | '&'));
        CHECK(has(chordCandidates(frOne, keys::Meta | keys::Shift), keys::Meta | '1'));
        CHECK(!has(chordCandidates(usOne, keys::Meta | keys::Shift), keys::Meta | '1')); // that is Win+Shift+1
        CHECK(has(chordCandidates(usOne, keys::Meta | keys::Shift), keys::Meta | keys::Shift | '1'));
        CHECK(has(chordCandidates(usOne, keys::Meta | keys::Shift), keys::Meta | '!'));
        CHECK(has(chordCandidates(frSemicolon, keys::Meta), keys::Meta | ';'));
        CHECK(!has(chordCandidates(frSemicolon, keys::Meta), keys::Meta | '.'));
        CHECK(has(chordCandidates(frSemicolon, keys::Meta | keys::Shift), keys::Meta | '.'));
        CHECK(!has(chordCandidates(letterE, keys::Meta | keys::Shift), keys::Meta | 'E'));
        CHECK(has(chordCandidates(cyrillicF, keys::Meta), keys::Meta | 'A'));
        CHECK(chordCandidates(KeyNames{}, keys::Meta)[0] == 0);
    }
    {   // Win+1: swallowed with its release and repeats, and Start stays closed; the next Win tap still works
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | '1'}, {keys::MetaKey}});
        CHECK(!kb.win(true).swallow);
        KeyDecision d = kb.key('1', true, frOne);
        CHECK(d.swallow && d.mask && d.event == Event::Pressed);
        CHECK(d.chords == std::vector<int>{keys::Meta | '1'});
        d = kb.key('1', true, frOne);
        CHECK(d.swallow && !d.mask && d.event == Event::Repeated);
        d = kb.key('1', false);
        CHECK(d.swallow && d.event == Event::Released && d.chords == std::vector<int>{keys::Meta | '1'});
        d = kb.win(false);
        CHECK(!d.swallow && d.event == Event::None);
        kb.win(true);
        d = kb.win(false);
        CHECK(!d.swallow && d.mask && d.event == Event::MetaTap);
    }
    {   // Win released before the other key: the repeats must not type anything
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | 'E'}});
        kb.win(true);
        kb.key('E', true, letterE);
        kb.win(false);
        KeyDecision d = kb.key('E', true, letterE);
        CHECK(d.swallow && d.event == Event::None);
        CHECK(kb.key('E', false).swallow);
        CHECK(!kb.key('E', true, letterE).swallow);
        CHECK(!kb.key('E', false).swallow);
    }
    {   // a combination of Windows passes and does not open the launcher
        Keyboard kb;
        kb.engine.setSequences({{keys::MetaKey}});
        kb.win(true);
        CHECK(!kb.key('E', true, letterE).swallow);
        CHECK(!kb.key('E', false).swallow);
        CHECK(kb.win(false).event == Event::None);
    }
    {   // no owner for Win alone (plasmashell is gone): Windows opens Start
        Keyboard kb;
        kb.win(true);
        const KeyDecision d = kb.win(false);
        CHECK(!d.swallow && !d.mask && d.event == Event::None);
    }
    {   // Ctrl+Win is not Win alone
        Keyboard kb;
        kb.engine.setSequences({{keys::MetaKey}});
        kb.state.control = true;
        kb.win(true);
        CHECK(kb.win(false).event == Event::None);
    }
    {   // the release of Win was never seen (administrator's window, lock screen): the next tap still counts
        Keyboard kb;
        kb.engine.setSequences({{keys::MetaKey}});
        kb.win(true);
        kb.key('L', true, letterL);
        kb.state.leftMeta = false; // released on the lock screen
        kb.win(true);
        CHECK(kb.win(false).event == Event::MetaTap);
    }
    {   // the release of a swallowed key was never seen: its next press and release both reach the program
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | 'E'}});
        kb.win(true);
        CHECK(kb.key('E', true, letterE).swallow);
        kb.state.leftMeta = false;
        kb.now += 5000;
        CHECK(!kb.key('E', true, letterE).swallow);
        CHECK(!kb.key('E', false).swallow);
    }
    {   // typing is never matched; special keys can be shortcuts without a modifier
        Keyboard kb;
        kb.engine.setSequences({{'E'}, {keys::Shift | 'E'}, {F1}});
        CHECK(!kb.key('E', true, letterE).swallow);
        kb.state.shift = true;
        CHECK(!kb.key('E', true, letterE).swallow);
        kb.state.shift = false;
        const KeyDecision d = kb.key(kF1, true, KeyNames{F1, 0, 0});
        CHECK(d.swallow && !d.mask && d.event == Event::Pressed);
    }
    {   // AltGr looks like Ctrl+Alt but types a character
        Keyboard kb;
        kb.engine.setSequences({{keys::Control | keys::Alt | 'E'}});
        kb.state.control = kb.state.alt = kb.state.altGr = true;
        CHECK(!kb.key('E', true, letterE).swallow);
        kb.state.altGr = false; // the left keys
        CHECK(kb.key('E', true, letterE).swallow);
    }
    {   // reserved, whatever is registered
        Keyboard kb;
        kb.engine.setSequences({{keys::Control | keys::Alt | keys::Shift | 'E'}, {keys::Meta | 'L'}, {keys::Control | keys::Alt | keys::Delete}});
        kb.state.control = kb.state.alt = kb.state.shift = true;
        KeyDecision d = kb.key('E', true, letterE);
        CHECK(!d.swallow && d.event == Event::None);
        CHECK(!kb.key('E', false).swallow);
        kb.state.shift = false;
        CHECK(!kb.key(kDelete, true, KeyNames{keys::Delete, 0, 0}).swallow);
        kb.state.control = kb.state.alt = false;
        kb.win(true);
        CHECK(!kb.key('L', true, letterL).swallow);
    }
    {   // the recovery keys also work right after a shortcut on E whose release got lost
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | 'E'}});
        kb.win(true);
        kb.key('E', true, letterE);
        kb.win(false);
        kb.state.control = kb.state.alt = kb.state.shift = true;
        CHECK(!kb.key('E', true, letterE).swallow);
        CHECK(!kb.key('E', false).swallow);
    }
    {   // keys from programs trigger nothing, but make a combination out of Win
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | 'E'}, {keys::MetaKey}});
        kb.win(true);
        kb.state.injected = true;
        CHECK(!kb.key('E', true, letterE).swallow);
        CHECK(!kb.key('E', false).swallow);
        kb.state.injected = false;
        CHECK(kb.win(false).event == Event::None);
    }
    {   // a shortcut of two parts
        Keyboard kb;
        const int first = keys::Meta | 'E';
        const int second = keys::Control | 'L';
        kb.engine.setSequences({{first, second}, {keys::Control | '1'}});
        kb.state.leftMeta = true;
        CHECK(!kb.key('E', true, letterE).swallow);
        kb.state.leftMeta = false;
        kb.state.control = true;
        KeyDecision d = kb.key('L', true, letterL);
        CHECK(d.swallow && d.chords == (std::vector<int>{first, second}));
        kb.key('L', false);
        CHECK(!kb.key('L', true, letterL).swallow); // the second part alone is nothing
        kb.state.control = false;
        kb.state.leftMeta = true;
        kb.key('E', true, letterE);
        kb.state.leftMeta = false;
        kb.state.control = true;
        CHECK(kb.key('1', true, usOne).swallow); // not the continuation, but a shortcut of its own
    }
    {   // new shortcuts while a key is down: its release is still swallowed
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | '1'}});
        kb.win(true);
        kb.key('1', true, usOne);
        kb.engine.setSequences({});
        CHECK(kb.key('1', false).swallow);
        CHECK(!kb.key('1', true, usOne).swallow);
    }
    {   // the clock of Windows wraps around after 49 days
        Keyboard kb;
        kb.engine.setSequences({{keys::Meta | '1'}});
        kb.win(true);
        kb.now = 0xFFFFFFFAu - 10u;
        kb.key('1', true, usOne);
        CHECK(kb.key('1', true, usOne).event == Event::Repeated);
    }
    {   // who gets which default
        const auto both = [](int chord) {
            return belongsToWindows(chord, Mode::Hybrid) && belongsToWindows(chord, Mode::Hidden);
        };
        const auto neither = [](int chord) {
            return !belongsToWindows(chord, Mode::Hybrid) && !belongsToWindows(chord, Mode::Hidden);
        };
        const auto hybridOnly = [](int chord) {
            return belongsToWindows(chord, Mode::Hybrid) && !belongsToWindows(chord, Mode::Hidden);
        };
        for (const int key : {int('A'), int('D'), int('L'), int('N'), int('R'), int('S'), int('V'), int('X'), int('.'), keys::Tab, keys::Left, keys::Down}) {
            CHECK(both(keys::Meta | key));
        }
        CHECK(both(keys::Print));
        CHECK(both(keys::Meta | keys::Shift | 'S'));
        CHECK(both(keys::Control | keys::Alt | keys::Delete));
        CHECK(hybridOnly(keys::Meta | 'E'));
        CHECK(hybridOnly(keys::Meta | 'I'));
        CHECK(hybridOnly(keys::Alt | ' '));
        CHECK(neither(keys::MetaKey));
        CHECK(neither(keys::Meta | '1'));
        CHECK(neither(keys::Meta | '9'));
        CHECK(neither(keys::Meta | 'Q'));
        CHECK(neither(keys::Alt | F1));
        CHECK(neither(keys::Meta | keys::Alt | 'P'));
        CHECK(neither(keys::Control | (F1 + 11)));
        // what kfenetre-wm takes over while it is switched on
        for (const int chord : {keys::Meta | keys::Left, keys::Meta | keys::Up, keys::Meta | keys::Right, keys::Meta | keys::Down, keys::Meta | int('T'), keys::Meta | keys::Shift | keys::Left,
                                keys::Meta | keys::Shift | keys::Right}) {
            CHECK(both(chord) && belongsToWindowManager(chord));
        }
        for (const int chord : {keys::Meta | int('L'), keys::Meta | keys::Shift | keys::Up, keys::Meta | keys::Shift | int('T'), keys::Meta | keys::Control | keys::Left, keys::Alt | keys::F4, keys::Left}) {
            CHECK(!belongsToWindowManager(chord));
        }
    }
    return kfResult();
}

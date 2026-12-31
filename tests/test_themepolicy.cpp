// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "themepolicy.h"

using namespace kfenetre;

namespace
{
bool writesNothing(const ThemePlan &p)
{
    return !p.setOption && !p.writeColors && !p.writeIcons && !p.writeStyle && !p.writeGlobalTheme && !p.setWindows;
}

/// With the look of the schemes used here.
ThemePlan planTheme(FollowTheme option, const WindowsTheme &windows, const KdeTheme &now, const FollowState &state)
{
    return kfenetre::planTheme(option, windows, now, SchemeLook{now.scheme == theme::dark, "61,174,233"}, state);
}

bool turnsOff(const ThemePlan &p)
{
    return p.setOption && !*p.setOption && !p.state.active;
}

WindowsTheme windowsTheme(bool appsDark, bool systemDark, const char *accent = "0,120,212")
{
    WindowsTheme w;
    w.appsDark = appsDark;
    w.systemDark = systemDark;
    w.accent = accent;
    return w;
}

KdeTheme ownTheme()
{
    KdeTheme k;
    k.scheme = "Honeycomb";
    k.accent = "1,2,3";
    k.accentFromWallpaper = true;
    k.icons = "breeze";
    k.globalTheme = "org.example.theme";
    return k;
}
} // namespace

int main()
{
    const WindowsTheme lightTheme = windowsTheme(false, false);
    const WindowsTheme darkTheme = windowsTheme(true, true);
    const WindowsTheme darkTaskbar = windowsTheme(false, true);
    const FollowState none;

    // New installation: on by itself, and written down
    ThemePlan p = planTheme(FollowTheme::Unset, darkTheme, KdeTheme{}, none);
    CHECK(p.setOption && *p.setOption);
    CHECK(p.settings.scheme == "BreezeDark" && p.settings.accent == "0,120,212" && p.settings.icons == "breeze-dark");
    CHECK(p.settings.style.empty() && !p.writeStyle); // "default" follows the color scheme
    CHECK(p.writeColors && p.writeIcons);
    CHECK(p.state.active && p.state.before == KdeTheme{} && p.state.written == p.settings);

    // The same again: nothing to write, so our own signals cannot start a loop
    ThemePlan again = planTheme(FollowTheme::On, darkTheme, p.settings, p.state);
    CHECK(writesNothing(again) && again.state == p.state);

    // A light Windows still needs the colors written once
    p = planTheme(FollowTheme::Unset, lightTheme, KdeTheme{}, none);
    CHECK(p.writeColors && p.settings.scheme == "BreezeLight" && !p.writeIcons && !p.writeStyle);

    // The user chose KDE colors before the option existed: off, untouched
    p = planTheme(FollowTheme::Unset, darkTheme, ownTheme(), none);
    CHECK(turnsOff(p) && !p.writeColors && !p.writeIcons && !p.writeStyle);
    CHECK(followsByDefault(false, false, false) && !followsByDefault(false, true, false) && !followsByDefault(false, false, true));

    // Installed again: the option is gone, but the colors are still ours
    const ThemePlan first = planTheme(FollowTheme::Unset, lightTheme, KdeTheme{}, none);
    p = planTheme(FollowTheme::Unset, darkTheme, first.settings, first.state);
    CHECK(p.setOption && *p.setOption && p.settings.scheme == "BreezeDark" && p.state.before == KdeTheme{});

    // Turned on and off by hand: everything comes back
    const ThemePlan on = planTheme(FollowTheme::On, darkTaskbar, ownTheme(), none);
    CHECK(!on.setOption && on.settings.scheme == "BreezeLight" && on.settings.style == "breeze-dark" && !on.settings.accentFromWallpaper);
    CHECK(on.settings.globalTheme == "org.example.theme");
    p = planTheme(FollowTheme::Off, darkTaskbar, on.settings, on.state);
    CHECK(p.settings == ownTheme() && p.writeColors && p.writeStyle && !p.setOption && !p.state.active);
    CHECK(writesNothing(planTheme(FollowTheme::Off, darkTheme, ownTheme(), none)));

    // Several changes of Windows keep the first saved settings
    const ThemePlan later = planTheme(FollowTheme::On, darkTheme, on.settings, on.state);
    CHECK(later.settings.scheme == "BreezeDark" && later.settings.style == "default" && later.settings.icons == "breeze-dark");
    CHECK(later.state.before == ownTheme());
    CHECK(planTheme(FollowTheme::Off, darkTheme, later.settings, later.state).settings == ownTheme());

    // Off without an earlier choice of colors: it stays as it looks, dark or light
    for (const WindowsTheme &windows : {lightTheme, darkTheme, darkTaskbar}) {
        const ThemePlan followed = planTheme(FollowTheme::On, windows, KdeTheme{}, none);
        p = planTheme(FollowTheme::Off, windows, followed.settings, followed.state);
        CHECK(writesNothing(p) && p.settings == followed.settings && !p.state.active);
        CHECK(writesNothing(planTheme(FollowTheme::Off, darkTheme, p.settings, p.state))); // and no longer follows
    }

    // Off before Plasma ever ran: KDE's default, not the automatic light or dark of KDE's libraries
    p = planTheme(FollowTheme::Off, darkTheme, KdeTheme{}, none);
    CHECK(p.writeColors && p.settings.scheme == "BreezeLight" && p.settings.accent.empty());

    // Dark windows and a light taskbar
    CHECK(planTheme(FollowTheme::On, windowsTheme(true, false), KdeTheme{}, none).settings.style == "breeze-light");

    // A color scheme chosen in System Settings stays, and Windows gets the same, even when Windows changes at the same moment
    KdeTheme chosen = on.settings;
    chosen.scheme = "BreezeClassic";
    p = planTheme(FollowTheme::On, darkTheme, chosen, on.state);
    CHECK(!p.setOption && p.state.active && !p.writeColors && p.settings.scheme == "BreezeClassic");
    CHECK(p.setWindows && !p.setWindows->appsDark && p.setWindows->systemDark && p.setWindows->accent == "0,120,212");
    CHECK(p.state.windows == p.setWindows && p.state.lightScheme == "BreezeClassic" && p.state.darkScheme.empty());
    CHECK(writesNothing(planTheme(FollowTheme::On, *p.setWindows, p.settings, p.state))); // no loop
    CHECK(planTheme(FollowTheme::Off, *p.setWindows, p.settings, p.state).settings == p.settings); // off: the newest choice stays
    // Dark in Windows and light again: the chosen light scheme comes back
    p = planTheme(FollowTheme::On, darkTheme, p.settings, p.state);
    CHECK(!p.setWindows && p.settings.scheme == "BreezeDark");
    p = planTheme(FollowTheme::On, lightTheme, p.settings, p.state);
    CHECK(!p.setWindows && p.settings.scheme == "BreezeClassic");

    // Light to dark and back, panel and windows alike
    const ThemePlan onLight = planTheme(FollowTheme::On, lightTheme, KdeTheme{}, none);
    chosen = onLight.settings;
    chosen.scheme = "BreezeDark";
    p = planTheme(FollowTheme::On, lightTheme, chosen, onLight.state);
    CHECK(p.setWindows && *p.setWindows == darkTheme && p.settings.icons == "breeze-dark" && !p.writeStyle);
    chosen = p.settings;
    chosen.scheme = "BreezeLight";
    p = planTheme(FollowTheme::On, darkTheme, chosen, p.state);
    CHECK(p.setWindows && *p.setWindows == lightTheme && p.settings.icons == "breeze");

    // The name of the Global Theme follows for the two of Breeze, in both directions, and comes back with the user's colors
    CHECK(onLight.settings.globalTheme.empty() && !onLight.writeGlobalTheme);
    p = planTheme(FollowTheme::On, darkTheme, onLight.settings, onLight.state);
    CHECK(p.writeGlobalTheme && p.settings.globalTheme == "org.kde.breezedark.desktop");
    CHECK(writesNothing(planTheme(FollowTheme::On, darkTheme, p.settings, p.state)));
    chosen = p.settings;
    chosen.scheme = "BreezeLight";
    p = planTheme(FollowTheme::On, darkTheme, chosen, p.state);
    CHECK(p.setWindows && *p.setWindows == lightTheme && p.settings.globalTheme == "org.kde.breeze.desktop");
    KdeTheme breezeUser = ownTheme();
    breezeUser.globalTheme.clear();
    p = planTheme(FollowTheme::On, darkTheme, breezeUser, none);
    CHECK(p.settings.globalTheme == "org.kde.breezedark.desktop");
    CHECK(planTheme(FollowTheme::Off, darkTheme, p.settings, p.state).settings == breezeUser);
    // A state from before this existed: corrected once, although nothing changed in Windows
    chosen = p.settings;
    chosen.globalTheme.clear();
    FollowState unnamed = p.state;
    unnamed.written.globalTheme.clear();
    p = planTheme(FollowTheme::On, darkTheme, chosen, unnamed);
    CHECK(p.writeGlobalTheme && !p.writeColors && !p.setWindows && p.settings.globalTheme == "org.kde.breezedark.desktop");

    // Another accent color: only that changes in Windows, also with a dark taskbar and light windows
    chosen = on.settings;
    chosen.accent = "255,0,0";
    p = planTheme(FollowTheme::On, darkTaskbar, chosen, on.state);
    CHECK(p.setWindows && *p.setWindows == windowsTheme(false, true, "255,0,0") && !p.writeColors && !p.writeStyle);
    // The accent color of the scheme: Windows has no such choice and gets that color
    chosen.accent.clear();
    p = planTheme(FollowTheme::On, darkTaskbar, chosen, SchemeLook{false, "61,174,233"}, on.state);
    CHECK(p.setWindows && p.setWindows->accent == "61,174,233" && p.settings.accent.empty());
    CHECK(writesNothing(planTheme(FollowTheme::On, *p.setWindows, p.settings, SchemeLook{false, "61,174,233"}, p.state)));
    // An accent color from the wallpaper keeps following it until Windows gets another color
    chosen = on.settings;
    chosen.accentFromWallpaper = true;
    chosen.accent = "9,8,7";
    p = planTheme(FollowTheme::On, darkTaskbar, chosen, on.state);
    CHECK(p.setWindows && p.setWindows->accent == "9,8,7" && p.settings.accentFromWallpaper && !p.writeColors);
    p = planTheme(FollowTheme::On, windowsTheme(true, true, "9,8,7"), p.settings, p.state);
    CHECK(!p.setWindows && p.settings.accentFromWallpaper && p.settings.scheme == "BreezeDark");
    p = planTheme(FollowTheme::On, windowsTheme(true, true, "4,5,6"), p.settings, p.state);
    CHECK(!p.setWindows && !p.settings.accentFromWallpaper && p.settings.accent == "4,5,6");

    // Turned off in the options at the same time: the choice stays, and Windows is left alone
    chosen = on.settings;
    chosen.scheme = "BreezeClassic";
    p = planTheme(FollowTheme::Off, darkTaskbar, chosen, on.state);
    CHECK(!p.setOption && !p.setWindows && !p.writeColors && p.settings.scheme == "BreezeClassic" && !p.state.active);

    // A Global Theme: light windows with a dark panel
    chosen = onLight.settings;
    chosen.globalTheme = "org.kde.breezetwilight.desktop";
    chosen.style = "breeze-dark";
    p = planTheme(FollowTheme::On, lightTheme, chosen, onLight.state);
    CHECK(p.setWindows && *p.setWindows == darkTaskbar && !p.writeColors && !p.writeIcons && !p.writeStyle);
    // ... and one that looks like Windows already
    chosen.style.clear();
    p = planTheme(FollowTheme::On, lightTheme, chosen, onLight.state);
    CHECK(!p.setWindows && writesNothing(p) && p.state.written.globalTheme == "org.kde.breezetwilight.desktop");

    // State from a version that did not remember Windows: takes over Windows, as before
    FollowState older = on.state;
    older.windows.reset();
    p = planTheme(FollowTheme::On, darkTheme, on.settings, older);
    CHECK(!p.setWindows && p.settings.scheme == "BreezeDark" && p.state.windows && *p.state.windows == darkTheme);

    // System Settings removes keys that have the default value: not a choice
    KdeTheme trimmed = on.settings;
    trimmed.scheme.clear();
    p = planTheme(FollowTheme::On, darkTaskbar, trimmed, on.state);
    CHECK(!p.setOption && p.settings.scheme == "BreezeLight");

    // Other icons or another Plasma style: left alone, before and during
    KdeTheme otherLook;
    otherLook.icons = "oxygen";
    otherLook.style = "oxygen";
    p = planTheme(FollowTheme::On, darkTaskbar, otherLook, none);
    CHECK(p.writeColors && !p.writeIcons && !p.writeStyle);
    chosen = on.settings;
    chosen.icons = "oxygen";
    chosen.style = "oxygen";
    p = planTheme(FollowTheme::On, darkTheme, chosen, on.state);
    CHECK(!p.setOption && p.settings.scheme == "BreezeDark" && !p.writeIcons && !p.writeStyle);
    CHECK(!p.state.followIcons && !p.state.followStyle);
    p = planTheme(FollowTheme::Off, darkTheme, p.settings, p.state);
    CHECK(p.settings.scheme == "Honeycomb" && !p.writeIcons && !p.writeStyle); // the newer choice stays

    // High contrast: Breeze in the same lightness, without the accent of Windows, panel and windows alike
    WindowsTheme contrast = windowsTheme(false, true);
    contrast.highContrast = true;
    contrast.highContrastDark = true;
    p = planTheme(FollowTheme::On, contrast, KdeTheme{}, none);
    CHECK(p.settings.scheme == "BreezeDark" && p.settings.accent.empty() && !p.writeStyle);
    contrast.highContrastDark = false;
    CHECK(planTheme(FollowTheme::On, contrast, p.settings, p.state).settings.scheme == "BreezeLight");
    // The accent color of Windows comes back afterwards, and a choice made meanwhile stays in KDE
    CHECK(planTheme(FollowTheme::On, lightTheme, p.settings, p.state).settings.accent == "0,120,212");
    chosen = p.settings;
    chosen.accent = "255,0,0";
    CHECK(!planTheme(FollowTheme::On, contrast, chosen, p.state).setWindows);

    // No accent color known
    CHECK(planTheme(FollowTheme::On, windowsTheme(false, false, ""), KdeTheme{}, none).settings.accent.empty());
    return kfResult();
}

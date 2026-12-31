// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "themepolicy.h"

using namespace kfenetre;

namespace
{
bool writesNothing(const ThemePlan &p)
{
    return !p.setOption && !p.writeColors && !p.writeIcons && !p.writeStyle;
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

    // A color scheme or accent chosen in System Settings wins, even when Windows changes at the same moment
    KdeTheme chosen = on.settings;
    chosen.scheme = "BreezeClassic";
    p = planTheme(FollowTheme::On, darkTheme, chosen, on.state);
    CHECK(turnsOff(p) && !p.writeColors && p.settings.scheme == "BreezeClassic");
    CHECK(p.writeStyle && p.settings.style.empty()); // the dark panel was ours: the user's own style comes back
    chosen = on.settings;
    chosen.accent = "255,0,0";
    CHECK(turnsOff(planTheme(FollowTheme::On, darkTaskbar, chosen, on.state)));
    chosen = on.settings;
    chosen.accentFromWallpaper = true;
    CHECK(turnsOff(planTheme(FollowTheme::On, darkTaskbar, chosen, on.state)));
    // Turned off in the options at the same time: the choice stays, the option needs no second write
    chosen.scheme = "BreezeClassic";
    p = planTheme(FollowTheme::Off, darkTaskbar, chosen, on.state);
    CHECK(!p.setOption && !p.writeColors && p.settings.scheme == "BreezeClassic" && !p.state.active);

    // A Global Theme wins even if it brings the colors that are already there; nothing of it is changed
    chosen = on.settings;
    chosen.globalTheme = "org.kde.breezetwilight.desktop";
    p = planTheme(FollowTheme::On, darkTaskbar, chosen, on.state);
    CHECK(turnsOff(p) && !p.writeColors && !p.writeIcons && !p.writeStyle);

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

    // No accent color known
    CHECK(planTheme(FollowTheme::On, windowsTheme(false, false, ""), KdeTheme{}, none).settings.accent.empty());
    return kfResult();
}

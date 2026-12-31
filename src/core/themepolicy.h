// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <optional>
#include <string>

/// "Same theme as Windows": light or dark and the accent color are the same in Windows and in KDE's settings. A change on
/// either side is copied to the other one. The first time, KDE takes over the theme of Windows.
/// No Windows, Qt or KDE here; shell/windowsthemefollower.cpp (patch 0062, plasma-workspace) reads and writes.
namespace kfenetre
{

enum class FollowTheme {
    Unset, ///< never decided: on, unless the user already chose KDE colors
    Off,
    On,
};

struct WindowsTheme {
    bool appsDark = false;
    bool systemDark = false; ///< the Windows taskbar and Start menu
    std::string accent; ///< "r,g,b"; empty if unknown
    bool highContrast = false;
    bool highContrastDark = false; ///< the high contrast theme has a dark window color

    bool operator==(const WindowsTheme &o) const
    {
        return appsDark == o.appsDark && systemDark == o.systemDark && accent == o.accent && highContrast == o.highContrast
            && highContrastDark == o.highContrastDark;
    }
    bool operator!=(const WindowsTheme &o) const
    {
        return !(*this == o);
    }
};

/// What the color scheme in KDE's settings looks like.
struct SchemeLook {
    bool dark = false;
    std::string accent; ///< its own accent color, "r,g,b"
};

/// Empty = the key is not in the file, so that KDE's default applies.
struct KdeTheme {
    std::string scheme; ///< kdeglobals [General] ColorScheme
    std::string accent; ///< kdeglobals [General] AccentColor as "r,g,b"
    bool accentFromWallpaper = false; ///< kdeglobals [General] accentColorFromWallpaper
    std::string icons; ///< kdeglobals [Icons] Theme
    std::string style; ///< plasmarc [Theme] name
    std::string globalTheme; ///< kdeglobals [KDE] LookAndFeelPackage

    bool operator==(const KdeTheme &o) const
    {
        return scheme == o.scheme && accent == o.accent && accentFromWallpaper == o.accentFromWallpaper && icons == o.icons && style == o.style
            && globalTheme == o.globalTheme;
    }
    bool operator!=(const KdeTheme &o) const
    {
        return !(*this == o);
    }
};

/// Kept on disk while the theme is followed.
struct FollowState {
    bool active = false; ///< the rest is valid
    KdeTheme before; ///< the user's own settings, from before the first change; empty after a choice made while following
    KdeTheme written; ///< the settings as the last run left them: anything else is a choice of the user
    std::optional<WindowsTheme> windows; ///< Windows as the last run left it: anything else was changed in Windows
    std::string lightScheme; ///< the light color scheme that the user chose last; empty = Breeze
    std::string darkScheme;
    bool followIcons = false;
    bool followStyle = false;

    bool operator==(const FollowState &o) const
    {
        return active == o.active && before == o.before && written == o.written && windows == o.windows && lightScheme == o.lightScheme
            && darkScheme == o.darkScheme && followIcons == o.followIcons && followStyle == o.followStyle;
    }
    bool operator!=(const FollowState &o) const
    {
        return !(*this == o);
    }
};

struct ThemePlan {
    std::optional<bool> setOption; ///< new value of the option, if it has to be written
    FollowState state;
    KdeTheme settings;
    bool writeColors = false; ///< scheme, accent and accentFromWallpaper
    bool writeIcons = false;
    bool writeStyle = false;
    bool writeGlobalTheme = false; ///< only its name: the rest is in the other settings
    std::optional<WindowsTheme> setWindows; ///< the new theme of Windows, if the user chose something in KDE's settings
};

namespace theme
{
constexpr const char *light = "BreezeLight"; ///< KDE's default color scheme
constexpr const char *dark = "BreezeDark";
constexpr const char *lightGlobal = "org.kde.breeze.desktop"; ///< KDE's default Global Theme
constexpr const char *darkGlobal = "org.kde.breezedark.desktop";

inline std::string orDefault(const std::string &value, const char *defaultValue)
{
    return value.empty() ? std::string(defaultValue) : value;
}

inline std::string schemeName(const KdeTheme &t)
{
    return orDefault(t.scheme, light);
}

inline std::string iconsName(const KdeTheme &t)
{
    return orDefault(t.icons, "breeze");
}

inline std::string styleName(const KdeTheme &t)
{
    return orDefault(t.style, "default");
}

inline std::string globalName(const KdeTheme &t)
{
    return orDefault(t.globalTheme, lightGlobal);
}

inline bool breezeGlobal(const KdeTheme &t)
{
    return globalName(t) == lightGlobal || globalName(t) == darkGlobal;
}

inline bool breezeIcons(const KdeTheme &t)
{
    return iconsName(t) == "breeze" || iconsName(t) == "breeze-dark";
}

inline bool breezeStyle(const KdeTheme &t)
{
    return styleName(t) == "default" || styleName(t) == "breeze-dark" || styleName(t) == "breeze-light";
}
} // namespace theme

/// Unset: a user who chose KDE colors keeps them. `active`: the colors come from an earlier run that followed Windows.
inline bool followsByDefault(bool active, bool hasColorScheme, bool hasAccent)
{
    return active || (!hasColorScheme && !hasAccent);
}

/// Pure function; the result is stable: with `settings` and `state` of the plan written, the same input gives an empty plan.
/// `look` describes the color scheme of `now`.
inline ThemePlan planTheme(FollowTheme option, const WindowsTheme &windows, const KdeTheme &now, const SchemeLook &look, const FollowState &state)
{
    ThemePlan plan;
    plan.state = state;
    plan.settings = now;

    bool follow = option == FollowTheme::On;
    if (option == FollowTheme::Unset) {
        follow = followsByDefault(state.active, !now.scheme.empty(), !now.accent.empty());
        plan.setOption = follow;
    }

    // Names are compared with KDE's defaults filled in: System Settings removes a key that has the default value.
    const bool iconsUntouched = state.active && theme::iconsName(now) == theme::iconsName(state.written);
    const bool styleUntouched = state.active && theme::styleName(now) == theme::styleName(state.written);
    const bool newGlobalTheme = state.active && now.globalTheme != state.written.globalTheme;
    const bool newColors = state.active
        && (theme::schemeName(now) != theme::schemeName(state.written) || now.accent != state.written.accent
            || now.accentFromWallpaper != state.written.accentFromWallpaper);

    if (!follow) {
        // No KDE colors to go back to: stay as it looks now. A dark desktop must not turn light because the option was turned off.
        const bool keepLook = !newColors && state.before.scheme.empty() && state.before.accent.empty();
        if (state.active && !newGlobalTheme && !keepLook) { // a Global Theme brings its own icons and Plasma style
            if (!newColors) {
                plan.settings.scheme = theme::schemeName(state.before);
                plan.settings.accent = state.before.accent;
                plan.settings.accentFromWallpaper = state.before.accentFromWallpaper;
                if (theme::breezeGlobal(now) && theme::breezeGlobal(state.before)) {
                    plan.settings.globalTheme = state.before.globalTheme;
                }
            }
            if (state.followIcons && iconsUntouched) {
                plan.settings.icons = state.before.icons;
            }
            if (state.followStyle && styleUntouched) {
                plan.settings.style = state.before.style;
            }
        }
        if (plan.settings.scheme.empty()) {
            // Without a scheme, KDE programs take light or dark from Windows by themselves.
            plan.settings.scheme = theme::light;
        }
        plan.state = FollowState{};
    } else {
        if (!state.active) {
            plan.state.active = true;
            plan.state.before = now;
            plan.state.followIcons = theme::breezeIcons(now);
            plan.state.followStyle = theme::breezeStyle(now);
        } else {
            // Another icon theme or Plasma style leaves the colors alone: just stop changing that one.
            // A Global Theme brings its own: keep changing them if they are Breeze.
            plan.state.followIcons = newGlobalTheme ? theme::breezeIcons(now) : state.followIcons && iconsUntouched;
            plan.state.followStyle = newGlobalTheme ? theme::breezeStyle(now) : state.followStyle && styleUntouched;
        }

        bool appsDark = windows.highContrast ? windows.highContrastDark : windows.appsDark;
        bool panelDark = windows.highContrast ? windows.highContrastDark : windows.systemDark;
        if (newGlobalTheme || newColors) {
            // Chosen in System Settings. It stays, and Windows gets the same.
            appsDark = look.dark;
            (appsDark ? plan.state.darkScheme : plan.state.lightScheme) = theme::schemeName(now);
            plan.state.before = KdeTheme{};
            if (newGlobalTheme || appsDark != windows.appsDark) {
                // The opposite of what is done with the Plasma style below. A Global Theme can say it itself (Breeze Twilight).
                panelDark = theme::styleName(now) == "breeze-dark" || (appsDark && theme::styleName(now) != "breeze-light");
            }
            if (!windows.highContrast) {
                WindowsTheme wanted = windows;
                wanted.appsDark = appsDark;
                wanted.systemDark = panelDark;
                if (!now.accent.empty()) {
                    wanted.accent = now.accent;
                } else if (!look.accent.empty()) {
                    wanted.accent = look.accent;
                }
                if (wanted != windows) {
                    plan.setWindows = wanted;
                }
            }
        } else if (!state.active || !state.windows || *state.windows != windows) {
            // Changed in Windows. Only what is different there changes here.
            const bool sameLook = state.active && state.windows && look.dark == appsDark;
            if (!sameLook) {
                plan.settings.scheme = appsDark ? theme::orDefault(state.darkScheme, theme::dark) : theme::orDefault(state.lightScheme, theme::light);
            }
            if (!state.active || !state.windows || state.windows->accent != windows.accent || state.windows->highContrast != windows.highContrast) {
                plan.settings.accent = windows.highContrast ? std::string() : windows.accent; // Breeze's own accent has a known contrast
                plan.settings.accentFromWallpaper = false;
            }
        }
        if (plan.settings.scheme.empty()) {
            plan.settings.scheme = theme::light;
        }
        plan.state.windows = plan.setWindows ? *plan.setWindows : windows;
        if (plan.state.followIcons) {
            const std::string wanted = appsDark ? "breeze-dark" : "breeze";
            if (theme::iconsName(now) != wanted) {
                plan.settings.icons = wanted;
            }
        }
        if (plan.state.followStyle) {
            // "default" takes its colors from the color scheme. The other two are always dark or light, like in Breeze Twilight.
            const std::string wanted = panelDark == appsDark ? "default" : panelDark ? "breeze-dark" : "breeze-light";
            if (theme::styleName(now) != wanted) {
                plan.settings.style = wanted;
            }
        }
        // Quick Settings marks the Global Theme by its name. With the wrong one of the two marked, it cannot be chosen there.
        const std::string wantedGlobal = appsDark ? theme::darkGlobal : theme::lightGlobal;
        if (theme::breezeGlobal(now) && theme::globalName(now) != wantedGlobal) {
            plan.settings.globalTheme = wantedGlobal;
        }
        plan.state.written = plan.settings;
    }

    plan.writeColors = plan.settings.scheme != now.scheme || plan.settings.accent != now.accent
        || plan.settings.accentFromWallpaper != now.accentFromWallpaper;
    plan.writeIcons = plan.settings.icons != now.icons;
    plan.writeStyle = plan.settings.style != now.style;
    plan.writeGlobalTheme = plan.settings.globalTheme != now.globalTheme;
    return plan;
}

} // namespace kfenetre

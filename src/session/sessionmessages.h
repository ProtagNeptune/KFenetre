// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace kfenetre
{

/// What decides the language of the message boxes of kfenetre-session. Plain strings, so that this is testable anywhere.
struct LanguageSources {
    std::string plasmaLocale; ///< Content of %LOCALAPPDATA%\plasma-localerc (empty if there is none)
    std::string languageVariable; ///< The LANGUAGE variable
    bool languageVariableStale = false; ///< KFENETRE_LANGUAGE_SET is set: an earlier launcher made LANGUAGE, it is not the user's
    std::string windowsLanguage; ///< First language of Windows, e.g. "de-DE" or "zh-Hant-HK" (empty if unknown)
};

/// Languages in the order of preference, by the rules of tools/language.cmd:
/// 1. LANGUAGE in plasma-localerc, then the LANGUAGE variable (unless it is stale), as a list separated by ':'.
/// 2. Otherwise LANG of plasma-localerc, then the first language of Windows. Windows names that KDE writes differently
///    are mapped as in language.cmd (zh-Hant-HK -> zh_TW, sr-Latn -> sr@latin:sr, ca-ES-valencia -> ca@valencia:ca...).
std::vector<std::string> preferredLanguages(const LanguageSources &sources);

/// The translations of the message boxes: the file that tools/update-translations.py makes from po/*/kfenetre.po.
/// It is UTF-8, with one "[language]" line per language, then "key=text" lines. In a text "\n" is a new line
/// and "\\" a backslash. Lines that start with "#" are comments. Read errors and unknown lines are ignored.
class SessionMessages
{
public:
    static SessionMessages parse(std::string_view utf8);

    /// The text for `key`, in the first of `languages` that has it, or "" (the program then uses its English text).
    /// "en" and "en_US" end the search: the English text is right. "pt_BR" falls back to "pt", "ca@valencia" to "ca".
    std::string find(const std::vector<std::string> &languages, std::string_view key) const;

    bool empty() const
    {
        return m_texts.empty();
    }

private:
    std::map<std::string, std::map<std::string, std::string>> m_texts; ///< language (lower case) -> key -> text
};

/// The key of a message is the part of its context before the first ':', e.g. "session/failed-starts".
std::string messageKey(std::string_view context);

} // namespace kfenetre

// SPDX-License-Identifier: GPL-2.0-or-later
#include "sessionmessages.h"

#include <cctype>

namespace kfenetre
{
namespace
{
std::string lower(std::string_view s)
{
    std::string out(s);
    for (char &c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool sameText(std::string_view a, std::string_view b)
{
    return lower(a) == lower(b);
}

bool startsWith(std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && sameText(s.substr(0, prefix.size()), prefix);
}

std::string trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

/// The value of "name=value" in a file like plasma-localerc (the last one counts, as in language.cmd).
std::string valueOf(std::string_view content, std::string_view name)
{
    std::string found;
    size_t pos = 0;
    while (pos <= content.size()) {
        size_t end = content.find('\n', pos);
        if (end == std::string_view::npos) {
            end = content.size();
        }
        const std::string_view line = content.substr(pos, end - pos);
        const size_t eq = line.find('=');
        if (eq != std::string_view::npos && trim(line.substr(0, eq)) == name) {
            found = trim(line.substr(eq + 1));
        }
        pos = end + 1;
    }
    return found;
}

/// The names of language.cmd (the later rule wins, like the later line of the script).
std::string mapWindowsLanguage(const std::string &w)
{
    std::string out;
    if (startsWith(w, "zh-Hant")) {
        out = "zh_TW";
    }
    if (startsWith(w, "zh-Hans")) {
        out = "zh_CN";
    }
    for (const char *t : {"zh-TW", "zh-HK", "zh-MO"}) {
        if (sameText(w, t)) {
            out = "zh_TW";
        }
    }
    for (const char *t : {"zh-CN", "zh-SG", "zh"}) {
        if (sameText(w, t)) {
            out = "zh_CN";
        }
    }
    if (startsWith(w, "sr-Latn")) {
        out = "sr@latin:sr";
    }
    for (const char *t : {"sr-Latn-BA", "sr-Latn-ME"}) {
        if (sameText(w, t)) {
            out = "sr@ijekavianlatin:sr@latin:sr";
        }
    }
    for (const char *t : {"sr-Cyrl-BA", "sr-Cyrl-ME"}) {
        if (sameText(w, t)) {
            out = "sr@ijekavian:sr";
        }
    }
    if (sameText(w, "ca-ES-valencia")) {
        out = "ca@valencia:ca";
    }
    if (startsWith(w, "uz-Cyrl")) {
        out = "uz@cyrillic:uz";
    }
    return out.empty() ? w : out;
}

void split(const std::string &list, std::vector<std::string> &out)
{
    size_t pos = 0;
    while (pos <= list.size()) {
        size_t end = list.find(':', pos);
        if (end == std::string::npos) {
            end = list.size();
        }
        const std::string item = trim(std::string_view(list).substr(pos, end - pos));
        if (!item.empty()) {
            out.push_back(item);
        }
        pos = end + 1;
    }
}

/// "de-DE.UTF-8" -> "de_de", "ca@valencia" stays. Lower case, '-' as '_', no code set.
std::string normalize(std::string_view language)
{
    std::string s = lower(language);
    std::string modifier;
    const size_t at = s.find('@');
    if (at != std::string::npos) {
        modifier = s.substr(at);
        s.resize(at);
    }
    const size_t dot = s.find('.');
    if (dot != std::string::npos) {
        s.resize(dot);
    }
    for (char &c : s) {
        if (c == '-') {
            c = '_';
        }
    }
    return s + modifier;
}

std::string unescape(std::string_view text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            ++i;
            out += text[i] == 'n' ? '\n' : text[i];
        } else {
            out += text[i];
        }
    }
    return out;
}
} // namespace

std::vector<std::string> preferredLanguages(const LanguageSources &sources)
{
    std::vector<std::string> out;
    std::string list = valueOf(sources.plasmaLocale, "LANGUAGE");
    if (list.empty() && !sources.languageVariableStale) {
        list = trim(sources.languageVariable);
    }
    if (!list.empty()) {
        split(list, out);
        return out;
    }
    // Without a choice of the user in KDE's terms: LANG of plasma-localerc, else the language of Windows
    const std::string lang = valueOf(sources.plasmaLocale, "LANG");
    if (!lang.empty()) {
        out.push_back(lang);
    }
    if (!sources.windowsLanguage.empty()) {
        split(mapWindowsLanguage(trim(sources.windowsLanguage)), out);
    }
    return out;
}

SessionMessages SessionMessages::parse(std::string_view utf8)
{
    SessionMessages messages;
    if (utf8.size() >= 3 && utf8.substr(0, 3) == "\xEF\xBB\xBF") {
        utf8.remove_prefix(3);
    }
    std::string language;
    size_t pos = 0;
    while (pos < utf8.size()) {
        size_t end = utf8.find('\n', pos);
        if (end == std::string_view::npos) {
            end = utf8.size();
        }
        std::string line = trim(utf8.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']') {
            language = normalize(std::string_view(line).substr(1, line.size() - 2));
            continue;
        }
        const size_t eq = line.find('=');
        if (language.empty() || eq == std::string::npos || eq == 0) {
            continue;
        }
        messages.m_texts[language][trim(std::string_view(line).substr(0, eq))] = unescape(std::string_view(line).substr(eq + 1));
    }
    return messages;
}

std::string SessionMessages::find(const std::vector<std::string> &languages, std::string_view key) const
{
    for (const std::string &wanted : languages) {
        const std::string full = normalize(wanted); // "pt_br", "ca@valencia", "de_de@euro"
        std::string modifier;
        std::string base = full;
        const size_t at = base.find('@');
        if (at != std::string::npos) {
            modifier = base.substr(at);
            base.resize(at);
        }
        const size_t us = base.find('_');
        const std::string primary = base.substr(0, us);
        std::vector<std::string> tries{full};
        tries.push_back(base);
        tries.push_back(primary + modifier);
        tries.push_back(primary);
        for (const std::string &name : tries) {
            const auto language = m_texts.find(name);
            if (language == m_texts.end()) {
                continue;
            }
            const auto text = language->second.find(std::string(key));
            if (text != language->second.end() && !text->second.empty()) {
                return text->second;
            }
        }
        if (primary == "en" || primary == "c" || primary == "posix") {
            return {}; // English is wanted, and the built-in text is English
        }
    }
    return {};
}

std::string messageKey(std::string_view context)
{
    return trim(context.substr(0, context.find(':')));
}

} // namespace kfenetre

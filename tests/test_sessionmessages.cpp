// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "sessionmessages.h"

#include <string>
#include <vector>

using kfenetre::LanguageSources;
using kfenetre::SessionMessages;

namespace
{
std::vector<std::string> languagesOf(const std::string &localerc, const std::string &variable, bool stale, const std::string &windows)
{
    LanguageSources s;
    s.plasmaLocale = localerc;
    s.languageVariable = variable;
    s.languageVariableStale = stale;
    s.windowsLanguage = windows;
    return kfenetre::preferredLanguages(s);
}
using List = std::vector<std::string>;
} // namespace

int main()
{
    // The key of a message is the start of its context
    CHECK(kfenetre::messageKey("session/failed-starts: Message box at sign-in") == "session/failed-starts");
    CHECK(kfenetre::messageKey("session/x") == "session/x");

    // Choice of language, as in tools/language.cmd
    CHECK(languagesOf("", "", false, "de-DE") == List{"de-DE"});
    CHECK(languagesOf("", "", false, "zh-Hant-HK") == List{"zh_TW"});
    CHECK(languagesOf("", "", false, "zh-CN") == List{"zh_CN"});
    CHECK(languagesOf("", "", false, "zh") == List{"zh_CN"});
    CHECK(languagesOf("", "", false, "sr-Latn-RS") == (List{"sr@latin", "sr"}));
    CHECK(languagesOf("", "", false, "sr-Latn-BA") == (List{"sr@ijekavianlatin", "sr@latin", "sr"}));
    CHECK(languagesOf("", "", false, "sr-Cyrl-ME") == (List{"sr@ijekavian", "sr"}));
    CHECK(languagesOf("", "", false, "ca-ES-valencia") == (List{"ca@valencia", "ca"}));
    CHECK(languagesOf("", "", false, "uz-Cyrl-UZ") == (List{"uz@cyrillic", "uz"}));
    CHECK(languagesOf("", "", false, "").empty());
    // plasma-localerc wins over the variable, the variable over Windows; a stale variable does not count
    const std::string localerc = "[Formats]\r\nLANG=en_US.UTF-8\r\n[Translations]\r\nLANGUAGE=fr:de\r\n";
    CHECK(languagesOf(localerc, "it", false, "es-ES") == (List{"fr", "de"}));
    CHECK(languagesOf("", "it:pt_BR", false, "es-ES") == (List{"it", "pt_BR"}));
    CHECK(languagesOf("", "it", true, "es-ES") == List{"es-ES"});
    CHECK(languagesOf("LANG=de_DE.UTF-8\n", "", false, "es-ES") == (List{"de_DE.UTF-8", "es-ES"}));

    // The file
    const std::string file =
        "\xEF\xBB\xBF# comment\n"
        "[de]\n"
        "failed-starts=Zeile eins\\n\\nZeile zwei \xC3\xA4\\\\x\r\n"
        "launcher-missing=Skript fehlt\n"
        "[pt]\n"
        "failed-starts=Portugu\xC3\xAAs\n"
        "[pt_BR]\n"
        "failed-starts=Brasileiro\n"
        "[ca]\n"
        "failed-starts=Catal\xC3\xA0\n"
        "[ca@valencia]\n"
        "failed-starts=Valenci\xC3\xA0\n"
        "[fr]\n"
        "failed-starts=\n"
        "launcher-missing=Fichier absent\n"
        "garbage line without equals\n"
        "=no key\n";
    const SessionMessages m = SessionMessages::parse(file);
    CHECK(!m.empty());
    CHECK(m.find({"de"}, "failed-starts") == "Zeile eins\n\nZeile zwei \xC3\xA4\\x");
    CHECK(m.find({"de"}, "launcher-missing") == "Skript fehlt");
    CHECK(m.find({"DE-de"}, "launcher-missing") == "Skript fehlt"); // case, '-' and region
    CHECK(m.find({"de_DE.UTF-8"}, "launcher-missing") == "Skript fehlt");
    CHECK(m.find({"de"}, "unknown").empty());
    // region and modifier fall back to the language
    CHECK(m.find({"pt_BR"}, "failed-starts") == "Brasileiro");
    CHECK(m.find({"pt-PT"}, "failed-starts") == "Portugu\xC3\xAAs");
    CHECK(m.find({"ca@valencia"}, "failed-starts") == "Valenci\xC3\xA0");
    CHECK(m.find({"ca_ES@valencia"}, "failed-starts") == "Valenci\xC3\xA0");
    CHECK(m.find({"ca"}, "failed-starts") == "Catal\xC3\xA0");
    // an empty translation counts as missing: the next language, then English
    CHECK(m.find({"fr", "de"}, "failed-starts") == "Zeile eins\n\nZeile zwei \xC3\xA4\\x");
    CHECK(m.find({"fr"}, "failed-starts").empty());
    CHECK(m.find({"fr"}, "launcher-missing") == "Fichier absent");
    // a language without translations goes on to the next one; English stops the search
    CHECK(m.find({"ja", "de"}, "launcher-missing") == "Skript fehlt");
    CHECK(m.find({"en_US", "de"}, "launcher-missing").empty());
    CHECK(m.find({"en", "de"}, "launcher-missing").empty());
    CHECK(m.find({}, "launcher-missing").empty());

    // A missing or empty file is not a problem
    CHECK(SessionMessages::parse("").empty());
    CHECK(SessionMessages::parse("no section\nkey=value\n").empty());
    CHECK(SessionMessages().find({"de"}, "failed-starts").empty());
    return kfResult();
}

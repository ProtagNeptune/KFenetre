#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Updates the translation template and the translations of KFenetre's own texts.

    python tools/update-translations.py                 rewrite the files below
    python tools/update-translations.py --check         change nothing, fail if a file is out of date or a translation is damaged
    python tools/update-translations.py --import DIR    also take AI translations from DIR/<language>.json
    python tools/update-translations.py --kde DIR       also take KDE's own translations from the source archives in DIR

The .po files are the only source of the translations. The English texts come from:
    src/                    i18n calls in QML, JavaScript and C++
    src/**/*.json           "Name" and "Description" of our plugins (contexts meta:Name and meta:Description)
    patches/upstream        i18n calls with the domain "kfenetre" in the lines that our patches add
    SETUP below             texts of the installer (context setup)
From the .po files it writes po/kfenetre.pot, the Name[xx] and Description[xx] of the .json files, installer/languages.iss and
po/session-messages.txt (the texts with a context "session/<key>: ...", for the message boxes of kfenetre-session).
A call with a domain other than "kfenetre", e.g. i18ndc("ksystemstats_plugins", ...), keeps its KDE context: po/CMakeLists.txt installs
our catalog under that domain too, and --kde takes KDE's translation of the same text and context from the archive of the package.
It needs nothing but Python. Translations are kept when a text stays the same. Texts that are gone are dropped.
For a new language, create an empty po/<language>/kfenetre.po and run it. Once every text is translated, add the header line
"X-KFenetre-Status: complete\\n": from then on, --check fails if a translation of that language is missing.
An imported file is a list of {"context", "text", "translation"}.

A comment above each translation says where it comes from:
    # source: KDE 1a2b3c4d     an official translation of KDE
    # source: AI 1a2b3c4d      made by AI, not read by a fluent speaker
    # source: corrected        changed on purpose: by a person, or because KDE's translation has a mistake
--kde replaces the first two with KDE's current translation of the same text in the same context. --import replaces only
AI translations. Nothing replaces a corrected one: --kde lists those that differ from KDE's. The number is a checksum of the
translation. So whoever corrects a translation only changes the text: the checksum is wrong then, and it becomes "corrected".
"""
import argparse
import hashlib
import json
import re
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PO = ROOT / "po"
# Name -> arguments before the text: d = domain, c = context, p = plural (two texts)
CALLS = {"i18n" + d + c + p: (bool(d), bool(c), bool(p)) for d in ("", "d") for c in ("", "c") for p in ("", "p")}
# kfI18nc(context, text): the message boxes of kfenetre-session (src/session/main_win.cpp), which has no KI18n. Its contexts start
# with "session/<key>:". The key and the translations go to po/session-messages.txt, which that program reads.
CALLS["kfI18nc"] = (False, True, False)
SESSION = "session/"
CALL = re.compile(r"\b(i18nd?c?p?|kfI18nc)\s*\(")
STRING = re.compile(r'"((?:[^"\\\n]|\\.)*)"' + r"|'((?:[^'\\\n]|\\.)*)'")
COMMENT = re.compile(r'("(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'|`(?:[^`\\]|\\.)*`)|//[^\n]*|/\*.*?\*/', re.S)
# Name of the message in the installer -> English text. The first three are also file names in the Start Menu.
SETUP = {
    "StartPlasma": "KFenetre (Start Plasma)",
    "OpenOptions": "KFenetre (Options)",
    "RestoreTaskbar": "KFenetre (Restore Taskbar)",
    "HiddenMode": "Hidden Mode (replaces the Windows taskbar)",
    "HybridMode": "Hybrid Mode (next to the Windows taskbar)",
    "FindingApps": "Finding the installed apps for the launcher\u2026",
    "StoppingKFenetre": "Stopping KFenetre\u2026",
    "StartAtSignIn": "Start KFenetre when I sign in",
    "GetUniGetUI": "Download and install UniGetUI (app store)",
    "DownloadingUniGetUI": "Downloading UniGetUI\u2026",
    "InstallingUniGetUI": "Installing UniGetUI\u2026",
    "NoUniGetUI": "UniGetUI could not be installed. The installation of KFenetre continues without it.",
}
COMPLETE = "X-KFenetre-Status: complete\n"
# KDE language -> Windows language ID, file of Inno Setup ("" = none: the installer is in English and only our own texts are
# translated), and the name in the language list of the installer. The order matters: without an exact match, Windows' language
# gets the first entry of the same family. So Traditional Chinese (Hong Kong, Macao) comes before Simplified, and Croatian and
# Bosnian, which share a family with Serbian, have their own entries.
INNO = {
    "en": (0x0409, "Default", "English"), "ar": (0x0401, "Arabic", ""), "ast": (0, "", "Asturianu"),
    "az": (0x042C, "", "Az\u0259rbaycan"), "be": (0x0423, "", "\u0411\u0435\u043b\u0430\u0440\u0443\u0441\u043a\u0430\u044f"),
    "bg": (0x0402, "Bulgarian", ""), "ca": (0x0403, "Catalan", ""), "ca@valencia": (0x0803, "Catalan", "Valenci\u00e0"),
    "cs": (0x0405, "Czech", ""), "da": (0x0406, "Danish", ""), "de": (0x0407, "German", ""),
    "el": (0x0408, "", "\u0395\u03bb\u03bb\u03b7\u03bd\u03b9\u03ba\u03ac"), "en_GB": (0x0809, "Default", "English (United Kingdom)"),
    "eo": (0, "", "Esperanto"), "es": (0x0C0A, "Spanish", ""), "et": (0x0425, "", "Eesti"), "eu": (0x042D, "", "Euskara"),
    "fi": (0x040B, "Finnish", ""), "fr": (0x040C, "French", ""), "ga": (0x083C, "", "Gaeilge"), "gl": (0x0456, "", "Galego"),
    "he": (0x040D, "Hebrew", ""), "hi": (0x0439, "", "\u0939\u093f\u0928\u094d\u0926\u0940"), "hsb": (0x042E, "", "Hornjoserb\u0161\u0107ina"),
    "hu": (0x040E, "Hungarian", ""), "hy": (0x042B, "Armenian", ""), "ia": (0, "", "Interlingua"),
    "id": (0x0421, "", "Bahasa Indonesia"), "ie": (0, "", "Interlingue"), "is": (0x040F, "Icelandic", "\u00cdslenska"),
    "it": (0x0410, "Italian", ""), "ja": (0x0411, "Japanese", ""), "ka": (0x0437, "", "\u10e5\u10d0\u10e0\u10d7\u10e3\u10da\u10d8"),
    "ko": (0x0412, "Korean", ""), "lt": (0x0427, "Lithuanian", "Lietuvi\u0173"), "lv": (0x0426, "", "Latvie\u0161u"),
    "nb": (0x0414, "Norwegian", ""), "nl": (0x0413, "Dutch", ""), "nn": (0x0814, "Norwegian", "Norsk nynorsk"),
    "pa": (0x0446, "", "\u0a2a\u0a70\u0a1c\u0a3e\u0a2c\u0a40"), "pl": (0x0415, "Polish", ""), "pt": (0x0816, "Portuguese", ""),
    "pt_BR": (0x0416, "BrazilianPortuguese", ""), "ro": (0x0418, "", "Rom\u00e2n\u0103"), "ru": (0x0419, "Russian", ""),
    "sa": (0x044F, "", "\u0938\u0902\u0938\u094d\u0915\u0943\u0924\u092e\u094d"), "sk": (0x041B, "Slovak", ""), "sl": (0x0424, "Slovenian", ""),
    "hr": (0x041A, "", "Hrvatski"), "bs": (0x141A, "", "Bosanski"),
    "sr": (0x281A, "", "\u0421\u0440\u043f\u0441\u043a\u0438"), "sr@latin": (0x241A, "", "Srpski"),
    "sr@ijekavian": (0x1C1A, "", "\u0421\u0440\u043f\u0441\u043a\u0438 (\u0438\u0458\u0435\u043a\u0430\u0432\u0441\u043a\u0438)"),
    "sr@ijekavianlatin": (0x181A, "", "Srpski (ijekavski)"), "sv": (0x041D, "Swedish", ""), "ta": (0x0449, "Tamil", ""),
    "th": (0x041E, "Thai", ""), "tr": (0x041F, "Turkish", ""), "ug": (0x0480, "", "\u0626\u06c7\u064a\u063a\u06c7\u0631\u0686\u06d5"),
    "uk": (0x0422, "Ukrainian", ""), "uz": (0x0443, "Uzbek", "O\u2018zbek"), "vi": (0x042A, "", "Ti\u1ebfng Vi\u1ec7t"),
    "zh_TW": (0x0404, "ChineseTraditional", "\u7e41\u9ad4\u4e2d\u6587"), "zh_CN": (0x0804, "ChineseSimplified", "\u7b80\u4f53\u4e2d\u6587"),
}
# Our widgets and the KDE package that has the same texts: its translation comes before those of other packages
KDE_PACKAGES = {"battery": "powerdevil", "brightness": "powerdevil", "bluetooth": "bluedevil", "network": "plasma-nm", "volume": "plasma-pa",
                "sysstats": "ksystemstats"}
KDE, AI, CORRECTED = "KDE", "AI", "corrected"
ESCAPES = {"n": "\n", "t": "\t", "\\": "\\", '"': '"', "'": "'"}


def unescape(text):
    return re.sub(r"\\(.)", lambda m: ESCAPES.get(m.group(1), m.group(0)), text)


def escape(text):
    return text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t")


def arguments(text, pos):
    """Splits the arguments of a call. `pos` is just after its opening bracket."""
    args, start, depth = [], pos, 0
    while pos < len(text):
        string = STRING.match(text, pos)
        if string:
            pos = string.end()
            continue
        c = text[pos]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                args.append(text[start:pos])
                return args
            depth -= 1
        elif c == "," and depth == 0:
            args.append(text[start:pos])
            start = pos + 1
        pos += 1
    return args


def literal(arg):
    """The text of an argument made of one or more string literals, or None."""
    parts, pos, arg = [], 0, arg.strip()
    while pos < len(arg):
        string = STRING.match(arg, pos)
        if not string:
            return None
        parts.append(unescape(string.group(1) if string.group(1) is not None else string.group(2)))
        pos = string.end()
        while pos < len(arg) and arg[pos] in " \t\r\n+":
            pos += 1
    return "".join(parts) if parts else None


def extract():
    """{(context, text, plural): [places]} in the order of the files."""
    found = {}
    installed = re.search(r"set\(domains([^)]*)\)", (PO / "CMakeLists.txt").read_text(encoding="utf-8")).group(1).split()
    files = sorted(p for p in (ROOT / "src").rglob("*") if p.suffix in (".qml", ".js", ".cpp", ".h"))
    patches = sorted((ROOT / "patches" / "upstream").glob("*.patch"))
    for path in files + patches:
        source = path.read_text(encoding="utf-8", errors="replace")
        if path in patches:
            if '"kfenetre"' not in source:
                continue
            # Only the lines that the patch adds. The others are blanked, to keep the line numbers.
            source = "\n".join(line[1:] if line.startswith("+") else "" for line in source.split("\n"))
        # Blank the comments, but keep the line numbers
        source = COMMENT.sub(lambda m: m.group(1) if m.group(1) else re.sub(r"[^\n]", " ", m.group(0)), source)
        for call in CALL.finditer(source):
            domain, context, plural = CALLS[call.group(1)]
            args = arguments(source, call.end())
            if path in patches and (not domain or literal(args[0]) != "kfenetre"):
                continue  # a text of KDE's own catalog
            if domain and path not in patches:
                name = literal(args[0])
                if name is None:  # a constant
                    value = re.search(r"\b%s\s*[=:]\s*\"([^\"]+)\"" % re.escape(args[0].strip().split(".")[-1]), source)
                    name = value.group(1) if value else args[0].strip()
                if name not in installed:
                    sys.exit("%s: po/CMakeLists.txt does not install the domain %s" % (path.relative_to(ROOT).as_posix(), name))
            args = args[int(domain):]
            texts = [literal(a) for a in args[: 1 + context + plural]]
            place = path.relative_to(ROOT).as_posix()
            if len(texts) < 1 + context + plural or None in texts:
                line = source.count("\n", 0, call.start()) + 1
                sys.exit("%s:%d: the text of %s() is not a plain string" % (place, line, call.group(1)))
            key = (texts[0] if context else None, texts[int(context)], texts[-1] if plural else None)
            places = found.setdefault(key, [])
            if place not in places:
                places.append(place)
    for path, data in metadata():
        for field in ("Name", "Description"):
            if field in data["KPlugin"]:
                found.setdefault(("meta:" + field, data["KPlugin"][field], None), []).append(path.relative_to(ROOT).as_posix())
    for text in SETUP.values():
        found[("setup", text, None)] = ["installer/kfenetre.iss"]
    return found


def metadata():
    """[(path, content)] of the .json files that describe a plugin."""
    files = [(p, json.loads(p.read_text(encoding="utf-8"))) for p in sorted((ROOT / "src").rglob("*.json"))]
    return [(p, data) for p, data in files if isinstance(data, dict) and "KPlugin" in data]


def write_metadata(data, languages):
    """The .json file with the translations of all languages next to the English text."""
    plugin = {}
    for key, value in data["KPlugin"].items():
        if re.match(r"(Name|Description)\[", key):
            continue
        plugin[key] = value
        if key in ("Name", "Description"):
            for language, translations in languages.items():
                text = translations.get(("meta:" + key, value), [""])[0]
                if text:
                    plugin["%s[%s]" % (key, language)] = text
    return json.dumps({**data, "KPlugin": plugin}, indent=4, ensure_ascii=False) + "\n"


def write_session(found, languages):
    """po/session-messages.txt: [language] and key=text lines, read by kfenetre-session with plain Win32 calls (no Qt, no KI18n)."""
    keys = {(c, t): c[len(SESSION):].split(":")[0].strip() for (c, t, _) in found if c and c.startswith(SESSION)}
    out = "# Generated by tools/update-translations.py from po/*/kfenetre.po. Do not edit.\n" \
          "# UTF-8. \\n is a new line, \\\\ a backslash. A text that is missing here is shown in English.\n"
    for language, translations in languages.items():
        lines = ""
        for key, name in keys.items():
            text = translations.get(key, [""])[0]
            if text:
                lines += "%s=%s\n" % (SESSION + name, text.replace("\\", "\\\\").replace("\r", "").replace("\n", "\\n"))
        if lines:
            out += "\n[%s]\n%s" % (language, lines)
    return out


def write_inno(languages):
    """installer/languages.iss: languages of the installer and our own texts in them."""
    out = "; Generated by tools/update-translations.py from po/*/kfenetre.po. Do not edit.\n" \
          "; A language file that this version of Inno Setup does not have is replaced by the English one.\n"
    entries, options, messages = "", "", ""
    for language, (lcid, isl, name) in INNO.items():
        ident = language.replace("@", "_")
        translations = languages.get(language, {})
        if isl in ("", "Default"):
            entries += 'Name: "%s"; MessagesFile: "compiler:Default.isl"\n' % ident
        else:
            entries += "#if FileExists(AddBackslash(CompilerPath) + 'Languages\\%s.isl')\n" % isl
            entries += 'Name: "%s"; MessagesFile: "compiler:Languages\\%s.isl"\n#else\n' % (ident, isl)
            entries += 'Name: "%s"; MessagesFile: "compiler:Default.isl"\n#endif\n' % ident
        # The other files of Inno Setup have the right name and ID themselves, but not if the English file replaces them
        options += "%s.LanguageName=%s\n" % (ident, name) if name else ""
        options += "%s.LanguageID=$%04X\n" % (ident, lcid)
        for key, text in SETUP.items():
            messages += "%s.%s=%s\n" % (ident, key, translations.get(("setup", text), [""])[0] or text)
    return out + "\n[Languages]\n" + entries + "\n[LangOptions]\n" + options + "\n[CustomMessages]\n" + messages


def checksum(strings):
    return hashlib.sha256("\0".join(strings).encode("utf-8")).hexdigest()[:8]


def import_json(folder, found, languages, sources):
    """Adds the AI translations of DIR/<language>.json."""
    for path in sorted(folder.glob("*.json")):
        translations = languages.setdefault(path.stem, {})
        source = sources.setdefault(path.stem, {})
        for item in json.loads(path.read_text(encoding="utf-8-sig")):
            key = (item["context"] or None, item["text"])
            translation = item["translation"].strip()
            if key + (None,) not in found:
                print("%s: unknown text left out: %s" % (path.stem, item["text"]))
                continue
            if item["context"] == "setup":
                # A file name cannot have a colon: "KFenetre: status" becomes "KFenetre \u2013 status"
                translation = re.sub(r"\s*[:\uff1a]\s*", " \u2013 ", translation)
            if not translation or translations.get(key) == [translation]:
                continue
            if any(translations.get(key, [])) and source.get(key) != AI:
                print("%s: kept, it is not from AI (%s): %s" % (path.stem, source.get(key), item["text"]))
                continue
            translations[key], source[key] = [translation], AI


def read_kde(folder, texts):
    """{language: {(context, text): {package: translations}}} of the source archives (.tar.xz) of KDE in a folder."""
    official = {}
    # Most catalogs have none of our texts: look for the English text before reading the whole file
    needles = re.compile("|".join(sorted((re.escape('msgid "%s"' % escape(text)) for text in texts), key=len, reverse=True)))
    archives = sorted(folder.glob("*.tar.xz"))
    if not archives:
        sys.exit("%s has no .tar.xz file" % folder)
    for archive in archives:
        package = re.sub(r"-\d.*", "", archive.name)
        with tarfile.open(archive) as tar:
            for member in tar:
                m = re.search(r"/po/([^/]+)/(?:.*/)?[^/]+\.po$", member.name)
                if not member.isfile() or not m:
                    continue
                content = tar.extractfile(member).read().decode("utf-8", errors="replace")
                if not needles.search(content):
                    continue
                for (context, text), strings in read_po(content)[2].items():
                    if text in texts and all(strings):
                        key = official.setdefault(m.group(1), {}).setdefault((context, text), {})
                        key.setdefault(package, [s.strip() for s in strings])
    return official


def import_kde(folder, found, languages, sources):
    """KDE's own translations come first, except where ours was corrected on purpose."""
    official = read_kde(folder, {text for _, text, _ in found})
    taken = 0
    for language, translations in sorted(languages.items()):
        source = sources.setdefault(language, {})
        for (context, text, plural), places in found.items():
            packages = official.get(language, {}).get((context, text), {})
            ours, key = translations.get((context, text), []), (context, text)
            usable = {n: v for n, v in packages.items() if len(v) == 1 or plural is not None}
            usable = {n: v for n, v in usable.items() if not damage(context, text, plural, v)}
            if not usable:
                continue
            if ours in usable.values():
                source[key] = KDE
                continue
            # The package that our widget is made after, then the others by name
            wanted = [KDE_PACKAGES.get(part) for place in places for part in place.split("/")]
            best = usable[min(usable, key=lambda n: (n not in wanted, n))]
            if any(ours) and source.get(key) == CORRECTED:
                print("%s: corrected, but KDE has another one: %s\n    ours: %s\n    KDE:  %s" % (language, text, ours[0], best[0]))
                continue
            translations[key], source[key] = best, KDE
            taken += 1
    print("%d translations taken from KDE" % taken)


def damage(context, text, plural, strings):
    """What is wrong with a translation, or None."""
    wanted = set(re.findall(r"%\d", text + (plural or "")))
    if any(set(re.findall(r"%\d", s)) - wanted for s in strings) or set(re.findall(r"%\d", strings[-1])) != wanted:
        return "the placeholders differ"
    if any(s != s.strip() or "\ufffd" in s or re.search(r"[\x00-\x09\x0b-\x1f]", s) for s in strings):
        return "spaces at the ends or broken characters"
    # None is fine: KDE's translators leave the shortcut letter out in some languages
    if any(len(re.findall(r"&\w", s)) > len(re.findall(r"&\w", text)) for s in strings):
        return "too many shortcut letters (&)"
    if context == "setup" and any(re.search(r'[\\/:*?"<>|{}%]', s) for s in strings):
        return "a character that a file name cannot have"
    return None


def read_po(content):
    """Header comment, header text, {(context, text): [translations]} and {(context, text): where the translation is from}."""
    comment, header, entries, sources, entry, field = [], "", {}, {}, {}, None

    def finish():
        nonlocal header, entry
        if "msgid" in entry:
            strings = [entry[k] for k in sorted(entry) if k.startswith("msgstr")]
            if entry["msgid"] == "" and "msgctxt" not in entry:
                header = strings[0]
            elif "fuzzy" not in entry:
                key = (entry.get("msgctxt"), entry["msgid"])
                entries[key] = strings
                kind, _, number = entry.get("source", "").partition(" ")
                sources[key] = kind if kind in (KDE, AI) and number == checksum(strings) else CORRECTED
        entry = {}

    for line in content.splitlines():
        line = line.strip()
        if line.startswith("#"):
            if field and field.startswith("msgstr"):
                finish()
                field = None
            if not header and not entries and not line.startswith("#,"):
                comment.append(line)
            if line.startswith("#,") and "fuzzy" in line:
                entry["fuzzy"] = "1"
            if line.startswith("# source: "):
                entry["source"] = line[len("# source: "):]
            continue
        m = re.match(r'(msgctxt|msgid_plural|msgid|msgstr(?:\[\d\])?)?\s*"(.*)"$', line)
        if not m:
            continue
        if m.group(1):
            if m.group(1) in ("msgctxt", "msgid") and field and field.startswith("msgstr"):
                finish()
            field = m.group(1)
            entry[field] = ""
        entry[field] += unescape(m.group(2))
    finish()
    return comment, header, entries, sources


def quote(keyword, text):
    lines = text.splitlines(keepends=True)
    if len(lines) < 2:
        return '%s "%s"\n' % (keyword, escape(text))
    return '%s ""\n' % keyword + "".join('"%s"\n' % escape(line) for line in lines)


def write_po(found, comment, header, translations, sources):
    plurals = re.search(r"nplurals=(\d)", header)
    out = "\n".join(comment) + '\nmsgid ""\n' + quote("msgstr", header)
    for (context, text, plural), places in found.items():
        strings = translations.get((context, text), [])
        out += "\n"
        if any(strings):
            kind = sources.get((context, text), CORRECTED)
            out += "# source: %s\n" % (kind if kind == CORRECTED else kind + " " + checksum(strings))
        out += "".join("#: %s\n" % p for p in places)
        if "%" in text + (plural or ""):
            out += "#, kde-format\n"
        if context is not None:
            out += quote("msgctxt", context)
        out += quote("msgid", text)
        if plural is None:
            out += quote("msgstr", strings[0] if strings else "")
        else:
            out += quote("msgid_plural", plural)
            for i in range(int(plurals.group(1)) if plurals else 2):
                out += quote("msgstr[%d]" % i, strings[i] if i < len(strings) else "")
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="change nothing, fail if something is out of date or damaged")
    parser.add_argument("--import", dest="folder", type=Path, metavar="DIR", help="take AI translations from DIR/<language>.json")
    parser.add_argument("--kde", type=Path, metavar="DIR", help="take KDE's translations from the source archives (.tar.xz) in DIR")
    options = parser.parse_args()
    if options.check and (options.folder or options.kde):
        parser.error("--check changes nothing, so it cannot import")
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    found = extract()
    fields = "Project-Id-Version: kfenetre\nReport-Msgid-Bugs-To: https://github.com/ProtagNeptune/KFenetre/issues\n%s" \
             "MIME-Version: 1.0\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\n"
    comment = ["# Texts of KFenetre, KDE Plasma for Windows.", "# This file is distributed under the same license as KFenetre.",
               "# Generated by tools/update-translations.py."]
    heads, languages, sources = {}, {}, {}
    for path in sorted(PO.glob("*/kfenetre.po")):
        name = path.parent.name
        *heads[name], languages[name], sources[name] = read_po(path.read_text(encoding="utf-8"))
    if options.folder:
        import_json(options.folder, found, languages, sources)
    if options.kde:
        import_kde(options.kde, found, languages, sources)
    outputs = {PO / "kfenetre.pot": write_po(found, comment, fields % "", {}, {})}
    problems, complete = [], []
    for language, translations in sorted(languages.items()):
        old_comment, header = heads.get(language, ([], ""))
        header = header or fields % ("Language: %s\n" % language)
        missing, damaged = [], []
        for context, text, plural in found:
            strings = translations.get((context, text), [])
            if not strings or not all(strings):
                missing.append(text)
            elif damage(context, text, plural, strings):
                damaged.append("%s: %s: %s" % (language, damage(context, text, plural, strings), text))
        if (options.folder or options.kde) and not missing and not damaged and COMPLETE not in header:
            header += COMPLETE
        if COMPLETE in header:
            complete.append(language)
            problems += ["%s: not translated: %s" % (language, text) for text in missing]
        problems += damaged
        outputs[PO / language / "kfenetre.po"] = write_po(found, old_comment or comment, header, translations, sources.get(language, {}))
    languages = dict(sorted(languages.items()))
    for path, data in metadata():
        outputs[path] = write_metadata(data, languages)
    # Inno Setup before 6.3 needs the byte order mark to read the file as UTF-8
    outputs[ROOT / "installer" / "languages.iss"] = "\ufeff" + write_inno(languages)
    outputs[PO / "session-messages.txt"] = write_session(found, languages)
    for path, content in outputs.items():
        if path.exists() and path.read_text(encoding="utf-8") == content:
            continue
        if options.check:
            problems.append("%s is out of date" % path.relative_to(ROOT).as_posix())
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8", newline="\n")
    print("%d texts, %d languages, %d of them complete" % (len(found), len(languages), len(complete)))
    for problem in problems:
        print(problem)
    return 1 if problems and options.check else 0


if __name__ == "__main__":
    sys.exit(main())

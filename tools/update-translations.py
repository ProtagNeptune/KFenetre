#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Updates the translation template and the translations of KFenetre's own texts.

    python tools/update-translations.py           rewrite po/kfenetre.pot and po/<language>/kfenetre.po
    python tools/update-translations.py --check   change nothing, fail if a file is out of date or a text is untranslated

It reads the i18n calls in src/ (QML, JavaScript and C++) and needs nothing but Python. Translations are kept when a text
stays the same. Texts that are gone are dropped. For a new language, create an empty po/<language>/kfenetre.po and run it.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PO = ROOT / "po"
# Name -> arguments before the text: d = domain, c = context, p = plural (two texts)
CALLS = {"i18n" + d + c + p: (bool(d), bool(c), bool(p)) for d in ("", "d") for c in ("", "c") for p in ("", "p")}
CALL = re.compile(r"\b(i18nd?c?p?)\s*\(")
STRING = re.compile(r'"((?:[^"\\\n]|\\.)*)"' + r"|'((?:[^'\\\n]|\\.)*)'")
COMMENT = re.compile(r'("(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\'|`(?:[^`\\]|\\.)*`)|//[^\n]*|/\*.*?\*/', re.S)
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
    files = sorted(p for p in (ROOT / "src").rglob("*") if p.suffix in (".qml", ".js", ".cpp", ".h"))
    for path in files:
        source = path.read_text(encoding="utf-8")
        # Blank the comments, but keep the line numbers
        source = COMMENT.sub(lambda m: m.group(1) if m.group(1) else re.sub(r"[^\n]", " ", m.group(0)), source)
        for call in CALL.finditer(source):
            domain, context, plural = CALLS[call.group(1)]
            args = arguments(source, call.end())[int(domain):]
            texts = [literal(a) for a in args[: 1 + context + plural]]
            place = path.relative_to(ROOT).as_posix()
            if len(texts) < 1 + context + plural or None in texts:
                line = source.count("\n", 0, call.start()) + 1
                sys.exit("%s:%d: the text of %s() is not a plain string" % (place, line, call.group(1)))
            key = (texts[0] if context else None, texts[int(context)], texts[-1] if plural else None)
            places = found.setdefault(key, [])
            if place not in places:
                places.append(place)
    return found


def read_po(path):
    """Header comment, header text and {(context, text): [translations]}."""
    comment, header, entries, entry, field = [], "", {}, {}, None

    def finish():
        nonlocal header, entry
        if "msgid" in entry:
            strings = [entry[k] for k in sorted(entry) if k.startswith("msgstr")]
            if entry["msgid"] == "" and "msgctxt" not in entry:
                header = strings[0]
            elif "fuzzy" not in entry:
                entries[(entry.get("msgctxt"), entry["msgid"])] = strings
        entry = {}

    for line in path.read_text(encoding="utf-8").splitlines() if path.exists() else []:
        line = line.strip()
        if line.startswith("#"):
            if field and field.startswith("msgstr"):
                finish()
                field = None
            if not header and not entries and not line.startswith("#,"):
                comment.append(line)
            if line.startswith("#,") and "fuzzy" in line:
                entry["fuzzy"] = "1"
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
    return comment, header, entries


def quote(keyword, text):
    lines = text.splitlines(keepends=True)
    if len(lines) < 2:
        return '%s "%s"\n' % (keyword, escape(text))
    return '%s ""\n' % keyword + "".join('"%s"\n' % escape(line) for line in lines)


def write_po(found, comment, header, translations):
    plurals = re.search(r"nplurals=(\d)", header)
    out = "\n".join(comment) + '\nmsgid ""\n' + quote("msgstr", header)
    for (context, text, plural), places in found.items():
        out += "\n" + "".join("#: %s\n" % p for p in places)
        if "%" in text + (plural or ""):
            out += "#, kde-format\n"
        if context is not None:
            out += quote("msgctxt", context)
        out += quote("msgid", text)
        strings = translations.get((context, text), [])
        if plural is None:
            out += quote("msgstr", strings[0] if strings else "")
        else:
            out += quote("msgid_plural", plural)
            for i in range(int(plurals.group(1)) if plurals else 2):
                out += quote("msgstr[%d]" % i, strings[i] if i < len(strings) else "")
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="change nothing, fail if something is out of date")
    check = parser.parse_args().check
    found = extract()
    fields = "Project-Id-Version: kfenetre\nReport-Msgid-Bugs-To: https://github.com/ProtagNeptune/KFenetre/issues\n%s" \
             "MIME-Version: 1.0\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\n"
    comment = ["# Texts of KFenetre, KDE Plasma for Windows.", "# This file is distributed under the same license as KFenetre.",
               "# Generated by tools/update-translations.py."]
    outputs = {PO / "kfenetre.pot": write_po(found, comment, fields % "", {})}
    problems = []
    for path in sorted(PO.glob("*/kfenetre.po")):
        language = path.parent.name
        old_comment, header, translations = read_po(path)
        outputs[path] = write_po(found, old_comment or comment, header or fields % ("Language: %s\n" % language), translations)
        for context, text, plural in found:
            strings = translations.get((context, text), [])
            if not strings or not all(strings):
                problems.append("%s: not translated: %s" % (language, text))
                continue
            wanted = set(re.findall(r"%\d", text + (plural or "")))
            if any(set(re.findall(r"%\d", s)) - wanted for s in strings) or set(re.findall(r"%\d", strings[-1])) != wanted:
                problems.append("%s: the placeholders differ: %s" % (language, text))
    for path, content in outputs.items():
        if path.exists() and path.read_text(encoding="utf-8") == content:
            continue
        if check:
            problems.append("%s is out of date" % path.relative_to(ROOT).as_posix())
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8", newline="\n")
    print("%d texts, %d languages" % (len(found), len(outputs) - 1))
    for problem in problems:
        print(problem)
    return 1 if problems and check else 0


if __name__ == "__main__":
    sys.exit(main())

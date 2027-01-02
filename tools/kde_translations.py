#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2027 KFenetre contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Fills gaps in the translations that come with KDE's sources, before they are compiled.

    python tools/kde_translations.py <source folder of a KDE package>

1. KDE marks a translation as outdated ("fuzzy") after any change of the English text and then leaves it out. Sometimes only
   the plural changed, while the text for one thing is still the same. Such a translation is used again.
2. po/kde/<language>/<catalog>.po has translations of KFenetre for texts that KDE has not translated. KDE's own always win.
"""
import re
import sys
from pathlib import Path

ENTRY = re.compile(r"\n[ \t]*\n")
STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def field(block, name, prefix=""):
    """The text of msgid, msgctxt ... in an entry, or None"""
    lines = re.search(rf'^{re.escape(prefix)}{name} ((?:(?:{re.escape(prefix)})?"(?:[^"\\]|\\.)*"[ \t]*\n?)+)', block, re.M)
    return "".join(STRING.findall(lines.group(1))) if lines else None


def strings(block):
    """The translations of an entry: one, or one per plural form"""
    found = [field(block, "msgstr")]
    if found[0] is None:
        found = []
        while (text := field(block, rf"msgstr\[{len(found)}\]")) is not None:
            found.append(text)
    return found


def key(block):
    return field(block, "msgctxt"), field(block, "msgid"), field(block, "msgid_plural")


def is_fuzzy(block):
    return re.search(r"^#,.*\bfuzzy\b", block, re.M) is not None


def parts(text):
    """Placeholders and tags"""
    return set(re.findall(r"%\d+|</?[a-z]+[^<>]*>", text))


def is_sound(block, translations):
    """Every translation is there, and has no placeholder or tag that the English texts do not have"""
    _, text, plural = key(block)
    known = parts(text) | parts(plural or "")
    return all(translations) and all(parts(t) <= known for t in translations)


def refreshed(block):
    """The entry without its fuzzy mark if only the plural changed, otherwise None"""
    context, text, _ = key(block)
    if not is_fuzzy(block) or field(block, "msgid", "#| ") != text or field(block, "msgctxt", "#| ") != context:
        return None
    if not is_sound(block, strings(block)):
        return None
    lines = []
    for line in block.split("\n"):
        if line.startswith("#|"):
            continue
        if line.startswith("#,"):
            flags = [f for f in (f.strip() for f in line[2:].split(",")) if f and f != "fuzzy"]
            if not flags:
                continue
            line = "#, " + ", ".join(flags)
        lines.append(line)
    return "\n".join(lines)


def plural_forms(header):
    m = re.search(r"nplurals\s*=\s*(\d+)", header)
    return int(m.group(1)) if m else 0


def fill(path, extra):
    """Writes the catalog again if something was missing. Returns how many outdated and how many of our own texts it got."""
    content = path.read_text("utf-8")
    blocks = ENTRY.split(content)
    ours = {}
    if extra.is_file():
        added = ENTRY.split(extra.read_text("utf-8"))
        ours = {key(b): strings(b) for b in added[1:] if field(b, "msgid")}
    forms = plural_forms(blocks[0])
    again = own = 0
    for i, block in enumerate(blocks[1:], 1):
        if re.search(r"^#~", block, re.M) or not field(block, "msgid") or (not is_fuzzy(block) and all(strings(block))):
            continue
        new = refreshed(block)
        if new is not None:
            again += 1
        elif (texts := ours.get(key(block))) and is_sound(block, texts) and len(texts) == (forms if key(block)[2] is not None else 1):
            lines = [re.sub(r"\bfuzzy,\s*|,\s*fuzzy\b", "", line) for line in block.split("\n") if not line.startswith("#|")]
            head = "\n".join(lines)
            head = head[:re.search(r"^msgstr", head, re.M).start()]
            names = ["msgstr"] if key(block)[2] is None else [f"msgstr[{n}]" for n in range(forms)]
            new = head + "\n".join(f'{name} "{text}"' for name, text in zip(names, texts))
            own += 1
        else:
            continue
        blocks[i] = new.rstrip("\n") + ("\n" if i == len(blocks) - 1 else "")
    if again or own:
        path.write_text("\n\n".join(blocks), "utf-8", newline="\n")
    return again, own


def main():
    source = Path(sys.argv[1])
    extras = Path(__file__).resolve().parent.parent / "po" / "kde"
    total = [0, 0]
    for path in sorted(source.glob("po/*/*.po")):
        try:
            counts = fill(path, extras / path.parent.name / path.name)
        except (UnicodeDecodeError, AttributeError) as e:
            print(f"{path.parent.name}/{path.name}: left as it is ({e})")
            continue
        total = [a + b for a, b in zip(total, counts)]
    print(f"translations: {total[0]} outdated ones used again, {total[1]} of our own added")


if __name__ == "__main__":
    sys.exit(main())

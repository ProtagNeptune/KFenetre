#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2027 KFenetre contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Gives KDE's programs in a package the version details that Windows shows (Properties > Details, Task Manager).

    python tools/program_versions.py --craft-root C:\\CraftRoot --stage dist\\KFenetre-<version>

KDE's build system adds none. Signed programs and programs that already have details stay as they are.
"""
import argparse
import ctypes
import re
import struct
import sys
from ctypes import wintypes
from pathlib import Path

from third_party import installed_packages

RT_VERSION = 16
NAMES = {  # program: (what it is, product). The others are named after their file.
    "dolphin": ("Dolphin", "Dolphin"),
    "systemsettings": ("System Settings", "KDE Plasma"),
    "plasmashell": ("Plasma", "KDE Plasma"),
    "krunner": ("KRunner", "KDE Plasma"),
    "ksmserver-logout-greeter": ("Plasma Log Out Screen", "KDE Plasma"),
    "kactivitymanagerd": ("KDE Activity Manager", "KDE Plasma"),
    "kcolorschemeeditor": ("KDE Color Scheme Editor", "KDE Plasma"),
    "kioworker": ("KDE File Access", "KDE Frameworks"),
}


def has_resource(data, wanted):
    """Is there a resource of this type? None for a file that is signed or is no program."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        return None
    sections, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    start = pe + 24
    directories = start + (112 if struct.unpack_from("<H", data, start)[0] == 0x20B else 96)
    if struct.unpack_from("<I", data, directories + 4 * 8)[0]:  # the signature
        return None
    address = struct.unpack_from("<I", data, directories + 2 * 8)[0]
    for i in range(sections if address else 0):
        size, place, _, raw = struct.unpack_from("<IIII", data, start + optional + i * 40 + 8)
        if place <= address < place + max(size, 1):
            at = raw + address - place
            named, numbered = struct.unpack_from("<HH", data, at + 12)
            return any(struct.unpack_from("<I", data, at + 16 + j * 8)[0] == wanted for j in range(named + numbered))
    return False


def block(key, value=b"", children=b"", text=False):
    """One entry of a version resource: lengths, name, value and entries below it, each on a multiple of 4 bytes"""
    def padded(b):
        return b + b"\0" * (-len(b) % 4)
    head = padded(b"\0" * 6 + key.encode("utf-16-le") + b"\0\0")
    body = head + (padded(value) if children else value) + children
    return struct.pack("<HHH", len(body), len(value) // 2 if text else len(value), 1 if text or not value else 0) + body[6:]


def version_resource(version, texts):
    numbers = ([int(n) for n in re.findall(r"\d+", version)] + [0] * 4)[:4]
    high, low = numbers[0] << 16 | numbers[1], numbers[2] << 16 | numbers[3]
    fixed = struct.pack("<13I", 0xFEEF04BD, 0x10000, high, low, high, low, 0x3F, 0, 0x40004, 1, 0, 0, 0)
    strings = b""
    for key, text in texts.items():
        strings += b"\0" * (-len(strings) % 4) + block(key, text.encode("utf-16-le") + b"\0\0", text=True)
    table = block("StringFileInfo", children=block("040904B0", children=strings))
    table += b"\0" * (-len(table) % 4)
    return block("VS_VERSION_INFO", fixed, table + block("VarFileInfo", children=block("Translation", struct.pack("<HH", 0x409, 1200))))


def write_resource(path, data):
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.BeginUpdateResourceW.restype = wintypes.HANDLE
    k.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
    k.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_char_p, wintypes.DWORD]
    k.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
    handle = k.BeginUpdateResourceW(str(path), False)
    if not handle:
        raise ctypes.WinError(ctypes.get_last_error())
    written = k.UpdateResourceW(handle, RT_VERSION, 1, 0x409, data, len(data))
    error = ctypes.get_last_error()
    if not k.EndUpdateResourceW(handle, not written) or not written:
        raise ctypes.WinError(error or ctypes.get_last_error())


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--craft-root", required=True)
    p.add_argument("--stage", required=True)
    args = p.parse_args()
    packages, owners = installed_packages(Path(args.craft_root))
    done = 0
    for path in sorted((Path(args.stage) / "runtime" / "bin").glob("*.exe")):
        if path.name.startswith("kfenetre-") or has_resource(path.read_bytes(), RT_VERSION) is not False:
            continue
        owner = owners.get(f"bin/{path.name.lower()}", "")
        version = packages[owner]["version"] if owner else ""
        if not owner.startswith("kde/") or not re.match(r"\d", version):
            continue
        product = "KDE Frameworks" if "/frameworks/" in owner else "KDE Plasma" if "/plasma/" in owner else owner.rsplit("/", 1)[-1]
        description, product = NAMES.get(path.stem.lower(), (path.stem, product))
        write_resource(path, version_resource(version, {
            "Comments": "Built for KFenetre",
            "FileDescription": description,
            "FileVersion": version,
            "OriginalFilename": path.name,
            "ProductName": product,
            "ProductVersion": version,
        }))
        print(f"{path.name}: {description} {version}")
        done += 1
    print(f"version details: {done} programs")


if __name__ == "__main__":
    sys.exit(main())

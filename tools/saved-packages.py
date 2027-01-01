#!/usr/bin/env python3
"""Let Craft use packages saved from an earlier build when KDE's server does not list them.

KDE rebuilds its whole Windows binary cache now and then. For some hours its list (manifest.json) is missing or incomplete, and
the old packages are gone. Craft then compiles everything from source, which takes many hours or fails.

An earlier build leaves every package it downloaded in <craft>/download/cache. This script writes a list for the packages
that KDE's own list lacks, and makes Craft read it. Nothing changes for packages that KDE lists.
The files it takes are also copied to <craft>/saved-packages. The workflow passes them on to branches without saved downloads.

    python saved-packages.py C:\\CraftRoot

Craft compares the options of a package with those in the list. The saved files do not record them, so these entries are marked,
and Craft accepts them if the version is the same. Every saved package was accepted with its options in an earlier build.
"""
import datetime
import hashlib
import json
import re
import shutil
import sys
import urllib.error
import urllib.request
from pathlib import Path

SERVER = "https://files.kde.org/craft/Qt6"
CACHE = "26.12"
ABI = ("windows", "cl", "msvc2026", "x86_64")
BUILD_TYPES = ("RelWithDebInfo", "Release")
# Where KDE built the packages. Craft replaces this path in them.
BUILD_PREFIX = r"C:\Craft\windows-msvc2026_64-cl"
MARK = "savedByKFenetre"


def kde_packages(build_type):
    """The names of the packages in KDE's list. None if there is no list."""
    url = "/".join((SERVER, CACHE, *ABI, build_type, "manifest.json"))
    try:
        request = urllib.request.Request(url, headers={"User-Agent": "KFenetre-build"})
        with urllib.request.urlopen(request, timeout=60) as reply:
            data = json.load(reply)
    except (urllib.error.URLError, TimeoutError, ValueError) as error:
        print(f"KDE has no usable list for {build_type}: {error}")
        return None
    return {package["name"] for packages in data["packages"].values() for package in packages if package["build"]}


def saved_packages(root, listed, manifest_type):
    """Entries for the list in the folder of `manifest_type`. The files stay in the folder of the build type KDE built them with."""
    entries = {}
    for build_type in BUILD_TYPES:
        for file in sorted((root / build_type).rglob("*.7z")):
            name = file.parent.relative_to(root / build_type).as_posix()
            # <package>-<version>-<build number>-<date>-<abi>.7z
            match = re.fullmatch(rf"{re.escape(file.parent.name)}-(.+)-\d+-(\d{{8}}T\d{{6}})-{'-'.join(ABI)}\.7z", file.name)
            if name in listed or not match:
                if not match:
                    print(f"ignored, unknown name: {name}/{file.name}")
                continue
            with file.open("rb") as content:
                checksum = hashlib.file_digest(content, "sha256").hexdigest()
            path = file.relative_to(root / build_type).as_posix()
            entries.setdefault(name, []).append({
                "version": match[1],
                "date": datetime.datetime.strptime(match[2], "%Y%m%dT%H%M%S").strftime("%Y-%m-%d %H:%M:%S.000000+0000"),
                "buildPrefix": BUILD_PREFIX,
                "config": {MARK: "True"},
                "files": {"Binary": {"fileType": "Binary", "checksum": checksum,
                                     "fileName": path if build_type == manifest_type else f"../{build_type}/{path}"}},
            })
    return entries


def replace_once(file, old, new):
    text = file.read_text(encoding="utf-8")
    if new in text:
        return
    if text.count(old) != 1:
        raise SystemExit(f"{file.name} has changed: cannot use the saved packages")
    file.write_text(text.replace(old, new), encoding="utf-8")


def main(craft_root):
    downloads = craft_root / "download" / "cache"
    root = downloads / CACHE / Path(*ABI)
    listed = set()
    for build_type in BUILD_TYPES:
        listed |= kde_packages(build_type) or set()
    # Craft reads the list in the folder of the package's own build type. That is Release for a few, such as LLVM and Doxygen:
    # each list needs all packages, or Craft compiles LLVM for two hours and fills the disk.
    for build_type in BUILD_TYPES:
        entries = saved_packages(root, listed, build_type)
        manifest = root / build_type / "manifest.json"
        if not entries:
            manifest.unlink(missing_ok=True)
            continue
        manifest.parent.mkdir(parents=True, exist_ok=True)
        manifest.write_text(json.dumps({
            "version": 2,
            "date": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S.%f%z"),
            "origin": "KFenetre",
            "packages": {"-".join(ABI): [{"name": name, "build": entries[name]} for name in sorted(entries)]},
        }, indent=1), encoding="utf-8")
    print(f"KDE lists {len(listed)} packages, {len(entries)} others are taken from an earlier build")
    copies = craft_root / "saved-packages"
    shutil.rmtree(copies, ignore_errors=True)
    if not entries:
        return
    for name in entries:
        for build_type in BUILD_TYPES:
            for file in (root / build_type / name).glob("*.7z"):
                copy = copies / file.relative_to(downloads)
                copy.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(file, copy)
    for name in sorted(entries):
        print(f"  {name} {', '.join(build['version'] for build in entries[name])}")
    replace_once(craft_root / "etc" / "CraftSettings.ini", "[Packager]\n", f"[Packager]\nCacheDir = {downloads}\n")
    old = "    def compatible(self, other: collections.OrderedDict, hash=None) -> bool:\n"
    replace_once(craft_root / "craft" / "bin" / "options.py", old, f'{old}        if "{MARK}" in other:\n            return True\n')


if __name__ == "__main__":
    main(Path(sys.argv[1]))

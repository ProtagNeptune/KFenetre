# SPDX-License-Identifier: GPL-2.0-or-later
"""License texts, component list and source archive for a KFenetre package.

  collect  Used by package.ps1 on the staged package. Asks Craft which component each file came from, writes
           runtime/licenses/ (one folder per component, THIRD-PARTY.txt, third-party.json) and checks the result.
  sources  Used for releases. Downloads what third-party.json lists and packs it into tar files below GitHub's size limit.

`collect` has to run with the Python that Craft uses, because it imports Craft. It never changes the Craft installation.
What Craft does not know (license names, components without a license file) is in third-party.json next to this script.
"""
import argparse
import bz2
import concurrent.futures as cf
import datetime
import hashlib
import io
import json
import lzma
import os
import re
import shutil
import sqlite3
import ssl
import stat
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import traceback
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath

HERE = Path(__file__).resolve().parent
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
# Raise this number when the rules for picking license files change: it is part of the cache key
RULES = 1
# GitHub accepts release files smaller than 2 GiB
PART_SIZE = 1900 * 1024 * 1024
USER_AGENT = "Wget/1.21.4"

LICENSE_NAME = re.compile(
    r"^(licen[cs]es?|copying|copyright|copyrights|notice|notices|patents?|unlicense|authors|legal|ftl|gpl|lgpl|agpl|mit|bsd|apache)"
    r"([-._ ].*)?$|^.*[-._](licen[cs]e|copying|copyright)(\.(txt|md|rst|html))?$|^qt_attribution\.json$",
    re.I,
)
NOT_ENOUGH = re.compile(r"^(authors|patents?|legal|qt_attribution\.json)", re.I)
LICENSE_DIR = re.compile(r"(^|/)(licen[cs]es|legal)/", re.I)
# Source code whose name happens to match, and folders with test data
NOT_TEXT = re.compile(r"\.(c|cc|cpp|cxx|h|hh|hpp|py|js|ts|qml|java|cs|go|rs|pl|pm|sh|bat|cmake|in|am|ac|m4|png|svg|jpe?g|ico|po|ts|qm|desktop|docbook|xsl|ui|json|xml|ya?ml|toml|patch|diff)$", re.I)
SKIP_DIR = re.compile(r"(^|/)(tests?|testdata|test_data|autotests?|fuzz(ing)?|corpus|benchmarks?|\.git|\.github)/", re.I)


def log(message):
    print(message, flush=True)


def run(args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, capture_output=True, creationflags=NO_WINDOW, **kwargs).stdout


def git_head(path):
    try:
        return run(["git", "-C", path, "rev-parse", "HEAD"], text=True).strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


# ---- What Craft knows --------------------------------------------------------------------------------------------------
def installed_packages(craft_root):
    """{path: {version, revision}} and {lower case file name: package path} from Craft's own database"""
    db = sqlite3.connect((craft_root / "etc/blueprints/install.db").as_uri() + "?mode=ro", uri=True)
    packages, ids, owners = {}, {}, {}
    for pid, path, version, revision in db.execute("SELECT packageId, packagePath, version, revision FROM packageList"):
        packages[path] = {"version": version or "", "revision": revision or ""}
        ids[pid] = path
    for pid, name in db.execute("SELECT packageId, filename FROM fileList"):
        if pid in ids:
            owners[name.replace("\\", "/").lower()] = ids[pid]
    db.close()
    return packages, owners


class Craft:
    """Reads the recipes through Craft's own classes"""

    def __init__(self, root):
        self.root = root
        os.environ["KDEROOT"] = str(root)
        os.environ["CraftRoot"] = str(root / "craft")
        sys.path.insert(0, str(root / "craft" / "bin"))
        import info  # noqa: E402
        from Blueprints.CraftPackageObject import CraftPackageObject  # noqa: E402

        # On MSVC a few GNU libraries are MinGW builds from KDE's server: their recipe names the finished archive. Note which
        # other recipe has the real source.
        def note(original):
            def wrapper(subinfo, *args, **kwargs):
                name = kwargs.get("packageName") or kwargs.get("packagePath")
                if not name:
                    name = next((a for a in args if isinstance(a, str) and "://" not in a), None)
                subinfo.kf_built_by = name or subinfo.parent.package.path
                return original(subinfo, *args, **kwargs)

            return wrapper

        for name in ("addCachedAutotoolsBuild", "addCachedBuild"):
            if hasattr(info.infoclass, name):
                setattr(info.infoclass, name, note(getattr(info.infoclass, name)))
        self.objects = CraftPackageObject
        self.objects.root()

    def subinfo(self, path, any_recipe=False):
        package = self.objects._allLeaves.get(path) if any_recipe else self.objects.get(path)
        if not package or not package.source or package.isCategory():
            return None
        return package.instance.subinfo

    def dependencies(self, path):
        s = self.subinfo(path)
        return (list(s.runtimeDependencies), list(s.buildDependencies)) if s else ([], [])

    def describe(self, path, version):
        """Where the source of an installed package is"""
        s = self.subinfo(path)
        out = {"webpage": "", "archives": [], "git": None, "patches": [], "recipe": ""}
        if not s:
            return out
        built_by = getattr(s, "kf_built_by", None)
        if built_by:
            out["prebuilt"] = [u for u in as_list(s.target()) if u]
            # gnupg-2.5.24-178-20261208T095816-windows-mingw-x86_64.7z
            name = out["prebuilt"][0].rsplit("/", 1)[-1] if out["prebuilt"] else ""
            m = re.match(r".*?-(\d.*?)-\d+-\d{8}T\d+-", name)
            version = m.group(1) if m else ""
            out["version"] = version
            s = self.subinfo(built_by, any_recipe=True) or s
            if getattr(s, "kf_built_by", None):
                return out
        targets = {**s.svnTargets, **s.targets}
        target = next((v for v in (version, re.sub(r"-\d+$", "", version)) if v in targets), None)
        if target is None:
            target = s.buildTarget
            out["note"] = f"version {version} is installed, but the recipe now has {target}"
        out["webpage"] = s.webpage or ""
        out["recipe"] = str(Path(s.parent.package.source))
        if s.targets.get(target):
            urls = [u for u in as_list(s.targets[target]) if u]
            names = as_list(s.archiveNames.get(target)) or [u.rsplit("/", 1)[-1] for u in urls]
            digests, algorithm = digest(s.targetDigests.get(target))
            digest_urls, url_algorithm = digest(s.targetDigestUrls.get(target))
            for i, url in enumerate(urls):
                a = {"url": url, "file": names[i] if i < len(names) else url.rsplit("/", 1)[-1]}
                if i < len(digests):
                    a["digest"], a["algorithm"] = digests[i], algorithm or "sha1"
                elif i < len(digest_urls):
                    a["digestUrl"] = digest_urls[i]
                    a["algorithm"] = url_algorithm or digest_urls[i].rsplit(".", 1)[-1].lower()
                out["archives"].append(a)
        elif s.svnTargets.get(target):
            url, branch, tag = (s.svnTargets[target].replace("[git]", "").split("|") + ["", ""])[:3]
            out["git"] = {"url": url, "ref": tag or branch, "submodules": bool(s.options.fetch.checkoutSubmodules)}
        base = Path(out["recipe"]).parent
        for name, _depth in s.patchToApply.get(target, []) if isinstance(s.patchToApply.get(target), list) else as_list(s.patchToApply.get(target)):
            if name:
                out["patches"].append(str(base / name))
        return out


def as_list(value):
    if value is None:
        return []
    return list(value) if isinstance(value, list) else [value]


def digest(value):
    """Craft accepts 'x', ['x'], ('x', algorithm) and (['x'], algorithm)"""
    algorithm = None
    if isinstance(value, tuple):
        value, algorithm = value[0], value[1].name.lower()
    return as_list(value), algorithm


# ---- Sources ------------------------------------------------------------------------------------------------------------
_tls = None


def open_url(url, timeout=30, headers=None):
    global _tls
    if _tls is None:
        _tls = ssl.create_default_context()
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": USER_AGENT, **(headers or {})}), timeout=timeout, context=_tls)


def download(url, dest, deadline=None):
    for attempt in range(3):
        try:
            with open_url(url) as r, open(dest, "wb") as f:
                while block := r.read(1 << 20):
                    f.write(block)
                    if deadline and time.monotonic() > deadline:
                        raise TimeoutError("time limit reached")
                expected, kind = r.headers.get("Content-Length"), r.headers.get_content_type()
            if kind == "text/html" and not dest.name.endswith((".html", ".htm")):
                raise OSError("the server sent a web page instead of the file")
            if expected and int(expected) != os.path.getsize(dest):
                raise OSError("incomplete download")
            return
        except TimeoutError:
            raise
        except OSError as e:
            if attempt == 2 or getattr(e, "code", 0) in (403, 404, 410):
                raise OSError(f"{url}: {e}") from e
            time.sleep(2 + 3 * attempt)


def check_digest(archive, path):
    wanted, algorithm = archive.get("digest"), archive.get("algorithm", "sha256")
    if not wanted and archive.get("digestUrl"):
        with open_url(archive["digestUrl"]) as r:
            m = re.search(r"\b([0-9a-fA-F]{32,128})\b", r.read(65536).decode("utf-8", "replace"))
        wanted = m.group(1) if m else ""
        algorithm = {32: "md5", 40: "sha1", 64: "sha256", 128: "sha512"}.get(len(wanted), algorithm)
    if not wanted:
        return False
    with open(path, "rb") as f:
        actual = hashlib.file_digest(f, algorithm).hexdigest()
    if actual.lower() != wanted.lower():
        raise OSError(f"{path.name}: {algorithm} is {actual}, expected {wanted}")
    return True


class RemoteFile(io.RawIOBase):
    """A file on a web server, read in parts."""

    def __init__(self, url):
        with open_url(url, headers={"Range": "bytes=0-0"}) as r:
            if r.status != 206:
                raise OSError(f"{url}: the server does not send parts of files")
            self.url, self.size = r.geturl(), int(r.headers["Content-Range"].rpartition("/")[2])
        self.position = 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.position

    def seek(self, offset, whence=os.SEEK_SET):
        self.position = offset + {os.SEEK_SET: 0, os.SEEK_CUR: self.position, os.SEEK_END: self.size}[whence]
        return self.position

    def readinto(self, buffer):
        end = min(self.position + len(buffer), self.size)
        if end <= self.position:
            return 0
        with open_url(self.url, headers={"Range": f"bytes={self.position}-{end - 1}"}) as r:
            data = r.read()
        if r.status != 206 or len(data) != end - self.position:
            raise OSError("the server sent the wrong part of the file")
        buffer[:len(data)] = data
        self.position = end
        return len(data)


class PreviousRelease:
    """The source archives of the latest release of this repository. They help when the server of a project is down."""

    def __init__(self):
        self.repository = os.environ.get("GITHUB_REPOSITORY", "")
        self.lock = threading.Lock()
        self.files = None

    def find(self):
        files = {}
        if self.repository:
            token = os.environ.get("GH_TOKEN")
            with open_url(f"https://api.github.com/repos/{self.repository}/releases/latest",
                          headers={"Authorization": f"Bearer {token}"} if token else None) as r:
                release = json.load(r)
            for asset in release["assets"]:
                if re.fullmatch(r".*-sources(-\d+of\d+)?\.tar", asset["name"]):
                    remote = RemoteFile(asset["browser_download_url"])
                    with tarfile.open(fileobj=io.BufferedReader(remote, 1 << 14), mode="r:") as t:
                        for m in t:
                            if m.isfile() and "/components/" in m.name:
                                files.setdefault(PurePosixPath(m.name).name, []).append((remote.url, m.offset_data, m.size))
        return files

    def fetch(self, archive, dest):
        """Returns False when the release does not have this exact file."""
        with self.lock:
            if self.files is None:
                self.files = {}
                self.files = self.find()
        for url, offset, size in self.files.get(Path(archive["file"]).name, []):
            with open_url(url, headers={"Range": f"bytes={offset}-{offset + size - 1}"}) as r, open(dest, "wb") as f:
                if r.status != 206:
                    continue
                shutil.copyfileobj(r, f, 1 << 20)
            try:
                # the checksum of our own build, or the one in the recipe
                if sha256(dest) == archive["sha256"] if archive.get("sha256") else check_digest(archive, dest):
                    return True
            except OSError:
                pass
        return False


previous_release = PreviousRelease()


def fetch_archive(archive, dest, mirrors, deadline=None):
    """Download and verify. Mirrors and our latest release are only used when there is a checksum to compare with."""
    urls = [archive["url"]]
    if archive.get("digest"):
        name = re.split(r"[-_]v?\d", archive["file"], maxsplit=1)[0].lower()
        urls += [m.format(name=name, file=archive["file"]) for m in mirrors]
    errors = []
    for url in urls:
        try:
            download(url, dest, deadline)
            check_digest(archive, dest)
            return
        except TimeoutError:
            raise
        except OSError as e:
            errors.append(str(e))
    if archive.get("digest") or archive.get("sha256"):
        try:
            if previous_release.fetch(archive, dest):
                log(f"{archive['file']}: taken from the latest release, because of {errors[0]}")
                return
            errors.append("the latest release does not have this file")
        except (OSError, ValueError, KeyError, tarfile.TarError) as e:
            errors.append(f"latest release: {e}")
    raise OSError("; ".join(errors))


def git_archive(source, dest, name, deadline=None):
    """Tar file of one commit of a git repository. Returns the commit."""

    def limit(seconds):
        return max(5, min(seconds, deadline - time.monotonic())) if deadline else seconds

    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        work = Path(tmp) / name
        run(["git", "init", "-q", work])
        run(["git", "-C", work, "config", "core.longpaths", "true"])
        run(["git", "-C", work, "config", "core.autocrlf", "false"])
        ref = source["ref"] or "HEAD"
        try:
            run(["git", "-C", work, "fetch", "-q", "--depth", "1", source["url"], ref], timeout=limit(600))
            commit = run(["git", "-C", work, "rev-parse", "FETCH_HEAD"], text=True).strip()
        except subprocess.CalledProcessError:
            # some servers only give out branches and tags
            run(["git", "-C", work, "fetch", "-q", "--tags", source["url"], "+refs/heads/*:refs/remotes/o/*"], timeout=limit(1800))
            commit = run(["git", "-C", work, "rev-parse", f"{ref}^{{commit}}"], text=True).strip()
        if not source.get("submodules"):
            run(["git", "-C", work, "archive", "--format=tar", f"--prefix={name}/", "-o", dest, commit])
        else:
            run(["git", "-C", work, "remote", "add", "origin", source["url"]])
            run(["git", "-C", work, "checkout", "-q", commit])
            run(["git", "-C", work, "submodule", "-q", "update", "--init", "--recursive", "--depth", "1"], timeout=limit(1800))
            with tarfile.open(dest, "w") as t:
                t.add(work, arcname=name, filter=lambda m: None if PurePosixPath(m.name).name == ".git" else m)
    return commit


def is_license(name):
    if SKIP_DIR.search(name):
        return False
    base = name.rsplit("/", 1)[-1]
    if base.lower() == "qt_attribution.json":
        return True
    if NOT_TEXT.search(base):
        return False
    return bool(LICENSE_NAME.match(base) or LICENSE_DIR.search(name))


COMMENT = re.compile(rb"/\*.*?\*/|<!--.*?-->", re.S)


def license_files(path, extra=(), headers=()):
    """[(name, bytes)] of the license and copyright files in a source archive.

    extra: more file names that hold the license. headers: names of source files that have it in a comment at the top."""
    found = []
    names = {n.lower() for n in (*extra, *headers)}

    def wanted(name):
        return name.rsplit("/", 1)[-1].lower() in names or is_license(name)
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            for i in z.infolist():
                if not i.is_dir() and i.file_size < 2_000_000 and wanted(i.filename):
                    found.append((i.filename, z.read(i)))
    else:
        links = {}
        with tarfile.open(path, "r|*") as t:
            for m in t:
                if not wanted(m.name):
                    continue
                if m.isfile() and m.size < 2_000_000:
                    found.append((m.name, t.extractfile(m).read()))
                elif m.issym():
                    links[m.name] = os.path.normpath(f"{PurePosixPath(m.name).parent}/{m.linkname}").replace("\\", "/")
        have = dict(found)
        found += [(n, have[target]) for n, target in links.items() if target in have]
    for i, (name, data) in enumerate(found):
        if name.rsplit("/", 1)[-1].lower() in {h.lower() for h in headers}:
            m = next((m for m in COMMENT.finditer(data[:20000]) if re.search(rb"copyright|public domain", m.group(), re.I)), None)
            found[i] = (name + ".license.txt", m.group() + b"\n" if m else b"")
    # drop the folder that nearly every archive starts with
    tops = {n.lstrip("./").split("/", 1)[0] for n, _ in found}
    out, seen = [], set()
    for name, data in sorted(found):
        name = name.lstrip("./") if name.startswith("./") else name
        if len(tops) == 1 and "/" in name:
            name = name.split("/", 1)[1]
        key = (name.rsplit("/", 1)[-1].lower(), hashlib.sha256(data).digest())
        if data.strip() and key not in seen:
            seen.add(key)
            out.append((name, data))
    return out


def safe_relative(name):
    parts = [re.sub(r'[<>:"|?*\x00-\x1f]', "_", p).rstrip(". ") for p in name.replace("\\", "/").split("/")]
    parts = [p for p in parts if p and p not in (".", "..")]
    rel = "/".join(parts)
    # Windows still has programs with a 260 character limit
    if len(rel) > 100:
        rel = f"{hashlib.sha256(rel.encode()).hexdigest()[:8]}-{parts[-1][-80:]}"
    return rel


class LicenseStore:
    """License files per component and version, kept in Craft's download folder, which CI saves between runs"""

    def __init__(self, craft_root, mirrors, deadline):
        self.mirrors = mirrors
        self.root = craft_root / "download" / "kfenetre-licenses"
        self.archives = craft_root / "download" / "archives"
        self.deadline = deadline

    def folder(self, path, c):
        key = json.dumps([RULES, c["archives"], c["git"], c["licenseFiles"], c["headers"]], sort_keys=True)
        return self.root / f"{path.replace('/', '_')}-{hashlib.sha256(key.encode()).hexdigest()[:16]}"

    def get(self, path, c):
        folder = self.folder(path, c)
        if (folder / "source.json").is_file():
            return folder, json.loads((folder / "source.json").read_text("utf-8"))
        if self.deadline and time.monotonic() > self.deadline:
            raise TimeoutError("time limit reached")
        facts, files, rules = {"sha256": {}, "commit": ""}, [], (c["licenseFiles"], c["headers"])
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
            for a in c["archives"]:
                local = self.archives / path / a["file"]
                if not local.is_file():
                    local = Path(tmp) / a["file"]
                    fetch_archive(a, local, self.mirrors, self.deadline)
                else:
                    check_digest(a, local)
                facts["sha256"][a["file"]] = sha256(local)
                files += license_files(local, *rules)
            if c["git"]:
                local = Path(tmp) / "source.tar"
                facts["commit"] = git_archive(c["git"], local, "source", self.deadline)
                files += license_files(local, *rules)
        partial = folder.with_name(folder.name + ".part")
        shutil.rmtree(partial, ignore_errors=True)
        for name, data in files:
            dest = partial / "files" / safe_relative(name)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
        (partial / "files").mkdir(parents=True, exist_ok=True)
        (partial / "source.json").write_text(json.dumps(facts), "utf-8")
        partial.rename(folder)
        return folder, facts


# ---- collect ------------------------------------------------------------------------------------------------------------
def is_program(path):
    if path.suffix.lower() not in (".exe", ".dll", ".pyd", ".sys", ".ocx"):
        return False
    with open(path, "rb") as f:
        return f.read(2) == b"MZ"


def own_files(build_dir, craft_root):
    """Files that KFenetre's own CMake projects installed into the Craft folder"""
    own, root = set(), str(craft_root).replace("\\", "/").lower().rstrip("/") + "/"
    for manifest in Path(build_dir).glob("*/install_manifest.txt"):
        for line in manifest.read_text("utf-8", "replace").splitlines():
            line = line.strip().replace("\\", "/").lower()
            if line.startswith(root):
                own.add(line[len(root):])
    return own


def collect(args):
    config = json.loads(Path(args.config).read_text("utf-8"))
    craft_root, stage = Path(args.craft_root).resolve(), Path(args.stage).resolve()
    runtime, licenses = stage / "runtime", stage / "runtime" / "licenses"
    problems = []
    start = time.monotonic()
    packages, owners = installed_packages(craft_root)
    own = own_files(args.build_dir, craft_root) if args.build_dir else set()
    own_pattern = re.compile(config["own"], re.I)

    # 1. Which component does each file come from?
    shipped, unknown = {}, []
    for folder, dirs, names in os.walk(runtime):
        if Path(folder) == runtime and "licenses" in dirs:
            dirs.remove("licenses")
        for name in names:
            path = Path(folder) / name
            rel = path.relative_to(runtime).as_posix()
            # our files first: Craft may also know a file that we replaced
            if rel.lower() in own or own_pattern.search(rel):
                continue
            owner = owners.get(rel.lower())
            if owner:
                entry = shipped.setdefault(owner, {"files": 0, "programs": []})
                entry["files"] += 1
                if is_program(path):
                    entry["programs"].append(rel)
            elif is_program(path):
                problems.append(f"unknown program file: runtime/{rel} (no Craft component installed it, and it is not ours)")
            else:
                unknown.append(rel)

    # 2. Libraries that can be inside those files without a file of their own (static libraries, headers)
    craft = Craft(craft_root)
    ignored = re.compile(config["notShipped"], re.I)
    linked, queue, done = {}, [(p, p) for p in shipped], set()
    while queue:
        path, user = queue.pop()
        if path in done:
            continue
        done.add(path)
        try:
            at_run_time, at_build_time = craft.dependencies(path)
        except Exception as e:
            problems.append(f"{path}: Craft cannot read the recipe: {e}")
            continue
        for dep in at_run_time + (at_build_time if path in shipped else []):
            package = craft.objects.get(dep)
            dep = package.path if package else dep
            if dep not in packages or ignored.search(dep):
                continue
            if dep not in shipped:
                linked.setdefault(dep, user)
            queue.append((dep, path))
    log(f"licenses: {len(shipped)} components with files in the package, {len(linked)} more that may be linked into them")

    # 3. Source addresses
    components = {}
    for path in sorted({**shipped, **linked}):
        c = {"name": path.rsplit("/", 1)[-1], "version": packages[path]["version"], "revision": packages[path]["revision"]}
        try:
            c.update(craft.describe(path, c["version"]))
        except Exception as e:
            c.update({"webpage": "", "archives": [], "git": None, "patches": [], "recipe": ""})
            problems.append(f"{path}: Craft cannot tell where the source is: {e}")
        c.update({"files": shipped.get(path, {}).get("files", 0), "programs": shipped.get(path, {}).get("programs", [])})
        if path in linked:
            c["neededBy"] = linked[path]
        known = config["components"].get(path) or next((v for k, v in config["families"].items() if path.startswith(k)), None)
        known = {"license": known} if isinstance(known, str) else (known or {})
        for key in ("archives", "git", "webpage"):
            if key in known:
                c[key] = known[key]
        c["license"], c["remark"] = known.get("license", ""), known.get("remark", "")
        c["licenseFiles"], c["headers"] = known.get("licenseFiles", []), known.get("headers", [])
        c["notice"], c["textFiles"], c["noSource"] = known.get("notice", ""), known.get("textFiles", []), known.get("noSource", False)
        # a recipe that only copies files (compiler runtime) has no version of its own
        if c.get("note") and not known.get("noSource") and "archives" not in known:
            problems.append(f"{path}: {c['note']}")
        if not c["license"]:
            problems.append(f"{path}: no license is recorded for it in tools/third-party.json")
        elif re.search(config["forbidden"], c["license"], re.I):
            problems.append(f"{path}: its license ({c['license']}) does not allow this package to be given out")
        if not c["archives"] and not c["git"] and not c["noSource"]:
            problems.append(f"{path}: no source address")
        components[path] = c
    names = [c["name"] for c in components.values()]
    for path, c in components.items():
        c["folder"] = c["name"] if names.count(c["name"]) == 1 else path.replace("/", "-")

    # 4. License texts
    shutil.rmtree(licenses, ignore_errors=True)
    licenses.mkdir(parents=True)
    store = LicenseStore(craft_root, config["mirrors"], start + args.time_limit if args.time_limit else None)

    def texts(item):
        path, c = item
        count = 0
        dest = licenses / c["folder"]
        if c["archives"] or c["git"]:
            folder, facts = store.get(path, c)
            for a in c["archives"]:
                a["sha256"] = facts["sha256"].get(a["file"], "")
            if c["git"]:
                c["git"]["commit"] = facts["commit"]
            shutil.copytree(folder / "files", dest, dirs_exist_ok=True)
            # a list of authors alone is not a license
            count = sum(not NOT_ENOUGH.match(name) for _, _, names in os.walk(dest) for name in names)
        dest.mkdir(parents=True, exist_ok=True)
        for name in c["textFiles"]:
            shutil.copyfile(HERE.parent / name, dest / Path(name).name)
            count += 1
        if c["notice"]:
            (dest / "KFenetre-NOTICE.txt").write_text(c["notice"] + "\n", "utf-8")
            count += 1
        return count

    with cf.ThreadPoolExecutor(args.jobs) as pool:
        waiting = {pool.submit(texts, item): item[0] for item in components.items()}
        for future in cf.as_completed(waiting):
            path = waiting[future]
            try:
                if not future.result():
                    problems.append(f"{path}: no license text found in its source")
            except Exception as e:
                problems.append(f"{path}: license texts not collected: {str(e) or type(e).__name__}")
    for path, c in components.items():
        folder = licenses / c["folder"]
        if folder.is_dir() and not any(folder.iterdir()):
            folder.rmdir()

    # 5. Lists
    record = {
        "package": args.version,
        "created": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "kfenetre": {"url": config["repository"], "commit": git_head(HERE.parent)},
        "craft": {"url": config["craft"], "commit": git_head(craft_root / "craft")},
        "blueprints": {"url": config["blueprints"], "commit": git_head(craft_root / "etc/blueprints/locations/craft-blueprints-kde")},
        "components": components,
    }
    for key in ("craft", "blueprints"):
        if not record[key]["commit"]:
            problems.append(f"the commit of {record[key]['url']} is not known")
    # The full record has local paths, which the sources command needs. The published one has none.
    if args.record:
        Path(args.record).write_text(json.dumps(record, indent=1), "utf-8")
    roots = [str(craft_root / "etc/blueprints/locations"), str(craft_root / "craft")]
    public = json.loads(json.dumps(record))
    for c in public["components"].values():
        c["recipe"] = short(c["recipe"], roots)
        c["patches"] = [short(p, roots) for p in c["patches"]]
        for key in ("notice", "textFiles", "licenseFiles", "headers", "noSource"):
            c.pop(key)
    (licenses / "third-party.json").write_text(json.dumps(public, indent=1), "utf-8")
    write_list(licenses / "THIRD-PARTY.txt", public, config)

    log(f"licenses: {sum(len(f) for _, _, f in os.walk(licenses))} files in {time.monotonic() - start:.0f} s")
    if unknown:
        log(f"licenses: {len(unknown)} data files belong to no component (generated files are normal here):")
        folders = {}
        for rel in unknown:
            folders.setdefault("/".join(rel.split("/")[:4]), []).append(rel)
        for folder, files in sorted(folders.items())[:40]:
            log(f"  {files[0] if len(files) == 1 else f'{folder} ({len(files)} files)'}")
    return report(problems, args)


def short(path, roots):
    for root in roots:
        if path.lower().startswith(root.lower()):
            return path[len(root):].strip("\\/").replace("\\", "/")
    return Path(path).name


def write_list(path, record, config):
    lines = [
        "Third-party software in KFenetre",
        "",
        "Each component keeps its own license. The texts are in the folder named after the component.",
        "Some components have files under other licenses too; their source shows which.",
        "",
        f"Package {record['package']}, KFenetre commit {record['kfenetre']['commit'] or 'unknown'} ({record['kfenetre']['url']})",
        f"Built with KDE Craft {record['craft']['commit'] or 'unknown'} ({record['craft']['url']})",
        f"and its recipes {record['blueprints']['commit'] or 'unknown'} ({record['blueprints']['url']}).",
        "The recipes and patches used are listed in third-party.json.",
    ]
    for p, c in sorted(record["components"].items(), key=lambda i: i[1]["name"].lower()):
        lines += ["", f"{c['name']} {c['version']}".rstrip(), f"  License: {c['license'] or 'see its folder'}"]
        if c["remark"]:
            lines.append(f"  Note: {c['remark']}")
        for a in c["archives"]:
            lines.append(f"  Source: {a['url']}")
            if a.get("sha256"):
                lines.append(f"  SHA-256: {a['sha256']}")
        if c["git"]:
            lines.append(f"  Source: {c['git']['url']} commit {c['git'].get('commit') or c['git']['ref']}")
        if c["patches"]:
            lines.append(f"  Patches from Craft: {len(c['patches'])}")
        if not c["files"]:
            lines.append(f"  No file of its own here; {c.get('neededBy', '')} uses it and may contain parts of it.")
    path.write_text("\n".join(lines) + "\n", "utf-8")


def report(problems, args):
    if not problems:
        log("licenses: every program file has a known component, a recorded license and a license text")
        return 0
    failing = args.check == "fail"
    log(f"licenses: {len(problems)} problem(s) found")
    for p in sorted(problems):
        log(f"  - {p}")
    title = f"{len(problems)} license problem(s) in the package"
    log(f"::{'error' if failing else 'warning'} title={title}::" + "%0A".join(p.replace("%", "%25") for p in sorted(problems)[:40]))
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(f"## {title}\n\n" + "".join(f"- {p}\n" for p in sorted(problems)))
    return 1 if failing else 0


# ---- sources ------------------------------------------------------------------------------------------------------------
def sources(args):
    record = json.loads(Path(args.record).read_text("utf-8"))
    config = json.loads(Path(args.config).read_text("utf-8"))
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    work = out / "work"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    problems, craft_root = [], Path(args.craft_root).resolve()

    def fetch(item):
        path, c = item
        folder = work / "components" / c["folder"]
        folder.mkdir(parents=True)
        for a in c["archives"]:
            dest = folder / Path(a["file"]).name
            local = craft_root / "download/archives" / path / a["file"]
            if local.is_file():
                shutil.copyfile(local, dest)
            else:
                fetch_archive(a, dest, config["mirrors"])
            if a.get("sha256"):
                if sha256(dest) != a["sha256"]:
                    raise OSError(f"{a['file']} changed on the server since the package was built")
            else:
                check_digest(a, dest)
        if c["git"]:
            # the exact commit of the build, not where a branch points now
            source = {**c["git"], "ref": c["git"].get("commit") or c["git"]["ref"]}
            c["git"]["commit"] = git_archive(source, folder / f"{c['name']}-{source['ref'][:12]}.tar", c["name"])
        for p in map(Path, c["patches"]):
            target = folder / "craft-patches" / p.name.lstrip(".")
            target.parent.mkdir(exist_ok=True)
            shutil.copytree(p, target, dirs_exist_ok=True) if p.is_dir() else shutil.copyfile(p, target)
        if c["recipe"]:
            shutil.copyfile(c["recipe"], folder / "craft-recipe.py")

    with cf.ThreadPoolExecutor(args.jobs) as pool:
        waiting = {pool.submit(fetch, i): i[0] for i in record["components"].items() if i[1]["archives"] or i[1]["git"]}
        for future in cf.as_completed(waiting):
            try:
                future.result()
            except Exception as e:
                problems.append(f"{waiting[future]}: {str(e) or type(e).__name__}")
    for path, c in record["components"].items():
        if not c["archives"] and not c["git"] and not c["noSource"]:
            problems.append(f"{path}: no source address")
    for name, folder in (("kfenetre", HERE.parent), ("craft", craft_root / "craft"),
                         ("blueprints", craft_root / "etc/blueprints/locations/craft-blueprints-kde")):
        try:
            commit = record[name]["commit"]
            run(["git", "-C", folder, "archive", "--format=tar.gz", f"--prefix={name}/", "-o", work / f"{name}-{commit[:12]}.tar.gz", commit])
        except (OSError, subprocess.CalledProcessError) as e:
            problems.append(f"{name}: no archive of commit {record[name]['commit'] or 'unknown'}: {e}")
    if problems:
        log(f"sources: {len(problems)} problem(s), no archive was made")
        for p in sorted(problems):
            log(f"  - {p}")
        log("::error title=The source archive is incomplete::" + "%0A".join(p.replace("%", "%25") for p in sorted(problems)[:40]))
        return 1

    for c in record["components"].values():
        c["recipe"], c["patches"] = bool(c["recipe"]) and "craft-recipe.py", [Path(p).name for p in c["patches"]]
        for key in ("notice", "textFiles", "licenseFiles", "headers", "noSource"):
            c.pop(key)
    (work / "third-party.json").write_text(json.dumps(record, indent=1), "utf-8")
    (work / "README.txt").write_text(README.format(version=record["package"]), "utf-8")
    files = sorted((p for p in work.rglob("*") if p.is_file()), key=lambda p: (p.parent != work, p))
    parts, size = [[]], 0
    for f in files:
        length = f.stat().st_size + 2048
        if parts[-1] and size + length > args.part_size:
            parts.append([])
            size = 0
        parts[-1].append(f)
        size += length
    sums = []
    for i, part in enumerate(parts, 1):
        suffix = f"-{i}of{len(parts)}" if len(parts) > 1 else ""
        name = f"KFenetre-{record['package']}-sources{suffix}.tar"
        with tarfile.open(out / name, "w") as t:
            for f in part:
                t.add(f, arcname=f"KFenetre-{record['package']}-sources/{f.relative_to(work).as_posix()}")
        if (out / name).stat().st_size >= 2**31:
            log(f"::error::{name} is too large for a GitHub release")
            return 1
        sums.append(f"{sha256(out / name)}  {name}")
        log(f"sources: {name}, {(out / name).stat().st_size / 1048576:.0f} MB, {len(part)} files")
    (out / f"KFenetre-{record['package']}-sources.sha256").write_text("\n".join(sums) + "\n", "utf-8")
    shutil.rmtree(work, ignore_errors=True)
    return 0


README = """Source code for the KFenetre {version} package

kfenetre-*.tar.gz    KFenetre itself: programs, patches (patches/upstream), build scripts and installer
craft-*.tar.gz       KDE Craft, the build tool
blueprints-*.tar.gz  Craft's recipes, before KFenetre's changes (kfenetre: craft/blueprints)
components/          one folder per component: the original source, Craft's patches and the recipe
third-party.json     versions, addresses and checksums

To build: read docs/building.md in kfenetre-*.tar.gz. tools/ci-build.ps1 does the same as our build server.
If there are several tar files, unpack them all into the same place.
"""


def main():
    global USER_AGENT
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    c = sub.add_parser("collect")
    c.add_argument("--stage", required=True)
    c.add_argument("--build-dir", default="", help="folder with KFenetre's own CMake build folders")
    c.add_argument("--version", default="")
    c.add_argument("--check", choices=("warn", "fail"), default="warn")
    c.add_argument("--time-limit", type=int, default=0, help="start no new download after this many seconds")
    s = sub.add_parser("sources")
    s.add_argument("--out", required=True)
    s.add_argument("--part-size", type=int, default=PART_SIZE)
    for q in (c, s):
        q.add_argument("--craft-root", required=True)
        q.add_argument("--record", default="", help="component list with local paths, written by collect and read by sources")
        q.add_argument("--config", default=str(HERE / "third-party.json"))
        q.add_argument("--jobs", type=int, default=8)
        q.add_argument("--user-agent", default=USER_AGENT)
    args = p.parse_args()
    USER_AGENT = args.user_agent
    # Craft reads sys.argv
    sys.argv = [sys.argv[0]]
    return collect(args) if args.command == "collect" else sources(args)


if __name__ == "__main__":
    sys.exit(main())

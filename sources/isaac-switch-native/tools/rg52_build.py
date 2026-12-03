#!/usr/bin/env python3
"""Automatic dArkOS / AISLPC RG52 Mini build of the native Isaac port.

Give it your own copy of the game and it does everything else: it verifies the
executable, downloads the tools it is missing (Python packages, Zig, Git and
GNU patch, the upstream sources, Lua 5.3.3, the arm64 Debian libraries),
rebuilds the game, and lays out the finished PortMaster folder.

    build-rg52.cmd --game "D:\\SteamLibrary\\steamapps\\common\\The Binding of Isaac Rebirth"

or, with a Python 3.12-3.14 that has pip:

    python tools/rg52_build.py --game "<game folder>"

What it needs from you: the game folder and, inside it, the *unpacked* Windows
PE image `isaac-ng.exe.unpacked.exe` of a version listed in host/versions/
(today v1.9.7.20).  Every address the build patches is tied to that exact
image; another one is refused with a message.  See BUILDING.md section 2.

This program contains no game code, no game data and no copy-protection
removal; whether and how you produce that image from your own copy is your
decision under the law that applies to you.

Exit codes: 0 done, 1 build failed, 2 bad input or environment.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
HERE = REPO / "host"

# ---- pinned downloads ------------------------------------------------------------
#
# Versions match what the project is tested with.  Every archive is checked
# against its SHA-256 before it is unpacked.

PYTHON = {
    "version": "3.13.18",
    "url": "https://github.com/astral-sh/python-build-standalone/releases/download/"
           "20261201/cpython-3.13.18%2B20261201-x86_64-pc-windows-msvc-install_only.tar.gz",
    "sha256": "f8d22ea1ca7274e0f48910911c0082b5b0562b1dd254d1aafa56887a2b4eee10",
    "size": 48616498,
}

ZIG = {
    "version": "0.17.1",
    "url": "https://ziglang.org/download/0.17.1/zig-x86_64-windows-0.17.1.zip",
    "sha256": "b03f477a1943673e02aca0f570e8030dffd536ce1f45cbc4d3326ec31159562e",
    "size": 100343666,
}

GIT = {
    "version": "2.56.1.2",
    "url": "https://github.com/git-for-windows/git/releases/download/"
           "v2.56.1.windows.2/PortableGit-2.56.1.2-64-bit.7z.exe",
    "sha256": "61c3b2828a05e801c8b0f70abfd6df3d8af8c25dfd117d96aadb28f6f326f391",
    "size": 69576064,
}

LUA = {
    "url": "https://www.lua.org/ftp/lua-5.3.3.tar.gz",
    "sha256": "5113c06884f7de453ce57702abaac1d618307f33f6789fa870e87a59d772aca2",
}

UPSTREAM = {
    "url": "https://github.com/xreamm1/the-browsing-of-isaac",
    "commit": "22be498c60aad2f8abcf010cd408422385fb58a3",
}

KHRPLATFORM = {
    "url": "https://raw.githubusercontent.com/KhronosGroup/EGL-Registry/main/api/KHR/khrplatform.h",
    "sha256": "7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83",
}

# Exactly what host/build_all.py and its stages import.  pypcode publishes a
# wheel per CPython version (no abi3), hence the pinned interpreter above.
PIP = [
    "pypcode==4.0.1",
    "capstone==5.0.9",
    "pefile==2024.8.26",
    "psutil==7.2.2",
    "brotli==1.2.1",
    "zopfli==0.4.3",
    "pillow==13.0.0",
]

# OpenAL is not guaranteed on dArkOS; the target's library and its DT_NEEDED
# closure travel with the port.
LIBS = [
    ("libopenal.so.1", "libopenal.so.*"),
    ("libsndio.so.7.0", "libsndio.so.*.*"),
    ("libbsd.so.0", "libbsd.so.0.*"),
    ("libmd.so.0", "libmd.so.0.*"),
]

MIN_TOOLS_DISK = 3 * 1024 ** 3
MIN_WORK_DISK = 6 * 1024 ** 3


class BuildError(Exception):
    pass


class InputError(BuildError):
    """The game folder or the executable is not what this builder can use."""


# ---- small helpers ---------------------------------------------------------------

def log(text: str = "") -> None:
    print(text, flush=True)


def step(text: str) -> None:
    log()
    log("== " + text)


def human(n: int) -> str:
    for unit in ("B", "KiB", "MiB", "GiB"):
        if n < 1024 or unit == "GiB":
            return "%.1f %s" % (n, unit) if unit != "B" else "%d B" % n
        n /= 1024.0
    return "%d B" % n


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def remove_tree(path: Path) -> None:
    """rmtree that also removes read-only files (a git checkout's pack files)."""
    if not path.exists():
        return

    def onerror(func, p, _exc):
        try:
            os.chmod(p, 0o700)
            func(p)
        except OSError:
            pass

    if path.is_dir() and not path.is_symlink():
        shutil.rmtree(path, onerror=onerror)
    else:
        try:
            os.chmod(path, 0o700)
        except OSError:
            pass
        path.unlink()


def run(cmd, cwd: Path | None = None, env: dict | None = None,
        capture: bool = False) -> str:
    shown = " ".join('"%s"' % c if " " in str(c) else str(c) for c in cmd)
    log("  $ " + shown)
    kwargs = dict(cwd=str(cwd) if cwd else None, env=env)
    if capture:
        p = subprocess.run([str(c) for c in cmd], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, **kwargs)
        if p.returncode:
            raise BuildError("%s failed (exit %d):\n%s" % (cmd[0], p.returncode, p.stdout[-4000:]))
        return p.stdout.strip()
    p = subprocess.run([str(c) for c in cmd], **kwargs)
    if p.returncode:
        raise BuildError("%s failed with exit code %d" % (cmd[0], p.returncode))
    return ""


def download(url: str, dest: Path, sha256: str, size: int = 0) -> Path:
    """Fetch url to dest, resuming nothing but retrying twice, and verify the hash."""
    if dest.is_file() and sha256_file(dest) == sha256.lower():
        log("  using cached %s" % dest.name)
        return dest
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_name(dest.name + ".part")
    last = None
    for attempt in range(1, 4):
        try:
            log("  downloading %s%s" % (url.split("/")[-1],
                                        " (%.0f MiB)" % (size / 1024 ** 2) if size else ""))
            req = urllib.request.Request(url, headers={"User-Agent": "rg52-build/1"})
            with urllib.request.urlopen(req, timeout=60) as r, open(part, "wb") as f:
                total = int(r.headers.get("Content-Length") or 0)
                done = 0
                shown = 0.0
                while True:
                    chunk = r.read(1024 * 256)
                    if not chunk:
                        break
                    f.write(chunk)
                    done += len(chunk)
                    now = time.monotonic()
                    if now - shown > 2.0:
                        shown = now
                        if total:
                            log("    %5.1f%%  %s / %s" % (100.0 * done / total, human(done), human(total)))
                        else:
                            log("    %s" % human(done))
            got = sha256_file(part)
            if got != sha256.lower():
                raise BuildError("%s has the wrong SHA-256 (got %s, expected %s)"
                                 % (dest.name, got, sha256.lower()))
            os.replace(part, dest)
            return dest
        except (urllib.error.URLError, OSError, BuildError) as e:
            last = e
            log("  download failed (attempt %d of 3): %s" % (attempt, e))
            if part.exists():
                part.unlink()
            time.sleep(2 * attempt)
    raise BuildError("could not download %s: %s" % (url, last))


def find_exe(root: Path, name: str) -> Path | None:
    for p in root.rglob(name):
        if p.is_file():
            return p
    return None


def extract_tar_gz(archive: Path, dest: Path) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r:gz") as tf:
        members = []
        for m in tf.getmembers():
            rel = Path(m.name)
            if rel.is_absolute() or ".." in rel.parts:
                continue
            members.append(m)
        if hasattr(tarfile, "data_filter"):
            tf.extractall(dest, members=members, filter="data")
        else:  # Python 3.11 and older
            tf.extractall(dest, members=members)


def extract_zip(archive: Path, dest: Path) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as zf:
        for info in zf.infolist():
            rel = Path(info.filename)
            if rel.is_absolute() or ".." in rel.parts:
                continue
            zf.extract(info, dest)


def replace_dir(src: Path, dst: Path) -> None:
    remove_tree(dst)
    shutil.move(str(src), str(dst))


# ---- input -----------------------------------------------------------------------

def steam_libraries() -> list[Path]:
    """Steam's own library list, so the game folder can be found without help."""
    roots: list[Path] = []
    if os.name == "nt":
        try:
            import winreg
            for hive, key in ((winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam"),
                              (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam")):
                try:
                    with winreg.OpenKey(hive, key) as k:
                        name = "SteamPath" if hive == winreg.HKEY_CURRENT_USER else "InstallPath"
                        roots.append(Path(winreg.QueryValueEx(k, name)[0]))
                except OSError:
                    pass
        except ImportError:
            pass
    for var in ("ProgramFiles(x86)", "ProgramFiles"):
        base = os.environ.get(var)
        if base:
            roots.append(Path(base) / "Steam")
    libs: list[Path] = []
    for root in roots:
        libs.append(root)
        vdf = root / "steamapps" / "libraryfolders.vdf"
        if not vdf.is_file():
            continue
        text = vdf.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'"path"\s+"([^"]+)"', text):
            libs.append(Path(m.group(1).replace("\\\\", "\\")))
    unique: list[Path] = []
    for lib in libs:
        try:
            resolved = lib.resolve()
        except OSError:
            continue
        if resolved not in unique:
            unique.append(resolved)
    return unique


def find_game(explicit: Path | None) -> Path:
    if explicit:
        return explicit
    env = os.environ.get("ISAAC_GAME")
    if env:
        return Path(env)
    name = "The Binding of Isaac Rebirth"
    found: list[Path] = []
    for lib in steam_libraries():
        cand = lib / "steamapps" / "common" / name
        if cand.is_dir():
            found.append(cand)
    for cand in found:
        if (cand / "resources" / "packed").is_dir():
            return cand
    if found:
        return found[0]
    raise InputError(
        "'The Binding of Isaac Rebirth' was not found in any Steam library.\n"
        "Pass the folder explicitly:\n"
        "  build-rg52.cmd --game \"D:\\SteamLibrary\\steamapps\\common\\The Binding of Isaac Rebirth\"")


def supported_versions() -> dict[str, dict]:
    out = {}
    for vj in sorted((HERE / "versions").glob("*/version.json")):
        try:
            data = json.loads(vj.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if data.get("supported") is False:
            continue
        out[data.get("version", vj.parent.name)] = data
    return out


def resolve_exe(game: Path, explicit: Path | None) -> Path:
    candidates = []
    if explicit:
        candidates.append(explicit)
    candidates += [
        game / "isaac-ng.exe.unpacked.exe",
        game.parent / "isaac-ng.exe.unpacked.exe",
    ]
    for c in candidates:
        if c.is_file():
            return c
    raise InputError(
        "missing isaac-ng.exe.unpacked.exe next to the game's files (%s).\n"
        "This builder reads the game's executable as a plain Windows PE image; "
        "the packed Steam executable is not it.  See BUILDING.md section 2 for "
        "the input the pipeline expects." % game)


def check_game(game: Path) -> None:
    packed = game / "resources" / "packed"
    if not game.is_dir():
        raise InputError("the game folder was not found: %s" % game)
    if not packed.is_dir():
        raise InputError("%s does not look like the game's folder: resources/packed "
                         "is missing.  Point --game at the folder that holds resources/."
                         % game)
    for name in ("afterbirth.a", "afterbirthp.a", "repentance.a"):
        if not (packed / name).is_file():
            raise InputError("%s is incomplete: resources/packed/%s is missing." % (game, name))
    # Steam writes this on the first launch; upstream's bundle step wants it.
    marker = game / "savedatapath.txt"
    if not marker.is_file():
        try:
            marker.write_text("Documents/My Games/Binding of Isaac Repentance+\n",
                              encoding="utf-8", newline="\n")
        except OSError as e:
            raise InputError("cannot create %s (%s); make the game folder writable."
                             % (marker, e.strerror))


def check_exe(exe: Path) -> dict:
    digest = sha256_file(exe).upper()
    versions = supported_versions()
    for name, data in versions.items():
        pe = data.get("pe", {})
        if pe.get("sha256", "").upper() == digest:
            size = pe.get("size")
            if size and exe.stat().st_size != int(size):
                raise InputError("%s has the right hash but %d bytes instead of %d."
                                 % (exe.name, exe.stat().st_size, int(size)))
            return data
    known = ", ".join("v%s (%s)" % (n, d.get("pe", {}).get("sha256", "?")[:12])
                      for n, d in versions.items())
    raise InputError(
        "this executable is not the image the build needs.\n\n"
        "  file   : %s\n  sha256 : %s\n\n"
        "Supported versions here: %s.\n"
        "Every address, function entry and hook is tied to the exact PE image; "
        "the game's packed Steam executable and other versions cannot be used.  "
        "See BUILDING.md section 2 for the input the pipeline expects."
        % (exe, digest, known or "none"))


def check_disk(paths: dict[str, Path], need: dict[str, int]) -> None:
    for label, path in paths.items():
        probe = path if path.exists() else path.parent
        while not probe.exists() and probe.parent != probe:
            probe = probe.parent
        try:
            free = shutil.disk_usage(probe).free
        except OSError:
            continue
        if free < need[label]:
            raise BuildError("not enough disk for %s at %s: %.1f GiB free, about %.0f GiB needed."
                             % (label, path, free / 1024 ** 3, need[label] / 1024 ** 3))


# ---- provisioning ----------------------------------------------------------------

def provision_pylibs(py: Path, tools: Path, refresh: bool) -> Path:
    target = tools / "pylibs"
    marker = target / ".pins"
    want = "\n".join(PIP) + "\n"
    if not refresh and marker.is_file() and marker.read_text(encoding="utf-8") == want:
        return target
    step("installing the Python packages (%d)" % len(PIP))
    if target.exists():
        remove_tree(target)
    target.mkdir(parents=True)
    try:
        run([py, "-m", "pip", "--version"], capture=True)
    except BuildError:
        log("  pip is missing from this Python; bootstrapping it")
        run([py, "-m", "ensurepip", "--upgrade"])
    run([py, "-m", "pip", "install", "--disable-pip-version-check", "--no-input",
         "--no-warn-script-location", "--upgrade", "--target", target, *PIP])
    env = os.environ.copy()
    env["PYTHONPATH"] = str(target)
    run([py, "-c", "import pypcode, capstone, pefile, psutil, brotli, zopfli, PIL"], env=env)
    marker.write_text(want, encoding="utf-8")
    return target


def zig_version(zig: Path) -> str:
    try:
        return run([zig, "version"], capture=True)
    except (BuildError, OSError):
        return ""


def provision_zig(tools: Path, refresh: bool) -> Path:
    zig = tools / "zig" / "zig.exe"
    if not refresh and zig.is_file() and zig_version(zig).startswith(ZIG["version"]):
        return zig
    step("fetching Zig %s" % ZIG["version"])
    archive = download(ZIG["url"], tools / "cache" / ("zig-%s.zip" % ZIG["version"]),
                       ZIG["sha256"], ZIG["size"])
    tmp = tools / "zig.tmp"
    remove_tree(tmp)
    extract_zip(archive, tmp)
    found = find_exe(tmp, "zig.exe")
    if not found:
        raise BuildError("zig.exe is not in the downloaded archive")
    replace_dir(found.parent, tools / "zig")
    remove_tree(tmp)
    if not zig_version(zig).startswith(ZIG["version"]):
        raise BuildError("the downloaded Zig does not report version %s" % ZIG["version"])
    return zig


def provision_git(tools: Path, refresh: bool, system: bool) -> tuple[Path, Path, Path | None]:
    """Return (git.exe, patch.exe, directory to put on PATH or None)."""
    if system:
        git = shutil.which("git")
        patch = shutil.which("patch")
        if git and patch:
            log("  using the Git and GNU patch already on PATH")
            return Path(git), Path(patch), None
        log("  the system Git/patch pair is incomplete; using the portable one")
    git = tools / "git" / "cmd" / "git.exe"
    patch = tools / "git" / "usr" / "bin" / "patch.exe"
    if not refresh and git.is_file() and patch.is_file():
        return git, patch, tools / "git" / "cmd"
    step("fetching PortableGit %s (git + GNU patch)" % GIT["version"])
    sfx = download(GIT["url"], tools / "cache" / ("PortableGit-%s.7z.exe" % GIT["version"]),
                   GIT["sha256"], GIT["size"])
    tmp = tools / "git.tmp"
    remove_tree(tmp)
    tmp.mkdir(parents=True)
    # The portable Git is a 7-Zip self-extractor; -y answers yes, -o is the target.
    run([sfx, "-y", "-o" + str(tmp)])
    found = find_exe(tmp / "cmd", "git.exe") if (tmp / "cmd").is_dir() else None
    if found is None:
        found = find_exe(tmp, "git.exe")
    if found is None or found.parent.name != "cmd":
        raise BuildError("git.exe is not in the downloaded PortableGit (the layout is unexpected)")
    root = found.parent.parent  # <root>\cmd\git.exe
    replace_dir(root, tools / "git")
    remove_tree(tmp)
    if not patch.is_file():
        patch = find_exe(tools / "git", "patch.exe") or patch
    if not patch.is_file():
        raise BuildError("PortableGit did not contain usr/bin/patch.exe")
    return git, patch, tools / "git" / "cmd"


def provision_upstream(git: Path, tools: Path, refresh: bool, explicit: Path | None = None) -> Path:
    up = (explicit or (tools / "upstream")).resolve()
    if explicit and not (up / ".git").is_dir():
        raise BuildError("--upstream %s is not a git checkout of commit %s"
                         % (up, UPSTREAM["commit"][:12]))
    if refresh and not explicit:
        remove_tree(up)
    if (up / ".git").is_dir():
        head = run([git, "-C", up, "rev-parse", "HEAD"], capture=True)
        if not head.lower().startswith(UPSTREAM["commit"]):
            raise BuildError("%s is a different upstream checkout (%s); run with --refresh "
                             "to replace it." % (up, head[:12]))
        return up
    step("fetching the upstream sources (commit %s)" % UPSTREAM["commit"][:12])
    remove_tree(up)
    up.mkdir(parents=True)
    # core.autocrlf=false: the patches were made against LF files, exactly as
    # the Linux/Docker build sees them.
    run([git, "-c", "core.autocrlf=false", "-C", up, "init", "-q"])
    run([git, "-c", "core.autocrlf=false", "-C", up, "fetch", "-q", "--depth", "1",
         UPSTREAM["url"], UPSTREAM["commit"]])
    run([git, "-c", "core.autocrlf=false", "-C", up, "checkout", "-q", "FETCH_HEAD"])
    head = run([git, "-C", up, "rev-parse", "HEAD"], capture=True)
    if not head.lower().startswith(UPSTREAM["commit"]):
        raise BuildError("the upstream checkout is at %s, expected %s"
                         % (head, UPSTREAM["commit"]))
    return up


def provision_lua(tools: Path, upstream: Path) -> None:
    if (upstream / "tools" / "lua-5.3.3" / "src" / "lua.h").is_file():
        return
    step("fetching Lua 5.3.3")
    archive = download(LUA["url"], tools / "cache" / "lua-5.3.3.tar.gz", LUA["sha256"])
    (upstream / "tools").mkdir(parents=True, exist_ok=True)
    extract_tar_gz(archive, upstream / "tools")
    if not (upstream / "tools" / "lua-5.3.3" / "src" / "lua.h").is_file():
        raise BuildError("lua-5.3.3.tar.gz did not unpack as expected")


def provision_sysroot(py: Path, tools: Path, refresh: bool) -> Path:
    root = tools / "sysroot-arm64"
    sysroot = root / "sysroot"
    if refresh:
        remove_tree(root)
    if not (sysroot / "usr" / "lib" / "aarch64-linux-gnu" / "libSDL2.so").is_file():
        step("fetching the arm64 headers and libraries from Debian")
        run([py, REPO / "tools" / "fetch_arm64_libs.py", "--out", root])
    khr = sysroot / "usr" / "include" / "KHR" / "khrplatform.h"
    if not khr.is_file():
        step("fetching khrplatform.h")
        khr.parent.mkdir(parents=True, exist_ok=True)
        download(KHRPLATFORM["url"], khr, KHRPLATFORM["sha256"])
    if not (sysroot / "usr" / "lib" / "aarch64-linux-gnu" / "libSDL2.so").is_file():
        raise BuildError("the arm64 sysroot is incomplete: no libSDL2.so")
    return sysroot


def provision_zigcc(zig: Path, refresh: bool) -> Path:
    exe = REPO / "tools" / "bin" / "zigcc.exe"
    if exe.is_file() and not refresh:
        return exe
    step("building the zigcc driver")
    exe.parent.mkdir(parents=True, exist_ok=True)
    run([zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-o", exe,
         REPO / "tools" / "zigcc.c"])
    if not exe.is_file():
        raise BuildError("zig did not produce tools/bin/zigcc.exe")
    return exe


# ---- build and packaging ---------------------------------------------------------

def build_env(py: Path, tools: Path, pylibs: Path, git_dir: Path | None,
              zig: Path, zigcc: Path, sysroot: Path) -> dict:
    env = os.environ.copy()
    parts = []
    if git_dir:
        parts.append(str(git_dir))
        parts.append(str(git_dir.parent / "usr" / "bin"))
    if env.get("PATH"):
        parts.append(env["PATH"])
    env["PATH"] = os.pathsep.join(parts)
    env["PYTHONPATH"] = str(pylibs) + (os.pathsep + env["PYTHONPATH"] if env.get("PYTHONPATH") else "")
    env["CC"] = str(zigcc)
    env["ZIG"] = str(zig)
    env["ZIG_TARGET"] = "aarch64-linux-gnu"
    env["ISAAC_DARKOS_ARCH"] = "-mcpu=cortex_a53+crc"
    env["ISAAC_DARKOS_SYSROOT"] = str(sysroot)
    env["ZIG_GLOBAL_CACHE_DIR"] = str(tools / "zig-cache")
    env["ZIG_LOCAL_CACHE_DIR"] = str(tools / "zig-cache-local")
    return env


def run_pipeline(py: Path, game: Path, exe: Path, work: Path, upstream: Path,
                 jobs: int, check_only: bool, env: dict) -> None:
    cmd = [py, HERE / "build_all.py", "--profile", "darkos", "--exe", exe,
           "--game", game, "--work", work, "--upstream-src", upstream]
    if jobs:
        cmd += ["--jobs", str(jobs)]
    if check_only:
        cmd += ["--check-only"]
    step("running the pipeline (the first build takes 30-45 minutes)")
    run(cmd, env=env)


def pick_lib(libdir: Path, pattern: str) -> Path:
    picked = sorted((p for p in libdir.glob(pattern)
                     if p.is_file() and p.stat().st_size > 4096),
                    key=lambda p: p.name)
    if not picked:
        raise BuildError("missing %s in %s" % (pattern, libdir))
    return picked[0]


def assemble_dist(sd: Path, dist: Path, sysroot: Path, make_zip: bool) -> Path:
    port = sd / "ports" / "isaac-repentance"
    elf = port / "isaac.aarch64"
    launcher = sd / "ports" / "IsaacRepentance.sh"
    for need in (elf, launcher, port / "isaac.segs.bin",
                 port / "guest" / "resources" / "packed" / "afterbirth.a"):
        if not need.is_file():
            raise BuildError("the build is incomplete: %s is missing" % need)
    with open(elf, "rb") as f:
        if f.read(4) != b"\x7fELF":
            raise BuildError("%s is not an ELF file" % elf)

    step("adding the OpenAL runtime libraries")
    libs = port / "libs.aarch64"
    libs.mkdir(parents=True, exist_ok=True)
    libdir = sysroot / "usr" / "lib" / "aarch64-linux-gnu"
    for name, pattern in LIBS:
        src = pick_lib(libdir, pattern)
        shutil.copy2(src, libs / name)
        log("  %s  <- %s" % (name, src.name))

    step("assembling %s" % dist)
    remove_tree(dist)
    shutil.copytree(sd, dist)

    launcher = dist / "ports" / "IsaacRepentance.sh"
    data = launcher.read_bytes()
    if b"\r\n" in data:
        launcher.write_bytes(data.replace(b"\r\n", b"\n"))

    sums = []
    for p in sorted(dist.rglob("*")):
        if not p.is_file() or p.name == "SHA256SUMS.txt":
            continue
        rel = p.relative_to(dist).as_posix()
        sums.append("%s  %s" % (sha256_file(p), rel))
    (dist / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n",
                                         encoding="utf-8", newline="\n")

    if make_zip:
        step("writing %s.zip" % dist.name)
        archive = shutil.make_archive(str(dist), "zip", root_dir=dist.parent, base_dir=dist.name)
        log("  %s (%s)" % (archive, human(Path(archive).stat().st_size)))
    return dist


def report(dist: Path, elf: Path) -> None:
    log()
    log("Done.")
    log("  binary : %s (%s, sha256 %s)" % (elf, human(elf.stat().st_size), sha256_file(elf)))
    log("  card   : %s" % dist)
    log()
    log("Copy the contents of that folder to the root of the SD card (the folder that")
    log("holds ports/): /roms on dArkOS, or /roms2 for a second card.  Then, on the")
    log("device, check the copy with:")
    log("  cd /roms && sha256sum -c SHA256SUMS.txt")
    log("Start the port from EmulationStation -> Ports -> Isaac Repentance+.")


# ---- main ------------------------------------------------------------------------

def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="Build the dArkOS RG52 Mini Isaac port from your own game copy.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="Everything except the game is downloaded into --tools on the first run.")
    ap.add_argument("--game", type=Path, help="the game folder (default: find it in Steam's libraries)")
    ap.add_argument("--exe", type=Path, help="the unpacked PE image (default: <game>\\isaac-ng.exe.unpacked.exe)")
    ap.add_argument("--tools", type=Path, default=REPO / ".tools",
                    help="where downloads and tools live (default: %(default)s)")
    ap.add_argument("--upstream", type=Path,
                    help="an existing checkout of the pinned upstream commit (default: <tools>\\upstream)")
    ap.add_argument("--work", type=Path, default=REPO.parent / "isaac-build",
                    help="the build's work folder (default: %(default)s)")
    ap.add_argument("--dist", type=Path, default=REPO / "dist_darkos_rg52mini",
                    help="the finished card folder (default: %(default)s)")
    ap.add_argument("--jobs", type=int, help="parallel jobs (default: as memory allows)")
    ap.add_argument("--check-only", action="store_true", help="check the input and stop")
    ap.add_argument("--clean", action="store_true", help="delete the work folder and dist first")
    ap.add_argument("--refresh", action="store_true", help="re-download and re-clone the tools")
    ap.add_argument("--system-git", action="store_true", help="use git and patch from PATH")
    ap.add_argument("--zip", action="store_true", help="also write <dist>.zip")
    args = ap.parse_args(argv)

    if sys.version_info[:2] not in ((3, 12), (3, 13), (3, 14)):
        log("error: this needs Python 3.12-3.14 (pypcode 4.0.1 publishes a")
        log("       wheel per version).  Run build-rg52.cmd, which fetches one.")
        return 2
    if os.name != "nt":
        log("error: this autopilot is for Windows.  On Linux/Docker use tools/build_darkos.sh.")
        return 2

    try:
        game = find_game(args.game).resolve()
        check_game(game)
        exe = resolve_exe(game, args.exe)
        data = check_exe(exe)
        log("Game v%s; executable, game folder and layout are fine." % data.get("version", "?"))

        tools = args.tools.resolve()
        work = args.work.resolve()
        dist = args.dist.resolve()
        check_disk({"tools": tools, "work": work, "dist": dist},
                   {"tools": MIN_TOOLS_DISK, "work": MIN_WORK_DISK, "dist": 2 * 1024 ** 3})

        if args.clean and not args.check_only:
            step("cleaning the previous build")
            remove_tree(work)
            remove_tree(dist)

        tools.mkdir(parents=True, exist_ok=True)
        py = Path(sys.executable)
        pylibs = provision_pylibs(py, tools, args.refresh)
        zig = provision_zig(tools, args.refresh)
        git, patch, git_dir = provision_git(tools, args.refresh, args.system_git)
        upstream = provision_upstream(git, tools, args.refresh, args.upstream)
        provision_lua(tools, upstream)
        sysroot = provision_sysroot(py, tools, args.refresh)
        zigcc = provision_zigcc(zig, args.refresh)

        env = build_env(py, tools, pylibs, git_dir, zig, zigcc, sysroot)
        env["PATH"] = str(git.parent) + os.pathsep + env["PATH"]
        run_pipeline(py, game, exe, work, upstream, args.jobs, args.check_only, env)

        if args.check_only:
            log()
            log("Checks passed; nothing was built.")
            return 0

        sd = work / "out" / "sd-card"
        dist = assemble_dist(sd, dist, sysroot, args.zip)
        report(dist, dist / "ports" / "isaac-repentance" / "isaac.aarch64")
        return 0
    except InputError as e:
        log()
        log("error: %s" % e)
        return 2
    except BuildError as e:
        log()
        log("error: %s" % e)
        return 1
    except KeyboardInterrupt:
        log()
        log("Stopped. Run the same command again to carry on from the last stage.")
        return 130


if __name__ == "__main__":
    sys.exit(main())

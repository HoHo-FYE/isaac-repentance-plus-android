#!/usr/bin/env python3
"""Fetch the aarch64 (arm64) runtime and development libraries the darkos
profile links against, straight from Debian bookworm's archive.

Docker is not needed: a .deb is an ar archive holding data.tar.{xz,gz}, which
this script unpacks into <out>/sysroot. The result is a plain directory:

    sysroot/usr/include/...                      headers
    sysroot/usr/lib/aarch64-linux-gnu/*.so*      libraries

Point build_native.py at it with --cc zigcc and

    --host-flags "-I<sysroot>/usr/include/SDL2 -I<sysroot>/usr/include"
    --ld-flags   "-L<sysroot>/usr/lib/aarch64-linux-gnu -Wl,-rpath-link,<...>"

Usage: fetch_arm64_libs.py [--out DIR] [--dist bookworm]
"""
from __future__ import annotations

import argparse
import io
import lzma
import os
import pathlib
import subprocess
import sys
import tarfile
import urllib.request

MIRROR = "https://deb.debian.org/debian"

# The libraries the host links (-lSDL2 -lEGL -lGLESv2 -lopenal -lz -lm) and
# the headers native_window_sdl.c and native_gl.c include.
PACKAGES = [
    "libsdl2-2.0-0",
    "libsdl2-dev",
    "libegl1",
    "libegl-dev",
    "libgles2",
    "libgles-dev",
    "libglvnd0",
    "libglvnd-dev",
    "libopenal1",
    "libopenal-dev",
    # Debian's libopenal.so.1 has an unconditional DT_NEEDED on libsndio, so a
    # card that only ships libopenal.so.1 still needs this one file at load time.
    "libsndio7.0",
    # ...and libsndio itself is linked against libbsd.
    "libbsd0",
    # ...and libbsd against libmd.
    "libmd0",
    "zlib1g",
    "zlib1g-dev",
]


def get(url: str) -> bytes:
    print("  %s" % url)
    with urllib.request.urlopen(url, timeout=120) as r:
        return r.read()


def packages_index(dist: str) -> dict[str, tuple[str, str]]:
    """name -> (filename, size) for main/binary-arm64."""
    url = "%s/dists/%s/main/binary-arm64/Packages.xz" % (MIRROR, dist)
    raw = get(url)
    text = lzma.decompress(raw).decode("utf-8", "replace")
    out = {}
    for block in text.split("\n\n"):
        fields = {}
        for line in block.splitlines():
            if ": " in line and not line.startswith(" "):
                k, v = line.split(": ", 1)
                fields[k] = v
        if "Package" in fields and "Filename" in fields:
            out[fields["Package"]] = (fields["Filename"], fields.get("Size", "?"))
    return out


def unpack_deb(blob: bytes, dest: pathlib.Path) -> int:
    """An ar archive: !<arch>\\n, then 60-byte headers. Unpack data.tar.*"""
    assert blob[:8] == b"!<arch>\n", "not an ar archive"
    pos, data, count = 8, None, 0
    while pos + 60 <= len(blob):
        hdr = blob[pos:pos + 60]
        name = hdr[:16].decode().strip().rstrip("/")
        size = int(hdr[48:58].decode().strip())
        body = blob[pos + 60:pos + 60 + size]
        if name.startswith("data.tar"):
            data = body
        pos += 60 + size + (size & 1)
    if data is None:
        raise SystemExit("no data.tar in the .deb")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as tf:
        for m in tf.getmembers():
            rel = pathlib.PurePosixPath(m.name)
            if not m.isfile() or rel.is_absolute() or ".." in rel.parts:
                continue
            dst = dest.joinpath(*rel.parts)
            dst.parent.mkdir(parents=True, exist_ok=True)
            f = tf.extractfile(m)
            if f is not None:
                dst.write_bytes(f.read())
                count += 1
        # The .so symlinks (libSDL2.so -> libSDL2-2.0.so.0) matter for -lSDL2.
        for m in tf.getmembers():
            if m.issym():
                rel = pathlib.PurePosixPath(m.name)
                if rel.is_absolute() or ".." in rel.parts:
                    continue
                dst = dest.joinpath(*rel.parts)
                dst.parent.mkdir(parents=True, exist_ok=True)
                if dst.exists() or dst.is_symlink():
                    continue
                try:
                    dst.symlink_to(m.linkname)
                    count += 1
                except OSError:
                    # Windows without the privilege: copy the target file instead.
                    target = dest.joinpath(*pathlib.PurePosixPath(m.name).parent.joinpath(m.linkname).parts)
                    if target.is_file():
                        dst.write_bytes(target.read_bytes())
                        count += 1
        # Debian's zlib -dev symlink is absolute (/lib/...), which resolves to
        # C:\lib on Windows and makes the linker fail with BadPathName. Replace
        # such links with a copy of the target (133 KB); Windows symlink targets
        # with '/' or relative '..' are not reliable through Zig's file layer.
        for m in tf.getmembers():
            if not m.issym() or not m.linkname.startswith("/"):
                continue
            rel = pathlib.PurePosixPath(m.name)
            if rel.is_absolute() or ".." in rel.parts:
                continue
            dst = dest.joinpath(*rel.parts)
            target = dest.joinpath(*pathlib.PurePosixPath(m.linkname).parts[1:])
            if not target.is_file():
                continue
            if dst.is_symlink():
                dst.unlink()
            dst.write_bytes(target.read_bytes())
            count += 1
    return count


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parent.parent / "sysroot-arm64")
    ap.add_argument("--dist", default="bookworm")
    args = ap.parse_args()

    out = args.out.resolve()
    (out / "debs").mkdir(parents=True, exist_ok=True)
    index = packages_index(args.dist)
    missing = [p for p in PACKAGES if p not in index]
    if missing:
        print("not in the index: %s" % ", ".join(missing), file=sys.stderr)
    total = 0
    for name in PACKAGES:
        if name not in index:
            continue
        filename, size = index[name]
        deb = out / "debs" / pathlib.PurePosixPath(filename).name
        if not deb.exists() or deb.stat().st_size == 0:
            deb.write_bytes(get("%s/%s" % (MIRROR, filename)))
        total += unpack_deb(deb.read_bytes(), out / "sysroot")
    print("unpacked %d files into %s" % (total, out / "sysroot"))
    return 0


if __name__ == "__main__":
    sys.exit(main())

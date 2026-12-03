#!/usr/bin/env bash
# Build the dArkOS / ArkOS PortMaster folder for the AISLPC RG52 Mini from
# your own Steam copy of The Binding of Isaac: Repentance+.
#
# Run this on Linux or inside WSL2 (Docker Desktop must be running):
#
#   GAME="/mnt/e/SteamLibrary/steamapps/common/The Binding of Isaac Rebirth" \
#   EXE="$HOME/isaac-ng.unpacked.exe" \
#   tools/build_darkos.sh
#
# EXE must be the game executable with Steam's DRM removed: the build pins
# its SHA-256 (v1.9.7.17: b4743967...). This repository does not include or
# describe how to obtain it; that is your decision and your responsibility.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${GAME:-}"
EXE="${EXE:-$REPO/input/isaac-ng.unpacked.exe}"
IMAGE="${IMAGE:-isaac-darkos}"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
WORK="$REPO/isaac-build"
DIST="$REPO/dist_darkos_rg52mini"
PE_SHA_19717="b4743967f3d31050f7b4222e42ac6beae6a0b7850b1f1adaac07ef7b94d01ec8"

say() { printf '\n== %s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

command -v docker >/dev/null || die "docker is not installed (Docker Desktop or docker.io)"
docker info >/dev/null 2>&1 || die "the Docker daemon is not running"

if [ -z "$GAME" ]; then
  for g in \
    "/mnt/e/SteamLibrary/steamapps/common/The Binding of Isaac Rebirth" \
    "$HOME/.local/share/Steam/steamapps/common/The Binding of Isaac Rebirth" \
    "$HOME/.steam/steam/steamapps/common/The Binding of Isaac Rebirth"; do
    [ -d "$g/resources" ] && { GAME="$g"; break; }
  done
fi
[ -n "$GAME" ] && [ -d "$GAME/resources" ] || die "game folder not found; set GAME=/path/to/The Binding of Isaac Rebirth"
[ -f "$EXE" ] || die "DRM-free executable not found: $EXE (set EXE=...)"

sha="$(sha256sum "$EXE" | cut -d' ' -f1)"
say "game:  $GAME"
say "exe:   $EXE ($sha)"
if [ "$sha" != "$PE_SHA_19717" ]; then
  printf 'warning: this is not the v1.9.7.17 image the build pins (%s).\n' "$PE_SHA_19717" >&2
  printf '         A different file will be refused within seconds.\n' >&2
fi

if ! docker image inspect "$IMAGE" >/dev/null 2>&1 || [ "${REBUILD:-0}" = "1" ]; then
  say "building the cross-compilation image (a few minutes, a few GB)"
  docker build --build-arg WITH_DARKOS=1 -t "$IMAGE" -f "$REPO/docker/Dockerfile" "$REPO"
fi

mkdir -p "$WORK"
say "translating the game and compiling for aarch64 (11+ minutes)"
docker run --rm --network none \
  -u "$(id -u):$(id -g)" \
  -v "$EXE":/input/isaac-ng.unpacked.exe:ro \
  -v "$GAME":/game:ro \
  -v "$WORK":/work \
  -e CC=aarch64-linux-gnu-gcc \
  "$IMAGE" \
  --profile darkos --jobs "$JOBS"

OUT="$WORK/out/sd-card/ports"
[ -f "$OUT/isaac-repentance/isaac.aarch64" ] || die "the build left no binary in $OUT"
file "$OUT/isaac-repentance/isaac.aarch64" 2>/dev/null || true

say "copying the SD card folder to $DIST"
rm -rf "$DIST"
mkdir -p "$DIST"
cp -a "$WORK/out/sd-card/." "$DIST/"

# The launcher and the database are read by Linux on the card; keep them LF.
sed -i 's/\r$//' "$DIST/ports/IsaacRepentance.sh" 2>/dev/null || true

# dArkOS ships SDL2, but OpenAL is not guaranteed: carry the target's
# libopenal.so.1 and its DT_NEEDED closure next to the binary
# (LD_LIBRARY_PATH points at libs.aarch64). Debian links OpenAL against
# libsndio unconditionally, and libsndio against libbsd/libmd.
PORT="$DIST/ports/isaac-repentance"
mkdir -p "$PORT/libs.aarch64"
copy_lib() {
  name=$1 pattern=$2
  src=$(docker run --rm --entrypoint sh "$IMAGE" -c \
        "ls -S /usr/lib/aarch64-linux-gnu/$pattern 2>/dev/null | head -n 1")
  [ -n "$src" ] || die "the build image has no $pattern"
  docker run --rm --entrypoint cat "$IMAGE" "$src" > "$PORT/libs.aarch64/$name"
  [ -s "$PORT/libs.aarch64/$name" ] || die "could not copy $src"
  say "bundled $name ($(wc -c < "$PORT/libs.aarch64/$name") bytes)"
}
copy_lib libopenal.so.1  'libopenal.so.*'
copy_lib libsndio.so.7.0 'libsndio.so.*'
copy_lib libbsd.so.0     'libbsd.so.*'
copy_lib libmd.so.0      'libmd.so.*'

# What the card should hold: `sha256sum -c SHA256SUMS.txt` on the device
# catches a half-copied 1 GB folder. Written last, so it covers libs.aarch64.
( cd "$DIST" && find . -type f ! -name SHA256SUMS.txt -print0 | sort -z |
  xargs -0 sha256sum > SHA256SUMS.txt )

say "done: copy the contents of $DIST to the root of the dArkOS card"

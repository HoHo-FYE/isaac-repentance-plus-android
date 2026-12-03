# Release notes - source release v1.1

3 December 2026. Game version 1.9.7.20 (Steam build 26934614).

This is the public source and packaging release of the RG52 Mini port of
**The Binding of Isaac: Repentance+**.

## What is new in v1.1

- **One-command build.** `build-rg52.cmd` takes the game folder and does the
  rest: it downloads the pinned CPython 3.13.18, the Python packages,
  Zig 0.17.1, PortableGit with GNU patch, the upstream sources, Lua 5.3.3 and
  the Debian bookworm arm64 libraries. No Ghidra, Emscripten, Docker or WSL.
- **Game v1.9.7.20** support, with the function list and the version overlay
  in `host/versions/1.9.7.20/`. The 1.9.7.19 overlay is marked unsupported.
- **New card layout.** The port folder is `isaac-repentance/` and the game
  files are in `guest/`; the launcher is `IsaacRepentance.sh`.
- **No game-file hash check in the launcher.** The user builds from their own
  copy; the launcher starts the game directly. The only hash gate is the PE
  image at build time, because the recompiled addresses belong to it.
- **Verified end to end.** A full build from a real Steam folder took
  13 min 10 s, produced 33 files / 1,092.7 MiB, and the deployed build ran
  300 frames on the device with 0 GL errors and no crash.

## What is included

- `packaging/IsaacRepentance.sh` - the launcher.
- `packaging/isaac-repentance/port.json` - PortMaster metadata, schema 4.
- `packaging/isaac-repentance/gameinfo.xml` - EmulationStation metadata.
- `packaging/isaac-repentance/cover.png` - text-only cover, no game art.
- `packaging/isaac-repentance/licenses/` - GPL-3.0 and library licences.
- `sources/isaac-switch-native/` - the host, the version overlays, the
  autopilot (`build-rg52.cmd`, `tools/rg52_build.py`), the build scripts and
  the darkos packaging.
- `docs/RG52-NOTES.md` - RG52 measurements and settings.
- `BUILDING.md` - how to reproduce the build from a legally obtained copy.

## What is not included

- The recompiled `isaac.aarch64` binary.
- The `isaac.segs.bin` memory image.
- The game's `guest/` folder (`resources/` and `savedatapath.txt`).
- Gameplay screenshots or artwork.

These are game-derived and are not distributed here. Build them from your own
copy; see `BUILDING.md`.

## Tested result

On an AISLPC RG52 Mini with dArkOS, 1280x720:

- `sha256sum -c` on the deployed card folder: every line OK;
- 300 frames presented, 0 GL errors, no crash, launcher exit 0;
- steady state 16.5-17.6 ms per frame (about 57-60 fps) at the internal
  960x540 buffer upscaled to 1280x720, measured over 1800 frames on the
  previous 1.9.7.17 build with the same host code;
- CPU and GPU governors raised to `performance` by the launcher;
- render thread enabled (`ISAAC_NATIVE_GLQ_WINDOW=1`), vsync off.

The card test ran under the M3 launcher shell, not EmulationStation; the port
does not depend on either.

## Upgrading from v1.0

The layout changed from `isaac_repentance/` with `data/` to
`isaac-repentance/` with `guest/`. Remove the old `ports/isaac_repentance/`
and `ports/Isaac Repentance.sh` before copying the new folder. Saves do not
move automatically: copy `saves/` from the old folder to the new one.

The launcher no longer verifies game files, so there is no `data/.verified`,
`data.manifest` or `WRONG-VERSION.txt` in this layout.

## Legal

The game and all files derived from it are copyright Edmund McMillen,
Florian Himsl and Nicalis, Inc. They are not part of this release. The port's
own code is GPL-3.0-or-later; see `LICENSE`.

This is an unofficial fan port, not affiliated with or endorsed by the rights
holders, Valve or the PortMaster project.

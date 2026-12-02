# Release notes - source release v1.0

2 December 2026.

This is the public source and packaging release of the RG52 Mini port of
**The Binding of Isaac: Repentance+** (PC v1.9.7.17).

## What is included

- `packaging/Isaac Repentance.sh` - the launcher with the first-run version
  check and the quick size check on every later start.
- `packaging/isaac_repentance/port.json` - PortMaster metadata, schema 4.
- `packaging/isaac_repentance/gameinfo.xml` - EmulationStation metadata.
- `packaging/isaac_repentance/data.manifest` - SHA-256 and size of the 22
  game files. It contains hashes only, no game data.
- `packaging/isaac_repentance/cover.png` - text-only cover, no game art.
- `packaging/isaac_repentance/licenses/` - GPL-3.0 and library licences.
- `sources/isaac-switch-native/` - the RG52 host overlay, build scripts and
  darkos packaging.
- `docs/` - design, controls and RG52 performance notes.
- `BUILDING.md` - how to reproduce the build from a legally obtained copy.

## What is not included

- The recompiled `isaac.aarch64` binary.
- The `isaac.segs.bin` memory image.
- The game's `data/` folder (`resources/` and `savedatapath.txt`).
- Gameplay screenshots or artwork.

These are game-derived and are not distributed here. Build them from your own
copy; see `BUILDING.md`.

## Tested result

On an AISLPC RG52 Mini with dArkOS, 1280x720:

- 1800 frames presented, 0 GL errors, no crash;
- steady state 16.5-17.6 ms per frame, about 57-60 fps;
- internal 960x540 buffer, upscaled to 1280x720;
- CPU and GPU governors raised to `performance` by the launcher;
- render thread enabled (`ISAAC_NATIVE_GLQ_WINDOW=1`), vsync off.

## Upgrading from earlier builds

The game files moved from `guest/` to `data/`. The launcher renames an old
`guest/` folder once, then verifies the files and writes `data/.verified`.
Every later launch re-checks that all 22 files are present with the expected
sizes.

## Legal

The game and all files derived from it are copyright Edmund McMillen,
Florian Himsl and Nicalis, Inc. They are not part of this release. The port's
own code is GPL-3.0-or-later; see `LICENSE`.

This is an unofficial fan port, not affiliated with or endorsed by the rights
holders, Valve or the PortMaster project.

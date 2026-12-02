# The Binding of Isaac: Repentance+ - native aarch64 port

For the AISLPC RG52 Mini (RK3562, dArkOS).

Beta 1.0, 2 December 2026.

This is a source and packaging repository for the RG52 Mini port of
**The Binding of Isaac: Repentance+** (PC v1.9.7.17). The game's own x86-64
executable was statically recompiled to C and then compiled for aarch64 with
SDL2, OpenGL ES 3.0 and OpenAL Soft. There is no x86 emulator inside: game
logic, the Lua modding layer, audio, saves and the gamepad all run as native
ARM code.

## This repository does not contain the game

The following files are deliberately **not** in this repository or in its
public release:

- `isaac.aarch64` - the recompiled game executable
- `isaac.segs.bin` - the game's memory image
- `data/` - `resources/` and `savedatapath.txt` from the game
- `cover.png` / `screenshot.png` made from gameplay art
- any other game code, data or asset

The public release is a source overlay: the port's own launcher, PortMaster
metadata, build scripts, documentation and a text-only cover. You need your
own copy of the game to build a working port.

## Tested on

- AISLPC RG52 Mini (RK3562, 4x Cortex-A53, Mali-G52, KMSDRM)
- dArkOS on an EASYROMS card, 1280x720 panel
- 1800 frames, CPU and GPU at the `performance` governor, 0 GL errors, no crash
- steady state 16.5-17.6 ms per frame (about 57-60 fps) at an internal
  960x540 buffer upscaled to 1280x720

## Repository layout

```
packaging/
  Isaac Repentance.sh                 launcher with the first-run version check
  isaac_repentance/
    port.json                         PortMaster metadata (schema 4)
    gameinfo.xml                      EmulationStation metadata
    README.md                         player notes
    data.manifest                     SHA-256 + size of the 22 game files
    gamecontrollerdb.txt              SDL gamepad database
    cover.png                         text-only cover (no game art)
    licenses/                         GPL-3.0 and library licences
sources/isaac-switch-native/
  host/                               RG52 host code and build scripts
  tools/                              Windows/Linux build helpers
  docker/                             reproducible build container
docs/
  RG52-NOTES.md                       RG52-specific performance notes
BUILDING.md                           how to reproduce the build
RELEASE_NOTES.md                      public source release notes
LICENSE                               GPL-3.0-or-later
```

## Building

See [BUILDING.md](BUILDING.md). In short, you need:

- your own copy of The Binding of Isaac: Rebirth with all DLC up to
  Repentance+, version 1.9.7.17 (Steam buildid 22878971);
- a legally obtained DRM-free x86-64 executable of that exact version;
- Windows 10/11, Ghidra 12.x, Emscripten, Python 3.14 and Zig 0.17.

This project does not contain and does not describe any tool for removing
copy protection. Use a DRM-free copy you obtained legitimately, or get
permission from the rights holder.

## Installing a build you made

Copy `packaging/` plus your built `isaac.aarch64`, `isaac.segs.bin`,
`libs.aarch64/` and `data/` into the card:

```
/roms/ports/Isaac Repentance.sh
/roms/ports/isaac_repentance/
```

On the first run the launcher hashes eight version files and checks the size
of all 22 files in `data/`. It writes `data/.verified` only on success. Every
later run re-checks that all 22 files are present with the expected sizes.
`ISAAC_VERIFY=full` hashes the whole 1.07 GB.

If the files do not match v1.9.7.17, the launcher refuses to start and writes
`WRONG-VERSION.txt` next to `log.txt`.

## Controls

The game reads the pad directly through SDL2; `gptokeyb` is stopped before
launch so it does not grab the device.

| Button | Action |
|--|--|
| Left stick / D-pad | Move, navigate menus |
| A | Shoot / confirm |
| B | Bomb / cancel |
| X | Use item |
| Y | Use pill/card |
| L1 / R1 | Drop item / swap item |
| Start | Pause |
| Start + Select | Quit the port |

## Performance settings

The defaults are tuned for the RG52 Mini:

- `ISAAC_NATIVE_VSYNC=0` - no compositor, show the frame as soon as it is ready
- `ISAAC_NATIVE_GLQ_WINDOW=1` - render thread, about 57 fps instead of 30
- `ISAAC_NATIVE_SCALE=1.0` - internal 960x540 buffer, upscaled to 1280x720
- `ISAAC_PERF=0`, `ISAAC_PERF_SAMPLES=0` - diagnostics off

`ISAAC_PERF=1` prints a per-60-frame line to `log.txt`; adding
`ISAAC_PERF_SAMPLES=1` writes `prof.txt` for `tools/symbolize_prof.py`.

## Legal

The game and all files derived from it are copyright Edmund McMillen,
Florian Himsl and Nicalis, Inc. They are not included here. Do not redistribute
`isaac.aarch64`, `isaac.segs.bin`, `data/` or gameplay artwork.

The port's own source code is licensed under GPL-3.0-or-later; see `LICENSE`.
The launcher, metadata and documentation in this repository are part of that
work.

This is an unofficial fan port. It is not affiliated with or endorsed by
Edmund McMillen, Florian Himsl, Nicalis, Valve or the PortMaster project.

## Credits

- Edmund McMillen, Florian Himsl and Nicalis for the game.
- [the-browsing-of-isaac](https://github.com/xreamm1/the-browsing-of-isaac)
  for the static recompilation pipeline.
- [isaac-switch-native](https://github.com/antoniotorres02/isaac-switch-native)
  for the native host this port is built on.
- The PortMaster project and the dArkOS/ArkOS community.

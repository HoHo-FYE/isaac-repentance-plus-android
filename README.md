# The Binding of Isaac: Repentance+ - native aarch64 port

For the AISLPC RG52 Mini (RK3562, dArkOS).

Source release v1.1, 3 December 2026. Game version 1.9.7.20.

This is a source and packaging repository for the RG52 Mini port of
**The Binding of Isaac: Repentance+** (PC v1.9.7.20). The game's own x86-64
executable is statically recompiled to C and then compiled for aarch64 with
SDL2, OpenGL ES 3.0 and OpenAL Soft. There is no x86 emulator inside: game
logic, the Lua modding layer, audio, saves and the gamepad all run as native
ARM code.

The build is automatic: `build-rg52.cmd` needs only your game folder and the
DRM-free executable image. It downloads the pinned Python, Zig, Git, the
upstream sources, Lua and the arm64 libraries, runs the pipeline and leaves a
card-ready folder.

## This repository does not contain the game

The following files are deliberately **not** in this repository or in its
public release:

- `isaac.aarch64` - the recompiled game executable
- `isaac.segs.bin` - the game's memory image
- `guest/` - `resources/` and `savedatapath.txt` from the game
- `cover.png` / `screenshot.png` made from gameplay art
- any other game code, data or asset

The public release is source and packaging: the port's own launcher,
PortMaster metadata, build scripts and documentation. You need your own copy
of the game to build a working port.

## Tested on

- AISLPC RG52 Mini (RK3562, 4x Cortex-A53, Mali-G52, KMSDRM)
- dArkOS on an EASYROMS card, 1280x720 panel
- 300-frame acceptance run of the shipped build: 300 frames presented,
  0 GL errors, no crash, launcher exit 0
- steady state 16.5-17.6 ms per frame (about 57-60 fps) at an internal
  960x540 buffer upscaled to 1280x720, measured over 1800 frames on the
  previous 1.9.7.17 build; the host code path is the same

## Repository layout

```
packaging/
  IsaacRepentance.sh                  launcher (no game-file hash check)
  isaac-repentance/
    port.json                         PortMaster metadata (schema 4)
    gameinfo.xml                      EmulationStation metadata
    README.md                         player notes
    gamecontrollerdb.txt              SDL gamepad database
    cover.png                         text-only cover (no game art)
    licenses/                         GPL-3.0 and library licences
sources/isaac-switch-native/
  build-rg52.cmd                      one-command Windows build
  tools/rg52_build.py                 autopilot: input check, downloads, pipeline
  host/                               RG52 host code, versions, build scripts
  tools/                              Windows/Linux build helpers
  docker/                             reproducible build container
docs/
  RG52-NOTES.md                       RG52 performance notes and measurements
BUILDING.md                           how to reproduce the build
RELEASE_NOTES.md                      public source release notes
LICENSE                               GPL-3.0-or-later
```

## Building

See [BUILDING.md](BUILDING.md). In short, you need:

- your own copy of The Binding of Isaac: Rebirth with all DLC up to
  Repentance+, version 1.9.7.20 (Steam build 26934614);
- a legally obtained DRM-free x86-64 executable image of that exact version;
- Windows 10/11 x64, 16 GB of RAM and about 10 GB of free disk.

Then run, from the repository root:

```bat
build-rg52.cmd --game "D:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
```

Everything else is downloaded on the first run. The result is a complete
card folder with `ports/IsaacRepentance.sh`, the binary, the memory image,
`guest/`, `libs.aarch64/` and `SHA256SUMS.txt`.

The launcher does not hash-check the game files: the build is made from your
own copy, and only the PE image has to be the one the recompiled addresses
belong to.

This project does not contain and does not describe any tool for removing
copy protection. Use a DRM-free copy you obtained legitimately, or get
permission from the rights holder.

## Installing a build you made

Copy the contents of the produced folder to the root of the card:

```
/roms/ports/IsaacRepentance.sh
/roms/ports/isaac-repentance/isaac.aarch64
/roms/ports/isaac-repentance/isaac.segs.bin
/roms/ports/isaac-repentance/guest/...
/roms/ports/isaac-repentance/libs.aarch64/...
```

The `isaac-repentance` folder must sit next to `IsaacRepentance.sh`. On the
device, `cd /roms && sha256sum -c SHA256SUMS.txt` verifies the copy.

If you built the port on another machine and only want to install it, the
files above are the whole port; the launcher needs nothing else.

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
- `ISAAC_PERF=0`, `ISAAC_PERF_SAMPLES=0` - diagnostics off in the shipped
  launcher; the build folder's `log.txt` still records boot errors

`ISAAC_PERF=1` prints a per-60-frame line to `log.txt`; adding
`ISAAC_PERF_SAMPLES=1` writes `prof.txt` for `tools/symbolize_prof.py`.

## Legal

The game and all files derived from it are copyright Edmund McMillen,
Florian Himsl and Nicalis, Inc. They are not included here. Do not redistribute
`isaac.aarch64`, `isaac.segs.bin`, `guest/` or gameplay artwork.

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

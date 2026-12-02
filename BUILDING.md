# BUILDING.md - reproducing the RG52 Mini build

This guide builds the aarch64 port from a legally obtained copy of the game.
It was verified on Windows 10/11 on 2 December 2026.

The result is:

```
isaac.aarch64   53,600,032 bytes
SHA-256         0480a565309ad00ba25f85324b62db01c654ebdae6c672651958a2639a5f34d3
ELF64 AARCH64, type EXEC
```

A full run takes 30-45 minutes on 8 threads, about 25 of them in Ghidra. A
rebuild after host changes takes 7-10 seconds.

The build is reproducible: `host/build_native.py` passes `-ffile-prefix-map`
for the build, upstream and sysroot directories, so the machine's absolute
paths do not end up in the binary. Zig must be at `D:\tools\zig` for the same
reason; other paths change the hash.

---

## 0. What you need

| Item | Requirement |
| --- | --- |
| OS | Windows 10/11 x64 |
| Memory | 8 GB minimum, 16 GB recommended, 10 GB free disk |
| Game | your own copy of The Binding of Isaac: Rebirth with every DLC up to Repentance+, v1.9.7.17, Steam build 22878971 |
| Input executable | a legally obtained DRM-free x86-64 executable of that exact version, 9,176,064 bytes, SHA-256 `2a73d1b6a579beae837f4d3daee709913520433ce5ca389ecd0cdf04a3f787ac` |

This project does not include and does not describe any tool for removing
copy protection. Use a DRM-free copy you obtained legitimately, or get
permission from the rights holder. The build scripts expect the file under the
name `isaac-ng.unpacked.exe`; the name is only the pipeline's input convention.

Tools (every path can be overridden by an environment variable):

| Component | Version | Variable | Why |
| --- | --- | --- | --- |
| JDK | Temurin 21 | `JDK_HOME` | Ghidra |
| Ghidra | 12.1.2 PUBLIC | `GHIDRA_HOME` | analyse the exe, export functions |
| Emscripten | 6.0.5 + node | `EMSDK` | export scripts, build Lua |
| Python | 3.14 + `pypcode==4.0.1`, `capstone`, `pefile`, `psutil`, `brotli`, `zopfli`, `pillow` | `PYTHON` | pipeline stages |
| Zig | 0.17.1 at `D:\tools\zig\zig.exe` | `ZIG` | aarch64 cross-compiler |
| Git for Windows | recent | - | `patch.exe` |
| arm64 sysroot | fetched by `tools/fetch_arm64_libs.py` | - | SDL2/EGL/GLESv2/OpenAL headers and libraries |
| `tools/bin/zigcc.exe` | included or built from `tools/zigcc.c` | - | `zig cc` driver with a gcc-compatible command line |

Install the Python packages:

```powershell
python -m venv D:\tools\venv314
D:\tools\venv314\Scripts\pip install pypcode==4.0.1 capstone pefile psutil brotli zopfli pillow
```

Build the `zig cc` driver if `tools/bin/zigcc.exe` is missing:

```powershell
D:\tools\zig\zig.exe cc -target x86_64-windows-gnu -O2 -o tools\bin\zigcc.exe tools\zigcc.c
```

Fetch the arm64 headers and libraries:

```powershell
D:\tools\venv314\Scripts\python.exe tools\fetch_arm64_libs.py
```

---

## 1. Lay out the sources

This repository contains the RG52 overlay. Put it on top of the public host
repository and clone the recompilation upstream:

```powershell
mkdir D:\build\isaac
cd D:\build\isaac

git clone https://github.com/antoniotorres02/isaac-switch-native.git host
git clone https://github.com/xreamm1/the-browsing-of-isaac.git upstream

# overlay the RG52 host, tools and metadata
Copy-Item -Recurse -Force .\sources\isaac-switch-native\host\* .\host\host\
Copy-Item -Recurse -Force .\sources\isaac-switch-native\tools\* .\host\tools\
```

The layout the pipeline expects:

```
D:\build\isaac\
  host\                         isaac-switch-native + RG52 overlay
  upstream\                     the-browsing-of-isaac
  input\isaac-ng.unpacked.exe   your DRM-free executable
  game-19717\                   your installed game copy
    resources\
    savedatapath.txt
    ...
  work\                         build work directory (created)
```

Check the game version in `Steam\steamapps\appmanifest_250900.acf`: `buildid`
must be `22878971`. The pipeline checks that `game-19717` contains `resources\`
and `savedatapath.txt`, and takes the game files from it for `data\`.

---

## 2. Full build

```powershell
powershell -ExecutionPolicy Bypass -File .\host\tools\build_darkos_windows.ps1 `
  -Exe  "D:\build\isaac\input\isaac-ng.unpacked.exe" `
  -Game "D:\build\isaac\game-19717" `
  -Upstream "D:\build\isaac\upstream" `
  -Work "D:\build\isaac\work" `
  -Jobs 8
```

The stages:

```
[1/9] Preparing the sources
[2/9] Analysing the executable with Ghidra        ~25 min
[3/9] Building tables, memory image and Lua
[4/9] Finding function entries
[5/9] Translating the game to C
[6/9] Patching the translated code
[7/9] Indexing the game's files
[8/9] Compiling the game binary                   ~4 min
[9/9] Preparing the SD card folder
```

- `-CheckOnly` runs only the path, disk, memory and hash checks.
- A run can be interrupted: every stage is stamped in `<Work>\stamps\`, and the
  next run continues from the same stage.
- Stage logs are in `<Work>\logs\`.
- The binary is built with `--no-steam`: the Steam client and Cloud are left
  out, which saves about 50 MB of memory and removes network calls at startup.
- The last stage writes the game files to
  `host\dist_darkos_rg52mini\ports\isaac_repentance\data\`, creates
  `data.manifest`, and copies the launcher, metadata, cover and licences.

### Quick binary rebuild

When the full run is done and only the port code changed:

```powershell
powershell -ExecutionPolicy Bypass -File .\host\tools\build_native_quick.ps1 `
  -Work "D:\build\isaac\work"
```

Changing one or two host files takes about 10 seconds; changing flags or the
compiler (all 125 objects) takes about 4 minutes. The result is
`<Work>\out\browsing-native\darkos-nosteam\isaac.aarch64`.

---

## 3. Check the result

```powershell
$d = "D:\build\isaac\host\dist_darkos_rg52mini"
Get-FileHash "$d\ports\isaac_repentance\isaac.aarch64" -Algorithm SHA256
(Get-Item "$d\ports\isaac_repentance\isaac.aarch64").Length
Get-ChildItem "$d\ports\isaac_repentance\libs.aarch64"
```

Expected: 53,600,032 bytes and the SHA-256 above, with four libraries in
`libs.aarch64` (OpenAL Soft, sndio, libbsd, libmd). The tree should contain:

```
ports\Isaac Repentance.sh                     launcher, LF only
ports\isaac_repentance\isaac.aarch64          53,600,032
ports\isaac_repentance\isaac.segs.bin         8,646,003
ports\isaac_repentance\data\                  22 files, 1,070,032,403
ports\isaac_repentance\data.manifest          SHA-256 + size of the 22 files
ports\isaac_repentance\port.json              PortMaster metadata
ports\isaac_repentance\gameinfo.xml           EmulationStation metadata
ports\isaac_repentance\cover.png              640x480
ports\isaac_repentance\screenshot.png         640x480
ports\isaac_repentance\gamecontrollerdb.txt
ports\isaac_repentance\licenses\
ports\isaac_repentance\libs.aarch64\
```

The binary is deliberately **not stripped**: it keeps `.symtab` so that
`prof.txt` from the device can be symbolized. That is why it is 53.6 MB
instead of 47 MB.

---

## 4. To the card

Copy the contents of `dist_darkos_rg52mini\` to the root of the card's ROMs
partition:

```
/roms/ports/Isaac Repentance.sh
/roms/ports/isaac_repentance/...
```

or `/roms2/ports/` for the second card. On Windows the card appears as a
drive, for example `E:\ports\`.

The launcher needs the folder `isaac_repentance` next to
`Isaac Repentance.sh`. Put the game's `resources\` and `savedatapath.txt` in
`isaac_repentance\data\`, so that
`isaac_repentance\data\resources\packed\afterbirthp.a` exists.

Free space: about 1.2 GB.

---

## 5. Troubleshooting

| Symptom | Cause |
| --- | --- |
| `wrong exe size` or hash mismatch | the executable is not the 1.9.7.17 build |
| Ghidra stage fails | wrong JDK or Ghidra version; check `JDK_HOME` and `GHIDRA_HOME` |
| `zigcc.exe not found` | build it from `tools/zigcc.c` or install Zig 0.17.1 |
| binary starts but the screen is black | check that KMSDRM is used and `ISAAC_NATIVE_WINDOW=1` |
| no sound | `ALSOFT_DRIVERS=alsa` is already set by the launcher; check the ALSA mixer |
| wrong game version | the launcher writes `WRONG-VERSION.txt` next to `log.txt` |

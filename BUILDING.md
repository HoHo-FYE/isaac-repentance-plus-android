# BUILDING.md - reproducing the RG52 Mini build

This guide builds the aarch64 port from a legally obtained copy of the game.
The one-command path was verified on Windows 11 on 3 December 2026; the
result was installed and run on the device.

The result is:

```
isaac.aarch64   54,884,856 bytes
SHA-256         0004b9849ca7b676d1a7322fa4dc4e29ffa95980ebfba1f63f0e97a7a32ad59b
ELF64 AARCH64, type EXEC

isaac.segs.bin  8,811,965 bytes
SHA-256         8674ca3870a4801fc9d22c2818b5a7aa2e5db735d537c014a0413613b410a48c

card folder     33 files, 1,145,740,590 bytes (1,092.7 MiB)
```

A full run took 13 min 10 s on a 16 GB machine; the first run also downloads
about 350 MB of tools. The binary keeps its symbol table, which is why it is
54.9 MB instead of about 47 MB.

The SHA-256 of `isaac.aarch64` includes the build path in the debug
information: the same game built in a different folder gives a different
hash for the same code. Compare against the `SHA256SUMS.txt` your own build
writes, not against the number above.

---

## 0. What you need

| Item | Requirement |
| --- | --- |
| OS | Windows 10/11 x64 |
| Memory | 16 GB recommended (the lift workers are sized from memory) |
| Disk | about 10 GB free for the work folder and the tools |
| Game | your own copy of The Binding of Isaac: Rebirth with every DLC up to Repentance+, v1.9.7.20, Steam build 26934614 |
| Input executable | a legally obtained DRM-free x86-64 executable image of that version, 9,349,632 bytes, SHA-256 `B29CE1C1929FA263E492ED4131416F43253B71428693C59BB52926785FD79ACE` |

This project does not include and does not describe any tool for removing
copy protection. Use a DRM-free copy you obtained legitimately, or get
permission from the rights holder. The build reads the file as a plain
Windows PE image; the packed Steam executable is not a substitute.

Everything else is downloaded by the utility:

| Component | Version | Used for |
| --- | --- | --- |
| CPython | 3.13.18 (install-only) | the pipeline (pypcode publishes per-version wheels) |
| pip packages | pypcode 4.0.1, capstone, pefile, psutil, brotli, zopfli, pillow | analysis, lifting, asset indexing |
| Zig | 0.17.1 | aarch64 cross-compiler |
| PortableGit | 2.56.1.2 | git and GNU patch |
| upstream | the-browsing-of-isaac at `22be498c60aad2f8abcf010cd408422385fb58a3` | the lifter and asset tools |
| Lua | 5.3.3 | built for the guest by the pipeline |
| arm64 sysroot | Debian bookworm packages | SDL2/EGL/GLESv2/OpenAL headers and libraries |

Ghidra, Emscripten, Docker and WSL are not needed on this path: the function
list for 1.9.7.20 is in `host/versions/1.9.7.20/functions.txt` and
`upstream.patch` patches the pipeline itself.

---

## 1. Lay out the game folder

Point the utility at the folder that holds `resources/` and
`savedatapath.txt`, and put `isaac-ng.exe.unpacked.exe` in it (or next to
it):

```
The Binding of Isaac Rebirth\
  isaac-ng.exe                  Steam's original, may stay
  isaac-ng.exe.unpacked.exe     the DRM-free image the build reads
  resources\
  savedatapath.txt
```

If `savedatapath.txt` is missing, the utility creates it with
`Documents/My Games/Binding of Isaac Repentance+`, as Steam would.

The utility does not hash-check the game folder. It does check the PE image:
every address, function entry and hook in `host/versions/1.9.7.20` belongs to
that exact image, so a different executable would produce a binary that
cannot work.

---

## 2. Full build

From the repository root:

```bat
build-rg52.cmd --game "D:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
```

Without `--game` it searches the Steam libraries, including other drives. The
first run downloads the tools into `.tools\` and reuses them afterwards.

| Option | What it does |
| --- | --- |
| `--game D:\...` | the game folder (otherwise searched in Steam libraries) |
| `--exe D:\...` | the unpacked PE, if it is not found next to the game folder |
| `--check-only` | check the game, image, disk and memory, download missing tools, build nothing |
| `--work D:\...` | the build folder (default `..\isaac-build`; an interrupted run continues here) |
| `--dist D:\...` | where the card folder goes (default `dist_darkos_rg52mini`) |
| `--tools D:\...` | where downloads and tools live (default `.tools`) |
| `--upstream D:\...` | use an existing upstream checkout instead of cloning |
| `--jobs N` | parallel jobs (default: as memory allows) |
| `--clean` | start the build from scratch (ignored with `--check-only`) |
| `--refresh` | re-download the tools and re-clone upstream |
| `--zip` | also write the card folder as a zip |

The stages:

```
[1/8] Preparing the sources
[2/8] Listing the game's functions           (stored list, 0 s)
[3/8] Building tables and the memory image
[4/8] Finding function entries
[5/8] Translating the game to C
[6/8] Indexing the game's files
[7/8] Compiling the game binary
[8/8] Preparing the SD card folder
```

Measured stage times on the accepted build: prepare 1 s, functions 0 s,
tables 2:56, starts 24 s, lift 5:34, assets 12 s, compile 4:01, layout 0 s.
A run can be interrupted: every stage is stamped under `<Work>\stamps\` and
the next run continues from the same stage. Logs are in `<Work>\logs\`.

The last stage writes the complete card folder, including `libs.aarch64/`,
the launcher in LF, the game files under `guest/` and `SHA256SUMS.txt`.

---

## 3. Check the result

```powershell
$d = ".\dist_darkos_rg52mini"
Get-FileHash "$d\ports\isaac-repentance\isaac.aarch64" -Algorithm SHA256
(Get-Item "$d\ports\isaac-repentance\isaac.aarch64").Length
Get-ChildItem "$d\ports\isaac-repentance\libs.aarch64"
```

The binary should be 54,884,856 bytes (or the size your build reports) and
`libs.aarch64` should hold four libraries: `libopenal.so.1`, `libsndio.so.7.0`,
`libbsd.so.0`, `libmd.so.0`. The folder should contain:

```
ports\IsaacRepentance.sh                 launcher, LF only
ports\isaac-repentance\isaac.aarch64
ports\isaac-repentance\isaac.segs.bin
ports\isaac-repentance\guest\            22 files, 1,080,222,935 bytes
ports\isaac-repentance\libs.aarch64\
ports\isaac-repentance\gamecontrollerdb.txt
ports\isaac-repentance\README.txt
SHA256SUMS.txt                           32 lines
УСТАНОВКА.txt
```

`afterbirthp.a` in `guest/` is not byte-identical to the Steam file: the
pipeline repacks it with the generated menu page assets. Its size therefore
differs by a couple of kilobytes. `SHA256SUMS.txt` is the reference for the
copy on the card.

---

## 4. To the card

Copy the contents of `dist_darkos_rg52mini\` to the root of the card's ROMs
partition:

```
/roms/ports/IsaacRepentance.sh
/roms/ports/isaac-repentance/...
```

or `/roms2/ports/` for the second card. On Windows the card appears as a
drive, for example `E:\ports\`.

Free space: about 1.2 GB. On the device, verify the copy with:

```
cd /roms && sha256sum -c SHA256SUMS.txt
```

---

## 5. Linux / Docker

The same pipeline runs from `tools/build_darkos.sh` in the container built by
`docker/Dockerfile` (multiarch arm64 with `gcc-aarch64-linux-gnu`,
`libsdl2-dev:arm64`, `libopenal-dev:arm64`, `libgles-dev:arm64`,
`libegl-dev:arm64`):

```bash
GAME="/mnt/e/SteamLibrary/steamapps/common/The Binding of Isaac Rebirth" \
EXE="$HOME/isaac-ng.unpacked.exe" \
tools/build_darkos.sh
```

The Windows entry `tools\build_darkos_windows.ps1` still accepts the old named
parameters (`-Game`, `-Exe`, `-Work`, `-Dist`, `-Jobs`, `-CheckOnly`,
`-Refresh`) and runs the same utility.

---

## 6. Troubleshooting

| Symptom | Cause |
| --- | --- |
| `this executable is not the image the build needs` | the PE image is not v1.9.7.20; addresses and starts would be wrong |
| `does not look like the game's folder` | `--game` does not point at the folder with `resources/` |
| `is incomplete: resources/packed/...` | the game copy is incomplete |
| download hash mismatch | a partial or proxied download; run again with `--refresh` |
| build stops with `MemoryError` | too many lift workers; do not pass `--jobs`, let the memory sizing decide |
| `zigcc.exe not found` | it is built automatically; if the build is interrupted, run again |
| binary starts but the screen is black | check KMSDRM and `ISAAC_NATIVE_WINDOW=1` |
| no sound | `ALSOFT_DRIVERS=alsa` is already set by the launcher; check the ALSA mixer |
| game runs slowly | `ISAAC_PERF=1` writes frame times to `log.txt`; the launcher raises the governors |

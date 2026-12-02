#!/bin/bash
# The Binding of Isaac: Repentance+ (v1.9.7.17), native recompilation for
# dArkOS / ArkOS on the AISLPC RG52 Mini (RK3562, aarch64, KMSDRM).
#
# Installed layout (/roms/ports or /roms2/ports):
#   Isaac Repentance.sh
#   isaac_repentance/
#     isaac.aarch64        the recompiled game (built from your own legally obtained copy)
#     isaac.segs.bin       the game's memory image
#     data/                resources/ + savedatapath.txt from that copy
#     data.manifest        SHA-256 and size of every file in data/
#     gamecontrollerdb.txt SDL gamepad database
#     libs.aarch64/        OpenAL Soft and its dependencies
#     saves/               created on the first run
#
# On the first run the launcher checks that data/ really is the expected copy of
# v1.9.7.17 (buildid 22878971). Only then does it write data/.verified and
# start the game. Set ISAAC_VERIFY=full to hash all 1.07 GB instead of the
# small version files (see verify_data below).

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

controlfolder=""
for d in \
    /opt/system/Tools/PortMaster \
    /opt/tools/PortMaster \
    /roms/tools/PortMaster \
    /roms2/tools/PortMaster \
    /roms/ports/PortMaster \
    /roms2/ports/PortMaster \
    "$XDG_DATA_HOME/PortMaster"
do
    if [ -d "$d" ]; then controlfolder="$d"; break; fi
done

if [ -n "$controlfolder" ] && [ -f "$controlfolder/control.txt" ]; then
    # shellcheck disable=SC1090
    source "$controlfolder/control.txt"
    [ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
    [ "$(type -t get_controls)" = "function" ] && get_controls
    GAMEDIR="/$directory/ports/isaac_repentance"
    # If PortMaster's idea of $directory is wrong for this card, the script's
    # own folder is still the port folder.
    [ -d "$GAMEDIR" ] || GAMEDIR="$(cd "$(dirname "$0")" && pwd)/isaac_repentance"
else
    # ArkOS without PortMaster: the script's own folder is the ports folder.
    GAMEDIR="$(cd "$(dirname "$0")" && pwd)/isaac_repentance"
fi

cd "$GAMEDIR" || exit 1

mkdir -p "$GAMEDIR/saves" "$GAMEDIR/.local/share"
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

echo "[port] Isaac Repentance+ v1.9.7.17"
echo "[port] gamedir $GAMEDIR"

# Saves stay inside the port folder: the card can move between devices.
export HOME="$GAMEDIR"
export XDG_DATA_HOME="$GAMEDIR/.local/share"
export ISAAC_SAVE_DIR="$GAMEDIR/saves"

# native_gl.c creates the SDL2 window (ISAAC_NATIVE_WINDOW=1); the backend
# asks for an ES 3.0 context and full screen desktop.
export ISAAC_NATIVE_WINDOW=1
export ISAAC_NATIVE_MODS=1
export PORTMASTER_FULLSCREEN=1

# The pad comes from SDL_GameController, not from gptokeyb: the game has its
# own XInput path. Start+Select quits.
export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig:-}"
# The game starts inside data/, so a relative DB path would miss the file
# (that is the "Invalid RWops" the first device log showed). Absolute here.
export ISAAC_GAMECONTROLLERDB="$GAMEDIR/gamecontrollerdb.txt"
export ISAAC_NATIVE_SHOT_DIR="$GAMEDIR/shots"
mkdir -p "$ISAAC_NATIVE_SHOT_DIR"
export LD_LIBRARY_PATH="$GAMEDIR/libs.aarch64:${LD_LIBRARY_PATH:-}"

# dArkOS has no PulseAudio: let OpenAL Soft go straight to ALSA.
export ALSOFT_DRIVERS=alsa

# --- game files: data/ and the version check --------------------------------
DATA_DIR="$GAMEDIR/data"
MANIFEST="$GAMEDIR/data.manifest"
STAMP="$DATA_DIR/.verified"

pm_finish_if_available() {
    [ "$(type -t pm_finish)" = "function" ] && pm_finish
}

# Older installs kept the game files in guest/. Rename them once.
if [ ! -e "$DATA_DIR/resources" ] && [ -d "$GAMEDIR/guest" ]; then
    echo "[data] found the old guest/ folder, renaming it to data/"
    rm -rf "$DATA_DIR" 2>/dev/null
    if ! mv "$GAMEDIR/guest" "$DATA_DIR"; then
        echo "[data] cannot rename guest/ to data/"
        exit 1
    fi
fi

manifest_id() {
    [ -f "$MANIFEST" ] && sha256sum "$MANIFEST" | cut -d' ' -f1
}

write_wrong_version() {
    rm -f "$STAMP"
    {
        echo "WRONG OR MISSING GAME FILES"
        echo "==========================="
        echo
        echo "This port was built from The Binding of Isaac: Repentance+"
        echo "v1.9.7.17 (Steam buildid 22878971). The files in:"
        echo "  $DATA_DIR"
        echo "did not match the expected version."
        echo
        echo "How to fix it:"
        echo "  1. Install the game in Steam and let it update."
        echo "  2. Right-click the game -> Properties -> Betas and make sure no"
        echo "     beta branch is selected. The version must be 1.9.7.17."
        echo "  3. Copy the game's 'resources' folder and 'savedatapath.txt' into"
        echo "     $DATA_DIR"
        echo "     so that $DATA_DIR/resources/packed/afterbirthp.a exists."
        echo "  4. Delete $STAMP and start the port again."
        echo
        echo "If Steam has a different version, download the exact depot from"
        echo "the Steam console (steam://open/console):"
        echo
        echo "  download_depot 250900 3353471 6419402182541538861"
        echo
        echo "The files appear in Steam/steamapps/content/app_250900/depot_3353471/"
        echo "and contain isaac-ng.exe (9362440 bytes, Repentance+ v1.9.7.17.J459)."
        echo
        echo "Details of this check:"
        echo
    } > "$GAMEDIR/WRONG-VERSION.txt"
    cat "$GAMEDIR/data-check.txt" >> "$GAMEDIR/WRONG-VERSION.txt" 2>/dev/null
    echo "[data] see $GAMEDIR/WRONG-VERSION.txt"
    [ "$(type -t pm_message)" = "function" ] && \
        pm_message "Wrong game files. See WRONG-VERSION.txt in the port folder."
}

# Presence and size of every file in data.manifest: 22 stat calls, cheap enough
# to run on every start. The stamp only remembers the manifest itself, so
# without this a deleted or truncated game file would go unnoticed until the
# game failed. On success data-check.txt is removed; on failure it lists the
# offending files.
check_sizes() {
    local total=0 bad=0 h s p got report="$GAMEDIR/data-check.txt"
    : > "$report"
    if [ ! -d "$DATA_DIR/resources" ] || [ ! -f "$DATA_DIR/savedatapath.txt" ]; then
        echo "[data] data/ is missing or incomplete" | tee -a "$report" >&2
        CHECK_TOTAL=0
        return 1
    fi
    if [ ! -f "$MANIFEST" ]; then
        echo "[data] data.manifest is missing" | tee -a "$report" >&2
        CHECK_TOTAL=0
        return 1
    fi

    while read -r h s p; do
        [ -n "$p" ] || continue
        total=$((total + 1))
        if [ ! -f "$DATA_DIR/$p" ]; then
            echo "MISSING  $p" >> "$report"
            bad=$((bad + 1))
            continue
        fi
        got=$(stat -c %s "$DATA_DIR/$p" 2>/dev/null)
        if [ "$got" != "$s" ]; then
            echo "SIZE     $p: expected $s bytes, got ${got:-?}" >> "$report"
            bad=$((bad + 1))
        fi
    done < "$MANIFEST"
    CHECK_TOTAL=$total

    if [ "$bad" -eq 0 ]; then
        rm -f "$report"
        return 0
    fi
    echo "[data] $bad of $total files are missing or have the wrong size (see data-check.txt)" >&2
    return 1
}

# Quick mode hashes the eight small files whose contents change between game
# versions (18 MB in total, well under a second) and checks the size of all
# 22 files. It catches a wrong Steam version and a truncated copy. Full mode
# hashes every file, including the 604 MB afterbirthp.a; it takes about a
# minute on the RG52's card. Run it once if you want to be sure:
#   ISAAC_VERIFY=full ./Isaac\ Repentance.sh
verify_data() {
    local mode="${ISAAC_VERIFY:-quick}" bad=0 h s p
    local report="$GAMEDIR/data-check.txt"
    echo "[data] first run: checking game files (mode: $mode)"

    if ! check_sizes; then
        write_wrong_version
        return 1
    fi

    while read -r h s p; do
        [ -n "$p" ] || continue
        if [ "$mode" = "full" ]; then
            [ "$(sha256sum "$DATA_DIR/$p" | cut -d' ' -f1)" = "$h" ] || {
                echo "HASH     $p" >> "$report"
                bad=$((bad + 1))
            }
        else
            case "$p" in
                resources/packed/config.a|resources/packed/animations.a|resources/packed/rooms.a|resources/packed/fonts.a|resources/packed/graphics.a|resources/scripts/main.lua|resources/scripts/enums.lua|savedatapath.txt)
                    [ "$(sha256sum "$DATA_DIR/$p" | cut -d' ' -f1)" = "$h" ] || {
                        echo "HASH     $p" >> "$report"
                        bad=$((bad + 1))
                    }
                    ;;
            esac
        fi
    done < "$MANIFEST"

    if [ "$bad" -ne 0 ]; then
        echo "[data] $bad of $CHECK_TOTAL files did not match v1.9.7.17" | tee -a "$report" >&2
        write_wrong_version
        return 1
    fi
    rm -f "$report"

    {
        echo "version=1.9.7.17"
        echo "manifest=$(manifest_id)"
        echo "checked=$(date '+%Y-%m-%d %H:%M:%S')"
    } > "$STAMP"
    echo "[data] OK: $CHECK_TOTAL files match Repentance+ v1.9.7.17"
    return 0
}

if [ -f "$STAMP" ] && [ "$(sed -n 's/^manifest=//p' "$STAMP")" = "$(manifest_id)" ]; then
    if ! check_sizes; then
        echo "[data] the game files changed after the first verification" >&2
        rm -f "$STAMP"
        write_wrong_version
        pm_finish_if_available
        exit 1
    fi
    echo "[data] already verified on $(sed -n 's/^checked=//p' "$STAMP") ($CHECK_TOTAL files present)"
else
    [ "$(type -t pm_message)" = "function" ] && \
        pm_message "First run: checking the game files..."
    verify_data || { pm_finish_if_available; exit 1; }
fi

# --- render thread -----------------------------------------------------------
# The GLES calls, the composite and the page flip run on a second thread
# (native_glq.c): the game keeps building the next pass while the driver
# submits and presents the last one. Measured on the RG52 Mini at 960x540:
# ~30 fps on one thread -> ~57 fps with the render thread. Nothing has to be
# installed for it; ISAAC_NATIVE_GLQ_WINDOW=0 goes back to the old path.
#
# VSYNC=0: there is no compositor between the game and the panel, and a frame
# that misses its vblank with vsync on costs a whole extra interval (17 ms
# becomes 33, so the average falls to ~54). Without it the frame is shown as
# soon as it is ready. ISAAC_NATIVE_VSYNC=1 trades the odd tear for a
# perfectly paced flip.
export ISAAC_NATIVE_VSYNC="${ISAAC_NATIVE_VSYNC:-0}"

# --- performance -------------------------------------------------------------
# dArkOS usually launches a port through `sudo perfmax`, but this launcher is
# started by EmulationStation directly, so no governor setup happened and the
# A53s stayed at the ondemand floor while the game ran at ~13 fps (log.txt:
# ~76-164 ms per frame). Raise the governors here, best effort: `sudo -n` never
# prompts, and every write is allowed to fail so a locked-down system still
# starts the game.
PERF_SAVED=""
perf_write() {                    # perf_write <file> <value>
  # The subshell keeps bash's own "Permission denied" out of log.txt: a
  # root-owned sysfs node refuses the plain write before sudo gets a turn.
  ( echo "$2" > "$1" ) 2>/dev/null || sudo -n sh -c "echo '$2' > '$1'" 2>/dev/null || true
}
perf_raise() {
  local p g
  for p in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -f "$p/scaling_governor" ] || continue
    g=$(cat "$p/scaling_governor" 2>/dev/null)
    PERF_SAVED="$PERF_SAVED $p:$g"
    perf_write "$p/scaling_governor" performance
  done
  # RK3562: the GPU's devfreq node is ff320000.gpu (perfmax's fde60000 is
  # RK3399). Take whatever devfreq nodes exist, GPU and memory bus alike.
  for p in /sys/class/devfreq/*; do
    [ -f "$p/governor" ] || continue
    g=$(cat "$p/governor" 2>/dev/null)
    PERF_SAVED="$PERF_SAVED $p:$g"
    perf_write "$p/governor" performance
  done
}
perf_restore() {
  local item p g
  for item in $PERF_SAVED; do
    p=${item%:*}; g=${item##*:}
    [ -n "$g" ] || continue
    if [ -f "$p/scaling_governor" ]; then perf_write "$p/scaling_governor" "$g"
    elif [ -f "$p/governor" ]; then perf_write "$p/governor" "$g"; fi
  done
}
perf_log() {
  local p v out=""
  for p in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -d "$p" ] || continue
    v=$(cat "$p/scaling_cur_freq" 2>/dev/null)
    out="$out $(basename "$p")=${v:+$((v / 1000))MHz}/$(cat "$p/scaling_governor" 2>/dev/null)"
  done
  out="$out |"
  for p in /sys/class/devfreq/*; do
    [ -d "$p" ] || continue
    v=$(cat "$p/cur_freq" 2>/dev/null)
    out="$out $(basename "$p")=${v:+$((v / 1000000))MHz}/$(cat "$p/governor" 2>/dev/null)"
  done
  echo "[perf] $out"
}
perf_raise
perf_log
trap perf_restore EXIT

# Diagnostics are off by default: ISAAC_PERF=1 prints the per-60-frame [perf]
# line (pass/present split, CPU use, tick rate, frequencies) and adding
# ISAAC_PERF_SAMPLES=1 runs the 200 Hz SIGPROF sampler that writes prof.txt
# (the binary keeps its symbol table, so the PCs can be named on a PC).
export ISAAC_PERF="${ISAAC_PERF:-0}"
export ISAAC_PERF_SAMPLES="${ISAAC_PERF_SAMPLES:-0}"
export ISAAC_PERF_DIR="$GAMEDIR"
rm -f "$GAMEDIR/prof.txt"

# Crash reporting stays in the shipped build: the dump names the faulting
# site instead of the launcher's bare "Segmentation fault". It goes to both
# stderr and crash.txt, which survives a lost pipe buffer.
export ISAAC_LOG_TIME=1
export ISAAC_CRASH_LOG="$GAMEDIR/crash.txt"
rm -f "$GAMEDIR/crash.txt"

# The card is usually written from Windows (exFAT), which loses the executable
# bit, so the file only has to be there.
if [ ! -f "$GAMEDIR/isaac.aarch64" ]; then
  echo "isaac.aarch64 is missing: copy the port folder again"
  pm_finish_if_available
  exit 1
fi
chmod +x "$GAMEDIR/isaac.aarch64" 2>/dev/null || true

# PortMaster's platform setup (the CFW's tty/video/input switches). Emulation
# Station's gptokeyb grabs the pad exclusively, so SDL in this process would
# open it and never see an event: stop the daemon and let the game read the
# pad itself (Start+Select still quits, handled in native_window_sdl.c).
if [ "$(type -t pm_platform_helper)" = "function" ]; then
  pm_platform_helper "$GAMEDIR/isaac.aarch64"
fi
if [ -n "${ESUDO:-}" ]; then
  $ESUDO pkill -f gptokeyb 2>/dev/null || true
else
  pkill -f gptokeyb 2>/dev/null || true
fi

echo "[port] starting $GAMEDIR/isaac.aarch64"
"$GAMEDIR/isaac.aarch64" "$GAMEDIR/isaac.segs.bin" "$DATA_DIR" main

pm_finish_if_available
exit 0

#!/bin/bash
# The Binding of Isaac: Repentance+ (v1.9.7.20), native recompilation for
# dArkOS / ArkOS on the AISLPC RG52 Mini (RK3562, aarch64, KMSDRM).
#
# The binary expects the memory image and the game files next to it:
#   isaac.aarch64 isaac.segs.bin ./guest main
# Both are produced by tools/build_darkos.sh from your own Steam copy.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "/roms/tools/PortMaster/" ]; then
  controlfolder="/roms/tools/PortMaster"
elif [ -d "/roms2/tools/PortMaster/" ]; then
  controlfolder="/roms2/tools/PortMaster"
elif [ -d "/roms/ports/PortMaster" ]; then
  controlfolder="/roms/ports/PortMaster"
elif [ -d "/roms2/ports/PortMaster" ]; then
  controlfolder="/roms2/ports/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/opt/system/Tools/PortMaster"
fi

if [ -f "$controlfolder/control.txt" ]; then
  source "$controlfolder/control.txt"
  [ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
  get_controls
  GAMEDIR="/$directory/ports/isaac-repentance"
  # If PortMaster's idea of $directory is wrong for this card, the script's own
  # folder is still the port folder.
  [ -d "$GAMEDIR" ] || GAMEDIR="$(cd "$(dirname "$0")" && pwd)/isaac-repentance"
else
  # ArkOS without PortMaster: the script's own folder is the ports folder.
  GAMEDIR="$(cd "$(dirname "$0")" && pwd)/isaac-repentance"
fi

cd "$GAMEDIR" || exit 1

mkdir -p "$GAMEDIR/saves" "$GAMEDIR/.local/share"
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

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
# The game chdirs into ./guest, so a relative DB path would miss the file
# (that is the "Invalid RWops" the first device log showed). Absolute here.
export ISAAC_GAMECONTROLLERDB="$GAMEDIR/gamecontrollerdb.txt"
export ISAAC_NATIVE_SHOT_DIR="$GAMEDIR/shots"
mkdir -p "$ISAAC_NATIVE_SHOT_DIR"
export LD_LIBRARY_PATH="$GAMEDIR/libs.aarch64:${LD_LIBRARY_PATH:-}"

# dArkOS has no PulseAudio: let OpenAL Soft go straight to ALSA.
export ALSOFT_DRIVERS=alsa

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

# One device run then says whether the frame time is CPU or GPU: every 60
# frames native_window_sdl.c logs the pass/present split, the process's CPU
# use, the tick rate and the frequencies, and a 200 Hz SIGPROF sampler writes
# prof.txt (PCs; the binary keeps its symbol table).
export ISAAC_PERF=1
export ISAAC_PERF_SAMPLES=1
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
  echo "isaac.aarch64 is missing: build it with tools/build_darkos.sh"
  [ "$(type -t pm_finish)" = "function" ] && pm_finish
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

"$GAMEDIR/isaac.aarch64" isaac.segs.bin ./guest main

[ "$(type -t pm_finish)" = "function" ] && pm_finish
exit 0

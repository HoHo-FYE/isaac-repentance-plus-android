# RG52 Mini notes

These are the measurements and settings behind the defaults in
`packaging/IsaacRepentance.sh`.

## Frame pipeline

The GLES calls, the composite and the page flip run on a second thread
(`native_glq.c`): the game keeps building the next pass while the driver
submits and presents the last one. On the RG52 Mini at 960x540 this takes the
frame time from about 30 fps on one thread to about 57 fps with the render
thread.

`ISAAC_NATIVE_GLQ_WINDOW=0` goes back to the old single-thread path.

## VSync

There is no compositor between the game and the panel. With vsync on, a frame
that misses its vblank costs a whole extra interval: 17 ms becomes 33 ms, and
the average falls to about 54 fps. `ISAAC_NATIVE_VSYNC=0` shows the frame as
soon as it is ready. `ISAAC_NATIVE_VSYNC=1` trades the odd tear for perfectly
paced flips.

## Resolution

The game draws at 960x540 and the GPU upscales to the 1280x720 panel. This is
the fastest option on the Mali-G52. `ISAAC_NATIVE_SCALE` changes the internal
scale; 1.0 is the tested default.

## Governors

dArkOS usually runs a port through `sudo perfmax`, but EmulationStation or the
M3 launcher starts the port directly, so no governor setup happens
automatically. The launcher raises the CPU and devfreq governors to
`performance` with `sudo -n` and restores the old values on exit. If `sudo` is
unavailable, the writes fail silently and the game still starts, but at the
`ondemand` floor it can drop to about 13 fps.

## Measured result

Acceptance run of the 1.9.7.20 build on the card, 3 December 2026:

- 300 frames presented, 0 GL errors, no crash;
- launcher exit 0; `sha256sum -c` over the 1 GB folder: every line OK;
- the run is a boot-and-menu test, so its average frame time includes loading
  and is not the steady-state number.

Steady state on the same host code, measured over 1800 frames on the
1.9.7.17 build:

- 16.5-17.6 ms per frame, about 57-60 fps;
- internal 960x540 buffer upscaled to 1280x720;
- render thread on, vsync off.

## Diagnostics

`ISAAC_PERF=1` prints a per-60-frame `[perf]` line with the pass/present split,
CPU use, tick rate and frequencies. Adding `ISAAC_PERF_SAMPLES=1` runs the
200 Hz SIGPROF sampler and writes `prof.txt`. The binary keeps its symbol
table, so `tools/symbolize_prof.py` can name the PCs on a PC.

The shipped launcher sets `ISAAC_PERF=1` and `ISAAC_PERF_SAMPLES=1`, so
`log.txt` and `prof.txt` are written next to the port. Set both to 0 for a
minimal run; `log.txt` and a `crash.txt` dump are still produced if the game
reports an error or dies.

## Known harmless log noise

- `ERROR: Could not queue pageflip: -16` (about 38 times) - the render thread
  occasionally submits while the previous flip is still pending; the frame is
  dropped and the next one is presented.
- `AL lib: (EE) alc_cleanup: 1 device not closed` - OpenAL's cleanup warning
  at exit; the game has already quit.
- Missing language `.a` files - the game probes for optional localizations.
- `XInputGetCapabilitiesEx_proc` missing - the game's XInput path is not used
  on this device; SDL2 handles the pad.

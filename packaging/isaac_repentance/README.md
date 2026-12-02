## Notes

The Binding of Isaac: Repentance+ as native aarch64 code: the game's own
x86-64 executable was translated to C and compiled for the device. There is
no x86 emulator inside.

**The game files are not included.** You must own The Binding of Isaac:
Rebirth with all DLC up to Repentance+, version **1.9.7.17** (Steam
buildid **22878971**). Copy the game's `resources` folder and
`savedatapath.txt` into `isaac_repentance/data/`, so that
`isaac_repentance/data/resources/packed/afterbirthp.a` exists.

On the first run the launcher checks the SHA-256 of the version files and
refuses to start if the copy is from another version; every later run still
confirms that all 22 files exist with the expected sizes. On a mismatch it writes
`WRONG-VERSION.txt` next to `log.txt` with the details. To check all 1.07 GB
instead of just the version files, run once with `ISAAC_VERIFY=full`.

If Steam has a newer build, the exact depot can be downloaded from the Steam
console (`steam://open/console`):

```
download_depot 250900 3353471 6419402182541538861
```

The files appear in `Steam/steamapps/content/app_250900/depot_3353471/`.

Saves are written to `isaac_repentance/saves/` and travel with the card.
Diagnostics are off by default; `ISAAC_PERF=1` and `ISAAC_PERF_SAMPLES=1`
write `log.txt` and `prof.txt` if the game runs slowly.

Thanks to Edmund McMillen, Florian Himsl and Nicalis for the game, and to the
`the-browsing-of-isaac` project for the recompilation pipeline this port is
built on.

## Controls

The game reads the pad directly through SDL2 and `gamecontrollerdb.txt`;
`gptokeyb` is stopped before launch so it does not grab the device.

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

## Compile

The port and the full build instructions are at:

https://github.com/erofey88/the-binding-of-isaac-repentance-plus-native-aarch64-port

The binary is produced from your own copy of the game with the scripts in
`sources/isaac-switch-native/tools/`; see `BUILDING.md` in that repository.

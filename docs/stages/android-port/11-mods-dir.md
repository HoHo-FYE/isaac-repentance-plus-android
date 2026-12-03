# 阶段 11：mod 目录独立到 <files>/mods（2026-12-03）

## 本阶段做了什么

- `game_main.c`：设 `ISAAC_NATIVE_MODS_DIR=<files>/mods`（并 mkdir）。mod 从
  `guest/mods/` 移出到 `<files>/mods/`——T7 会把 guest/ 改为 APK 自解压、可整体
  替换，mod 必须不受牵连。加载逻辑不变（`native_main.c` 的 `seed_mods()`，
  `ISAAC_NATIVE_MODS=1` 已开）。

## 使用方法（真机）

```
adb push 我的mod /sdcard/Android/data/com.isaacrebirth.port/files/mods/我的mod
adb shell chmod -R 0777 /sdcard/Android/data/com.isaacrebirth.port/files/mods
```

重启生效；游戏内 MODS 菜单开关；mod 文件夹放 `disable.it` 即禁用。

**注意**：adb push 建出的目录是 shell:ext_data_rw 770 权限，游戏进程读不了
（启动日志 `ISAAC_NATIVE_MODS: no .../mods/`），push 后必须 `chmod -R 0777`
——与 guest/ 当年的 chdir EACCES 同款坑。

## 如何验证

- 真机推入最小测试 mod（metadata.xml + main.lua，RegisterMod 版本）：
  日志 `mods: 1 enabled (0 off), 4 file entries`、
  `LOADED MOD //mods/testmod/content/`、`Running Lua Script: //mods/testmod/main.lua`
  无 Lua 报错；
- 反例验证：shell 建 770 目录时不 chmod，启动报 `no .../mods/`（挂不上），chmod 后正常。

## 遗留项

- 旧位置 `guest/mods/` 下已有 mod 需手动挪到 `<files>/mods/`。
- 测试 mod（testmod）留在真机上，可删。

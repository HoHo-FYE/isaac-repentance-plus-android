# 阶段 12：mod 安装通道——所有文件访问 + 下载目录（2026-12-03）

## 问题

用户用文件管理器放进 `files/mods/` 的 mod 游戏读不到。根因是 Android 权限模型：
那些目录属主是**文件管理器**（`u0_a270:u0_a270 770`），"其他"位全空；这台机器（HyperOS）
在 FUSE 上强制 POSIX 属主校验——游戏进程、adb shell、甚至游戏自己 chmod 全部被拒
（实测 `chmod` 一律 Operation not permitted，`mv` 也不行）。应用专属目录
（Android/data/<pkg>）对此没有任何豁免。

## 结论（实测矩阵）

| 位置 | MANAGE_EXTERNAL_STORAGE（"所有文件访问"） | 结果 |
|---|---|---|
| `files/mods/`（应用专属目录） | 已授权 | **读不了**（770 目录 opendir 失败） |
| `Download/permtest/`（公共目录，770 目录 + 660 文件，u0_a270 属主） | 已授权 | **opendir/readdir/读文件内容全部 OK** |

即："所有文件访问"在**公共存储**生效，能读任何属主的文件；对**应用专属目录**无效。

## 本阶段做了什么

- `AndroidManifest.xml`：加 `MANAGE_EXTERNAL_STORAGE`（"所有文件访问"）。
- `game_main.c`：`ISAAC_NATIVE_MODS_DIR` 改为 **`/storage/emulated/0/Download/isaac-mods`**
  （启动时自动创建）。mod 从应用专属目录移到公共下载目录，文件管理器怎么放都读得到。
- 移除阶段 11 的 chmod 自修复（fix_perms）——对该场景无效。

## 使用方法

- mod 文件夹放进 **`下载/isaac-mods/`**（文件管理器直接拷，任意权限/属主都行），重启游戏生效
- 前提：游戏有"**所有文件访问**"权限（本机已通过 `appops set ... MANAGE_EXTERNAL_STORAGE allow`
  授予；换机/重装后需在 设置→应用→Isaac Repentance+→权限 里手动打开）
- 旧位置 `files/mods/` 里的 mod 需用**文件管理器**移动到下载目录（游戏和 adb 都动不了它们）

## 如何验证（真机）

- 用户真实 mod 移入 `Download/isaac-mods/` 后启动：日志
  `mods: 5 enabled (0 off), 1164 file entries, 29.9 MB`，逐个 `LOADED MOD`
  （Boss Rush Wave Counter / Color Stat HUD Icons / External Item Descriptions /
  [REP(+)] Enhanced Boss Bars 等），游戏内 MODS 菜单可开关（mod-state 机制不受影响）；
- 权限边界矩阵见上表（专属目录 vs 公共目录对照实测）。

## 遗留项

- 若用户未授"所有文件访问"，mod 目录会是空的（日志 `no .../isaac-mods/`），后续可加
  运行时引导跳设置页（ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION）。
- GoodTrip 等其余 mod 用户可继续往下载目录放。

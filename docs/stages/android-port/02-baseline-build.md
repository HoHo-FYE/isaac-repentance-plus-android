# 阶段 02：上游基线构建跑通（2026-12-03）

## 本阶段做了什么

- 跑通上游完整 8 阶段构建（`build-rg52.cmd --game "D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth"`），总耗时 19 分 23 秒：
  [1] 准备源码 1s → [2] 函数表 0s → [3] 表与内存镜像 3:28 → [4] 函数入口 28s → [5] x86→C 提升 7:22 → [6] 游戏文件索引 15s → [7] 编译二进制 7:48 → [8] 卡目录布局 0s。
- 产物落在 `sources/isaac-switch-native/dist_darkos_rg52mini/`：
  - `ports/isaac-repentance/isaac.aarch64` 54,878,616 B，SHA-256 `AE8E5909…C9090`（与上游发布值不同属预期：调试信息含构建路径，BUILDING.md §3 有说明；以本次 `SHA256SUMS.txt` 为准）；
  - `isaac.segs.bin` 8,811,965 B（与上游完全一致）；
  - `guest/` 22 个文件、1,080,223,160 B（`afterbirthp.a` 被管线重打包菜单页资源，与 Steam 原文件有数 KB 差异属预期）；
  - `libs.aarch64/` 四库齐：libopenal.so.1 / libsndio.so.7.0 / libbsd.so.0 / libmd.so.0；
  - 顶层 `ports/`、`SHA256SUMS.txt`、安装说明齐备。
- 提升出的 C 源与构建中间产物在 `sources/isaac-build/`（工作目录，不入库），这是 T3 改用 NDK 编译的直接输入。

## 如何验证

- 构建输出逐项与 BUILDING.md §3 的清单比对（binary/segs/guest/libs/卡目录结构），segs.bin 大小完全一致，binary 与 guest 差异有文档明示的成因。
- `Get-FileHash` 记录本次 binary 哈希。

## 遗留项

- T2 完成；下一步 T3：把阶段 5 产出的 C 源改用 Android NDK clang 编译为 arm64-v8a 产物（替代 Zig aarch64-linux-gnu）。
- 注：`sources/isaac-build/`、`.tools/`、`dist_darkos_rg52mini/` 均为构建产物/工具，保持不入库。

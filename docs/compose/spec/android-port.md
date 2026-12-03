---
feature: android-port
status: in-progress
updated: 2026-12-03
source: android
---

# Isaac Repentance+ 原生 Android 移植（Android 17 / 无 root / 8e5）

## Report
[Not finalized yet]

## [S1] Problem

目标：在不 root 的 Android 17 设备（用户标注「8e5 处理器」的 arm64 设备）上运行**最新版**《The Binding of Isaac: Repentance+》。

现状与约束：

- 参考项目 `erofey88/isaac-repentance-plus-native-aarch64` 已提供完整管线：把 x86-64 的游戏 EXE 静态重编译为 C，再以 SDL2 + OpenGL ES 3.0 + OpenAL Soft 编译成 aarch64 原生二进制（**内部无任何 x86 模拟器**）。但其目标平台是 AISLPC RG52 Mini（RK3562 / dArkOS / KMSDRM / ALSA），不能直接在 Android 上运行。
- 本地游戏位于 `D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth`，Steam buildid **26934614**，即 v1.9.7.20——与上游要求的游戏版本完全一致，无需升级游戏。
- 构建管线绑定一份**精确的 DRM-free x86-64 PE 镜像**（`isaac-ng.exe.unpacked.exe`，9,349,632 字节，SHA-256 `B29CE1C1929FA263E492ED4131416F43253B71428693C59BB52926785FD79ACE`）。Steam 发行的 `isaac-ng.exe`（9,539,592 字节）是打包形态，**不可替代**该镜像。镜像须由用户通过合法渠道自行取得；本项目不包含、不描述任何去除拷贝保护的手段。
- 项目以 git 管理，工作副本在 `E:\GitHub\tboiPC`（分支 `android`，基于上游 `main`）；每「修复成功或小阶段」提交一次 git，并附阶段说明文档。

## [S2] Design

### S2.1 目标与成功标准

- 运行环境：Android 17，arm64-v8a（8e5 处理器），**无 root**。
- 游戏版本：Repentance+ v1.9.7.20（Steam build 26934614，即本地游戏副本）。
- 成功标准：真机侧载安装 APK 后，可进入游戏、完成整局游玩与存档/读档，退出无残留权限或 root 依赖。

### S2.2 构建输入与前置门槛（G0）

| 输入 | 说明 |
| --- | --- |
| 游戏目录 | `D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth`（含 `resources/`、`savedatapath.txt`） |
| DRM-free PE 镜像 | `isaac-ng.exe.unpacked.exe`，9,349,632 字节，SHA-256 `B29CE1C1…79ACE`，置于游戏目录或同级 |
| 构建主机 | Windows 10/11 x64，16 GB 内存，约 10 GB 磁盘（上游 `build-rg52.cmd` 会自动下载 Python/Zig/Git/上游源/Lua/arm64 sysroot，约 350 MB） |
| Android 侧 | Android SDK/NDK（arm64-v8a）、一台 Android 17 真机用于验收 |

**G0 门槛**：镜像到位并通过 `build-rg52.cmd --check-only` 的镜像校验之前，不启动任何构建/移植工作。合法获取途径仅有：用户合法持有的 DRM-free 同版本副本，或权利人许可。

### S2.3 移植路线

**路线 A（推荐）：原生 APK**

1. 复用上游管线第 1–6 阶段不变：函数表 → 内存镜像 `isaac.segs.bin` → 函数入口 → x86→C 提升 → 游戏文件索引，产物为提升后的 C、`isaac.segs.bin`、`guest/` 资源。
2. 第 7 阶段改道：以 **Android NDK clang**（aarch64-linux-android）编译提升出的 C，替代上游的 Zig（aarch64-linux-gnu）。
3. 宿主层移植：把 RG52 的 KMSDRM/ALSA 宿主替换为 **SDL2 Android 后端 + GLES 3.0 + OpenAL Soft（AAudio）**（SDL2 与 OpenAL Soft 均官方支持 Android）。
4. 第 8 阶段改为 APK 打包（arm64-v8a 单 ABI）。

**路线 B（备选，仅在 A 被否决时修订启用）**：不改宿主，直接打包上游已产出的 Linux aarch64 二进制，在 Android 上经 Termux/proot 运行。宿主层零改动，但不是正常 APP、部署繁琐、依赖 Termux，体验与「无 root 原生运行」的预期不符。

### S2.4 宿主层契约（路线 A）

- 渲染：GLES 3.0；沿用上游做法——内部 960×540 缓冲后放大到设备分辨率（`ISAAC_NATIVE_SCALE`）。
- 音频：OpenAL Soft，Android 后端走 AAudio；对标上游 `ALSOFT_DRIVERS` 等价配置。
- 文件布局（无 root）：全部落在应用私有目录 `getExternalFilesDir()`（即 `/Android/data/<pkg>/files/`），`savedatapath.txt` 指向该目录，`guest/` 解包后放于其下。不申请 `MANAGE_EXTERNAL_STORAGE`、不写系统分区。
- 输入：沿用上游 `gamecontrollerdb.txt` 手柄映射；增加屏幕虚拟手柄（手机场景必需）。
- 生命周期：SDLActivity 的暂停/恢复与音频焦点处理（来电、切后台）。
- 性能：以 `ISAAC_PERF=1`、`log.txt`/`prof.txt` 采样为准（同上游 RG52-NOTES 的测量方法）。

### S2.5 无 root 合规约束

- 仅通过用户侧载安装（「未知来源」授权），不依赖任何 root、Magisk、内核模块或系统分区写入。
- 不引入、不处理任何拷贝保护相关技术；构建只读取用户提供的合法镜像。

### S2.6 Git 与阶段说明文档约定

- 工作分支：`android`（本分支，基于上游 `main`）；不直接修改 `main`。
- 节奏：每「修复成功或小阶段」一个 commit，同 commit 内附阶段说明文档 `docs/stages/android-port/NN-<slug>.md`，内容含：本阶段改了什么、为什么、如何验证、遗留项。
- 上游同步：如需跟进上游更新，以 merge/rebase `origin/main` 单独成 commit，同样附阶段说明。

### S2.7 验证口径

- 每个任务以各自 acceptance 为验收线；功能性验证在 Android 17 真机上做，构建链验证在 Windows 主机上做。
- 性能类验收以 `log.txt` 帧时间（`ISAAC_PERF=1`）为唯一口径，对照上游 RG52 的 16.5–17.6 ms/帧基线。

## [S3] Out of Scope

- `E:\GitHub\tboiPC\tboi.apk`：另一个无关 APP，不是本项目产物或参考实现，不研究、不改动。
- root / 内核补丁 / Chroot 路线（若审批未改选路线 B）。
- x86 或 32 位 Android、iOS、Play 商店上架与分发。
- MOD 生态（REPENTOGON 等）的完整兼容保证。
- 游戏本体、`isaac.aarch64`、`isaac.segs.bin`、`guest/` 及任何游戏衍生文件的再分发。
- 游戏版本升级（当前锁定 v1.9.7.20；上游函数表只覆盖此版本）。

## Tasks

- [x] T1: G0 门槛——取得并校验 DRM-free 镜像 `isaac-ng.exe.unpacked.exe` — acceptance: `build-rg52.cmd --check-only` 镜像校验通过（covers: S2.2）
- [x] T2: 上游基线构建跑通（Linux/aarch64 卡片产物）— acceptance: 8 个阶段全部走完，产出 `isaac.aarch64`、`isaac.segs.bin`、`guest/` 与 `SHA256SUMS.txt`（depends: T1）
- [x] T3: Android NDK 编译链接入 — acceptance: 提升出的 C 以 NDK clang 编为 arm64-v8a 产物，编译链接零错误（covers: S2.3）（depends: T2）
- [x] T4: Android 宿主层（SDL2 Android + GLES3 + OpenAL Soft/AAudio）— acceptance: APK 在 Android 17 真机跑通空场景：窗口、渲染、音频、生命周期正常（covers: S2.4）（depends: T3）
- [x] T5: 游戏内容接入与无 root 文件布局 — acceptance: 真机进入游戏主菜单，资源与存档均读写应用私有目录（covers: S2.4）（depends: T4）
- [ ] T6: 输入与存档闭环 — acceptance: 虚拟手柄/实体手柄可完整游玩一局，杀进程重启后存档保留（covers: S2.4）（depends: T5）
- [ ] T7: APK 打包与 Android 17 适配 — acceptance: arm64-v8a 单 ABI APK 侧载安装运行，无额外权限、无 root（covers: S2.1, S2.5）（depends: T6）
- [ ] T8: 性能调优 — acceptance: 960×540 内部分辨率下平均 ≥57 fps、无 GL 错误，帧时间记录在阶段说明文档（covers: S2.7）（depends: T7）

## Journey log

- `tboi.apk` 一度被当作本项目产物/参考实现排查；用户确认是无关 APP，已移出范围（见 S3）。
- 上游构建把函数表/hook 地址硬绑定到特定 PE 镜像（9,349,632 字节，SHA-256 `B29CE1C1…79ACE`）；Steam 发行 exe（9,539,592 字节）不可替代，且本项目不涉及任何拷贝保护处理——「镜像由用户合法取得」是一开始就要亮明的硬门槛，越晚发现沉没成本越大。
- Android 的 dlopen 只从被加载库自身的 DT_NEEDED 链解析未定义符号：SDL2/OpenAL 先 load 不帮助后 load 的 libisaac.so（`cannot locate symbol "alDeleteBuffers"`）。链接时就写上 `-lSDL2 -lopenal` 让 DT_NEEDED 落盘，是唯一可靠解。

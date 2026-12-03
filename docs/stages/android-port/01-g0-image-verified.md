# 阶段 01：G0 门槛验证通过（2026-12-03）

## 本阶段做了什么

- 验证用户提供的 DRM-free 镜像 `isaac-ng.exe.unpacked.exe`（游戏目录内）：
  - 大小 9,349,632 字节 —— 与 BUILDING.md 要求一致；
  - SHA-256 `B29CE1C1929FA263E492ED4131416F43253B71428693C59BB52926785FD79ACE` —— 完全吻合。
- 跑通上游 `build-rg52.cmd --check-only`：镜像、游戏目录、布局、磁盘、内存检查全部通过（`Checks passed; nothing was built.`）。
- 首次运行顺带装好了构建工具链（`sources/isaac-switch-native/.tools/`）：Python 3.13.18 + pypcode 等 7 个包、Zig 0.17.1、PortableGit 2.56.1.2、上游 the-browsing-of-isaac@22be498c、Lua 5.3.3、Debian bookworm arm64 sysroot（SDL2/EGL/GLES/OpenAL 等 226 文件）、zigcc 驱动。该目录已被上游 .gitignore 忽略，不入库。

## 如何验证

- `Get-FileHash` + `Get-Item` 比对 BUILDING.md 第 0 节表格中的大小与哈希。
- `build-rg52.cmd --check-only --game "D:\Program Files (x86)\Steam\steamapps\common\The Binding of Isaac Rebirth"` 输出 `Game v1.9.7.20; executable, game folder, disk and memory are fine.` 后退出。

## 遗留项

- T1 完成（G0 已满足）；下一步 T2：跑完整 8 阶段基线构建（约 30–45 分钟）。

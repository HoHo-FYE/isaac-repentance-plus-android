# Isaac Repentance+ Android 原生移植 — 项目报告

## 项目概述

本项目将《The Binding of Isaac: Repentance+》v1.9.7.20 通过 AArch64 重编译技术原生移植到 Android 平台，支持虚拟触屏手柄、Mod 加载、完整游戏体验（菜单、商店等）。

**目标设备**: 骁龙 8 Gen 3 (2509FPN0BC) / Android 17，MuMu 模拟器
**架构**: x86 → AArch64 二进制重编译 (recompilation)
**游戏版本**: Repentance+ v1.9.7.20

---

## 技术架构

### 1. 二进制重编译 (Recompilation)

采用 **lift + dispatch** 架构将 x86 游戏二进制转换为 AArch64 可执行代码：

- **Lift 阶段**: 将 x86 指令翻译为 C 代码（`lifted_*.c`），保留原始语义
- **Dispatch 阶段**: 生成间接调用分发表（`dispatch_tbl.c`），处理函数指针和虚表
- **Fastpath**: 关键热路径（如资源查找、归档读取）提供主机原生实现
- **WASM 运行时**: 游戏逻辑运行在自定义 WASM 运行时上，通过 shim 层桥接平台 API

### 2. 文件系统层 (host_shims_fs.c)

游戏的文件 I/O 通过 RAM-FS shim 层实现：
- `fopen`/`fread`/`fwrite`/`fclose` → 内存文件系统
- 归档文件（`.a`）通过 `ArchivedFile::read` 解压读取
- 支持 lazy 加载和窗口缓存（windowed reads）
- CJK 字体重定向：`font/terminus.fnt` → `font/cjk/lanapixel.fnt`

### 3. 虚拟触屏手柄 (native_touchpad.c)

- 将屏幕触控映射为 XInput 手柄输入
- 左摇杆 → WASD 移动
- 右摇杆 → 方向键射击
- 虚拟按键：TAB(地图)、ENT(确认)、Q(主动道具)、E(炸弹)、ALT(切换)
- FPS 叠加层显示帧率

### 4. 中文本地化

**贴图替换方案**:
- 替换 `repentance_zh.a` 归档（12MB mod 版，纯贴图替换）
- 覆盖范围：主菜单、存档选择、游戏内教程、标题画面
- CJK 字体：`font/cjk/lanapixel.fnt` 通过 fopen 层重定向

**翻译表**（mod `config.ini` `[Trans]` 节）:
- 属性名：移速/射速/伤害/射程/弹速/幸运
- 掉落物：红心/魂心/黑心/炸弹/钥匙/金币
- 状态效果：伤害提升/移速降低 等

---

## 实现的功能

### ✅ 已完成
| 功能 | 状态 | 说明 |
|------|------|------|
| 游戏启动 | ✅ | 标题画面、菜单、存档选择正常 |
| 虚拟触屏手柄 | ✅ | WASD 移动、方向键射击、虚拟按键 |
| FPS 叠加层 | ✅ | 右上角显示帧率和帧时间 |
| 中文贴图替换 | ✅ | 菜单/教程/标题全中文 |
| CJK 字体渲染 | ✅ | LanaPixel 字体，无乱码 |
| Mod 加载 | ✅ | Fiend Folio 等 mod 可加载 |
| 游戏内游玩 | ✅ | 可进入游戏、拾取道具、战斗 |
| XInput 过滤 | ✅ | 过滤 uinput-xiaomi 幻影控制器 |

### ⏳ 待完善
| 功能 | 状态 | 说明 |
|------|------|------|
| 动态文本翻译 | ⏳ | 道具描述等走 StringTable，需 hook |
| 全量中文化 | ⏳ | 仅覆盖 mod 贴图，非全量 |
| 真机优化 | ⏳ | 骁龙 8 Gen 3 性能调优 |

---

## 关键技术细节

### 1. XInput 控制器过滤

**问题**: `uinput-xiaomi` 幻影控制器（0 轴 + 0 帽 + 18 按钮）被识别为手柄

**修复**:
- `js_open`: 跳过 0 轴 + 0 帽的设备
- `pad_open`: 同样过滤非手柄设备
- `isaac_touchpad_get`: 仅在有触摸输入时报告连接

### 2. 中文贴图替换

**原理**: 游戏从 `repentance_zh.a` 归档读取资源。替换归档文件即可替换贴图。

**覆盖范围**:
- 标题画面: 以撒的结合 / 忏悔+ / 按开始键
- 主菜单: 新游戏 / 继续游戏 / 联网模式 / 挑战 / 统计数据 / 选项 / 模组
- 存档选择: 选择存档 / 存档1 / 存档2 / 存档3 / 删除存档
- 游戏内教程: 移动 / 攻击 / 炸弹

### 3. StringTable 翻译（待实现）

**问题**: `StringTable::GetString` (VA 0xa271a0) 在 lifted 代码中被内联

**已尝试的 hook 点**:
- `sub_00a272d0` → 调用 `sub_00a0c160(category, language, key)`，未被调用
- `sub_00a27b80` / `sub_00a27f40` → 同样签名，未被调用
- `sub_00a0c160` → 15 个调用点，但参数为空
- `ArchivedFile::read` → 修改解压数据导致崩溃

**mod 的方案**: `inject.bin` 用 `VirtualProtect` 动态 patch 游戏代码

---

## 构建说明

### 环境要求
- Windows 10/11
- Android NDK r27c
- JDK 21
- Python 3.x
- Android SDK 37

### 构建命令
```bash
# Native 编译
python sources/isaac-switch-native/host/build_native.py \
  --profile android \
  --cc <ndk>/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe \
  --upstream <upstream> --out <output>

# APK 打包
python sources/isaac-switch-native/host/android/build_apk.py

# 安装到设备
adb install -r .tools/android-apk/isaac-game.apk
```

### 推送中文贴图
```bash
adb push repentance_zh.a /sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/
```

---

## 项目结构

```
sources/isaac-switch-native/
├── host/
│   ├── android/          # Android 入口、APK 构建
│   ├── native/           # 平台原生代码
│   │   ├── native_window_sdl.c    # SDL 窗口、XInput、手柄
│   │   ├── native_touchpad.c      # 虚拟触屏手柄
│   │   ├── native_glyphs.c        # 字体渲染
│   │   └── native_main.c          # 主入口
│   ├── patches/          # 游戏补丁
│   │   └── 0019-cjk-font-redirect.patch  # CJK 字体重定向
│   └── build_native.py   # 构建脚本
├── .tools/               # 构建工具（不提交）
└── docs/stages/          # 阶段文档
    └── android-port/
        └── 19-texture-replacement-cn.md  # 中文贴图替换
```

---

## 测试验证

### MuMu 模拟器
- ✅ 游戏启动正常
- ✅ 菜单/存档/教程中文显示
- ✅ 虚拟手柄操控正常
- ✅ FPS 叠加层显示

### 真机 (2509FPN0BC)
- ✅ 游戏启动正常
- ✅ 中文贴图显示
- ✅ 虚拟手柄操控正常
- ⏳ 性能调优中

---

## 遗留项

1. **动态文本翻译**: 道具描述等走 StringTable，需要找到正确的 hook 点
2. **全量中文化**: 仅覆盖 mod 贴图，非全量翻译
3. **性能优化**: 骁龙 8 Gen 3 上的帧率和功耗优化
4. **Mod 兼容性**: 更多 mod 的兼容性测试

---

## 致谢

- **上游项目**: `erofey88/isaac-repentance-plus-native-aarch64`
- **中文 mod**: `cn_rep+_3568677664`（贴图替换 + 翻译表）
- **游戏开发商**: Nicalis / Edmund McMillen

# Android 构建工具安装指南

## 需要的工具

| 工具 | 版本 | 大小 | 用途 |
|------|------|------|------|
| Android NDK | r27c | ~2GB | AArch64 交叉编译 |
| Android SDK | 37.0 | ~500MB | APK 打包工具 |
| JDK | 21 | ~300MB | Java 编译（javac, d8） |
| Python | 3.x | - | 构建脚本 |

## 安装步骤

### 1. 创建 .tools 目录

```bash
mkdir -p .tools
```

### 2. 下载 Android NDK r27c

```bash
# Windows
curl -L -o .tools/android-ndk-r27c.zip https://dl.google.com/android/repository/android-ndk-r27c-windows.zip
# 解压
cd .tools && unzip android-ndk-r27c.zip && mv android-ndk-r27c android-ndk-r27c
```

或手动下载: https://developer.android.com/ndk/downloads

### 3. 下载 Android SDK

需要以下组件:
- Build Tools 37.0.0
- Platforms android-37.0

```bash
# 使用 sdkmanager
sdkmanager "platforms;android-37.0" "build-tools;37.0.0"
```

或手动下载: https://developer.android.com/studio

### 4. 下载 JDK 21

```bash
# Windows
curl -L -o .tools/jdk-21.zip https://download.oracle.com/java/21/archive/jdk-21.0.12.1_windows-x64_bin.zip
```

或手动下载: https://www.oracle.com/java/technologies/downloads/

### 5. 下载 SDL2

```bash
curl -L -o .tools/SDL2-2.26.5.zip https://www.libsdl.org/release/SDL2-devel-2.26.5-VC.zip
```

## 目录结构

```
.tools/
├── android-ndk-r27c/
│   └── toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe
├── android-sdk/
│   ├── platforms/android-37.0/android.jar
│   └── build-tools/37.0.0/
│       ├── aapt2.exe
│       ├── d8.bat
│       ├── zipalign.exe
│       └── apksigner.bat
├── android-deps/
│   ├── include/
│   └── lib/
├── SDL2-2.26.5/
│   └── android-project/
└── jdk-21.0.12.1/
    └── bin/javac.exe
```

## 验证安装

```bash
# 检查 NDK
.tools/android-ndk-r27c/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe --version

# 检查 SDK
ls .tools/android-sdk/platforms/android-37.0/android.jar

# 检查 JDK
.tools/jdk-21.0.12.1/bin/javac.exe -version
```

## 运行构建

```bash
# Windows CMD
build_android.bat

# 或 Python
python build_android.py
```

## 常见问题

### Q: 工具太大，能否只下载部分？
A: NDK 是必需的（交叉编译），SDK 和 JDK 可以用系统已安装的版本，只需在脚本中修改路径。

### Q: 支持 Linux/Mac 吗？
A: 当前脚本针对 Windows。Linux/Mac 需要修改 NDK/SDK/JDK 路径。

### Q: 游戏文件从哪里获取？
A: 需要你自己的游戏副本（Steam 购买），脚本会提示选择游戏目录。

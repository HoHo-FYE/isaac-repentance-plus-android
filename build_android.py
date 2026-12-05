#!/usr/bin/env python3
"""Isaac Repentance+ Android 构建脚本

用法:
    python build_android.py [游戏目录]
    
    游戏目录: 包含 isaac-ng.exe 和 resources/ 的目录
             不指定则弹出目录选择对话框

流程: 游戏文件 → 静态重编译 → 应用补丁 → 打包APK
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE
TOOLS = REPO / ".tools"
BUILD_OUT = REPO / "build"
UPSTREAM = BUILD_OUT / "browsing-port" / "repo"
NATIVE_OUT = BUILD_OUT / "browsing-android"

# 工具路径（相对）
NDK = TOOLS / "android-ndk-r27c"
SDK = TOOLS / "android-sdk"
JDK = Path(r"C:\Program Files\Java\jdk-21.0.12.1")
PYTHON = sys.executable

# 游戏文件检查
GAME_FILES = ["isaac-ng.exe"]
GAME_DIRS = ["resources/packed", "resources/scripts"]


def check_tools() -> bool:
    """检查构建工具是否可用。"""
    print("\n=== 检查构建工具 ===\n")
    
    checks = [
        ("Android NDK", NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"),
        ("Android SDK", SDK / "platforms/android-37.0/android.jar"),
        ("JDK 21", JDK / "bin/javac.exe"),
    ]
    
    ok = True
    for name, path in checks:
        if path.exists():
            print(f"  [√] {name}: {path}")
        else:
            print(f"  [×] {name}: {path} (未找到)")
            ok = False
    
    return ok


def select_game_dir() -> Path | None:
    """选择游戏目录。"""
    print("\n=== 选择游戏目录 ===\n")
    
    # 尝试弹出目录选择对话框
    try:
        import tkinter as tk
        from tkinter import filedialog
        root = tk.Tk()
        root.withdraw()
        root.attributes('-topmost', True)
        game_dir = filedialog.askdirectory(
            title="选择游戏目录（包含 isaac-ng.exe）",
            mustexist=True
        )
        root.destroy()
        if game_dir:
            return Path(game_dir)
    except Exception as e:
        print(f"  对话框失败: {e}")
    
    # 回退到命令行输入
    game_dir = input("  请输入游戏目录路径: ").strip()
    if game_dir:
        return Path(game_dir)
    return None


def check_game_dir(game_dir: Path) -> bool:
    """检查游戏目录。"""
    print(f"\n=== 检查游戏目录 ===\n")
    print(f"  目录: {game_dir}")
    
    ok = True
    for f in GAME_FILES:
        if (game_dir / f).exists():
            print(f"  [√] {f}")
        else:
            print(f"  [×] {f} (未找到)")
            ok = False
    
    for d in GAME_DIRS:
        if (game_dir / d).exists():
            print(f"  [√] {d}/")
        else:
            print(f"  [×] {d}/ (未找到)")
            ok = False
    
    return ok


def run(cmd: list, cwd: Path | None = None) -> bool:
    """运行命令。"""
    print(f"  $ {' '.join(str(c) for c in cmd)}")
    r = subprocess.run(
        [str(c) for c in cmd],
        cwd=str(cwd) if cwd else None,
        capture_output=True,
        text=True
    )
    if r.returncode:
        print(f"  [错误] 返回码: {r.returncode}")
        if r.stdout:
            print(f"  stdout: {r.stdout[-500:]}")
        if r.stderr:
            print(f"  stderr: {r.stderr[-500:]}")
        return False
    return True


def prepare_upstream(game_dir: Path) -> bool:
    """准备 upstream 检出。"""
    print("\n=== [1/5] 准备 upstream 检出 ===\n")
    
    # 清理旧目录
    if UPSTREAM.exists():
        print("  清理旧的 upstream 目录...")
        shutil.rmtree(UPSTREAM)
    
    # 创建目录结构
    (UPSTREAM / "output/recomp/lift/gu").mkdir(parents=True, exist_ok=True)
    (UPSTREAM / "output/recomp/host").mkdir(parents=True, exist_ok=True)
    (UPSTREAM / "tools").mkdir(parents=True, exist_ok=True)
    
    # 复制游戏 PE 文件
    print("  复制游戏 PE 文件...")
    shutil.copy2(game_dir / "isaac-ng.exe", UPSTREAM / "tools/isaac-ng.unpacked.exe")
    
    # 复制游戏资源
    print("  复制游戏资源...")
    shutil.copytree(game_dir / "resources", UPSTREAM / "resources", dirs_exist_ok=True)
    
    # 复制 upstream 工具
    upstream_src = REPO / "sources/isaac-build/upstream"
    if upstream_src.exists():
        print("  复制 upstream 工具...")
        if (upstream_src / "scripts").exists():
            shutil.copytree(upstream_src / "scripts", UPSTREAM / "scripts", dirs_exist_ok=True)
        if (upstream_src / "tools").exists():
            shutil.copytree(upstream_src / "tools", UPSTREAM / "tools", dirs_exist_ok=True)
    
    print("  [√] upstream 检出准备完成")
    return True


def run_upstream_steps() -> bool:
    """运行 upstream 步骤 (lift + dispatch)。"""
    print("\n=== [2/5] 运行 upstream 步骤 (lift + dispatch) ===\n")
    
    os.environ["ISAAC_CALL_SLIM"] = "0"
    
    script = REPO / "sources/isaac-switch-native/host/upstream_steps.py"
    return run([PYTHON, str(script), "patch", str(UPSTREAM)], cwd=UPSTREAM)


def build_native() -> bool:
    """编译 native 代码。"""
    print("\n=== [3/5] 编译 native 代码 ===\n")
    
    cc = NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    script = REPO / "sources/isaac-switch-native/host/build_native.py"
    
    return run([
        PYTHON, str(script),
        "--profile", "android",
        "--cc", str(cc),
        "--upstream", str(UPSTREAM),
        "--out", str(NATIVE_OUT),
    ])


def build_apk() -> bool:
    """打包 APK。"""
    print("\n=== [4/5] 打包 APK ===\n")
    
    os.environ["JAVA_HOME"] = str(JDK)
    script = REPO / "sources/isaac-switch-native/host/android/build_apk.py"
    
    return run([PYTHON, str(script)])


def copy_cn_texture(game_dir: Path) -> None:
    """复制中文贴图。"""
    print("\n=== [5/5] 复制中文贴图 ===\n")
    
    # 查找中文贴图
    cn_texture = None
    candidates = [
        game_dir / ".." / ".." / ".." / ".." / "Steam/steamapps/common/The Binding of Isaac Rebirth/mods/cn_rep+_3568677664/repentance_zh.a",
        REPO / "resources/repentance_zh.a",
    ]
    
    for c in candidates:
        if c.exists():
            cn_texture = c
            break
    
    if cn_texture:
        print(f"  找到中文贴图: {cn_texture}")
        dst = TOOLS / "android-apk/repentance_zh.a"
        shutil.copy2(cn_texture, dst)
        print(f"  [√] 已复制到: {dst}")
    else:
        print("  [!] 未找到中文贴图，跳过")


def main():
    parser = argparse.ArgumentParser(description="Isaac Repentance+ Android 构建脚本")
    parser.add_argument("game_dir", nargs="?", help="游戏目录路径")
    args = parser.parse_args()
    
    print("\n" + "=" * 50)
    print("  Isaac Repentance+ Android 构建工具")
    print("=" * 50)
    
    # 检查工具
    if not check_tools():
        print("\n[错误] 构建工具不完整，请检查 .tools 目录")
        sys.exit(1)
    
    # 选择游戏目录
    if args.game_dir:
        game_dir = Path(args.game_dir)
    else:
        game_dir = select_game_dir()
    
    if not game_dir or not game_dir.exists():
        print("\n[错误] 未选择游戏目录")
        sys.exit(1)
    
    # 检查游戏目录
    if not check_game_dir(game_dir):
        print("\n[错误] 游戏目录不完整")
        sys.exit(1)
    
    # 执行构建步骤
    steps = [
        ("准备 upstream 检出", lambda: prepare_upstream(game_dir)),
        ("运行 upstream 步骤", run_upstream_steps),
        ("编译 native 代码", build_native),
        ("打包 APK", build_apk),
    ]
    
    for name, step in steps:
        if not step():
            print(f"\n[错误] 步骤失败: {name}")
            sys.exit(1)
    
    # 复制中文贴图
    copy_cn_texture(game_dir)
    
    # 完成
    print("\n" + "=" * 50)
    print("  构建完成！")
    print("=" * 50)
    print(f"\nAPK 文件: {TOOLS / 'android-apk' / 'isaac-game.apk'}")
    print(f"\n安装命令:")
    print(f'  adb install -r "{TOOLS / "android-apk" / "isaac-game.apk"}"')
    print(f"\n推送中文贴图:")
    print(f'  adb push "{TOOLS / "android-apk" / "repentance_zh.a"}" /sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/')


if __name__ == "__main__":
    main()

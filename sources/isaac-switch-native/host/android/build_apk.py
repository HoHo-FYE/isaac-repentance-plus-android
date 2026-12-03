#!/usr/bin/env python3
"""Package the smoke-scene APK: SDL2 + OpenAL Soft + GLES3 host on Android.

    python host/android/build_apk.py [--keystore PATH]

Steps: NDK clang builds libmain.so (smoke_main.c), javac compiles the SDL2
Java glue + MainActivity against android.jar, d8 makes classes.dex, aapt2
links the manifest into a base APK, the zip gets the arm64-v8a libraries,
zipalign + apksigner produce the installable APK. No Gradle.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent          # host/android
REPO = HERE.parent.parent                       # isaac-switch-native
TOOLS = REPO / ".tools"
NDK = TOOLS / "android-ndk-r27c"
PREBUILT = NDK / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64"
CLANG = PREBUILT / "bin" / "clang.exe"
SDK = TOOLS / "android-sdk"
BUILD_TOOLS = SDK / "build-tools" / "37.0.0"
ANDROID_JAR = SDK / "platforms" / "android-37.0" / "android.jar"
DEPS = TOOLS / "android-deps"
SDL_JAVA = TOOLS / "SDL2-2.26.5" / "android-project" / "app" / "src" / "main" / "java"

API = "26"                     # minSdk; NDK target
OUT = TOOLS / "android-apk"


def run(cmd: list, **kw):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit("FAILED: %s\n%s%s" % (cmd[0], r.stdout[-4000:], r.stderr[-4000:]))
    return r


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keystore", type=Path, default=OUT / "debug.keystore")
    args = ap.parse_args()

    for p in (CLANG, ANDROID_JAR, DEPS / "lib" / "libSDL2.so"):
        if not p.exists():
            sys.exit("missing %s" % p)
    OUT.mkdir(parents=True, exist_ok=True)
    obj = OUT / "obj"
    obj.mkdir(exist_ok=True)

    # 1. libmain.so: the game entry (game_main.c) against the recompiled game.
    #    libisaac.so comes from build_native.py --profile android; SDL2/OpenAL
    #    resolve at load time from the libraries packed next to it.
    isaac_so = Path(r"E:\GitHub\tboiPC\sources\isaac-build\out\browsing-android\android\libisaac.so")
    if not isaac_so.exists():
        sys.exit("missing %s (run build_native.py --profile android)" % isaac_so)
    main_so = obj / "libmain.so"
    run([CLANG, "--target=aarch64-linux-android" + API,
         "-shared", "-fPIC", "-O2",
         "-I", DEPS / "include" / "SDL2", "-I", DEPS / "include",
         HERE / "game_main.c", "-o", main_so,
         "-L", DEPS / "lib", "-L", isaac_so.parent,
         "-lisaac", "-lSDL2", "-llog", "-lm",
         "-Wl,-z,max-page-size=16384"])

    # 2. classes.dex: SDL2's org.libsdl.app glue + our MainActivity.
    java_srcs = sorted((SDL_JAVA / "org").rglob("*.java")) + [HERE / "MainActivity.java"]
    classes = OUT / "classes"
    shutil.rmtree(classes, ignore_errors=True)
    classes.mkdir()
    run(["javac", "--release", "11", "-classpath", ANDROID_JAR,
         "-d", classes] + java_srcs)
    run([BUILD_TOOLS / "d8.bat", "--release", "--output", OUT] + sorted(classes.rglob("*.class")))
    dex = OUT / "classes.dex"
    if not dex.exists():
        sys.exit("d8 produced no classes.dex")

    # 3. base APK from the manifest (literal labels, no resources).
    base = OUT / "base.apk"
    run([BUILD_TOOLS / "aapt2.exe", "link",
         "-o", base,
         "-I", ANDROID_JAR,
         "--manifest", HERE / "AndroidManifest.xml",
         "--min-sdk-version", API,
         "--target-sdk-version", "37"])

    # 4. add classes.dex + arm64-v8a libraries.
    unaligned = OUT / "unaligned.apk"
    shutil.copy2(base, unaligned)
    libs = {
        "lib/arm64-v8a/libSDL2.so": DEPS / "lib" / "libSDL2.so",
        "lib/arm64-v8a/libopenal.so": DEPS / "lib" / "libopenal.so",
        "lib/arm64-v8a/libisaac.so": isaac_so,
        "lib/arm64-v8a/libmain.so": main_so,
    }
    with zipfile.ZipFile(unaligned, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(dex, "classes.dex")
        for arc, src in libs.items():
            z.write(src, arc)

    # 5. align + sign.
    aligned = OUT / "aligned.apk"
    run([BUILD_TOOLS / "zipalign.exe", "-f", "4", unaligned, aligned])
    ks = args.keystore
    if not ks.exists():
        run(["keytool", "-genkeypair", "-keystore", ks, "-storepass", "android",
             "-keypass", "android", "-alias", "androiddebugkey",
             "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
             "-dname", "CN=Isaac Port Debug"])
    final = OUT / "isaac-game.apk"
    run([BUILD_TOOLS / "apksigner.bat", "sign",
         "--ks", ks, "--ks-pass", "pass:android", "--key-pass", "pass:android",
         "--out", final, aligned])
    run([BUILD_TOOLS / "apksigner.bat", "verify", "--print-certs", final])
    print("\nAPK:", final, "(%.1f MB)" % (final.stat().st_size / 1048576))
    return 0


if __name__ == "__main__":
    sys.exit(main())

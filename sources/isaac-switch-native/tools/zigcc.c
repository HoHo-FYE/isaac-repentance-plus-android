/* zigcc - a gcc-compatible driver for `zig cc`, so that build_native.py's
 * single-string --cc ("gcc", "aarch64-linux-gnu-gcc", ...) can be Zig's clang.
 *
 * Zig has no standalone cc: the compiler is the `cc` subcommand. Windows
 * starts no .cmd through CreateProcess, so a real .exe is the portable way:
 *
 *     zig cc -target x86_64-windows-gnu -O2 -o zigcc.exe tools/zigcc.c
 *     set ZIG=D:\tools\zig\zig.exe
 *     python host/build_native.py --profile darkos --cc tools/bin/zigcc.exe ...
 *
 * Every argument is passed through unchanged; the exit code is Zig's.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static size_t quote(char *dst, size_t cap, const char *arg) {
    size_t need = 3;                     /* two quotes and the terminator */
    for (const char *p = arg; *p; ++p) need += (*p == '"' ? 2 : 1);
    if (need > cap) return 0;
    char *d = dst;
    *d++ = '"';
    for (const char *p = arg; *p; ++p) {
        if (*p == '"') *d++ = '\\';
        *d++ = *p;
    }
    *d++ = '"';
    *d = 0;
    return (size_t)(d - dst);
}

int main(int argc, char **argv) {
    const char *zig = getenv("ZIG");
    if (!zig || !*zig) zig = "zig";
    const char *target = getenv("ZIG_TARGET");   /* e.g. aarch64-linux-gnu */

    size_t cap = 4096;
    for (int i = 0; i < argc; ++i) cap += 3 * strlen(argv[i]) + 8;
    char *cmd = malloc(cap);
    if (!cmd) return 2;

    size_t n = quote(cmd, cap, zig);
    cmd[n++] = ' ';
    n += quote(cmd + n, cap - n, "cc");
    if (target && *target) {
        cmd[n++] = ' ';
        n += quote(cmd + n, cap - n, "-target");
        cmd[n++] = ' ';
        n += quote(cmd + n, cap - n, target);
    }
    for (int i = 1; i < argc; ++i) {
        cmd[n++] = ' ';
        n += quote(cmd + n, cap - n, argv[i]);
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "zigcc: cannot run %s (error %lu)\n", zig, GetLastError());
        return 127;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
}

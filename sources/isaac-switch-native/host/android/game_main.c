/* T5 game entry: the real game through libisaac.so on Android.
 *
 * SDLActivity calls SDL_main with argv[1] = the app's external files dir
 * (MainActivity.getArguments()). Everything the game touches lives under it,
 * no root and no shared storage (S2.4):
 *
 *   <files>/isaac.segs.bin   the memory image (8.8 MB)
 *   <files>/guest/           the instance dir (resources/ + savedatapath.txt)
 *   <files>/saves/           ISAAC_SAVE_DIR - options.ini and the save files
 *   <files>/shots/           ISAAC_NATIVE_SHOT_DIR
 *   <files>/crash.txt        ISAAC_CRASH_LOG
 *   <files>/gamecontrollerdb.txt
 *
 * The arguments mirror the dArkOS launcher: isaac.segs.bin, the instance dir
 * and the "main" stage; the launcher's env block becomes setenv() calls here.
 * T7 replaces the external provisioning with a first-run extraction from the
 * APK's assets into the same layout.
 */
#include <SDL.h>
#include <android/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IsaacPort", __VA_ARGS__)

int isaac_native_main(int argc, char **argv);

static char segs[1024], guest[1024], saves[1024], shots[1024], mods[1024], pad[1024], crash[1024], logfile[1024];

int SDL_main(int argc, char *argv[]) {
    if (argc < 2 || !argv[1] || !*argv[1]) {
        LOGI("usage: SDL_main <files-dir>");
        return 1;
    }
    const char *base = argv[1];
    snprintf(segs, sizeof segs, "%s/isaac.segs.bin", base);
    snprintf(guest, sizeof guest, "%s/guest", base);
    snprintf(saves, sizeof saves, "%s/saves", base);
    snprintf(shots, sizeof shots, "%s/shots", base);
    /* Mods live in the shared Download/isaac-mods: a file manager drops
     * folders there and "All files access" (MANAGE_EXTERNAL_STORAGE) lets the
     * game read them even when owned by the file manager -- the app-specific
     * dir is stricter: foreign-owned nodes stay unreadable there. */
    snprintf(mods, sizeof mods, "%s/isaac-mods",
             "/storage/emulated/0/Download");
    snprintf(pad, sizeof pad, "%s/gamecontrollerdb.txt", base);
    snprintf(crash, sizeof crash, "%s/crash.txt", base);
    snprintf(logfile, sizeof logfile, "%s/log.txt", base);
    mkdir(saves, 0755);
    mkdir(shots, 0755);
    mkdir("/storage/emulated/0/Download", 0755);
    mkdir(mods, 0755);

    /* The [native] diagnostics go to stdout/stderr, which Android discards.
     * Teed into <files>/log.txt like the dArkOS launcher does. */
    FILE *log = fopen(logfile, "w");
    if (log) {
        setvbuf(log, NULL, _IOLBF, 0);
        dup2(fileno(log), 1);
        dup2(fileno(log), 2);
    }

    /* The IsaacRepentance.sh env block, in setenv form. ISAAC_NATIVE_WINDOW=1
     * makes native_gl.c create the SDL2 window and switches the host clock to
     * wall time; the gamepad database must stay absolute (the game chdirs). */
    setenv("ISAAC_SAVE_DIR", saves, 1);
    setenv("ISAAC_NATIVE_WINDOW", "1", 1);
    setenv("ISAAC_NATIVE_MODS", "1", 1);
    /* Mods live in <files>/mods, outside guest/: the instance dir is
     * replaceable (T7 self-extracts it from the APK) and must not own them. */
    setenv("ISAAC_NATIVE_MODS_DIR", mods, 1);
    setenv("ISAAC_GAMECONTROLLERDB", pad, 1);
    setenv("ISAAC_NATIVE_SHOT_DIR", shots, 1);
    setenv("ISAAC_CRASH_LOG", crash, 1);
    setenv("ISAAC_LOG_TIME", "1", 1);
    /* Phones have no pad: the on-screen overlay feeds the XInput state
     * (native_touchpad.c). Set to 0 to hide it when a real pad is attached. */
    setenv("ISAAC_TOUCHPAD", "1", 0);

    /* The game's surface follows the screen, asked of the display here (no
     * Java metrics, no per-device constant): 540 rows keep the PC view's 270
     * points at scale 2, the columns take the screen's aspect. The same
     * variable sizes the FBO (native_gl.c) and the engine's window (patch
     * 0008), so the blit fills the screen. 960x540 (16:9) is the fallback. */
    int sw = 960, sh = 540;
    SDL_DisplayMode mode;
    memset(&mode, 0, sizeof mode);
    if (SDL_Init(SDL_INIT_VIDEO) == 0 && SDL_GetCurrentDisplayMode(0, &mode) == 0 &&
        mode.w > 0 && mode.h > 0) {
        int aw = mode.w > mode.h ? mode.w : mode.h;
        int ah = mode.w > mode.h ? mode.h : mode.w;
        sw = (int)(((long long)aw * 540 + ah / 2) / ah) & ~1;
        if (sw < 960) sw = 960;
        if (sw > 1440) sw = 1440;
    }
    char surface[32];
    snprintf(surface, sizeof surface, "%dx%d", sw, sh);
    setenv("ISAAC_NATIVE_SURFACE", surface, 1);
    LOGI("game: screen %dx%d -> surface %s", mode.w, mode.h, surface);

    /* Options -> Fullscreen switches the engine's window (patch 0008):
     * windowed is the game's own 960x540 (480x270 points, 16:9, letterboxed
     * on a wide screen), full screen is the surface -- the phone's aspect
     * fills the display (1174x540: 587x270 points on this phone). */
    setenv("ISAAC_NATIVE_WINDOWED_VIEW", "960x540", 1);
    LOGI("game: windowed view 960x540, full screen %s", surface);

    char *gargv[] = { "isaac", segs, guest, "main", NULL };
    LOGI("game: segs=%s", segs);
    LOGI("game: guest=%s", guest);
    int rc = isaac_native_main(4, gargv);
    LOGI("game: isaac_native_main returned %d", rc);
    return rc;
}

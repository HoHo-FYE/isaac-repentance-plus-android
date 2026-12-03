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

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IsaacPort", __VA_ARGS__)

int isaac_native_main(int argc, char **argv);

static char segs[1024], guest[1024], saves[1024], shots[1024], pad[1024], crash[1024];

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
    snprintf(pad, sizeof pad, "%s/gamecontrollerdb.txt", base);
    snprintf(crash, sizeof crash, "%s/crash.txt", base);
    mkdir(saves, 0755);
    mkdir(shots, 0755);

    /* The IsaacRepentance.sh env block, in setenv form. ISAAC_NATIVE_WINDOW=1
     * makes native_gl.c create the SDL2 window and switches the host clock to
     * wall time; the gamepad database must stay absolute (the game chdirs). */
    setenv("ISAAC_SAVE_DIR", saves, 1);
    setenv("ISAAC_NATIVE_WINDOW", "1", 1);
    setenv("ISAAC_NATIVE_MODS", "1", 1);
    setenv("ISAAC_GAMECONTROLLERDB", pad, 1);
    setenv("ISAAC_NATIVE_SHOT_DIR", shots, 1);
    setenv("ISAAC_CRASH_LOG", crash, 1);
    setenv("ISAAC_LOG_TIME", "1", 1);

    char *gargv[] = { "isaac", segs, guest, "main", NULL };
    LOGI("game: segs=%s", segs);
    LOGI("game: guest=%s", guest);
    int rc = isaac_native_main(4, gargv);
    LOGI("game: isaac_native_main returned %d", rc);
    return rc;
}

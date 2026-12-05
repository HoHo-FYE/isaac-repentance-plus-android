#define _GNU_SOURCE 1
/* Interactive window for the Linux/PortMaster (aarch64, KMSDRM) build:
 * SDL2 with an OpenGL ES 3.0 context instead of the GLFW/EGL one in
 * native_window.c. Compiled for the "darkos" profile only.
 *
 * What it does:
 *   - SDL_Init(VIDEO | GAMECONTROLLER | JOYSTICK | EVENTS);
 *   - an ES 3.0 context, full screen desktop on aarch64 (or with
 *     PORTMASTER_FULLSCREEN=1), windowed otherwise;
 *   - the game draws into a 960x540 FBO (its own surface size), which is
 *     aspect-scaled to the real drawable (1280x720 on the RG52 Mini) with
 *     black bars when the screen is not 16:9;
 *   - keys reach the game as Win32 messages (virtual key + set-1 scancode),
 *     the same codes the GLFW backend and explore.mjs use;
 *   - the first SDL game controller answers the game's own XInput path
 *     (dead zone 8000), and Start+Back asks the game to quit.
 *
 * The environment is the one PortMaster and the native host already use:
 *   PORTMASTER_FULLSCREEN=1   full screen desktop
 *   ISAAC_NATIVE_WINDOW=1     native_gl.c creates this window (required)
 *   ISAAC_GAMECONTROLLERDB    path to gamecontrollerdb.txt (default:
 *                             ./gamecontrollerdb.txt, then the SDL DB)
 *   ISAAC_NATIVE_FPS=60       pacing already handled by native_gl.c
 */
#include <SDL.h>
#include <GLES3/gl3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "isaac_host.h"

#include "native_touchpad.h"

void isaac_input_key(uint32_t vk, uint32_t scancode, int extended, int down);
void isaac_native_request_quit(void);
uint32_t isaac_native_game_tick(void);
void isaac_native_drawable_size(int *w, int *h);   /* the engine's view (native_gl.c) */

static SDL_Window *g_win;
static SDL_GLContext g_ctx;
static SDL_GameController *g_pad;
static SDL_JoystickID g_pad_id = -1;
/* No game controller mapping for the device: read it as a plain joystick and
 * translate the usual Linux pad layout into XInput bits. Without this a
 * handheld whose GUID is missing from every DB reports no pad at all. */
static SDL_Joystick *g_js;
static SDL_JoystickID g_js_id = -1;
static int g_draw_w, g_draw_h;
static int g_quit_seen;

/* The game's surface: the size native_gl.c asks for (ISAAC_NATIVE_SURFACE,
 * 960x540 by default; wider on a wider screen). */
static GLuint g_fbo, g_fbo_tex, g_fbo_depth;
static int g_fw, g_fh;
static int g_fbo_ok;

/* PS/2 set-1 scancodes and Win32 virtual keys, as the GLFW backend sends
 * them. SDL scancodes are USB HID usages, so the map is explicit. */
static const struct { SDL_Scancode sc; uint8_t vk, code, ext; } KEYMAP[] = {
    {SDL_SCANCODE_RETURN, 0x0D, 0x1C, 0}, {SDL_SCANCODE_KP_ENTER, 0x0D, 0x1C, 1},
    {SDL_SCANCODE_ESCAPE, 0x1B, 0x01, 0}, {SDL_SCANCODE_SPACE, 0x20, 0x39, 0},
    {SDL_SCANCODE_TAB, 0x09, 0x0F, 0}, {SDL_SCANCODE_BACKSPACE, 0x08, 0x0E, 0},
    {SDL_SCANCODE_DELETE, 0x2E, 0x53, 1}, {SDL_SCANCODE_INSERT, 0x2D, 0x52, 1},
    {SDL_SCANCODE_HOME, 0x24, 0x47, 1}, {SDL_SCANCODE_END, 0x23, 0x4F, 1},
    {SDL_SCANCODE_PAGEUP, 0x21, 0x49, 1}, {SDL_SCANCODE_PAGEDOWN, 0x22, 0x51, 1},
    {SDL_SCANCODE_UP, 0x26, 0x48, 1}, {SDL_SCANCODE_DOWN, 0x28, 0x50, 1},
    {SDL_SCANCODE_LEFT, 0x25, 0x4B, 1}, {SDL_SCANCODE_RIGHT, 0x27, 0x4D, 1},
    {SDL_SCANCODE_LSHIFT, 0x10, 0x2A, 0}, {SDL_SCANCODE_RSHIFT, 0x10, 0x36, 0},
    {SDL_SCANCODE_LCTRL, 0x11, 0x1D, 0}, {SDL_SCANCODE_RCTRL, 0x11, 0x1D, 1},
    {SDL_SCANCODE_LALT, 0x12, 0x38, 0},
    {SDL_SCANCODE_A, 0x41, 0x1E, 0}, {SDL_SCANCODE_B, 0x42, 0x30, 0},
    {SDL_SCANCODE_C, 0x43, 0x2E, 0}, {SDL_SCANCODE_D, 0x44, 0x20, 0},
    {SDL_SCANCODE_E, 0x45, 0x12, 0}, {SDL_SCANCODE_F, 0x46, 0x21, 0},
    {SDL_SCANCODE_G, 0x47, 0x22, 0}, {SDL_SCANCODE_H, 0x48, 0x23, 0},
    {SDL_SCANCODE_I, 0x49, 0x17, 0}, {SDL_SCANCODE_J, 0x4A, 0x24, 0},
    {SDL_SCANCODE_K, 0x4B, 0x25, 0}, {SDL_SCANCODE_L, 0x4C, 0x26, 0},
    {SDL_SCANCODE_M, 0x4D, 0x32, 0}, {SDL_SCANCODE_N, 0x4E, 0x31, 0},
    {SDL_SCANCODE_O, 0x4F, 0x18, 0}, {SDL_SCANCODE_P, 0x50, 0x19, 0},
    {SDL_SCANCODE_Q, 0x51, 0x10, 0}, {SDL_SCANCODE_R, 0x52, 0x13, 0},
    {SDL_SCANCODE_S, 0x53, 0x1F, 0}, {SDL_SCANCODE_T, 0x54, 0x14, 0},
    {SDL_SCANCODE_U, 0x55, 0x16, 0}, {SDL_SCANCODE_V, 0x56, 0x2F, 0},
    {SDL_SCANCODE_W, 0x57, 0x11, 0}, {SDL_SCANCODE_X, 0x58, 0x2D, 0},
    {SDL_SCANCODE_Y, 0x59, 0x15, 0}, {SDL_SCANCODE_Z, 0x5A, 0x2C, 0},
    {SDL_SCANCODE_0, 0x30, 0x0B, 0}, {SDL_SCANCODE_1, 0x31, 0x02, 0},
    {SDL_SCANCODE_2, 0x32, 0x03, 0}, {SDL_SCANCODE_3, 0x33, 0x04, 0},
    {SDL_SCANCODE_4, 0x34, 0x05, 0}, {SDL_SCANCODE_5, 0x35, 0x06, 0},
    {SDL_SCANCODE_6, 0x36, 0x07, 0}, {SDL_SCANCODE_7, 0x37, 0x08, 0},
    {SDL_SCANCODE_8, 0x38, 0x09, 0}, {SDL_SCANCODE_9, 0x39, 0x0A, 0},
    {SDL_SCANCODE_GRAVE, 0xC0, 0x29, 0}, {SDL_SCANCODE_MINUS, 0xBD, 0x0C, 0},
    {SDL_SCANCODE_EQUALS, 0xBB, 0x0D, 0},
    {SDL_SCANCODE_LEFTBRACKET, 0xDB, 0x1A, 0}, {SDL_SCANCODE_RIGHTBRACKET, 0xDD, 0x1B, 0},
    {SDL_SCANCODE_BACKSLASH, 0xDC, 0x2B, 0}, {SDL_SCANCODE_SEMICOLON, 0xBA, 0x27, 0},
    {SDL_SCANCODE_APOSTROPHE, 0xDE, 0x28, 0}, {SDL_SCANCODE_COMMA, 0xBC, 0x33, 0},
    {SDL_SCANCODE_PERIOD, 0xBE, 0x34, 0}, {SDL_SCANCODE_SLASH, 0xBF, 0x35, 0},
    {SDL_SCANCODE_F1, 0x70, 0x3B, 0}, {SDL_SCANCODE_F2, 0x71, 0x3C, 0},
    {SDL_SCANCODE_F3, 0x72, 0x3D, 0}, {SDL_SCANCODE_F4, 0x73, 0x3E, 0},
    {SDL_SCANCODE_F5, 0x74, 0x3F, 0}, {SDL_SCANCODE_F6, 0x75, 0x40, 0},
    {SDL_SCANCODE_F7, 0x76, 0x41, 0}, {SDL_SCANCODE_F8, 0x77, 0x42, 0},
    {SDL_SCANCODE_F9, 0x78, 0x43, 0}, {SDL_SCANCODE_F10, 0x79, 0x44, 0},
    {SDL_SCANCODE_F11, 0x7A, 0x57, 0}, {SDL_SCANCODE_F12, 0x7B, 0x58, 0},
};

static void key_event(SDL_Scancode sc, int down) {
    for (size_t i = 0; i < sizeof KEYMAP / sizeof KEYMAP[0]; ++i) {
        if (KEYMAP[i].sc != sc) continue;
        isaac_input_key(KEYMAP[i].vk, KEYMAP[i].code, KEYMAP[i].ext, down);
        return;
    }
}

/* ---- controller ----------------------------------------------------------- */

static void pad_close(void) {
    if (g_pad) SDL_GameControllerClose(g_pad);
    g_pad = NULL;
    g_pad_id = -1;
    if (g_js) SDL_JoystickClose(g_js);
    g_js = NULL;
    g_js_id = -1;
}

static void pad_log(const char *what, int index) {
    char guid[64];
    SDL_JoystickGUID g = SDL_JoystickGetDeviceGUID(index);
    SDL_JoystickGetGUIDString(g, guid, sizeof guid);
    fprintf(stderr, "[native][sdl] %s %d: \"%s\" guid %s\n", what, index,
            SDL_JoystickNameForIndex(index), guid);
}

static void pad_open(int device_index) {
    if (g_pad || g_js || !SDL_IsGameController(device_index)) return;
    g_pad = SDL_GameControllerOpen(device_index);
    if (!g_pad) {
        fprintf(stderr, "[native][sdl] controller %d: %s\n", device_index, SDL_GetError());
        return;
    }
    SDL_Joystick *js = SDL_GameControllerGetJoystick(g_pad);
    /* A pad always has at least one stick or hat; a device with only buttons
     * (uinput-xiaomi phantom, virtual IR remotes, …) is not a gamepad. */
    if (SDL_JoystickNumAxes(js) == 0 && SDL_JoystickNumHats(js) == 0) {
        fprintf(stderr, "[native][sdl] controller %d skipped: \"%s\" has %d buttons "
                        "but no axes or hats -- not a pad\n",
                device_index, SDL_GameControllerName(g_pad),
                SDL_JoystickNumButtons(js));
        SDL_GameControllerClose(g_pad);
        g_pad = NULL;
        return;
    }
    g_pad_id = SDL_JoystickInstanceID(js);
    fprintf(stderr, "[native][sdl] controller: %s\n", SDL_GameControllerName(g_pad));
}

/* The raw path: one joystick, the button order every Linux pad driver and the
 * CFW's own ES/gptokeyb map use. Buttons 0..3 = A B X Y, 4/5 = shoulders,
 * 6/7 = Back/Start, 8 = Guide, 9/10 = sticks; the dpad arrives as a hat on
 * most drivers, and triggers as axes 4/5. */
static void js_open(int device_index) {
    if (g_pad || g_js) return;
    g_js = SDL_JoystickOpen(device_index);
    if (!g_js) {
        fprintf(stderr, "[native][sdl] joystick %d: %s\n", device_index, SDL_GetError());
        return;
    }
    if (SDL_JoystickNumButtons(g_js) == 0) {
        fprintf(stderr, "[native][sdl] joystick %d skipped: \"%s\" has no buttons "
                        "(%d axes, %d hats) -- a sensor, not a pad\n",
                device_index, SDL_JoystickName(g_js),
                SDL_JoystickNumAxes(g_js), SDL_JoystickNumHats(g_js));
        SDL_JoystickClose(g_js);
        g_js = NULL;
        return;
    }
    /* A pad always has at least one stick or hat; a device with only buttons
     * (uinput-xiaomi, virtual IR remotes, …) is not a gamepad. */
    if (SDL_JoystickNumAxes(g_js) == 0 && SDL_JoystickNumHats(g_js) == 0) {
        fprintf(stderr, "[native][sdl] joystick %d skipped: \"%s\" has %d buttons "
                        "but no axes or hats -- not a pad\n",
                device_index, SDL_JoystickName(g_js),
                SDL_JoystickNumButtons(g_js));
        SDL_JoystickClose(g_js);
        g_js = NULL;
        return;
    }
    g_js_id = SDL_JoystickInstanceID(g_js);
    fprintf(stderr, "[native][sdl] joystick (no mapping, raw): \"%s\", %d buttons, "
                    "%d axes, %d hats\n", SDL_JoystickName(g_js),
            SDL_JoystickNumButtons(g_js), SDL_JoystickNumAxes(g_js), SDL_JoystickNumHats(g_js));
}

static int js_button(uint16_t pad_bit, int raw_index) {
    (void)pad_bit;
    if (!g_js || raw_index >= SDL_JoystickNumButtons(g_js)) return 0;
    return SDL_JoystickGetButton(g_js, raw_index) ? 1 : 0;
}

static int g_pad_scanned;

static void pad_scan(void) {
    if (g_pad || g_js) return;
    if (g_pad_scanned) return;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) { pad_open(i); return; }
    }
    /* No mapping anywhere: take the first raw joystick that survives
     * js_open()'s sensor filter (a rejected one leaves g_js NULL). */
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        js_open(i);
        if (g_js) return;
    }
    g_pad_scanned = 1;   /* nothing found; don't re-scan every frame */
}

static int pad_start(void) {
    if (g_pad) return SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_START);
    return js_button(0x0010, 7);
}

static int pad_back(void) {
    if (g_pad) return SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_BACK);
    return js_button(0x0020, 6);
}

/* Start + Select held together leaves the game, as on ArkOS/dArkOS. START
 * is also the game's pause, so the quit is reported on the frame both are
 * down and the guest still sees an ordinary pad. */
static void pad_hotkey(void) {
    if (!g_pad && !g_js) return;
    int start = pad_start();
    int back  = pad_back();
    if (start && back && !g_quit_seen) {
        g_quit_seen = 1;
        fprintf(stderr, "[native][sdl] Start+Select: quit\n");
        isaac_native_request_quit();
    } else if (!start || !back) {
        g_quit_seen = 0;
    }
}

static void pump_events(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            fprintf(stderr, "[native][sdl] SDL_QUIT event: closing\n");
            isaac_native_request_quit();
            break;
        case SDL_KEYDOWN:
            if (!e.key.repeat) {
                static int kdbg;
                if (kdbg++ < 60)
                    fprintf(stderr, "[native][sdl] key down scancode=%d\n", (int)e.key.keysym.scancode);
                key_event(e.key.keysym.scancode, 1);
            }
            break;
        case SDL_KEYUP:
            key_event(e.key.keysym.scancode, 0);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERUP:
        case SDL_FINGERMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEMOTION:
        case SDL_WINDOWEVENT:
        case SDL_APP_WILLENTERBACKGROUND:
        case SDL_APP_DIDENTERBACKGROUND:
        case SDL_APP_TERMINATING:
            if (e.type == SDL_APP_WILLENTERBACKGROUND ||
                e.type == SDL_APP_DIDENTERBACKGROUND ||
                e.type == SDL_APP_TERMINATING) {
                /* Force-kill after backgrounding would lose mod save data
                 * that fwrite produced but fclose has not committed yet. */
                extern void isaac_fs_flush_dirty(void);
                isaac_fs_flush_dirty();
            }
            isaac_touchpad_event(&e);
            break;
        case SDL_CONTROLLERDEVICEADDED:
            pad_open(e.cdevice.which);
            break;
        case SDL_JOYDEVICEADDED:
            g_pad_scanned = 0;
            pad_scan();
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
        case SDL_JOYDEVICEREMOVED:
            if (g_pad && e.cdevice.which == g_pad_id) {
                fprintf(stderr, "[native][sdl] pad removed\n");
                pad_close();
            } else if (g_js && e.cdevice.which == g_js_id) {
                fprintf(stderr, "[native][sdl] joystick removed\n");
                pad_close();
            }
            break;
        default:
            break;
        }
    }
    pad_hotkey();
}

/* ---- XInput ----------------------------------------------------------------- */

static int16_t axis(int value, int invert) {
    int v = value;
    if (v > -8000 && v < 8000) return 0;          /* dead zone, as asked */
    if (invert) v = -v;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

static uint8_t trigger(Sint16 value) {
    if (value < 0) value = 0;
    return (uint8_t)((value * 255 + 16383) / 32767);
}

int isaac_native_pad_state(int slot, uint8_t *out) {
    uint16_t tw = 0;
    int16_t tax[4] = { 0, 0, 0, 0 };
    uint8_t ttrig[2] = { 0, 0 };
    int touch = isaac_touchpad_get(&tw, tax, ttrig);
    /* Report XInput connected when a real gamepad OR the touchpad sticks are
     * active.  Sticks feed analog axes (360° + light push) through XInput;
     * buttons go through keyboard events. */
    if (slot != 0 || (!g_pad && !g_js && !touch)) return 0;
    uint16_t w = 0;
    if (g_pad) {
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) w |= 0x0001;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) w |= 0x0002;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) w |= 0x0004;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) w |= 0x0008;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_START)) w |= 0x0010;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_BACK)) w |= 0x0020;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_LEFTSTICK)) w |= 0x0040;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) w |= 0x0080;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) w |= 0x0100;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) w |= 0x0200;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_A)) w |= 0x1000;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_B)) w |= 0x2000;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_X)) w |= 0x4000;
        if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_Y)) w |= 0x8000;
    } else {
        Uint8 hat = SDL_JoystickNumHats(g_js) ? SDL_JoystickGetHat(g_js, 0) : 0;
        if (hat & SDL_HAT_UP) w |= 0x0001;
        if (hat & SDL_HAT_DOWN) w |= 0x0002;
        if (hat & SDL_HAT_LEFT) w |= 0x0004;
        if (hat & SDL_HAT_RIGHT) w |= 0x0008;
        if (js_button(0x0010, 7)) w |= 0x0010;        /* Start */
        if (js_button(0x0020, 6)) w |= 0x0020;        /* Back  */
        if (js_button(0x0040, 9)) w |= 0x0040;        /* L3    */
        if (js_button(0x0080, 10)) w |= 0x0080;       /* R3    */
        if (js_button(0x0100, 4)) w |= 0x0100;        /* LB    */
        if (js_button(0x0200, 5)) w |= 0x0200;        /* RB    */
        if (js_button(0x1000, 0)) w |= 0x1000;        /* A     */
        if (js_button(0x2000, 1)) w |= 0x2000;        /* B     */
        if (js_button(0x4000, 2)) w |= 0x4000;        /* X     */
        if (js_button(0x8000, 3)) w |= 0x8000;        /* Y     */
    }

    static uint32_t packet;
    int16_t s[4];
    if (g_pad) {
        s[0] = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX), 0);
        s[1] = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY), 1);
        s[2] = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX), 0);
        s[3] = axis(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY), 1);
    } else if (g_js) {
        s[0] = axis(SDL_JoystickGetAxis(g_js, 0), 0);
        s[1] = axis(SDL_JoystickGetAxis(g_js, 1), 1);
        s[2] = axis(SDL_JoystickGetAxis(g_js, 2), 0);
        s[3] = axis(SDL_JoystickGetAxis(g_js, 3), 1);
    } else {
        s[0] = s[1] = s[2] = s[3] = 0;
    }
    /* The touch overlay merges in: its buttons press alongside the pad's and
     * its left stick wins whenever a thumb is on it. */
    if (touch) {
        /* Map touchpad zones to XInput bits explicitly.  The zone bitmask
         * (Z_ESC=3, Z_R=4, ...) must NOT be OR'd into the XInput word --
         * zone 3 collides with XInput DPad-Right.  Only Start and Back are
         * mapped to XInput (for menu navigation); the rest are keyboard-only. */
        if (tw & (1u << 10)) w |= 0x0010;   /* Z_ENTER -> Start */
        if (tw & (1u << 3))  w |= 0x0020;   /* Z_ESC   -> Back  */
        if (tax[0] || tax[1]) {
            s[0] = tax[0];   /* touchpad axes: no dead zone, full analog */
            s[1] = tax[1];
        }
    }
    ++packet;
    memset(out, 0, 16);
    memcpy(out + 0, &packet, 4);
    memcpy(out + 4, &w, 2);
    if (g_pad) {
        out[6] = trigger(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
        out[7] = trigger(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
    } else {
        int lt = SDL_JoystickNumAxes(g_js) > 4 ? SDL_JoystickGetAxis(g_js, 4) : -32768;
        int rt = SDL_JoystickNumAxes(g_js) > 5 ? SDL_JoystickGetAxis(g_js, 5) : -32768;
        out[6] = trigger((Sint16)lt);
        out[7] = trigger((Sint16)rt);
    }
    if (touch) {                    /* the overlay's LT/RT press alongside */
        if (ttrig[0] > out[6]) out[6] = ttrig[0];
        if (ttrig[1] > out[7]) out[7] = ttrig[1];
    }
    memcpy(out + 8, s, 8);

    /* The game's XInput -> ButtonAction mapping never populates the
     * controller object's button bitmask (controller[0x20]): the press /
     * release callbacks at 0xc9ed44 / 0xc9ed30 that should copy the device
     * button bytes into that bitmask are never registered (NULL for every
     * device), so Input.IsButtonPressed / IsButtonTriggered always see 0.
     * Write the bitmask directly each poll, remapping XInput bit order to
     * ButtonAction order, and set controller[8] |= 0x20 so TranslateButton
     * skips its (empty) mapping table. */
    {
        /* The global input manager object lives at 0xc80068; its [0] is the
         * vtable pointer.  Its [8]..[0xc] is the controller list (8-byte
         * entries, entry[0] = controller object). */
        uint32_t list_start = isaac_r32(0xc80068 + 8);
        uint32_t list_end   = isaac_r32(0xc80068 + 12);
        if (list_start && list_end > list_start) {
            uint32_t dev_entry = isaac_r32(list_start);   /* entry[0]  */
            if (dev_entry) {
                    uint32_t mask = 0;
                    if (w & 0x0001) mask |= 1u << 2;   /* DPad Up    -> UP       */
                    if (w & 0x0002) mask |= 1u << 3;   /* DPad Down  -> DOWN     */
                    if (w & 0x0004) mask |= 1u << 0;   /* DPad Left  -> LEFT     */
                    if (w & 0x0008) mask |= 1u << 1;   /* DPad Right -> RIGHT    */
                    if (w & 0x0010) mask |= 1u << 15;  /* Start      -> START    */
                    if (w & 0x0020) mask |= 1u << 14;  /* Back       -> SELECT   */
                    if (w & 0x0040) mask |= 1u << 10;  /* L3         -> LSTICK   */
                    if (w & 0x0080) mask |= 1u << 13;  /* R3         -> RSTICK   */
                    if (w & 0x0100) mask |= 1u << 8;   /* LB         -> LB       */
                    if (w & 0x0200) mask |= 1u << 11;  /* RB         -> RB       */
                    if (w & 0x1000) mask |= 1u << 4;   /* A          -> SHOOTD   */
                    if (w & 0x2000) mask |= 1u << 5;   /* B          -> SHOOTR   */
                    if (w & 0x4000) mask |= 1u << 6;   /* X          -> SHOOTL   */
                    if (w & 0x8000) mask |= 1u << 7;   /* Y          -> SHOOTU   */
                    if (out[6] > 128) mask |= 1u << 9; /* LT         -> LTRIGGER */
                    if (out[7] > 128) mask |= 1u << 12;/* RT         -> RTRIGGER */
                    /* dev_entry is the controller object (this) */
                    isaac_w32(dev_entry + 0x20, mask);         /* low 32 bits  */
                    isaac_w32(dev_entry + 0x24, 0);            /* high 32 bits */
                    {   /* this[8] |= 0x20: TranslateButton passthrough.
                         * Write only the low 16 bits; the next WORD is
                         * controller[0xa] and must not be touched. */
                        uint32_t w8 = isaac_r32(dev_entry + 8);
                        isaac_w32(dev_entry + 8, (w8 & 0xFFFF0000u) | ((w8 | 0x20) & 0xFFFFu));
                    }
                }
            }
        }
    return 1;
}

void isaac_native_pad_rumble(int slot, int left, int right) {
    if (slot != 0 || !g_pad) return;
    if (left < 0) left = 0;
    if (right < 0) right = 0;
    if (left > 255) left = 255;
    if (right > 255) right = 255;
    SDL_GameControllerRumble(g_pad, (Uint16)(left * 257), (Uint16)(right * 257), 120);
}

/* ---- performance diagnostics -------------------------------------------------
 * ISAAC_PERF=1 logs, every 60 presented frames, where the frame went: the pass
 * since the previous present (the game's own work), the present itself and its
 * phases (event pump, pad scan, the scale blit, the driver swap), the process
 * CPU time, the game's tick rate, and the current CPU/GPU governors and
 * frequencies. The launcher sets it, so a device log says whether the port is
 * CPU-bound at 408 MHz or at 2 GHz without another test round.
 *
 * ISAAC_PERF_SAMPLES=1 additionally samples the program counter 200 times a
 * second (ITIMER_PROF/SIGPROF) and writes prof.txt at exit: "<pc> <tid>" per
 * line, with a "# base" header (the load address; 0 for the non-PIE port).
 * Resolve it against the shipped binary with nm -- it keeps its symbol table
 * so the lifted sub_XXXXXXXX entries are named too. */
#include <dirent.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <ucontext.h>
#include <dlfcn.h>

static int g_perf;                     /* ISAAC_PERF=1 */
static unsigned g_perf_drawn;
static uint64_t g_perf_last_swap_ns, g_perf_last_cpu_ns;
static unsigned long long g_perf_last_ticks;
static uint32_t g_perf_last_tick;
static double g_ph[5];                 /* pump, pad, draw, swap, gpu drain (ms, this frame) */
static unsigned long long g_perf_last_fault[2];             /* minor, major */
static unsigned long long g_perf_last_gl[5];                /* calls, waits, sleeps, wait ns, busy ns */

/* native_glq.c: what the render thread did with the frame's GL calls. Zero
 * when the queue is off, which is the ISAAC_NATIVE_GLQ=0 A/B. */
extern void isaac_glq_stats(unsigned long long *cmds, unsigned long long *waits,
                            unsigned long long *sleeps, unsigned long long *wait_ns,
                            unsigned long long *busy_ns);
extern int isaac_glq_notes(char *out, size_t cap);

static uint64_t mono_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static long read_long_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    long v = -1;
    if (fscanf(f, "%ld", &v) != 1) v = -1;
    fclose(f);
    return v;
}

static void read_str_file(const char *path, char *out, size_t cap) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)cap, f)) {
        size_t n = strlen(out);
        while (n && (out[n - 1] == '\n' || out[n - 1] == ' ')) out[--n] = 0;
    }
    fclose(f);
}

/* /proc/self/stat: process CPU ticks and page faults. After the state letter
 * come ppid, pgrp, session, tty_nr, tpgid (which is -1 when the process has
 * no controlling terminal), flags, minflt, cminflt, majflt, cmajflt, utime,
 * stime. The first device log printed "cpu 0%" at every frame because the
 * parser stopped at the -1: token-skipping keeps every reading usable and
 * makes a non-zero percentage possible. */
static int proc_stat(unsigned long long *utime, unsigned long long *stime,
                     unsigned long long *minflt, unsigned long long *majflt) {
    FILE *f = fopen("/proc/self/stat", "r");
    if (!f) return 0;
    char buf[1024];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    char *p = strrchr(buf, ')');
    if (!p) return 0;
    ++p;
    long long v[12];
    int k = 0;
    while (*p && k < 12) {
        while (*p == ' ') ++p;
        if (!*p) break;
        char *end = p;
        long long x = strtoll(p, &end, 10);
        if (end == p) { ++p; continue; }         /* the state letter */
        v[k++] = x;
        p = end;
    }
    if (k < 12) return 0;
    *utime = (unsigned long long)v[10];
    *stime = (unsigned long long)v[11];
    *minflt = (unsigned long long)v[6];
    *majflt = (unsigned long long)v[8];
    return 1;
}

static long mem_available_mb(void) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[160];
    long kb = -1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1) break;
    fclose(f);
    return kb >= 0 ? kb / 1024 : -1;
}

/* "policy0=408MHz/ondemand policy4=..." plus the devfreq entries. */
static void append_freqs(char *out, size_t cap) {
    size_t n = strlen(out);
    DIR *d = opendir("/sys/devices/system/cpu/cpufreq");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && n + 80 < cap) {
            if (strncmp(e->d_name, "policy", 6) != 0) continue;
            char p[256], gov[32];
            snprintf(p, sizeof p, "/sys/devices/system/cpu/cpufreq/%s/scaling_cur_freq", e->d_name);
            long khz = read_long_file(p);
            snprintf(p, sizeof p, "/sys/devices/system/cpu/cpufreq/%s/scaling_governor", e->d_name);
            read_str_file(p, gov, sizeof gov);
            n += (size_t)snprintf(out + n, cap - n, " %s=%ldMHz/%s", e->d_name, khz >= 0 ? khz / 1000 : 0, gov);
        }
        closedir(d);
    }
    int shown = 0;
    DIR *g = opendir("/sys/class/devfreq");
    if (g) {
        struct dirent *e;
        while ((e = readdir(g)) && shown < 4 && n + 96 < cap) {
            if (e->d_name[0] == '.') continue;
            char p[256], gov[32];
            snprintf(p, sizeof p, "/sys/class/devfreq/%s/cur_freq", e->d_name);
            long hz = read_long_file(p);
            if (hz < 0) continue;
            snprintf(p, sizeof p, "/sys/class/devfreq/%s/governor", e->d_name);
            read_str_file(p, gov, sizeof gov);
            n += (size_t)snprintf(out + n, cap - n, " %s=%ldMHz/%s", e->d_name, hz / 1000000, gov);
            ++shown;
        }
        closedir(g);
    }
}

static void perf_init(void) {
    const char *e = getenv("ISAAC_PERF");
    g_perf = e && *e == '1';
    if (!g_perf) return;
    char freqs[512] = "";
    append_freqs(freqs, sizeof freqs);
    long max = read_long_file("/sys/devices/system/cpu/cpufreq/policy0/cpuinfo_max_freq");
    long gmax = read_long_file("/sys/class/devfreq/ff320000.gpu/max_freq");
    fprintf(stderr, "[perf] start: cpu max %ld MHz, gpu max %ld MHz;%s\n",
            max >= 0 ? max / 1000 : 0, gmax >= 0 ? gmax / 1000000 : 0, freqs);
    g_perf_last_cpu_ns = mono_ns();
    unsigned long long ut, st, minf, majf;
    g_perf_last_ticks = proc_stat(&ut, &st, &minf, &majf) ? ut + st : 0;
    g_perf_last_fault[0] = minf;
    g_perf_last_fault[1] = majf;
    g_perf_last_tick = isaac_native_game_tick();
    isaac_glq_stats(&g_perf_last_gl[0], &g_perf_last_gl[1], &g_perf_last_gl[2],
                    &g_perf_last_gl[3], &g_perf_last_gl[4]);
}

/* ---- PC sampler (ISAAC_PERF_SAMPLES=1) -------------------------------------- */
typedef struct { uintptr_t pc; uint32_t tid; } perf_sample;
#define PERF_SAMPLES (1u << 17)
static perf_sample g_samples[PERF_SAMPLES];
static volatile unsigned g_samples_n;
static uintptr_t g_load_base;
static int g_sampling;

static void perf_sample_handler(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)si;
    unsigned i = g_samples_n;
    if (i >= PERF_SAMPLES) return;
    uintptr_t pc = 0;
#if defined(__aarch64__)
    pc = (uintptr_t)((ucontext_t *)ctx)->uc_mcontext.pc;
#elif defined(__x86_64__)
    pc = (uintptr_t)((ucontext_t *)ctx)->uc_mcontext.gregs[REG_RIP];
#else
    (void)ctx;
#endif
    g_samples[i].pc = pc;
    g_samples[i].tid = (uint32_t)syscall(SYS_gettid);
    g_samples_n = i + 1;
}

static void perf_dump_samples(void) {
    if (!g_sampling) return;
    struct itimerval off = {{0, 0}, {0, 0}};
    setitimer(ITIMER_PROF, &off, NULL);
    const char *dir = getenv("ISAAC_PERF_DIR");
    char path[1024];
    snprintf(path, sizeof path, "%s/prof.txt", (dir && *dir) ? dir : ".");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "# base %lx\n# %u samples\n", (unsigned long)g_load_base, g_samples_n);
    for (unsigned i = 0; i < g_samples_n; ++i)
        fprintf(f, "%lx %u\n", (unsigned long)g_samples[i].pc, g_samples[i].tid);
    fclose(f);
    /* Called every 60 frames as well: keep sampling after the rewrite.
     * itimerval is {it_interval, it_value}: the interval comes first, and
     * filling it in the other order armed a one-shot timer, which is why the
     * first device profile had exactly one sample per dump. */
    struct itimerval it = {{0, 5000}, {0, 5000}};
    setitimer(ITIMER_PROF, &it, NULL);
}

static void perf_term(int sig) {
    (void)sig;
    perf_dump_samples();
    _exit(0);
}

/* The sample lines hold raw PCs. A PC outside the binary belongs to a shared
 * library, and only the mapping says which one: write the executable mappings
 * once, next to prof.txt, so a 0x7f... sample can be named (libc, libmali)
 * instead of being thrown away. */
static void perf_dump_maps(void) {
    const char *dir = getenv("ISAAC_PERF_DIR");
    char path[1024];
    snprintf(path, sizeof path, "%s/prof.maps", (dir && *dir) ? dir : ".");
    FILE *in = fopen("/proc/self/maps", "r");
    if (!in) return;
    FILE *out = fopen(path, "w");
    if (!out) { fclose(in); return; }
    char line[512];
    while (fgets(line, sizeof line, in)) {
        /* keep only executable regions: those are where a PC can land */
        unsigned long a, b;
        char perms[8], rest[400];
        rest[0] = 0;
        if (sscanf(line, "%lx-%lx %7s %*s %*s %*s %399[^\n]", &a, &b, perms, rest) < 3) continue;
        if (perms[2] != 'x') continue;
        const char *p = rest;
        while (*p == ' ') ++p;
        fprintf(out, "%lx-%lx %s\n", a, b, p);
    }
    fclose(out);
    fclose(in);
}

static void perf_start_samples(void);
static void perf_init(void);
/* The pbuffer path (no window) never calls isaac_native_window_swap, so the
 * [perf] line has no driver, but the PC sampler and prof.txt are exactly as
 * useful there -- and that path is the one that runs GL on the render thread.
 * native_gl.c calls this once the context is up. */
void isaac_native_perf_begin(void) {
    perf_init();
    perf_start_samples();
}

static void perf_start_samples(void) {
    const char *e = getenv("ISAAC_PERF_SAMPLES");
    if (!e || *e != '1') return;
    Dl_info info;
    if (dladdr((void *)&perf_start_samples, &info) && info.dli_fbase)
        g_load_base = (uintptr_t)info.dli_fbase;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = perf_sample_handler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGPROF, &sa, NULL) != 0) return;
    struct itimerval it = {{0, 5000}, {0, 5000}};
    if (setitimer(ITIMER_PROF, &it, NULL) != 0) return;
    g_sampling = 1;
    atexit(perf_dump_samples);
    perf_dump_maps();
    /* A port killed by EmulationStation gets SIGTERM, not exit(): dump then
     * too, so a session that was not closed from the game still leaves the
     * profile behind. */
    signal(SIGTERM, perf_term);
    signal(SIGINT, perf_term);
    fprintf(stderr, "[perf] sampling the PC at 200 Hz, base 0x%lx\n", (unsigned long)g_load_base);
    /* Every sample carries a tid: name the two threads this file knows, so the
     * profile can say "the game thread" and "the GL queue's thread" without a
     * guess. Anything else in prof.txt is a guest thread's own tid. */
    fprintf(stderr, "[perf] tid main=%ld render=? audio=?\n", (long)syscall(SYS_gettid));
    /* The tasks that exist right now, with the name the kernel has for each. */
    DIR *d = opendir("/proc/self/task");
    if (d) {
        struct dirent *de;
        char line[1024] = "";
        size_t used = 0;
        while ((de = readdir(d))) {
            if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
            char path[256], name[64] = "";
            snprintf(path, sizeof path, "/proc/self/task/%s/comm", de->d_name);
            FILE *f = fopen(path, "r");
            if (f) {
                if (fgets(name, sizeof name, f)) {
                    size_t n = strlen(name);
                    while (n && (name[n - 1] == '\n')) name[--n] = 0;
                }
                fclose(f);
            }
            used += (size_t)snprintf(line + used, sizeof line - used, " %s=%s", de->d_name, name);
            if (used > sizeof line - 128) { fprintf(stderr, "[perf] threads:%s\n", line); used = 0; line[0] = 0; }
        }
        closedir(d);
        if (line[0]) fprintf(stderr, "[perf] threads:%s\n", line);
    }
}

static void perf_frame(double pass_ms, double present_ms) {
    if (!g_perf) return;
    ++g_perf_drawn;
    /* A console switched off leaves no exit path, so rewrite the profile once a
     * second's worth of frames: the samples survive however the session ends. */
    if (g_sampling && (g_perf_drawn % 60) == 0) perf_dump_samples();
    if (g_perf_drawn > 3 && (g_perf_drawn % 60) != 0) return;
    uint64_t now = mono_ns();
    double wall = (double)(now - g_perf_last_cpu_ns) / 1e6;
    unsigned long long ut = 0, st = 0;
    unsigned long long minf = g_perf_last_fault[0], majf = g_perf_last_fault[1];
    int have_stat = proc_stat(&ut, &st, &minf, &majf);
    double cpu = 0.0;
    if (have_stat && wall > 0.0) {
        long hz = sysconf(_SC_CLK_TCK);
        cpu = (double)((ut + st) - g_perf_last_ticks) / (double)(hz > 0 ? hz : 100) / (wall / 1000.0) * 100.0;
        g_perf_last_ticks = ut + st;
    }
    unsigned long long gl[5] = {0, 0, 0, 0, 0};
    isaac_glq_stats(&gl[0], &gl[1], &gl[2], &gl[3], &gl[4]);
    double gl_busy = (double)(gl[4] - g_perf_last_gl[4]) / 1e6;
    double gl_wait = (double)(gl[3] - g_perf_last_gl[3]) / 1e6;
    uint32_t tick = isaac_native_game_tick();
    double tps = wall > 0.0 ? (double)(uint32_t)(tick - g_perf_last_tick) / (wall / 1000.0) : 0.0;
    char freqs[512] = "";
    if ((g_perf_drawn % 300) == 0) append_freqs(freqs, sizeof freqs);
    fprintf(stderr,
            "[perf] %u drawn  pass %.1f ms  present %.1f (pump %.1f pad %.1f draw %.1f swap %.1f gpu %.1f)"
            "  cpu %.0f%%  tick %.1f/s  gl %.0f/%.0f ms busy/wait %llu calls %llu waits (%llu slept)"
            "  faults %llu/%llu  mem %ld MB%s%s\n",
            g_perf_drawn, pass_ms, present_ms, g_ph[0], g_ph[1], g_ph[2], g_ph[3], g_ph[4],
            cpu, tps, gl_busy, gl_wait,
            gl[0] - g_perf_last_gl[0], gl[1] - g_perf_last_gl[1], gl[2] - g_perf_last_gl[2],
            minf - g_perf_last_fault[0], majf - g_perf_last_fault[1], mem_available_mb(),
            freqs[0] ? ";" : "", freqs);
    /* Which GL calls the game made (cumulative, most frequent first): draw
     * calls per frame is the number that says whether the frame is bound by
     * the GPU feed, and a name here also says what the queue waited for. */
    if ((g_perf_drawn % 60) == 0) {
        char notes[4096];
        if (isaac_glq_notes(notes, sizeof notes) > 0)
            fprintf(stderr, "[perf] gl calls so far: %s\n", notes);
    }
    g_perf_last_cpu_ns = now;
    g_perf_last_tick = tick;
    g_perf_last_fault[0] = minf;
    g_perf_last_fault[1] = majf;
    for (int i = 0; i < 5; ++i) g_perf_last_gl[i] = gl[i];
}

/* ---- FBO: the engine's window surface, scaled to the drawable -----------------
 * The FBO must equal the engine's window (its view, patch 0008): the engine
 * renders at that size once it has seen a resize, and at the FBO's size
 * before one -- any mismatch draws past the view (the clipped/shifted scene).
 * present() re-creates the FBO when the view changes (the Fullscreen toggle). */

static void fbo_release(void) {
    if (g_fbo) glDeleteFramebuffers(1, &g_fbo);
    if (g_fbo_tex) glDeleteTextures(1, &g_fbo_tex);
    if (g_fbo_depth) glDeleteRenderbuffers(1, &g_fbo_depth);
    g_fbo = g_fbo_tex = g_fbo_depth = 0;
    g_fbo_ok = 0;
}

static int fbo_make(int w, int h) {
    glGenTextures(1, &g_fbo_tex);
    glBindTexture(GL_TEXTURE_2D, g_fbo_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenRenderbuffers(1, &g_fbo_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, g_fbo_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &g_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_fbo_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_fbo_depth);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[native][sdl] FBO incomplete: 0x%x\n", st);
        return 0;
    }
    g_fw = w;
    g_fh = h;
    return 1;
}

static void fbo_bind(void) {
    if (!g_fbo_ok) return;
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glViewport(0, 0, g_fw, g_fh);
}

/* The game's "screen" target: host_gl_webgl.c redirects a guest bind of
 * framebuffer 0 here (weak symbol, so other profiles keep 0). Without the
 * redirect the game's composite for the display goes to the real window
 * framebuffer, which present() clears and then covers with this FBO -- a
 * black screen while the game itself runs fine. */
uint32_t isaac_native_screen_fbo(void) { return g_fbo_ok ? g_fbo : 0; }

/* Scale the game's surface into the drawable, black bars outside, then swap.
 * The game draws into the FBO again from the next frame on. */
static void probe_fbo(void) {
    static unsigned n;
    ++n;
    if (n != 40u && n != 120u && n != 300u) return;
    if (!g_fbo_ok) return;
    static unsigned char *buf;
    static size_t buf_cap;
    size_t need = (size_t)g_fw * (size_t)g_fh * 4;
    if (need > buf_cap) {
        free(buf);
        buf = malloc(need);
        if (!buf) { buf_cap = 0; return; }
        buf_cap = need;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
    glReadPixels(0, 0, g_fw, g_fh, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    size_t px = (size_t)g_fw * (size_t)g_fh;
    unsigned long long sum[3] = {0, 0, 0};
    unsigned maxc = 0, lit = 0;
    for (size_t i = 0; i < px; ++i) {
        const unsigned char *p = buf + i * 4;
        sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2];
        unsigned m = p[0] > p[1] ? p[0] : p[1];
        if (p[2] > m) m = p[2];
        if (m > maxc) maxc = m;
        if (m > 8) ++lit;
    }
    fprintf(stderr, "[native][sdl] fbo probe %u: %zu px, mean %.1f %.1f %.1f, "
                    "max %u, lit %u, corner %02x%02x%02x centre %02x%02x%02x\n",
            n, px, (double)sum[0] / (double)px, (double)sum[1] / (double)px,
            (double)sum[2] / (double)px, maxc, lit,
            buf[0], buf[1], buf[2],
            buf[((size_t)(g_fh / 2) * g_fw + g_fw / 2) * 4 + 0],
            buf[((size_t)(g_fh / 2) * g_fw + g_fw / 2) * 4 + 1],
            buf[((size_t)(g_fh / 2) * g_fw + g_fw / 2) * 4 + 2]);
    const char *dir = getenv("ISAAC_NATIVE_SHOT_DIR");
    char path[1024];
    snprintf(path, sizeof path, "%s/fbo_%05u.ppm", (dir && *dir) ? dir : ".", n);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", g_fw, g_fh);
        for (int y = g_fh - 1; y >= 0; --y)
            for (int x = 0; x < g_fw; ++x)
                fwrite(buf + ((size_t)y * g_fw + x) * 4, 1, 3, f);
        fclose(f);
        fprintf(stderr, "[native][sdl] wrote %s\n", path);
    }
}

static void present(void) {
    uint64_t t0 = mono_ns();
    /* ISAAC_PERF=1: how long the GPU still had to work when the game said the
     * frame was done. A glFinish at the top of the present is the one number
     * that separates "the guest is slow" from "the frame waits for the GPU". */
    if (g_perf) {
        glFinish();
        g_ph[4] = (double)(mono_ns() - t0) / 1e6;
    } else {
        g_ph[4] = 0.0;
    }
    t0 = mono_ns();                    /* draw below is measured without the drain */
    probe_fbo();
    int dw = 0, dh = 0;
    SDL_GL_GetDrawableSize(g_win, &dw, &dh);
    if (dw <= 0 || dh <= 0) { dw = g_draw_w; dh = g_draw_h; }
    g_draw_w = dw;
    g_draw_h = dh;

    /* The FBO follows the engine's window (its view): it changes when the
     * Options -> Fullscreen toggle resizes the window (patch 0008). */
    {
        int nw = 0, nh = 0;
        isaac_native_drawable_size(&nw, &nh);
        if (g_fbo_ok && nw > 0 && nh > 0 && (nw != g_fw || nh != g_fh)) {
            fbo_release();
            g_fbo_ok = fbo_make(nw, nh);
            fprintf(stderr, "[native][sdl] fbo resized to %dx%d\n", nw, nh);
        }
    }

    if (g_fbo_ok) {
        /* The engine's view: its window's client size (patch 0008), drawn
         * from the FBO's bottom-left corner. The whole surface when
         * windowed; the zoomed crop when Options -> Fullscreen is on. */
        int cw = g_fw, ch = g_fh;
        isaac_native_drawable_size(&cw, &ch);
        if (cw <= 0 || cw > g_fw) cw = g_fw;
        if (ch <= 0 || ch > g_fh) ch = g_fh;
        /* The engine leaves a few rows undrawn at the FBO's vertical edges
         * in menus/title scenes -- a hard black seam on screen. Crop them
         * from the source (proportionally, so the aspect is kept) and let
         * the height always fill: side bars are fine, top/bottom gaps are
         * not. If the scaled width overflows the screen, crop the sides. */
        const int edge = 8;
        int sy0 = edge, sx0 = (int)((float)edge * (float)cw / (float)ch + 0.5f);
        int sw = cw - 2 * sx0, sh = ch - 2 * sy0;
        if (sw < 8 || sh < 8) { sx0 = sy0 = 0; sw = cw; sh = ch; }
        float s = (float)dh / (float)sh;
        int vw = (int)((float)sw * s + 0.5f), vh = dh;
        int x = (dw - vw) / 2, y = 0;
        int bx0 = sx0, bx1 = sx0 + sw;
        if (vw > dw) {
            int cut = (int)((float)sw * (1.0f - (float)dw / (float)vw) * 0.5f + 0.5f);
            bx0 += cut;
            bx1 -= cut;
            vw = dw;
            x = 0;
        }
        {
            static int once;
            if (!once) {
                once = 1;
                fprintf(stderr, "[native][sdl] blit %d,%d %dx%d <- %d,%d %d,%d of fbo %dx%d (draw %dx%d)\n",
                        x, y, vw, vh, bx0, sy0, bx1, sy0 + sh, g_fw, g_fh, dw, dh);
            }
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, dw, dh);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(bx0, sy0, bx1, sy0 + sh, x, y, x + vw, y + vh,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        isaac_touchpad_draw(dw, dh);
    }
    g_ph[2] = (double)(mono_ns() - t0) / 1e6;          /* clear + probe + blit */
    uint64_t t1 = mono_ns();
    SDL_GL_SwapWindow(g_win);
    g_ph[3] = (double)(mono_ns() - t1) / 1e6;           /* the driver's swap/vsync */
    fbo_bind();
}

/* ---- entry points native_gl.c uses ------------------------------------------ */

int isaac_native_window_open(int w, int h) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "[native][sdl] SDL_Init: %s\n", SDL_GetError());
        return 0;
    }
    /* The game chdirs into ./guest before the window opens, so a relative
     * "gamecontrollerdb.txt" names a file that is not there -- that is the
     * "Invalid RWops" the first device log showed. Try the instance dir too,
     * and say which file was read. */
    const char *db = getenv("ISAAC_GAMECONTROLLERDB");
    const char *tries[3];
    int ntry = 0;
    if (db && *db) tries[ntry++] = db;
    tries[ntry++] = "gamecontrollerdb.txt";
    tries[ntry++] = "../gamecontrollerdb.txt";
    int mapped = -1;
    for (int i = 0; i < ntry && mapped < 0; ++i) {
        FILE *f = fopen(tries[i], "rb");
        long sz = 0;
        if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); fclose(f); }
        mapped = SDL_GameControllerAddMappingsFromFile(tries[i]);
        fprintf(stderr, "[native][sdl] mappings %s: %d (%ld bytes)%s\n", tries[i], mapped, sz,
                mapped < 0 ? " -- unusable" : "");
    }
    if (mapped < 0)
        fprintf(stderr, "[native][sdl] no gamecontrollerdb.txt (using SDL's own DB)\n");
    else
        fprintf(stderr, "[native][sdl] gamecontrollerdb: %d mappings\n", mapped);

    int njs = SDL_NumJoysticks();
    fprintf(stderr, "[native][sdl] %d joystick(s)\n", njs);
    for (int i = 0; i < njs; ++i) pad_log("device", i);

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_EGL, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN;
    const char *fs = getenv("PORTMASTER_FULLSCREEN");
    int full = (fs && *fs == '1');
#if defined(__aarch64__)
    full = 1;                       /* the console screen has no desktop */
#endif
    if (full) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    g_win = SDL_CreateWindow("ISAAC REPENTANCE+", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             w, h, flags);
    if (!g_win) {
        fprintf(stderr, "[native][sdl] window: %s\n", SDL_GetError());
        SDL_Quit();
        return 0;
    }
    g_ctx = SDL_GL_CreateContext(g_win);
    if (!g_ctx) {
        fprintf(stderr, "[native][sdl] GL context: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_win);
        g_win = NULL;
        SDL_Quit();
        return 0;
    }
    SDL_GL_MakeCurrent(g_win, g_ctx);
    if (SDL_GL_SetSwapInterval(1) != 0) {
        fprintf(stderr, "[native][sdl] vsync: %s (unpaced)\n", SDL_GetError());
    }
    SDL_GL_GetDrawableSize(g_win, &g_draw_w, &g_draw_h);

    /* The FBO is the engine's window (its view), not the surface: the two
     * must agree or the engine renders past the view. */
    int vw = w, vh = h;
    isaac_native_drawable_size(&vw, &vh);
    if (vw <= 0 || vh <= 0) { vw = w; vh = h; }
    g_fbo_ok = fbo_make(vw, vh);
    fbo_bind();
    pad_scan();
    perf_init();
    perf_start_samples();

    fprintf(stderr, "[native][sdl] %s | %s | %s, surface %dx%d, drawable %dx%d\n",
            (const char *)glGetString(GL_VENDOR), (const char *)glGetString(GL_RENDERER),
            (const char *)glGetString(GL_VERSION), w, h, g_draw_w, g_draw_h);
    return 1;
}

void isaac_native_window_swap(void) {
    if (!g_win) return;
    uint64_t t0 = mono_ns();
    pump_events();
    uint64_t t1 = mono_ns();
    pad_scan();
    uint64_t t2 = mono_ns();
    present();
    uint64_t t3 = mono_ns();
    g_ph[0] = (double)(t1 - t0) / 1e6;                 /* event pump */
    g_ph[1] = (double)(t2 - t1) / 1e6;                 /* pad scan */
    perf_frame(g_perf_last_swap_ns ? (double)(t0 - g_perf_last_swap_ns) / 1e6 : 0.0,
               (double)(t3 - t2) / 1e6);
    g_perf_last_swap_ns = t3;
}

void isaac_native_window_close(void) {
    pad_close();
    fbo_release();
    if (g_ctx) SDL_GL_DeleteContext(g_ctx);
    g_ctx = NULL;
    if (g_win) SDL_DestroyWindow(g_win);
    g_win = NULL;
    SDL_Quit();
}

/* The drawable, for anything that needs it (screenshots, diagnostics). */
void isaac_native_window_drawable_size(int *w, int *h) {
    *w = g_draw_w;
    *h = g_draw_h;
}

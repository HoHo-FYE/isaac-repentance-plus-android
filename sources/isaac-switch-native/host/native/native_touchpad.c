/* On-screen virtual keyboard controller for touch-only devices.
 *
 * Layout (see design sketch):
 *   Esc  R                     (top)
 *   Spc  E        Q  LAlt      (middle)
 *   [WASD stick]  Tab  Enter  [Arrow stick]  (bottom)
 *
 * Touches map to keyboard events (SDL_PushEvent -> pump_events -> key_event
 * -> isaac_input_key), which reach the game's WM_KEYDOWN path.  This avoids
 * the XInput -> ButtonAction mapping gaps (NULL callbacks, empty translation
 * table, controller-ID mismatch) that make Input.IsButtonPressed always 0.
 *
 * Left stick: WASD.  Right stick: arrow keys.  A stick direction presses the
 * key when deflected past a threshold and releases it on return to centre.
 */
#include "native_touchpad.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Direct keyboard injection: avoids the SDL event queue (re-entrancy issues
 * on some emulator runtimes).  isaac_input_key pushes WM_KEYDOWN/WM_KEYUP
 * into the game's message queue. */
extern void isaac_input_key(uint32_t vk, uint32_t scancode, int extended, int down);

/* Minimal scancode -> (vk, set1-scancode) map matching native_window_sdl.c. */
struct keymap { SDL_Scancode sc; uint32_t vk, code; int ext; };
static const struct keymap g_keymap[] = {
    { SDL_SCANCODE_ESCAPE,  0x1B, 0x01, 0 },
    { SDL_SCANCODE_R,       0x52, 0x13, 0 },
    { SDL_SCANCODE_SPACE,   0x20, 0x39, 0 },
    { SDL_SCANCODE_E,       0x45, 0x12, 0 },
    { SDL_SCANCODE_Q,       0x51, 0x10, 0 },
    { SDL_SCANCODE_LALT,    0x12, 0x38, 0 },
    { SDL_SCANCODE_TAB,     0x09, 0x0F, 0 },
    { SDL_SCANCODE_RETURN,  0x0D, 0x1C, 0 },
    { SDL_SCANCODE_W,       0x57, 0x11, 0 },
    { SDL_SCANCODE_A,       0x41, 0x1E, 0 },
    { SDL_SCANCODE_S,       0x53, 0x1F, 0 },
    { SDL_SCANCODE_D,       0x44, 0x20, 0 },
    { SDL_SCANCODE_UP,      0x26, 0x48, 1 },
    { SDL_SCANCODE_DOWN,    0x28, 0x50, 1 },
    { SDL_SCANCODE_LEFT,    0x25, 0x4B, 1 },
    { SDL_SCANCODE_RIGHT,   0x27, 0x4D, 1 },
};

/* ---- enable ------------------------------------------------------------- */

static int g_enabled = -1;

int isaac_touchpad_enabled(void) {
    if (g_enabled < 0) {
        const char *e = getenv("ISAAC_TOUCHPAD");
        g_enabled = (e && *e == '1') ? 1 : 0;
    }
    return g_enabled;
}

/* Pixel geometry, refreshed each draw. */
static int g_dw = 1280, g_dh = 720;

static float px(float nx) { return nx * (float)g_dw; }
static float py(float ny) { return ny * (float)g_dh; }
static float unit(void) {
    float m = (float)(g_dw < g_dh ? g_dw : g_dh);
    return m > 0 ? m : 1.0f;
}

/* ---- zones ---------------------------------------------------------------
 * Z_NONE = 0 so a zero-initialised slot is empty. */
#define MAX_FINGERS 10
enum {
    Z_NONE = 0,
    Z_LSTICK, Z_RSTICK,
    Z_ESC, Z_R, Z_SPACE, Z_E, Z_Q, Z_LALT, Z_TAB, Z_ENTER,
};

/* Normalised-zone centres (0..1) and radii, matching the sketch. */
static void zone_center(int zone, float *cx, float *cy, float *r) {
    float m = unit();
    switch (zone) {
    case Z_ESC:    *cx = px(0.05f); *cy = py(0.12f); *r = m * 0.050f; break;
    case Z_R:      *cx = px(0.50f); *cy = py(0.12f); *r = m * 0.050f; break;
    case Z_SPACE:  *cx = px(0.12f); *cy = py(0.28f); *r = m * 0.055f; break;
    case Z_E:      *cx = px(0.22f); *cy = py(0.28f); *r = m * 0.050f; break;
    case Z_Q:      *cx = px(0.65f); *cy = py(0.32f); *r = m * 0.050f; break;
    case Z_LALT:   *cx = px(0.78f); *cy = py(0.32f); *r = m * 0.055f; break;
    case Z_TAB:    *cx = px(0.45f); *cy = py(0.88f); *r = m * 0.050f; break;
    case Z_ENTER:  *cx = px(0.55f); *cy = py(0.88f); *r = m * 0.055f; break;
    case Z_LSTICK: *cx = px(0.15f); *cy = py(0.88f); *r = m * 0.080f; break;
    case Z_RSTICK: *cx = px(0.85f); *cy = py(0.88f); *r = m * 0.080f; break;
    default:       *cx = px(0.50f); *cy = py(0.50f); *r = m * 0.050f; break;
    }
}

static int hit_zone(float nx, float ny) {
    float x = px(nx), y = py(ny);
    static const int order[] = {
        Z_ESC, Z_R, Z_SPACE, Z_E, Z_Q, Z_LALT, Z_TAB, Z_ENTER,
        Z_LSTICK, Z_RSTICK,
    };
    for (unsigned i = 0; i < sizeof order / sizeof order[0]; ++i) {
        float cx, cy, r;
        zone_center(order[i], &cx, &cy, &r);
        float dx = x - cx, dy = y - cy;
        if (dx * dx + dy * dy <= r * r * 1.21f) return order[i];   /* 10% slop */
    }
    /* Left-bottom quadrant = left stick (WASD).  Right-bottom = right stick (arrows). */
    if (x < px(0.50f) && y > py(0.50f)) return Z_LSTICK;
    if (x > px(0.50f) && y > py(0.50f)) return Z_RSTICK;
    return Z_NONE;
}

/* ---- keyboard mapping ---------------------------------------------------- */

static SDL_Scancode zone_scancode(int zone) {
    switch (zone) {
    case Z_ESC:   return SDL_SCANCODE_ESCAPE;
    case Z_R:     return SDL_SCANCODE_R;
    case Z_SPACE: return SDL_SCANCODE_SPACE;
    case Z_E:     return SDL_SCANCODE_E;
    case Z_Q:     return SDL_SCANCODE_Q;
    case Z_LALT:  return SDL_SCANCODE_LALT;
    case Z_TAB:   return SDL_SCANCODE_TAB;
    case Z_ENTER: return SDL_SCANCODE_RETURN;
    default:      return SDL_SCANCODE_UNKNOWN;
    }
}

/* Left stick -> WASD.  Right stick -> arrow keys. */
static const SDL_Scancode g_lstick_keys[4] = {
    SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
};
static const SDL_Scancode g_rstick_keys[4] = {
    SDL_SCANCODE_UP, SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_RIGHT,
};

static void push_key(SDL_Scancode sc, int down) {
    for (unsigned i = 0; i < sizeof g_keymap / sizeof g_keymap[0]; ++i) {
        if (g_keymap[i].sc == sc) {
            isaac_input_key(g_keymap[i].vk, g_keymap[i].code, g_keymap[i].ext, down);
            return;
        }
    }
}

/* ---- published state (for the overlay) ----------------------------------- */

static struct {
    SDL_FingerID id;
    int zone;
    float x0, y0;      /* stick origin */
    float x, y;
} g_f[MAX_FINGERS];

static _Atomic uint16_t g_buttons;   /* bit per zone, for overlay highlight */

/* Track which stick-direction keys are currently held. */
static int g_lstick_held[4];
static int g_rstick_held[4];

static int g_seen_touch;

/* ---- publish ------------------------------------------------------------- */

static void publish(void) {
    uint16_t w = 0;
    int sx = 0, sy = 0, lt = 0, rt = 0;
    int lx = 0, ly = 0, rx = 0, ry = 0;

    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (g_f[i].zone == Z_NONE) continue;
        switch (g_f[i].zone) {
        case Z_ESC:   w |= 1u << Z_ESC;   break;
        case Z_R:     w |= 1u << Z_R;     break;
        case Z_SPACE: w |= 1u << Z_SPACE; break;
        case Z_E:     w |= 1u << Z_E;     break;
        case Z_Q:     w |= 1u << Z_Q;     break;
        case Z_LALT:  w |= 1u << Z_LALT;  break;
        case Z_TAB:   w |= 1u << Z_TAB;   break;
        case Z_ENTER: w |= 1u << Z_ENTER; break;
        case Z_LSTICK: {
            float r; float cx, cy;
            zone_center(Z_LSTICK, &cx, &cy, &r);
            float dx = px(g_f[i].x) - px(g_f[i].x0);
            float dy = py(g_f[i].y) - py(g_f[i].y0);
            lx = dx; ly = dy;
            float d = sqrtf(dx * dx + dy * dy);
            float nr = r > 0 ? d / r : 0;
            sx = (int)(dx / (r > 0 ? r : 1) * 32767.0f);
            sy = -(int)(dy / (r > 0 ? r : 1) * 32767.0f);
            if (sx > 32767) sx = 32767; if (sx < -32768) sx = -32768;
            if (sy > 32767) sy = 32767; if (sy < -32768) sy = -32768;
            break;
        }
        case Z_RSTICK: {
            float r; float cx, cy;
            zone_center(Z_RSTICK, &cx, &cy, &r);
            float rnx = r / (float)(g_dw > 0 ? g_dw : 1);
            float rny = r / (float)(g_dh > 0 ? g_dh : 1);
            float ax = (g_f[i].x - g_f[i].x0) / rnx;
            float ay = (g_f[i].y - g_f[i].y0) / rny;
            if (fabsf(ax) < 0.18f) ax = 0;
            if (fabsf(ay) < 0.18f) ay = 0;
            if (ax > 1) ax = 1; if (ax < -1) ax = -1;
            if (ay > 1) ay = 1; if (ay < -1) ay = -1;
            rx = ax; ry = ay;
            break;
        }
        default: break;
        }
    }

    /* --- keyboard events for buttons --- */
    static uint16_t prev_w;
    uint16_t pressed = w & ~prev_w;
    uint16_t released = prev_w & ~w;
    for (int z = Z_ESC; z <= Z_ENTER; ++z) {
        uint16_t bit = 1u << z;
        if (pressed & bit)  push_key(zone_scancode(z), 1);
        if (released & bit) push_key(zone_scancode(z), 0);
    }
    prev_w = w;

    /* --- keyboard events for left stick (8-direction WASD) --- */
    {
        float th = 0.0f;
        if (fabsf(lx) > th || fabsf(ly) > th) {
            float ang = atan2f(ly, lx);   /* screen coords: +y = down */
            /* Unequal sectors: cardinal 30°, diagonal 60°.  Normalised
             * v = (ang+pi)/(pi/4) maps [-pi,pi] -> [0,8). */
            float v = (ang + 3.14159265f) / 0.78539816f;
            int dir;
            if      (v < 0.333f)  dir = 0;   /* left  (30°) */
            else if (v < 1.667f)  dir = 1;   /* up-left (60°) */
            else if (v < 2.333f)  dir = 2;   /* up (30°) */
            else if (v < 3.667f)  dir = 3;   /* up-right (60°) */
            else if (v < 4.333f)  dir = 4;   /* right (30°) */
            else if (v < 5.667f)  dir = 5;   /* down-right (60°) */
            else if (v < 6.333f)  dir = 6;   /* down (30°) */
            else if (v < 7.667f)  dir = 7;   /* down-left (60°) */
            else                  dir = 0;   /* left (wrap) */
            int w = 0, a = 0, s = 0, d = 0;
            switch (dir) {
            case 0:  a = 1;        break;   /* left         */
            case 1:  w = 1; a = 1; break;   /* up-left      */
            case 2:  w = 1;        break;   /* up           */
            case 3:  w = 1; d = 1; break;   /* up-right     */
            case 4:  d = 1;        break;   /* right        */
            case 5:  s = 1; d = 1; break;   /* down-right   */
            case 6:  s = 1;        break;   /* down         */
            case 7:  s = 1; a = 1; break;   /* down-left    */
            }
            int cur[4] = { w, a, s, d };
            for (int k = 0; k < 4; ++k) {
                if (cur[k] && !g_lstick_held[k])  push_key(g_lstick_keys[k], 1);
                if (!cur[k] && g_lstick_held[k])  push_key(g_lstick_keys[k], 0);
                g_lstick_held[k] = cur[k];
            }
        } else {
            for (int k = 0; k < 4; ++k) {
                if (g_lstick_held[k]) { push_key(g_lstick_keys[k], 0); g_lstick_held[k] = 0; }
            }
        }
    }
    /* --- keyboard events for right stick (arrows) --- */
    {
        float th = 0.30f;
        int cur[4] = { ry < -th, rx < -th, ry > th, rx > th };
        for (int d = 0; d < 4; ++d) {
            if (cur[d] && !g_rstick_held[d])  push_key(g_rstick_keys[d], 1);
            if (!cur[d] && g_rstick_held[d])  push_key(g_rstick_keys[d], 0);
            g_rstick_held[d] = cur[d];
        }
    }

    atomic_store(&g_buttons, w);
}

int isaac_touchpad_get(uint16_t *buttons, int16_t axes[4], uint8_t triggers[2]) {
    if (!isaac_touchpad_enabled()) return 0;
    /* Virtual controller sends keyboard events only.  Return 0 so the XInput
     * layer reports no controller: the zone bitmask (Z_ESC=3 -> bit 3) would
     * collide with XInput DPad-Right, and the stick axes would trigger
     * gamepad input alongside the WASD / arrow-key keyboard events. */
    *buttons = 0;
    axes[0] = axes[1] = axes[2] = axes[3] = 0;
    triggers[0] = triggers[1] = 0;
    return 0;
}

/* ---- events (game thread) ------------------------------------------------ */

static void clear_all(void) {
    for (int i = 0; i < MAX_FINGERS; ++i) g_f[i].zone = Z_NONE;
    for (int d = 0; d < 4; ++d) {
        if (g_lstick_held[d]) { push_key(g_lstick_keys[d], 0); g_lstick_held[d] = 0; }
        if (g_rstick_held[d]) { push_key(g_rstick_keys[d], 0); g_rstick_held[d] = 0; }
    }
    publish();
}

void isaac_touchpad_event(const SDL_Event *e) {
    if (!isaac_touchpad_enabled()) return;
    if (e->type == SDL_WINDOWEVENT) {
        if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
            e->window.event == SDL_WINDOWEVENT_MINIMIZED) clear_all();
        return;
    }
    if (e->type == SDL_APP_WILLENTERBACKGROUND || e->type == SDL_APP_DIDENTERBACKGROUND ||
        e->type == SDL_APP_TERMINATING) {
        clear_all();
        return;
    }
    if (e->type == SDL_FINGERDOWN || e->type == SDL_FINGERUP || e->type == SDL_FINGERMOTION)
        g_seen_touch = 1;
    if ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP ||
         e->type == SDL_MOUSEMOTION) && (g_seen_touch || SDL_GetNumTouchDevices() > 0)) return;

    SDL_FingerID id;
    float x, y;
    int down = 0, up = 0, move = 0;
    switch (e->type) {
    case SDL_FINGERDOWN:   id = e->tfinger.fingerId; x = e->tfinger.x; y = e->tfinger.y; down = 1; break;
    case SDL_FINGERUP:     id = e->tfinger.fingerId; x = e->tfinger.x; y = e->tfinger.y; up = 1; break;
    case SDL_FINGERMOTION: id = e->tfinger.fingerId; x = e->tfinger.x; y = e->tfinger.y; move = 1; break;
    case SDL_MOUSEBUTTONDOWN:
        if (e->button.button != SDL_BUTTON_LEFT) return;
        id = -1; x = (float)e->button.x / (float)g_dw; y = (float)e->button.y / (float)g_dh; down = 1; break;
    case SDL_MOUSEBUTTONUP:
        if (e->button.button != SDL_BUTTON_LEFT) return;
        id = -1; x = (float)e->button.x / (float)g_dw; y = (float)e->button.y / (float)g_dh; up = 1; break;
    case SDL_MOUSEMOTION:
        if (!(e->motion.state & 1)) return;
        id = -1; x = (float)e->motion.x / (float)g_dw; y = (float)e->motion.y / (float)g_dh; move = 1; break;
    default: return;
    }
    if (x < 0) x = 0; if (x > 1) x = 1;
    if (y < 0) y = 0; if (y > 1) y = 1;

    int slot = -1;
    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (g_f[i].zone != Z_NONE && g_f[i].id == id) { slot = i; break; }
    }

    if (down) {
        if (slot >= 0) return;
        for (int i = 0; i < MAX_FINGERS; ++i) {
            if (g_f[i].zone == Z_NONE) { slot = i; break; }
        }
        if (slot < 0) return;
        g_f[slot].id = id;
        g_f[slot].zone = hit_zone(x, y);
        g_f[slot].x0 = g_f[slot].x = x;
        g_f[slot].y0 = g_f[slot].y = y;
    } else if (slot < 0) {
        return;
    } else if (up) {
        g_f[slot].zone = Z_NONE;
    } else if (move) {
        g_f[slot].x = x;
        g_f[slot].y = y;
    }
    publish();
}

/* ---- overlay (render thread) --------------------------------------------- */

/* 5x7 bitmap font.  Each glyph is 5 column bytes, bit 0 = top row. */
static const unsigned char *glyph5x7(char c) {
    static const unsigned char A[5] = {0x7E, 0x09, 0x09, 0x09, 0x7E};
    static const unsigned char B[5] = {0x7F, 0x49, 0x49, 0x49, 0x36};
    static const unsigned char C[5] = {0x7E, 0x11, 0x11, 0x11, 0x11};
    static const unsigned char D[5] = {0x7F, 0x41, 0x41, 0x41, 0x3E};
    static const unsigned char E[5] = {0x7F, 0x49, 0x49, 0x49, 0x41};
    static const unsigned char F[5] = {0x7F, 0x09, 0x09, 0x09, 0x01};
    static const unsigned char G[5] = {0x7E, 0x41, 0x41, 0x51, 0x73};
    static const unsigned char H[5] = {0x7F, 0x08, 0x08, 0x08, 0x7F};
    static const unsigned char I[5] = {0x00, 0x41, 0x7F, 0x41, 0x00};
    static const unsigned char J[5] = {0x20, 0x40, 0x41, 0x3F, 0x01};
    static const unsigned char K[5] = {0x7F, 0x08, 0x14, 0x22, 0x41};
    static const unsigned char L[5] = {0x7F, 0x40, 0x40, 0x40, 0x40};
    static const unsigned char M[5] = {0x7F, 0x02, 0x04, 0x02, 0x7F};
    static const unsigned char N[5] = {0x7F, 0x04, 0x08, 0x10, 0x7F};
    static const unsigned char O[5] = {0x7E, 0x41, 0x41, 0x41, 0x7E};
    static const unsigned char P[5] = {0x7F, 0x09, 0x09, 0x09, 0x06};
    static const unsigned char Q[5] = {0x7E, 0x41, 0x41, 0x51, 0x3E};
    static const unsigned char R[5] = {0x7F, 0x19, 0x29, 0x49, 0x06};
    static const unsigned char S[5] = {0x26, 0x49, 0x49, 0x49, 0x32};
    static const unsigned char T[5] = {0x01, 0x01, 0x7F, 0x01, 0x01};
    static const unsigned char U[5] = {0x3F, 0x40, 0x40, 0x40, 0x3F};
    static const unsigned char V[5] = {0x1F, 0x20, 0x40, 0x20, 0x1F};
    static const unsigned char W[5] = {0x7F, 0x20, 0x10, 0x20, 0x7F};
    static const unsigned char X[5] = {0x63, 0x14, 0x08, 0x14, 0x63};
    static const unsigned char Y[5] = {0x03, 0x04, 0x78, 0x04, 0x03};
    static const unsigned char Z[5] = {0x61, 0x51, 0x49, 0x45, 0x43};
    static const unsigned char N0[5] = {0x3E, 0x51, 0x49, 0x45, 0x3E};
    static const unsigned char N1[5] = {0x00, 0x42, 0x7F, 0x40, 0x00};
    static const unsigned char N2[5] = {0x42, 0x61, 0x51, 0x49, 0x46};
    static const unsigned char N3[5] = {0x21, 0x41, 0x45, 0x4B, 0x31};
    static const unsigned char N4[5] = {0x18, 0x14, 0x12, 0x7F, 0x10};
    static const unsigned char N5[5] = {0x27, 0x45, 0x45, 0x45, 0x39};
    static const unsigned char N6[5] = {0x3C, 0x4A, 0x49, 0x49, 0x30};
    static const unsigned char N7[5] = {0x01, 0x71, 0x09, 0x05, 0x03};
    static const unsigned char N8[5] = {0x36, 0x49, 0x49, 0x49, 0x36};
    static const unsigned char N9[5] = {0x06, 0x49, 0x49, 0x29, 0x1E};
    static const unsigned char DOT[5] = {0x00, 0x60, 0x60, 0x00, 0x00};
    static const unsigned char COL[5] = {0x00, 0x36, 0x36, 0x00, 0x00};
    static const unsigned char DASH[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static const unsigned char SPC[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
    switch (c) {
    case 'A': return A; case 'B': return B; case 'C': return C;
    case 'D': return D; case 'E': return E; case 'F': return F;
    case 'G': return G; case 'H': return H; case 'I': return I;
    case 'J': return J; case 'K': return K; case 'L': return L;
    case 'M': return M; case 'N': return N; case 'O': return O;
    case 'P': return P; case 'Q': return Q; case 'R': return R;
    case 'S': return S; case 'T': return T; case 'U': return U;
    case 'V': return V; case 'W': return W; case 'X': return X;
    case 'Y': return Y; case 'Z': return Z;
    case '0': return N0; case '1': return N1; case '2': return N2;
    case '3': return N3; case '4': return N4; case '5': return N5;
    case '6': return N6; case '7': return N7; case '8': return N8;
    case '9': return N9;
    case '.': return DOT; case ':': return COL; case '-': return DASH;
    case ' ': return SPC;
    default:  return NULL;
    }
}

static int label(float *dst, float cx, float cy, int scale, const char *s,
                 float cr, float cg, float cb, float ca) {
    int len = (int)strlen(s);
    if (len < 1 || scale < 1) return 0;
    float w = (float)(len * 6 - 1) * (float)scale;
    float x0 = cx - w * 0.5f, y0 = cy - 7.0f * (float)scale * 0.5f;
    int k = 0;
    for (int i = 0; i < len; ++i) {
        const unsigned char *g = glyph5x7(s[i]);
        if (!g) continue;
        for (int col = 0; col < 5; ++col) {
            for (int row = 0; row < 7; ++row) {
                if (!(g[col] & (1u << row))) continue;
                float x = x0 + (float)(i * 6 + col) * (float)scale;
                float y = y0 + (float)row * (float)scale;
                float s2 = (float)scale;
                float vx[4][2] = {{x, y}, {x + s2, y}, {x + s2, y + s2}, {x, y + s2}};
                int tri[6] = {0, 1, 2, 0, 2, 3};
                for (int t = 0; t < 6; ++t) {
                    dst[k++] = vx[tri[t]][0];
                    dst[k++] = vx[tri[t]][1];
                    dst[k++] = cr; dst[k++] = cg; dst[k++] = cb; dst[k++] = ca;
                }
            }
        }
    }
    return k;
}

static GLuint g_prog, g_vbo, g_vao;
static GLint g_a_pos, g_a_col, g_u_vp;

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "[native][touchpad] shader: %s\n", log);
    }
    return s;
}

static void gl_setup(void) {
    static const char *VS =
        "#version 300 es\n"
        "in vec2 a_pos;\n"
        "in vec4 a_col;\n"
        "uniform vec2 u_vp;\n"
        "out vec4 v_col;\n"
        "void main() {\n"
        "  gl_Position = vec4(a_pos.x / u_vp.x * 2.0 - 1.0,\n"
        "                     1.0 - a_pos.y / u_vp.y * 2.0, 0.0, 1.0);\n"
        "  v_col = a_col;\n"
        "}\n";
    static const char *FS =
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec4 v_col;\n        out vec4 o_col;\n"
        "void main() { o_col = v_col; }\n";
    GLuint vs = compile(GL_VERTEX_SHADER, VS);
    GLuint fs = compile(GL_FRAGMENT_SHADER, FS);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    g_a_pos = glGetAttribLocation(g_prog, "a_pos");
    g_a_col = glGetAttribLocation(g_prog, "a_col");
    g_u_vp = glGetUniformLocation(g_prog, "u_vp");
    glGenBuffers(1, &g_vbo);
    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray((GLuint)g_a_pos);
    glEnableVertexAttribArray((GLuint)g_a_col);
    glVertexAttribPointer((GLuint)g_a_pos, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)0);
    glVertexAttribPointer((GLuint)g_a_col, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          (void *)(2 * sizeof(float)));
    glBindVertexArray(0);
    fprintf(stderr, "[native][touchpad] overlay ready\n");
}

static int fan(float *dst, float cx, float cy, float r, float cr, float cg,
               float cb, float ca, int n) {
    int k = 0;
    dst[k++] = cx; dst[k++] = cy; dst[k++] = cr; dst[k++] = cg; dst[k++] = cb; dst[k++] = ca;
    for (int i = 0; i <= n; ++i) {
        float a = 6.2831853f * (float)i / (float)n;
        dst[k++] = cx + cosf(a) * r;
        dst[k++] = cy + sinf(a) * r;
        dst[k++] = cr; dst[k++] = cg; dst[k++] = cb; dst[k++] = ca;
    }
    return k;
}

/* ---- FPS / frame-time counter --------------------------------------------- */

static struct {
    uint64_t last_ns;
    float    fps_ema, ft_ema;      /* smoothed values */
    uint64_t frame_count;
} g_fps;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void fps_update(void) {
    uint64_t t = now_ns();
    if (g_fps.last_ns) {
        float dt = (float)(t - g_fps.last_ns) * 1e-9f;
        if (dt > 0.0001f && dt < 1.0f) {
            float inst_fps = 1.0f / dt;
            float inst_ft  = dt * 1000.0f;   /* ms */
            if (g_fps.frame_count < 10) {    /* bootstrap */
                g_fps.fps_ema = inst_fps;
                g_fps.ft_ema = inst_ft;
            } else {
                g_fps.fps_ema += (inst_fps - g_fps.fps_ema) * 0.08f;
                g_fps.ft_ema  += (inst_ft  - g_fps.ft_ema)  * 0.08f;
            }
            ++g_fps.frame_count;
        }
    }
    g_fps.last_ns = t;
}

/* Right-aligned label helper (the existing label() centres). */
static int label_right(float *dst, float right_x, float cy, int scale,
                       const char *s, float cr, float cg, float cb, float ca) {
    int len = (int)strlen(s);
    float w = (float)(len * 6 - 1) * (float)scale;
    return label(dst, right_x - w * 0.5f, cy, scale, s, cr, cg, cb, ca);
}

void isaac_touchpad_draw(int dw, int dh) {
    if (!isaac_touchpad_enabled() || dw <= 0 || dh <= 0) return;
    g_dw = dw;
    g_dh = dh;
    fps_update();

    static float buf[65536];
    int counts[32], first[32], nfan = 0, k = 0;
    uint16_t buttons = atomic_load(&g_buttons);

    /* Buttons: small discs with labels. */
    struct { int zone; const char *label; } btns[] = {
        { Z_ESC, "ESC" }, { Z_R, "R" }, { Z_SPACE, "SPC" }, { Z_E, "E" },
        { Z_Q, "Q" }, { Z_LALT, "ALT" }, { Z_TAB, "TAB" }, { Z_ENTER, "ENT" },
    };
    for (unsigned i = 0; i < sizeof btns / sizeof btns[0]; ++i) {
        float cx, cy, r;
        zone_center(btns[i].zone, &cx, &cy, &r);
        int on = (buttons & (1u << btns[i].zone)) != 0;
        first[nfan] = k / 6;
        k += fan(&buf[k], cx, cy, r * 1.12f, 0.0f, 0.0f, 0.0f, 0.25f, 22);
        counts[nfan++] = 24;
        first[nfan] = k / 6;
        k += fan(&buf[k], cx, cy, r, on ? 0.55f : 1.0f, 1.0f, on ? 0.55f : 1.0f,
                 on ? 0.55f : 0.28f, 22);
        counts[nfan++] = 24;
    }

    /* Sticks: hidden until touched, then base at touch origin + knob follows
     * the thumb.  Floating-joystick style. */
    {
        int stick_zones[2] = { Z_LSTICK, Z_RSTICK };
        for (int si = 0; si < 2; ++si) {
            float r;
            float cx, cy;
            zone_center(stick_zones[si], &cx, &cy, &r);
            int active = -1;
            for (int f = 0; f < MAX_FINGERS; ++f) {
                if (g_f[f].zone == stick_zones[si]) { active = f; break; }
            }
            if (active < 0) continue;   /* hidden when not touched */
            float ox = px(g_f[active].x0), oy = py(g_f[active].y0);
            float kx = px(g_f[active].x),  ky = py(g_f[active].y);
            float dx = kx - ox, dy = ky - oy;
            float d = sqrtf(dx * dx + dy * dy);
            if (d > r && d > 0.001f) { kx = ox + dx / d * r; ky = oy + dy / d * r; }
            first[nfan] = k / 6;
            k += fan(&buf[k], ox, oy, r, 1.0f, 1.0f, 1.0f, 0.18f, 24);
            counts[nfan++] = 26;
            first[nfan] = k / 6;
            k += fan(&buf[k], kx, ky, r * 0.42f, 1.0f, 1.0f, 1.0f, 0.50f, 20);
            counts[nfan++] = 22;
        }
    }

    /* Labels. */
    int lab_first = k / 6;
    for (unsigned i = 0; i < sizeof btns / sizeof btns[0]; ++i) {
        float cx, cy, r;
        zone_center(btns[i].zone, &cx, &cy, &r);
        int scale = (int)(r * 0.11f);
        if (scale < 2) scale = 2;
        k += label(&buf[k], cx, cy, scale, btns[i].label, 0.0f, 0.0f, 0.0f, 0.85f);
    }
    int lab_count = k / 6 - lab_first;

    /* FPS / frame-time overlay, top-right corner. */
    {
        char buf_fps[32], buf_ft[32];
        snprintf(buf_fps, sizeof buf_fps, "FPS %.0f", g_fps.fps_ema);
        snprintf(buf_ft,  sizeof buf_ft,  "%.1f MS", g_fps.ft_ema);
        float m = unit();
        int scale = (int)(m * 0.018f);
        if (scale < 2) scale = 2;
        float rh = 10.0f * (float)scale;
        float rx = (float)dw - 8.0f * (float)scale;
        /* semi-transparent background */
        float bgx = (float)dw - 46.0f * (float)scale;
        float bgy = 4.0f * (float)scale;
        float bgw = 42.0f * (float)scale, bgh = rh * 2 + 4.0f * (float)scale;
        int bg_first = k / 6;
        k += fan(&buf[k], bgx + bgw * 0.5f, bgy + bgh * 0.5f,
                 bgw > bgh ? bgw * 0.71f : bgh * 0.71f,
                 0.0f, 0.0f, 0.0f, 0.35f, 24);
        counts[nfan++] = 26;
        /* actually draw a rect via two triangles instead of a fan */
        (void)bg_first;
        k -= 26 * 6;  /* undo the fan, use a quad below */
        --nfan;
        {
            int qf = k / 6;
            float qv[4][2] = {{bgx, bgy}, {bgx + bgw, bgy}, {bgx + bgw, bgy + bgh}, {bgx, bgy + bgh}};
            int qi[6] = {0, 1, 2, 0, 2, 3};
            for (int t = 0; t < 6; ++t) {
                buf[k++] = qv[qi[t]][0]; buf[k++] = qv[qi[t]][1];
                buf[k++] = 0.0f; buf[k++] = 0.0f; buf[k++] = 0.0f; buf[k++] = 0.40f;
            }
            first[nfan] = qf;
            counts[nfan++] = 6;
        }
        float ty = bgy + 3.0f * (float)scale;
        k += label_right(&buf[k], rx, ty + 3.5f * (float)scale, scale, buf_fps,
                         0.4f, 1.0f, 0.4f, 0.90f);
        ty += rh;
        k += label_right(&buf[k], rx, ty + 3.5f * (float)scale, scale, buf_ft,
                         0.4f, 0.8f, 1.0f, 0.90f);
    }

    /* Save GL state. */
    GLint prev_prog = 0, prev_vao = 0, prev_buf = 0;
    GLint prev_blend_src = 0, prev_blend_dst = 0, prev_blend_src_a = 0, prev_blend_dst_a = 0;
    GLint prev_view[4] = { 0, 0, 0, 0 };
    GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_blend = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_buf);
    glGetIntegerv(GL_VIEWPORT, prev_view);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_blend_src);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_blend_dst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_blend_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_blend_dst_a);

    if (!g_prog) gl_setup();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_prog);
    glUniform2f(g_u_vp, (float)dw, (float)dh);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(k * sizeof(float)), buf, GL_STREAM_DRAW);
    for (int i = 0; i < nfan; ++i) {
        glDrawArrays(GL_TRIANGLE_FAN, first[i], counts[i]);
    }
    if (lab_count > 0) glDrawArrays(GL_TRIANGLES, lab_first, lab_count);

    glUseProgram((GLuint)prev_prog);
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_buf);
    glViewport(prev_view[0], prev_view[1], prev_view[2], prev_view[3]);
    glBlendFuncSeparate((GLenum)prev_blend_src, (GLenum)prev_blend_dst,
                        (GLenum)prev_blend_src_a, (GLenum)prev_blend_dst_a);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
}

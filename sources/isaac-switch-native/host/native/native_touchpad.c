/* On-screen virtual gamepad for touch-only devices (T6).
 *
 * The game polls XInput through isaac_native_pad_state; on a phone there is
 * no pad, so this feeds the same state from touch: a dynamic stick on the
 * left (move / menu), an A/B/X/Y diamond on the right (in game the face
 * buttons are the four shoot directions, in menus A/B confirm/cancel), LB/RB
 * and LT/RT stacked on the top corners, Menu (-) and View (+) at the top
 * centre. A translucent overlay drawn after the frame blit shows the zones.
 *
 * Events arrive on the game thread (pump_events -> isaac_touchpad_event);
 * isaac_native_pad_state reads on the same thread. The overlay runs on the
 * render thread and only reads the published state, which is atomic.
 */
#include "native_touchpad.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- enable ------------------------------------------------------------- */

static int g_enabled = -1;

int isaac_touchpad_enabled(void) {
    if (g_enabled < 0) {
        const char *e = getenv("ISAAC_TOUCHPAD");
        g_enabled = (e && *e == '1') ? 1 : 0;
    }
    return g_enabled;
}

/* ---- geometry ------------------------------------------------------------
 * Zones live in normalized window coords (finger events give 0..1); shapes
 * are sized from the drawable in pixels so they stay circular. */

/* Z_NONE = 0 so a zero-initialised slot is empty (a static array starts
 * all-zero; the old -1 sentinel made every slot a ghost stick and the first
 * MAX_FINGERS taps were eaten as duplicate-downs). */
enum { Z_NONE = 0, Z_STICK, Z_A, Z_B, Z_X, Z_Y, Z_LB, Z_RB, Z_LT, Z_RT, Z_MENU, Z_VIEW };

/* XInput word bits the game reads (native_window_sdl.c's pad_state).
 * LT/RT have no word bit: they are the analog trigger bytes (out[6]/out[7]). */
#define BIT_MENU  0x0010u
#define BIT_VIEW  0x0020u
#define BIT_L1    0x0100u
#define BIT_R1    0x0200u
#define BIT_A     0x1000u
#define BIT_B     0x2000u
#define BIT_X     0x4000u
#define BIT_Y     0x8000u

#define MAX_FINGERS 10
static struct {
    SDL_FingerID id;
    int zone;
    float x0, y0;      /* stick origin; unused for buttons */
    float x, y;
} g_f[MAX_FINGERS];

static _Atomic uint16_t g_buttons;
static _Atomic int16_t g_axis0, g_axis1;
static _Atomic uint8_t g_lt, g_rt;
static int g_seen_touch;

/* Pixel geometry, refreshed each draw (int writes are atomic on arm64). */
static int g_dw = 1280, g_dh = 720;

static float px(float nx) { return nx * (float)g_dw; }
static float py(float ny) { return ny * (float)g_dh; }
static float unit(void) {
    float m = (float)(g_dw < g_dh ? g_dw : g_dh);
    return m > 0 ? m : 1.0f;
}

static void zone_center(int zone, float *cx, float *cy, float *r) {
    float m = unit();
    switch (zone) {
    case Z_Y:     *cx = px(0.82f);          *cy = py(0.66f) - m * 0.135f; break;
    case Z_X:     *cx = px(0.82f) - m * 0.135f; *cy = py(0.66f);          break;
    case Z_B:     *cx = px(0.82f) + m * 0.135f; *cy = py(0.66f);          break;
    case Z_A:     *cx = px(0.82f);          *cy = py(0.66f) + m * 0.135f; break;
    case Z_LB:    *cx = px(0.08f);          *cy = py(0.10f);              break;
    case Z_RB:    *cx = px(0.92f);          *cy = py(0.10f);              break;
    case Z_LT:    *cx = px(0.08f);          *cy = py(0.245f);             break;
    case Z_RT:    *cx = px(0.92f);          *cy = py(0.245f);             break;
    case Z_MENU:  *cx = px(0.445f);         *cy = py(0.07f);              break;
    case Z_VIEW:  *cx = px(0.555f);         *cy = py(0.07f);              break;
    default:      *cx = px(0.18f);          *cy = py(0.66f);              break; /* stick home */
    }
    *r = (zone == Z_STICK) ? m * 0.17f
       : (zone == Z_MENU || zone == Z_VIEW) ? m * 0.055f
       : (zone == Z_LB || zone == Z_RB || zone == Z_LT || zone == Z_RT) ? m * 0.085f
       : m * 0.075f;
}

static int hit_zone(float nx, float ny) {
    float x = px(nx), y = py(ny), m = unit();
    static const int order[] = { Z_Y, Z_X, Z_B, Z_A, Z_LB, Z_RB, Z_LT, Z_RT, Z_MENU, Z_VIEW };
    for (unsigned i = 0; i < sizeof order / sizeof order[0]; ++i) {
        float cx, cy, r;
        zone_center(order[i], &cx, &cy, &r);
        float dx = x - cx, dy = y - cy;
        if (dx * dx + dy * dy <= r * r * 1.21f) return order[i];   /* 10% slop */
    }
    /* Everything left of the diamond and below the shoulders is the stick:
     * a touch starts it wherever the thumb lands, and drags from there. */
    if (x < px(0.55f) && y > py(0.26f)) return Z_STICK;
    return Z_NONE;
}

/* ---- published state ----------------------------------------------------- */

static void publish(void) {
    uint16_t w = 0;
    int sx = 0, sy = 0, lt = 0, rt = 0;
    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (g_f[i].zone == Z_NONE) continue;
        switch (g_f[i].zone) {
        case Z_A: w |= BIT_A; break;
        case Z_B: w |= BIT_B; break;
        case Z_X: w |= BIT_X; break;
        case Z_Y: w |= BIT_Y; break;
        case Z_LB: w |= BIT_L1; break;
        case Z_RB: w |= BIT_R1; break;
        case Z_MENU: w |= BIT_MENU; break;
        case Z_VIEW: w |= BIT_VIEW; break;
        case Z_LT: lt = 1; break;
        case Z_RT: rt = 1; break;
        case Z_STICK: {
            float r;
            float cx, cy;
            zone_center(Z_STICK, &cx, &cy, &r);
            (void)cx; (void)cy;
            float m = unit();
            float rnx = r / (float)(g_dw > 0 ? g_dw : 1);   /* radius in norm x */
            float rny = r / (float)(g_dh > 0 ? g_dh : 1);
            float ax = (g_f[i].x - g_f[i].x0) / rnx;
            float ay = (g_f[i].y - g_f[i].y0) / rny;
            (void)m;
            /* Small dead zone so a resting thumb does not walk the player. */
            if (fabsf(ax) < 0.18f) ax = 0;
            if (fabsf(ay) < 0.18f) ay = 0;
            if (ax > 1) ax = 1;
            if (ax < -1) ax = -1;
            if (ay > 1) ay = 1;
            if (ay < -1) ay = -1;
            sx = (int)(ax * 32767.0f);
            /* s[] carries the XInput convention the pad path builds
             * (isaac_native_pad_state inverts SDL's Y): + is up, - is down.
             * A thumb dragging down the screen must therefore go negative. */
            sy = -(int)(ay * 32767.0f);
            break;
        }
        default: break;
        }
    }
    atomic_store(&g_buttons, w);
    atomic_store(&g_axis0, (int16_t)sx);
    atomic_store(&g_axis1, (int16_t)sy);
    atomic_store(&g_lt, lt ? 255 : 0);
    atomic_store(&g_rt, rt ? 255 : 0);
}

int isaac_touchpad_get(uint16_t *buttons, int16_t axes[4], uint8_t triggers[2]) {
    if (!isaac_touchpad_enabled()) return 0;
    *buttons = atomic_load(&g_buttons);
    axes[0] = atomic_load(&g_axis0);
    axes[1] = atomic_load(&g_axis1);
    axes[2] = 0;
    axes[3] = 0;
    triggers[0] = atomic_load(&g_lt);
    triggers[1] = atomic_load(&g_rt);
    return 1;
}

/* ---- events (game thread) ------------------------------------------------ */

static void clear_all(void) {
    for (int i = 0; i < MAX_FINGERS; ++i) g_f[i].zone = Z_NONE;
    publish();
}

void isaac_touchpad_event(const SDL_Event *e) {
    if (!isaac_touchpad_enabled()) return;
    /* A focus change or backgrounding can swallow the button-up: without
     * this, a stale finger holds its zone forever (the phantom "held
     * direction" that needs no thumb on the glass). */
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
    /* SDL synthesizes mouse events from touches by default: accept the mouse
     * only on devices without a touchscreen, or one tap counts twice. Once a
     * real finger has ever been seen, the mouse channel is dead weight -- on
     * desktop-style setups (emulators with a hovering cursor) it is also the
     * classic source of a ghost-stuck stick. */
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
        /* Hover moves must not drag the virtual stick: only motion with the
         * button held counts. Otherwise a lost button-up leaves the stick
         * glued to the hover point, which reads as a held direction. */
        if (!(e->motion.state & 1)) return;
        id = -1; x = (float)e->motion.x / (float)g_dw; y = (float)e->motion.y / (float)g_dh; move = 1; break;
    default: return;
    }
    if (x < 0) x = 0;
    if (x > 1) x = 1;
    if (y < 0) y = 0;
    if (y > 1) y = 1;

    int slot = -1;
    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (g_f[i].zone != Z_NONE && g_f[i].id == id) { slot = i; break; }
    }

    static int dbg;
    if (dbg < 60 && (down || up)) {
        ++dbg;
        fprintf(stderr, "[native][touchpad] %s id=%lld at %.2f,%.2f zone=%d\n",
                down ? "down" : "up", (long long)id, x, y,
                down ? hit_zone(x, y) : (slot >= 0 ? g_f[slot].zone : -2));
    }

    if (down) {
        if (slot >= 0) return;                    /* duplicate down */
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

/* 5x7 bitmap font for the button labels: one glyph is 5 column bytes,
 * bit 0 = top row. Only the characters the overlay prints. */
static const unsigned char *glyph5x7(char c) {
    static const unsigned char A[5] = {0x7E, 0x09, 0x09, 0x09, 0x7E};
    static const unsigned char B[5] = {0x7F, 0x49, 0x49, 0x49, 0x36};
    static const unsigned char X[5] = {0x63, 0x14, 0x08, 0x14, 0x63};
    static const unsigned char Y[5] = {0x03, 0x04, 0x78, 0x04, 0x03};
    static const unsigned char L[5] = {0x7F, 0x40, 0x40, 0x40, 0x40};
    static const unsigned char R[5] = {0x7F, 0x19, 0x29, 0x49, 0x06};
    static const unsigned char S[5] = {0x26, 0x49, 0x49, 0x49, 0x30};
    static const unsigned char T[5] = {0x01, 0x01, 0x7F, 0x01, 0x01};
    static const unsigned char D1[5] = {0x00, 0x42, 0x7F, 0x40, 0x00};
    static const unsigned char MINUS[5] = {0x00, 0x08, 0x08, 0x08, 0x00};
    static const unsigned char PLUS[5] = {0x08, 0x08, 0x7F, 0x08, 0x08};
    switch (c) {
    case 'A': return A;
    case 'B': return B;
    case 'X': return X;
    case 'Y': return Y;
    case 'L': return L;
    case 'R': return R;
    case 'S': return S;
    case 'T': return T;
    case '1': return D1;
    case '-': return MINUS;
    case '+': return PLUS;
    default:  return NULL;
    }
}

/* A label as one batch of pixel quads (GL_TRIANGLES, 6 vertices each),
 * centred on (cx, cy). Returns the number of floats written. */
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
    /* a_pos arrives in pixels; u_vp maps them to clip space (y down -> up). */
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
    /* The overlay draws between the game's frames: it must not touch the
     * VAO the game leaves bound -- rewriting its attrib pointers garbles the
     * next frame (that is the screen corruption this fixed). The overlay
     * owns one VAO and restores whatever was bound after. */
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

/* A filled circle as a triangle fan: centre then n+1 rim vertices. */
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

void isaac_touchpad_draw(int dw, int dh) {
    if (!isaac_touchpad_enabled() || dw <= 0 || dh <= 0) return;
    g_dw = dw;
    g_dh = dh;

    static float buf[16384];
    int counts[24], first[24], nfan = 0, k = 0;
    uint16_t buttons = atomic_load(&g_buttons);
    uint8_t lt = atomic_load(&g_lt), rt = atomic_load(&g_rt);
    static const int zones[] = { Z_A, Z_B, Z_X, Z_Y, Z_LB, Z_RB, Z_LT, Z_RT, Z_MENU, Z_VIEW };
    static const uint16_t bits[] = { BIT_A, BIT_B, BIT_X, BIT_Y, BIT_L1, BIT_R1, 0, 0, BIT_MENU, BIT_VIEW };
    static const char *names[] = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "-", "+" };

    for (unsigned i = 0; i < sizeof zones / sizeof zones[0]; ++i) {
        float cx, cy, r;
        zone_center(zones[i], &cx, &cy, &r);
        int on = zones[i] == Z_LT ? lt != 0
               : zones[i] == Z_RT ? rt != 0
               : (buttons & bits[i]) != 0;
        /* A dark rim under the fill: the disc reads on light scenes too
         * (the intro's white paper swallowed the plain white disc). */
        first[nfan] = k / 6;
        k += fan(&buf[k], cx, cy, r * 1.12f, 0.0f, 0.0f, 0.0f, 0.25f, 22);
        counts[nfan++] = 24;
        first[nfan] = k / 6;
        k += fan(&buf[k], cx, cy, r, on ? 0.55f : 1.0f, 1.0f, on ? 0.55f : 1.0f,
                 on ? 0.55f : 0.28f, 22);
        counts[nfan++] = 24;
    }

    /* The stick: base ring at home or at the thumb origin, knob at the
     * thumb (clamped to the radius). The active thumb always wins. */
    int stick = -1;
    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (g_f[i].zone == Z_STICK) { stick = i; break; }
    }
    float hx, hy, hr;
    zone_center(Z_STICK, &hx, &hy, &hr);
    float ox = hx, oy = hy, kx = hx, ky = hy;
    if (stick >= 0) {
        ox = px(g_f[stick].x0);
        oy = py(g_f[stick].y0);
        kx = px(g_f[stick].x);
        ky = py(g_f[stick].y);
        float dx = kx - ox, dy = ky - oy;
        float d = sqrtf(dx * dx + dy * dy);
        if (d > hr && d > 0.001f) { kx = ox + dx / d * hr; ky = oy + dy / d * hr; }
    }
    first[nfan] = k / 6;
    k += fan(&buf[k], ox, oy, hr, 1.0f, 1.0f, 1.0f, 0.12f, 24);
    counts[nfan++] = 26;
    first[nfan] = k / 6;
    k += fan(&buf[k], kx, ky, hr * 0.42f, 1.0f, 1.0f, 1.0f, stick >= 0 ? 0.45f : 0.22f, 20);
    counts[nfan++] = 22;

    /* Labels: one GL_TRIANGLES batch of pixel quads over the discs. */
    int lab_first = k / 6;
    for (unsigned i = 0; i < sizeof zones / sizeof zones[0]; ++i) {
        float cx, cy, r;
        zone_center(zones[i], &cx, &cy, &r);
        int len = (int)strlen(names[i]);
        int scale = len <= 1 ? (int)(r * 0.16f)
                 : len == 2 ? (int)(r * 0.11f)
                 : (int)(r * 0.065f);
        if (scale < 2) scale = 2;
        k += label(&buf[k], cx, cy, scale, names[i], 0.0f, 0.0f, 0.0f, 0.85f);
    }
    int lab_count = k / 6 - lab_first;

    /* Save the game's GL state: it renders 2D with depth test off and a
     * stale depth buffer, so leaving GL_DEPTH_TEST enabled drops its
     * fragments (the chunky holes in the title art). Restore everything
     * the overlay touches. */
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

    if (!g_prog) gl_setup();       /* inside the guard: its binds get restored */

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

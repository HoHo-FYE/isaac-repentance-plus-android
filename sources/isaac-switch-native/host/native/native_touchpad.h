/* On-screen virtual gamepad for touch-only devices (T6).
 *
 * The game polls XInput through isaac_native_pad_state; on a phone there is
 * no pad, so this feeds the same state from touch: a dynamic stick on the
 * left (move / menu), an A/B/X/Y diamond on the right (the face buttons are
 * the game's four shoot directions), L1/R1 on the top corners and Start at
 * the top centre. A translucent overlay drawn after the frame blit shows the
 * zones (native_window_sdl.c's present()).
 *
 * Events arrive on the game thread (pump_events -> isaac_touchpad_event),
 * the state is read by the same thread in isaac_native_pad_state and by the
 * render thread in isaac_touchpad_draw, hence the atomics.
 */
#ifndef ISAAC_NATIVE_TOUCHPAD_H
#define ISAAC_NATIVE_TOUCHPAD_H

#include <SDL.h>
#include <stdint.h>

/* Enabled with ISAAC_TOUCHPAD=1 (game_main.c sets it on Android). */
int isaac_touchpad_enabled(void);

/* Finger/mouse events from pump_events. Mouse is accepted as finger -1 so
 * the overlay is testable with a mouse on the emulator. */
void isaac_touchpad_event(const SDL_Event *e);

/* Current virtual state: *buttons gets the XInput word (0x0010 Start,
 * 0x0100/0x0200 L1/R1, 0x1000/0x2000/0x4000/0x8000 A/B/X/Y), axes[4] the
 * two sticks in SDL convention (up = negative), 0 where untouched.
 * Returns 1 when the overlay is on. */
int isaac_touchpad_get(uint16_t *buttons, int16_t axes[4]);

/* GLES3 overlay in drawable pixels; call after the frame blit. */
void isaac_touchpad_draw(int dw, int dh);

#endif

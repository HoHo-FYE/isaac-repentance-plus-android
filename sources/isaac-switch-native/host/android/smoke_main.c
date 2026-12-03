/* T4 smoke scene: the Android host layer with no game attached.
 *
 * Proves, on a real device, that the whole stack the game will use is alive:
 * SDL2 window (Android backend), an OpenGL ES 3.0 context, OpenAL Soft audio
 * (AAudio underneath) and the activity lifecycle. Cycles a clear colour,
 * plays a 440 Hz tone once, logs a heartbeat and lifecycle transitions to
 * logcat (tag IsaacPort), then exits cleanly after 1800 frames (~30 s) so an
 * unattended run is observable end to end.
 *
 * T5 replaces this entry point with the game's main() driven by libisaac.so.
 */
#include <SDL.h>
#include <GLES3/gl3.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <android/log.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "IsaacPort", __VA_ARGS__)

int SDL_main(int argc, char *argv[]) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        LOGI("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *win = SDL_CreateWindow("smoke", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                       960, 540, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN);
    if (!win) {
        LOGI("window failed: %s", SDL_GetError());
        return 1;
    }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        LOGI("GLES3 context failed: %s", SDL_GetError());
        return 1;
    }
    LOGI("GL_VENDOR=%s GL_VERSION=%s",
         (const char *)glGetString(GL_VENDOR), (const char *)glGetString(GL_VERSION));

    int audio_ok = 0;
    ALCdevice *dev = alcOpenDevice(NULL);
    ALCcontext *actx = dev ? alcCreateContext(dev, NULL) : NULL;
    if (actx && alcMakeContextCurrent(actx)) {
        enum { SR = 44100, N = SR / 4 };
        static int16_t pcm[N];
        for (int i = 0; i < N; i++)
            pcm[i] = (int16_t)(sinf(2.0f * 3.14159265f * 440.0f * i / SR) * 8000.0f);
        ALuint buf = 0, src = 0;
        alGenBuffers(1, &buf);
        alGenSources(1, &src);
        alBufferData(buf, AL_FORMAT_MONO16, pcm, sizeof(pcm), SR);
        alSourcei(src, AL_BUFFER, buf);
        alSourcePlay(src);
        audio_ok = 1;
        LOGI("OpenAL device=%s, 440 Hz tone playing",
             alcGetString(dev, ALC_DEVICE_SPECIFIER) ? alcGetString(dev, ALC_DEVICE_SPECIFIER) : "?");
    } else {
        LOGI("OpenAL unavailable");
    }

    int running = 1, frame = 0;
    while (running && frame < 1800) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || e.type == SDL_APP_TERMINATING)
                running = 0;
            else if (e.type == SDL_APP_WILLENTERBACKGROUND)
                LOGI("lifecycle: enter background");
            else if (e.type == SDL_APP_DIDENTERFOREGROUND)
                LOGI("lifecycle: enter foreground");
        }
        glClearColor((frame % 300) / 300.0f, 0.15f, 0.35f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        SDL_GL_SwapWindow(win);
        if (frame % 60 == 0)
            LOGI("heartbeat frame=%d", frame);
        frame++;
        SDL_Delay(16);
    }
    LOGI("empty scene done: frames=%d audio=%d", frame, audio_ok);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

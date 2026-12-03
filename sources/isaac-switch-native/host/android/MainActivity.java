package com.isaacrebirth.port;

import org.libsdl.app.SDLActivity;

/** Loads the host libraries in dependency order and starts SDL_main. */
public class MainActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "openal", "main" };
    }
}

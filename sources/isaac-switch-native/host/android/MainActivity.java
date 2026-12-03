package com.isaacrebirth.port;

import org.libsdl.app.SDLActivity;

import java.io.File;

/**
 * Loads the host libraries in dependency order and starts SDL_main with the
 * app's external files dir as its only argument (see game_main.c).
 */
public class MainActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "openal", "isaac", "main" };
    }

    @Override
    protected String[] getArguments() {
        File dir = getExternalFilesDir(null);
        if (dir == null) {
            dir = getFilesDir();
        }
        return new String[] { dir.getAbsolutePath() };
    }
}

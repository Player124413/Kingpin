/*
 * Kingpin: Life of Crime, Android port.
 *
 * KingpinActivity: SDL's activity with the engine in it. It loads libSDL3.so and libmain.so (the engine, built as a
 * shared library: unix/sys_unix.c's main is SDL_main, which SDL calls from the Java thread that was started here) and
 * hands SDL nothing on the command line: the engine knows its folder from launcher.cfg, the file the launcher writes
 * (android/platform/android_platform.c).
 *
 * SDLActivity already does what a game needs from an activity: the EGL surface, the input devices, the audio device,
 * the lifecycle, and immersive mode. All that is added here is the list of libraries and the arguments.
 */
package com.kingpin.lifeofcrime;

import org.libsdl.app.SDLActivity;

public class KingpinActivity extends SDLActivity
{
    @Override
    protected String[] getLibraries()
    {
        // SDL first: SDL_main's own address comes from it
        return new String[] { "SDL3", "main" };
    }

    @Override
    protected String[] getArguments()
    {
        // nothing: the engine reads launcher.cfg for -basedir, and has no other use for arguments on a phone
        return new String[0];
    }
}

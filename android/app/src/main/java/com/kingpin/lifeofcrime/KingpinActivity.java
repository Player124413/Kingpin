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

import android.os.Bundle;
import android.util.Log;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

public class KingpinActivity extends SDLActivity
{
    private static boolean crashHandlerInstalled;

    /**
     * Whatever Java-level failure stops the game before the engine runs is written beside the engine's logs, because
     * the launcher's "Лог" reads that file: an UnsatisfiedLinkError in this activity's start is a black screen, and a
     * black screen with nothing to send is what this prevents.
     */
    private void writeJavaCrash(String what, Throwable error)
    {
        try
        {
            File home = GameLog.homeDir(this);
            //noinspection ResultOfMethodCallIgnored
            home.mkdirs();
            try (Writer writer = new OutputStreamWriter(new FileOutputStream(new File(home, "java-crash.txt"), true),
                    StandardCharsets.UTF_8))
            {
                writer.write(new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date())
                        + " " + what + "\n" + Log.getStackTraceString(error) + "\n");
            }
        }
        catch (Exception ignored)
        {
            // a report that cannot be written is not a reason to fail the start differently
        }
    }

    private void installCrashHandler()
    {
        if (crashHandlerInstalled)
            return;
        crashHandlerInstalled = true;
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            writeJavaCrash("uncaught on thread " + thread.getName(), error);
            if (previous != null)
                previous.uncaughtException(thread, error);
        });
    }

    @Override
    protected void onCreate(Bundle savedInstanceState)
    {
        installCrashHandler();
        try
        {
            super.onCreate(savedInstanceState);
        }
        catch (RuntimeException | UnsatisfiedLinkError e)
        {
            writeJavaCrash("onCreate", e);
            throw e;
        }
    }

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

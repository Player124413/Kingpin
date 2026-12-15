/*
 * Kingpin: Life of Crime, Android port.
 *
 * GameConfig: launcher.cfg, the file the launcher and the game share.
 *
 * It lives in <app files>/home, which is the engine's HOME on the phone: the C side reads the same file
 * (android/platform/android_platform.c, Android_Config*) and writes back the values the game itself changes (the
 * resolution scale the frame governor settles on, the touch layout's name), so the launcher always shows the truth.
 *
 * The format is the engine's: one "key value" per line, '#' starts a comment.
 */
package com.kingpin.lifeofcrime;

import android.content.Context;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.Map;

public final class GameConfig
{
    public static final String KEY_BASEDIR = "basedir";
    public static final String KEY_RENDER_SCALE = "render_scale";
    public static final String KEY_RENDERER = "renderer_backend";
    public static final String RENDERER_GL4ES = "gl4es";
    public static final String RENDERER_GLES3 = "gles3";
    public static final String KEY_FPS_CAP = "fps_cap";
    public static final String KEY_DYN_RES = "dyn_res";
    public static final String KEY_SHOW_FPS = "show_fps";
    public static final String KEY_TOUCH_ENABLED = "touch_enabled";
    public static final String KEY_TOUCH_SCALE = "touch_scale";
    public static final String KEY_TOUCH_ALPHA = "touch_alpha";
    public static final String KEY_TOUCH_LOOK = "touch_look_speed";
    public static final String KEY_TOUCH_PROFILE = "touch_profile";
    public static final String KEY_MIPMAP = "gl4es_mipmap";
    public static final String KEY_SHRINK = "gl4es_shrink";
    public static final String KEY_BATCH = "gl4es_batch";
    public static final String KEY_VERBOSE = "gl4es_verbose";
    public static final String KEY_PRESET = "preset";

    private final File file;
    private final LinkedHashMap<String, String> values = new LinkedHashMap<>();

    public GameConfig(Context context)
    {
        File home = new File(context.getFilesDir(), "home");
        //noinspection ResultOfMethodCallIgnored
        home.mkdirs();
        file = new File(home, "launcher.cfg");
        load();
    }

    public File getFile()
    {
        return file;
    }

    public File getHome()
    {
        return file.getParentFile();
    }

    public synchronized void load()
    {
        values.clear();
        if (!file.isFile())
            return;
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(new FileInputStream(file), StandardCharsets.UTF_8)))
        {
            String line;
            while ((line = reader.readLine()) != null)
            {
                line = line.trim();
                if (line.isEmpty() || line.charAt(0) == '#')
                    continue;
                int space = line.indexOf(' ');
                if (space < 0)
                    space = line.indexOf('\t');
                if (space <= 0)
                    continue;
                String key = line.substring(0, space).trim();
                String value = line.substring(space + 1).trim();
                if (!key.isEmpty())
                    values.put(key, value);
            }
        }
        catch (Exception ignored)
        {
            // a broken file is the same as none: the defaults stand
        }
    }

    public synchronized String get(String key, String def)
    {
        String value = values.get(key);
        return value != null && !value.isEmpty() ? value : def;
    }

    public synchronized int getInt(String key, int def)
    {
        try
        {
            return Integer.parseInt(get(key, Integer.toString(def)).trim());
        }
        catch (Exception e)
        {
            return def;
        }
    }

    public synchronized float getFloat(String key, float def)
    {
        try
        {
            return Float.parseFloat(get(key, Float.toString(def)).trim());
        }
        catch (Exception e)
        {
            return def;
        }
    }

    public synchronized boolean getBool(String key, boolean def)
    {
        return getInt(key, def ? 1 : 0) != 0;
    }

    public synchronized void set(String key, String value)
    {
        values.put(key, value == null ? "" : value);
    }

    public synchronized void setInt(String key, int value)
    {
        set(key, Integer.toString(value));
    }

    public synchronized void setFloat(String key, float value)
    {
        set(key, String.format(java.util.Locale.US, "%.3f", value));
    }

    public synchronized void setBool(String key, boolean value)
    {
        set(key, value ? "1" : "0");
    }

    public synchronized void save()
    {
        try (Writer writer = new OutputStreamWriter(new FileOutputStream(file, false), StandardCharsets.UTF_8))
        {
            writer.write("# Kingpin: Life of Crime, Android port\n");
            writer.write("# Written by the launcher and by the game; both read it.\n");
            for (Map.Entry<String, String> entry : values.entrySet())
                writer.write(entry.getKey() + " " + entry.getValue() + "\n");
        }
        catch (Exception ignored)
        {
            // nothing to do: the game starts with the previous file
        }
    }

    /** The game folder the launcher last used ("" when there is none yet). */
    public String getGameDir()
    {
        return get(KEY_BASEDIR, "");
    }

    public void setGameDir(String path)
    {
        set(KEY_BASEDIR, path);
    }
}

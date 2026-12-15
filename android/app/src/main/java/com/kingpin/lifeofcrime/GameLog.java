/*
 * Kingpin: Life of Crime, Android port.
 *
 * GameLog: what the game leaves behind when something goes wrong, as one text the player can send.
 *
 * Three files matter, all in the app's own storage (the launcher is the same app, so no permission is needed):
 *
 *   <home>/kingpin-android.log     the port's log: the start-up parameters, the launcher.cfg the game read, and
 *                                  everything the process wrote to stdout and stderr (the port points both at this
 *                                  file, so SDL and the GLES driver's own messages are in it)
 *   <home>/.kingpin/last-run.log   the engine's log (KPLog): the file system, the renderer, the game library, the
 *                                  errors. last-run.prev.log is the run before it.
 *   <home>/.kingpin/crash/*.log    a native crash's report: the signal, the faulting address, the stack.
 *
 * <home>/session.run is written when the game starts and removed when it quits normally: if it is still there, the
 * last run did not reach its own end, which is what the launcher asks about when the player comes back to it.
 *
 * The report is plain text on purpose: the player sends it in any messenger, and a reader can search it.
 */
package com.kingpin.lifeofcrime;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.ConfigurationInfo;
import android.content.pm.PackageInfo;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.StatFs;
import android.provider.MediaStore;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.WindowManager;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.Locale;

public final class GameLog
{
    /** The report stops here: a messenger can take it, and the whole of a run is not needed to see where it stopped. */
    private static final int MAX_CHARS = 192 * 1024;
    /** Lines of each log the report takes from its end. */
    private static final int TAIL_LINES = 400;

    private GameLog()
    {
    }

    /** <app files>/home: the engine's HOME, and the folder of all of its logs. */
    public static File homeDir(Context context)
    {
        return new File(context.getFilesDir(), "home");
    }

    /** <app files>/home/.kingpin: the engine's own folder (Sys_HomeDir), with the log and crash/. */
    public static File engineDir(Context context)
    {
        return new File(homeDir(context), ".kingpin");
    }

    /** True when the last run of the game did not quit: the engine's session file is still there. */
    public static boolean crashedLastRun(Context context)
    {
        return new File(homeDir(context), "session.run").isFile();
    }

    /** Everything the port knows about the last run, as text to send. */
    public static String report(Context context, GameConfig config)
    {
        StringBuilder out = new StringBuilder(32 * 1024);
        File home = homeDir(context);
        File engine = engineDir(context);

        out.append("Kingpin: Life of Crime - Android port\n");
        out.append("log made by the launcher, ")
                .append(new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date())).append('\n');

        section(out, "app", appInfo(context));
        section(out, "device", deviceInfo(context));
        section(out, "running", runInfo(context, config, home));

        File portLog = new File(home, "kingpin-android.log");
        section(out, "the port's log (" + shortPath(context, portLog) + ", " + describe(portLog) + ")",
                tail(portLog, TAIL_LINES));

        File engineLog = new File(engine, "last-run.log");
        section(out, "the engine's log (" + shortPath(context, engineLog) + ", " + describe(engineLog) + ")",
                tail(engineLog, TAIL_LINES));

        File previousLog = new File(engine, "last-run.prev.log");
        section(out, "the engine's log of the run before (" + shortPath(context, previousLog) + ", "
                + describe(previousLog) + ")", tail(previousLog, 60));

        for (File crash : crashReports(engine))
            section(out, "crash report " + crash.getName() + " (" + describe(crash) + ")", crashReport(crash));

        File javaCrash = new File(home, "java-crash.txt");
        section(out, "a Java error of a run (" + shortPath(context, javaCrash) + ", " + describe(javaCrash) + ")",
                tail(javaCrash, 200));

        if (out.length() > MAX_CHARS)
        {
            out.setLength(MAX_CHARS);
            out.append("\n\n--- the report was cut here ---\n");
        }
        return out.toString();
    }

    /**
     * The last lines of the last run, for a dialog: the error is usually the last thing the engine wrote, so the player
     * reads the reason instead of a black screen, and a screenshot of it is already a bug report.
     */
    public static String hint(Context context, int lines)
    {
        File engine = new File(engineDir(context), "last-run.log");
        File port = new File(homeDir(context), "kingpin-android.log");
        // whichever of the two was written last: a failure before the engine's log is opened is only in the port's
        File last = port.isFile() && port.lastModified() > engine.lastModified() ? port : engine;
        String text = tail(last, lines);
        if (text.trim().isEmpty() || "(none)".equals(text.trim()))
            return "(лог пуст: игра не успела ничего записать)";

        StringBuilder out = new StringBuilder();
        for (String line : text.split("\n"))
        {
            if (line.trim().isEmpty())
                continue;
            if (out.length() > 0)
                out.append('\n');
            out.append(line.length() > 300 ? line.substring(0, 300) + "..." : line);
        }
        return out.length() == 0 ? "(лог пуст)" : out.toString();
    }

    /** The share sheet, with the report as text: any messenger can send it. */
    public static void share(Activity activity, String subject, String text)
    {
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("text/plain");
        send.putExtra(Intent.EXTRA_SUBJECT, subject);
        send.putExtra(Intent.EXTRA_TEXT, text);
        try
        {
            activity.startActivity(Intent.createChooser(send, "Отправить лог"));
        }
        catch (Exception e)
        {
            copy(activity, text);
        }
    }

    /** The clipboard, which is the other way to get the report into a chat. */
    public static boolean copy(Context context, String text)
    {
        try
        {
            ClipboardManager clipboard = (ClipboardManager) context.getSystemService(Context.CLIPBOARD_SERVICE);
            if (clipboard == null)
                return false;
            clipboard.setPrimaryClip(ClipData.newPlainText("Kingpin log", text));
            return true;
        }
        catch (Exception e)
        {
            return false;
        }
    }

    /**
     * The report as a file in the phone's Downloads/Kingpin (MediaStore, so no permission is asked for), or, before
     * Android 10, in the app's own external folder. Returns where it went, or null.
     */
    public static String save(Context context, String text)
    {
        String name = "kingpin-log-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(new Date()) + ".txt";
        if (Build.VERSION.SDK_INT >= 29)
        {
            try
            {
                ContentValues values = new ContentValues();
                values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
                values.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
                values.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/Kingpin");
                Uri uri = context.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
                if (uri == null)
                    return null;
                try (java.io.OutputStream stream = context.getContentResolver().openOutputStream(uri))
                {
                    if (stream == null)
                        return null;
                    stream.write(text.getBytes(StandardCharsets.UTF_8));
                }
                return "Загрузки/Kingpin/" + name;
            }
            catch (Exception e)
            {
                return null;
            }
        }
        try
        {
            File external = context.getExternalFilesDir(null);
            if (external == null)
                return null;
            File dir = new File(external, "logs");
            //noinspection ResultOfMethodCallIgnored
            dir.mkdirs();
            File file = new File(dir, name);
            try (java.io.FileOutputStream stream = new java.io.FileOutputStream(file))
            {
                stream.write(text.getBytes(StandardCharsets.UTF_8));
            }
            return file.getAbsolutePath();
        }
        catch (Exception e)
        {
            return null;
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // the parts of the report
    // ---------------------------------------------------------------------------------------------------------------

    private static String[] appInfo(Context context)
    {
        String version = "?";
        boolean debuggable = false;
        try
        {
            PackageInfo info = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
            version = info.versionName + " (" + info.versionCode + ")";
        }
        catch (Exception ignored)
        {
            // an unknown version is not worth failing the report for
        }
        try
        {
            ApplicationInfo info = context.getApplicationInfo();
            debuggable = (info.flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        }
        catch (Exception ignored)
        {
        }
        return new String[] {
                "package " + context.getPackageName(),
                "version " + version + (debuggable ? " (debug build)" : "")
        };
    }

    private static String[] deviceInfo(Context context)
    {
        StringBuilder abis = new StringBuilder();
        for (String abi : Build.SUPPORTED_ABIS)
        {
            if (abis.length() > 0)
                abis.append(", ");
            abis.append(abi);
        }

        String pixels = "?", dpi = "?", refresh = "?";
        try
        {
            DisplayMetrics metrics = context.getResources().getDisplayMetrics();
            pixels = metrics.widthPixels + "x" + metrics.heightPixels;
            dpi = Integer.toString(metrics.densityDpi);
            WindowManager window = (WindowManager) context.getSystemService(Context.WINDOW_SERVICE);
            Display display = window == null ? null : window.getDefaultDisplay();
            if (display != null)
                refresh = String.format(Locale.US, "%.0f", display.getRefreshRate());
        }
        catch (Exception ignored)
        {
        }

        String gles = "?", memory = "?";
        try
        {
            ActivityManager manager = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
            if (manager != null)
            {
                ConfigurationInfo info = manager.getDeviceConfigurationInfo();
                if (info != null)
                    gles = info.getGlEsVersion();
                ActivityManager.MemoryInfo mem = new ActivityManager.MemoryInfo();
                manager.getMemoryInfo(mem);
                memory = String.format(Locale.US, "%d MB free of %d MB", mem.availMem / (1024 * 1024),
                        mem.totalMem / (1024 * 1024));
            }
        }
        catch (Exception ignored)
        {
        }

        String storage = "?";
        try
        {
            StatFs stat = new StatFs(Environment.getDataDirectory().getPath());
            storage = String.format(Locale.US, "%d MB free of %d MB",
                    (stat.getAvailableBlocksLong() * stat.getBlockSizeLong()) / (1024 * 1024),
                    (stat.getBlockCountLong() * stat.getBlockSizeLong()) / (1024 * 1024));
        }
        catch (Exception ignored)
        {
        }

        return new String[] {
                Build.MANUFACTURER + " " + Build.MODEL,
                "Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")",
                "ABI " + abis,
                "screen " + pixels + ", " + dpi + " dpi, " + refresh + " Hz",
                "GLES " + gles,
                "memory " + memory + ", internal storage " + storage
        };
    }

    private static String[] runInfo(Context context, GameConfig config, File home)
    {
        File session = new File(home, "session.run");
        boolean marker = session.isFile();
        String gameDir = config.getGameDir();
        return new String[] {
                "last run: " + (marker
                        ? "did not quit - it ended in an error or a crash (session.run is still there)"
                        : "quit normally"),
                marker ? "session file: " + tail(session, 8).trim() : "",
                "game folder: " + (gameDir.isEmpty() ? "(none)" : gameDir),
                "home: " + home.getAbsolutePath(),
                "launcher.cfg: " + config.getFile().getAbsolutePath(),
                "",
                tail(config.getFile(), 40)
        };
    }

    // ---------------------------------------------------------------------------------------------------------------
    // files
    // ---------------------------------------------------------------------------------------------------------------

    /** The crash reports, oldest first. */
    private static File[] crashReports(File engineDir)
    {
        File dir = new File(engineDir, "crash");
        File[] files = dir.listFiles((parent, name) -> name.endsWith(".log"));
        if (files == null || files.length == 0)
            return new File[0];
        Arrays.sort(files, Comparator.comparingLong(File::lastModified));
        int from = Math.max(0, files.length - 3);
        return Arrays.copyOfRange(files, from, files.length);
    }

    /**
     * Crash reports put the signal, registers and call stack before the log ring. Include that header as well as the
     * recent ring: a plain tail can silently discard the exact stack needed to diagnose a native crash.
     */
    private static String crashReport(File file)
    {
        if (file == null || !file.isFile())
            return "(none)";
        if (file.length() <= 8 * 1024)
            return tail(file, 400);
        return head(file, 8 * 1024) + "\n--- recent log ring ---\n" + tail(file, 100);
    }

    /** Reads the beginning of a file, ending at a complete line. */
    private static String head(File file, int maxBytes)
    {
        try (RandomAccessFile input = new RandomAccessFile(file, "r"))
        {
            int count = (int) Math.min(input.length(), maxBytes);
            byte[] bytes = new byte[count];
            input.readFully(bytes);
            String text = new String(bytes, StandardCharsets.UTF_8);
            if (input.length() > count)
            {
                int newline = text.lastIndexOf('\n');
                if (newline >= 0)
                    text = text.substring(0, newline + 1);
            }
            return text;
        }
        catch (IOException e)
        {
            return "(cannot be read: " + e.getMessage() + ")";
        }
    }

    /** Reads the end of a file: the last lines, and at most about a quarter of the report each. */
    private static String tail(File file, int lines)
    {
        if (file == null || !file.isFile())
            return "(none)";
        long limit = Math.max(8 * 1024, MAX_CHARS / 4);
        try (RandomAccessFile input = new RandomAccessFile(file, "r"))
        {
            long length = input.length();
            long from = Math.max(0, length - limit);
            input.seek(from);
            byte[] bytes = new byte[(int) (length - from)];
            input.readFully(bytes);
            String text = new String(bytes, StandardCharsets.UTF_8);
            if (from > 0)
            {
                // a cut multi-byte character or line is noise: the first line is dropped
                int newline = text.indexOf('\n');
                text = newline < 0 ? "" : text.substring(newline + 1);
            }
            String[] all = text.split("\n", -1);
            if (all.length > lines)
            {
                StringBuilder out = new StringBuilder(text.length() / 2);
                for (int i = all.length - lines; i < all.length; i++)
                {
                    out.append(all[i]);
                    if (i < all.length - 1)
                        out.append('\n');
                }
                return out.toString();
            }
            return text;
        }
        catch (IOException e)
        {
            return "(cannot be read: " + e.getMessage() + ")";
        }
    }

    private static String describe(File file)
    {
        if (file == null || !file.exists())
            return "no file";
        return file.length() + " bytes, "
                + new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(new Date(file.lastModified()));
    }

    private static String shortPath(Context context, File file)
    {
        String path = file.getAbsolutePath();
        String files = context.getFilesDir().getAbsolutePath();
        return path.startsWith(files) ? "files" + path.substring(files.length()) : path;
    }

    private static void section(StringBuilder out, String title, String... lines)
    {
        if (lines.length == 0)
            return;
        out.append("\n--- ").append(title).append(" ---\n");
        for (String line : lines)
            out.append(line).append('\n');
    }
}

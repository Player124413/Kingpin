/*
 * Kingpin: Life of Crime, Android port.
 *
 * GameData: where the game's files are, and how "import from Files" gets them there.
 *
 * The port ships no game data: the player's own copy is needed (main/pak0.pak and the rest of what the retail
 * install has in main/). Two ways to point the game at it:
 *
 *   - a real folder on the device, e.g. /sdcard/Kingpin, which works when the app can read it (Android 11+: "All
 *     files access", granted once from the launcher's button);
 *   - an import: the folder is picked in the system file picker and copied into the app's own storage, which always
 *     works, and costs the size of the game in internal storage.
 */
package com.kingpin.lifeofcrime;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.DocumentsContract;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

public final class GameData
{
    /** Files that a Kingpin install cannot be without. */
    private static final String[] REQUIRED = { "pak0.pak" };

    private GameData()
    {
    }

    /** The folder an import goes to: <app files>/Kingpin, which the app always owns. */
    public static File importDir(Context context)
    {
        return new File(context.getFilesDir(), "Kingpin");
    }

    public static boolean canUseDeviceFolders()
    {
        // Android 11 and later gate real file system paths behind "All files access"; before that, a plain read
        // permission on external storage is enough (and the launcher asks for it).
        if (Build.VERSION.SDK_INT >= 30)
            return Environment.isExternalStorageManager();
        return true;
    }

    /** True when the folder has what the engine needs: main/ with the pak files in it. */
    public static boolean isValidGameDir(File dir)
    {
        if (dir == null || !dir.isDirectory())
            return false;
        File main = new File(dir, "main");
        if (!main.isDirectory())
            return false;
        boolean anyPak = false;
        File[] files = main.listFiles();
        if (files != null)
        {
            for (File file : files)
                if (file.isFile())
                {
                    if (file.getName().toLowerCase(java.util.Locale.US).endsWith(".pak"))
                        anyPak = true;
                }
        }
        if (!anyPak)
            return false;
        for (String required : REQUIRED)
            if (!new File(main, required).isFile())
                return false;
        return true;
    }

    /**
     * The folder to use for a path the player typed or picked: the path itself, one of its children, or its parent
     * (picking /sdcard instead of /sdcard/Kingpin is the common mistake).
     */
    public static File resolveGameDir(String path)
    {
        if (path == null || path.trim().isEmpty())
            return null;
        File dir = new File(path.trim());
        if (isValidGameDir(dir))
            return dir;
        File[] children = dir.listFiles();
        if (children != null)
        {
            for (File child : children)
                if (child.isDirectory() && isValidGameDir(child))
                    return child;
        }
        File parent = dir.getParentFile();
        if (parent != null && isValidGameDir(parent))
            return parent;
        return null;
    }

    /** Where a real device folder of the game usually is, looked at when the player has not chosen one yet. */
    public static String findCommonLocation()
    {
        String[] guesses = { "/sdcard/Kingpin", "/sdcard/kingpin", "/sdcard/Games/Kingpin",
                "/sdcard/Download/Kingpin", "/storage/emulated/0/Kingpin" };
        for (String guess : guesses)
        {
            File dir = new File(guess);
            if (isValidGameDir(dir))
                return dir.getAbsolutePath();
        }
        return null;
    }

    /**
     * Writes the engine's own file of the game folder, main/retail.cfg, where a desktop install puts it
     * (CMakeLists.txt's install step): the community patch's settings, which the player can `exec retail.cfg` for the
     * game's original look. The APK carries it in its assets (app/build.gradle's shipAssets task).
     *
     * It is written only when the game folder does not have one, and a failure is not an error: the game runs without
     * it, and a folder that cannot be written to (a read-only mount) is left as it is.
     */
    public static void ensureRetailCfg(Context context, File gameDir)
    {
        if (gameDir == null || !gameDir.isDirectory())
            return;
        File main = new File(gameDir, "main");
        File target = new File(main, "retail.cfg");
        if (target.isFile())
            return;
        if (!main.isDirectory() && !main.mkdirs())
            return;
        try (InputStream in = context.getAssets().open("main/retail.cfg");
             OutputStream out = new FileOutputStream(target, false))
        {
            byte[] buffer = new byte[16 * 1024];
            int read;
            while ((read = in.read(buffer)) > 0)
                out.write(buffer, 0, read);
        }
        catch (Exception ignored)
        {
            // no asset (a build without ship/), or no room to write: the game does not need the file
        }
    }

    public interface Progress
    {
        /** @return false to cancel the copy */
        boolean onProgress(String name, long bytes, int files);
    }

    /**
     * Copies a folder picked in the system file picker into dest. Reads through the content resolver, so it works for
     * any storage the picker can reach (an SD card, a USB stick, a cloud provider's folder).
     */
    public static long importTree(Context context, Uri treeUri, File dest, Progress progress) throws IOException
    {
        ContentResolver resolver = context.getContentResolver();
        String rootId = DocumentsContract.getTreeDocumentId(treeUri);
        long[] total = new long[2]; // bytes, files
        copyDocument(resolver, treeUri, rootId, dest, progress, total, 0);
        return total[0];
    }

    private static void copyDocument(ContentResolver resolver, Uri treeUri, String documentId, File dest,
                                     Progress progress, long[] total, int depth) throws IOException
    {
        if (depth > 8)
            return;
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, documentId);
        String[] columns = { DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE };
        try (Cursor cursor = resolver.query(children, columns, null, null, null))
        {
            if (cursor == null)
                return;
            while (cursor.moveToNext())
            {
                String id = cursor.getString(0);
                String name = cursor.getString(1);
                String mime = cursor.getString(2);
                if (name == null || name.isEmpty() || name.equals(".") || name.equals(".."))
                    continue;
                // a name with a slash in it would escape dest
                name = name.replace('/', '_');
                File target = new File(dest, name);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime))
                {
                    //noinspection ResultOfMethodCallIgnored
                    target.mkdirs();
                    copyDocument(resolver, treeUri, id, target, progress, total, depth + 1);
                }
                else
                {
                    Uri fileUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, id);
                    long copied = copyFile(resolver, fileUri, target);
                    total[0] += copied;
                    total[1]++;
                    if (progress != null && !progress.onProgress(name, total[0], (int) total[1]))
                        return;
                }
            }
        }
    }

    private static long copyFile(ContentResolver resolver, Uri uri, File target) throws IOException
    {
        File parent = target.getParentFile();
        if (parent != null && !parent.isDirectory())
        {
            //noinspection ResultOfMethodCallIgnored
            parent.mkdirs();
        }
        long copied = 0;
        try (InputStream in = resolver.openInputStream(uri))
        {
            if (in == null)
                return 0;
            try (OutputStream out = new FileOutputStream(target, false))
            {
                byte[] buffer = new byte[128 * 1024];
                int read;
                while ((read = in.read(buffer)) > 0)
                {
                    out.write(buffer, 0, read);
                    copied += read;
                }
            }
        }
        return copied;
    }
}

package org.openac.app;

import android.content.ActivityNotFoundException;
import android.content.ContentValues;
import android.content.Intent;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.util.Log;

import java.io.File;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

import org.libsdl.app.SDLActivity;

/**
 * Hosts the native app (libmain.so, SDL linked into it statically). The launcher's panel and the drive are each one of
 * these, in processes of their own: SDL and the native app hold one activity a process.
 *
 * Both read the open-ac folder (the cars and tracks, android/README.md) through the documents provider, by the access
 * the player gave once in the system's folder picker: DocumentTree, and the engine's src/platform/document_tree.h.
 */
abstract class AppActivity extends SDLActivity {
    private static final String EXTERNAL_STORAGE = "com.android.externalstorage.documents";
    private static final int REQUEST_FOLDER = 4100;

    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    // A Quest's panel and its headset activity have no system bars to hide: going full screen changes nothing, while
    // SDL, each time a window is made full screen, waits for the new size that never comes (500 ms before the first
    // frame).
    @Override
    protected boolean sendCommand(int command, Object data) {
        if (command == COMMAND_CHANGE_WINDOW_STYLE) return true;
        return super.sendCommand(command, data);
    }

    // SDL's main returned: SDL finishes the activity but keeps the process, which cannot run the app again. Leave
    // nothing to restart: the task leaves Recents and the process ends with the activity.
    @Override
    public void finish() {
        if (mSDLMainFinished) finishAndRemoveTask();
        else super.finish();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (mSDLMainFinished) android.os.Process.killProcess(android.os.Process.myPid());
    }

    // The activity closed by the system (the Quest's Quit): SDL asks the native app to quit and waits a second for it,
    // then lets the activity go and the process stay. Once it has returned, nothing is left to run: the process ends.
    @Override
    protected void main() {
        super.main();
        if (isFinishing() || isDestroyed()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    private DocumentTree documents;
    private volatile String folderPick;

    private synchronized DocumentTree documents() {
        if (documents == null) documents = new DocumentTree(getContentResolver());
        return documents;
    }

    /**
     * Called from native code: shows the system's folder picker, at `start` (a folder picked before) when there is one,
     * else at the storage's open-ac folder. The answer comes from takeFolderPick.
     */
    public boolean pickFolder(String start) {
        folderPick = null;
        offerLibraryFolder();
        runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                       | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            Uri at = DocumentsContract.buildDocumentUri(EXTERNAL_STORAGE, "primary:" + LIBRARY);
            if (start != null && start.startsWith("content://") && documents().info(start) != null) {
                try {
                    Uri tree = Uri.parse(start);
                    at = DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
                } catch (IllegalArgumentException e) {
                    Log.i("open-ac", "Not a folder: " + start);
                }
            }
            i.putExtra(DocumentsContract.EXTRA_INITIAL_URI, at);
            try {
                startActivityForResult(i, REQUEST_FOLDER);
            } catch (ActivityNotFoundException | SecurityException e) {
                Log.i("open-ac", "No folder picker: " + e);
                folderPick = "F";
            }
        });
        return true;
    }

    // The open-ac folder the picker opens at: Documents/open-ac, made when it is not there yet, so that a new player
    // only has to confirm it. An app cannot make a folder at the top of the shared storage, but it can add files to
    // Documents without any permission, through the media store: a README saying what goes in the folder makes it.
    private static final String LIBRARY = "Documents/open-ac";
    private static final String README =
        "open-ac drives the Assetto Corsa cars and tracks in this folder.\n\n"
        + "Put each car's folder in cars/ and each track's in tracks/, as the game's content folder has them:\n"
        + "cars/abarth500, tracks/magione. From a PC, copy them over the headset's USB file transfer.\n";

    private void offerLibraryFolder() {
        if (new File(Environment.getExternalStorageDirectory(), LIBRARY).isDirectory()) return;
        ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, "README.txt");
        v.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, LIBRARY + "/");
        try {
            Uri made = getContentResolver().insert(MediaStore.Files.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY), v);
            if (made == null) return;
            try (OutputStream out = getContentResolver().openOutputStream(made)) {
                if (out != null) out.write(README.getBytes(StandardCharsets.UTF_8));
            }
            Log.i("open-ac", "Made " + LIBRARY);
        } catch (Exception e) { // what the media store throws when it will not
            Log.w("open-ac", "Cannot make " + LIBRARY + ": " + e);
        }
    }

    /**
     * Called from native code: the picker's answer once, then null (also while it is open). "T" and the folder's tree
     * URI, kept across runs; "C" (given up); "K" (its provider does not let the app keep using it); "F" (no picker).
     */
    public String takeFolderPick() {
        String a = folderPick;
        folderPick = null;
        return a;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == REQUEST_FOLDER) {
            Uri tree = resultCode == RESULT_OK && data != null ? data.getData() : null;
            Log.i("open-ac", "Folder picked: " + tree);
            folderPick = tree == null ? "C" : documents().keep(tree) ? "T" + tree : "K";
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    // Called from native code (the engine's src/platform/document_tree.cpp): the open-ac folder's files by their paths.
    public String docUri(String path) { return documents().uri(path); }
    public String docInfo(String path) { return documents().info(path); }
    public String[] docList(String dir) { return documents().list(dir); }
    public String docCreate(String path, boolean dir) { return documents().create(path, dir); }
    public boolean docRemove(String path) { return documents().remove(path); }
    public boolean docRename(String from, String to) { return documents().rename(from, to); }
    public String docTreeName(String tree) { return documents().treeName(tree); }
    public boolean docTreeAccess(String tree) { return documents().hasAccess(tree); }
    public boolean docForgetTree(String tree) {
        documents().release(tree);
        return true;
    }
}

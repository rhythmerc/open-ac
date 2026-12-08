package org.openac.app;

import org.libsdl.app.SDLActivity;

/**
 * Hosts the native app (libmain.so, SDL linked into it statically). The launcher's panel and the drive are each one of
 * these, in processes of their own: SDL and the native app hold one activity a process.
 */
abstract class AppActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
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
}

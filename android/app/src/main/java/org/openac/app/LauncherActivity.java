package org.openac.app;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.HashSet;
import java.util.Set;

/** The launcher (src/app/launcher.h): a panel in the headset's home, what the app's icon starts. */
public class LauncherActivity extends AppActivity {
    @Override
    protected String[] getArguments() {
        return new String[] { "--launcher" };
    }

    private final Set<String> seen = new HashSet<>();

    // Which kinds of pointer events the headset sends, each once (logcat, tag open-ac).
    private void note(MotionEvent e) {
        String kind = MotionEvent.actionToString(e.getActionMasked()) + " source 0x" + Integer.toHexString(e.getSource())
                + " tool " + e.getToolType(0);
        if (seen.add(kind)) Log.i("open-ac", "panel input: " + kind);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent e) {
        note(e);
        return super.dispatchTouchEvent(e);
    }

    // SDL passes on hovering and scrolling (the thumbstick) only from what calls itself a mouse. The headset's pointer may
    // come as a finger: it is a mouse here until it presses.
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        note(e);
        int tool = e.getToolType(0), action = e.getActionMasked();
        if (e.isFromSource(InputDevice.SOURCE_CLASS_POINTER)
                && (tool == MotionEvent.TOOL_TYPE_FINGER || tool == MotionEvent.TOOL_TYPE_UNKNOWN)
                && (action == MotionEvent.ACTION_HOVER_MOVE || action == MotionEvent.ACTION_SCROLL)) {
            onNativeMouse(0, MotionEvent.ACTION_HOVER_MOVE, e.getX(), e.getY(), false);
            if (action == MotionEvent.ACTION_SCROLL)
                onNativeMouse(0, action, e.getAxisValue(MotionEvent.AXIS_HSCROLL), e.getAxisValue(MotionEvent.AXIS_VSCROLL), false);
            return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    // --- open-ac's update (docs/UPDATES.md) ---

    private static final String INSTALLED = "org.openac.app.UPDATE_INSTALLED";
    // The APK waiting while the player is on the system's page for allowing installs from open-ac.
    private volatile String waitingApk;
    private BroadcastReceiver installAnswers;

    /**
     * Called from native code (src/app/launcher_update.cpp): the downloaded APK handed to the system's installer, which
     * asks the player to confirm; open-ac is then replaced and started again. 2: the installer asked; 1: installs from
     * open-ac are not allowed yet, so the system's page for that is open, and the install goes on when the player comes
     * back having allowed it; 0: it failed (logcat has why).
     */
    public int installApk(String path) {
        if (!getPackageManager().canRequestPackageInstalls()) {
            waitingApk = path;
            runOnUiThread(() -> {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
                } catch (Exception e) {
                    Log.w("open-ac", "No page for allowing installs: " + e);
                }
            });
            return 1;
        }
        waitingApk = null;
        listenForInstall();
        File apk = new File(path);
        PackageInstaller installer = getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(getPackageName());
        int id = -1;
        try {
            id = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(id)) {
                try (InputStream in = new FileInputStream(apk); OutputStream out = session.openWrite("open-ac.apk", 0, apk.length())) {
                    byte[] buf = new byte[1 << 16];
                    for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
                    session.fsync(out);
                }
                Intent answer = new Intent(INSTALLED).setPackage(getPackageName());
                int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
                session.commit(PendingIntent.getBroadcast(this, id, answer, flags).getIntentSender());
            }
            Log.i("open-ac", "Update handed to the installer: " + path);
            return 2;
        } catch (Exception e) {
            Log.w("open-ac", "Update not installed: " + e);
            if (id >= 0) {
                try {
                    installer.abandonSession(id);
                } catch (Exception ignored) {
                }
            }
            return 0;
        }
    }

    // The installer's answers: its own confirmation to show (the player's), or how it went.
    private void listenForInstall() {
        if (installAnswers != null) return;
        installAnswers = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                    Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                    if (confirm != null) startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
                } else if (status != PackageInstaller.STATUS_SUCCESS) {
                    Log.w("open-ac", "Update not installed: " + status + " " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
                }
            }
        };
        IntentFilter filter = new IntentFilter(INSTALLED);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(installAnswers, filter, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(installAnswers, filter);
    }

    @Override
    protected void onResume() {
        super.onResume();
        // Back from the page for allowing installs: allowed, the install goes on.
        String apk = waitingApk;
        if (apk != null && getPackageManager().canRequestPackageInstalls()) {
            waitingApk = null;
            new Thread(() -> installApk(apk)).start();
        }
    }

    @Override
    protected void onDestroy() {
        if (installAnswers != null) {
            try {
                unregisterReceiver(installAnswers);
            } catch (IllegalArgumentException ignored) {
            }
            installAnswers = null;
        }
        super.onDestroy();
    }

    /** Starts the drive args.txt describes, immersive. Called from the native app, which then ends. */
    public void startDrive() {
        startActivity(new Intent(this, OpenAcActivity.class)
                .setAction(Intent.ACTION_MAIN)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                .putExtra(OpenAcActivity.FROM_LAUNCHER, true));
    }
}

package org.openac.app;

import android.app.PendingIntent;
import android.content.Intent;

/**
 * The drive, immersive: what args.txt in the app's storage describes. Started by the launcher, or straight from adb
 * (tools/quest.sh run), which skips the launcher.
 */
public class OpenAcActivity extends AppActivity {
    static final String FROM_LAUNCHER = "org.openac.app.FROM_LAUNCHER";

    @Override
    protected String[] getArguments() {
        return getIntent().getBooleanExtra(FROM_LAUNCHER, false) ? new String[] { "--launched" } : new String[0];
    }

    /**
     * Back to the launcher's panel: the headset's home opens, then the panel in it. Called from the native app, which
     * then ends.
     */
    public void openLauncher() {
        Intent panel = new Intent(getApplicationContext(), LauncherActivity.class)
                .setAction(Intent.ACTION_MAIN)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        PendingIntent pending = PendingIntent.getActivity(getApplicationContext(), 0, panel,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        startActivity(new Intent(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_HOME)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                .putExtra("extra_launch_in_home_pending_intent", pending));
    }
}

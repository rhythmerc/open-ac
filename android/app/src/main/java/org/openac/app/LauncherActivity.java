package org.openac.app;

import android.content.Intent;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;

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

    /** Starts the drive args.txt describes, immersive. Called from the native app, which then ends. */
    public void startDrive() {
        startActivity(new Intent(this, OpenAcActivity.class)
                .setAction(Intent.ACTION_MAIN)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                .putExtra(OpenAcActivity.FROM_LAUNCHER, true));
    }
}

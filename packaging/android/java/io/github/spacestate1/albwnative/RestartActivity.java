package io.github.spacestate1.albwnative;

import android.app.Activity;
import android.app.ActivityOptions;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.view.Display;

/* Runs in its own process (the manifest's android:process=":restart"): ends the game's process,
 * starts the game again, ends itself. A process cannot restart itself on Android.
 * EXTRA_TO_MAIN: start it on the main display (ALBWActivity: it was started on a dual-screen device's
 * bottom panel); the new start carries EXTRA_ON_MAIN so it does not move again. */
public class RestartActivity extends Activity {
    static final String EXTRA_TO_MAIN = "toMain", EXTRA_ON_MAIN = "albwOnMain";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        int pid = getIntent().getIntExtra("pid", -1);
        if (pid > 0) android.os.Process.killProcess(pid);
        Intent i = new Intent(this, ALBWActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        Bundle opts = null;
        if (getIntent().getBooleanExtra(EXTRA_TO_MAIN, false)) {
            i.putExtra(EXTRA_ON_MAIN, true);
            if (Build.VERSION.SDK_INT >= 26) opts = ActivityOptions.makeBasic().setLaunchDisplayId(Display.DEFAULT_DISPLAY).toBundle();
        }
        startActivity(i, opts);
        finish();
        Runtime.getRuntime().exit(0);
    }
}

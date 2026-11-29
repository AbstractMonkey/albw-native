package io.github.spacestate1.albwnative;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/* Runs in its own process (the manifest's android:process=":restart"): ends the game's process,
 * starts the game again, ends itself. A process cannot restart itself on Android. */
public class RestartActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        int pid = getIntent().getIntExtra("pid", -1);
        if (pid > 0) android.os.Process.killProcess(pid);
        Intent i = new Intent(this, ALBWActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
        Runtime.getRuntime().exit(0);
    }
}

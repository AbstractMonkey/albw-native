package io.github.spacestate1.albwnative;

import android.content.Intent;
import org.libsdl.app.SDLActivity;

/* SDL's activity with two additions:
 *  - the native code it loads and starts is libalbwboot.so (packaging/android/boot.c), which loads the
 *    game (libmain.so) at its fixed address;
 *  - albwRestart (menu: File > Reset game, native/platform/platform.c): RestartActivity, in a process
 *    of its own, ends this process and starts the game again. */
public class ALBWActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL3", "albwboot" };
    }

    public void albwRestart() {
        Intent i = new Intent(this, RestartActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        i.putExtra("pid", android.os.Process.myPid());
        startActivity(i);
    }
}

package io.github.spacestate1.albwnative;

import android.app.Activity;
import android.app.Presentation;
import android.content.Context;
import android.graphics.Color;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;

/* The bottom screen on a second display (GitHub issue 23: the AYN Thor's bottom panel). The game says
 * which mode layout.cfg asks for (ALBWActivity.albwSecondScreen: 0 off, 1 on, 2 auto); this class finds
 * the display, shows a Presentation with a SurfaceView on it, and passes the Surface and the panel's
 * touches to the game (native/platform/screen2.c). It follows displays coming and going.
 *
 *   auto: a presentation display built into the device: the AYN Thor's (its maker or model says so), or
 *         one Android reports as internal (hidden Display.getType() == 1). A TV on HDMI or a cast screen
 *         is not used.
 *   on:   the first presentation display, whatever it is. */
final class SecondScreen implements DisplayManager.DisplayListener {
    private static final String TAG = "albw";
    private static final int MODE_OFF = 0, MODE_ON = 1, MODE_AUTO = 2;
    private static final int TYPE_INTERNAL = 1;   /* Display.TYPE_INTERNAL (hidden API) */

    private final Activity activity;
    private final DisplayManager displays;
    private final Handler main = new Handler(Looper.getMainLooper());
    private int mode = -1;
    private Panel panel;

    SecondScreen(Activity activity) {
        this.activity = activity;
        this.displays = (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
    }

    /* any thread */
    void setMode(final int m) {
        main.post(new Runnable() {
            @Override public void run() {
                if (mode < 0) displays.registerDisplayListener(SecondScreen.this, main);
                mode = m;
                update();
            }
        });
    }

    /* the activity ends */
    void close() {
        main.post(new Runnable() {
            @Override public void run() {
                displays.unregisterDisplayListener(SecondScreen.this);
                if (panel != null) panel.dismiss();
                panel = null;
            }
        });
    }

    @Override public void onDisplayAdded(int id) { update(); }
    @Override public void onDisplayRemoved(int id) { update(); }
    @Override public void onDisplayChanged(int id) { }

    static boolean builtIn(Display d) {
        String maker = Build.MANUFACTURER == null ? "" : Build.MANUFACTURER.toLowerCase();
        String model = Build.MODEL == null ? "" : Build.MODEL.toLowerCase();
        if (maker.contains("ayn") || model.contains("thor")) return true;
        try {
            Object t = Display.class.getMethod("getType").invoke(d);
            return t instanceof Integer && (Integer) t == TYPE_INTERNAL;
        } catch (Exception e) {
            return false;
        }
    }

    private Display pick() {
        if (mode != MODE_ON && mode != MODE_AUTO) return null;
        int own = Display.DEFAULT_DISPLAY;
        if (Build.VERSION.SDK_INT >= 30 && activity.getDisplay() != null) own = activity.getDisplay().getDisplayId();
        for (Display d : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (d.getDisplayId() == own) continue;
            if (mode == MODE_ON || builtIn(d)) return d;
        }
        return null;
    }

    private void update() {
        Display d = pick();
        if (panel != null && (d == null || panel.getDisplay().getDisplayId() != d.getDisplayId())) {
            panel.dismiss();
            panel = null;
        }
        if (d != null && panel == null && !activity.isFinishing()) {
            Panel p = new Panel(activity, d);
            try {
                p.show();
                panel = p;
                Log.i(TAG, "second screen: display " + d.getDisplayId() + " (" + d.getName() + ")");
            } catch (WindowManager.InvalidDisplayException e) {
                Log.w(TAG, "second screen: cannot show on display " + d.getDisplayId(), e);
            }
        }
    }

    /* the panel: one SurfaceView, the whole display */
    private static final class Panel extends Presentation {
        Panel(Context context, Display display) { super(context, display); }

        @Override
        protected void onCreate(Bundle state) {
            super.onCreate(state);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_FULLSCREEN);
            SurfaceView view = new SurfaceView(getContext());
            view.setBackgroundColor(Color.TRANSPARENT);
            view.getHolder().addCallback(new SurfaceHolder.Callback() {
                @Override public void surfaceCreated(SurfaceHolder h) { }
                @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hgt) {
                    ALBWActivity.albwBottomSurface(h.getSurface());
                }
                @Override public void surfaceDestroyed(SurfaceHolder h) {
                    ALBWActivity.albwBottomSurface(null);
                }
            });
            view.setOnTouchListener(new View.OnTouchListener() {
                @Override public boolean onTouch(View v, MotionEvent e) {
                    int a = e.getActionMasked();
                    boolean down = a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_MOVE || a == MotionEvent.ACTION_POINTER_DOWN
                            || a == MotionEvent.ACTION_POINTER_UP;   /* the first finger is still down */
                    ALBWActivity.albwBottomTouch(down ? 1 : 0, Math.round(e.getX(0)), Math.round(e.getY(0)), v.getWidth(), v.getHeight());
                    return true;
                }
            });
            setContentView(view);
        }
    }
}

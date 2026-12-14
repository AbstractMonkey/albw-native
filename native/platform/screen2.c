/* Android: the bottom screen on a second display (GitHub issue 23: the AYN Thor's bottom panel).
 * #included by platform.c (ALBW_ANDROID) after vpad.c.
 *
 * Java (packaging/android/java/.../SecondScreen.java) shows a Presentation with a SurfaceView on the
 * second display that layout.cfg second_screen allows (auto: a built-in one, on: any presentation
 * display, off: none) and hands its Surface to albwBottomSurface, its touches to albwBottomTouch. The
 * renderer's thread makes an EGL window surface of it with the game's own context and config; each
 * frame, after the window's picture, the bottom screen is composited into it at the panel's size and
 * swapped (swap interval 0: the window's swap paces the game). The window then shows the top screen
 * alone (plat_layout_update) and a finger on the panel is the stylus.
 *
 * The JNI calls come from Java's UI thread; the surface is taken over on the renderer's thread at the
 * next frame (s2_apply). Only integers cross JNI: the game library is hard-float, Android's JNI softfp.
 * libmain.so is loaded by libalbwboot.so (not by Java), so the natives are registered here
 * (RegisterNatives on the activity's class) before Java is told the mode. */
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <pthread.h>

static pthread_mutex_t s2_mx = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *s2_pending;      /* the Surface Java handed over last (taken by s2_apply) */
static int s2_pending_set;
static ANativeWindow *s2_win;          /* in use on the renderer's thread */
static EGLSurface s2_surf = EGL_NO_SURFACE;
static EGLDisplay s2_dpy = EGL_NO_DISPLAY;
static int s2_mode_sent = -1, s2_ready;
static volatile int s2_down, s2_tx, s2_ty, s2_tw, s2_th;   /* the panel's finger, view pixels */

static void JNICALL s2_jni_surface(JNIEnv *env, jclass cls, jobject surface) {
    (void)cls;
    ANativeWindow *w = surface ? ANativeWindow_fromSurface(env, surface) : NULL;
    pthread_mutex_lock(&s2_mx);
    if (s2_pending) ANativeWindow_release(s2_pending);
    s2_pending = w;
    s2_pending_set = 1;
    pthread_mutex_unlock(&s2_mx);
    if (!w) s2_down = 0;
}

static void JNICALL s2_jni_touch(JNIEnv *env, jclass cls, jint down, jint x, jint y, jint w, jint h) {
    (void)env, (void)cls;
    s2_tx = x, s2_ty = y, s2_tw = w, s2_th = h;
    s2_down = down;
}

static int s2_active(void) { return s2_surf != EGL_NO_SURFACE; }

/* once: the natives, then the mode; again whenever the setting changes */
static void s2_tell_java(void) {
    int mode = g_layout_cfg.second_screen;
    if (mode == s2_mode_sent) return;
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    jclass cls = env && act ? (*env)->GetObjectClass(env, act) : NULL;
    if (!cls) return;
    if (!s2_ready) {
        static const JNINativeMethod m[] = {
            {"albwBottomSurface", "(Landroid/view/Surface;)V", (void *)s2_jni_surface},
            {"albwBottomTouch", "(IIIII)V", (void *)s2_jni_touch},
        };
        if ((*env)->RegisterNatives(env, cls, m, 2) != 0) {
            (*env)->ExceptionClear(env);
            fprintf(stderr, "screen2: cannot register the natives: no second screen\n");
            s2_mode_sent = mode;
            return;
        }
        s2_ready = 1;
    }
    jmethodID set = (*env)->GetMethodID(env, cls, "albwSecondScreen", "(I)V");
    if (set) (*env)->CallVoidMethod(env, act, set, (jint)mode);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, cls);
    s2_mode_sent = mode;
}

static void s2_drop(void) {
    if (s2_surf != EGL_NO_SURFACE) {
        if (eglGetCurrentSurface(EGL_DRAW) == s2_surf) SDL_GL_MakeCurrent(win, ctx);
        eglDestroySurface(s2_dpy, s2_surf);
        s2_surf = EGL_NO_SURFACE;
    }
    if (s2_win) ANativeWindow_release(s2_win);
    s2_win = NULL;
}

/* the renderer's thread, once a frame before the layout: a new or lost Surface */
static void s2_apply(void) {
    s2_tell_java();
    pthread_mutex_lock(&s2_mx);
    if (!s2_pending_set) { pthread_mutex_unlock(&s2_mx); return; }
    ANativeWindow *w = s2_pending;
    s2_pending = NULL;
    s2_pending_set = 0;
    pthread_mutex_unlock(&s2_mx);
    int was = s2_active();
    s2_drop();
    if (w) {
        s2_dpy = eglGetCurrentDisplay();
        EGLContext c = eglGetCurrentContext();
        EGLint id = 0, n = 0, vid = 0;
        EGLConfig cfg = NULL;
        if (s2_dpy != EGL_NO_DISPLAY && c != EGL_NO_CONTEXT && eglQueryContext(s2_dpy, c, EGL_CONFIG_ID, &id)) {
            const EGLint want[] = {EGL_CONFIG_ID, id, EGL_NONE};
            if (!eglChooseConfig(s2_dpy, want, &cfg, 1, &n)) n = 0;
        }
        if (n == 1) {
            if (eglGetConfigAttrib(s2_dpy, cfg, EGL_NATIVE_VISUAL_ID, &vid)) ANativeWindow_setBuffersGeometry(w, 0, 0, vid);
            s2_surf = eglCreateWindowSurface(s2_dpy, cfg, w, NULL);
        }
        if (s2_surf == EGL_NO_SURFACE) {
            fprintf(stderr, "screen2: no EGL surface for the second display (config %d, error %#x): the bottom screen stays here\n",
                    id, eglGetError());
            ANativeWindow_release(w);
        } else {
            s2_win = w;
            fprintf(stderr, "screen2: bottom screen on the second display (%dx%d)\n", ANativeWindow_getWidth(w),
                    ANativeWindow_getHeight(w));
        }
    } else if (was) {
        fprintf(stderr, "screen2: second display gone: both screens in the window\n");
    }
    if (was != s2_active()) plat_layout_update();
}

/* frame interpolation's presentation signature (platform.c plat_interp_geom): whether the bottom surface is up, and
   its drawable pixels (0 x 0 when not) */
static int s2_geom(int *w, int *h) {
    EGLint ew = 0, eh = 0;
    if (s2_active()) {
        eglQuerySurface(s2_dpy, s2_surf, EGL_WIDTH, &ew);
        eglQuerySurface(s2_dpy, s2_surf, EGL_HEIGHT, &eh);
    }
    *w = ew, *h = eh;
    return s2_active();
}

/* the bottom screen's place on the panel (w x h pixels) */
static void s2_layout(int w, int h, Layout *l) { layout_compute_single(&g_layout_cfg, SCREEN_BOTTOM, w, h, l); }

/* after the window's picture, before its swap */
static void s2_draw(void) {
    if (!s2_active()) return;
    EGLContext c = eglGetCurrentContext();
    EGLSurface draw = eglGetCurrentSurface(EGL_DRAW), read = eglGetCurrentSurface(EGL_READ);
    if (!eglMakeCurrent(s2_dpy, s2_surf, s2_surf, c)) {
        fprintf(stderr, "screen2: cannot draw on the second display (error %#x): the bottom screen comes back here\n", eglGetError());
        s2_drop();
        plat_layout_update();
        return;
    }
    static EGLSurface interval_set;
    if (interval_set != s2_surf) { eglSwapInterval(s2_dpy, 0); interval_set = s2_surf; }
    EGLint w = 0, h = 0;
    eglQuerySurface(s2_dpy, s2_surf, EGL_WIDTH, &w);
    eglQuerySurface(s2_dpy, s2_surf, EGL_HEIGHT, &h);
    if (w > 0 && h > 0) {
        Layout l;
        s2_layout(w, h, &l);
        plat_composite(&l);
        eglSwapBuffers(s2_dpy, s2_surf);
    }
    eglMakeCurrent(s2_dpy, draw, read, c);
}

/* a finger on the panel: the stylus, in bottom-screen pixels */
static int s2_touch(int *tx, int *ty) {
    if (!s2_active() || !s2_down || s2_tw <= 0 || s2_th <= 0) return 0;
    Layout l;
    s2_layout(s2_tw, s2_th, &l);
    return layout_to_screen(&l, SCREEN_BOTTOM, (float)s2_tx, (float)s2_ty, tx, ty);
}

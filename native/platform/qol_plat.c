/* The SDL / GL side of the quality-of-life features (qol.h has the testable parts). #included by
 * platform.c after menu.c, so everything here lives in the save-state-excluded platform module.
 * Every function is noinline: plat_end_frame / plat_poll / menu_run call them, and their stack
 * frames must stay as save states recorded them.
 *
 *   background      layout.cfg background_pause / background_mute / background_input: pause the
 *                   game at the end of a frame while no window has focus (or the app is in the
 *                   background), mute the sound, let controllers keep driving it; focus loss also
 *                   drops hold-to-toggle latches and puts the controller light back to rest
 *   record / replay ALBW_RECORD=<file> writes each frame's input as a step script; ALBW_REPLAY=<file>
 *                   plays one back, and a "mark X Y Z" checkpoint that misses Link's position by more
 *                   than ALBW_REPLAY_TOL (default 0.5) stops the run. ALBW_RECORD_MARK=N (default 60,
 *                   0 = none) writes a checkpoint every N frames.
 *   controller light layout.cfg gamepad_led: red flash on damage, amber breathing at low health
 *   bug report      Esc > Support > Create bug report: bug-reports/albw-report-<time>/ next to the log
 *                   (report.txt, the logs, both screens as PNG); names of the user and the home
 *                   folder are replaced; nothing is uploaded
 *   startup timing  one "startup: rom .. ms, prewarm .. ms, first_frame .. ms" line on stderr
 *   durable files   stale "<file>.tmp" left by a crash between write and rename are removed */

/* builds without native/audio/output.c (the asset viewer, render tests): no sound to control */
__attribute__((weak, noinline)) void aud_out_set_volume(float gain) { (void)gain; }
__attribute__((weak, noinline)) void aud_out_set_mute(int on) { (void)on; }
__attribute__((weak, noinline)) int aud_out_list_devices(char (*names)[128], int max) {
    (void)names;
    (void)max;
    return 0;
}
__attribute__((weak, noinline)) int aud_out_set_device(const char *name) {
    (void)name;
    return 0;
}

static struct {
    int focused, app_bg;          /* a window has input focus; Android: the app is in the background */
    int muted;                    /* background mute applied */
    int hint_bg_input;            /* SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS as last set (-1 = never) */
    QolLed led;
    int led_live;                 /* this run changed a controller light (so it is put back to rest) */
    int led_retry_wait, led_retries;
    FILE *rec;                    /* ALBW_RECORD */
    QolRecorder recorder;
    long rec_mark_every, rec_frames, rec_last_frame;
    char *rp_text;                /* ALBW_REPLAY script */
    QolReplay rp;
    int rp_on, rp_has_cur;
    long rp_frames, rp_last_frame;
    QolFrame rp_cur;
    float rp_tol;
    uint64_t t_prewarm, t_first;
    int startup_printed;
} g_qol = {.focused = 1, .hint_bg_input = -1, .rec_last_frame = -1, .rp_last_frame = -1};

/* ROM header checks passed (native/sdk/fs.c calls this, on whichever thread opens the ROM; its weak
 * default does nothing). Microseconds in 32 bits: a plain atomic on every target (71 minutes). */
static uint32_t g_qol_rom_us;
__attribute__((noinline)) void plat_startup_mark_rom(void) {
    uint64_t us = SDL_GetTicksNS() / 1000u;
    uint32_t zero = 0, v = us > 0 && us < 0xFFFFFFFFu ? (uint32_t)us : 1u;
    __atomic_compare_exchange_n(&g_qol_rom_us, &zero, v, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
}

static __attribute__((noinline)) void plat_qol_prewarm_done(void) {
    if (!g_qol.t_prewarm) g_qol.t_prewarm = SDL_GetTicksNS();
}

static __attribute__((noinline)) int qol_app_focused(void) {
    if (g_qol.app_bg) return 0;
    SDL_WindowFlags wf = win ? SDL_GetWindowFlags(win) : 0;
    SDL_WindowFlags bf = win_bottom ? SDL_GetWindowFlags(win_bottom) : 0;
    return ((wf & SDL_WINDOW_INPUT_FOCUS) && !(wf & SDL_WINDOW_MINIMIZED)) ||
           ((bf & SDL_WINDOW_INPUT_FOCUS) && !(bf & SDL_WINDOW_MINIMIZED));
}

/* ------------------------------------------------------------------ controller light */
static __attribute__((noinline)) void qol_led_to_rest(void) {
    if (g_qol.led_live) {
        qol_led_reset(&g_qol.led);
        qol_led_step(&g_qol.led, -1, -1, 0);   /* the resting colour */
        input_set_led(g_qol.led.rgb[0], g_qol.led.rgb[1], g_qol.led.rgb[2]);
        g_qol.led_live = 0;
    }
    g_qol.led_retry_wait = g_qol.led_retries = 0;
    qol_led_reset(&g_qol.led);   /* the next live colour is sent again */
}

static __attribute__((noinline)) void qol_led_frame(void) {
    if (!g_layout_cfg.gamepad_led || !g_qol.focused) {
        if (g_qol.led_live) qol_led_to_rest();
        g_qol.led_retry_wait = g_qol.led_retries = 0;
        return;
    }
    int max = albw_rumble_player_max_hp(), hp = max > 0 ? albw_rumble_player_hp() : -1;
    int send = qol_led_step(&g_qol.led, hp, max, hp > 0 && rumble_hooks_is_low_hp(hp, max));
    if (!send && g_qol.led_retry_wait > 0 && --g_qol.led_retry_wait == 0) send = 1;
    if (send) {
        int cap = 0;
        int ok = input_set_led_checked(g_qol.led.rgb[0], g_qol.led.rgb[1], g_qol.led.rgb[2], &cap);
        if (ok > 0) g_qol.led_live = 1;
        if (ok < cap && g_qol.led_retries < 5) {
            g_qol.led_retries++;
            g_qol.led_retry_wait = 60;   /* bounded 1 Hz retry after transient HID failure */
        } else {
            g_qol.led_retry_wait = 0;
            if (ok == cap) g_qol.led_retries = 0;
        }
    }
}

/* a save state loaded: its health is no damage (rumble_hooks_reset does the same for rumble) */
static __attribute__((noinline)) void plat_qol_ss_loaded(void) {
    g_qol.led_retry_wait = g_qol.led_retries = 0;
    qol_led_reset(&g_qol.led);
}

/* ------------------------------------------------------------------ background */
static __attribute__((noinline)) void plat_qol_bg_sync(void) {
    int focused = qol_app_focused();
    int bg_input = g_layout_cfg.bg_input ? 1 : 0;
    if (bg_input != g_qol.hint_bg_input) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, bg_input ? "1" : "0");
        g_qol.hint_bg_input = bg_input;
    }
    input_set_bg_blocked(!focused && !bg_input);
    int mute = !focused && g_layout_cfg.bg_mute;
    if (mute != g_qol.muted) {
        aud_out_set_mute(mute);
        g_qol.muted = mute;
    }
    if (!focused && g_qol.focused) {   /* focus lost: no latch keeps a button down, light to rest */
        input_toggle_reset();
        qol_led_to_rest();
    }
    g_qol.focused = focused;
}

static __attribute__((noinline)) void plat_qol_event(const SDL_Event *e) {
    switch (e->type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED: case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_SHOWN: case SDL_EVENT_WINDOW_HIDDEN:
        plat_qol_bg_sync();
        break;
    case SDL_EVENT_DID_ENTER_BACKGROUND:
        g_qol.app_bg = 1;
        plat_qol_bg_sync();
        break;
    case SDL_EVENT_WILL_ENTER_FOREGROUND: case SDL_EVENT_DID_ENTER_FOREGROUND:
        g_qol.app_bg = 0;
        plat_qol_bg_sync();
        break;
    case SDL_EVENT_GAMEPAD_ADDED: case SDL_EVENT_GAMEPAD_REMOVED:
        g_qol.led_retry_wait = g_qol.led_retries = 0;
        qol_led_reset(&g_qol.led);   /* a new controller gets the colour on the next frame */
        break;
    default:
        break;
    }
}

/* input topology and release events handled live during background pause so controller hotplug,
 * remaps, and key/button releases are never dropped by a full replay buffer */
static int qol_is_input_bookkeeping(Uint32 t) {
    return t == SDL_EVENT_KEY_UP || t == SDL_EVENT_GAMEPAD_BUTTON_UP || t == SDL_EVENT_GAMEPAD_ADDED ||
           t == SDL_EVENT_GAMEPAD_REMOVED || t == SDL_EVENT_GAMEPAD_REMAPPED || t == SDL_EVENT_JOYSTICK_ADDED ||
           t == SDL_EVENT_JOYSTICK_REMOVED;
}

/* events kept through a background pause and put back afterwards: window / display / audio changes
 * and mouse releases; window/display events coalesce by (type, id) so geometry streams cannot fill
 * the buffer */
static int qol_keep_event(Uint32 t) {
    if (t == SDL_EVENT_WINDOW_MOUSE_ENTER || t == SDL_EVENT_WINDOW_MOUSE_LEAVE || t == SDL_EVENT_WINDOW_EXPOSED)
        return 0;
    return t == SDL_EVENT_QUIT || (t >= SDL_EVENT_DISPLAY_FIRST && t <= SDL_EVENT_DISPLAY_LAST) ||
           (t >= SDL_EVENT_WINDOW_FIRST && t <= SDL_EVENT_WINDOW_LAST) || t == SDL_EVENT_MOUSE_BUTTON_UP ||
           t == SDL_EVENT_AUDIO_DEVICE_ADDED || t == SDL_EVENT_AUDIO_DEVICE_REMOVED;
}

/* the game waits here, between two frames, until a window has focus again. Nothing is locked: the
 * sound thread keeps running (muted), so it never waits on this one. */
static __attribute__((noinline)) void qol_bg_pause_wait(void) {
    SDL_Event keep[128];
    int nkeep = 0;
    fprintf(stderr, "background: paused (no window has focus)\n");
    plat_rumble_pause_set(RMB_PAUSE_FOCUS, 1);
    aud_out_set_mute(1);
    while (!g_quit_req) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            /* either window closed (separate windows send no SDL_EVENT_QUIT), as in plat_poll */
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) g_quit_req = 1;
            plat_qol_event(&e);
            if (qol_is_input_bookkeeping(e.type)) {
                input_handle_event(&e);
                continue;
            }
            if (!qol_keep_event(e.type)) continue;
            int replaced = 0;
            if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) {
                for (int i = 0; i < nkeep; i++)
                    if (keep[i].type == e.type && keep[i].window.windowID == e.window.windowID) {
                        keep[i] = e; replaced = 1; break;
                    }
            } else if (e.type >= SDL_EVENT_DISPLAY_FIRST && e.type <= SDL_EVENT_DISPLAY_LAST) {
                for (int i = 0; i < nkeep; i++)
                    if (keep[i].type == e.type && keep[i].display.displayID == e.display.displayID) {
                        keep[i] = e; replaced = 1; break;
                    }
            }
            if (!replaced && nkeep < (int)(sizeof keep / sizeof *keep)) keep[nkeep++] = e;
        }
        if (g_qol.focused || !g_layout_cfg.bg_pause) break;
        SDL_WaitEventTimeout(NULL, 100);   /* wakes on the next event, leaves it queued */
    }
    for (int i = 0; i < nkeep; i++) SDL_PushEvent(&keep[i]);
    g_qol.muted = -1;   /* re-applied below */
    plat_qol_bg_sync();
    plat_rumble_focus_sync();
    pace_restart();     /* the paused time is not late frames */
    fprintf(stderr, "background: resumed\n");
}

/* ------------------------------------------------------------------ record / replay */
static __attribute__((noinline)) void qol_rec_write(const char *line) {
    if (g_qol.rec && line[0]) fwrite(line, 1, strlen(line), g_qol.rec);
}

static __attribute__((noinline)) void qol_replay_stop(const char *why) {
    fprintf(stderr, "replay: %s\n", why);
    g_qol.rp_on = 0;
    g_qol.rp_has_cur = 0;
}

static __attribute__((noinline)) int plat_qol_replaying(void) { return g_qol.rp_on; }

static __attribute__((noinline)) void plat_qol_input(PlatInput *pi) {
    char line[200];
    if (g_qol.rp_on) {
        if (g_plat_frames != g_qol.rp_last_frame) {
            g_qol.rp_last_frame = g_plat_frames;
            QolFrame f;
            float want[3];
            for (;;) {
                int r = qol_replay_next(&g_qol.rp, &f, want);
                if (r == QOL_RP_MARK) {
                    const float *got = route_player_pos();
                    float d = 0;
                    if (!got) {
                        fprintf(stderr, "replay: diverged at line %ld (frame %ld): mark %.3f %.3f %.3f, no player\n",
                                g_qol.rp.step_line, g_qol.rp_frames, want[0], want[1], want[2]);
                        g_quit_req = 1;
                        g_qol.rp_on = 0;
                        g_qol.rp_has_cur = 0;
                        break;
                    }
                    if (qol_mark_diverged(want, got, g_qol.rp_tol, &d)) {
                        fprintf(stderr, "replay: diverged at line %ld (frame %ld): mark %.3f %.3f %.3f, Link at "
                                "%.3f %.3f %.3f (off by %.3f > %.3f)\n", g_qol.rp.step_line, g_qol.rp_frames, want[0],
                                want[1], want[2], got[0], got[1], got[2], d, g_qol.rp_tol);
                        g_quit_req = 1;
                        g_qol.rp_on = 0;
                        g_qol.rp_has_cur = 0;
                        break;
                    }
                    continue;
                }
                if (r == QOL_RP_FRAME) {
                    g_qol.rp_cur = f;
                    g_qol.rp_has_cur = 1;
                    g_qol.rp_frames++;
                } else if (r == QOL_RP_END) {
                    snprintf(line, sizeof line, "done after %ld frames; the controls are yours", g_qol.rp_frames);
                    qol_replay_stop(line);
                } else {
                    snprintf(line, sizeof line, "stopped: %s", g_qol.rp.err);
                    qol_replay_stop(line);
                    g_quit_req = 1;
                }
                break;
            }
        }
        if (g_qol.rp_on && g_qol.rp_has_cur) {
            const QolFrame *f = &g_qol.rp_cur;
            pi->held = f->held | (f->touch ? KEY_TOUCH : 0);
            pi->cpad_x = f->cx;
            pi->cpad_y = f->cy;
            pi->touch = f->touch;
            pi->touch_x = f->tx;
            pi->touch_y = f->ty;
        }
    }
    if (g_qol.rec && g_plat_frames != g_qol.rec_last_frame) {
        g_qol.rec_last_frame = g_plat_frames;
        /* a checkpoint before this frame's input: a replay compares it at the same point */
        if (g_qol.rec_mark_every > 0 && g_qol.rec_frames > 0 && g_qol.rec_frames % g_qol.rec_mark_every == 0) {
            const float *p = route_player_pos();
            if (p) {
                if (qol_rec_flush(&g_qol.recorder, line, sizeof line)) qol_rec_write(line);
                qol_format_mark(line, sizeof line, p[0], p[1], p[2]);
                qol_rec_write(line);
            }
        }
        QolFrame f = {pi->held & ~(uint32_t)KEY_TOUCH, pi->cpad_x, pi->cpad_y, (uint8_t)(pi->touch != 0),
                      (int16_t)pi->touch_x, (int16_t)pi->touch_y};
        if (qol_rec_push(&g_qol.recorder, &f, line, sizeof line)) qol_rec_write(line);
        if (++g_qol.rec_frames % 600 == 0) fflush(g_qol.rec);
    }
}

static __attribute__((noinline)) void qol_record_replay_init(void) {
    const char *rp = getenv("ALBW_REPLAY"), *rec = getenv("ALBW_RECORD");
    if (rp && *rp) {
        FILE *f = fopen(rp, "rb");
        long n = -1;
        if (f && !fseek(f, 0, SEEK_END)) n = ftell(f);
        if (f && n >= 0 && !fseek(f, 0, SEEK_SET) && (g_qol.rp_text = (char *)malloc((size_t)n + 1))) {
            size_t got = fread(g_qol.rp_text, 1, (size_t)n, f);
            g_qol.rp_text[got] = 0;
            qol_replay_init(&g_qol.rp, g_qol.rp_text);
            const char *tol = getenv("ALBW_REPLAY_TOL");
            g_qol.rp_tol = tol && atof(tol) > 0 ? (float)atof(tol) : 0.5f;
            g_qol.rp_on = 1;
            fprintf(stderr, "replay: %s (%zu bytes, mark tolerance %.3f)\n", rp, got, g_qol.rp_tol);
        } else {
            fprintf(stderr, "replay: cannot read %s\n", rp);
        }
        if (f) fclose(f);
    }
    if (rec && *rec) {
        g_qol.rec = fopen(rec, "w");
        if (!g_qol.rec) {
            fprintf(stderr, "record: cannot write %s\n", rec);
            return;
        }
        qol_rec_init(&g_qol.recorder);
        const char *me = getenv("ALBW_RECORD_MARK");
        g_qol.rec_mark_every = me && *me ? atol(me) : 60;
        fprintf(g_qol.rec, "# ALBW input recording: play it back with ALBW_REPLAY=<this file>\n");
        fprintf(stderr, "record: %s (a mark every %ld frames)\n", rec, g_qol.rec_mark_every);
    }
}

/* ------------------------------------------------------------------ bug report */
static uint32_t qol_png_crc_table[256];

static __attribute__((noinline)) uint32_t qol_png_crc(uint32_t c, const uint8_t *p, size_t n) {
    if (!qol_png_crc_table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            qol_png_crc_table[i] = v;
        }
    for (size_t i = 0; i < n; i++) c = qol_png_crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c;
}

static void qol_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static __attribute__((noinline)) void qol_png_chunk(FILE *f, const char *type, const uint8_t *d, size_t n) {
    uint8_t h[8];
    qol_be32(h, (uint32_t)n);
    memcpy(h + 4, type, 4);
    uint32_t c = qol_png_crc(0xFFFFFFFFu, h + 4, 4);
    c = qol_png_crc(c, d, n) ^ 0xFFFFFFFFu;
    fwrite(h, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    qol_be32(h, c);
    fwrite(h, 1, 4, f);
}

/* rgba: glReadPixels rows (bottom first). An RGB PNG with "stored" (uncompressed) deflate blocks:
 * no zlib needed; 0 = written */
static __attribute__((noinline)) int qol_write_png(const char *path, const uint8_t *rgba, int w, int h) {
    size_t row = 1 + (size_t)w * 3, raw_n = row * (size_t)h;
    size_t blocks = raw_n / 65535 + 1, z_n = 2 + raw_n + blocks * 5 + 4;
    uint8_t *raw = (uint8_t *)malloc(raw_n), *z = (uint8_t *)malloc(z_n);
    FILE *f = raw && z ? fopen(path, "wb") : NULL;
    if (!f) { free(raw); free(z); return -1; }
    for (int y = 0; y < h; y++) {
        uint8_t *o = raw + (size_t)y * row;
        const uint8_t *s = rgba + (size_t)(h - 1 - y) * w * 4;
        *o++ = 0;   /* filter: none */
        for (int x = 0; x < w; x++, s += 4) { *o++ = s[0]; *o++ = s[1]; *o++ = s[2]; }
    }
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521u; b = (b + a) % 65521u; }
    size_t left = raw_n, at = 0;
    do {
        size_t n = left > 65535 ? 65535 : left;
        z[o++] = left == n;   /* BFINAL on the last block, BTYPE 00 = stored */
        z[o++] = (uint8_t)n; z[o++] = (uint8_t)(n >> 8);
        z[o++] = (uint8_t)~n; z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, raw + at, n);
        o += n; at += n; left -= n;
    } while (left);
    qol_be32(z + o, (b << 16) | a);
    o += 4;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    uint8_t ihdr[13];
    qol_be32(ihdr, (uint32_t)w);
    qol_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;   /* 8-bit RGB */
    fwrite(sig, 1, 8, f);
    qol_png_chunk(f, "IHDR", ihdr, 13);
    qol_png_chunk(f, "IDAT", z, o);
    qol_png_chunk(f, "IEND", NULL, 0);
    int bad = ferror(f);
    if (fclose(f)) bad = 1;
    free(raw);
    free(z);
    return bad ? -1 : 0;
}

/* the user's home folder and name, as they appear in paths and logs, and what replaces them */
typedef struct {
    const char *secret[6], *repl[6];
    char home_fwd[512];
    int n;
} QolRedactSet;

static __attribute__((noinline)) void qol_redact_set(QolRedactSet *s) {
    memset(s, 0, sizeof *s);
    const char *home = getenv("HOME"), *prof = getenv("USERPROFILE"), *u = getenv("USER"), *un = getenv("USERNAME");
    if (!u || !*u) u = getenv("LOGNAME");
    if (prof && strlen(prof) > 3) {
        s->secret[s->n] = prof; s->repl[s->n++] = "%USERPROFILE%";
        snprintf(s->home_fwd, sizeof s->home_fwd, "%s", prof);
        for (char *c = s->home_fwd; *c; c++) if (*c == '\\') *c = '/';
        s->secret[s->n] = s->home_fwd; s->repl[s->n++] = "%USERPROFILE%";
    }
    if (home && strlen(home) > 1) { s->secret[s->n] = home; s->repl[s->n++] = "~"; }
    if (u && *u) { s->secret[s->n] = u; s->repl[s->n++] = "<user>"; }
    if (un && *un && (!u || strcmp(u, un))) { s->secret[s->n] = un; s->repl[s->n++] = "<user>"; }
}

static __attribute__((noinline)) int qol_write_redacted(const char *path, const char *text, const QolRedactSet *s) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    char *line_in = NULL, *line_out = NULL;
    size_t in_cap = 0, out_cap = 0;
    int bad = 0;
    const char *p = text;
    while (*p && !bad) {
        const char *nl = strchr(p, '\n');
        size_t chunk = nl ? (size_t)(nl - p) + 1 : strlen(p);
        if (chunk + 1 > in_cap) {
            size_t nc = chunk + 1024;
            char *nb = (char *)realloc(line_in, nc);
            if (!nb) { bad = 1; break; }
            line_in = nb; in_cap = nc;
        }
        /* worst case: 1-char username -> "<user>" (6x) or 4-char profile -> "%USERPROFILE%" (3.25x) */
        size_t need = chunk * 7 + 1024;
        if (need > out_cap) {
            char *nb = (char *)realloc(line_out, need);
            if (!nb) { bad = 1; break; }
            line_out = nb; out_cap = need;
        }
        memcpy(line_in, p, chunk);
        line_in[chunk] = 0;
        qol_redact(line_in, line_out, out_cap, s->secret, s->repl, s->n);
        size_t len = strlen(line_out);
        if (fwrite(line_out, 1, len, f) != len) bad = 1;
        p += chunk;
    }
    free(line_in);
    free(line_out);
    if (fclose(f)) bad = 1;
    return bad ? -1 : 0;
}

#define QOL_REPORT_LOG_MAX (8u << 20)
/* a log (its last 8 MB) into the report folder, redacted; 1 = copied */
static __attribute__((noinline)) int qol_copy_log(const char *src, const char *dst, const QolRedactSet *s) {
    FILE *f = fopen(src, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f), from = n > (long)QOL_REPORT_LOG_MAX ? n - (long)QOL_REPORT_LOG_MAX : 0;
    fseek(f, from, SEEK_SET);
    char *buf = n >= 0 ? (char *)malloc((size_t)(n - from) + 1) : NULL;
    size_t got = buf ? fread(buf, 1, (size_t)(n - from), f) : 0;
    fclose(f);
    if (!buf) return 0;
    buf[got] = 0;
    for (size_t i = 0; i < got; i++) if (!buf[i]) buf[i] = ' ';   /* stray NULs would end the text */
    int ok = qol_write_redacted(dst, buf, s) == 0;
    free(buf);
    return ok;
}

/* both game screens as the last frame left them (the menu is drawn over the window, not into them) */
static __attribute__((noinline)) int qol_report_shots(const char *dir) {
    if (!SDL_GL_GetCurrentContext()) return 0;
    int saved = 0;
    GLint prev_draw = 0, prev_read = 0;
    glGetIntegerv(0x8CA6 /* GL_DRAW_FRAMEBUFFER_BINDING */, &prev_draw);
    glGetIntegerv(0x8CAA /* GL_READ_FRAMEBUFFER_BINDING */, &prev_read);
    for (int i = 0; i < 2; i++) {
        Target *t = &screens[i];
        if (!t->fbo || t->w <= 0 || t->h <= 0) continue;
        glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, t->fbo);
        if (glCheckFramebufferStatus(0x8CA8 /* GL_READ_FRAMEBUFFER */) != GL_FRAMEBUFFER_COMPLETE) continue;
        uint8_t *px = (uint8_t *)calloc((size_t)t->w * t->h, 4);
        if (!px) continue;
        for (int k = 0; k < 32 && glGetError && glGetError() != 0 /* GL_NO_ERROR */; k++) {}
        glReadPixels(0, 0, t->w, t->h, 0x1908 /*GL_RGBA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, px);
        if (!glGetError || glGetError() == 0 /* GL_NO_ERROR */) {
            char path[1200];
            snprintf(path, sizeof path, "%s/screen-%s.png", dir, i ? "bottom" : "top");
            if (!qol_write_png(path, px, t->w, t->h)) saved++;
        }
        free(px);
    }
    glBindFramebuffer(0x8CA9 /* GL_DRAW_FRAMEBUFFER */, (GLuint)prev_draw);
    glBindFramebuffer(0x8CA8 /* GL_READ_FRAMEBUFFER */, (GLuint)prev_read);
    return saved;
}

static __attribute__((noinline)) size_t qol_report_text(char *buf, size_t cap) {
    size_t o = 0;
#define QOL_PUT(...) do { int k_ = snprintf(buf + o, o < cap ? cap - o : 0, __VA_ARGS__); \
                          if (k_ > 0) o = o + (size_t)k_ < cap ? o + (size_t)k_ : cap - 1; } while (0)
    const char *ver = getenv("ALBW_VERSION"), *rev = getenv("ALBW_GIT_REV");
    const char *gv = (const char *)glGetString(GL_VENDOR), *gr = (const char *)glGetString(GL_RENDERER);
    const char *gl = (const char *)glGetString(GL_VERSION);
    int sv = SDL_GetVersion();
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char when[40];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tmv);
    QOL_PUT("ALBW native port bug report\n");
    QOL_PUT("Describe the problem in the issue: what you did, what happened, what you expected.\n");
    QOL_PUT("New issue: https://github.com/spacestate1/albw-native/issues/new (attach this folder as a zip)\n\n");
    QOL_PUT("created:   %s\n", when);
    QOL_PUT("version:   %s\n", ver && *ver ? ver : "dev");
    QOL_PUT("git rev:   %s\n", rev && *rev ? rev : "not recorded");
    QOL_PUT("built:     %s\n", __DATE__);
    QOL_PUT("platform:  %s, %d-bit", SDL_GetPlatform(), (int)(sizeof(void *) * 8));
#if defined(__x86_64__) || defined(__i386__)
    QOL_PUT(" x86");
#elif defined(__aarch64__) || defined(__arm__)
    QOL_PUT(" ARM");
#endif
    QOL_PUT("\nSDL:       %d.%d.%d\n", SDL_VERSIONNUM_MAJOR(sv), SDL_VERSIONNUM_MINOR(sv), SDL_VERSIONNUM_MICRO(sv));
    QOL_PUT("GPU:       %s | %s | %s\n", gv ? gv : "?", gr ? gr : "?", gl ? gl : "?");
    int ww = 0, wh = 0;
    if (win) SDL_GetWindowSizeInPixels(win, &ww, &wh);
    QOL_PUT("window:    %dx%d%s, layout %s, render scale %d\n", ww, wh, menu_fullscreen() ? " fullscreen" : "",
            layout_preset_key(g_layout_cfg.preset), g_layout_cfg.render_scale);
    QOL_PUT("frames:    %ld\n", g_plat_frames);
    int c = 0, r = 0;
    if (dbg_in_game() && dbg_area(&c, &r)) QOL_PUT("area:      %s room %d\n", dbg_courses[c].name, r);
    const float *p = route_player_pos();
    if (p) QOL_PUT("Link:      %.2f %.2f %.2f\n", p[0], p[1], p[2]);
    QOL_PUT("controllers: %d\n", in.controllers);
    QOL_PUT("\nchanged settings (value, then the default):\n");
    int any = 0, keep_pad = g_bind_pad;
    for (int i = 0; i < MI_BIND_BASE + 2 * IN_ACTION_COUNT; i++) {
        if (i >= MI_COUNT && i < MI_BIND_BASE) continue;
        int mi = i;
        if (i >= MI_BIND_BASE) {   /* bindings: the keyboard's, then the controller's (Controls shows one) */
            g_bind_pad = i - MI_BIND_BASE >= IN_ACTION_COUNT;
            mi = MI_BIND_BASE + (i - MI_BIND_BASE) % IN_ACTION_COUNT;
        }
        char def[96], lbl[96], val[160];
        if (!menu_item_modified(mi, def, sizeof def)) continue;
        UiRowSpec sp;
        memset(&sp, 0, sizeof sp);
        lbl[0] = val[0] = 0;
        menu_describe_row(mi, lbl, sizeof lbl, val, sizeof val, &sp);
        /* def is "Default: ..." already */
        QOL_PUT("  %s%s: %s%s%s%s\n", mi >= MI_BIND_BASE ? (g_bind_pad ? "controller " : "keyboard ") : "", lbl, val,
                def[0] ? " (" : "", def, def[0] ? ")" : "");
        any = 1;
    }
    g_bind_pad = keep_pad;
    if (!any) QOL_PUT("  none\n");
#undef QOL_PUT
    return o;
}

static __attribute__((noinline)) void plat_qol_report(void) {
    char base[1024], dir[1200], name[64], path[1300];
    const char *lf = log_file();
    if (lf) {
        snprintf(base, sizeof base, "%s", lf);
        for (char *c = base; *c; c++) if (*c == '\\') *c = '/';
        char *sl = strrchr(base, '/');
        if (sl) *sl = 0; else snprintf(base, sizeof base, ".");
    } else {
        const char *home = getenv("HOME"), *xs = getenv("XDG_STATE_HOME");
        if (xs && *xs) snprintf(base, sizeof base, "%s/albw-port", xs);
        else snprintf(base, sizeof base, "%s/.local/state/albw-port", home && *home ? home : ".");
    }
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    qol_report_name(name, sizeof name, tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min,
                    tmv.tm_sec);
    snprintf(dir, sizeof dir, "%s/bug-reports/%s", base, name);
    if (!SDL_CreateDirectory(dir)) {
        menu_set_note("Cannot create %s: %s", dir, SDL_GetError());
        ui_osd_toast("Bug Report", "Failed", 0, 1800);
        return;
    }
    QolRedactSet rs;
    qol_redact_set(&rs);
    fflush(stderr);
    size_t cap = 64 * 1024;
    char *text = (char *)malloc(cap);
    int ok = 0;
    if (text) {
        qol_report_text(text, cap);
        snprintf(path, sizeof path, "%s/report.txt", dir);
        ok = qol_write_redacted(path, text, &rs) == 0;
        free(text);
    }
    int logs = 0;
    if (lf) {
        char old[1100];
        snprintf(path, sizeof path, "%s/last-run.log", dir);
        logs += qol_copy_log(lf, path, &rs);
        snprintf(old, sizeof old, "%s.1", lf);
        snprintf(path, sizeof path, "%s/previous-run.log", dir);
        logs += qol_copy_log(old, path, &rs);
    }
    int shots = qol_report_shots(dir);
    fprintf(stderr, "bug report: %s (report.txt %s, %d logs, %d screenshots)\n", dir, ok ? "written" : "FAILED", logs,
            shots);
    if (!ok) {
        menu_set_note("Cannot write the report in %s", dir);
        ui_osd_toast("Bug Report", "Failed", 0, 1800);
        return;
    }
    char shown[1200];
    qol_redact(dir, shown, sizeof shown, rs.secret, rs.repl, rs.n);
    menu_set_note("Saved %s: attach it at github.com/spacestate1/albw-native/issues/new", shown);
    ui_osd_toast("Bug Report", "Saved", 1, 2200);
#ifndef ALBW_ANDROID
    char url[1300];
    snprintf(url, sizeof url, dir[1] == ':' ? "file:///%s" : "file://%s", dir);
    if (!SDL_OpenURL(url)) fprintf(stderr, "bug report: cannot open the folder: %s\n", SDL_GetError());
#endif
}

/* ------------------------------------------------------------------ lifecycle */
#ifdef ALBW_WINDOWS
typedef struct {
    const char *prefix;
    size_t plen;
    unsigned my_pid;
    time_t now;
    int removed;
} QolWinTmpSweep;

static SDL_EnumerationResult SDLCALL qol_win_tmp_cb(void *ud, const char *dirname, const char *fname) {
    QolWinTmpSweep *sw = (QolWinTmpSweep *)ud;
    if (strncmp(fname, sw->prefix, sw->plen) != 0) return SDL_ENUM_CONTINUE;
    const char *suf = fname + sw->plen;
    if (!(*suf >= '0' && *suf <= '9')) return SDL_ENUM_CONTINUE;
    char *end;
    unsigned long pid = strtoul(suf, &end, 10);
    if (!pid || (unsigned)pid == sw->my_pid || *end != '.') return SDL_ENUM_CONTINUE;
    end++;
    if (!(*end >= '0' && *end <= '9')) return SDL_ENUM_CONTINUE;
    while (*end >= '0' && *end <= '9') end++;
    if (*end) return SDL_ENUM_CONTINUE;
    char full[1200];
    if (snprintf(full, sizeof full, "%s%s", dirname, fname) < (int)sizeof full && qol_tmp_is_aged(full, sw->now) &&
        remove(full) == 0)
        sw->removed++;
    return SDL_ENUM_CONTINUE;
}
#endif

static __attribute__((noinline)) void qol_clean_tmp(void) {
    static char slots[10][1100];
    const char *paths[12];
    int n = 0;
    paths[n++] = layout_default_path();
    paths[n++] = input_config_path();
    const char *e = getenv("ALBW_STATE_DIR"), *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    char sd[1000];
    if (e && *e) snprintf(sd, sizeof sd, "%s", e);   /* the save-state folder (runtime/savestate.c) */
    else if (x && *x) snprintf(sd, sizeof sd, "%s/albw-port/states", x);
    else snprintf(sd, sizeof sd, "%s/.local/share/albw-port/states", h ? h : ".");
    for (int i = 0; i < 10; i++) {
        snprintf(slots[i], sizeof slots[i], "%s/slot%d.state", sd, i + 1);
        paths[n++] = slots[i];
    }
    int removed = qol_remove_stale_tmp(paths, n);
#ifdef ALBW_WINDOWS
    time_t now = time(NULL);
    unsigned me = (unsigned)getpid();
    for (int i = 0; i < n; i++) {
        if (!paths[i] || !paths[i][0]) continue;
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", paths[i]);
        for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
        char *sl = strrchr(dir, '/');
        const char *base = sl ? sl + 1 : dir;
        char prefix[300];
        int pl = snprintf(prefix, sizeof prefix, "%s.tmp.", base);
        if (pl <= 0 || pl >= (int)sizeof prefix) continue;
        if (sl) { if (sl == dir) sl[1] = 0; else *sl = 0; }
        else snprintf(dir, sizeof dir, ".");
        QolWinTmpSweep sw = {prefix, (size_t)pl, me, now, 0};
        SDL_EnumerateDirectory(dir, qol_win_tmp_cb, &sw);
        removed += sw.removed;
    }
#endif
    if (removed) fprintf(stderr, "startup: removed %d stale .tmp file%s (a write cut off by a crash)\n", removed,
                         removed == 1 ? "" : "s");
}

static __attribute__((noinline)) void plat_qol_init(void) {
    qol_clean_tmp();
    aud_out_set_volume(qol_volume_gain(g_layout_cfg.volume));
    if (g_layout_cfg.audio_device[0]) aud_out_set_device(g_layout_cfg.audio_device);
    qol_led_reset(&g_qol.led);
    g_qol.focused = 1;
    plat_qol_bg_sync();
    qol_record_replay_init();
}

static __attribute__((noinline)) void plat_qol_menu_opened(void) {
    if (g_search_on) menu_search_open(0);
    input_toggle_reset();   /* a latched button does not stay down under the menu */
}

static __attribute__((noinline)) void qol_startup_frame(void) {
    uint64_t now = SDL_GetTicksNS();
    if (!g_qol.t_first) g_qol.t_first = now ? now : 1;
    /* printed once the shader prewarm (when it runs) has finished, or after ~10 s */
    if (g_qol.t_prewarm || g_plat_frames > 600 || now - g_qol.t_first > 10000000000ull) {
        char line[160];
        uint64_t rom = (uint64_t)__atomic_load_n(&g_qol_rom_us, __ATOMIC_RELAXED) * 1000u;
        qol_format_startup(line, sizeof line, 0, rom, g_qol.t_prewarm, g_qol.t_first);
        fprintf(stderr, "%s\n", line);
        g_qol.startup_printed = 1;
    }
}

static __attribute__((noinline)) void plat_qol_frame(void) {
    if (!g_qol.startup_printed) qol_startup_frame();
    /* focus from the windows' flags each frame: loops that drain events without plat_qol_event (the
     * shader prewarm, Name Entry) cannot leave a focus change unseen */
    plat_qol_bg_sync();
    if (g_search_on && !g_menu_open) menu_search_open(0);
    if (g_layout_cfg.bg_pause && !g_qol.focused && !g_qol.rp_on && !g_quit_req) {
        const char *route = getenv("ALBW_ROUTE");   /* scripted runs are not held up */
        if (!(route && *route)) qol_bg_pause_wait();
    }
    qol_led_frame();
}

static __attribute__((noinline)) void plat_qol_shutdown(void) {
    if (g_qol.rec) {
        char line[200];
        if (qol_rec_flush(&g_qol.recorder, line, sizeof line)) qol_rec_write(line);
        fclose(g_qol.rec);
        g_qol.rec = NULL;
        fprintf(stderr, "record: %ld frames written\n", g_qol.rec_frames);
    }
    qol_led_to_rest();
    free(g_qol.rp_text);
    g_qol.rp_text = NULL;
    g_qol.rp_on = 0;
}

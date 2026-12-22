/* Translation files the player supplies (sdk/fs.c): which folder is used, and which files of the other release are
 * converted or checked, and Arabic's archives with either ROM. A made-up RomFS; region_archive and region_archive_check
 * are stand-ins that refuse files starting with "BAD", arabic_archive* stand-ins for its recipes. No ROM needed.
 *   files_lang_test <scratch folder> */
#define _GNU_SOURCE
#include <SDL3/SDL.h>
/* no window in a test; a macro, so that this also compiles with run_host_tests.sh's stand-in for SDL.h */
#define SDL_ShowSimpleMessageBox(...) ((void)0)
#include "../fs.c"
#include <assert.h>
#include <stdatomic.h>

int albw_arabic, albw_files_lang = FILES_LANG_CHINESE;
_Noreturn void runtime_fatal(const char *fmt, ...) {   /* albw_fs_ss_load's save folder: not expected here */
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    abort();
}
int cfg_language(void) { return 1; }
/* stand-ins for Arabic's recipes (arabic/archive.c): both releases' region archives in this made-up RomFS (4 bytes each),
 * the European set for the European ROM and the American set for the American one; refuse_arabic = the player's
 * archives do not match (REFUSE_TEXT: the font does, the archive after it does not) */
enum { REFUSE_ALL = 1, REFUSE_TEXT };
static int counted = -1, refuse_arabic;
size_t arabic_archive_count(int usa) { counted = usa; return 2; }
size_t arabic_archive_size(const char *path) {
    static const char *const known[] = {"EU/RegionBoot.szs", "EU_English/LanguageBoot.szs", "US/RegionBoot.szs",
                                        "US_English/LanguageBoot.szs"};
    for (size_t i = 0; i < sizeof known / sizeof *known; i++)
        if (!strcmp(path, known[i])) return 4;
    return 0;
}
uint8_t *arabic_archive(const char *path, const uint8_t *src, size_t *size) {
    (void)src;
    int refuse = refuse_arabic == REFUSE_ALL || (refuse_arabic == REFUSE_TEXT && strstr(path, "LanguageBoot.szs"));
    uint8_t *p = refuse ? NULL : malloc(4);
    if (p) memcpy(p, "ARAB", 4), *size = 4;
    return p;
}
static int converted;
uint8_t *region_archive(const uint8_t *f, size_t n, const uint8_t *r, size_t m, size_t *o) {
    (void)r; (void)m;
    if (n >= 3 && !memcmp(f, "BAD", 3)) return NULL;
    converted++;
    uint8_t *p = malloc(n);
    assert(p);
    memcpy(p, f, n);
    *o = n;
    return p;
}

/* stand-in for the SARC check: files starting with "BAD" are damaged */
static int checked;
const char *region_archive_check(const uint8_t *f, size_t n) {
    checked++;
    return n >= 3 && !memcmp(f, "BAD", 3) ? "damaged" : NULL;
}

static void put(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t name16(uint8_t *p, const char *s) {
    uint32_t n = 0;
    for (; s[n]; n++) p[2 * n] = (uint8_t)s[n];
    return 2 * n;
}

/* level 3: the root with three folders: EU (or US) holding RegionBoot.szs (rom_font), EU_English and EU_French each
 * holding LanguageBoot.szs (4 bytes each) */
static const char *rom_font = "RegionBoot.szs";
static void make_romfs(const char *dir, const char *region) {
    static uint8_t b[0x1000];
    enum { DM = 0x40, FM = 0x200, DATA = 0x400 };
    static const char *const lang[] = {"", "_English", "_French"};
    char p[PATH_MAX], name[32];
    memset(b, 0, sizeof b);
    uint32_t h[] = {0x28, 0x28, 4, DM, 0x100, 0x30, 4, FM, 0x100, DATA};
    for (int i = 0; i < 10; i++) put(b + 4 * i, h[i]);
    uint8_t *d = b + DM, *f = b + FM;
    put(d + 4, ~0u); put(d + 8, 0x18); put(d + 12, ~0u); put(d + 16, ~0u);
    for (uint32_t i = 0; i < 3; i++) {
        uint32_t at = 0x18 + 0x38 * i, fat = 0x48 * i;
        snprintf(name, sizeof name, "%s%s", region, lang[i]);
        put(d + at + 4, i < 2 ? at + 0x38 : ~0u); put(d + at + 8, ~0u); put(d + at + 12, fat); put(d + at + 16, ~0u);
        put(d + at + 20, name16(d + at + 24, name));
        put(f + fat, at); put(f + fat + 4, ~0u); put(f + fat + 8, 16 * i); put(f + fat + 16, 4); put(f + fat + 24, ~0u);
        put(f + fat + 28, name16(f + fat + 32, i ? "LanguageBoot.szs" : rom_font));
    }
    snprintf(p, sizeof p, "%s/romfs.bin", dir);
    FILE *o = fopen(p, "wb");
    assert(o && fwrite(b, 1, sizeof b, o) == sizeof b && !fclose(o));
    if (rom.fd > 0) close(rom.fd);
    rom.fd = open(p, O_RDONLY);
    assert(rom.fd > 0);
    rom.romfs_l3_off = 0;
    rom.romfs_l3_size = sizeof b;
    rom.usa = region[0] == 'U';
    rom.ready = 1;   /* open: the real accessors (albw_name_font) must not look for a ROM */
}

static char base[PATH_MAX / 2];
/* p = <the selected translation's folder><sub>/<folder>/<file>, its folders made and whatever was there removed (a
 * link left by link_in is replaced, not written through) */
static void path_in(char *p, const char *sub, const char *folder, const char *file) {
    snprintf(p, PATH_MAX, "%s/albw-port/%s%s/%s/%s", base, files_langs[albw_files_lang].dir, sub, folder, file);
    for (char *c = p + strlen(base) + 1; *c; c++)
        if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
    unlink(p);
}
/* a file of the selected translation; "" = an empty file */
static void put_in(const char *sub, const char *folder, const char *file, const char *text) {
    char p[PATH_MAX];
    path_in(p, sub, folder, file);
    FILE *f = fopen(p, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
}
/* ... or a symbolic link to <target> in its place */
static void link_in(const char *sub, const char *folder, const char *file, const char *target) {
    char p[PATH_MAX];
    path_in(p, sub, folder, file);
    assert(!symlink(target, p));
}
static void put_file(const char *sub, const char *folder, const char *text) { put_in(sub, folder, "LanguageBoot.szs", text); }
static void put_font(const char *sub, const char *folder, const char *text) { put_in(sub, folder, "RegionBoot.szs", text); }
static void unmount(void) {
    vrom_free_extents(vrom.extents, vrom.n_extents);
    free(vrom.meta);
    memset(&vrom, 0, sizeof vrom);
    converted = checked = 0;
}
static void start(const char *scratch, const char *name) {
    unmount();
    snprintf(base, sizeof base, "%s/%s", scratch, name);
    mkdir(base, 0755);
    setenv("XDG_DATA_HOME", base, 1);
}

/* a file of the selected translation with a set modification time (seconds) */
static void put_at(const char *sub, const char *folder, const char *file, const char *text, time_t when) {
    char p[PATH_MAX];
    put_in(sub, folder, file, text);
    snprintf(p, sizeof p, "%s/albw-port/%s%s/%s/%s", base, files_langs[albw_files_lang].dir, sub, folder, file);
    struct timespec t[2] = {{when, 0}, {when, 0}};
    assert(!utimensat(AT_FDCWD, p, t, 0));
}

/* Save states and the mounted translation files (F3 of the #169 review): a state made with one copy of a translation's
 * files keeps that copy's font and text in memory, so it is refused once the files' contents changed, even at the same
 * size and time; the same files load it, also with other times (a copy that did not keep them, or ALBW.exe's file
 * times after a summer time switch), and states made without a translation, or before this check, load as before. */
static void states(const char *scratch, const char *own, const char *own_en, int usa) {
    char name[16], why[160], own_fr[16], other[8], other_en[16];
    snprintf(own_fr, sizeof own_fr, "%s_French", own);
    snprintf(other, sizeof other, "%s", usa ? "EU" : "US");
    snprintf(other_en, sizeof other_en, "%s_English", other);
    snprintf(name, sizeof name, "state%d", usa);
    start(scratch, name);
    put_at("", own, "RegionBoot.szs", "font", 1000000000);
    put_at("", own_en, "LanguageBoot.szs", "text", 1000000000);
    /* a file mounted as it is, not checked (in the Chinese pack, Archive/Lyt_Menu.arc) */
    put_at("", own_fr, "LanguageBoot.szs", "menu", 1000000000);
    assert(!vrom_mount_locked() && vrom.active && vrom.n_extents == 3 && checked == 2);
    SsBuf a = {0};
    albw_fs_ss_write(&a);
    assert(!a.err && !memcmp(a.p, usa ? "FRCU" : "FRCE", 4));
    size_t plain = 8 + sizeof archives + 8 + sizeof handles;   /* the two sections every state has */
    assert(a.n > plain);
    assert(!albw_fs_ss_check(&a, why, sizeof why) && a.rd == a.n);
    a.rd = 0;
    albw_fs_ss_load(&a);
    assert(!a.err && a.rd == a.n);

    /* the same files, mounted again (a restart): loads */
    unmount();
    assert(!vrom_mount_locked());
    a.rd = 0;
    assert(!albw_fs_ss_check(&a, why, sizeof why) && a.rd == a.n);

    /* a file mounted as it is, changed at the same size and time: refused */
    unmount();
    put_at("", own_fr, "LanguageBoot.szs", "MENU", 1000000000);
    assert(!vrom_mount_locked() && vrom.active);
    a.rd = 0;
    assert(albw_fs_ss_check(&a, why, sizeof why) < 0 && strstr(why, "Chinese translation files changed"));
    put_at("", own_fr, "LanguageBoot.szs", "menu", 1000000000);

    /* another revision of the pack, the same size and time: refused, and the reason says so */
    unmount();
    put_at("", own_en, "LanguageBoot.szs", "TEXT", 1000000000);
    assert(!vrom_mount_locked() && vrom.active);
    a.rd = 0;
    why[0] = 0;
    assert(albw_fs_ss_check(&a, why, sizeof why) < 0 && strstr(why, "Chinese translation files changed"));
    /* ... and the other way round: a state made with it, loaded with the first files */
    SsBuf b = {0};
    albw_fs_ss_write(&b);
    unmount();
    put_at("", own_en, "LanguageBoot.szs", "text", 1000000000);
    assert(!vrom_mount_locked());
    assert(albw_fs_ss_check(&b, why, sizeof why) < 0 && strstr(why, "translation files changed"));

    /* the same files with other times: loads */
    unmount();
    put_at("", own, "RegionBoot.szs", "font", 1000000100);
    put_at("", own_en, "LanguageBoot.szs", "text", 999996400);
    put_at("", own_fr, "LanguageBoot.szs", "menu", 1000003600);
    assert(!vrom_mount_locked() && vrom.active);
    a.rd = 0;
    why[0] = 0;
    assert(!albw_fs_ss_check(&a, why, sizeof why) && a.rd == a.n);

    /* a state made before this check (no record of the files): loads as before */
    a.rd = 0;
    a.n = plain;
    assert(!albw_fs_ss_check(&a, why, sizeof why) && a.rd == a.n);
    a.rd = 0;
    albw_fs_ss_load(&a);
    assert(!a.err && a.rd == a.n);
    free(a.p);
    free(b.p);

    /* a damaged record: refused */
    SsBuf d = {0};
    albw_fs_ss_write(&d);
    d.n -= 4;
    assert(albw_fs_ss_check(&d, why, sizeof why) < 0);
    free(d.p);

    /* the translation's state with no translation mounted, and a plain state with it mounted: the language tag
     * already refuses both */
    SsBuf t = {0};
    albw_fs_ss_write(&t);
    unmount();
    albw_files_lang = FILES_LANG_NONE;
    assert(vrom_mount_locked() && !vrom.active);
    assert(albw_fs_ss_check(&t, why, sizeof why) < 0 && strstr(why, "Chinese on"));
    free(t.p);

    /* without a translation: the state is exactly the two sections, as before, and loads */
    SsBuf n = {0};
    albw_fs_ss_write(&n);
    assert(!n.err && n.n == plain && !memcmp(n.p, usa ? "FRAU" : "FRA1", 4));
    assert(!albw_fs_ss_check(&n, why, sizeof why) && n.rd == n.n);
    n.rd = 0;
    albw_fs_ss_load(&n);
    assert(!n.err && n.rd == n.n);
    albw_files_lang = FILES_LANG_CHINESE;
    assert(!vrom_mount_locked() && vrom.active);
    n.rd = 0;
    assert(albw_fs_ss_check(&n, why, sizeof why) < 0 && strstr(why, "Chinese off"));
    free(n.p);

    /* the other release's files (converted at mount): the same rules */
    snprintf(name, sizeof name, "statex%d", usa);
    start(scratch, name);
    put_at("", other, "RegionBoot.szs", "font", 1000000000);
    put_at("", other_en, "LanguageBoot.szs", "text", 1000000000);
    assert(!vrom_mount_locked() && vrom.active && converted == 2);
    SsBuf c = {0};
    albw_fs_ss_write(&c);
    assert(!c.err && c.n > plain);
    unmount();
    put_at("", other_en, "LanguageBoot.szs", "TEXT", 1000000000);
    assert(!vrom_mount_locked() && vrom.active && converted == 2);
    assert(albw_fs_ss_check(&c, why, sizeof why) < 0 && strstr(why, "Chinese translation files changed"));
    unmount();
    put_at("", other_en, "LanguageBoot.szs", "text", 1000007200);
    assert(!vrom_mount_locked() && vrom.active && converted == 2);
    c.rd = 0;
    assert(!albw_fs_ss_check(&c, why, sizeof why) && c.rd == c.n);
    free(c.p);
    unmount();
}

/* Arabic with either ROM: that ROM's region archives are rebuilt (EU/ and EU_English/, or US/ and US_English/), the
 * French ones are not, the count asked for is that ROM's, and save states carry their own tag; archives that do not
 * match leave the game in English */
static void arabic(const char *scratch, int usa) {
    char why[160], want[2][32];
    start(scratch, usa ? "arabic1" : "arabic0");
    albw_files_lang = FILES_LANG_NONE;
    albw_arabic = 1;
    counted = -1;
    vrom_init_locked();
    assert(albw_arabic && vrom.active && vrom.n_extents == 2 && counted == usa);
    snprintf(want[0], sizeof want[0], "%s/RegionBoot.szs", usa ? "US" : "EU");
    snprintf(want[1], sizeof want[1], "%s_English/LanguageBoot.szs", usa ? "US" : "EU");
    for (int k = 0; k < 2; k++) {
        size_t i = 0;
        while (i < vrom.n_extents && strcmp(vrom.extents[i].path, want[k])) i++;
        assert(i < vrom.n_extents && vrom.extents[i].memory && !memcmp(vrom.extents[i].memory, "ARAB", 4));
    }
    SsBuf s = {0};
    albw_fs_ss_write(&s);
    assert(!s.err && !memcmp(s.p, usa ? "FRUA" : "FRAA", 4));
    assert(!albw_fs_ss_check(&s, why, sizeof why) && s.rd == s.n);
    s.rd = 0;
    memcpy(s.p, usa ? "FRAA" : "FRUA", 4);   /* the other ROM's Arabic state */
    assert(albw_fs_ss_check(&s, why, sizeof why) < 0 && strstr(why, usa ? "European" : "American"));
    s.rd = 0;
    memcpy(s.p, usa ? "FRAU" : "FRA1", 4);   /* this ROM's without Arabic */
    assert(albw_fs_ss_check(&s, why, sizeof why) < 0 && strstr(why, "Arabic off"));
    free(s.p);

    unmount();
    refuse_arabic = 1;
    vrom_init_locked();
    assert(!albw_arabic && !vrom.active);
    refuse_arabic = 0;
    unmount();

    /* the other release's region archives in place of this ROM's (only a rebuilt RomFS has them): their recipes are
     * not this ROM's, so its own count is not met and the game stays in English (Codex review F1) */
    make_romfs(scratch, usa ? "EU" : "US");
    rom.usa = usa;
    albw_arabic = 1;
    vrom_init_locked();
    assert(!albw_arabic && !vrom.active);
    unmount();
    make_romfs(scratch, usa ? "US" : "EU");
    albw_files_lang = FILES_LANG_CHINESE;
}

/* a file of the plain override folder (no translation selected); NULL = none there */
static void put_plain(const char *folder, const char *file, const char *text) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/albw-port/romfs/%s/%s", base, folder, file);
    for (char *c = p + strlen(base) + 1; *c; c++)
        if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
    unlink(p);
    if (!text) return;
    FILE *f = fopen(p, "w");
    assert(f && fputs(text, f) >= 0 && !fclose(f));
}

/* mount as at the game's start, for a language, and ask which font draws the player's name */
static void font_is(int line, int lang, int arabic_on, int want) {
    unmount();
    albw_files_lang = lang;
    albw_arabic = arabic_on;
    vrom_init_locked();
    int got = albw_name_font();
    if (got != want) {
        fprintf(stderr, "files_lang_test.c:%d: the font is %d, want %d (0 stock, 1 Arabic, 2 replaced)\n", line, got, want);
        exit(1);
    }
}
#define FONT_IS(lang, arabic_on, want) font_is(__LINE__, lang, arabic_on, want)

/* The font that draws the player's name (albw_name_font): what is mounted at this ROM's RegionBoot.szs, also after a
 * translation is refused. Refusals come after the font was mounted (LanguageBoot.szs is read later), so a flag kept
 * from the refused walk shows. */
static void fonts(const char *scratch, const char *own, const char *own_en, const char *other, const char *other_en, int usa) {
    char name[16], target[PATH_MAX], p[PATH_MAX];
    enum { NONE = FILES_LANG_NONE, PT = FILES_LANG_PORTUGUESE, ZH = FILES_LANG_CHINESE };
    snprintf(name, sizeof name, "font%d", usa);
    start(scratch, name);
    FONT_IS(NONE, 0, NAME_FONT_STOCK);                     /* nothing mounted */
    FONT_IS(NONE, 1, NAME_FONT_ARABIC);

    albw_files_lang = PT;
    put_file("", own_en, "text");
    FONT_IS(PT, 0, NAME_FONT_STOCK);                       /* Portuguese text over the ROM's font */
    albw_files_lang = PT;
    put_font("", own, "font");
    FONT_IS(PT, 0, NAME_FONT_REPLACED);                    /* ... and a pack that has its own */
    assert(albw_files_lang == PT);
    albw_files_lang = ZH;
    put_file("", own_en, "text");
    put_font("", own, "font");
    FONT_IS(ZH, 0, NAME_FONT_REPLACED);
    put_file("", own_en, "BAD");                           /* refused after its font: English, the ROM's font */
    FONT_IS(ZH, 0, NAME_FONT_STOCK);
    assert(albw_files_lang == NONE);
    refuse_arabic = REFUSE_TEXT;
    FONT_IS(NONE, 1, NAME_FONT_STOCK);
    assert(!albw_arabic);
    refuse_arabic = 0;

    /* the plain override folder */
    put_plain(own_en, "LanguageBoot.szs", "text");
    FONT_IS(NONE, 0, NAME_FONT_STOCK);
    assert(vrom.active);
    put_plain(other, "RegionBoot.szs", "font");            /* the other release's font: not this ROM's path */
    FONT_IS(NONE, 0, NAME_FONT_STOCK);
    snprintf(target, sizeof target, "%s/real.szs", base);  /* a link is skipped, not mounted */
    FILE *f = fopen(target, "w");
    assert(f && fputs("font", f) >= 0 && !fclose(f));
    put_plain(own, "RegionBoot.szs", NULL);
    snprintf(p, sizeof p, "%s/albw-port/romfs/%s/RegionBoot.szs", base, own);
    assert(!symlink(target, p));
    FONT_IS(NONE, 0, NAME_FONT_STOCK);
    put_plain(own, "RegionBoot.szs", "font");
    FONT_IS(NONE, 0, NAME_FONT_REPLACED);
    FONT_IS(NONE, 1, NAME_FONT_ARABIC);                    /* Arabic's own font wins over the folder's */
    refuse_arabic = REFUSE_TEXT;                           /* English after a refusal reads the folder too */
    FONT_IS(NONE, 1, NAME_FONT_REPLACED);
    refuse_arabic = REFUSE_ALL;
    FONT_IS(NONE, 1, NAME_FONT_REPLACED);
    refuse_arabic = 0;
    FONT_IS(ZH, 0, NAME_FONT_REPLACED);                    /* the damaged pack from above */
    assert(albw_files_lang == NONE);

    /* the other release's Chinese pack, converted */
    snprintf(name, sizeof name, "fontx%d", usa);
    start(scratch, name);
    albw_files_lang = ZH;
    put_file("", other_en, "text");
    put_font("", other, "font");
    FONT_IS(ZH, 0, NAME_FONT_REPLACED);
    assert(converted == 2);
    unmount();
    albw_files_lang = ZH;
    albw_arabic = 0;
}

/* The ROM is ready before its overlay is mounted (rom_open_locked), all of it under fs_lock: a thread that asks for the
 * font meanwhile waits and gets the mounted one, not the stock font (Codex review F2) */
static atomic_int asking, asked;
static void *ask_font(void *got) {
    atomic_store(&asking, 1);
    *(int *)got = albw_name_font();
    atomic_store(&asked, 1);
    return NULL;
}
static void font_waits(void) {
    pthread_t t;
    int got = -9;
    unmount();
    assert(rom.ready);
    pthread_mutex_lock(&fs_lock);
    assert(!pthread_create(&t, NULL, ask_font, &got));
    while (!atomic_load(&asking)) usleep(1000);
    usleep(50000);
    int early = atomic_load(&asked);
    vrom.name_font = NAME_FONT_REPLACED;
    pthread_mutex_unlock(&fs_lock);
    assert(!pthread_join(t, NULL));
    if (early || got != NAME_FONT_REPLACED) {
        fprintf(stderr, "files_lang_test: albw_name_font did not wait for the mount (early %d, font %d)\n", early, got);
        exit(1);
    }
    unmount();
}

int main(int argc, char **argv) {
    assert(argc == 2);
    char saves[PATH_MAX];
    snprintf(saves, sizeof saves, "%s/saves", argv[1]);
    unsetenv("ALBW_ROMFS_DIR");
    setenv("ALBW_SAVE_DIR", saves, 1);   /* albw_fs_ss_load moves the saved archive roots here */
    static const char *const luma[] = {"/luma/titles/00040000000EC400/romfs", "/luma/titles/00040000000EC300/romfs"};
    for (int usa = 0; usa < 2; usa++) {
        const char *own = usa ? "US" : "EU", *other = usa ? "EU" : "US";
        char own_en[16], other_en[16], other_fr[16], root[PATH_MAX], name[16];
        snprintf(own_en, sizeof own_en, "%s_English", own);
        snprintf(other_en, sizeof other_en, "%s_English", other);
        snprintf(other_fr, sizeof other_fr, "%s_French", other);
        make_romfs(argv[1], own);
        int convert;

        /* both releases' files there: this ROM's own, whichever folder they are in */
        snprintf(name, sizeof name, "both%d", usa);
        start(argv[1], name);
        put_file(luma[!usa], other_en, "BAD");
        put_font(luma[usa], own, "font");
        put_file(luma[usa], own_en, "text");
        convert = -1;
        assert(!files_lang_root(root, sizeof root, &convert) && !convert && strstr(root, luma[usa]));
        put_file("", other_en, "BAD");
        assert(!files_lang_root(root, sizeof root, &convert) && !convert && strstr(root, luma[usa]));
        assert(!vrom_mount_locked() && vrom.n_extents == 2 && !converted && checked == 2);

        /* this ROM's own files are checked too: a damaged one (a bad download) refuses the whole translation, as a
         * converted one does, rather than the game reading past it */
        unmount();
        put_file(luma[usa], own_en, "BAD");
        const char *why = vrom_mount_locked();
        assert(why && strstr(why, "LanguageBoot.szs") && !vrom.active);

        /* a symbolic link in place of a file this ROM's translation needs: the game's reads of the romfs override
         * folder do not follow links (O_NOFOLLOW), so it would mount and then fail every read. Refused at mount, and
         * the reason names the file. */
        snprintf(name, sizeof name, "link%d", usa);
        start(argv[1], name);
        char target[PATH_MAX];
        snprintf(target, sizeof target, "%s/real.szs", base);
        FILE *real = fopen(target, "w");
        assert(real && fputs("text", real) >= 0 && !fclose(real));
        put_font("", own, "font");
        link_in("", own_en, "LanguageBoot.szs", target);
        why = files_lang_root(root, sizeof root, &convert);   /* not a usable folder: the walk would not read the link */
        assert(why && strstr(why, "LanguageBoot.szs"));
        why = vrom_mount_locked();
        assert(why && strstr(why, "LanguageBoot.szs") && !vrom.active);
        unmount();
        put_file("", own_en, "text");
        link_in("", own, "RegionBoot.szs", target);
        why = vrom_mount_locked();
        assert(why && strstr(why, "RegionBoot.szs") && !vrom.active);
        unmount();
        put_font("", own, "font");   /* the same files as regular ones mount */
        assert(!vrom_mount_locked() && vrom.n_extents == 2 && checked == 2);

        /* a symbolic link in place of this ROM's region folder: the walk does not follow linked folders (lstat), so
         * RegionBoot.szs in it would never be mounted, and the Chinese text would show over the stock font. The folder
         * is not used, and the reason names the file. */
        snprintf(name, sizeof name, "dirlink%d", usa);
        start(argv[1], name);
        char real_dir[PATH_MAX], linked[PATH_MAX];
        snprintf(real_dir, sizeof real_dir, "%s/real", base);
        mkdir(real_dir, 0755);
        snprintf(target, sizeof target, "%s/RegionBoot.szs", real_dir);
        real = fopen(target, "w");
        assert(real && fputs("font", real) >= 0 && !fclose(real));
        put_file("", own_en, "text");
        snprintf(linked, sizeof linked, "%s/albw-port/%s/%s", base, files_langs[albw_files_lang].dir, own);
        assert(!symlink(real_dir, linked));
        why = files_lang_root(root, sizeof root, &convert);
        assert(why && strstr(why, "RegionBoot.szs"));
        why = vrom_mount_locked();
        assert(why && strstr(why, "RegionBoot.szs") && !vrom.active);

        /* ... nor does it hide a complete copy of the other release's files: that one is used (a linked file, too) */
        snprintf(name, sizeof name, "alt%d", usa);
        start(argv[1], name);
        put_file(luma[usa], own_en, "text");
        snprintf(linked, sizeof linked, "%s/albw-port/%s%s/%s", base, files_langs[albw_files_lang].dir, luma[usa], own);
        assert(!symlink(real_dir, linked));
        put_font("/romfs", other, "font");
        put_file("/romfs", other_en, "text");
        convert = -1;
        assert(!files_lang_root(root, sizeof root, &convert) && convert == 1 && strstr(root, "/romfs") && !strstr(root, "luma"));
        assert(!vrom_mount_locked() && vrom.n_extents == 2 && converted == 2);
        unmount();
        assert(!unlink(linked));
        put_font(luma[usa], own, "font");
        link_in(luma[usa], own_en, "LanguageBoot.szs", target);
        convert = -1;
        assert(!files_lang_root(root, sizeof root, &convert) && convert == 1 && strstr(root, "/romfs") && !strstr(root, "luma"));
        assert(!vrom_mount_locked() && vrom.n_extents == 2 && converted == 2);

        /* a required file that the walk did not mount after all (here: this ROM has no file of that name; or it went
         * away between the folder's choice and the walk): refused rather than mounted without it */
        snprintf(name, sizeof name, "unreg%d", usa);
        start(argv[1], name);
        rom_font = "RegionBoot.bin";
        make_romfs(argv[1], own);
        put_font("", own, "font");
        put_file("", own_en, "text");
        assert(!files_lang_root(root, sizeof root, &convert) && !convert);
        why = vrom_mount_locked();
        assert(why && strstr(why, "RegionBoot.szs") && !vrom.active);
        unmount();
        rom_font = "RegionBoot.szs";
        make_romfs(argv[1], own);

        /* only the other release's: its region and English folders, and its French one is left alone */
        snprintf(name, sizeof name, "other%d", usa);
        start(argv[1], name);
        put_font("/romfs", other, "font");
        put_file("/romfs", other_en, "text");
        put_file("/romfs", other_fr, "BAD");
        assert(!files_lang_root(root, sizeof root, &convert) && convert == 1);
        assert(!vrom_mount_locked() && vrom.n_extents == 2 && converted == 2);

        /* a translated file that does not fit: no half translation */
        unmount();
        put_font("/romfs", other, "BAD");
        assert(vrom_mount_locked() && !vrom.active);

        /* Chinese without its font (RegionBoot.szs): the text would show over the stock font, which has no Chinese
         * letters. Not used, and the reason names the missing file. */
        snprintf(name, sizeof name, "nofont%d", usa);
        start(argv[1], name);
        put_file(luma[usa], own_en, "text");
        why = files_lang_root(root, sizeof root, &convert);
        assert(why && strstr(why, "RegionBoot.szs"));
        assert(vrom_mount_locked() && !vrom.active);

        /* a complete install of the other release wins over an incomplete one of this ROM's */
        snprintf(name, sizeof name, "pick%d", usa);
        start(argv[1], name);
        put_file(luma[usa], own_en, "text");
        put_font("/romfs", other, "font");
        put_file("/romfs", other_en, "text");
        convert = -1;
        assert(!files_lang_root(root, sizeof root, &convert) && convert == 1 && strstr(root, "/romfs") && !strstr(root, "luma"));

        /* an empty LanguageBoot.szs (a failed copy or download) is not a translation */
        snprintf(name, sizeof name, "empty%d", usa);
        start(argv[1], name);
        put_font("", own, "font");
        put_file("", own_en, "");
        why = files_lang_root(root, sizeof root, &convert);
        assert(why && strstr(why, "LanguageBoot.szs"));
        put_file("", own_en, "text");
        put_font("", own, "");   /* and an empty font */
        why = files_lang_root(root, sizeof root, &convert);
        assert(why && strstr(why, "RegionBoot.szs"));

        /* Portuguese keeps the stock font (it has every Portuguese letter): LanguageBoot.szs alone is complete */
        albw_files_lang = FILES_LANG_PORTUGUESE;
        snprintf(name, sizeof name, "pt%d", usa);
        start(argv[1], name);
        put_file("", own_en, "");
        assert(files_lang_root(root, sizeof root, &convert));
        put_file("", own_en, "text");
        assert(!files_lang_root(root, sizeof root, &convert) && !convert);
        assert(!vrom_mount_locked() && vrom.n_extents == 1 && !converted && checked == 1);
        unmount();
        put_font("", own, "");   /* an empty archive that is not required: refused too, not passed to the game */
        assert(vrom_mount_locked() && !vrom.active);
        albw_files_lang = FILES_LANG_CHINESE;

        snprintf(name, sizeof name, "none%d", usa);
        start(argv[1], name);
        assert(files_lang_root(root, sizeof root, &convert));
        states(argv[1], own, own_en, usa);
        arabic(argv[1], usa);
        fonts(argv[1], own, own_en, other, other_en, usa);
    }
    font_waits();
    puts("files_lang_test: ok");
    return 0;
}

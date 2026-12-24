/* Windows probe for windows/loader.c code that only Windows can check (tools/tests/win_probe_test.sh builds it with
 * MinGW and ALBW.exe's manifest, and runs it on Windows; it is never ALBW.exe and touches nothing but its own work
 * folder, and the folder on another volume when one is given).
 *   win_probe <work folder> [<folder on another volume>]
 *                               0 = passed, 1 = failed, 2 = the work folder is there already (or cannot be made: it
 *                               must be a new one; nothing done), 77 = cannot run here (skipped)
 * open_linux (ALBW_OPEN_BLOCK): open(O_CREAT | O_EXCL) never follows a link at the name, a dangling symbolic link
 * included (GitHub #122: _open(_O_EXCL) followed it and created its target).
 * lx_stat, lx_lstat (ALBW_STAT_BLOCK): a link that leads nowhere is missing for stat and there for lstat, as on Linux
 * (the menu must not take a save that is one for a free name). lx_readlink (ALBW_NFTW_BLOCK) tells a link, wherever it
 * leads, from a file (the menu loads no save folder over a save that is a link).
 * lx_nftw (ALBW_NFTW_BLOCK): a top folder that is a junction is reported as a link and not walked (Codex review F2), also
 * in a folder that may not be listed, and a top folder that cannot be looked at is not walked (Codex review R1); on a
 * file system without FileAttributeTagInfo (simulated: probe_info_ex) a plain folder is still walked, a junction not
 * (Codex review S1).
 * Folders named outside ASCII: HOME, USERPROFILE, APPDATA and LOCALAPPDATA are set for this process only (by
 * win_probe_test.sh, through WSLENV) to a folder ...\Zoë\データ (APPDATA and LOCALAPPDATA under it); all four must
 * arrive as UTF-8 (the manifest's code page). The loader's own code then writes under it: win_data_paths
 * (ALBW_DATAPATHS_BLOCK) names the files, and ALBW_LOADERFILES_BLOCK's rom_cfg_write / rom_cfg_open (pick_rom's
 * rom_path, with the move of an older one to XDG_CONFIG_HOME, to another volume too, a read-only one moved writable,
 * and none read when it cannot be moved or made writable: an ACL denying its attributes, a moved one that stays
 * read-only, simulated: probe_set_attrs), log_open (main's albw.log: next to ALBW.exe, the
 * HOME fallback, portable) and win_data_apply (main's portable folders and XDG variables) write and read them,
 * installed and portable, names byte for byte (the wide API lists them with the same names). Not covered: pick_rom's
 * ROM search and file dialog, and the rest of main. */
#include <windows.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stdint.h>
#include <direct.h>
#include <winioctl.h>
#include <aclapi.h>
#include "open_block.inc"
#include "stat_block.inc"
#include "../../windows/update_check.h"   /* ALBW_PATH_MAX, albw_win_upd_mkdirs (as in the loader) */
#include "datapaths_block.inc"
/* rom_cfg_open's attribute changes, as on a volume that keeps an older rom_path read-only while it answers success,
   and refuses the change on the moved one, when g_attr_sim points at its paths (Codex review T1); the probe's own
   calls are not simulated */
static const WinDataPaths *g_attr_sim;
static BOOL WINAPI probe_set_attrs(LPCSTR path, DWORD a) {
    if (g_attr_sim && !strcmp(path, g_attr_sim->rom_legacy)) return TRUE;
    if (g_attr_sim && !strcmp(path, g_attr_sim->rom_cfg)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return SetFileAttributesA(path, a);
}
#define SetFileAttributesA probe_set_attrs
#include "loaderfiles_block.inc"          /* log_to, log_open, rom_cfg_open, rom_cfg_write, win_data_apply */
#undef SetFileAttributesA
/* the walk's callback is a game (ELF) function in the loader; here a C one (int cb(path, stat, type, FTW *)) */
uintptr_t call_elf(void *fn, int n, const uintptr_t *a) {
    (void)n;
    return (uintptr_t)((int (*)(const char *, const void *, int, const int32_t *))fn)((const char *)a[0], (const void *)a[1],
                                                                                    (int)a[2], (const int32_t *)a[3]);
}
/* path_is_link's query of an entry's attributes and reparse tag, failing when g_no_tag_info is set as on a file
   system that does not know FileAttributeTagInfo (FAT, exFAT and some network drivers: Codex review S1) */
static int g_no_tag_info;
static BOOL WINAPI probe_info_ex(HANDLE h, FILE_INFO_BY_HANDLE_CLASS c, LPVOID b, DWORD n) {
    if (g_no_tag_info && c == FileAttributeTagInfo) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    return GetFileInformationByHandleEx(h, c, b, n);
}
#define GetFileInformationByHandleEx probe_info_ex
static const char g_elf_path[] = "C:\\x\\albw";
#include "nftw_block.inc"   /* ALBW_DIRLIST_BLOCK, then ALBW_NFTW_BLOCK: lx_remove, nftw_walk, lx_nftw, lx_readlink */
#undef GetFileInformationByHandleEx

#define L_RDONLY 0
#define L_WRONLY 1
#define L_CREAT 0x40
#define L_EXCL 0x80
#define L_TRUNC 0x200

static int fails;
static char work[1024];
static char g_other[1024];   /* a folder on another volume than work, "" when none was given */
static void check(int ok, const char *what) {
    if (!ok) { printf("win_probe: FAIL %s (errno %d)\n", what, errno); fails++; }
}
static const char *at(const char *name) {
    static char b[4][1100];
    static int i;
    char *p = b[i++ & 3];
    snprintf(p, 1100, "%s\\%s", work, name);
    return p;
}
static int exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static int excl(const char *p) { errno = 0; return open_linux(p, L_WRONLY | L_CREAT | L_EXCL); }

static void t_open_excl(void) {
    int fd = excl(at("new.tmp"));
    check(fd >= 0, "O_EXCL creates a new file");
    if (fd >= 0) { check(_write(fd, "a\nb", 3) == 3, "write"); _close(fd); }
    fd = excl(at("new.tmp"));
    check(fd < 0 && errno == EEXIST, "O_EXCL on an existing file: EEXIST");
    if (fd >= 0) _close(fd);
    fd = open_linux(at("new.tmp"), L_RDONLY);   /* binary mode: 3 bytes back, no \r added */
    char buf[8] = "";
    check(fd >= 0 && _read(fd, buf, sizeof buf) == 3 && !memcmp(buf, "a\nb", 3), "the file reads back as written");
    if (fd >= 0) _close(fd);
    fd = open_linux(at("plain.tmp"), L_WRONLY | L_CREAT | L_TRUNC);
    check(fd >= 0, "O_CREAT | O_TRUNC without O_EXCL");
    if (fd >= 0) _close(fd);
    check(CreateDirectoryA(at("dir"), NULL), "make a folder");
    fd = excl(at("dir"));
    check(fd < 0 && errno == EEXIST, "O_EXCL on a folder: EEXIST");
    fd = excl(at("no-such-folder\\x.tmp"));
    check(fd < 0 && errno == ENOENT, "O_EXCL in a missing folder: ENOENT");

    /* links: symbolic links need Developer Mode (or the right) to be made without elevation */
    if (!CreateSymbolicLinkA(at("dangling"), at("target.tmp"), 2 /* SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE */)) {
        printf("win_probe: [skip] links: cannot make a symbolic link here (error %lu: Developer Mode off?)\n", GetLastError());
    } else {
        fd = excl(at("dangling"));
        check(fd < 0 && errno == EEXIST, "O_EXCL on a dangling symbolic link: EEXIST");
        if (fd >= 0) _close(fd);
        check(!exists(at("target.tmp")), "O_EXCL on a dangling symbolic link creates no target");
        DeleteFileA(at("target.tmp"));
        DeleteFileA(at("dangling"));
        if (CreateSymbolicLinkA(at("live"), at("new.tmp"), 2)) {
            fd = excl(at("live"));
            check(fd < 0 && errno == EEXIST, "O_EXCL on a symbolic link to a file: EEXIST");
            if (fd >= 0) _close(fd);
            DeleteFileA(at("live"));
        }
    }
    DeleteFileA(at("new.tmp"));
    DeleteFileA(at("plain.tmp"));
    RemoveDirectoryA(at("dir"));
}

/* a junction link -> target (made without any privilege, unlike a symbolic link); 1 when made */
static int make_junction(const char *link, const char *target) {
    WCHAR wl[ALBW_PATH_MAX], wt[ALBW_PATH_MAX], full[ALBW_PATH_MAX], sub[ALBW_PATH_MAX + 8];
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, link, -1, wl, ALBW_PATH_MAX) <= 0 ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, target, -1, wt, ALBW_PATH_MAX) <= 0)
        return 0;
    DWORD fl = GetFullPathNameW(wt, ALBW_PATH_MAX, full, NULL);
    if (!fl || fl >= ALBW_PATH_MAX || !CreateDirectoryW(wl, NULL)) return 0;
    wcscpy(sub, L"\\??\\");   /* an NT path: \??\C:\... */
    wcscat(sub, full);
    size_t sl = wcslen(sub);
    static union { struct { DWORD tag; WORD len, res, sub_off, sub_len, print_off, print_len; WCHAR path[2 * ALBW_PATH_MAX + 16]; } r; char raw[16384]; } b;
    memset(&b, 0, sizeof b);
    b.r.tag = IO_REPARSE_TAG_MOUNT_POINT;
    b.r.sub_len = (WORD)(sl * 2);
    b.r.print_off = (WORD)((sl + 1) * 2);
    b.r.print_len = (WORD)(fl * 2);
    memcpy(b.r.path, sub, (sl + 1) * 2);
    memcpy(b.r.path + sl + 1, full, (fl + 1) * 2);
    b.r.len = (WORD)(8 + (sl + 1 + fl + 1) * 2);
    HANDLE h = CreateFileW(wl, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    DWORD ret = 0;
    BOOL ok = h != INVALID_HANDLE_VALUE && DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, &b, 8u + b.r.len, NULL, 0, &ret, NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!ok) RemoveDirectoryW(wl);
    return ok;
}
static void put_file(const char *p) {
    FILE *f = fopen(p, "w");
    if (f) { fputs("keep\n", f); fclose(f); }
}
/* native/sdk/fs.c wipe_dir's callback (rm_entry): the files and links directly in the folder go, folders stay */
static int g_top_type;
static int wipe_cb(const char *p, const void *st, int type, const int32_t *ftw) {
    (void)st;
    if (ftw[1] == 0) { g_top_type = type; return 0; }
    if (ftw[1] > 1 || type == 1 /* FTW_D */ || type == 2 /* FTW_DNR */ || type == 5 /* FTW_DP */) return 0;
    return lx_remove(p) ? -1 : 0;
}
/* the mode stat / lstat gives (struct stat of the game: 4 bytes at 16), 0: missing (ENOENT), -1: another error */
static int mode_of(int (*f)(const char *, void *), const char *p) {
    uint8_t st[88];
    int32_t m;
    errno = 0;
    if (f(p, st)) return errno == ENOENT ? 0 : -1;
    memcpy(&m, st + 16, 4);
    return m >> 12;
}
static void t_stat(void) {
    enum { DIR_ = 4, REG = 8, LNK = 10 };
    int fd = excl(at("s.tmp"));
    if (fd >= 0) _close(fd);
    check(CreateDirectoryA(at("starget"), NULL) && make_junction(at("sjunc"), at("starget")), "make a junction");
    check(mode_of(lx_stat, at("s.tmp")) == REG && mode_of(lx_lstat, at("s.tmp")) == REG, "stat and lstat: a file");
    check(mode_of(lx_stat, at("starget")) == DIR_ && mode_of(lx_lstat, at("starget")) == DIR_, "stat and lstat: a folder");
    check(mode_of(lx_stat, at("sjunc")) == DIR_ && mode_of(lx_lstat, at("sjunc")) == DIR_, "stat and lstat: a junction");
    check(!mode_of(lx_stat, at("no")) && !mode_of(lx_lstat, at("no")), "stat and lstat: nothing there");
    check(!mode_of(lx_stat, at("no\\no")) && !mode_of(lx_lstat, at("no\\no")), "stat and lstat: not even the folder");
    char b[16];
    check(lx_readlink(at("sjunc"), b, 1) >= 0, "readlink: a junction is a link");
    check(lx_readlink(at("s.tmp"), b, 1) < 0 && errno == EINVAL && lx_readlink(at("starget"), b, 1) < 0 && errno == EINVAL,
          "readlink: a file, a folder: no link (EINVAL)");
    check(lx_readlink(at("no"), b, 1) < 0 && errno == ENOENT && lx_readlink(at("no\\no"), b, 1) < 0 && errno == ENOENT,
          "readlink: nothing there (ENOENT)");
    check(lx_readlink(at("s*tmp"), b, 1) < 0 && errno == EIO, "readlink: what cannot be told (EIO)");
    check(lx_readlink("/proc/self/exe", b, sizeof b) == (int)strlen(g_elf_path) && !memcmp(b, g_elf_path, strlen(g_elf_path)),
          "readlink: the program's own name");
    if (CreateSymbolicLinkA(at("slink"), at("s.tmp"), 2)) {
        check(lx_readlink(at("slink"), b, 1) >= 0, "readlink: a symbolic link to a file that is there");
        DeleteFileA(at("slink"));
    }
    RemoveDirectoryA(at("starget"));
    check(!mode_of(lx_stat, at("sjunc")), "stat: a junction to a folder that is gone is missing");
    check(mode_of(lx_lstat, at("sjunc")) == LNK, "lstat: a junction to a folder that is gone is there");
    if (CreateSymbolicLinkA(at("slink"), at("gone.tmp"), 2)) {
        check(!mode_of(lx_stat, at("slink")), "stat: a symbolic link to a file that is gone is missing");
        check(mode_of(lx_lstat, at("slink")) == LNK, "lstat: a symbolic link to a file that is gone is there");
        check(lx_readlink(at("slink"), b, 1) >= 0, "readlink: a symbolic link to a file that is gone");
        FILE *f = fopen(at("slink"), "rb");
        check(!f && errno == ENOENT, "fopen on it: ENOENT");
        DeleteFileA(at("slink"));
    }
    RemoveDirectoryA(at("sjunc"));
    DeleteFileA(at("s.tmp"));
}

/* lx_nftw (ALBW_NFTW_BLOCK) as the game's format calls it: a savedata folder that is itself a junction is reported
   as a link (FTW_SL) and not walked, so nothing in its target is deleted (Codex review F2); a plain folder is */
static void t_nftw_link(void) {
    check(CreateDirectoryA(at("wtarget"), NULL), "make the junction's target");
    put_file(at("wtarget\\keep.txt"));
    if (!make_junction(at("wjunc"), at("wtarget"))) {
        printf("win_probe: FAIL cannot make a junction (error %lu)\n", GetLastError());
        fails++;
    } else {
        g_top_type = -1;
        lx_nftw(at("wjunc"), (void *)wipe_cb, 16, 0);
        check(g_top_type == 4, "nftw on a junction: reported as FTW_SL at level 0");
        check(exists(at("wtarget\\keep.txt")), "nftw on a junction: the target's file survives the format's walk");
        check(path_is_link(at("wjunc")) == 1 && path_is_link(at("wtarget")) == 0, "path_is_link: the junction, not its target");
        RemoveDirectoryA(at("wjunc"));
    }
    g_top_type = -1;   /* the walk does delete in a plain folder (a check above that passes is no empty walk) */
    lx_nftw(at("wtarget"), (void *)wipe_cb, 16, 0);
    check(g_top_type == 5 && !exists(at("wtarget\\keep.txt")), "nftw on a plain folder: its file is deleted");
    DeleteFileA(at("wtarget\\keep.txt"));
    RemoveDirectoryA(at("wtarget"));
}
/* a deny entry for this user (mask) on path itself (a link: not its target); the DACL before it in *sd */
static int deny_self(const char *path, DWORD mask, PSECURITY_DESCRIPTOR *sd, PACL *old) {
    WCHAR w[ALBW_PATH_MAX];
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, ALBW_PATH_MAX) <= 0) return 0;
    HANDLE h = CreateFileW(w, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    EXPLICIT_ACCESSW ea;
    memset(&ea, 0, sizeof ea);
    ea.grfAccessPermissions = mask;
    ea.grfAccessMode = DENY_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_NAME;
    ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
    ea.Trustee.ptstrName = L"CURRENT_USER";
    PACL acl = NULL;
    int ok = !GetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, old, NULL, sd) &&
             !SetEntriesInAclW(1, &ea, *old, &acl) &&
             !SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, acl, NULL);
    if (acl) LocalFree(acl);
    CloseHandle(h);
    return ok;
}
/* path's DACL back as deny_self found it */
static void undeny(const char *path, PSECURITY_DESCRIPTOR sd, PACL old) {
    WCHAR w[ALBW_PATH_MAX];
    if (!sd) return;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, ALBW_PATH_MAX) > 0) {
        HANDLE h = CreateFileW(w, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            if (SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, old, NULL))
                printf("win_probe: cannot restore the access of %s\n", path);
            CloseHandle(h);
        }
    }
    LocalFree(sd);
}
static int g_walk_calls;
static int count_cb(const char *p, const void *st, int type, const int32_t *ftw) { g_walk_calls++; return wipe_cb(p, st, type, ftw); }
/* lx_nftw on a junction in a folder that may not be listed: FindFirstFileW on the junction's name fails there, though
   the junction itself lists (its target's entries). Still reported as a link and not walked; and when the junction
   cannot be looked at at all, the walk does not start: nothing is deleted in its target (Codex review R1) */
static void t_nftw_unlisted(void) {
    char junc[1100];
    snprintf(junc, sizeof junc, "%s", at("ulocked\\wjunc"));
    check(CreateDirectoryA(at("ulocked"), NULL) && CreateDirectoryA(at("utarget"), NULL), "make the folders");
    put_file(at("utarget\\keep.txt"));
    if (!make_junction(junc, at("utarget"))) {
        printf("win_probe: FAIL cannot make a junction (error %lu)\n", GetLastError());
        fails++;
        return;
    }
    PSECURITY_DESCRIPTOR sd_dir = NULL, sd_junc = NULL;
    PACL old_dir = NULL, old_junc = NULL;
    if (!deny_self(at("ulocked"), FILE_LIST_DIRECTORY, &sd_dir, &old_dir)) {
        printf("win_probe: FAIL cannot deny listing a folder (error %lu)\n", GetLastError());
        fails++;
    } else {
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(junc, &fd);
        check(h == INVALID_HANDLE_VALUE, "the folder holding the junction cannot be listed");
        if (h != INVALID_HANDLE_VALUE) FindClose(h);
        g_top_type = -1;
        g_walk_calls = 0;
        lx_nftw(junc, (void *)count_cb, 16, 0);
        check(g_top_type == 4 && g_walk_calls == 1, "nftw on a junction in an unlisted folder: reported as FTW_SL, not walked");
        check(exists(at("utarget\\keep.txt")), "nftw on a junction in an unlisted folder: the target's file survives");
        /* the junction's own attributes denied too: nothing can say it is a link */
        undeny(at("ulocked"), sd_dir, old_dir);
        sd_dir = NULL;
        put_file(at("utarget\\keep.txt"));
        if (!deny_self(junc, FILE_READ_ATTRIBUTES, &sd_junc, &old_junc) ||
            !deny_self(at("ulocked"), FILE_LIST_DIRECTORY, &sd_dir, &old_dir)) {
            printf("win_probe: FAIL cannot deny the junction's attributes (error %lu)\n", GetLastError());
            fails++;
        } else {
            g_walk_calls = 0;
            int r = lx_nftw(junc, (void *)count_cb, 16, 0);
            check(r == -1 && g_walk_calls == 0, "nftw on a junction that cannot be looked at: -1, nothing walked");
            check(exists(at("utarget\\keep.txt")), "nftw on a junction that cannot be looked at: the target's file survives");
        }
        undeny(at("ulocked"), sd_dir, old_dir);
        undeny(junc, sd_junc, old_junc);
    }
    RemoveDirectoryA(junc);
    DeleteFileA(at("utarget\\keep.txt"));
    RemoveDirectoryA(at("utarget"));
    RemoveDirectoryA(at("ulocked"));
}

/* on a file system that does not know FileAttributeTagInfo, a plain folder is still told from a link by its
   attributes and walked (the format works on a FAT or exFAT drive); a junction, whose reparse tag cannot be read
   there, is not walked (Codex review S1) */
static void t_nftw_no_tag_info(void) {
    check(CreateDirectoryA(at("ftarget"), NULL), "make a folder");
    put_file(at("ftarget\\keep.txt"));
    int junc = make_junction(at("fjunc"), at("ftarget"));
    check(junc, "make a junction");
    g_no_tag_info = 1;
    check(path_is_link(at("ftarget")) == 0, "no FileAttributeTagInfo: a plain folder is no link");
    if (junc) {
        g_walk_calls = 0;
        int r = lx_nftw(at("fjunc"), (void *)count_cb, 16, 0);
        check(r == -1 && g_walk_calls == 0 && exists(at("ftarget\\keep.txt")),
              "no FileAttributeTagInfo: a junction is not walked, the target's file survives");
    }
    g_top_type = -1;
    lx_nftw(at("ftarget"), (void *)wipe_cb, 16, 0);
    check(g_top_type == 5 && !exists(at("ftarget\\keep.txt")), "no FileAttributeTagInfo: nftw on a plain folder deletes its file");
    g_no_tag_info = 0;
    if (junc) RemoveDirectoryA(at("fjunc"));
    DeleteFileA(at("ftarget\\keep.txt"));
    RemoveDirectoryA(at("ftarget"));
}

#define ZOE "Zo\xc3\xab"                                   /* Zoë */
#define DATA "\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf"           /* データ */
#define GAME "\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0"             /* ゲーム */
static int ends_with(const char *s, const char *tail) {
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && !memcmp(s + a - b, tail, b);
}
static int is_dir(const char *p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
/* the first line of path into out, "" when it cannot be read */
static void first_line(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "r");
    out[0] = 0;
    if (f) { if (fgets(out, (int)n, f)) out[strcspn(out, "\r\n")] = 0; fclose(f); }
}
/* the remembered game file as pick_rom reads it (rom_cfg_open) */
static void rom_read(const WinDataPaths *p, char *out, size_t n) {
    FILE *f = rom_cfg_open(p);
    out[0] = 0;
    if (f) { if (fgets(out, (int)n, f)) out[strcspn(out, "\r\n")] = 0; fclose(f); }
}
/* log_open as main calls it, then a line through stderr: the log is want and holds that line */
static void log_check(const WinDataPaths *p, const char *exe_dir, const char *home, const char *want, const char *what) {
    char log[ALBW_PATH_MAX + 16], back[64];
    log_open(p, exe_dir, home, log, sizeof log);
    fprintf(stderr, "albw: log started\n");
    fflush(stderr);
    first_line(want, back, sizeof back);
    if (strcmp(log, want) || strcmp(back, "albw: log started")) {
        printf("win_probe: FAIL %s: albw.log at \"%s\" holding \"%s\", expected \"%s\"\n", what, log, back, want);
        fails++;
    }
}
/* the last name in path, as the wide API lists it, is the UTF-8 name it was made with */
static void wide_name(const char *path, const char *name) {
    WCHAR w[ALBW_PATH_MAX];
    WIN32_FIND_DATAW fd;
    char u[ALBW_PATH_MAX] = "";
    HANDLE h = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, ALBW_PATH_MAX) > 0 ? FindFirstFileW(w, &fd)
                                                                                                   : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
        FindClose(h);
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, u, sizeof u, NULL, NULL);
    }
    if (strcmp(u, name)) { printf("win_probe: FAIL %s is listed as \"%s\", expected \"%s\"\n", path, u, name); fails++; }
}
static void t_nonascii(void) {
    static const char *const vars[][2] = {{"HOME", "\\" ZOE "\\" DATA}, {"USERPROFILE", "\\" ZOE "\\" DATA},
                                          {"APPDATA", "\\" ZOE "\\" DATA "\\AppData\\Roaming"},
                                          {"LOCALAPPDATA", "\\" ZOE "\\" DATA "\\AppData\\Local"}};
    for (int i = 0; i < 4; i++) {
        const char *v = getenv(vars[i][0]);
        if (!v || !ends_with(v, vars[i][1])) { printf("win_probe: FAIL %s is \"%s\", expected ...%s (UTF-8)\n", vars[i][0], v ? v : "(unset)", vars[i][1]); fails++; return; }
    }
    char home[ALBW_PATH_MAX], exe[ALBW_PATH_MAX], want[ALBW_PATH_MAX + 64], line[ALBW_PATH_MAX], back[ALBW_PATH_MAX], xdg[ALBW_PATH_MAX];
    snprintf(home, sizeof home, "%s", getenv("HOME"));
    for (char *q = home; *q; q++) if (*q == '\\') *q = '/';   /* as the loader's slashes() */
    check(is_dir(home), "HOME is a folder (narrow API, UTF-8 name)");
    wide_name(home, DATA);
    snprintf(exe, sizeof exe, "%s/" GAME " " ZOE, home);
    check(CreateDirectoryA(exe, NULL), "make the game folder");
    WinDataPaths p;

    /* installed: rom_path under HOME (pick_rom's writer and reader), a ROM path outside ASCII kept byte for byte */
    check(!win_data_paths(&p, NULL, exe, is_dir, NULL, home) && !p.portable, "installed paths");
    snprintf(want, sizeof want, "%s/.config/albw-port/rom_path", home);
    check(!strcmp(p.rom_cfg, want), "installed: rom_path under HOME");
    snprintf(line, sizeof line, "C:/" GAME "/" ZOE ".3ds");
    check(!rom_cfg_write(&p, line), "installed: rom_cfg_write");
    rom_read(&p, back, sizeof back);
    check(!strcmp(back, line), "installed: rom_path reads back as written");
    wide_name(p.rom_cfg, "rom_path");
    snprintf(want, sizeof want, "%s/.config/albw-port/" DATA ".tmp", home);
    int fd = excl(want);
    check(fd >= 0, "O_EXCL in the folder");
    if (fd >= 0) _close(fd);
    wide_name(want, DATA ".tmp");

    /* installed albw.log: next to ALBW.exe; in HOME/.local/share/albw-port when that folder cannot be written */
    snprintf(want, sizeof want, "%s/albw.log", exe);
    log_check(&p, exe, home, want, "installed, next to ALBW.exe");
    snprintf(xdg, sizeof xdg, "%s/missing", exe);
    snprintf(want, sizeof want, "%s/.local/share/albw-port/albw.log", home);
    log_check(&p, xdg, home, want, "installed, ALBW.exe's folder not writable");

    /* an upgrade with XDG_CONFIG_HOME set: the rom_path above (HOME/.config) moves there (Codex review F4); a
       read-only one arrives writable, or fs.c's rom_forget could not delete it (Codex review S2) */
    snprintf(xdg, sizeof xdg, "%s/xdg", home);
    snprintf(want, sizeof want, "%s/.config/albw-port/rom_path", home);
    check(SetFileAttributesA(want, FILE_ATTRIBUTE_READONLY), "make the older rom_path read-only");
    check(!win_data_paths(&p, NULL, exe, is_dir, xdg, home) && !strcmp(p.rom_legacy, want), "XDG_CONFIG_HOME: the older rom_path named");
    rom_read(&p, back, sizeof back);
    check(!strcmp(back, line), "XDG_CONFIG_HOME: the older rom_path is read");
    check(!is_dir(p.rom_cfg) && GetFileAttributesA(p.rom_cfg) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(want) == INVALID_FILE_ATTRIBUTES,
          "XDG_CONFIG_HOME: the older rom_path is moved to XDG_CONFIG_HOME/albw-port");
    check(!(GetFileAttributesA(p.rom_cfg) & FILE_ATTRIBUTE_READONLY), "XDG_CONFIG_HOME: the moved rom_path is not read-only");
    wide_name(p.rom_cfg, "rom_path");

    /* an older rom_path that cannot be moved (held open without delete sharing) is not read where it is: fs.c's
       rom_forget only forgets XDG_CONFIG_HOME's, and a game file it rejects would be tried on every start; with
       nothing read the start asks again. On another volume it is moved (copied, then deleted) (Codex review R3). It
       is read-only: a copy that cannot be kept is still deleted, and the older one stays read-only (Codex review S2) */
    WinDataPaths q;
    char held_xdg[ALBW_PATH_MAX];
    check(!win_data_paths(&q, NULL, exe, is_dir, NULL, home) && !rom_cfg_write(&q, line) &&
          SetFileAttributesA(want, FILE_ATTRIBUTE_READONLY), "the older rom_path made again, read-only");
    WCHAR wl[ALBW_PATH_MAX];
    HANDLE held = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, want, -1, wl, ALBW_PATH_MAX) > 0
                      ? CreateFileW(wl, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    check(held != INVALID_HANDLE_VALUE, "hold the older rom_path open");
    if (*g_other && !is_dir(g_other)) g_other[0] = 0;
    for (int k = 0; k < 2; k++) {
        if (k && !*g_other) break;
        if (k) snprintf(held_xdg, sizeof held_xdg, "%s/held", g_other);
        else snprintf(held_xdg, sizeof held_xdg, "%s/xdg-held", home);
        check(!win_data_paths(&q, NULL, exe, is_dir, held_xdg, home), "XDG_CONFIG_HOME paths");
        rom_read(&q, back, sizeof back);
        check(!*back && GetFileAttributesA(q.rom_cfg) == INVALID_FILE_ATTRIBUTES,
              k ? "XDG_CONFIG_HOME on another volume: an older rom_path that cannot be moved is not read, nor copied"
                : "XDG_CONFIG_HOME: an older rom_path that cannot be moved is not read");
    }
    if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
    DWORD la = GetFileAttributesA(want);
    check(la != INVALID_FILE_ATTRIBUTES && (la & FILE_ATTRIBUTE_READONLY), "the older rom_path that could not be moved is still there, read-only");

    /* a read-only older rom_path whose attributes may not be written (an NTFS ACL that permits the rename but denies
       FILE_WRITE_ATTRIBUTES; a real deny entry on this probe's own file): it cannot be made writable, so it is not
       moved and nothing is read. Moved read-only, fs.c's rom_forget could not delete it, and a game file it rejects
       would be tried on every start (Codex review T1) */
    PSECURITY_DESCRIPTOR sd_rom = NULL;
    PACL old_rom = NULL;
    snprintf(held_xdg, sizeof held_xdg, "%s/xdg-acl", home);
    check(!win_data_paths(&q, NULL, exe, is_dir, held_xdg, home), "XDG_CONFIG_HOME paths");
    if (!deny_self(want, FILE_WRITE_ATTRIBUTES, &sd_rom, &old_rom)) {
        printf("win_probe: FAIL cannot deny writing the older rom_path's attributes (error %lu)\n", GetLastError());
        fails++;
    } else {
        check(!SetFileAttributesA(want, FILE_ATTRIBUTE_NORMAL), "the older rom_path's attributes cannot be written");
        rom_read(&q, back, sizeof back);
        la = GetFileAttributesA(want);
        check(!*back && GetFileAttributesA(q.rom_cfg) == INVALID_FILE_ATTRIBUTES && la != INVALID_FILE_ATTRIBUTES &&
              (la & FILE_ATTRIBUTE_READONLY),
              "XDG_CONFIG_HOME: an older rom_path whose attributes may not be written is not moved, not read");
        /* as it was, wherever it is (a loader without the check moves it) */
        int moved = !exists(want) && exists(q.rom_cfg);
        undeny(moved ? q.rom_cfg : want, sd_rom, old_rom);
        if (moved) {
            SetFileAttributesA(q.rom_cfg, FILE_ATTRIBUTE_NORMAL);
            MoveFileExA(q.rom_cfg, want, 0);
            SetFileAttributesA(want, FILE_ATTRIBUTE_READONLY);
        }
    }
    /* moved, but the moved one stays read-only (simulated: the older one's change answers success and does nothing,
       the moved one's is refused): it is moved back and nothing is read (Codex review T1) */
    snprintf(held_xdg, sizeof held_xdg, "%s/xdg-sim", home);
    check(!win_data_paths(&q, NULL, exe, is_dir, held_xdg, home), "XDG_CONFIG_HOME paths");
    g_attr_sim = &q;
    rom_read(&q, back, sizeof back);
    g_attr_sim = NULL;
    la = GetFileAttributesA(want);
    check(!*back && GetFileAttributesA(q.rom_cfg) == INVALID_FILE_ATTRIBUTES && la != INVALID_FILE_ATTRIBUTES &&
          (la & FILE_ATTRIBUTE_READONLY),
          "XDG_CONFIG_HOME: an older rom_path that stays read-only once moved is moved back, not read");
    if (!exists(want) && exists(q.rom_cfg)) {
        SetFileAttributesA(q.rom_cfg, FILE_ATTRIBUTE_NORMAL);
        MoveFileExA(q.rom_cfg, want, 0);
        SetFileAttributesA(want, FILE_ATTRIBUTE_READONLY);
    }

    if (!*g_other) {
        SetFileAttributesA(want, FILE_ATTRIBUTE_NORMAL);
        printf("win_probe: [skip] another volume: no folder on one given, or it cannot be reached\n");
    } else {
        snprintf(held_xdg, sizeof held_xdg, "%s/xdg", g_other);
        check(!win_data_paths(&q, NULL, exe, is_dir, held_xdg, home), "XDG_CONFIG_HOME on another volume: paths");
        rom_read(&q, back, sizeof back);
        check(!strcmp(back, line), "XDG_CONFIG_HOME on another volume: the older rom_path is read");
        check(GetFileAttributesA(q.rom_cfg) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(want) == INVALID_FILE_ATTRIBUTES,
              "XDG_CONFIG_HOME on another volume: the older rom_path is moved there");
        check(!(GetFileAttributesA(q.rom_cfg) & FILE_ATTRIBUTE_READONLY), "XDG_CONFIG_HOME on another volume: the moved rom_path is not read-only");
    }

    /* portable: an albw-data folder in the game folder; main's folders and XDG variables, rom_path and albw.log inside */
    static WinDataPaths pp;   /* static: _putenv keeps pp.env */
    snprintf(want, sizeof want, "%s/albw-data", exe);
    check(CreateDirectoryA(want, NULL), "make albw-data");
    check(!win_data_paths(&pp, "", exe, is_dir, NULL, home) && pp.portable && !strcmp(pp.base, want), "portable paths");
    win_data_apply(&pp);
    for (int i = 0; i < 3; i++) {
        const char *v = strchr(pp.env[i], '=') + 1, *got = getenv(i == 0 ? "XDG_DATA_HOME" : i == 1 ? "XDG_CONFIG_HOME" : "XDG_STATE_HOME");
        check(got && !strcmp(got, v) && is_dir(v) && !strncmp(v, want, strlen(want)), "portable: XDG folder made in albw-data and set");
    }
    check(ends_with(pp.rom_cfg, "/albw-data/config/albw-port/rom_path") && !strncmp(pp.rom_cfg, exe, strlen(exe)), "portable: rom_path in albw-data");
    check(!rom_cfg_write(&pp, line), "portable: rom_cfg_write");
    rom_read(&pp, back, sizeof back);
    check(!strcmp(back, line), "portable: rom_path reads back as written");
    snprintf(want, sizeof want, "%s/albw-data/state/albw-port/albw.log", exe);
    log_check(&pp, exe, home, want, "portable");
}

int main(int argc, char **argv) {
    if ((argc != 2 && argc != 3) || snprintf(work, sizeof work, "%s", argv[1]) >= (int)sizeof work ||
        snprintf(g_other, sizeof g_other, "%s", argc == 3 ? argv[2] : "") >= (int)sizeof g_other) {
        printf("usage: win_probe <work folder> [<folder on another volume>]\n");
        return 2;
    }
    if (GetACP() != CP_UTF8) { printf("win_probe: [skip] the manifest's UTF-8 code page is not in effect (GetACP %u: Windows before 10 1903?)\n", GetACP()); return 77; }
    /* a new folder, made here: run by hand on a folder that is there already, the cases below would truncate and
       delete files in it (Codex review R2) */
    if (!CreateDirectoryA(work, NULL)) {
        printf("win_probe: cannot make the work folder %s (error %lu): it must be a new one; nothing done\n", work, GetLastError());
        return 2;
    }
    t_open_excl();
    t_stat();
    t_nftw_link();
    t_nftw_unlisted();
    t_nftw_no_tag_info();
    t_nonascii();
    printf("win_probe: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}

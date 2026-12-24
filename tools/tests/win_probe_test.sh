#!/usr/bin/env bash
# windows/loader.c code only Windows can check, run on a real Windows from WSL (tools/tests/win_probe.c):
#   - open_linux (ALBW_OPEN_BLOCK): open(O_CREAT | O_EXCL) never follows a link at the name (GitHub #122);
#   - lx_stat, lx_lstat (ALBW_STAT_BLOCK): a link that leads nowhere is missing for stat and there for lstat;
#     lx_readlink (ALBW_NFTW_BLOCK) tells any link from a file;
#   - lx_nftw (ALBW_NFTW_BLOCK): a top folder that is a junction is reported as a link and not walked, so the
#     format's walk deletes nothing in its target (Codex review F2), also in a folder that may not be listed; one
#     that cannot be looked at is not walked (Codex review R1); without FileAttributeTagInfo (FAT, exFAT; simulated)
#     a plain folder is walked, a junction is not (Codex review S1);
#   - folders named outside ASCII: HOME, USERPROFILE, APPDATA and LOCALAPPDATA point at <temp>/Zoë/データ for the
#     probe only (WSLENV, set on its command line: nothing of the Windows user's changes); the loader's own code
#     (win_data_paths, and ALBW_LOADERFILES_BLOCK: pick_rom's rom_path writer and reader, main's log_open and portable
#     folders) writes rom_path and albw.log under it, installed (the HOME fallback and an XDG_CONFIG_HOME move too)
#     and portable, names byte for byte; an older rom_path moved to an XDG_CONFIG_HOME on another volume (a folder
#     of this script's in WSL, through \\wsl.localhost), and not read when it cannot be moved (Codex review R3); a
#     read-only one is moved writable, so fs.c's rom_forget can delete it (Codex review S2), and one that cannot be
#     made writable (a deny entry for FILE_WRITE_ATTRIBUTES on the probe's own file; one still read-only once moved,
#     simulated) is not moved, or moved back, and not read (Codex review T1).
#     pick_rom's ROM search and file dialog are not covered.
# Always checked here: the block's CreateFileA call (comments removed) passes CREATE_NEW and
# FILE_FLAG_OPEN_REPARSE_POINT. The Windows leg needs MinGW-w64 (i686 gcc, windres) and WSL interop; it is skipped
# without them (CI), and cases the probe skips are named with [SKIP] lines. The probe runs with ALBW.exe's
# manifest in a new folder under the Windows user's %TEMP%, removed afterwards; it is not ALBW.exe and changes no
# setting or folder of the Windows user.
set -euo pipefail
cd "$(dirname "$0")/../.."
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
sed -n '/ALBW_OPEN_BLOCK_BEGIN/,/ALBW_OPEN_BLOCK_END/p' windows/loader.c > "$TMP/open_block.inc"
sed -n '/ALBW_STAT_BLOCK_BEGIN/,/ALBW_STAT_BLOCK_END/p' windows/loader.c > "$TMP/stat_block.inc"
grep -q 'static int lx_lstat(const char \*path, void \*st)' "$TMP/stat_block.inc" && grep -q 'I("lstat", lx_lstat)' windows/loader.c \
    || { echo "win_probe_test: windows/loader.c ALBW_STAT block with lx_lstat() not found, or not what the game gets" >&2; exit 1; }
sed -n '/ALBW_DATAPATHS_BLOCK_BEGIN/,/ALBW_DATAPATHS_BLOCK_END/p' windows/loader.c > "$TMP/datapaths_block.inc"
sed -n '/ALBW_LOADERFILES_BLOCK_BEGIN/,/ALBW_LOADERFILES_BLOCK_END/p' windows/loader.c > "$TMP/loaderfiles_block.inc"
grep -q 'static void log_open(' "$TMP/loaderfiles_block.inc" && grep -q 'static int rom_cfg_write(' "$TMP/loaderfiles_block.inc" \
    || { echo "win_probe_test: windows/loader.c ALBW_LOADERFILES block with log_open() and rom_cfg_write() not found" >&2; exit 1; }
sed -n -e '/ALBW_DIRLIST_BLOCK_BEGIN/,/ALBW_DIRLIST_BLOCK_END/p' -e '/ALBW_NFTW_BLOCK_BEGIN/,/ALBW_NFTW_BLOCK_END/p' windows/loader.c > "$TMP/nftw_block.inc"
grep -q 'static int lx_nftw(const char \*dir' "$TMP/nftw_block.inc" && grep -q 'static int dir_is_link(' "$TMP/nftw_block.inc" \
    || { echo "win_probe_test: windows/loader.c ALBW_DIRLIST / ALBW_NFTW blocks with dir_is_link() and lx_nftw() not found" >&2; exit 1; }
grep -q 'static int open_linux(const char \*path, int flags)' "$TMP/open_block.inc" \
    || { echo "win_probe_test: windows/loader.c ALBW_OPEN block with open_linux() not found" >&2; exit 1; }
grep -q 'lx_open(const char \*path, int flags, ...)' windows/loader.c && grep -q 'return open_linux(path, flags);' windows/loader.c \
    || { echo "win_probe_test: windows/loader.c lx_open must go through open_linux" >&2; exit 1; }
# the CreateFileA call itself, comments removed: the block's comment names both flags too (Codex review F7)
call=$(perl -0777 -ne 's{/\*.*?\*/}{}gs; s{//[^\n]*}{}g; print $1 if /(CreateFileA\(.*?\);)/s' "$TMP/open_block.inc")
[[ -n $call ]] || { echo "win_probe_test: no CreateFileA call in open_excl (ALBW_OPEN block)" >&2; exit 1; }
for w in 'CREATE_NEW,' FILE_FLAG_OPEN_REPARSE_POINT; do
    grep -qF -- "$w" <<<"$call" \
        || { echo "win_probe_test: open_linux must open O_EXCL files with CREATE_NEW | FILE_FLAG_OPEN_REPARSE_POINT (no $w in: $call; GitHub #122)" >&2; exit 1; }
done

CC=i686-w64-mingw32-gcc
if ! command -v "$CC" >/dev/null || ! command -v i686-w64-mingw32-windres >/dev/null; then
    echo "[SKIP] win_probe_test (Windows leg): no MinGW-w64 i686 gcc / windres"; exit 0
fi
if [[ ! -e /proc/sys/fs/binfmt_misc/WSLInterop ]] || ! command -v cmd.exe >/dev/null || ! command -v wslpath >/dev/null; then
    echo "[SKIP] win_probe_test (Windows leg): no Windows to run on (WSL interop)"; exit 0
fi
WTEMP=$(cd / && cmd.exe /d /c "echo %TEMP%" 2>/dev/null | tr -d '\r') || WTEMP=""
if [[ -z $WTEMP || $WTEMP == *%* ]] || ! LTEMP=$(wslpath -u "$WTEMP" 2>/dev/null) || [[ ! -d $LTEMP ]]; then
    echo "[SKIP] win_probe_test (Windows leg): the Windows temporary folder cannot be reached"; exit 0
fi
W="$LTEMP/albw-probe-$$-$RANDOM"
mkdir "$W"
trap 'rm -rf "$TMP" "$W"' EXIT
printf '1.0.0\n' > "$TMP/VERSION"
bash windows/resources.sh "$TMP/res.o" "$TMP/VERSION" >/dev/null
"$CC" -O1 -Wall -Wextra -Werror -Wno-unused-function -I"$TMP" tools/tests/win_probe.c "$TMP/res.o" -o "$W/win_probe.exe"
# the user folder of this run, outside ASCII; made from here, so its name is the UTF-8 one
ZD="$W/Zo"$'\xc3\xab'"/"$'\xe3\x83\x87\xe3\x83\xbc\xe3\x82\xbf'
mkdir -p "$ZD/AppData/Roaming" "$ZD/AppData/Local"
# another volume for XDG_CONFIG_HOME: a folder in WSL, which Windows reaches through \\wsl.localhost
VOL=$(mktemp -d)
trap 'rm -rf "$TMP" "$W" "$VOL"' EXIT
chmod 0777 "$VOL"   # the Windows side writes as the distribution's default user
WVOL=$(wslpath -w "$VOL" 2>/dev/null) || WVOL=""
rc=0
(cd "$W" && WSLENV="HOME/p:USERPROFILE/p:APPDATA/p:LOCALAPPDATA/p${WSLENV:+:$WSLENV}" HOME="$ZD" USERPROFILE="$ZD" \
    APPDATA="$ZD/AppData/Roaming" LOCALAPPDATA="$ZD/AppData/Local" ./win_probe.exe "$(wslpath -w "$W")\\work" ${WVOL:+"$WVOL"}) > "$TMP/probe.out" || rc=$?
cat "$TMP/probe.out"
# cases the probe could not run are named here too, so an ok run cannot hide them; a folder wslpath names that
# Windows cannot reach is skipped by the probe, and nothing is asked of it below (Codex review S3)
other=${WVOL:+1}
if grep -q '\[skip\] another volume' "$TMP/probe.out"; then
    other=""
    echo "[SKIP] win_probe_test (Windows leg): the move of an older rom_path to another volume (no WSL folder Windows can reach)"
fi
if grep -q '\[skip\] links' "$TMP/probe.out"; then
    echo "[SKIP] win_probe_test (Windows leg): the symbolic-link cases of open_linux (no symbolic-link right: Developer Mode off?)"
fi
if [[ $rc == 77 ]]; then echo "[SKIP] win_probe_test (Windows leg): see above"; exit 0; fi
[[ $rc == 0 ]] || { echo "win_probe_test: the Windows probe failed (exit $rc)" >&2; exit 1; }
# a work folder that is there already is refused before anything in it is touched: run by hand on a folder of the
# user's, the probe would truncate and delete its files (Codex review R2)
mkdir "$W/existing"
for f in plain.tmp new.tmp; do printf 'keep\n' > "$W/existing/$f"; done
rc=0
(cd "$W" && ./win_probe.exe "$(wslpath -w "$W")\\existing") > "$TMP/probe_existing.out" || rc=$?
if [[ $rc != 2 || $(cat "$W/existing/plain.tmp" 2>/dev/null) != keep || $(cat "$W/existing/new.tmp" 2>/dev/null) != keep ]]; then
    cat "$TMP/probe_existing.out"
    echo "win_probe_test: the probe did not refuse a work folder that was there already (exit $rc), or changed its files" >&2; exit 1
fi
# what the probe wrote, seen from here: the same names, the same bytes
rom_line="C:/"$'\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0'"/Zo"$'\xc3\xab'".3ds"
game="$ZD/"$'\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0'" Zo"$'\xc3\xab'
for f in "$ZD/xdg/albw-port/rom_path" "$game/albw-data/config/albw-port/rom_path" ${other:+"$VOL/xdg/albw-port/rom_path"}; do
    [[ -f $f && $(head -n1 "$f" | tr -d '\r') == "$rom_line" ]] \
        || { echo "win_probe_test: $f missing or not as the probe wrote it" >&2; exit 1; }
done
# the last older rom_path is moved only by the other-volume case; without it the probe leaves it in place
[[ -z $other || ! -e "$ZD/.config/albw-port/rom_path" ]] || { echo "win_probe_test: the older rom_path was not moved to XDG_CONFIG_HOME" >&2; exit 1; }
for f in "$game/albw.log" "$ZD/.local/share/albw-port/albw.log" "$game/albw-data/state/albw-port/albw.log"; do
    [[ -f $f && $(head -n1 "$f" | tr -d '\r') == "albw: log started" ]] \
        || { echo "win_probe_test: $f missing or not as the probe wrote it" >&2; exit 1; }
done
echo "  win_probe_test: Windows probe ok"

#!/usr/bin/env bash
# Tests of the AppImage update code (packaging/appimage/albw-update.sh; docs/specs/SPEC-update-flow.md 5.1, 5.4):
# the version order and the every-launch rule (the same cases as native/platform/test/update_flow_test.c), the
# check against a stubbed request (no network), the install request, the download check, the swap, the boot
# check and the rollback. Downloads are local copies; "new AppImages" are small scripts.
#
#   bash tools/tests/appimage_update_test.sh
set -uo pipefail
cd "$(dirname "$0")/../.."
LIB=packaging/appimage/albw-update.sh
[[ -f $LIB ]] || { echo "appimage_update_test: $LIB missing" >&2; exit 1; }
# shellcheck source=../../packaging/appimage/albw-update.sh
source "$LIB"

PASS=0 FAIL=0
ok() { PASS=$((PASS + 1)); }
bad() { FAIL=$((FAIL + 1)); echo "FAIL line ${BASH_LINENO[1]}: $*" >&2; }
check() { if eval "$1"; then ok; else bad "$1"; fi; }
eq() { if [[ $1 == "$2" ]]; then ok; else bad "got '$1', expected '$2' ${3:-}"; fi; }

T0=$(mktemp -d)
trap 'chmod -R u+w "$T0" 2>/dev/null; rm -rf "$T0"' EXIT

# ---------------------------------------------------------------- version order (albw_upd_compare)
vc() { local r; r=$(upd_ver_cmp "$1" "$2"); echo "$r"; }
eq "$(vc 0.2.28 0.2.29)" -1
eq "$(vc 0.2.29 0.2.28)" 1
eq "$(vc v0.2.28 0.2.28)" 0
eq "$(vc V0.2.28 v0.2.28)" 0
eq "$(vc 0.2.9 0.2.10)" -1
eq "$(vc 0.3.0 0.2.99)" 1
eq "$(vc 1.0 1.0.0)" 0
eq "$(vc 1.0.0.1 1.0.0)" 1
eq "$(vc v0.3.0-rc1 0.3.0)" -1
eq "$(vc 0.3.0 v0.3.0-rc1)" 1
eq "$(vc v0.3.0-rc1 0.2.28)" 1
eq "$(vc 0.3.0-rc.2 0.3.0-rc.10)" -1
eq "$(vc 0.3.0-alpha 0.3.0-alpha.1)" -1
eq "$(vc 0.3.0-alpha.1 0.3.0-alpha.beta)" -1
eq "$(vc 0.3.0-beta 0.3.0-alpha)" 1
eq "$(vc 0.3.0-1 0.3.0-alpha)" -1
eq "$(vc 1.0.0+build.5 1.0.0)" 0
for b in "" v abc 0.2.x 0.2. .1 0..2 1.2.3.4.5 01.2.3 "0.2.28 " 0.2.28- 0.2.28+ 1234567890.0 "javascript:alert(1)" -1.0; do
    eq "$(vc "$b" 0.1.0)" 2 "(bad version '$b')"
done

# ---------------------------------------------------------------- every launch (albw_upd_due)
due() {   # <now> <ver> <last> <checked> <retry>
    U_LAST=$3 U_CVER=$4 U_RETRY=$5
    upd_due "$1" "$2" && echo due || echo no
}
t=2000000
eq "$(due $t 0.5.0 '' '' '')" due
eq "$(due $((t + 10)) 0.5.0 $t 0.5.0 '')" no
eq "$(due $((t + 59)) 0.5.0 $t 0.5.0 '')" no
eq "$(due $((t + 60)) 0.5.0 $t 0.5.0 '')" due
eq "$(due $((t + 3600)) 0.5.0 $t 0.5.0 '')" due
eq "$(due $((t + 5)) 0.5.1 $t 0.5.0 '')" due
eq "$(due $((t - 3600)) 0.5.0 $t 0.5.0 '')" due
eq "$(due $((t + 120)) 0.5.0 $t 0.5.0 $((t + 3600)))" no
eq "$(due $((t + 3599)) 0.5.0 $t 0.5.0 $((t + 3600)))" no
eq "$(due $((t + 3600)) 0.5.0 $t 0.5.0 $((t + 3600)))" due
eq "$(due $((t + 120)) 0.5.1 $t 0.5.0 $((t + 3600)))" due
eq "$(due $((t + 120)) 0.5.0 $t 0.5.0 $((t + 120 + 3601)))" due

# ---------------------------------------------------------------- the check, with the request stubbed
CFG=$T0/cfg
mkdir -p "$CFG"
STUB_STATUS=200 STUB_ETAG='W/"e1"' STUB_BODY="" STUB_INM=""
upd_api_get() {   # <hdr> <body> <ver> [<if-none-match>]: what the stub was asked, then its canned answer
    STUB_INM=${4:-}
    echo "$STUB_INM" > "$T0/inm"
    printf 'HTTP/2 %s\r\netag: %s\r\n\r\n' "$STUB_STATUS" "$STUB_ETAG" > "$1"
    printf '%s' "$STUB_BODY" > "$2"
    echo "$STUB_STATUS"
}
rel_body() {   # <tag> [prerelease]
    printf '{\n  "html_url": "https://github.com/spacestate1/albw-native/releases/tag/%s",\n  "tag_name": "%s",\n  "prerelease": %s,\n  "draft": false,\n  "assets": [{"name": "ALBW-native-%s-x86_64.AppImage", "digest": "sha256:%064d"}]\n}\n' \
        "$1" "$1" "${2:-false}" "$1" 0
}
key() { grep "^$1=" "$CFG/update.cache" | cut -d= -f2-; }
STUB_BODY=$(rel_body v0.6.0)
upd_check "$CFG" 0.5.0 1000000
eq "$(key latest_ver)" v0.6.0
eq "$(key release_url)" https://github.com/spacestate1/albw-native/releases/tag/v0.6.0
eq "$(key etag)" 'W/"e1"'
eq "$(key last_check_epoch)" 1000000
eq "$(key checked_ver)" 0.5.0
check '[[ -f $CFG/update.release.json ]] && grep -q "\"tag_name\": \"v0.6.0\"" "$CFG/update.release.json"'
check '! grep -q retry_after_epoch "$CFG/update.cache"'
# within the minute: no request
STUB_STATUS=500
upd_check "$CFG" 0.5.0 1000030
eq "$(key last_check_epoch)" 1000000
# 304 a launch later: If-None-Match sent (the body matches the cache), the JSON kept
STUB_STATUS=304 STUB_BODY=""
upd_check "$CFG" 0.5.0 1000100
eq "$(cat "$T0/inm")" 'W/"e1"'
eq "$(key last_check_epoch)" 1000100
check '[[ -s $CFG/update.release.json ]]'
# the JSON lost: the next request is unconditional (review finding 7)
rm -f "$CFG/update.release.json"
STUB_STATUS=200 STUB_BODY=$(rel_body v0.6.0)
upd_check "$CFG" 0.5.0 1000200
eq "$(cat "$T0/inm")" ""
check '[[ -s $CFG/update.release.json ]]'
# a JSON of another release than the cache: unconditional too
STUB_BODY=$(rel_body v0.5.9)
printf '%s' "$STUB_BODY" > "$CFG/update.release.json"
STUB_STATUS=304 STUB_BODY=""
upd_check "$CFG" 0.5.0 1000300
eq "$(cat "$T0/inm")" ""
# rate limited: an hour's back-off, fields kept
STUB_STATUS=403
upd_check "$CFG" 0.5.0 1000400
eq "$(key retry_after_epoch)" $((1000400 + 3600))
eq "$(key latest_ver)" v0.6.0
upd_check "$CFG" 0.5.0 1000500   # during the back-off: no request
eq "$(key last_check_epoch)" 1000400
STUB_STATUS=503
upd_check "$CFG" 0.5.0 $((1000400 + 3600))
eq "$(key retry_after_epoch)" $((1000400 + 3600 + 600))
# the rest of update_flow_test.c test_apply_backoff's cases (review R5): 429 an hour, 404 ten minutes,
# 304 clears a back-off
STUB_STATUS=429
upd_check "$CFG" 0.5.0 1004600
eq "$(key retry_after_epoch)" $((1004600 + 3600))
STUB_STATUS=404
upd_check "$CFG" 0.5.0 1008200
eq "$(key retry_after_epoch)" $((1008200 + 600))
STUB_STATUS=304 STUB_BODY=""
upd_check "$CFG" 0.5.0 1008800
eq "$(key last_check_epoch)" 1008800
check '! grep -q retry_after_epoch "$CFG/update.cache"'
# a pre-release: release fields kept, ETag and JSON dropped
STUB_STATUS=200 STUB_BODY=$(rel_body v0.7.0-rc1 true)
upd_check "$CFG" 0.5.0 1010000
eq "$(key latest_ver)" v0.6.0
eq "$(key etag)" ""
check '[[ ! -e $CFG/update.release.json ]]'
check '! grep -q retry_after_epoch "$CFG/update.cache"'
# no answer (offline): nothing written
before=$(cat "$CFG/update.cache")
upd_api_get() { echo 000; }
upd_check "$CFG" 0.5.0 1020000
eq "$(cat "$CFG/update.cache")" "$before"
stub_api() {   # the answering stub again
    echo "${4:-}" > "$T0/inm"
    printf 'HTTP/2 %s\r\netag: %s\r\n\r\n' "$STUB_STATUS" "$STUB_ETAG" > "$1"
    printf '%s' "$STUB_BODY" > "$2"
    echo "$STUB_STATUS"
}
upd_api_get() { stub_api "$@"; }
# the check's temporary files are reserved names: a link planted where one would go is not written
# through (review C7; the name was "$dir/.upd.tmp.<pid>.$RANDOM")
CFG2=$T0/cfg2
mkdir -p "$CFG2"
printf 'precious' > "$T0/victim2"
STUB_STATUS=200 STUB_BODY=$(rel_body v0.6.0)
RANDOM=4242; r=$RANDOM; RANDOM=4242
ln "$T0/victim2" "$CFG2/.upd.tmp.$$.$r"
upd_check_with "$CFG2" 0.5.0 2000000 "$T0/h2" "$T0/b2"
eq "$(cat "$T0/victim2")" precious
check '[[ -s $CFG2/update.release.json ]] && grep -q "^latest_ver=v0.6.0$" "$CFG2/update.cache"'
check '[[ -z $(find "$CFG2" -name ".upd.tmp.*" ! -samefile "$T0/victim2") ]]'   # no temporary file left
# a running version the cache cannot hold (64+ characters) is stored and compared as "", as in C: the
# back-off then holds (review R6)
CFG3=$T0/cfg3
mkdir -p "$CFG3"
LONGV=0.6.0-$(printf 'a%.0s' {1..60})
STUB_STATUS=403
upd_check "$CFG3" "$LONGV" 3000000
rm -f "$T0/inm"
upd_check "$CFG3" "$LONGV" 3000100
check '[[ ! -e $T0/inm ]]'

# ---------------------------------------------------------------- the install request
SHA=$(printf 'new-appimage' | upd_sha256_stdin)
REQ=$T0/update.req
mkreq() { printf '%s\nver=%s\nsha256=%s\nsize=%s\n' "$1" "$2" "$3" "$4" > "$REQ"; }
mkreq 0123456789abcdef v0.6.0 "$SHA" 12
check 'upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
eq "$R_VER|$R_SHA|$R_SIZE" "v0.6.0|$SHA|12"
check '[[ ! -e $REQ ]]'   # read once, deleted at once
mkreq ffffffffffffffff v0.6.0 "$SHA" 12
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef v0.4.0 "$SHA" 12          # older (review finding 3)
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef v0.5.0 "$SHA" 12          # the same version
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef 'v0.6.0/../../x' "$SHA" 12
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef v0.6.0 "${SHA^^}" 12      # upper case
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef v0.6.0 "$SHA" 999999999999
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
mkreq 0123456789abcdef v0.6.0 "$SHA" 12x
check '! upd_req_parse "$REQ" 0123456789abcdef 0.5.0'
check '! upd_req_parse "$T0/no-such-request" 0123456789abcdef 0.5.0'
eq "$(upd_asset_url v0.6.0)" https://github.com/spacestate1/albw-native/releases/download/v0.6.0/ALBW-native-v0.6.0-x86_64.AppImage

# ---------------------------------------------------------------- the download check
F=$T0/dl
printf 'new-appimage' > "$F"
upd_magic_ok() { return 0; }   # the content check below is the hash; the magic check has its own case
check 'upd_verify "$F" "$SHA" 12'
check '! upd_verify "$F" "$SHA" 13'
check '! upd_verify "$F" "$(printf x | upd_sha256_stdin)" 12'
unset -f upd_magic_ok
source "$LIB"   # the real magic check back
check '! upd_magic_ok "$F"'
printf '\177ELF\002\001\001\000AI\002\000\000\000\000\000' > "$T0/ai"
check 'upd_magic_ok "$T0/ai"'
printf '\177ELF\002\001\001\000\000\000\000\000\000\000\000\000' > "$T0/elf"
check '! upd_magic_ok "$T0/elf"'

# ---------------------------------------------------------------- the download commands (review C1, C10, C11)
FB=$T0/fakebin   # a PATH with wget but no curl or flock
mkdir -p "$FB"
for t in env head cat wc tr cut grep sed tail sleep mktemp rm mkdir rmdir dirname od; do
    ln -sf "$(command -v "$t")" "$FB/$t"
done
cat > "$FB/wget" <<'EOF'
#!/bin/bash
{ printf '%s\n' "$@"; echo "WGETRC=${WGETRC-unset} SYSTEM_WGETRC=${SYSTEM_WGETRC-unset}"; } > "$WGET_ARGS"
out=""
while [[ $# -gt 0 ]]; do [[ $1 == -O ]] && out=$2; shift; done
if [[ $out == - ]]; then head -c 1048576 /dev/zero; else head -c 1048576 /dev/zero > "$out"; fi
EOF
chmod +x "$FB/wget"
# no user configuration: ~/.curlrc / ~/.wgetrc could turn certificate checks off (C1)
( source "$LIB"; curl() { printf '%s\n' "$@" > "$T0/curl.args"; echo 200; }; GAMESCOPE=1
  upd_fetch https://example.invalid/x "$T0/o" 10; upd_api_get "$T0/h" "$T0/b" 0.5.0 "" > /dev/null
  cp "$T0/curl.args" "$T0/curl.api.args"; upd_fetch https://example.invalid/x "$T0/o" 10; true ) > /dev/null
eq "$(head -n 1 "$T0/curl.api.args")" -q "(check request)"
eq "$(head -n 1 "$T0/curl.args")" -q "(download)"
( source "$LIB"; PATH=$FB; export WGET_ARGS=$T0/wget.args; GAMESCOPE=1
  upd_fetch https://example.invalid/x "$T0/big" 1000; true )
check 'grep -q "^WGETRC=/dev/null SYSTEM_WGETRC=/dev/null$" "$T0/wget.args"'
# an oversized wget download stops one byte past the size (C10): curl has --max-filesize
check '(( $(wc -c < "$T0/big") <= 1001 ))'
( source "$LIB"; PATH=$FB; export WGET_ARGS=$T0/wget2.args; upd_api_get "$T0/h" "$T0/b" 0.5.0 "" > /dev/null; true )
check 'grep -q "^WGETRC=/dev/null SYSTEM_WGETRC=/dev/null$" "$T0/wget2.args"'
# the progress dialog has a Cancel button, and Cancel stops the download (C11)
( source "$LIB"; zenity() { printf '%s\n' "$@" > "$T0/z.args"; read -r _; return 1; }
  curl() { sleep 5; }; DISPLAY=:0 GAMESCOPE=0; s0=$SECONDS
  upd_fetch https://example.invalid/x "$T0/o" 10; echo "rc=$? t=$((SECONDS - s0))" > "$T0/z.res" )
check '[[ -s $T0/z.args ]] && ! grep -q -- --no-cancel "$T0/z.args"'
check 'grep -Eq "^rc=1 t=[0-3]$" "$T0/z.res"'

# ---------------------------------------------------------------- the environment, the lock, stderr
# the next AppRun gets the environment this one started with: every -u before the first assignment, or
# GNU env runs "-u" as the command (review C5 / R1: any update started from Steam failed, rollback too)
out=$( export LD_LIBRARY_PATH=/steam/rt ALBW_ROM=/r; unset LD_PRELOAD SDL_VIDEO_DRIVER SDL_VIDEODRIVER ALBW_VERSION
       upd_save_env
       export LD_LIBRARY_PATH=/steam/rt:/appdir/lib ALBW_VERSION=0.5.0 LD_PRELOAD=x.so
       upd_env_cmd
       "${UPD_ENVCMD[@]}" sh -c 'printf "%s|%s|%s|%s" "$LD_LIBRARY_PATH" "${LD_PRELOAD-unset}" "$ALBW_ROM" "${ALBW_VERSION-unset}"' 2>/dev/null )
eq "$out" '/steam/rt|unset|/r|unset'
# unlocking leaves stderr alone (review C9: "exec 9>&- 2>/dev/null" silenced the launcher)
( upd_lock "$T0/lk"; upd_unlock; echo probe >&2 ) 2> "$T0/unlock.err"
eq "$(cat "$T0/unlock.err")" probe
# without flock: a mkdir lock whose owner is gone is taken over; a live one is not (review R2)
mkdir -p "$T0/lk3.d" "$T0/lk4.d"
echo 99999999 > "$T0/lk3.d/pid"
echo $$ > "$T0/lk4.d/pid"
check '( PATH=$FB; upd_lock "$T0/lk3" && [[ $(cat "$T0/lk3.d/pid") == "$BASHPID" ]] )'
check '! ( PATH=$FB; upd_lock "$T0/lk4" )'

# ---------------------------------------------------------------- swap, boot check, rollback
# a fake installed AppImage folder; "AppImages" here are scripts, the download is a local copy
setup() {   # <script body of the "new" AppImage>
    D=$T0/apps.$RANDOM
    mkdir -p "$D"
    T=$D/ALBW-native-v0.5.0-x86_64.AppImage
    printf '#!/bin/sh\necho old\n' > "$T"
    chmod 755 "$T"
    NEW_SRC=$T0/new.$RANDOM
    printf '#!/bin/sh\n%s\n' "$1" > "$NEW_SRC"
    NSHA=$(upd_sha256 "$NEW_SRC")
    NSIZE=$(wc -c < "$NEW_SRC")
    OLD_SHA=$(upd_sha256 "$T")
    UPD_START_ID=$(upd_file_id "$T")
}
upd_fetch() { cp "$NEW_SRC" "$2"; }   # <url> <out> <max>: no network
upd_magic_ok() { return 0; }
UPD_BOOT_TIMEOUT=3
GOOD='[ -n "$ALBW_UPD_BOOT_MARKER" ] && printf "%s\n" "$ALBW_UPD_BOOT_TOKEN" > "$ALBW_UPD_BOOT_MARKER"; exit 0'

# a good update: replaced in place, the old one kept as .backup, outcome "new"
setup "$GOOD"
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" new "($UPD_ERR)"
eq "$(upd_sha256 "$T")" "$NSHA"
eq "$(upd_sha256 "$T.backup")" "$OLD_SHA"
check '[[ -x $T ]]'
check '[[ -z $(ls -A "$D" | grep -v -e "^ALBW-native-v0.5.0-x86_64.AppImage$" -e "^ALBW-native-v0.5.0-x86_64.AppImage.backup$" -e "^\.ALBW-native-v0.5.0-x86_64.AppImage.update-lock$") ]]'

# the new one exits non-zero before confirming: rolled back byte for byte
setup 'exit 1'
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" restored "($UPD_ERR)"
eq "$(upd_sha256 "$T")" "$OLD_SHA"
check '[[ $UPD_ERR == *"failed to start"* ]]'

# the new one never confirms: rolled back after the timeout, its process group stopped
setup 'sleep 30'
s0=$SECONDS
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" restored "($UPD_ERR)"
eq "$(upd_sha256 "$T")" "$OLD_SHA"
check '(( SECONDS - s0 < 15 ))'

# exits 0 without confirming: rolled back too
setup 'exit 0'
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" restored "($UPD_ERR)"

# a corrupt download: nothing changes, outcome "kept"
setup "$GOOD"
upd_install_file "$T" v0.6.0 "$(printf x | upd_sha256_stdin)" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" kept
eq "$(upd_sha256 "$T")" "$OLD_SHA"
check '[[ ! -e $T.backup ]]'
check '[[ $UPD_ERR == *SHA-256* ]]'
check '[[ -z $(find "$D" -name ".albw-update.*") ]]'   # staging folder removed

# planted links at T.new and T.backup: their targets survive (review finding 1)
setup "$GOOD"
VICTIM=$T0/victim
printf 'precious' > "$VICTIM"
ln -s "$VICTIM" "$T.new"
ln -s "$VICTIM" "$T.backup"
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" new "($UPD_ERR)"
eq "$(cat "$VICTIM")" precious
check '[[ ! -L $T.backup ]]'
eq "$(upd_sha256 "$T.backup")" "$OLD_SHA"

# another installer holds the lock: refused (review finding 2)
setup "$GOOD"
mkdir -p "$D"
( exec 8>"$D/.$(basename "$T").update-lock"; flock 8; sleep 3 ) &
lockpid=$!
sleep 0.5
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" kept
check '[[ $UPD_ERR == *"in progress"* ]]'
eq "$(upd_sha256 "$T")" "$OLD_SHA"
wait $lockpid 2>/dev/null

# the file was replaced since this AppRun started (another copy updated it): refused
setup "$GOOD"
UPD_START_ID=0:0
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" kept
eq "$(upd_sha256 "$T")" "$OLD_SHA"

# a failed restore is reported as such, and the backup kept (review finding 4)
setup 'exit 1'
upd_rollback_mv() { return 1; }
upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
eq "$UPD_OUTCOME" stuck "($UPD_ERR)"
check '[[ -f $T.backup && $UPD_ERR == *"$T.backup"* ]]'
unset -f upd_rollback_mv
source "$LIB"
upd_fetch() { cp "$NEW_SRC" "$2"; }
upd_magic_ok() { return 0; }

# a folder that can't be written: refused before downloading (skipped as root, which writes anyway)
if [[ $EUID != 0 ]]; then
    setup "$GOOD"
    chmod 555 "$D"
    upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0
    eq "$UPD_OUTCOME" kept
    check '[[ $UPD_ERR == *writ* ]]'
    chmod 755 "$D"
else
    echo "  (read-only folder case skipped: running as root)"
fi

# the new version starts with a saved environment that both sets and unsets variables (C5 end to end)
setup "$GOOD"
( export LD_LIBRARY_PATH=/steam/rt APPIMAGE=$T; unset LD_PRELOAD; upd_save_env
  upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0; echo "$UPD_OUTCOME $UPD_ERR" > "$T0/outcome" )
eq "$(cat "$T0/outcome")" "new "

# the file's identity is taken when AppRun starts (upd_save_env), before the ROM dialog can wait (C6)
setup "$GOOD"
( APPIMAGE=$T; UPD_START_ID="" UPD_TARGET=""; upd_save_env; echo "$UPD_START_ID|$UPD_TARGET" > "$T0/sid" )
eq "$(cat "$T0/sid")" "$(upd_file_id "$T")|$T"

# TERM to the launcher during the boot check: the trial is stopped and the old file put back (C8)
setup 'echo $$ > "$TRIALPID"; exec sleep 30'
rm -f "$T0/trialpid"
( export TRIALPID=$T0/trialpid; upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0 ) &
P=$!
for _ in $(seq 50); do [[ -s $T0/trialpid ]] && break; sleep 0.2; done
kill -TERM "$P"
wait "$P"
eq "$(upd_sha256 "$T")" "$OLD_SHA" "(restored after TERM)"
check '[[ -s $T0/trialpid ]] && ! kill -0 "$(cat "$T0/trialpid")" 2>/dev/null'
# ... and during the download: the staging folder goes (R2)
setup "$GOOD"
rm -f "$T0/fetching"
( upd_fetch() { : > "$T0/fetching"; sleep 2; }; upd_install_file "$T" v0.6.0 "$NSHA" "$NSIZE" 0.5.0 ) &
P=$!
for _ in $(seq 50); do [[ -e $T0/fetching ]] && break; sleep 0.1; done
kill -TERM "$P"
wait "$P"
eq "$(upd_sha256 "$T")" "$OLD_SHA" "(TERM during the download)"
check '[[ -z $(find "$D" -name ".albw-update.*") ]]'

# whether the game is offered the install at all (SPEC 5.4.3)
setup "$GOOD"
check 'APPIMAGE=$T upd_install_possible'
check '! APPIMAGE= upd_install_possible'
check '! APPIMAGE=relative/x.AppImage upd_install_possible'
check '! APPIMAGE=$D upd_install_possible'
check '! APPIMAGE=$D/missing.AppImage upd_install_possible'

echo "appimage_update_test: $PASS passed, $FAIL failed"
[[ $FAIL == 0 ]]

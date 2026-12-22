#!/usr/bin/env bash
# packaging/android/build_apk.sh's ARM64 library check (its ALBW_APK_ARM64_CHECK block), run on small
# AArch64 libraries built here from runtime/arm64_layout.h as the staged libmain.so / libalbwboot.so:
# a library linked for the other layout (ALBW_ODIN_LAYOUT; a stale libmain.so packaged with
# ALBW_APK_SKIP_LINK=1) or one that does not sit in the game range is refused (PR #152 review F1, F2),
# judged by the staged copy even when the link's $OUT/libmain.so would pass (F4).
# Needs clang with the AArch64 target, ld.lld and llvm-readelf (the pinned LLVM).
#   bash tools/tests/apk_arm64_check_test.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT=$PWD
T=$(mktemp -d "${TMPDIR:-/tmp}/apk_arm64_check.XXXXXX")
trap 'rm -rf "$T"' EXIT
re=$(command -v llvm-readelf) || { echo "apk_arm64_check_test: no llvm-readelf" >&2; exit 1; }
sed -n '/ALBW_APK_ARM64_CHECK_BEGIN/,/ALBW_APK_ARM64_CHECK_END/p' packaging/android/build_apk.sh > "$T/check.sh"
grep -q 'llvm-readelf' "$T/check.sh" || { echo "build_apk.sh: no ALBW_APK_ARM64_CHECK block" >&2; exit 1; }
# the NDK's llvm-readelf, as build_apk.sh finds it
mkdir -p "$T/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
ln -s "$re" "$T/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"

# a library at the game base, with what pmem.c / boot.c put in it from arm64_layout.h
cat > "$T/lib.c" <<'EOF'
#include "arm64_layout.h"
#ifdef ALBW_A64_LAYOUT_RECORD
ALBW_A64_LAYOUT_RECORD
#endif
#ifdef FIXTURE_BIG
char big[0x04000000];   /* ends past the game range */
#endif
int fixture_data = 1;
int fixture_fn(void) { return fixture_data; }
EOF
lib() {   # lib <out> [cflags / ldflags...]
    local out=$1; shift
    clang --target=aarch64-linux-android24 -fPIC -shared -nostdlib -fuse-ld=lld -O1 -Inative/runtime \
        -Wl,--image-base=0x66000000 -Wl,-z,max-page-size=16384 "$@" "$T/lib.c" -o "$T/$out"
}
lib default.so
lib odin.so -DALBW_ODIN_LAYOUT
lib big.so -DFIXTURE_BIG
cp "$T/default.so" "$T/bare.so"   # a library from before the layout record
llvm-objcopy --remove-section=.albw_layout "$T/bare.so"
# a LOAD segment at address 0 (4 KiB, no file bytes), the first program header, before the ones at the
# game base: a copy's PT_GNU_STACK header made PT_LOAD and moved to the front
python3 - "$T/default.so" "$T/low.so" <<'PY'
import struct, sys
b = bytearray(open(sys.argv[1], "rb").read())
phoff, = struct.unpack_from("<Q", b, 0x20)
size, num = struct.unpack_from("<HH", b, 0x36)
ph = [bytes(b[phoff + i * size:phoff + (i + 1) * size]) for i in range(num)]
stack = [h for h in ph if struct.unpack_from("<I", h)[0] == 0x6474E551]   # PT_GNU_STACK
if not stack:
    sys.exit("no PT_GNU_STACK header")
low = struct.pack("<IIQQQQQQ", 1, 4, 0, 0, 0, 0, 0x1000, 0x1000)         # PT_LOAD, R, vaddr 0
ph.remove(stack[0])
b[phoff:phoff + num * size] = b"".join([low] + ph)
open(sys.argv[2], "wb").write(b)
PY
# (read whole first: with pipefail, grep -m1 closing the pipe on a readelf still writing failed about 1 run in 20
# on a busy machine)
lw=$("$re" -lW "$T/low.so" 2>/dev/null) || true
grep -m1 LOAD <<<"$lw" | grep -q 'LOAD *0x[0-9a-f]* 0x0000000000000000 ' \
    || { echo "apk_arm64_check_test: low.so has no LOAD segment at address 0" >&2; "$re" -lW "$T/low.so" >&2; exit 1; }

fail=0
# expect <accept|refuse> <what> <libmain.so> <libalbwboot.so> <ALBW_ODIN_LAYOUT> [message the refusal names]
#        [the link's own $OUT/libmain.so; default: the packaged one]
expect() {
    local want=$1 what=$2 main=$3 boot=$4 odin=$5 msg=${6:-} orig=${7:-$3} rc=0 layout=default
    [[ $odin == 1 ]] && layout=odin
    rm -rf "$T/out" && mkdir -p "$T/out/pkg/lib/arm64-v8a"
    # the link's layout marker says what the build asked for; the libraries are what is packaged
    echo -n $layout > "$T/out/arm64-layout.txt"
    cp "$T/$orig" "$T/out/libmain.so"
    cp "$T/$main" "$T/out/pkg/lib/arm64-v8a/libmain.so"
    cp "$T/$boot" "$T/out/pkg/lib/arm64-v8a/libalbwboot.so"
    (ABI=arm64-v8a OUT=$T/out P=$T/out/pkg NDK=$T/ndk NDK_HOST=linux-x86_64 ALBW_ODIN_LAYOUT=$odin
     set -euo pipefail; . "$T/check.sh") > "$T/log" 2>&1 || rc=$?
    local ok=1
    if [[ $want == accept ]]; then
        [[ $rc == 0 ]] || ok=0
    else
        [[ $rc != 0 ]] && { [[ -z $msg ]] || grep -q "$msg" "$T/log"; } || ok=0
    fi
    if [[ $ok == 0 ]]; then
        echo "FAIL: $what: want $want, exit $rc" >&2; sed 's/^/    /' "$T/log" >&2; fail=1
    else
        echo "ok: $what ($want)"
    fi
}
expect accept "default libmain.so, default boot"  default.so default.so 0
expect accept "Odin libmain.so, Odin boot"        odin.so    odin.so    1
expect refuse "default libmain.so packaged for Odin (marker odin)"  default.so odin.so 1 'layout'
expect refuse "Odin libmain.so packaged for default (marker default)" odin.so default.so 0 'layout'
expect refuse "libmain.so without a layout record" bare.so default.so 0 'layout'
expect refuse "LOAD segments at 0 and at the game base" low.so default.so 0 'game range'
expect refuse "libmain.so past the game range"   big.so default.so 0 'game range'
# what is checked is the staged copy that goes into the APK, not the link's output next to it (review F4)
expect refuse "staged Odin libmain.so, link output default" odin.so default.so 0 'layout' default.so
expect refuse "staged libmain.so past the game range, link output fits" big.so default.so 0 'game range' default.so
exit $fail

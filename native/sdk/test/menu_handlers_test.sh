#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
d=decomp/src/ghidra_fallback/ghidra_analyzed5_v4
# Two unrelated calls in the i386 area handler pass a function pointer as a word.
clang -m32 -O1 -std=gnu11 -fno-strict-aliasing -fwrapv -ftrivial-auto-var-init=zero -Idecomp/include \
    -Wno-error=int-conversion -c "$d/004/func_0044B758.c" -o "$tmp/area.o"
clang -m32 -O1 -std=gnu11 -fno-strict-aliasing -fwrapv -ftrivial-auto-var-init=zero -Idecomp/include \
    "$d"/002/func_{002BFF00,002BEEA8,002C0174}.c \
    "$d"/004/func_{0043D4F4,0044A108,0047E8C4,00485648,0044A798,004655F0,004778C8,00439040,00462E04}.c \
    "$tmp/area.o" native/compilefix/func_0043939C.c native/sdk/test/menu_handlers_test.c -lm -o "$tmp/test"
args=()
if [[ -f build/data/gamedata.o ]] && command -v objcopy >/dev/null; then
    grep -A1 '^DAT_00463060:' build/data/gamedata.s | grep -qi 'albw_ro + 0x124f8'
    objcopy --dump-section .albw_ro="$tmp/ro" build/data/gamedata.o "$tmp/copy.o"
    args+=("$tmp/ro")
fi
"$tmp/test" "${args[@]}"

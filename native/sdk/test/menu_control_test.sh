#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
flags=(-m"$1" -O2 -Wall -Wextra -Werror -fno-strict-aliasing)
clang++ "${flags[@]}" -c decomp/src/src/work8/lead/matched_1020/0048F4E4.cpp -o "$tmp/stick.o"
name=$(nm "$tmp/stick.o" | awk '/ T .*func_0048F4E4/{print $3}')
atan=$(nm "$tmp/stick.o" | awk '/ U .*func_004905E0/{print $2}')
objcopy --redefine-sym "$atan=func_004905E0" --redefine-sym "$name=func_0048F4E4" "$tmp/stick.o"
extra=()
if [[ $1 == 32 ]]; then
    d=decomp/src/ghidra_fallback/ghidra_analyzed5_v4
    clang++ -m32 -O1 -c decomp/src/src/work8/lead/matched_1020/0046A1D4_replace_donor_alias.cpp -o "$tmp/gate.o"
    objcopy --redefine-sym _ZN3Cls1fEi=switch_gate "$tmp/gate.o"
    extra=(-Idecomp/include -Wno-unused-parameter "$tmp/gate.o" "$d"/004/func_{00467900,0046776C}.c)
fi
clang "${flags[@]}" -std=gnu11 -no-pie native/sdk/{menu_control,hits}.c \
    native/sdk/test/menu_control_test.c "$tmp/stick.o" "${extra[@]}" -lm -o "$tmp/test"
"$tmp/test"

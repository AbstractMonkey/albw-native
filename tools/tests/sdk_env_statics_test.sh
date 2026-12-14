#!/usr/bin/env bash
# Save states write and restore the statics of the native/sdk objects (tools/gen_ssmap.py saves every .data /
# .bss input section that is not host side). An environment switch cached in one of them is therefore restored
# by a state load: a fresh process gets the saving process's switches, and a cached getenv() pointer points
# into the old process's environment (#126 review, finding 5).
#
# The switches #126 started caching in native/sdk/h3d.c and native/sdk/eft.c (they are read per draw / per
# frame, and getenv per draw cost about 1 % of the main thread on a phone) must be cached on the host side
# (render_env, native/render/render.c: the renderer's statics are not saved). This compiles the two objects and
# fails if either still carries a function-local cache of them.
#   usage: tools/tests/sdk_env_statics_test.sh [-m32|-m64] [extra clang flags, e.g. the SDL include path]
set -euo pipefail
cd "$(dirname "$0")/../.."
TMP=$(mktemp -d "${TMPDIR:-/tmp}/sdk_env_statics.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
bad=0
for f in h3d eft; do
    clang "$@" -std=gnu11 -O1 -fno-strict-aliasing -fms-extensions -Wno-unused-parameter -Inative/include \
        -c "native/sdk/$f.c" -o "$TMP/$f.o"
    # function-local statics are local symbols named <function>.<variable>. The symbols are listed first, on
    # their own: inside the condition a failing nm (missing, or an object it cannot read) would read as "no match"
    syms=$(nm "$TMP/$f.o")
    if grep -E ' [bBdD] .*\.(env_c_|env_v_|fog_off)(\.[0-9]+)?$| [bBdD] func_00565204\.want$' <<<"$syms"; then
        echo "native/sdk/$f.c: environment switches cached in save-stated statics (above); use render_env()" >&2
        bad=1
    fi
done
# a switch render_env serves (RENDER_ENV_LIST, native/render/render.h) is read through it everywhere in the saved
# modules: a second reader with its own static would come back from a save state and disagree with render_env
names=$(sed -n '/define RENDER_ENV_LIST/,/^typedef/p' native/render/render.h | grep -oE 'X\([A-Z0-9_]+\)' | sed -E 's/^X\((.*)\)$/\1/')
[[ -n $names ]] || { echo "sdk_env_statics: RENDER_ENV_LIST not found in native/render/render.h" >&2; exit 1; }
for n in $names; do
    if grep -nE "getenv[[:space:]]*\([[:space:]]*\"ALBW_$n\"" native/sdk/*.c; then
        echo "native/sdk: ALBW_$n is read with getenv (above); it is a render_env switch, use render_env(RENV_$n)" >&2
        bad=1
    fi
done
# ... and its answer is not kept in a static of the saved modules either (render_env is the cache): the lazy
# "if (x < 0) x = render_env(...)" form is the one the old getenv caches had (Codex round 3, finding 7)
if grep -nE 'if[[:space:]]*\([[:space:]]*[A-Za-z_0-9]+[[:space:]]*<[[:space:]]*0[[:space:]]*\)[^;]*=[^;=]*render_env[[:space:]]*\(' native/sdk/*.c; then
    echo "native/sdk: a render_env switch is cached in a save-stated static (above); call render_env() each time" >&2
    bad=1
fi
# the pattern itself: no getenv-caching macro in the saved modules
if grep -nE 'define +env_cached' native/sdk/*.c; then
    echo "native/sdk: env_cached() caches getenv in a save-stated static; use render_env()" >&2
    bad=1
fi
[[ $bad == 0 ]] && echo "sdk_env_statics: ok (native/sdk/h3d.o, eft.o hold no cached environment switch)"
exit $bad

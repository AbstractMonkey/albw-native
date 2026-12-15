#!/usr/bin/env bash
# Prove that the incremental-build caches change no output: the same build scenarios run with two
# versions of the build scripts (BASE: without the caches, NEW: with them), in the same directory one
# after the other (absolute paths end up in the binary: rpath, debug info), and every output compared
# byte for byte after every scenario. Prints a table of the wall times too.
#
#   tools/build_identity_check.sh [BASE_REF] [NEW_REF]        (default: origin/master and HEAD)
#
# The two refs must hold the same game sources (only build scripts may differ). Scenarios, in order,
# each on top of the previous one and applied identically to both trees:
#   clean      every build product removed (SDL3, the extracted ROM code and Windows downloads kept)
#   nochange   nothing changed
#   decomp     one decomp source changed (decomp/src: a function added to the first job's text)
#   native     one native source changed (a string in native/runtime/entry.c)
#   header     a widely included header changed (native/include/sead.h: 1200+ native includers)
#   jobs       decomp/jobs.json changed (the first job moved to the end: another link order)
#   compiler   build/compiler_id changed (build.sh then deletes every object and rebuilds)
# After each: ./build.sh, then windows/build_windows.sh (ALBW_IDENTITY_WINDOWS=0: Linux only).
# Compared: build/albw, .ssmap, .map, the generated stubs / boolret / thunks / x87 / data files, the
# decomp report, and the Windows package (build/win/albw*, build/windows-release/*; ALBW.exe with its PE
# TimeDateStamp and CheckSum zeroed if those alone differ).
#
# Environment: ALBW_IDENTITY_DIR (the build directory both runs use, default ~/albw-id), ALBW_IDENTITY_TEMPLATE
# (a built tree to start from instead of a fresh clone, e.g. /root/albw-template), ALBW_IDENTITY_WINDEPS
# (a build/win-deps to copy instead of downloading), ALBW_IDENTITY_SCENARIOS (a subset, in order),
# ALBW_IDENTITY_OUT (results, default ~/albw-id-results), ALBW_JOBS, ALBW_ROM (else build.sh's saved path).
set -uo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd)
BASE=${1:-origin/master}
NEW=${2:-HEAD}
P=${ALBW_IDENTITY_DIR:-$HOME/albw-id}
OUTD=${ALBW_IDENTITY_OUT:-$HOME/albw-id-results}
SCENARIOS=${ALBW_IDENTITY_SCENARIOS:-clean nochange decomp native header jobs compiler}
WIN=${ALBW_IDENTITY_WINDOWS:-1}
export ALBW_JOBS=${ALBW_JOBS:-6}
BASE_SHA=$(git -C "$SRC" rev-parse "$BASE") || exit 1
NEW_SHA=$(git -C "$SRC" rev-parse "$NEW") || exit 1
NOT_GAME=(':!tools' ':!build.sh' ':!windows/build_windows.sh' ':!AGENTS.md' ':!CLAUDE.md' ':!docs')
if [[ -n $(git -C "$SRC" diff --name-only "$BASE_SHA" "$NEW_SHA" -- . "${NOT_GAME[@]}") ]]; then
    echo "BASE and NEW differ outside the build scripts:"; git -C "$SRC" diff --stat "$BASE_SHA" "$NEW_SHA" -- . "${NOT_GAME[@]}"
    exit 2
fi
for d in "$P" "$P.base" "$P.new"; do [[ -e $d ]] && { echo "$d exists (remove it first)"; exit 2; }; done
mkdir -p "$OUTD"
LOG=$OUTD/log
: > "$OUTD/times.tsv"
say() { printf '%s %s\n' "$(date +%H:%M:%S)" "$*" | tee -a "$OUTD/summary.txt"; }

# ---------------------------------------------------------------- the two trees, both built at $P
make_tree() {   # make_tree VARIANT SHA: $P.VARIANT at SHA (from the template's build, or a clone)
    local v=$1 sha=$2
    if [[ -n ${ALBW_IDENTITY_TEMPLATE:-} ]]; then
        cp -a "$ALBW_IDENTITY_TEMPLATE" "$P"
        # the build records its own absolute path (SDL's pkg-config files, object lists)
        grep -rIl --exclude-dir=.git "$ALBW_IDENTITY_TEMPLATE" "$P/build" 2>/dev/null | xargs -r sed -i "s#$ALBW_IDENTITY_TEMPLATE#$P#g"
    else
        git clone -q "$SRC" "$P"
    fi
    git -C "$P" fetch -q "$SRC" "$sha" && git -C "$P" checkout -q --detach "$sha" || exit 1
    if [[ -n ${ALBW_IDENTITY_WINDEPS:-} && ! -d $P/build/win-deps ]]; then
        mkdir -p "$P/build" && cp -a "$ALBW_IDENTITY_WINDEPS" "$P/build/win-deps"
    fi
    mv "$P" "$P.$v"
}
use() { mv "$P.$1" "$P"; }
park() { mv "$P" "$P.$1"; }

# ---------------------------------------------------------------- scenarios (run inside $P)
apply() {
    case $1 in
        clean)
            # everything the build makes, but SDL3 (build/deps), the ROM's code, the Windows downloads
            find build -mindepth 1 -maxdepth 1 ! -name deps ! -name rom ! -name win-deps ! -name llvm_bin \
                ! -name compiler_id -exec rm -rf {} + ;;
        nochange) : ;;
        decomp)
            local f
            f=decomp/src/$(python3 -c "import json;print(json.load(open('decomp/jobs.json'))[0][0])")
            printf '\n/* tools/build_identity_check.sh */\nint albw_identity_check_decomp(int a) { return a * 1234 + 5; }\n' >> "$f" ;;
        native)
            sed -i 's/"The Legend of Zelda: A Link Between Worlds"/"The Legend of Zelda: A Link Between Worlds (identity check)"/' \
                native/runtime/entry.c
            grep -q "identity check" native/runtime/entry.c || { echo "native scenario: no edit"; exit 1; } ;;
        header)
            printf '\n/* tools/build_identity_check.sh */\n__attribute__((used)) static int albw_identity_check_header = 77;\n' \
                >> native/include/sead.h ;;
        jobs)
            python3 - <<'PY'
import json
j = json.load(open("decomp/jobs.json"))
j = j[1:] + j[:1]
open("decomp/jobs.json", "w").write(json.dumps(j))
PY
            ;;
        compiler) echo "tools/build_identity_check.sh: another compiler" > build/compiler_id ;;
        *) echo "unknown scenario $1"; exit 2 ;;
    esac
}

OUTS="albw albw.ssmap albw.map stubs.c boolret.s objs_bool.txt objs.txt thunks.s x87pop.s data/gamedata.s
      decomp/report.json native_syms.txt native_defs.txt native_overrides.txt addr_taken_pool.txt aliases.txt
      defined_syms.txt"
WOUTS="win/albw win/albw.ssmap win/albw.map stubs.c boolret.s objs_bool.txt thunks.s x87pop.s data/gamedata.s"
save() {        # save VARIANT SCENARIO KIND(linux|windows)
    local d=$OUTD/$1/$2/$3 f
    mkdir -p "$d"
    for f in $([[ $3 == linux ]] && echo "$OUTS" || echo "$WOUTS"); do
        [[ -f build/$f ]] && { mkdir -p "$d/$(dirname "$f")"; cp "build/$f" "$d/$f"; }
    done
    if [[ $3 == windows && -d build/windows-release ]]; then cp -a build/windows-release "$d/windows-release"; fi
}
run() {         # run VARIANT SCENARIO: build, time, save
    local v=$1 s=$2 t0 t1 rc load
    load=$(awk '{print $1}' /proc/loadavg)
    t0=$EPOCHREALTIME
    ./build.sh --no-deps > "$OUTD/$v.$s.build.log" 2>&1; rc=$?
    t1=$EPOCHREALTIME
    printf '%s\t%s\tlinux\t%s\t%.1f\t%s\n' "$s" "$v" "$rc" "$(echo "$t1 - $t0" | bc)" "$load" >> "$OUTD/times.tsv"
    [[ $rc == 0 ]] || { say "$v $s: build.sh FAILED (rc $rc, $OUTD/$v.$s.build.log)"; return 1; }
    save "$v" "$s" linux
    if [[ $WIN == 1 ]]; then
        load=$(awk '{print $1}' /proc/loadavg)
        t0=$EPOCHREALTIME
        bash windows/build_windows.sh > "$OUTD/$v.$s.windows.log" 2>&1; rc=$?
        t1=$EPOCHREALTIME
        printf '%s\t%s\twindows\t%s\t%.1f\t%s\n' "$s" "$v" "$rc" "$(echo "$t1 - $t0" | bc)" "$load" >> "$OUTD/times.tsv"
        [[ $rc == 0 ]] || { say "$v $s: build_windows.sh FAILED (rc $rc)"; return 1; }
        save "$v" "$s" windows
    fi
}
pe_norm() {     # a PE file with its TimeDateStamp and CheckSum zeroed (stdout)
    python3 - "$1" <<'PY'
import struct, sys
d = bytearray(open(sys.argv[1], "rb").read())
pe = struct.unpack_from("<I", d, 0x3C)[0]
d[pe + 8:pe + 12] = b"\0" * 4          # COFF TimeDateStamp
d[pe + 24 + 64:pe + 24 + 68] = b"\0" * 4   # optional header CheckSum
sys.stdout.buffer.write(bytes(d))
PY
}
compare() {     # compare SCENARIO: every saved file of base against new
    local s=$1 a=$OUTD/base/$1 b=$OUTD/new/$1 n=0 bad=0 f rel note=""
    while IFS= read -r -d '' f; do
        rel=${f#$a/}
        n=$((n + 1))
        if [[ ! -f $b/$rel ]]; then say "  $s: $rel only in base"; bad=$((bad + 1)); continue; fi
        if ! cmp -s "$f" "$b/$rel"; then
            if [[ $rel == */ALBW.exe ]] && cmp -s <(pe_norm "$f") <(pe_norm "$b/$rel"); then
                note=" (ALBW.exe: equal with the PE TimeDateStamp/CheckSum zeroed)"
                continue
            fi
            say "  $s: DIFFERS $rel"; bad=$((bad + 1))
        fi
    done < <(find "$a" -type f -print0 | sort -z)
    if [[ -d $b ]]; then
        while IFS= read -r -d '' f; do
            [[ -f $a/${f#$b/} ]] || { say "  $s: ${f#$b/} only in new"; bad=$((bad + 1)); }
        done < <(find "$b" -type f -print0 | sort -z)
    fi
    if (( bad == 0 && n > 0 )); then say "$s: IDENTICAL ($n files)$note"; else say "$s: $bad DIFFERENCES ($n files)"; fi
    return $(( bad != 0 ))
}

say "build identity check: base $BASE_SHA, new $NEW_SHA, at $P, scenarios: $SCENARIOS"
make_tree base "$BASE_SHA"
make_tree new "$NEW_SHA"
FAIL=0
for s in $SCENARIOS; do
    for v in base new; do
        use $v
        ( cd "$P" && apply $s && run $v $s ) || FAIL=1
        park $v
        [[ $FAIL == 0 ]] || break 2
    done
    compare $s || FAIL=1
done
say "times (s): scenario, variant, target, exit, wall, load average at start"
column -t "$OUTD/times.tsv" | tee -a "$OUTD/summary.txt"
say "trees kept: $P.base $P.new (remove when done)"
exit $FAIL

#!/usr/bin/env bash
# Smoke test of a shipped Linux AppImage (docs/specs/SPEC-release-flow.md 4.2): start it, unmodified, in
# the launch environments that broke v0.4.0 (GitHub #81 Wayland, #82 Steam overlay) plus Steam Deck Game
# Mode, under xvfb-run with Mesa's software renderer, and require the title screen at a given frame.
#
#   tools/smoke_release.sh <ALBW-native-vX.Y.Z-x86_64.AppImage> [--frame N] [--timeout S] [--only NAME,...]
#                          [--version X.Y.Z]   (the version the log must name; default: ./VERSION)
#
# Needs: xvfb-run, 32-bit Mesa GL/EGL, the ROM (ALBW_ROM or ~/.config/albw-port/rom_path), clang -m32
# (the overlay probe). Every run uses fresh HOME / XDG_* / ALBW_* folders: live saves and settings are
# never touched (AGENTS.md section 7). Writes build/release/smoke/<scenario>/ (log, shots, verdict).
# Exit status: 0 = every scenario passed, 1 = a scenario failed or was not exercised, 2 = usage / setup.
set -uo pipefail
cd "$(dirname "$0")/.."

AI="" FRAME=900 TIMEOUT=300 ONLY="x11,wayland-fallback,steam-overlay,gamescope" VER=""
PERF_RE='^perf: t=[0-9]+ n=[0-9]+ fps=[0-9.]+ p50='   # a perf: summary line (each run sets ALBW_PERF_INTERVAL=1)
while [[ $# -gt 0 ]]; do
    case $1 in
        --frame) FRAME=$2; shift 2 ;;
        --timeout) TIMEOUT=$2; shift 2 ;;
        --only) ONLY=$2; shift 2 ;;
        --version) VER=$2; shift 2 ;;
        -h|--help) sed -n 2,12p "$0"; exit 0 ;;
        *) AI=$1; shift ;;
    esac
done
[[ -n $AI && -f $AI ]] || { echo "usage: tools/smoke_release.sh <AppImage> [--frame N] [--timeout S] [--only a,b]"; exit 2; }
AI=$(realpath "$AI")
ROM=${ALBW_ROM:-$(cat "$HOME/.config/albw-port/rom_path" 2>/dev/null || true)}
[[ -f $ROM ]] || { echo "smoke: no ROM (set ALBW_ROM or ~/.config/albw-port/rom_path)"; exit 2; }
command -v xvfb-run >/dev/null || { echo "smoke: xvfb-run missing (apt install xvfb xauth)"; exit 2; }
[[ -n $VER ]] || VER=$(cat VERSION)

OUT=build/release/smoke
rm -rf "$OUT" && mkdir -p "$OUT"
OUT=$(realpath "$OUT")
WORK=$(mktemp -d /tmp/albw-smoke.XXXXXX)
CUR_PG=""   # the running scenario's process group (setsid): stopped on any exit, including Ctrl-C / TERM
stop_pg() {
    [[ -n $CUR_PG ]] || return 0
    kill -TERM -- "-$CUR_PG" 2>/dev/null; sleep 2; kill -KILL -- "-$CUR_PG" 2>/dev/null; wait "$CUR_PG" 2>/dev/null
    CUR_PG=""
}
trap 'stop_pg; rm -rf "$WORK"' EXIT
trap 'exit 130' INT TERM

# a private byte-for-byte copy: no <AppImage>.home / .config sidecars and no sibling albw-data folder
# (native/runtime/entry.c portable mode) can redirect the run into a player's real folders
mkdir -p "$WORK/bin" && cp "$AI" "$WORK/bin/" && AI=$WORK/bin/$(basename "$AI") && chmod +x "$AI"

# the #82 probe, as a 32-bit preload (the game is i386)
PROBE=$WORK/gl_probe32.so
clang -m32 -std=gnu11 -O1 -fPIC -shared native/platform/test/gl_interpose_probe.c -ldl -o "$PROBE" \
    || { echo "smoke: cannot build the 32-bit overlay probe"; exit 2; }

# distinct colours in a 1-in-97 pixel sample of a PPM (v0.5.0's title screen: 958)
colours() {
    python3 - "$1" <<'EOF'
import sys
d = open(sys.argv[1], 'rb').read()
parts = d.split(b'\n', 3)
try:
    w, h = map(int, parts[1].split())
    p = parts[3]
    ok = parts[0] == b'P6' and len(p) == w * h * 3
except (IndexError, ValueError):
    ok = False
print(len({p[i:i + 3] for i in range(0, len(p) - 2, 3 * 97)}) if ok else 0)   # 0: truncated / not a P6
EOF
}
# PPM -> PNG beside it (for people reading the report)
topng() {
    python3 - "$@" <<'EOF'
import struct, sys, zlib
for src in sys.argv[1:]:
    d = open(src, 'rb').read()
    _, wh, _, px = d.split(b'\n', 3)
    w, h = map(int, wh.split())
    raw = b''.join(b'\0' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    open(src[:-4] + '.png', 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                                     + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
EOF
}

# <name> <extra env assignments...>: one launch; prints the verdict, returns 0 on pass
scenario() {
    local name=$1; shift
    local S=$WORK/$name R=$OUT/$name
    mkdir -p "$S"/{home,cfg,data,state,cache,run,save,states,shots} "$R"
    chmod 700 "$S/run"
    local log=$S/state/albw-port/last-run.log   # AppRun: ${XDG_STATE_HOME}/albw-port/last-run.log
    local start=$SECONDS
    # a refusing Wayland socket for wayland-fallback: bound, never listening
    if [[ $name == wayland-fallback ]]; then
        python3 -c 'import socket,sys; s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1])' "$S/run/albw-smoke-wl"
    fi
    setsid env -i PATH=/usr/bin:/bin HOME="$S/home" USER=smoke XDG_CONFIG_HOME="$S/cfg" XDG_DATA_HOME="$S/data" \
        XDG_STATE_HOME="$S/state" XDG_CACHE_HOME="$S/cache" XDG_RUNTIME_DIR="$S/run" \
        ALBW_ROM="$ROM" ALBW_SAVE_DIR="$S/save" ALBW_STATE_DIR="$S/states" ALBW_LAYOUT_CFG="$S/cfg/layout.cfg" \
        ALBW_PROGRAM_CACHE="$S/cache/prog" ALBW_PROGRAM_BIN="$S/cache/progbin" ALBW_TEXTURE_PACK="$S/none" \
        ALBW_SHOT="$FRAME" ALBW_SHOT_DIR="$S/shots" ALBW_NO_UPDATE_CHECK=1 ALBW_NO_POPUP=1 ALBW_AUDIO=0 \
        ALBW_PERF_INTERVAL=1 LIBGL_ALWAYS_SOFTWARE=1 APPIMAGE_EXTRACT_AND_RUN=1 "$@" \
        xvfb-run -a -s "-screen 0 1280x960x24" "$AI" --rom "$ROM" > "$S/stdout.txt" 2>&1 &
    local pid=$! shot=$S/shots/shot_${FRAME}_bottom.ppm
    CUR_PG=$pid
    # the screenshot and the first perf: summary (a 1 s window: a low --frame cannot end the run before it)
    while kill -0 "$pid" 2>/dev/null; do
        [[ -s $shot ]] && grep -Eq "$PERF_RE" "$log" 2>/dev/null && { sleep 2; break; }
        (( SECONDS - start > TIMEOUT )) && break
        sleep 2
    done
    stop_pg
    local secs=$((SECONDS - start))
    cp -f "$log" "$R/last-run.log" 2>/dev/null; cp -f "$S/stdout.txt" "$R/" 2>/dev/null
    cp -f "$S"/shots/*.ppm "$R/" 2>/dev/null && topng "$R"/*.ppm

    local why=() n
    [[ -s $S/shots/shot_${FRAME}_top.ppm && -s $shot ]] || why+=("no screenshots at frame $FRAME within ${TIMEOUT}s")
    if [[ -s $S/shots/shot_${FRAME}_top.ppm ]]; then
        n=$(colours "$S/shots/shot_${FRAME}_top.ppm"); (( n >= 100 )) || why+=("top screen nearly blank ($n colours)")
    fi
    [[ -f $log ]] || why+=("no last-run.log")
    grep -q "ALBW native $VER " "$log" 2>/dev/null || why+=("log does not name ALBW native $VER")
    grep -q "OpenGL renderer ready" "$log" 2>/dev/null || why+=("renderer never ready")
    # the perf metrics summary (SPEC-perf-metrics D11): its first window always prints, so a release without
    # one has a broken frame loop. Periodic lines only: this run is killed, so there is no "perf: total"
    grep -Eq "$PERF_RE" "$log" 2>/dev/null || why+=("no perf: summary line")
    local bad
    bad=$(grep -E -m1 "stub .*called|runtime_fatal|Segmentation|SIGSEGV|SIGABRT|Aborted|INTERPOSED" "$log" 2>/dev/null)
    [[ -z $bad ]] || why+=("log: $bad")
    case $name in
        wayland-fallback)
            # exercised when AppRun chose Wayland at all (v0.4.0 chose plain "wayland": no fallback, #81)
            grep -q "SDL_VIDEO_DRIVER=wayland" "$log" 2>/dev/null \
                || why+=("not exercised: AppRun did not choose Wayland (32-bit libxkbcommon / libEGL missing?)")
            grep -q "SDL_VIDEO_DRIVER=wayland,x11" "$log" 2>/dev/null \
                || why+=("AppRun chose Wayland without the X11 fallback") ;;
        steam-overlay)
            # as run_host_tests.sh linux_launch: resolved to libGL AND the call returned (a probe error or an
            # unresolved symbol proves nothing)
            grep -q "probe: verdict: clean" "$log" 2>/dev/null || why+=("not exercised: no clean probe verdict")
            grep -q "probe: calling it: returned normally" "$log" 2>/dev/null \
                || why+=("not exercised: the probe's glGetString call did not return normally") ;;
        gamescope)
            grep -q "game mode=1" "$log" 2>/dev/null || why+=("not exercised: AppRun did not detect game mode")
            grep -q "SDL_VIDEO_DRIVER=x11 " "$log" 2>/dev/null || why+=("game mode did not pick x11")
            grep -q "^probe:" "$log" 2>/dev/null && why+=("LD_PRELOAD kept in game mode (the probe ran)") ;;
    esac
    if [[ ${#why[@]} == 0 ]]; then
        echo "PASS $name (${secs}s, top screen ${n:-?} colours)" | tee "$R/verdict.txt"; return 0
    fi
    { echo "FAIL $name (${secs}s)"; printf '  - %s\n' "${why[@]}"; } | tee "$R/verdict.txt"; return 1
}

declare -A ENV=(
    [x11]=""
    [wayland-fallback]="WAYLAND_DISPLAY=albw-smoke-wl"
    [steam-overlay]="LD_PRELOAD=$PROBE ALBW_PROBE_LOADGL=1 ALBW_PROBE_CALL=1"
    [gamescope]="GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 LD_PRELOAD=$PROBE ALBW_PROBE_LOADGL=1 ALBW_PROBE_CALL=1"
)
echo "smoke: $(basename "$AI") (v$VER), frame $FRAME, timeout ${TIMEOUT}s, llvmpipe under xvfb"
fails=0
IFS=, read -ra names <<< "$ONLY"
for s in "${names[@]}"; do
    [[ -v ENV[$s] ]] || { echo "smoke: unknown scenario $s"; exit 2; }
    # shellcheck disable=SC2086  # word splitting of the assignments is intended
    scenario "$s" ${ENV[$s]} || fails=$((fails + 1))
done
echo "smoke: ${#names[@]} scenario(s), $fails failed; report in $OUT"
[[ $fails == 0 ]]

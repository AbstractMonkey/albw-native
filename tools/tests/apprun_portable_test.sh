#!/usr/bin/env bash
# The launchers' portable mode: packaging/appimage/AppRun and the armhf bundle's albw.sh (tools/make_armhf_bundle.sh),
# each in its ALBW_DATA_PATHS block. With ALBW_DATA_DIR, or a folder named albw-data next to the program
# (runtime/entry.c albw_portable_dirs: next to the AppImage file, $APPIMAGE; next to the bundle's albw, $D, which
# the bundle passes as ALBW_EXE; albw-update.sh upd_cfg_dir), the remembered ROM path (CFG) and the log folder (LOGDIR:
# last-run.log, report.txt, bug reports) are inside it, so portable mode writes nothing outside the folder. Each case
# runs in a child with its own environment (env -i).
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
home="$T/home" game="$T/Zo\xc3\xab"
game=$(printf '%b' "$game")
mkdir -p "$home" "$game"

# $1 = name, $2 = the launcher's text: the block, and the rest naming no other place for CFG / LOGDIR
check_launcher() {
    local name=$1 text=$2 rest
    sed -n '/^# ALBW_DATA_PATHS_BEGIN/,/^# ALBW_DATA_PATHS_END/p' <<<"$text" > "$T/$name.block.sh"
    grep -q 'CFG=' "$T/$name.block.sh" && grep -q 'LOGDIR=' "$T/$name.block.sh" \
        || { echo "apprun_portable_test: $name: the ALBW_DATA_PATHS block (CFG, LOGDIR) not found" >&2; exit 1; }
    rest=$(sed '/^# ALBW_DATA_PATHS_BEGIN/,/^# ALBW_DATA_PATHS_END/d' <<<"$text")
    if grep -qE '(^|[^_A-Z])(CFG|LOGDIR)=' <<<"$rest"; then
        echo "apprun_portable_test: $name sets CFG or LOGDIR outside the ALBW_DATA_PATHS block" >&2; exit 1
    fi
    grep -qF '> "$CFG/rom_path"' <<<"$rest" && grep -qF 'mkdir -p "$LOGDIR"' <<<"$rest" \
        || { echo "apprun_portable_test: $name no longer writes rom_path to \$CFG / the log to \$LOGDIR" >&2; exit 1; }
}
# $1 = launcher, $2 = what, $3 = want, then the environment
expect() {
    local name=$1 what=$2 want=$3 got
    shift 3
    got=$(env -i PATH="$PATH" HOME="$home" "$@" bash -c 'source "$0"; printf "%s|%s" "$CFG" "$LOGDIR"' "$T/$name.block.sh")
    [[ $got == "$want" ]] || { echo "apprun_portable_test: $name: $what: got '$got', expected '$want'" >&2; fails=$((fails + 1)); }
}

check_launcher AppRun "$(cat packaging/appimage/AppRun)"
bundle=$(sed -n "/^cat > \"\$OUT\/albw.sh\" <<'EOF'\$/,/^EOF\$/p" tools/make_armhf_bundle.sh)
grep -qF 'export ALBW_EXE="$D/albw"' <<<"$bundle" \
    || { echo "apprun_portable_test: the armhf bundle's albw.sh (with ALBW_EXE=\$D/albw) not found" >&2; exit 1; }
check_launcher bundle "$bundle"

# where the program is: AppRun knows it from APPIMAGE, the bundle's albw.sh from its own folder D
for name in AppRun bundle; do
    if [[ $name == AppRun ]]; then at=(APPIMAGE="$game/ALBW.AppImage"); else at=(D="$game"); fi
    rm -rf "$game/albw-data"
    # installed: the user's folders
    expect $name "no albw-data" "$home/.config/albw-port|$home/.local/state/albw-port" "${at[@]}"
    expect $name "XDG folders" "$T/c/albw-port|$T/s/albw-port" "${at[@]}" XDG_CONFIG_HOME="$T/c" XDG_STATE_HOME="$T/s"
    # ALBW_DATA_DIR wins
    expect $name "ALBW_DATA_DIR" "$T/d/config/albw-port|$T/d/state/albw-port" "${at[@]}" ALBW_DATA_DIR="$T/d" XDG_CONFIG_HOME="$T/c"
    # an albw-data folder next to the program
    mkdir "$game/albw-data"
    expect $name "albw-data folder" "$game/albw-data/config/albw-port|$game/albw-data/state/albw-port" "${at[@]}"
    expect $name "albw-data folder, XDG folders set" "$game/albw-data/config/albw-port|$game/albw-data/state/albw-port" \
        "${at[@]}" XDG_CONFIG_HOME="$T/c" XDG_STATE_HOME="$T/s"
    expect $name "ALBW_DATA_DIR over the albw-data folder" "$T/d/config/albw-port|$T/d/state/albw-port" "${at[@]}" ALBW_DATA_DIR="$T/d"
done
# AppRun without APPIMAGE (run by hand): no albw-data lookup
expect AppRun "no APPIMAGE" "$home/.config/albw-port|$home/.local/state/albw-port"
[[ $fails == 0 ]] || exit 1
echo "  launcher portable mode (AppRun, armhf bundle): 13 cases ok"

#!/usr/bin/env bash
# Release candidate from a clean master (docs/specs/SPEC-release-flow.md 4.1): preflight, build with the
# pinned LLVM, host tests, the release AppImage and the Windows zip, package checks, the AppImage smoke
# test, SHA256SUMS. Stops at the first failure. Uploading, release notes and publishing are not done here
# (.claude/skills/release/SKILL.md).
#
#   tools/release.sh <X.Y.Z> [--skip-build] [--frame N]
#
# Run in the Linux / WSL release checkout (AGENTS.md section 7), after the version-bump PR is merged.
# Output: build/release/v<X.Y.Z>/ with ALBW-native-v<X.Y.Z>-x86_64.AppImage,
# ALBW-windows-v<X.Y.Z>-experimental.zip, SHA256SUMS and smoke/ (the smoke report).
set -euo pipefail
cd "$(dirname "$0")/.."

VER="" SKIP_BUILD=0 FRAME=900
while [[ $# -gt 0 ]]; do
    case $1 in
        --skip-build) SKIP_BUILD=1; shift ;;
        --frame) FRAME=$2; shift 2 ;;
        -h|--help) sed -n 2,11p "$0"; exit 0 ;;
        *) VER=$1; shift ;;
    esac
done
[[ $VER =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "usage: tools/release.sh <X.Y.Z> [--skip-build] [--frame N]"; exit 2; }
step() { printf '\n==== %s\n' "$*"; }
die() { echo "release: $*" >&2; exit 1; }

step "preflight"
git fetch -q origin
# untracked files count: tools/link.sh compiles e.g. native/runtime/*.c from disk, so a stray experiment would ship
dirty=$(git status --porcelain)
[[ -z $dirty ]] || die "the checkout is not clean (changed or untracked files would ship): $(head -5 <<<"$dirty" | tr '\n' ' ')"
[[ $(git rev-parse HEAD) == "$(git rev-parse origin/master)" ]] \
    || die "HEAD $(git rev-parse --short HEAD) is not origin/master $(git rev-parse --short origin/master) (merge the bump PR, then git reset --hard origin/master)"
[[ $(cat VERSION) == "$VER" ]] || die "VERSION is $(cat VERSION), not $VER (the version-bump PR comes first)"
PIN=$(tr -dc 0-9 < tools/llvm_version)
# Debian/Ubuntu keep each version in /usr/lib/llvm-N; other distributions (Arch, Fedora) have one clang in PATH
if [[ -x /usr/lib/llvm-$PIN/bin/clang ]]; then
    LLVM_DIR=/usr/lib/llvm-$PIN/bin
elif [[ $(clang --version 2>/dev/null | sed -nE 's/.*clang version ([0-9]+).*/\1/p' | head -1) == "$PIN" ]]; then
    LLVM_DIR=""
else
    die "pinned clang $PIN missing (apt.llvm.org: clang-$PIN lld-$PIN llvm-$PIN; or clang $PIN as the system clang)"
fi
CT=${ALBW_CONTAINER:-$(command -v podman || command -v docker || true)}
[[ -n $CT ]] && "$CT" info >/dev/null 2>&1 || die "no working podman/docker (apt install podman; or ALBW_CONTAINER=<path>)"
ROM=${ALBW_ROM:-$(cat "$HOME/.config/albw-port/rom_path" 2>/dev/null || true)}
[[ -f $ROM ]] || die "no ROM (ALBW_ROM or ~/.config/albw-port/rom_path)"
for t in xvfb-run unzip sha256sum python3; do command -v $t >/dev/null || die "missing $t"; done
echo "v$VER at $(git rev-parse --short HEAD), clang $PIN, container $(basename "$CT"), ROM ok"

if [[ -n $LLVM_DIR ]]; then export ALBW_LLVM=$PIN PATH=$LLVM_DIR:$PATH; fi
if [[ $SKIP_BUILD == 0 ]]; then
    step "build (clang $PIN)"
    ./build.sh --no-deps "$ROM"
fi
[[ -x build/albw ]] || die "no build/albw"

step "host tests"
bash tools/run_host_tests.sh 2>&1 | tee build/release-host-tests.log
grep -q "host tests summary: .* 0 failed" build/release-host-tests.log || die "host tests failed (build/release-host-tests.log)"

step "release AppImage (container)"
tools/make_release_appimage.sh
step "Windows zip"
bash windows/build_windows.sh

OUT=build/release/v$VER
rm -rf "$OUT" && mkdir -p "$OUT"
AI=$OUT/ALBW-native-v$VER-x86_64.AppImage ZIP=$OUT/ALBW-windows-v$VER-experimental.zip
cp build/release/ALBW-native-v$VER-x86_64.AppImage "$AI"
cp build/ALBW-windows.zip "$ZIP"

step "package checks"
zv=$(unzip -p "$ZIP" '*VERSION' | head -1 | tr -d '\r')
[[ $zv == "$VER" ]] || die "the zip's VERSION is '$zv'"
tmp=$(mktemp -d); ( cd "$tmp" && "$OLDPWD/$AI" --appimage-extract VERSION >/dev/null 2>&1 ) || true
av=$(cat "$tmp/squashfs-root/VERSION" 2>/dev/null || true); rm -rf "$tmp"
[[ $av == "$VER" ]] || die "the AppImage's VERSION is '$av'"
echo "VERSION $VER in both packages"

step "smoke test (AppImage)"
tools/smoke_release.sh "$AI" --frame "$FRAME" --version "$VER" || die "smoke test failed (build/release/smoke)"
mv build/release/smoke "$OUT/smoke"

step "SHA256SUMS"
( cd "$OUT" && sha256sum "$(basename "$AI")" "$(basename "$ZIP")" | tee SHA256SUMS )
git rev-parse HEAD > "$OUT/CANDIDATE_SHA"   # the tag must point here (release skill step 6)
echo "candidate: v$VER = $(cat "$OUT/CANDIDATE_SHA")"
step "done: $OUT"
echo "Next (Windows side, release skill): smoke-test the zip with tools/smoke_release_windows.ps1, upload to a draft release."

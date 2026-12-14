---
name: release
description: Cut an ALBW-native release (vX.Y.Z) from master - version-bump PR, release notes from PR descriptions, tools/release.sh build + smoke test in WSL, Windows smoke test, draft release, then publish and issue replies after Sean's go-ahead. Use when asked to prepare, build, or publish a release.
---

# Release runbook

Design and reasons: [docs/specs/SPEC-release-flow.md](../../../docs/specs/SPEC-release-flow.md).
**Never publish, tag, or post issue replies without Sean's explicit go-ahead in this conversation.**
Everything before that is private: branches, a PR, a **draft** release.

## 0. Preflight (Windows side)
- `gh auth status` must show AbstractMonkey logged in. If the token is invalid, follow the memory note on gh auth: new PAT via `request_secret` (delivery file), then `gh auth login --with-token --insecure-storage`. Never use the browser flow; its page loads blank on this machine.
- Sync: `git switch master && git pull --ff-only`. The last tag: `git describe --tags --abbrev=0`.

## 1. Release notes (PR descriptions only)
1. `python tools/pr_dump.py -o <scratchpad>/prs.json`. This covers every PR merged since the last tag: bodies, comments and reviews.
2. One subagent writes the notes from **that file only**. Sean asked for Fable 5.2 at medium effort for v0.5.0. Model it on the previous release body (`gh release view <last tag> --json body`). Required:
   - the Downloads block;
   - **breaking changes first**, in plain words (save-state compatibility especially);
   - then the user-facing highlights;
   - a teaser for unshipped work, only if honestly framed;
   - a 2-line "Under the hood" section.
3. Check every claim against the dump yourself (grep it) before using the notes.

## 2. Version-bump PR (docs only)
- Branch `release/vX.Y.Z`, changing:
  - `VERSION`;
  - `STATUS.md`: the header date and release, a new Releases row, and the open issues / next steps the release fixed;
  - `native/BOOT_LOG.md`: the next entry number, "vX.Y.Z bundle (PRs ...)".
- Commit subject like `vX.Y.Z (PRs #a-#b: ...)`. Open the PR against `spacestate1/albw-native` master.
- Cross-family review: `codex-review` skill with `-Effort medium` (a docs-only diff). Include the draft notes and the dump in `-Scope`, so it checks the notes' facts too.
- Rule on every finding, fix the confirmed ones, and post the merge basis on the PR: author and reviewer model families, plus the findings table. Merge (squash) after CI.
- Fast-forward the private fork: `git push https://github.com/AbstractMonkey/albw-native-dev.git master:master` (never force).

## 3. Build + Linux smoke test (WSL)
```
wsl -d mac-recomp -u root -- bash -lc 'cd /root/albw-release && git fetch -q origin && git reset -q --hard origin/master && tools/release.sh X.Y.Z'
```
This takes ~15-20 min; run it in the background and wait on it.
- `release.sh` does the preflight (clean origin/master, `VERSION`, pinned clang from `tools/llvm_version`, podman, ROM, xvfb), then the build, host tests, the release AppImage (podman container) and the Windows zip.
- It then checks `VERSION` in both packages, runs `tools/smoke_release.sh` (the x11, #81 wayland-fallback, #82 steam-overlay and gamescope scenarios) and writes `SHA256SUMS`.
- Output: `build/release/vX.Y.Z/`. Any failure stops it with its log. Fix the cause in a PR; don't work around it.

## 4. Windows smoke test (real GPU)
- First check that no ALBW is running (`Get-Process ALBW*`); never close Sean's game yourself, ask.
- Copy the zip from WSL, then run:
  `pwsh -NoProfile -File tools/smoke_release_windows.ps1 -Zip <ALBW-windows-vX.Y.Z-experimental.zip>`.

## 5. Draft release
```
gh release create vX.Y.Z -R spacestate1/albw-native --draft --target "$(cat CANDIDATE_SHA)" --title vX.Y.Z --notes-file notes.md
gh release upload vX.Y.Z -R spacestate1/albw-native ALBW-native-vX.Y.Z-x86_64.AppImage ALBW-windows-vX.Y.Z-experimental.zip SHA256SUMS
```
`--target` needs the full SHA (`CANDIDATE_SHA` from `release.sh`); a short one is rejected. Stop here and report to Sean: the assets, checksums, the smoke verdicts (Linux scenarios plus Windows), and the draft issue replies.

## 6. After Sean says go
1. The tag first, at the smoke-tested candidate (`build/release/vX.Y.Z/CANDIDATE_SHA`), **before** anything is public.
   - `git ls-remote --tags origin vX.Y.Z` must print nothing, or print exactly that SHA. Any other SHA: stop and tell Sean.
   - If it's absent, create it: `gh api repos/spacestate1/albw-native/git/refs -f ref=refs/tags/vX.Y.Z -f sha=<SHA>`.
   - Then publish: `gh release edit vX.Y.Z --draft=false --latest --tag vX.Y.Z --verify-tag`.
   - Finally check that `releases/latest` is vX.Y.Z.
2. Issue replies, one per issue, as AbstractMonkey:
   - the closed issues the release fixed;
   - open issues it fixed (reply, then close as completed, inviting a reopen);
   - progress notes on long-running requests.
   - Find them from the PRs' `Closes/Fixes #N` and by searching open issues for the fixed symptoms.
   - Say "out now in vX.Y.Z" with the release link, and repeat any breaking-change warning.
   - Don't promise version numbers for unreleased fixes; say "next release".

## Environment notes (cost time on v0.5.0)
- **WSL from the Windows shells:** Git Bash mangles `/mnt/...` and `/tmp/...` arguments, so put multi-line work in a script file. Run it as `MSYS_NO_PATHCONV=1 wsl -d mac-recomp -u root -- bash /mnt/c/.../script.sh`. Strip `\r` from anything copied out of the Windows checkout.
- **Host tests:** run them in WSL only. Git Bash on Windows lacks the 32-bit toolchain, so every suite fails there.
- **Containers:** podman is installed in `mac-recomp`. Docker Desktop has no WSL integration for that distro, so don't use it.
- **Release checkout:** `/root/albw-release` (keeps the SDL3 deps and the decomp object cache). Other checkouts are temporary; prune them after their PR merges, bundling any unpushed commits first.
  Before deleting one, find the checkouts that link into it: `find /root -maxdepth 3 -lname '*<name>*'`. Build caches (`build/deps`, `win-deps`, `rom`, `llvm_bin`) are often symlinks into another checkout. Pruning `albw-work` on 2026-12-11 left `/root/albw-release` and `/root/albw-onescreen` with dangling links.

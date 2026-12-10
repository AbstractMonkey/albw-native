## Summary

<!-- What changes and why. Link the issue / BOOT_LOG entry / spec section. -->

## Risk

<!-- Tick what this PR touches; write "none" otherwise. AGENTS.md has the procedure for each. -->
- [ ] Decomp snapshot (`decomp/jobs.json`, `decomp/src/`) or gate tooling (`tools/build_decomp.py`, `tools/matched_abi.py`, livein data)
- [ ] Game-to-host data paths: `GameFS`, save paths, host config (AGENTS.md §1)
- [ ] Same-build save / load still works (same process and fresh process); cross-build states are best-effort and may be refused (AGENTS.md §2)
- [ ] Linux GL exports / AppImage, Windows loader / imports (AGENTS.md §3, §5)
- [ ] Rumble or controller paths (AGENTS.md §4: no smoke reaches them without a controller)
- [ ] Smoke routes (`tools/replays/`): each changed scenario says why in its header

## Tests

Host CI (GitHub Actions) runs only ROM-free checks: `bash tools/run_host_tests.sh` and the MinGW
compile of `windows/loader.c` (plus `matched_abi.py --snapshot` once spec Wave 0 lands). Anything
needing a ROM or a full link is yours to run.

Tested commit: `<sha>` on `<Linux / WSL / Windows / ARM>`

- [ ] `bash tools/run_host_tests.sh`: `N passed, 0 failed`
- [ ] `git diff --check <base>...HEAD` clean; no CR bytes in touched text files
- [ ] Snapshot or native change: `python3 tools/build_decomp.py --snapshot decomp` + `tools/link.sh` (+ `bash windows/build_windows.sh` when Windows-relevant)
- [ ] Gameplay-affecting change: the `tools/replays/` smoke routes on `build/albw` and `ALBW.exe` (spec 4.2, once Wave 0 lands; until then, the routes you ran). List them. Until `ALBW_SMOKE_EXIT` exists a failed route still exits `0`: read stderr for `route: FAILED`, a crash or a sanitizer report
- [ ] `native/` change: `ALBW_SANITIZE=1 tools/link.sh` and the same routes on `build/albw-san`
- [ ] Not run, and why:

Isolate every local game run (AGENTS.md §7): temp directories for `HOME`, `XDG_*`, `ALBW_DATA_DIR`,
`ALBW_STATE_DIR`, `ALBW_SAVE_DIR`, `ALBW_LAYOUT_CFG`, `ALBW_PROGRAM_CACHE`, `ALBW_PROGRAM_BIN` and `ALBW_SHOT_DIR`;
an explicit `ALBW_ROM`; `ALBW_ROMFS_DIR`, `ALBW_INPUT_CFG` and `ALBW_TEXTURE_PACK` unset; one game
instance at a time (on Windows, check `Get-Process -Name 'ALBW*'` is empty first). Your own saves
and config stay untouched.

## Snapshot promotions only

See `docs/specs/SPEC-matched-coverage-scaling.md` Section 5 for the full gate list.

- [ ] Why: the bug traced to the Ghidra text, or the refresh this belongs to (spec D6)
- [ ] Targets a `release/v0.N` staging branch, not a patch release (cross-build save states may be refused); a patch may only demote
- [ ] Counts: promoted / demoted / overridden by `native/`; effective-link coverage (distinct addresses) before and after
- [ ] `matched_abi.py`, `proto_mismatch_scan.py` and (Wave 1+) link-binding gates: flags and allow-list additions, each with a reason
- [ ] (Wave 1+) 64-bit snapshot build compiles; every `ghidra_alt` address still covered

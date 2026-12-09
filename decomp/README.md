# Decompiled game sources (snapshot)

These sources come from **[albw-decomp-ai](https://github.com/7akeem0/albw-decomp-ai)** by
[7akeem0](https://github.com/7akeem0) and contributors (matched C/C++ functions, the EU <-> USA
function address map, shared headers), plus Ghidra decompiler output for functions not matched
yet. They are stored here as this port converts and compiles them, so the repository builds on its
own (`tools/export_snapshot.py` writes this folder, `tools/build_decomp.py --snapshot decomp`
compiles it).

Upstream is MIT licensed (`Copyright (c) 2026 albw-decomp-ai contributors`, commit `74ea4a6a`), with
an Acknowledgements section (`cb02f2b5`) and credits for the matches contributed by the Zamanax and
mmaupas forks (`2fd61a92`). The port's own MIT license does not cover these files.

## What the snapshot holds

A gated mix of two upstream commits, not a plain copy of either: of the 26,219 objects in
`jobs.json`, 17,697 are Ghidra versions (`src/ghidra_fallback/`) and 8,522 are matched sources,
1,859 of them taken from upstream `10a229df` (2026-11-29) and 6,663 kept from the previous snapshot,
upstream `9b615ded`.

An upstream `10a229df` change was taken only when it passed the port's gates: a single-file
`honest` match (not an `asm_semantic` one) replaces the previous source of its function, or the
function's Ghidra version, when it compiles for 32-bit x86 with no unresolvable or unlinkable name,
binds its function, passes `tools/matched_abi.py` (argument and ABI checks against the Ghidra
callers), `tools/pmf_call_fix.py` and `tools/tests/stack_arg_hazard.py`, adds no tripwire stub,
keeps no game global in private native storage, defines no other global function that has an
object of its own, and is not shadowed by an earlier decomp object. `native/` strong definitions
continue to override weak matched symbols (`func_<ADDR>`) or `returns_this` (`func_<ADDR>__impl`)
thunks: of the 1,859 accepted `10a229df` matches, 1,775 are selected in the final 32-bit link and
84 (77 weak `func_<ADDR>` and 7 `returns_this` `__impl` definitions, including 26 in
`native/compilefix/` and 9 in `native/game/`) are overridden by `native/`, just as 163 of the
6,663 kept `9b615ded` matches are. 1,859 of 3,474 candidates passed (892 newer paths of a matched
function, 10 `hack` matches made `honest`, 957 functions that were Ghidra versions); every other
function keeps its previous source. These gates are compile-, link- and calling-convention checks:
they do not prove a match behaves like the game, and no snapshot function was run against the
original.

Also from `10a229df`:

- the 15 switch-case fragments upstream removed from its function table (`shared/not_starts.txt`)
  are never built and are never relocated as function pointers (`tools/not_functions.py`); 14 of
  them (plus the Ghidra versions of `0034F96C` and `004FA174`, overridden in `native/compilefix/`,
  which only referenced two of the fragments) are dropped from `jobs.json`, while `005158F4` was
  already absent;
- of the 12 matches upstream withdrew, `003AB344` and `00459F54` are dropped (native overrides in
  `native/compilefix/`); the other 10 keep their previous matched source until a Ghidra version of
  them can be converted;
- `eu_usa_map.json` is kept as it was: upstream no longer publishes the map.

## 64-bit layout (`ghidra_alt/`, GitHub #64)

`ghidra_alt/<ADDR>.c` (`tools/export_snapshot.py --ghidra-alt`): Ghidra versions, already
converted for x86-64 (`tools/ptr32.py`), of matched functions that are layout-critical on 64-bit
(pointer-sized words in game memory). `tools/build_decomp.py --snapshot decomp --arch x86_64`
compiles them instead of the matched source; the 32-bit build never reads them.

Only functions whose Ghidra version the previous snapshot had are bundled: 560 of the 4,335
layout-critical distinct addresses / matched objects (4,344 job address entries). The other
3,775 distinct addresses (3,775 objects: 3,402 kept matched sources and 373 of the `10a229df`
matches; 3,784 job address entries) have no Ghidra version here, so the x86-64 build compiles their
32-bit-layout matched source. A clean x86-64 build of the snapshot compiles and links as a
relocatable object (`ld.lld -r`), which says nothing about it running correctly: the 64-bit game is
not runtime-tested.

No game binaries or data are included: the game's data is read from your own ROM at build time.

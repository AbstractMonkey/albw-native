# Decompiled game sources (snapshot)

These sources come from **[albw-decomp-ai](https://github.com/7akeem0/albw-decomp-ai)** by
[7akeem0](https://github.com/7akeem0) and contributors (matched C/C++ functions, the EU <-> USA
function address map, shared headers), plus Ghidra decompiler output for functions not matched
yet. They are stored here as this port converts and compiles them, so the repository builds on its
own (`tools/export_snapshot.py` writes this folder, `tools/build_decomp.py --snapshot decomp`
compiles it).

Upstream has since added the MIT License (`Copyright (c) 2026 albw-decomp-ai contributors`, commit
`74ea4a6a`), an Acknowledgements section (`cb02f2b5`), and credits for the matches contributed by the
Zamanax and mmaupas forks (`2fd61a92`), all on 2026-11-28. This snapshot is still pinned to upstream
`9b615ded` (2026-10-28), which predates them; the files here keep that state until the snapshot is
refreshed. The port's own MIT license does not cover these files.
No game binaries or data are included: the game's data is read from your own ROM at build time.

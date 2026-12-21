# SPEC — One ARM64 Android APK that remembers where the game fits

| | |
|---|---|
| Status | **1.0 disposition (2026-12-20, [STATUS.md](../../STATUS.md#road-to-10)): not a 1.0 item.** Owned by the experimental ARM64 target's maintainer; ARM64 Android stays experimental through 1.0. DRAFT rev 1 (2026-12-19), design and source review only. **Not implemented:** PR #152 merged (`090ecbd5`) with the two fixed layouts this SPEC starts from (`native/runtime/arm64_layout.h`, default and `ALBW_ODIN_LAYOUT=1`); no boot-time selector exists |
| Base | [PR #152](https://github.com/spacestate1/albw-native/pull/152), [OTPR26/android-arm64 at da843823](https://github.com/OTPR26/albw-native/tree/da843823dc913f178270da64dfc460c36f038c35) |
| Related | `native/SAVESTATES.md`, `tools/arm64/README.md`, `AGENTS.md` sections 1, 2, 4, 6, 7, 9 and 10 |
| Decision owner | Sean, with OTPR26 maintaining the experimental ARM64 target |

Paths and line numbers refer to that tree. All intervals below exclude their upper end. Sizes are
virtual address space. No APK was built and no device was used for this SPEC.

## 1. Decision

**Choose a complete layout at boot, then try that exact layout first on every subsequent launch.**
Qualify two candidate layouts in the same `arm64-v8a` APK. Keep the shared game image
at `0x66000000` for this first change. Add a small free-space search for the other five ranges
behind the same interface. Move the game image too once a separate loader and save-map test passes
and there is evidence the remaining fixed address prevents startup (section 6).

The first change is worth doing. The two machines already need different holes, and both builds
already use the same game link address. This can remove the Odin build switch without changing
the compiler bridge or adding address translation to game loads and stores. Keep ARMv7 the default
separate APK. Keep the experimental label until the **same APK** passes the restart tests on both
machines. Do not promise every device. A fragmented low address space can make a 256 MiB contiguous
allocation impossible, even with plenty of free RAM.

### 1.1 What was actually tested

- [Pixel 8 Pro, Android 17](https://github.com/spacestate1/albw-native/pull/152#issuecomment-7826338265)
  ran `874e3a56` at **`0x60000000`** and loaded a state both in-process and after reopening.
  An earlier `0x2c000000` VRAM choice hit the large-object space. The earlier 256 MiB **image**
  reservation sometimes reached the randomized boot image. [D3 investigation](https://github.com/spacestate1/albw-native/pull/152#issuecomment-7800862016).
- [AYN Odin 3 Portal, Android 15](https://github.com/spacestate1/albw-native/pull/152#issuecomment-7873108584)
  failed before the game log on `ad3ec697`. JIT `[0x5e0a9000,0x600a9000)` covered the first
  `0xa9000` bytes of the old image slot. VRAM and all four pmem reservations failed too.
  `da843823` with the Odin switch gave three cold starts on one boot and an ordinary in-game
  save loaded. The report leaves both Odin state restore across processes and the new Pixel base
  unverified. [Maintainer follow-up](https://github.com/spacestate1/albw-native/pull/152#issuecomment-7873772034).
- **Why another universal address table will not do.** Take the union of the two occupied-range
  fixtures in `native/runtime/test/arm64_layout_test.c:42-65`, including their low guard and
  conservative boot-image window. Before allocating any game memory, the largest common hole below
  2 GiB is `[0x4c36b000,0x5a0a9000)`, **221.24 MiB**. The next is only 207.34 MiB.
  Neither holds the arena. Other boots may expose different holes. The wider Odin fixture `[0x5a0a9000,0x620a9000)` includes other runtime mappings too.

## 2. What has to stay put

`native/runtime/arm64_layout.h:23-47` supplies the current values. The order below is the image,
the four `PMEM_*` indices in `native/runtime/runtime.h:52-54`, then VRAM. **518 MiB** in all,
with one contiguous range per row. The arena and image have different purposes.

| Range | MiB | Default today | Odin today | Constraint at a fresh start |
|---|---:|---|---|---|
| `libmain.so`, including text, game data, native statics and BSS | 64 | `0x66000000` | `0x66000000` | Current boot, package and state map require the link base. The DSO can in principle slide as a unit (section 6). |
| Game heap | 64 | `0x12000000` | `0x10000000` | Choose once. `region_resize` obtains `pmem_area` and commits pages. Root heap already uses the real base + `0x40000` (`native/sdk/memory.c:105-138`, `native/runtime/entry.c:158-161`). |
| Device / linear heap | 64 | `0x16000000` | `0x24000000` | Choose independently. The SDK returns the actual region pointer (`native/sdk/memory.c:156-184`). Check the graphics alias below. |
| Native arena | 256 | `0x32000000` | `0x28000000` | Choose once. Free-list links are offsets from `g_base`, but the allocated objects hold real pointers. Keep contiguous and commit incrementally (`native/runtime/pmem.c:129-165,250-265`, `native/sdk/os.c:222`). |
| Game stacks, TLS and wait records | 64 | `0x1a000000` | `0x4e000000` | Choose before creating threads. Preserve slot offsets, 64 KiB guards and 16 KiB slot data (`native/runtime/pmem.c:102-127`, `native/runtime/runtime.h:72-77`). |
| VRAM | 6 | `0x1e000000` | `0x38000000` | One block, A at base, B at +3 MiB. Change the requested home and the fixed-address predicate together (`native/sdk/gfx.c:318-363,1043-1062`). |

**Every row must match on state restore.** A process may choose different addresses before any
game pointers exist. No row may move under a running game. There is no second executable mapping
required at 3DS `0x00100000`, nor a mandatory heap at `0x08000000` or VRAM at `0x1f000000`.
The original image addresses identify ROM data and symbols (`tools/gen_data.py:29-36,235-275`).
A call into an untranslated 3DS address is a crash diagnostic (`native/runtime/crash.c:112-116`).
The desktop fixed section addresses described in `native/SAVESTATES.md:87-90` are absent from
the ARM64 link (`tools/arm64/link.py:190-203,253-262`).

### 2.1 What the code actually encodes

- **31 usable bits.** The ARM32 frontend and the bridge preserve four-byte pointer slots, vtables
  and object offsets. AS271 pointers narrow and widen to real machine addresses for indirect calls,
  stacks, loads, stores and atomics. Native overlays use `ALBW_GP` or `gptr_t`. Signed integer
  casts must round-trip too. Require every byte below `0x80000000`. Ordinary ART, SDL, libc,
  driver allocations and purely native pointers can be high. The bridge explicitly preserves
  bionic's `stderr`. See `tools/arm64/compile.py:207-232`, `tools/arm64/layout_bridge.cpp:99-111,156-179,201-232,330-348`,
  `native/include/gptr.h:23-39` and `native/runtime/lowmem.c:3-8,24-55`.
- **Real pointers after initialization.** The data generator distinguishes symbols from numbers.
  `data_fixups.py` turns symbolic `.long` entries into zero slots plus pairs of `.xword`
  addresses. Android relocates the pairs. `albw_arm64_init` checks slot and value below 2 GiB,
  writes 32-bit values, then calls bridge-generated initializer functions. Those stores are a
  separate path, without the pair loop's per-value check. Verify both. Literal numbers stay literal.
  See `tools/gen_data.py:267-300`, `tools/arm64/data_fixups.py:10-23`, `tools/arm64/layout_init.c:15-30`,
  `tools/arm64/layout_bridge.cpp:234-288` and [bionic's AArch64 relocations](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker_relocs.h#35).
- **Some words look like addresses.** A virtual ARM pointer-to-member stores a vtable byte offset
  with a tag in the adjustment word. A nonvirtual one can carry a function address
  (`decomp/include/albw_pmf.hpp:1-8,19-34`). PICA index words spend bit 31 on width. The port
  masks the negative byte-index offset and checks both candidate addresses against live spans
  (`tools/arm64/source_fixes.py:8-12`, `native/render/h3d.c:761-795`,
  `native/render/arm64_memory.h:9-37`). Texture commands can store `address >> 3`
  (`native/runtime/savestate.c:400-410`). Never apply a blanket delta to words in memory.
- **VRAM literals need interpretation.** The four overrides listed at `native/sdk/gfx.c:350-356`
  and two bank initializers at `tools/arm64/source_fixes.py:29-35` already query the mapped base.
  `native/compilefix/func_00466004.c:390-422` still mentions the old ranges but finally assigns the
  identity, as does `native/sdk/gfx.c:1035-1041`. The source-range test in
  `native/compilefix/func_00504ED0.c:59-70,105-107` can select a temporary copy. Test both paths.
- **One real ambiguity.** `live_pa` in `native/sdk/h3d.c:463-477,566,629,938` translates any
  final value in `[0x18000000,0x18600000)` from 3DS physical VRAM to the host block. A host
  device buffer in that window would get the same treatment. The default device reservation
  `[0x16000000,0x1a000000)` spans it. The Pixel report does not establish whether this alias occurs.
  Exclude that 6 MiB from new choices until a test proves the decoder can distinguish the sources.

Game threads get low TLS in their slots. Auxiliary TLS and overflow worker stacks also need low
space (`native/runtime/intrinsics.c:87-104`, `native/sdk/os.c:1779-1818,2008`). Leave the low
allocator available. Its 16 MiB stride and exact-return check are useful for temporary allocations,
but its first available address gives no restart guarantee (`native/runtime/lowmem.c:24-45,57-72`).
Keep slot base and length page aligned, including all 46 slots on 16 KiB kernels.
[bionic checks both](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/libc/bionic/pthread_attr.cpp#146).
The game's 4 KiB accounting (`native/sdk/memory.c:96,114-129`) is separate. Test actual
grow/shrink boundaries on [16 KiB Android](https://developer.android.com/guide/practices/page-sizes).

**Cost.** Install bases once and keep the current pointers. Arena/slot arithmetic and the VRAM
getter already exist. Only setup, validation and state I/O need new work. No new per-dereference
operation is required. Encoding all pointers as guest offsets to support high memory would mean
translation at pointer escapes, callbacks, integer casts, native overlays, GPU commands and memory
operations. At best this costs a base register/add, possibly folded into addressing. Multiple
segments can require lookup and bounds checks. No frame-time estimate is supported by this review.

## 3. Can boot get there first?

### 3.1 The order on a normal launch

1. Android normally [forks an app process from Zygote](https://source.android.com/docs/core/runtime/zygote).
   The runtime has already created a heap. Android 15 AOSP shows the [heap construction](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/runtime.cc#1758),
   [collector-dependent main space](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/heap.cc#592)
   and [large-object alternatives](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/heap.cc#699).
   [Image relocation](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/space/image_space.cc#2300)
   can use a [random delta](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/space/image_space.cc#107).
2. The child can inherit shared JIT mappings **and** get its own private cache before loading the
   Activity. With JIT present, [the post-fork hook](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/native/dalvik_system_ZygoteHooks.cc#348)
   calls [JitCodeCache::PostForkChildAction](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/jit/jit_code_cache.cc#1795).
   On the normal app path [JitMemoryRegion](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/jit/jit_memory_region.cc#191)
   requests low-4-GiB data and code space. The first compilation can happen much later.
3. [ActivityThread](https://android.googlesource.com/platform/frameworks/base/+/android-15.0.0_r1/core/java/android/app/ActivityThread.java#7435)
   clears the heap growth limit for `largeHeap` or clamps it before creating the Application.
   [Heap::ClampGrowthLimit](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/heap.cc#3876)
   and [FreeListSpace](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/gc/space/large_object_space.cc#403)
   explain how holes can appear. Earlier can mean *less* space. Keep the manifest free of
   `largeHeap`. Collector, growth limit, OEM changes, ART updates and ASLR can all change the map.
   AOSP explains the mechanism. The actual intervals come from the device reports.
4. `packaging/android/java/io/github/spacestate1/albwnative/ALBWActivity.java:42-51` requests
   SDL3 then albwboot. [SDL 3.4.20 onCreate](https://github.com/libsdl-org/SDL/blob/release-3.4.20/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L377-L427)
   calls [loadLibraries](https://github.com/libsdl-org/SDL/blob/release-3.4.20/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java#L307-L311).
   `packaging/android/boot.c:51-75,103-149` reserves VRAM first, then the game and pmem in
   `JNI_OnLoad`, before the SDL window/GL work. It publishes `ALBW_VRAM_RESERVED` and a four-bit
   `ALBW_PMEM_RESERVED` mask and keeps `g_game_reserved` locally.
5. Boot's `SDL_main` repeats the guarded calls, retries a missing image reservation, then calls
   `android_dlopen_ext` with a strict reservation and `RTLD_NOW`. Despite the file header and
   generic log line, **only ARMv7** tries plain `dlopen`. ARM64 exits if it cannot load low or
   initialize pointers (`packaging/android/boot.c:151-204`). Game `main` does Android setup,
   including SDL video, folders, log and `env.txt`, before `pmem_init` and the main low stack.
   Game constructors run later (`native/runtime/entry.c:112-131,154-172`,
   `native/platform/android.c:164-193`). Today pmem and gfx map over flagged reservations,
   otherwise try fixed addresses and then low fallbacks (`native/runtime/pmem.c:54-95`,
   `native/sdk/gfx.c:318-363`). These fallbacks can lose state persistence.

### 3.2 Earlier entry points

| Approach | What it can change |
|---|---|
| ELF constructor in albwboot | [bionic runs constructors](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker.cpp#2238) during library open, just before [ART looks up JNI_OnLoad](https://android.googlesource.com/platform/art/+/android-15.0.0_r1/runtime/jni/java_vm_ext.cc#1049). Same Activity load, same pre-existing heap and JIT. A constructor in libmain is later still. |
| Java static initializer, Application or provider | [Early library load](https://developer.android.com/ndk/guides/jni-tips#native-libraries) can beat SDL and app allocations. It cannot precede the VM running the initializer. Avoid reserving the layout in the separate `:restart` process (`packaging/android/AndroidManifest.xml:48-53`). |
| `android:extractNativeLibs` | [Controls installation and compression](https://developer.android.com/guide/topics/manifest/application-element#extractNativeLibs). Already true (`packaging/android/AndroidManifest.xml:21-30`). Keep the extracted file used for build identity (`native/runtime/entry.c:38-49`). |
| `wrap.sh` with a preloaded native library | A real early experiment on **debuggable API 27+** builds only. [NDK wrap.sh](https://developer.android.com/ndk/guides/wrap-script) starts a fresh process. A reservation in the wrapper disappears on [exec](https://man7.org/linux/man-pages/man2/execve.2.html). A [preload in the new process](https://developer.android.com/ndk/guides/asan) can run a constructor [before executable entry](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker_main.cpp#346) and [VM creation](https://android.googlesource.com/platform/frameworks/base/+/android-15.0.0_r1/core/jni/AndroidRuntime.cpp#1248). That changes the experiment and could crowd out ART. The manifest sets profileable and min API 24, with no debuggable flag (`packaging/android/AndroidManifest.xml:10,21-30`). |
| App Zygote preload | [useAppZygote](https://developer.android.com/reference/android/R.attr#useAppZygote) applies to isolated services. It offers no pre-ART hook for this SDL Activity. |

No supported production entry point above can take an already mapped ART page. Reserve early
enough to beat later claimants, and choose from what the process actually has.

## 4. Options

| Option | Work, benefit and failure mode | State and verification consequences |
|---|---|---|
| A. Earlier fixed reservation | Small Activity/boot change. Helps if a future trace implicates SDL or app code. Cannot resolve the reported ART collisions. | Same addresses and current failure modes. Pre-occupy a page before the hook, then after it. Only the latter race can be won. Compare pre-SDL and JNI maps on hardware. |
| B. Try whole layouts in order | Moderate. Share one descriptor across boot, pmem, gfx and state code. Two candidates cover the two fixture shapes. Fixed game can still be busy. Five-range packing (section 5) cheaply extends coverage. | Same APK can produce incompatible states. Enforce section 7. Test both fixtures, late collisions, rollback, remembered-first ordering and restart. |
| C. Choose all six at runtime | More work. B plus DSO verification, rebased state map, ELF/package tests and multi-base device coverage (section 6). Worth enabling if the image itself still collides. Total capacity and fragmentation still matter. | A fresh game can slide. An existing state still needs the exact image and data tuple. Force a busy image, test two actual load addresses and reject a cross-layout restore. |
| D. Per-device builds | Already implemented in `tools/arm64/link.py:47-54,253-262,284-286` and `packaging/android/build_apk.sh:56-86`. Lowest immediate engineering cost. Two releases to explain, pair and retest, both vulnerable to later ART changes. | Current differing binaries get different build hashes. Keep both host variants, mismatch check and both device restart runs until B ships. Switch builds using an ordinary save. |

For A–C, gate the new path on `__aarch64__` in Android boot and `ALBW_ARM64_LAYOUT` in the native
runtime. For D the flag is already ARM64-specific. In all cases keep ARMv7's `0x60000000` / 32 MiB
image, `0x1f000000` VRAM preference, existing pmem, loader fallback, state bytes and conversion
path (`packaging/android/boot.c:23-49,180-194`, `native/runtime/pmem.c:36-49`,
`tools/link.sh:408`). Build both ABIs and test ARMv7 with VRAM taken.

## 5. The selector and the handoff

### 5.1 Boot owns the address space

1. Put sizes, identifiers, validation and candidate rows in one host-testable ARM64 layout module.
   Define a versioned fixed-width C descriptor with six named `{base, size}` pairs in the order from section 2,
   page size and stack-slot ABI. Freeze it for the process. Keep ownership flags private to boot.
   Read only the small preference file in section 7. Derive the current library build ID at packaging
   from the linked ELF (`tools/arm64/link.py:259-262`), embed it in boot and check it against
   the loaded image. Keep the existing state build hash independent.
2. In `ALBWActivity` override SDL's public `loadLibraries()`. Call `super.loadLibraries()`,
   then, on [Process.is64Bit()](https://developer.android.com/reference/android/os/Process#is64Bit()),
   immediately call a native prepare method with the private directory. This moves ARM64
   reservation one JNI call later, still before SDL creates its surface. Register the method in
   `JNI_OnLoad`. Leave the ARMv7 VRAM call there. Remove the unconditional ARM64 `reserve_vram()`
   calls in **both** entry points. One locked prepare operation, idempotent across Activity
   recreation. `SDL_main` must see a complete descriptor or stop. No second selection or library
   load in the same process. Surface preparation errors through SDL's existing startup error path.
3. Try the validated remembered tuple, then each distinct built-in candidate in stable order.
   **No model-name checks.** Start qualification with these rows, in the order from section 2. The second is
   the existing Odin row. The first moves three default addresses to leave the physical VRAM
   alias clear. Both fit their respective recorded ART fixtures by interval arithmetic.
   **Neither row has passed the proposed one-APK hardware gate.**

| Candidate | Game | Heap | Device | Arena | Stacks | VRAM |
|---|---|---|---|---|---|---|
| P2, proposed | `66000000` | `12000000` | `19000000` | `32000000` | `1d000000` | `21000000` |
| O, existing | `66000000` | `10000000` | `24000000` | `28000000` | `4e000000` | `38000000` |

All entries are hexadecimal. Keep the original default as a regression fixture for detecting the
alias. Under B, a different game base is invalid even if read from a well-formed preference.

### 5.2 Try a tuple as one operation

Use a policy window `[0x10000000,0x80000000)` initially, following `native/runtime/lowmem.c:31-37`.
The lower bound is a conservative search policy. It leaves near-null and untranslated 3DS
addresses alone. Require exact compiled sizes, 64 KiB alignment for bases and ends, system-page
compatibility, no overlap with each other or `[0x18000000,0x18600000)`, and checked 64-bit end
arithmetic. Reject unsupported geometry. Test adjacency separately from overlap.

```text
try(layout)
    validate the whole tuple first
    owned = empty
    for region in game, arena, heap, device, stacks, VRAM
        p = mmap(region.base, region.size, PROT_NONE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0)
        if p == region.base
            remember the exact mapping in owned
            continue
        save errno on MAP_FAILED
        if p != MAP_FAILED, unmap just that unexpected return
        undo owned in reverse order, log the conflict, fail this attempt
    publish only the complete tuple and keep its reservations
```

This is six atomic claims with rollback. Other threads can win between them. Linux added
[MAP_FIXED_NOREPLACE in 4.17](https://man7.org/linux/man-pages/man2/mmap.2.html).
Treat `EEXIST` as occupied. Older kernels may return another address. Always check equality
and clean up. If a kernel rejects the flag, a plain non-fixed hint with the same exact-return
test is safe after checking alignment and flags. Never probe with `MAP_FIXED`. Distinguish
resource errors and policy denials from collisions. Stop on cleanup failure. Parse
[`/proc/self/maps`](https://man7.org/linux/man-pages/man5/proc_pid_maps.5.html) for diagnostics
and planning only. An apparent hole never authorizes an overwrite.

### 5.3 If no built-in row fits

Keep the game fixed in B. Subtract its interval, the alias and every mapping (including
`PROT_NONE`) from the policy window, merge occupied intervals and round free ends inward to
64 KiB. If the game intersects a mapping, B cannot start. Otherwise pack the remaining ranges
as follows. In C repeat without subtracting the game, treating it as a fourth 64 MiB request.

- Choose the smallest fitting gap for the 256 MiB arena, breaking ties by low address. Carve
  from one end. Do the same for the equal 64 MiB blocks in a stable order. Put 6 MiB VRAM last.
- This needs no exponential search for today's sizes. From each aligned gap of length `L` count
  `floor(L / 64 MiB)` slots. The arena needs four in **one** gap. Taking it from the edge removes
  exactly four slots without changing that gap's remainder modulo 64 MiB. Each subsequent block
  removes one. VRAM fits if a slot survives or any remainder is at least 6 MiB. Thus B needs
  seven slots after setting aside the game, C eight. Revisit this argument if sizes or alignments
  diverge. The proof covers the snapshot only and excludes auxiliary low allocations.
- Reserve the planned tuple with `try`. On a conflicting mapping refresh and retry at most twice.
  Bound maps input and reject malformed or incomplete snapshots. If maps is unavailable the
  remembered and built-in attempts still work. Report exhaustion cleanly. Do not fall through
  to six independent best-effort allocations, a high image or an unbounded scan on the UI thread.

### 5.4 Transfer the reservations once

Load only the selected game slot with strict [ANDROID_DLEXT_RESERVED_ADDRESS](https://developer.android.com/ndk/reference/group/libdl).
Leave the hint and recursive flags off. Verify placement (section 6) and bind a versioned descriptor
to `libmain.so` through a required `dlsym` entry before `albw_arm64_init` and game `SDL_main`.
Keep the existing no-argument initializer for the smoke libraries. Update `tools/arm64/load_game.c:9-33`
to exercise the real binding. Native ELF constructors have already run when `dlopen` returns.
Keep them independent of the selection, including `ss_preload` (`native/runtime/savestate.c:172-193`).
The generated game constructor list runs later (`tools/arm64/link.py:225-226`,
`native/runtime/entry.c:162-172`). After any loader/constructor activity, a failure ends this
process's attempt. Do not unmap a possibly loaded image and retry another row in place.

Store a checked copy in `pmem.o`, excluded from saved statics (`tools/gen_ssmap.py:32-40`).
Adopt existing `PROT_NONE` areas directly into `g_base`. Commit heap/device, arena and slots as
today. Enable the owned VRAM block with [mprotect](https://man7.org/linux/man-pages/man2/mprotect.2.html)
and have `gfx.c` use it. Compare `pmem_fixed()` and `albw_vram_fixed()` with the selected
persistent homes. Keep the mappings continuously held. An imported file or environment string
cannot prove ownership. In particular `env.txt` is read between reservation and takeover
(`native/platform/android.c:173-186`). Retire both reservation environment flags on the ARM64
path. Keep `ALBW_PMEM_OFF` and `ALBW_VRAM_RELOCATE` explicit diagnostic modes, never write their
layout preference and never label their states persistent. Test them separately.

Replace `arm64-layout.txt`'s flavour check with a descriptor ABI, image bounds, build ID and
matching `.ssmap` check, including `ALBW_APK_SKIP_LINK=1`. Retire `ALBW_ODIN_LAYOUT` in link,
package, tests and README together. Preserve tree locking, dependency records, forbidden-stub,
exported-GL, fall-through and `never_blocks[]` gates (`tools/arm64/link.py:24-31,241-249,263-286`).

## 6. Moving the game image

**A loader change is plausible. A boot-only address edit is incomplete.** Both compile paths ask
LLVM for PIC, the final link is `-shared -Bsymbolic --image-base=... -z max-page-size=16384`,
and the package checks the lowest and highest `PT_LOAD` addresses against the link slot
(`tools/arm64/compile.py:209-232`, `tools/arm64/link.py:129-134,253-262`,
`packaging/android/build_apk.sh:64-81`). The preferred VMA is baked into the ELF and map.

- [bionic selects the reservation and computes load bias](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker_phdr.cpp#663)
  as actual start minus page-rounded minimum load VMA. It [adds bias to segment addresses](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker_phdr.cpp#845)
  and [applies dynamic relocations](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker_relocate.cpp#326).
  This permits a different low start for a correctly linked DSO. Verify the object's actual
  segments by matching the resolved initializer to an executable `PT_LOAD` via `dl_iterate_phdr`.
  Use [`dlpi_addr` as bias](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker.cpp#442),
  [set from `load_bias`](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/linker/linker.cpp#281).
  A nonzero link base can give zero bias or a downward slide. Never compare a function address
  directly to the base. Require exact lowest address, expected build ID, and every rounded
  segment, including BSS, inside the owned span. Check for a preloaded wrong instance.
- [Arm AAELF64 relocation 275](https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst)
  uses `Page(S+A) - Page(P)` with range `[-2^32, 2^32)` bytes and 4 KiB pages. A uniform
  64 KiB-aligned slide preserves this difference and the low 12 bits, even on a 16 KiB kernel.
  See the actual ADRP/GOT loads and 32-bit stores in `tools/arm64/tests/golden/layout.expected.s:50-59`.
  Local calls and their targets move together. External calls use loader-resolved entries.
  ADRP reach does not bind the image to pmem. Absolute numeric constants and absolute ELF symbols
  need their own audit. Inspect linkage, aliases (`tools/gen_names.py:23-32`), relocations and
  disassembly. Reject dynamic ABS32 and text relocations. No runtime instruction patching.
- **The state map is the concrete obstacle.** `tools/gen_ssmap.py:42-65,142-158` writes link
  VMAs. `native/runtime/savestate.c:116-154,1222-1231` compares `albw_data` literally and
  registers literal addresses. A slide disables even same-process states. Simply removing the
  equality check would direct reads and writes at the wrong memory.

For C, prefer a zero-based ARM64 shared link, keeping `0x66000000` as the **first runtime choice**.
Verify the actual ELF minimum and page-rounded extent at packaging. Emit a versioned ARM64-only
map with build ID, link minimum, `albw_data` offset and range offsets. For each entry use
`offset = link_VA - link_min` and `live = actual_min + offset` with checked subtraction/addition.
This also lets a test slide today's nonzero-VMA image downwards without mishandling unsigned bias.
Require one matching header, exact live `albw_data`, sorted nonoverlapping complete ranges inside
writable image data (exclude RELRO and holes), valid lengths and range count before registering
anything. Preserve exclusions and order. Leave explicit `albw_ss_add_range` calls alone. They
already pass live addresses (`native/runtime/savestate.c:93-110`). Rebase the map once on read,
never the state payload. Require the matching asset in the APK (`packaging/android/build_apk.sh:127-136`).

The smoke runner already tests a small DSO at `0x40000000` (`tools/arm64/layout_runner.c:21-43`,
`tools/arm64/layout_smoke.cpp:22-30`). That cannot establish whole-game correctness. Gate C on
the **same complete library** at multiple bases, full fixups, fresh-process saves and real gameplay.

## 7. Remembering a layout and protecting states

### 7.1 One durable choice

Use `getNoBackupFilesDir()/arm64-layout-v1` from the Activity
([Android Context](https://developer.android.com/reference/android/content/Context#getNoBackupFilesDir())).
This is private to the installation and excluded from automatic backup. Fetch the directory each
launch. Avoid the external game folder, ROM paths and the later `HOME` setup.

Store one small bounded record, with explicit byte order and widths. Include magic, format version,
layout ABI, ARM64 ABI, linked build ID, page size, slot geometry version, the six bases and sizes
and an integrity checksum. A row name is for logs only. Always validate the full tuple as in section 5.
Treat unknown versions, truncation, trailing data, checksum errors or incompatible geometry as a
miss. A previous build's otherwise compatible tuple is only a candidate. Never bind a layout to a
model string or invalidate a valid preference just because the OS version changed.

| Event | Action |
|---|---|
| First successful launch | Hold the tuple provisionally through strict load, fixups and runtime takeover. On the first game frame, before any state request, verify actual homes and commit it once. Use `native/platform/platform.c:3985-4004` / `native/runtime/savestate.c:1222-1231` for ordering. No state can be marked persistent before commit. |
| Record present | Retry its **whole** tuple on every fresh process, even if another candidate now fits. No write on an unchanged hit. Serialize writes in the main game process. `RestartActivity` never selects a layout. |
| Remembered same-build tuple is occupied | Release partial claims and try the next complete layout. Preserve the old preference and slots. Explain that this launch can use ordinary saves. Offer retry on next launch or explicitly adopt the newly verified choice. Never silently promote a one-off ASLR result. |
| Temporary layout, diagnostic override or storage failure | Preserve the existing “this run only” semantics. Use separate temporary slots or disable state writes with a clear message if isolation fails. Never overwrite persistent slots with temporary states. Retry the original next time. |
| Persistent change after an ART update | Allow explicit adoption after explaining why old states cannot load there. Keep prior slot files and thumbnails until the player explicitly replaces them. Support retrying a saved tuple on the next process start. Switching the running game in place is unsafe. |
| Missing or corrupt preference | Re-select deterministically. If a same-build state later reports another valid tuple, allow scheduling that exact tuple for the next restart. Validate and reserve it normally, with no live remapping. Do not delete states on a cache miss. |
| No complete tuple | Stop before game entry. Explain the failed range and how to collect the log. Keep the preference and save files intact. A reboot may change the map. It cannot guarantee a fix. |

Use a mode-0600 temporary file in the same directory, complete write, file sync, close,
[atomic rename](https://man7.org/linux/man-pages/man2/rename.2.html) and
[directory sync](https://man7.org/linux/man-pages/man2/fsync.2.html). Check every result. On an
ambiguous late failure re-read and verify on the next launch. Never truncate the last good file
in place. Keep disk work off recurring frames and measure the one-time write. A requested retry
can be a separate one-shot record, consumed once to avoid a restart loop.

### 7.2 Same binary, different addresses

The existing file hash identifies the extracted library, so it is identical for two choices in
one APK (`native/runtime/savestate.c:157-193,1069-1078`). A zero session currently means pmem,
OS and VRAM are persistent. The main frame base, range counts/sizes, `VBAS`, memory sizes and
thread layout are checked (`native/runtime/savestate.c:196-220,1007-1019,1115-1172`,
`native/sdk/os.c:2064-2079`). **They do not compare every base.** A change only to the device
heap can pass the main and VRAM checks. A fallback run's new states may be session-only while
an incoming older persistent state still has session zero.

`MAIN` holds a real SP and saved return address. Saved stacks, TLS, statics, heaps, VRAM, arena,
command lists and kernel objects point into one another (`native/runtime/ss_ctx.c:47-68`,
`native/runtime/savestate.c:938-995,1061-1067,1182-1201`, `native/SAVESTATES.md:53-69`).
On ARM64, `ss_convert_write_trailer` does nothing and `ss_convert` refuses a different build.
For equal hashes it is never called (`native/runtime/ss_convert.c:231,1546-1553`,
`native/runtime/savestate.c:1101-1114`). **There is no cross-layout conversion.**

1. Add a required ARM64-only `A64L` section immediately after `MTLS` and before `RNGS`. Use
   explicit fields for version, page/slot geometry and **all six actual** base/size pairs,
   including the actual mapped image minimum. Retain `VBAS`. Keep the 56-byte outer header
   used by thumbnails (`native/runtime/savestate.c:247-254`, `native/platform/qol_plat.c:747-753`).
2. On every load validate tag, exact length, version, geometry and each pair against the actual
   running layout before any resize, copy, arena restore or context jump. Compare the descriptor
   even for same-session states. Reject missing, malformed or different layouts with the first
   differing area and saved/current addresses. If offering a restart, parse the descriptor before
   reporting a different main frame base. Keep every existing check, including main frame,
   section sizes, OS, renderer and VRAM. Never use slot data as mapping authority.
3. Permit session zero only after the complete layout is durably recorded, actually in use and
   the existing OS/VRAM conditions hold. A volatile worker slot still vetoes persistence.
   Keep process bookkeeping out of restored ranges. Use existing region-specific state folders
   and leave ordinary game saves independent (`native/SAVESTATES.md:8-24`).
4. A supported same-build state must load in the saving process and in a fresh process with
   its layout reacquired. A permanently occupied address makes this physically impossible with
   raw pointers. Treat this as a visible loss of restart capability, preserve the state and
   provide the retry path. A refusal does **not** pass the restart gate. Never weaken
   `ss_convert`, extend `never_blocks[]`, freeze prologues or add `noinline` for compatibility.
   Cross-build conversion is out of scope (`AGENTS.md:10-14`).

## 8. Diagnostics and acceptance

Use logcat tag `albw` from the first attempt. Replay a short summary into the game log after
`albw_android_setup`. Record ABI, API, page size, build ID, layout version, preference status,
candidate source, attempt count, elapsed time and final six intervals. On failure include phase,
requested base/size, saved errno or unexpected result, sanitized overlapping interval and owner
class (heap, JIT, image, anonymous or unknown), cleanup result, largest usable gap and available
64 MiB slots when known. Log the actual ELF minimum, extent, bias, `albw_data` check, pmem mask,
VRAM, preference write and persistence reason. Distinguish loader `dlerror`, missing entry,
fixup failure and mapping collision. No complete maps, paths, ROM names or automatic uploads.
For example, a synthetic run might log

```text
boot: arm64 layout v1 page=4096 source=remembered result=busy area=device want=0x19000000+0x4000000 errno=EEXIST owner=ART-heap rollback=ok
boot: arm64 layout v1 source=O game=0x66000000 heap=0x10000000 device=0x24000000 arena=0x28000000 stacks=0x4e000000 vram=0x38000000 pmem=0xf
boot: arm64 image=0x66000000 bias=0x0 preference=retained states=session-only reason=remembered-layout-busy
```

### 8.1 ROM-free host tests

Run `bash tools/run_host_tests.sh` in the implementation checkout. Adapt the current extracted
boot block, fixed-home greps and two variant compiles (`tools/run_host_tests.sh:1152-1165`) to
exercise the **production** selector, validator and takeover in one 64-bit test executable.
Retain the manifest guard, ARMv7 tests, map fixture, bridge golden tests and linker checks
(`tools/run_host_tests.sh:108-109,529-531,1274-1280`).

- Extend `native/runtime/test/arm64_layout_test.c:67-101,103-207`. Keep subprocess isolation.
  Map both ART fixtures separately using exact `MAP_FIXED_NOREPLACE` reservations. Simulate
  near-null as an exclusion. Never overwrite an existing host mapping. Exercise the old JIT
  straddle, a busy `0x66000000`, first/middle/last page of each area, shared game across
  candidates, exact-touch endpoints, all busy, and a race after reading maps. Check stranger
  sentinels and verify every partial reservation can be reacquired after failure. The current
  test substitutes an unconstrained allocator and skips real VRAM takeover. Cover both.
- Inject a kernel returning an alternate pointer, `EEXIST`, `EINVAL`, `ENOMEM`, cleanup and
  `mprotect` errors. Check no leaked mappings, no stale bitmask and no second claim on repeated
  preparation. Test 4/16 KiB geometry, integer overflow, zero size, misalignment, pairwise
  collisions, auxiliary low TLS/stack allocation, and disabled or forged environment flags.
- Test fragmented maps with enough total space but no arena, an exact 6 MiB remainder and the
  last possible slot. For this SPEC, an independent arithmetic check compared the slot rule
  and smallest-fit algorithm with exhaustive assignment on **5,850** three-gap cases, with
  and without a fixed game. No disagreements. To reproduce, take all nondecreasing triples with
  repetition from `0,5,6,58,63,64,69,70,126,128,191,192,255,256,257,261,262,319,320,383,384,448,454,512,518`
  MiB. This checks packing only. The mmap and loader tests remain to be run.
- Round-trip preference, stale build, short/extra/corrupt data, write failure, crash before
  rename, missing maps, busy remembered tuple, explicit adoption and later recovery. Prove a
  remembered second choice wins when both become free. Reopen from a new process.
- Extend `native/runtime/test/ss_vram_test.c:19-39` with six single-base changes, sizes, missing
  or damaged `A64L`, matching `VBAS` with different arena/device, and a persistent file in a
  temporary run. Count zero resize/write/jump calls on refusal. Exercise both same-session and
  restarted success, slot/thumbnail protection and `native/runtime/test/pmem_slot_test.c:26-43`.
- Extend `native/render/test/arm64_memory_test.c:1-47` with both orders of device and VRAM,
  both index widths, physical alias endpoints, live effect buffers and negative offsets. In
  `tools/arm64/map_test.py:1-27` test zero, positive and negative slides, mismatched IDs,
  out-of-segment offsets and unchanged host exclusions. Reject stale skip-link packages.
  Keep the other host suites enabled. Inspect generated stubs, including
  `build/arm64/stubs.c`, for zero `albw_*`, `ALBW_*` and `rumble_*` tripwires.

### 8.2 Hardware gates

Run `tools/arm64/test.py`'s ROM-free tests first (`tools/arm64/README.md:103-120`).
For C also run the updated `load_game.c` in separate processes with the very same DSO at
two low addresses. Assert exact segments, a relocated data slot, a literal unchanged, a virtual
call and a successful initializer. A standalone runner has no Activity's ART map. Follow with
the installed APK. Use isolated test saves and record the APK digest, OS build and page size.

| Device | Exercise | Required evidence |
|---|---|---|
| Pixel 8 Pro, Android 17, 4 KiB | Retest `da843823` default first. Then the single APK with P2 and warm preference. | `0x66000000` fits, six exact homes, no alias, fresh-process state reload. |
| AYN Odin 3 Portal, Android 15 | Test the same APK, failed P2 rollback then O, including a reboot. | No per-model flag, O remembered, all areas owned, actual state reload as well as normal save. |
| Pixel 8 Pro in 16 KiB mode or another verified 16 KiB ARM64 device | Fresh install, main/worker creation, memory growth/shrink and load. | Correct ELF alignment, no high stack or `EINVAL`, save and fresh load within that mode. |
| Different OEM / collector or heap limits, e.g. Samsung ARM64 or AYN Thor | Record actual gaps. In a test harness occupy one page in each template and separately the game. | Discovery, bounded failure or C at a new verified base. No clobber or silent state loss. |
| ARMv7-capable handheld / Shield | Default ARMv7 APK, normal and taken VRAM paths. | Existing launch, controls, save/session policy and reset unchanged. |

For the first two devices require ten force-stop/cold starts across at least three system boots,
including one reboot between saving and loading. Verify new PIDs, same-process load, fresh-process
load and play past an area transition. Repeat after an Android/ART update when available.
Test reset through `:restart`, loss of the preference, temporary collision then recovery, and
a deliberate cross-layout refusal. Check file select, castle entrance geometry, painting,
particles, dialogue, map transitions, normal save and active controller rumble with a spawned
player. Compare warm startup time and frame times on the same route, separating shader compilation.
Follow `AGENTS.md:22-24,61-65` for controller and UI coverage. Record unrun cases explicitly.

## 9. Rollout and stopping point

1. **Keep D as the short-term escape hatch.** Finish the outstanding Pixel and Odin restart
   checks independently of this work. No release should describe a normal save load as state
   validation.
2. **Ship B first** once the descriptor, state guard, rollback, sticky preference and two-device
   gates pass together. Qualify the five-range search with forced third-layout tests. Remove the
   per-device flag when one artifact covers both. The durable-state and recovery work is the main
   cost even for two rows. Adding another list of APKs repeats the device and packaging work.
3. **Enable C on evidence.** A reproducible occupied `0x66000000` with another feasible packing
   justifies the map and full-image work. Otherwise stop at B. If the 256 MiB arena is the
   blocker, measure its high-water use before considering a smaller or split arena. Moving the
   image alone cannot solve that case. A general guest address translator or portable snapshot
   format is a separate project and is not worth taking on for the two reports.

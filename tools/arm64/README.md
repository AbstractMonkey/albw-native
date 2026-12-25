# Experimental Android ARM64 port

Merged in PR #152 and new in v0.8.0, as experimental. The Android APKs of v0.8.0 follow its Linux and Windows
files, signed with the same key as v0.7.0; to build this one from source, see below. The 32-bit `armeabi-v7a`
APK stays the default build.

This is a native AArch64 build that preserves the original game's ARM32 data
layouts. It does not execute ARM32 instructions and does not require Android's
32-bit app support.

The game is compiled to LLVM IR using the ARM32 frontend, so C++ objects, vtables,
arrays, `long`, and pointers keep their original sizes. `layout_bridge.cpp`
remaps game pointers into LLVM's 4-byte pointer address space and emits AArch64
instructions. It checks type sizes and alignments, lowers memory and atomic
operations through physical pointers, and initializes address-bearing data at
startup instead of requesting unsupported dynamic ABS32 relocations.

Physical stack allocations stay in the machine pointer address space; game code
receives a narrowed pointer to the low stack. This avoids an AArch64 backend
mis-selection for direct 32-bit-address-space allocas.

Every load/store uses a physical (address-space-zero) address. Leaving a
four-byte-address-space operand on AArch64 memory operations can mis-select
pointer values and widen adjacent byte stores beyond the original object. The
regression suite checks the actual 0x88-byte constructor that exposed the
allocator-header overwrite.

Pointer arguments cross call boundaries as physical LP64 addresses, explicitly
zero-extended from their four-byte game values. This also applies to variadic
arguments: a cast from a packed 64-bit pair must discard the upper word before
calling a native SDK replacement. The hardware formatting test includes this
case.

Variadic definitions are not converted: a game-layout function that uses
`va_start`, `va_copy` or a `va_arg` instruction reads an ARM32 `va_list`, and
the bridge refuses it with an "unsupported variadic" error naming the function.
Compile such a file natively instead (`native_varargs` in `link.py`). Calls *to*
variadic functions are fine.

**Host pointers.** Game-layout code keeps a pointer in 32 bits, so a C library function that returns a
host pointer (an environment string, a `FILE *`, C heap memory, `strerror`, `errno`) must not be called
there: the pointer loses its upper half and reading through it crashes. `getenv` is compiled as
`albw_game_getenv` (`GAME_SHIMS` in `compile.py`), which returns a copy in the program's own data
(`game_env.c`); `stderr` is passed on at full width by the bridge. The bridge refuses every other name
in its `HOST_POINTER_FUNCTIONS` list with an "unsupported host pointer" error, and so does the host test
`arm64_tools` (`HostPointers`), which reads the sources and needs no ARM64 build. Do such work in a
native source, or add a shim. Functions that return a pointer into their argument (`strchr`, `memchr`)
are fine.

The platform, renderer, audio, and SDK replacements use the Android LP64 ABI.
Game pointer fields in those modules use `ALBW_GP`. The three handwritten
variadic formatting overrides also use LP64 compilation, so `va_list` has the
Android ARM64 layout; their game objects already use explicit four-byte fields. Code, game data, game heaps,
VRAM, and game-thread stacks must stay below 2 GiB. The bootstrap refuses a
high-address library fallback; the allocator searches without overwriting
existing mappings.

## Build

For the Odin 3 Portal, export `ALBW_ODIN_LAYOUT=1` before linking and packaging.
This selects fixed addresses outside the Android 15 heap and JIT mappings observed
on that device. Load a normal in-game save after switching layouts.

Use the LLVM major pinned in `tools/llvm_version` (the one CI and the host
tests use) with its development headers, clang++, llvm-config, llc, llvm-nm
and llvm-objcopy, plus Python, CMake, Ninja, JDK, Android SDK and NDK. The
frontend (clang), the IR bridge (built against llvm-config) and the backend
(llc) must be that one LLVM: `compile.py` `build_bridge` refuses any of the
three at another major, naming it. An LLVM bump changes `tools/llvm_version`
and the golden files (`tools/tests/arm64_tools_test.py --regen`, reviewed).

Tested NDK: r30, revision `30.0.14904198` (the package on the build host reports
`30.0.14904198-beta1` in `source.properties`; the default path in `tools/link.sh`,
`tools/build_decomp.py` and `tools/gen_stubs.py`; `compile.py` `TESTED_NDK`).
Another revision builds with a warning.

```sh
export PATH=/path/to/llvm/bin:$PATH
export ALBW_LLVM_BIN=/path/to/llvm/bin
export ANDROID_HOME=/path/to/Android/sdk
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/<version>"
export JAVA_HOME=/path/to/jdk
export PATH="$JAVA_HOME/bin:$PATH"

python3 tools/extract_code.py /path/to/your/decrypted-european-game.cci
python3 tools/build_decomp.py --snapshot decomp --arch android-arm64
ALBW_ANDROID_ABI=arm64-v8a packaging/android/build_apk.sh
```

The normal 32-bit Android build remains the default. ARM64 output is separate:
`build/decomp-android-arm64`, `build/arm64`, and
`build/ALBW-native-arm64-v8a.apk`. `ALBW_APK_KEYSTORE` selects the signing key;
keep the same key for subsequent updates. Both APKs have the same application ID and data folder, so an APK
signed with another key (a release APK, or a build from another machine) does not install over the app;
uninstalling it first deletes its saves and save states (README, "Where your files live").

`ALBW_ARM64_RETRY=1 python3 tools/arm64/link.py` reuses a native object when
retrying a failed link only if its input record still matches: the same commands,
the same bridge executable and `llc --version`, and every file the compiler read
(its `-MD` list) unchanged. Anything else rebuilds that object.

The decompilation build's JobCache keys every ARM64 object on the bridge source,
`source_fixes.py`, `compile.py`, the bridge executable and `llc --version`, so a
bridge or backend change rebuilds what it affects. `ALBW_ARM64_FORCE_REBUILD=1`
rebuilds every object without asking the cache. The bridge executable itself is
rebuilt when its source text, `llvm-config --version`, the LLVM flags or the
clang++ differ from what built it (a stamp in `build/arm64-tools`), not by
timestamp. `--native-only` compiles just the native layer.

## Linux

**Experimental and non-blocking** (PR #188): it is built from source only (`tools/release.sh` does not build it), no CI
job builds it, and a change that breaks it does not block `master`. Its contributor (cerroverb)
maintains it.

The same build runs natively on 64-bit ARM Linux (glibc), without 32-bit support. Build it on that
system with the pinned LLVM, its development headers and SDL3. The ARM32 frontend reads the headers of
an armv7 hard-float glibc, for example Arch Linux ARM's `glibc` and `linux-api-headers` armv7h
packages unpacked into one folder:

```sh
export ALBW_ARMV7_SYSROOT=/path/to/armv7-sysroot   # holds usr/include/gnu/stubs-hard.h
python3 tools/extract_code.py /path/to/your/decrypted-european-game.cci
python3 tools/build_decomp.py --snapshot decomp --arch linux-arm64
ALBW_ARCH=linux-arm64 tools/link.sh
```

The output is `build/arm64-linux/albw`, a position-dependent executable linked at the default layout's
game base (`native/runtime/arm64_layout.h`); `main` fills the game's pointer words
(`albw_arm64_init`) before any game code runs. The program has its own hidden `__stack_chk_guard`, as
the Android library does, so a state load leaves glibc's guard alone.

- SDL3 comes from `pkg-config sdl3`: the compile flags, the link (its `libdir` first) and
  `tools/gen_stubs.py` (passed as `ALBW_SDL3_LIBDIR`) all use that one library.
- After the link, `tools/arm64/exe_layout.py` refuses an executable with a LOAD segment outside the
  game range or past 2 GiB, as `build_apk.sh` does for `libmain.so`.
- `runtime/emutls.c` keeps a thread's emulated thread-locals for the thread-exit destructors on glibc
  Linux ARM64 only (glibc clears every key first; `sdk/os.c` `thread_finished` must still see `t_sched`
  to release the scheduler). The Windows payload and Android do not take that path.
- ROM-free host tests, no ARM hardware: `arm64_tools` (`LinuxSdl`, `LinuxSysroot`, `LinuxStubs`,
  `LinuxExeLayout`), `build_cache` (`Arm64JobKey`) and `runtime_ss_compile` (`emutls_exit_checks`).
  None of them builds or runs the Linux executable; that needs an AArch64 Linux system and the ROM.

## Golden IR

`tools/tests/arm64_tools_test.py` (host suite `arm64_tools`) lowers
`tests/golden/layout.ll` through the bridge and through `llc`, and compares the
results with `layout.expected.ll` and `layout.expected.s`; it also checks the
variadic refusals. It needs the pinned LLVM (`tools/llvm_version`) with its
development headers and skips with a message otherwise. After an intended
bridge or LLVM change, run it with `--regen` and review the diff.

## ROM-free hardware tests

```sh
python3 tools/arm64/test.py --ndk "$ANDROID_NDK_HOME" --serial <adb-device-serial>
```

The tests cover the exact constructor boundary overrun, native variadic
formatting, the actual actor-factory constructor that exposed the first
startup stack-address bug, C++ virtual calls and four-byte pointer fields, generated data
relocations, large memory operations, atomics, return-address intrinsics, the
runtime's context save/jump and alternate-stack code, and low-address mappings
and thread stacks. Run `python3 tools/arm64/map_test.py` to verify save-state range parsing. Test files staged on the device are removed afterward.

Passing these tests is not evidence that the whole game works. Gameplay,
controller/rumble behavior, ordinary saves and same-build save states require
separate validation with the European ROM. Building needs the European ROM. The
American ROM uses the same European game code and fixed addresses (the game reads its
US/ RomFS folders, chosen at run time), but it is untested on ARM64.

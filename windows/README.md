# Windows build

`bash windows/build_windows.sh` (run on Linux after `./build.sh`) makes `build/windows-release/`
and `build/ALBW-windows.zip`: a self-contained folder that runs on 64-bit and 32-bit Windows 10 version
1903 or later and Windows 11 by double-clicking `ALBW.exe`. It needs the MinGW-w64 i686 toolchain, including
`i686-w64-mingw32-windres` (binutils): `ALBW.exe` embeds `windows/albw.manifest` and a VERSIONINFO
filled from `VERSION`, both compiled by `windows/resources.sh` into `build/win/albw_res.o`.

**Requirements:** Windows 10 version 1903 or later, or Windows 11. Older Windows is not supported: the
UTF-8 code page in the manifest (below) needs 1903, and without it names outside the system code page (a
user folder such as `C:\Users\Zoë`) break. The loader keeps its fallbacks for a legacy code page (an older
`rom_path`), but it is not rewritten to the wide (`W`) API for older Windows.

**Status:** Fully playable on real Windows 10 / 11 hardware (NVIDIA and AMD GPUs verified). Release
zips are named `ALBW-windows-v<version>.zip` (`-experimental.zip` up to v0.6.1; the one-click updater
accepts both names).

## How it works

The Windows version runs the same game program as Linux: `albw` in the package is the Linux
32-bit build (ELF), and `ALBW.exe` (`windows/loader.c`) loads and starts it, like Linux's own
program loader would. Nothing in the game is compiled twice, so Windows gets every fix as soon
as Linux does.

Why not compile the game for Windows directly: the ~26 000 decompiled game objects are built as
Linux position-independent code (GOT / PLT relocations that Windows object files cannot express),
and the build tools (`tools/link.sh`: symbol renames, wraps, the x87 and fall-through checks, the
save-state map) all work on ELF files. Porting that pipeline would take weeks; the loader bridges
ELF to Win32 directly.

What `ALBW.exe` does at start-up:

1. **Reserves the fixed addresses via a suspended child (`launch_reserved`)** before system DLLs
   (such as `apphelp.dll`) map into them: the program image (`0x08048000`), VRAM (`0x1F000000`),
   the game data (`0x30000000`), and game memory (`0x40000000`–`0x5C000000`). The game relies on
   these addresses (save states store pointers). `ALBW_NO_LAUNCHER=1` forces the in-process
   fallback.
2. **Copies the program's segments** to their addresses.
3. **Patches the stack-protector reads.** Linux code reads its stack canary from the thread pointer
   (`mov %gs:0x14, reg`); Windows has no usable `%gs`. The ~12 000 reads are rewritten to read a
   constant from Windows' shared user page (`0x7FFE026C`); the one write becomes no-ops.
4. **Fills the program's imports** (its PLT / GOT slots) with Windows implementations (`build_windows.sh`
   verifies every non-weak `UND` import is covered):
   - `SDL_*` from `SDL3.dll` (official 32-bit MinGW build);
   - zlib, statically linked into `ALBW.exe`;
   - the C library, pthread and POSIX functions: the `lx_*` functions in `loader.c`, keeping Linux
     structure layouts and constants (glibc's `struct stat`, `O_CREAT = 0x40`, a 24-byte
     `pthread_mutex_t`, 32-bit `time_t`, WaitOnAddress mutexes/condvars tolerant of stray unlocks,
     FLS thread-exit destructors, atomic `pread`, ...).
5. **Runs the program's constructors and `main`.**

Differences between Linux and Windows code that the loader bridges:

- **OpenGL calling convention**: Windows GL functions are `__stdcall` (they pop their own
  arguments); the game calls them as `cdecl`. `SDL_GL_GetProcAddress` returns a small thunk per
  function that restores the stack pointer after the call (`gl_thunk`).
- **Struct returns**: Linux code expects a function returning a struct to pop the hidden result
  pointer; MinGW code does not. `SDL_GetGamepadGUIDForID` / `SDL_GetJoystickGUID` go through
  adapters (`SRET1`).
- **Stack alignment & commit**: Linux code may assume a 16-byte aligned stack; every call from
  Windows code into the game (thread starts, the audio callback, `qsort`, constructors, `main`)
  goes through `call_elf`, which aligns it. `ALBW.exe` is linked with `--stack=0x200000,0x20000`
  (128 KB initial commit) so large Linux stack frames never skip a guard page.
- **Image base & ASLR**: `ALBW.exe` is linked with `--image-base,0x02000000 --dynamicbase --nxcompat
  --large-address-aware` so ASLR stays clear of the `0x00100000..0x007FFFFF` 3DS code address range.
- **Hybrid GPUs**: `ALBW.exe` exports `NvOptimusEnablement` and
  `AmdPowerXpressRequestHighPerformance` so hybrid-GPU laptops prefer the discrete GPU.
- **Thread-local variables**: the native layer of the Windows variant is built with
  `-femulated-tls` (`native/runtime/emutls.c`), and game threads pin their TLS slots at fixed
  addresses (`slot_pin_tls`) so save states reload cleanly after a restart.
- **Own stacks**: game threads run on fixed stacks (`pmem.c`); when a thread switches to one, the
  loader updates the thread's stack limits in its TEB so stack probes and exception dispatch in
  Windows DLLs accept it (`run_on_stack`).

The game program for Windows is linked by `tools/link.sh` with
`ALBW_EXTRA_CFLAGS="-femulated-tls -fno-stack-protector -DALBW_WINDOWS"` into `build/win/albw`
(objects in `build/nobj-win`). `-DALBW_WINDOWS` switches off Linux-only code in the native layer
(the NVIDIA / Wayland driver choice in `platform.c`).

## OpenGL & command-line flags

At start-up the loader asks Windows' OpenGL for its version on a hidden window. Microsoft's built-in
"GDI Generic" renderer (OpenGL 1.1: no GPU driver, virtual machines, Remote Desktop) cannot run the
game; SDL is then pointed at the bundled Mesa fallback (`mesa/opengl32.dll`, from `mesa-dist-win`).
On Windows systems with no Direct3D 12 hardware adapter (e.g. a no-GPU VM), the loader sets
`GALLIUM_DRIVER=softpipe` (slow, but works where `llvmpipe` fails pixel-format selection); with a
real D3D12 hardware adapter Mesa keeps its default D3D12 path (under Wine, Mesa keeps `llvmpipe`).

Command-line flags handled by `ALBW.exe` (and matching environment variables):

- `--rom <file>` / `--rom=<file>` (`ALBW_ROM=<path>`): use that `.3ds` file for this launch (used by RecompLauncher).
- `--software-gl` (`ALBW_SOFTWARE_GL=1`): force the bundled Mesa fallback.
- `--system-gl` (`ALBW_SOFTWARE_GL=0`): force the system OpenGL driver.
- `--console` (`ALBW_CONSOLE=1`): attach/keep a console window instead of writing `albw.log`.

## Files, updates & folders on Windows

- **ROM discovery:** `roms\*.3ds` / `*.cci` or a `.3ds` next to `ALBW.exe` is picked up
  automatically; otherwise a file dialog asks on the first start and remembers the choice in
  `%USERPROFILE%\.config\albw-port\rom_path`, or `%XDG_CONFIG_HOME%\albw-port\rom_path` when `XDG_CONFIG_HOME`
  is set (a file an older version left in `%USERPROFILE%\.config\albw-port\` is moved there on the first start;
  portable mode: `albw-data\config\albw-port\rom_path`).
- **Saves, save states, settings, screenshots:** `%USERPROFILE%\.local\share\albw-port\` and
  `%USERPROFILE%\.config\albw-port\` (same layout as on Linux). Create an `albw-data\` folder next
  to `ALBW.exe` (or set `ALBW_DATA_DIR`) for portable mode: then everything the game keeps, `rom_path` and
  `albw.log` included, is in that folder (an update still replaces the files next to `ALBW.exe`).
- **Texture packs:** place a Citra/Azahar new-hash pack in `texture-pack\` next to `ALBW.exe` (or
  set `ALBW_TEXTURE_PACK`).
- **RecompLauncher:** `recomplauncher.json` is shipped at the root of the zip.
- **Updates:** `ALBW.exe` checks for a new release on every start, in the background (off:
  `Esc > Support > Auto check for updates`, or `ALBW_NO_UPDATE_CHECK=1`). When one is out, the title
  screen says so for 12 seconds and `Esc > Support` offers `Update to vX now` (download, SHA-256
  check against GitHub's digest, swap with the old files kept in `backup-<version>\`, automatic
  rollback if the new version does not start; `VERSION` next to `ALBW.exe`), `Remind me later`
  and `Skip vX`. In a folder the game cannot write (`Program Files`) it offers `Get vX from
  GitHub` instead. More: [README Updates](../README.md#updates).
- **Log & crashes:** `albw.log` next to `ALBW.exe` (or `%USERPROFILE%\.local\share\albw-port\albw.log`
  if that folder is not writable; in portable mode `albw-data\state\albw-port\albw.log`), not written when started from a console (`--console`). On a crash
  or fatal error, the loader logs the faulting address and game stack frames and copies the log to
  the clipboard; in-game bug-report bundles are created via `Esc > Support > Create bug report`.

## Manifest, UTF-8 and the C runtime

`windows/albw.manifest` sets one thing only: `activeCodePage` UTF-8. On Windows 10
1903 and later every narrow (`A`) Win32 call and the C library then take and return UTF-8, as the game's
Linux code and SDL3 expect, so a user name or folder outside the system code page works; older Windows
ignores it, which is why 1903 is the minimum supported version. It has no `dpiAware` (SDL3 sets the window's DPI mode), no `requestedExecutionLevel` (it
would turn off the UAC file virtualization an install in `Program Files` relies on), no `supportedOS`
(it changes what version checks report to SDL3.dll and Mesa; untested) and no `longPathAware`: with it
(and `LongPathsEnabled` set), `GetTempPathA`, `GetTempPathW` and `GetTempPath2W` never return when `TMP` /
`TEMP` is longer than 260 characters (a probe on Windows 11 10.0.26300; without it they return at once,
falling back to the user's profile folder), and the loader's `lx_fmemopen` and DLLs in the process ask
for the temp path. Paths stay limited to 260 characters, as before. `tools/tests/win_resources_test.sh`
checks this, and `tools/tests/win_codepage_test.py` rejects a `WideCharToMultiByte` /
`MultiByteToWideChar` call that can run as UTF-8 (`CP_ACP`, `CP_THREAD_ACP`, a variable) with
default-char pointers or flags that UTF-8 does not allow (Microsoft documents those as failing).

`ALBW.exe` links `msvcrt.dll`, MinGW-w64's default C runtime; Microsoft documents UTF-8 code-page
support for the UCRT only. The loader's path calls through msvcrt (`fopen`, `freopen`, `_open`,
`_stat64`, `_access`, `_mkdir`, `remove`, `_unlink`) end in the `A` Win32 functions (`CreateFileA`,
`GetFileAttributesA`, `CreateDirectoryA`, `DeleteFileA`, `FindFirstFileA` / `GetFullPathNameA`), which
Windows converts with the process code page; msvcrt's own byte scans of a path (`_stat64`'s `_mbs*`
checks) are safe because no UTF-8 sequence contains `/` or `\`. `_putenv` converts with
`MultiByteToWideChar(CP_ACP, 0, ...)` (read from `msvcrt.dll`'s code). A probe built like
`ALBW.exe` (same manifest and toolchain, msvcrt) passed on Windows 11 10.0.26300 from a folder named
`José`: `argv`, `GetModuleFileNameA`, `_mkdir`, `fopen`, `_open`, `freopen`, `_stat64`, `_access`,
`remove`, `_unlink`, `_putenv` / `getenv` (as seen by `GetEnvironmentVariableW`) and the updater's
recursive delete all kept `é`, `日本` and `テスト` intact. Not tested: Windows 10 1903-22H2 (that
Windows 11 build also accepted `lpUsedDefaultChar` for `CP_UTF8`, which the documentation forbids).

## Limits

- Save states made by the Linux build do not load in the Windows build and the other way round
  (the native layer is compiled differently). In-game saves (the game's own save files) are
  shared: copy `save` between the two.
- 32-bit program: up to 4 GB of address space on 64-bit Windows (`--large-address-aware`).
- Known remaining gameplay crash: final post-boss cutscenes (issue #69; the credits and post-credits
  scene still play).

## Testing on Linux

With Wine (32-bit support) and a virtual display:

    WINEPREFIX=/tmp/wp xvfb-run -a wine build/windows-release/ALBW.exe

`ALBW_ROUTE`, `ALBW_SHOT` and the other debug variables work as on Linux (paths as `Z:/...`).

From WSL, `bash tools/tests/win_probe_test.sh` (also run by `tools/run_host_tests.sh`) builds a small MinGW
probe with ALBW.exe's manifest and runs it on the Windows host, with the loader's own code cut out of
`loader.c`: `O_EXCL` opens next to symbolic links (GitHub #122), the save format's folder walk on a junction, and,
under a user folder named `Zoë\データ`, `rom_path` written and read as `pick_rom` does (including the move of an
older one to `XDG_CONFIG_HOME`) and `albw.log` opened as `main` does (next to `ALBW.exe`, the user-folder
fallback, portable mode with its folders and XDG variables). `pick_rom`'s ROM search and file dialog and the rest
of `main` are not covered. The probe works in a new folder under `%TEMP%` (removed afterwards); `HOME`,
`USERPROFILE`, `APPDATA` and `LOCALAPPDATA` are set for the probe's process only (through `WSLENV`), and it
checks all four arrive as UTF-8. It skips without MinGW or WSL interop, and names any case it skips.

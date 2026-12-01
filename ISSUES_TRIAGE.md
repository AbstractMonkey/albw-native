# Issue triage

What each GitHub issue is, what the evidence says, and what was done. Newest work at the top of each entry.
Updated as issues are worked through. (Status: **fixed in master** = in the repository, not yet in a release.)

Last updated: 2026-12-01 (issues 19-25 pulled in, not yet worked on). Pull requests: #15 merged; #16 first commit (ARM build) merged, Thor panel commits held (GPL-derived code in an MIT part); #17 (specialised fragment programs) merged; #16 closed by its author and resent without GPL code as #18 (AYN Thor bottom panel), merged (excluded from the Windows build). Issue numbers are those of github.com/spacestate1/albw-native.

## Summary

| # | Title | Kind | Status |
|---|---|---|---|
| 27 | Crash after 12 s (Windows, RecompLauncher) | user error | USA release (log: CTR-P-BZLE). Same as 21: the popup in master explains it |
| 26 | Crash after 2 s (Windows, RecompLauncher) | user error | USA release in `roms\` (log: CTR-P-BZLE). Same as 21 |
| 25 | Option to remove the touch controls | Android request | **done in master (not pushed)**: Esc > Video > Touch controls: On / Auto / Off |
| 24 | Android: app crashes after importing the game, never opens again | Android bug | **fixed in master (not pushed)**: a bad file is now explained in a popup and deleted, so the app asks again |
| 23 | AYN Thor: two-screen layout, auto-hide touch controls | Android request | **done in master (not pushed)**: Esc > Video > Second screen (Auto / On / Off) and Touch controls: Auto. Tested on a Pixel 6 with a simulated second display; not on a real Thor |
| 22 | 21:9 / 32:9 support | request | open: widescreen is 16:9 only (`widescreen` 0/1) |
| 21 | Crash 3 s after start (Windows, RecompLauncher) | user error | USA release. Master (not pushed) now says so in a popup instead of a crash box |
| 20 | RecompLauncher support (`recomplauncher.json`) | request | **done in master (not pushed)**: `packaging/recomplauncher.json`, shipped in the zip and AppImage |
| 19 | Low FPS in cutscenes / NPC dialogue at 3x+ scale | performance | open: v0.2.19 faster overall; not looked into |
| 14 | No way to choose the game language | feature | closed 2026-11-26 (in v0.2.15 and later: Esc > File > Language, `language` line in layout.cfg, follows the computer's language) |
| 13 | Game won't start (two reports: crash, freeze) | Windows hang / crash | closed by the reporter 2026-11-26 (their copy of the game); the freeze fix is in v0.2.15 |
| 12 | Crash after file selection screen | Windows hang | closed 2026-11-26: the reporter confirms the fix works (same cause as 13 / 10 / 7, in v0.2.15) |
| 11 | Steam Deck AppImage will not open after failed .3ds import | Linux | **fixed in master**: a file the game cannot use is forgotten, with a clear message |
| 10 | Black screen after naming the file, Windows | Windows hang | same cause; fixed in master (waiting for a confirming log) |
| 9 | Version number in the AppImage | request | closed |
| 8 | Cannot start from Game Mode (SteamOS) | closed | closed |
| 7 | Cannot start the game (Windows, freeze at boot) | Windows | closed 2026-11-26: the reporter can play (boot freeze fixed in v0.2.11, the later freeze in v0.2.15) |
| 6 | Launcher and portable installation | request | portable mode done (v0.2.7); two Windows faults reported with it fixed in v0.2.17 (below); launcher window not built |
| 5 | Port does not use the dGPU on Linux | closed | closed |
| 4 | Texture pack support | request | closed 2026-11-26: done in v0.2.13 (needs a pack with the new hash) |
| 3 | 120+ FPS | request | not started |
| 2 | ARM64 Linux build | request | 32-bit ARM (armhf) build merged from pull request #16 and the AYN Thor panel from #18 (not tested on ARM by us) |
| 1 | Stereoscopic 3D with texture packs | request | not started |

## Replies to post (drafts, 2026-12-01)

Short replies to issues waiting on an answer. "Next release" = the changes in master that are not pushed yet: post
those only after the release is out.

- **#25** (touch controls): "Added for the next release: Menu > Video > Touch controls: On, Off, or Auto (hidden
  while a controller is connected). Until then: a file named `env.txt` in
  `Android/data/io.github.spacestate1.albwnative/files/` with the line `ALBW_VPAD=0` hides them." -> close after the release
- **#24** (Android crash after import): "This happens when the game file isn't the decrypted European (EUR) release:
  the app keeps the bad copy and stops on every start. To fix it now: clear the app's storage (or reinstall) and
  pick a decrypted EUR .3ds. In the next release the app says what's wrong with the file and deletes it, so it just
  asks again. The log is `albw.log` in `Android/data/io.github.spacestate1.albwnative/files/`."
- **#23** (AYN Thor): "Added for the next release: on the Thor the bottom screen goes to the bottom panel
  (Menu > Video > Second screen: Auto, On or Off; Auto uses a built-in second screen), and the touch controls
  can hide themselves while a controller is connected (Touch controls > Auto). Tested with a simulated second
  display, not on a Thor: please tell me how it works on yours. The Thor two-screen layout came in from pull request #18; which layout did you try, and on which
  version?"
- **#22** (21:9 / 32:9): "Only 16:9 so far (Esc > Video > Widescreen, or F10). Wider ratios need more work (things
  at the edges of the screen). Noted as a request."
- **#26, #27** (crash after 2 s / 12 s): same reply as #21 (both logs say CTR-P-BZLE, the USA release). -> close
- **#21** (crash after 3 s): "Your log says the file is the American (USA) release. Only the decrypted European
  (EUR) one works. In the next release this shows as a clear message instead of a crash. Closing; reopen if a EUR
  file fails too." -> close
- **#20** (RecompLauncher): "Added: the next release ships `recomplauncher.json` in the Windows zip and the
  AppImage." -> close after the release
- **#19** (FPS in cutscenes): "Thanks for the comparison videos. Confirmed as something to look at: the slowdown
  only at high resolution scales points at one effect used in cutscenes. Not fixed yet."
- **#11** (Steam Deck AppImage): no reply needed; waiting for the reporter since v0.2.16. Close if they don't
  answer.
- **#10** (Windows black screen): "Is this still happening on the latest release (v0.2.25)? If yes, please
  attach `albw.log` from the game folder." Close if they don't answer.
- **#6** (launcher / portable): "Portable mode works (v0.2.17 fixes). A launcher window isn't planned for now;
  RecompLauncher support is coming (#20)." Your call whether to close it.
- **#3** (120 FPS): "Noted. Not started yet." (first reply on the issue)
- **#2** (ARM64): "A 32-bit ARM build (armhf) and the AYN Thor panel came in from #16 / #18. 64-bit ARM isn't
  done." Also answer @cerroverb's question about the Ghidra output (yes / no is your call).
- **#1** (3D / texture packs): "Texture packs work since v0.2.13. Stereoscopic 3D isn't started." (first reply)

## Checks before v0.2.26 (2026-12-01)

- Linux: links; fake USA file -> exit 3 with the FATAL line; 40 s boot with the EUR ROM, 1440 frames, no errors.
- Android: the APK has every change (tests on the Pixel 6 above).
- Windows: zip builds (VERSION, recomplauncher.json inside). Not run: Wine here cannot make an OpenGL window
  ("No matching GL pixel format", software GL too), so the popup / exit 3 / `--rom` are checked by reading the
  loader only (`_exit` -> `lx__exit`; ALBW.exe passes the child's exit code on).

## RecompLauncher support (issue 20, master, not pushed)

- `packaging/recomplauncher.json` (checked against the launcher's schema): asks for the decrypted EUR .3ds / .cci,
  starts `ALBW.exe` or the AppImage with `--rom <file>` and `ALBW_DATA_DIR={data}`, backs up the save folder and
  layout.cfg / input.cfg, opens the save and log folders, explains exit code 3.
- Shipped at the top of the Windows zip (`windows/build_windows.sh`) and at the AppImage root
  (`tools/make_appimage.sh`).
- `ALBW.exe --rom <file>` added (windows/loader.c), as the AppImage already had.
- AppRun keeps its remembered-ROM file and log under `ALBW_DATA_DIR` when that is set.
- Not done: settings in the launcher (layout.cfg is `key value`, not INI/TOML/JSON); not tried in the launcher
  itself (its Developer tab can check a build folder). The release AppImage's file name has the version in it;
  the launcher is said to match any `.AppImage` entry to the installed file, to check.

## Second screen (issue 23; master, not pushed)

Android: `layout.cfg` `second_screen auto|on|off` (default auto), Esc > Video > Second screen. Java
(packaging/android/java/.../SecondScreen.java) shows a Presentation with a SurfaceView on a presentation display
(auto: built in, i.e. maker AYN / model Thor or Display type internal; on: any), the game draws the bottom screen
into it through an EGL window surface on its own context (native/platform/screen2.c); the window shows the top
screen alone, the panel's touches are the stylus. Started on the bottom panel: moved to the main display once
(RestartActivity). The approach follows doctor-utsugi/smz3-universe (no code taken: that repo has no license).
Tested on the Pixel 6 with Android's simulated display (overlay 1240x1080): bottom screen there, top screen alone
on the phone; display removed and added while running; Auto ignores the simulated display. Not tested: touch on
the panel (the simulated display has none), a real Thor. Needed tools/gen_stubs.py to know libandroid / libEGL
(the first APK stubbed ANativeWindow_fromSurface and stopped).

Issue 24 checked on the phone: a fake USA file gives the plain popup, the app's copy is deleted, the app closes.

## Touch controls setting (issues 25, 23; master, not pushed)

`layout.cfg` `touch_controls on|off|auto` (default on, as before), Esc > Video > Touch controls (Android builds
only). Auto hides them while a controller is connected (`input_pad_count`) and brings them back when it goes.
Hidden, the bottom screen still works as the touch screen and Back opens the menu. `ALBW_VPAD=0` still hides them
always. Tested on the phone: On -> Auto -> Off in the menu, the controls disappear, saved in layout.cfg. Auto with a controller not tried.

## Wrong game file popup (master, not pushed)

`native/sdk/fs.c` `rom_reject`: a game file the port cannot use (USA, Japanese, another game, encrypted, cut off,
not a 3DS file) now gives a plain popup ("This is the American (USA) version of the game. It won't work. Use the
European (EUR) version ..."), forgets the file and quits with code 3. No crash box after it (Windows: `_exit`;
AppRun skips code 3). On Android the app's copied `rom.3ds` is deleted (issue 24). `ALBW_NO_POPUP=1` skips the
popup (tests). Tested on Linux with fake USA and encrypted files (exit 3, popup waits); Windows loader only
compiled, not run.

## New issues (pulled in 2026-12-01, v0.2.25)

- **#24 Android crash after import.** `native/platform/android.c` `choose_rom` copies the chosen file to
  `<data folder>/rom.3ds` once and, on later starts, only checks that this file exists and is over 16 KiB (`file_ok`). If
  the file is the wrong release, encrypted or not a 3DS image, `fs.c` `ROM_FATAL` stops the game, but `rom_forget` only
  removes `.config/albw-port/rom_path` (the desktop setting), not the copy. So every start loads the same bad `rom.3ds`
  and crashes, which fits "the app takes 1.14 GB and does not open anymore". Possible fix: on Android, have `ROM_FATAL`
  delete the copied `rom.3ds` too (or check the title ID before copying). The data folder is the app's external files
  folder (`Android/data/io.github.spacestate1.albwnative/files`), where `albw.log` is written, and it is in logcat (tag
  `albw`). Reporter's ROM not yet known; the commenter's question (European/decrypted?) is the likely cause.
- **#25 / #23 touch controls.** `native/platform/vpad.c` `vp_enabled` reads only `ALBW_VPAD`. Asked for: a menu toggle,
  and hiding the pad on its own when a controller is connected (#23, AYN Thor). #23 also asks for a two-screen layout on
  the Thor (its second panel: PR #18).
- **#22 ultrawide.** `layout.c` / `platform.c`: `widescreen` is on/off, with a 16:9 top screen (`LAYOUT_WIDE_TOP_W`,
  `albw_ws_factor`). 21:9 / 32:9 would need a choice of widths and checks for objects culled or drawn off the old edges.
- **#21** is the USA release: the log ends with the clear "only the European one (CTR-P-BZLP) works" message. Nothing to fix.
- **#19** cutscene / dialogue slowdown that grows with the resolution scale: probably a full-resolution pass (depth of
  field, blur or the text-box effects) used only in those scenes. Needs a profile at 5x in a cutscene.
- **#20** RecompLauncher: a JSON manifest in releases; reviewing what the linked agent file asks for comes before any change.

## Old save states after an update

A save state (F6) holds the program's own stacks, so an update that changes those functions cannot load it ("... was
running and changed in this build"). This happened with v0.2.15. Game saves (the in-game save) are not affected. To
recover: start the version that made the state (the previous release; locally `build/albw-oldstates`), load it (F7), save
in the game, then continue from that save in the new version.

v0.2.18 refuses v0.2.17 states in the same way: it builds the hand-fixed decompiled code with other compiler flags
(BOOT_LOG 182), so those functions all changed. Tried on Linux with two states: refused with the message above, and the
game carried on.

## Steam Deck: starts in desktop mode, not from Steam (user report, 2026-11-26, v0.2.10 and a source build)

"Error: No suitable fusermount binary found on the $PATH ... Cannot mount AppImage". Steam started the game in its
runtime container (pressure-vessel), which cannot mount an AppImage, so nothing of the port ran. Reproduced with Valve's
SteamLinuxRuntime_sniper on an Arch container. Fixed (2026-11-27, v0.2.19 AppImage replaced): the AppImage's start-up
stub now unpacks and runs when it cannot mount, and AppRun finds the container's 32-bit libraries and keeps its library
path (it stopped with "This game needs the 32-bit C library and 32-bit OpenGL" once past mounting). Verified under the
same container tool, desktop and Game Mode variables. Not confirmed on a real Steam Deck.

## The Windows freeze family (issues 7, 10, 12, 13)

**Reports.** Windows 10/11, NVIDIA RTX 3050/4060/5070 Ti, AMD RX 550/6600/9070 XT: the game starts, shows the title and the
file select, and after a file is chosen (some reports: after about a minute of play) the window goes black / "not
responding". albw.log from #10 (v0.2.13), #12 (v0.2.14) and #13 (v0.2.14) show the same picture at the watchdog sample:

- the window thread is fine until the game stops answering; "NOT RESPONDING" first at 62 s (#10, #13) or 122 s (#12);
- the game's main thread waits in `sched_acquire` (called from `plat_end_frame`): it wants the application core back
  after presenting a frame;
- every other game thread is in `arb_wait` (a CriticalSection / light event), or asleep in `sleep_ns`; none is running.

**Cause (found 2026-11-25).** The game threads are scheduled one at a time per core (native/sdk/os.c, app-core
scheduling): a running thread owns a token, handed on when it blocks or ends. A thread's end runs a pthread key destructor
(`thread_finished`) that gives the token back. The Windows loader's `pthread_key_create` ignored the destructor
(`FlsAlloc(NULL)`), so on Windows a game thread that finished kept the token for ever and all the others waited. This
matches the freeze arriving when the game loads the save (loader threads end), and it is why Linux (glibc runs key
destructors) and Wine under light use looked fine.

**Fix.** `windows/loader.c`: `lx_key_create` now passes an FLS callback per key that calls the game's destructor on thread
exit (24 keys). Also added: `albw_sched_dump` (native/sdk/os.c), printed by the watchdog when a window stops responding:
which game thread holds each core, the ready lists, and every thread's state, so a remaining freeze can be told apart.

**Verified in the Windows 10 VM (2026-11-25).** Self-test `ALBW_SELFTEST_THREAD=1` (native/sdk/os.c: start a game thread that
ends at once, then sleep): with the fixed loader the main thread gets its core back ("OK"); with the old loader (same game
program, `FlsAlloc(NULL)`) the dump shows the ended thread still RUNNING on core 0 and the main thread "ready" for ever,
which is the user logs' picture. (The first fixed build also had a bug of its own, caught in the VM: the new dump needed
`pthread_mutex_trylock`, which the loader lacked; and running the C runtime's own key destructors killed the game at
boot, so only the game's `thread_finished` destructor is run.)

**To confirm.** A user log from the next Windows build. If a freeze remains, the new "albw: sched:" lines show who holds the
core.

## #13 second report: crash in `func_001E06D0` (user vi7ual, v0.2.14, RTX 4060)

`CRASH 0xc0000005 at func_001E06D0+0x317`, eax 0x54, edi 0, right after the audio start-up line (before the renderer is
ready). The code: `edi = func_001E1228(param_1, &local, 0)` returned NULL, then `[edi+0x58]` is read. `func_001E1228` is the
resource-slot allocator used while loading an `Archive/<name>` entry (it fills a record from a pool / heap); NULL means the
pool or heap could not give one. Not reproduced. Possibly the same family (a thread-ordering problem on Windows, where the
scheduler token was never returned) or a memory-range problem on that PC. Open; check again after the thread-exit fix.

## Reports after v0.2.15

- #7 (toxicground, RX 9070 XT): "now finally i can play the game". The thread-exit fix is confirmed on a real PC.
- #13 (NEONZARIN, RX 550): v0.2.15 works with `--system-gl`; saving and loading work. Reports low frame rates and input lag
  at 3x resolution, and unexplained crashes. PR #17 lowers GPU load (below); a log is needed for the crashes.
- #13 (vi7ual, RTX 4060): the same start-up crash in `func_001E06D0` on v0.2.15. Likely cause found: the loader's `pread`
  was lseek + read on the one ROM descriptor, so game threads loading at once could get each other's data (BOOT_LOG 168).
  Now one operation; the failed load also names the archive, and a cut-off dump is reported. **Verified in the Windows VM**
  (`ALBW_SELFTEST_PREAD=1`, four threads reading the ROM at once): old loader 7272 of 16000 reads wrong, new loader 0.
  Not yet confirmed by the user.

## #6: portable mode and save states on Windows (NEONZARIN, 2026-11-26, v0.2.16)

- **Crash loading a save state after a restart** (`ss_park`). Cause: the Windows build emulates thread-local
  variables, whose addresses differ in every run, and a state holds such addresses on the saved stacks. The game
  threads' variables now sit at fixed addresses (native/sdk/os.c `slot_pin_tls`). Verified in the Windows 10 VM:
  v0.2.16 crashes on the load, the fixed build loads the state of the earlier run and saves and loads again. States
  saved with earlier Windows builds still cannot be loaded after a restart.
- **"cannot create the save directory (Permission denied)"** when started from a command prompt (their screenshot).
  Cause: `mkdir` of a drive or a drive root answers "access denied", not "exists" (windows/loader.c `lx_mkdir`).
  Reproduced in the VM from a prompt at `C:\`, and fixed.
- **Lower frame rate after loading a state**: not looked into.
- Seen in the VM, in v0.2.16 and later alike: a crash line is logged after the window closes (a thread of an unloaded
  library at exit). Harmless to saves; not fixed.

## PR #17: specialised fragment programs

Merged. On this PC (AMD Vega 10, scripted new game, 2x) screenshots at five points are identical with and without it
(`ALBW_NO_SPEC=1`), and GPU busy time fell from 68 % to 38 %.

## #12 / #13 (NEONZARIN) details

- #12: `exception 0x406d1388` in the log is the debugger "set thread name" exception: harmless. The freeze is the family above.
- #13 comment (RX 550, v0.2.14): the same freeze; the AMD GPU is not the cause.

## #14 language

The port always reported English (`cfg_block` 0x000A0002). Now (native/sdk/services.c, `cfg_language`): `ALBW_LANGUAGE`
(unchanged, any code 0-11), else a `language <fr|de|it|es|en|0-11>` line in layout.cfg, else the computer's language
(`LC_ALL` / `LC_MESSAGES` / `LANG`; the Windows loader sets `LANG` from the user's locale), else English. The EU game has
English, French, German, Italian and Spanish; anything else becomes English. The setting is read at start-up (restart to
change). Menu entry: Esc > File > Language (saved as the `language` line of layout.cfg, used after File > Reset game); README "Language".

## #11 Steam Deck: AppImage will not open after a failed import

The reporter gave a .3ds and the program crashed; both v0.2.9 and v0.2.10 then fail to open. A commenter asked which ROM
(it has to be the decrypted European dump). The AppImage remembers the chosen path; a bad choice (wrong region, encrypted)
leaves a stored path that fails every time. Needs the log (`~/.local/state/albw-port/last-run.log`) and the file's SHA-1.
**Fixed in master:** the game now names the problem (another game, American / Japanese release, encrypted, not a 3DS image) and forgets the remembered file, so the next start asks again (native/sdk/fs.c `rom_forget`). The reporter's own cause is still unknown.

## Older / request issues

- #7 (Windows, freeze at boot): the boot freeze was the SRW lock bug (v0.2.11); later logs show the thread-exit freeze above.
- #6: portable mode exists (folder `albw-data`); a launcher window is still open.
- #4 / #1: texture packs work since v0.2.13 (Citra/Azahar new-hash format); stereoscopic 3D not started.
- #3: 120 fps interpolation not started. #2: ARM64 not started.

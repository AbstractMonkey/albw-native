# UI baseline

Every way a player reaches the port's UI and the game's own menus, on each platform, and how each one is
tested. Its purpose is that a UI change cannot quietly take away the only way to reach something. Read
`AGENTS.md` section 10 for when to run what.

**Automated:**
- `native/platform/test/ui_reach_test.c` checks Android touch reachability.
- `native/platform/test/ui_menu_check.py` checks the Esc menu items and the default bindings.

Both run in `tools/run_host_tests.sh`, so CI runs them on every PR. Everything else in this document is
checked by hand, using the checklist in section 5.

## 1. The ways in

| What | Keyboard | Controller | Android touch |
|---|---|---|---|
| Esc menu (port settings) | Esc, F1 | Guide, L3 | MENU button; Back gesture/key (also with the controls hidden) |
| Bottom menu (single-screen, past the title) | Tab | R3 | SCREEN button (landscape) |
| Other screen (single-screen: title, a bottom screen shown by hand) | Tab | R3 | SCREEN button (landscape) |
| Bottom screen itself | mouse on it | game cursor (bottom menu) | finger on it (stylus) |
| Items menu (single-screen, Esc menu > Screens > Open Items with: Start, the default; only in the field, where the game's own Items page can open: not at the title, in cutscenes or dialogue, with the item strip open or a finger on the bottom screen) | Return (Start); Start or B closes it | Start; Start or B closes it | START; START or B closes it |
| Map and Gear pages (single-screen, from the Items menu: L / R turn Items, Map, Gear and round again; PR #173) | Q / W (L / R) | L / R | L / R |
| Game's Pause menu | Return (Start); single-screen with Open Items with: Start: Select | Start; single-screen with Open Items with: Start: Back/View (Select) | START; single-screen with Open Items with: Start: SELECT |
| Select | Right Shift, Backspace | Back/View | SELECT (single-screen with Open Items with: Start, Select acts as the game's Start: the field does not use Select; while the Items menu is open, Select does nothing) |
| Item strip (single-screen quick items) | E / R (ZL / ZR) | ZL / ZR | none (the 3DS has no ZL/ZR; touch uses the bottom screen) |
| Single-screen mode on/off | F9 | Esc menu > Screens | Esc menu > Screens |
| Save / load state | Esc menu > File (and the F-keys) | Esc menu > File | Esc menu > File |
| Game language | Esc menu > File > Game language > Restart | same | same |
| Menu language from the title screen, by mouse or finger alone (nothing to read) | mouse: click the globe with the language's name in the window's corner: the list of languages; with a keyboard Esc, the key it names, opens the menu (next row) | L3, which it names too with a controller connected, opens the menu (next row) | tap the globe |
| Menu language | in the Esc menu: Up from the first row (from anywhere: Tab, then Up), Enter; or click the globe at the top right; or File > Menu language (the row has this English name in every language) | Up from the first row (from anywhere: LB or RB, then Up), confirm; or File > Menu language | tap the globe; or File > Menu language |
| Name box (the game's name entry, a new file); with the game language Arabic, its Arabic letters show first | type the name, with the accented letters the game's font has (an Arabic keyboard layout types Arabic); Tab switches Arabic / Latin letters (Arabic only); Return OK, Esc cancel | Up/Down change the letter, Right/A add, Left/B delete, Y switches Arabic / Latin (Arabic only), Start OK, Back cancel | tap the letters; the عربي / ABC key switches (Arabic only) |
| On-screen controls on/off/auto | – | – | Esc menu > Screens > On-screen controls |
| Cancel a binding that waits for its key or button (Esc menu > Controls) | Esc, or a mouse click | B (east) while a key is wanted; while a button is wanted every button binds: Esc or a mouse click | Back |
| Recover from a bad binding | Esc menu > Controls > Reset bindings, opened with F1 or Esc (both are ordinary bindings: if both were cleared, delete their lines from `input.cfg`) | Guide / L3 (also bindings) | MENU button, Back |

**Portrait (Android), while the on-screen controls show and there is no second display:**
- Both screens show, stacked above the controls; this overrides single-screen mode.
- There is no SCREEN button, because both screens are already up.
- With the controls hidden (Off, or Auto with a controller), single-screen mode stays in effect.

**While a finger holds A, B, X or Y (Android; `vpad_test.c`):** the four buttons keep their place when the screen
mode changes in the same window size, for example when another finger opens SCREEN, so the finger does not press
a neighbour. They take the new mode's place when the last such finger is up. A rotation or resize lays them out
anew. Until then a button, mostly Y, can lie partly on the bottom screen; a new finger there is the stylus.

## 2. Android on-screen controls (automated: `ui_reach_test.c`)

### 2.1 What is covered
- **Sizes:** 15 window sizes in both orientations:
  - phones from 5:3 to 21:9, including low resolutions and a 21:9 4K screen;
  - 4:3 and 16:10 tablets;
  - a foldable's inner and outer screens;
  - a square window.
- **Two-screen modes:** every layout preset, both ways round, with and without widescreen. Custom is
  checked with the rectangles it starts with; a player's own Custom rectangles are not covered.
- **Single-screen modes:** the top screen up, the bottom screen up, the bottom menu open, and a second display.
- **Hidden controls:** Off, Auto with a controller connected, and `ALBW_VPAD=0`.

### 2.2 Rules (each case)
| Rule | Requirement |
|---|---|
| R1 | Every control is present: L R A B X Y SELECT START MENU and the circle pad. SCREEN is present in single-screen landscape without a second display, and absent elsewhere. |
| R2 | A finger on a control's centre gets that control: not a neighbour, and not the bottom screen. The bottom screen wins a touch, so a control drawn over it cannot be pressed. The tap, sent as finger events, gives the input the label promises (START sends Start, MENU opens the menu) and nothing else. |
| R3 | The circle pad's centre gets the pad. |
| R4 | Every control lies fully inside the window. |
| R5 | Each touch area, measured through the hit test across the control's centre (its forgiving edge, the circle pad, nearer buttons and, where R2 holds, the bottom screen included, as a finger touching down sees them) and inside the window, is at least 4.5% of the window's short side each way. |
| R6 | The bottom screen is shown where the mode shows it (every two-screen preset but Top only, portrait, the bottom screen up, the bottom menu open; not with the top screen up or a second display), and there it takes a finger at its centre. |
| R7 | Portrait: no button covers either screen (the circle pad is held to R2 and R3). |
| R8 | Hidden controls: none are drawn, and Back still opens the Esc menu. |
| R10 | The title screen's globe is there, with the language's name whole, clear of the title's texts; where a camera's cut-out, the system's gesture edges or, in landscape, the bottom screen leave no room for the name, the globe alone. Without a cut-out or gesture edges, the name is at least as large as the menu's rows upright and with one screen (sideways the longest, Português (Brasil), may be smaller); beside such edges a small phone may show a smaller one rather than none. On an upright phone (360 dp and wider, 16:10 or longer, the controls on, no such edges) it has its full size in every language, and with a controller the key beside it. (All at a menu size of 100% and without integer scaling, as the test draws it: a top screen that integer scaling makes smaller, as on 1080x2400, has less room, and the name can be smaller than the rows and without the key.) It is no larger than the prompt's letters, except where 13 dp (0.30 of a finger) or the menu's rows are. Its touch area is inside the window, meets R5's minimum and takes no touch from any control, from the prompt ("Press A") or from the bottom screen; only a bottom screen as high as the window, or a small window with a cut-out or gesture edges, loses a corner to it. |

**Over all cases:**

| Rule | Requirement |
|---|---|
| R9 | No control loses touch area. For each control, the test counts the points of a 4 px grid where a finger touching down gets it (the bottom screen first, as on a phone), adds them up over every case, and counts the cases where it gets none. Both must match `area_pin[]` in the test. Less area, or more cases with none, fails as a break: a change took touch area from that control, even where the control was already in a known gap. More area, or fewer cases with none, fails until the pin is raised to the new values. Lowering a pin to make a change pass needs the owner's agreement, as a bigger known gap does. |

R9 is there because R2 and R5 do not look at a control whose centre is already in K1. In the PR #145 review, a
smaller A B X Y diamond left B with no touch area at all in Picture-in-picture at 1920x1080 and 1280x720, and
the test passed.

### 2.3 Known gaps (allowed by the test until fixed)
| Id | Gap | Findings | Since |
|---|---|---|---|
| K1 | Landscape with the Side by side, Large top, Picture-in-picture or Bottom only presets: the screens fill the width, so some controls sit over the bottom screen and cannot be pressed. Depending on the preset and size, any of them can be: the face buttons, L, R, SELECT, START, MENU or the circle pad. The Back gesture still opens the Esc menu. Only findings where the bottom screen takes the finger count as K1. | 699 | before #133 |
| K2 | Foldable inner screen, portrait: the SELECT and START touch areas are about 10% short of the R5 minimum. | 68 | before #133 |
| K3 | Landscape, where the side bar is narrower than the A B X Y diamond and moving the diamond in would put the touch area of one of its buttons on the bottom screen: A is drawn up to 18% of its width past the right edge (R4). The part inside the window still presses it. It happens with Side by side, Large top, Picture-in-picture and Bottom only on nearly every shape, with the default and Custom layouts on square, 16:10, 5:3 and 16:9 windows, and in single-screen mode with the bottom screen or the bottom menu up on 16:9 and squarer windows. Shrinking the diamond to fit costs other buttons touch area (PR #145 review). Everywhere else (Top only, the top screen up, a second display, a bottom screen clear of the four touch areas) the diamond is moved in and A is whole. | 257 | before #133 |

The test fails on any finding outside this list, and when a gap has more findings than its count: a change
that moves more controls into a gap fails. It also fails when a known gap, or any rule, preset or control it
lists, stops occurring, or its findings drop below its count (lower the count here and in `known[]`), so the
list only shrinks.

`known[]` also holds a digest of each gap's findings: the case and the finding, without its numbers. With the
same count but other findings (a change that fixes some and breaks as many), the test fails. When a fix lowers
a count, the test prints the new digest to put in `known[]`. Before you put it in, run the test with
`UI_REACH_LIST=1` before and after the change and diff the two lists: the new list may only lose lines.

## 3. Esc menu (automated: `ui_menu_check.py`)

The menu is checked twice, as the desktop build and as the Android build. Each of these items must be
added with no condition: not commented out, not under an `if`, `else`, loop, `?:`, an earlier `break` or
`return`, or a preprocessor condition other than the platform's own. The script tests its own parser on
these forms before it reads `menu.c`.

| Section | Items |
|---|---|
| File | Resume, Save state, Load state, Menu language, Game language, Reset game, Quit |
| Display | Resolution, Widescreen, Brightness, UI scale |
| Screens | Single-screen, Layout preset; Android: On-screen controls, Second screen |
| Controls | Volume, Target device (Keyboard / Controller: the device Reset bindings acts on), Reload input.cfg, Reset bindings |
| Support | Check for updates, Bug report, Version |

## 4. Default bindings (automated: `ui_menu_check.py`)

**Keyboard:** MENU, QUIT, SCREEN, Start, Select, A and B must each keep a default key.

**Controller:** MENU, SCREEN, Start, Select, A and B must each keep a default button.

A default counts only if it binds something: not empty, `none` or `NULL`, and the last initializer of the
entry wins, as in C. `input_test` loads the defaults through `input_set_config`, which rejects a key or
button name that does not exist.

## 5. By hand (before each release, and where `AGENTS.md` section 10 requires it)

`AGENTS.md` section 10 says which changes need these steps. On the Pixel 6 or another phone, without a controller:
1. **Landscape, two screens** (Esc menu > Screens > Screen layout: "Default (top above bottom)"): check every on-screen button responds, and the stylus works on the bottom screen.
2. **Landscape, single-screen:**
   - SCREEN shows the bottom screen at the title, and opens the bottom menu in the field.
   - Tap an item, then return to the game.
   - In the field, START opens the Items menu and pauses; START or B closes it. SELECT opens the game's Pause menu.
   - Set Esc menu > Screens > Open Items with to Tab / right stick: START opens the Pause menu again. Set it back to Start.
3. **Portrait:** both screens show, and every button responds. The Esc menu's texts are about as large as those of Android's
   settings, in landscape a little smaller. Make Android's font size larger and come back: with the menu open its texts
   follow within a second, and the selected row is still in view. Hold a finger on a row, turn the phone, lift it: nothing happens.
   Under Display, swipe up with the finger beginning on the Brightness slider: the list scrolls, Brightness stays. Move it
   sideways there, or tap the track: Brightness follows.
4. **MENU and Back:** each opens the Esc menu. Close it with a tap.
5. **Controls hidden:** set On-screen controls to Off, then use Back to open the Esc menu and turn them On again.
6. **Language:** set Game language to Arabic, then Restart. Check the text, then switch back.
   - With Menu language on Auto the menu is Arabic then too. Bring it back to English with the globe, without reading.
   - At the title, tap the globe: the list of languages opens. Tap beside it: the title is there again and the game has not
     started. Tap the globe again, choose a language: the menu is in it. Close the menu: the title is there and the game has not
     started. In landscape and portrait, clear of every button and of the camera; on a phone with a cut-out also upright in Portuguese (the longest name).
   - With Arabic, start a new file. In the name box, type an Arabic name with the keyboard, then with the controller's Arabic letters. It shows joined, right to left. Check it on the file's name bar and in dialogue.

With a controller, on desktop and on Android:

7. **Esc menu:** Guide or L3 opens it. On a phone: select Save state slot, hold a finger on Save state, change the slot with the D-pad, lift it: nothing is saved.
8. **Bottom menu:** R3 opens it. Walk the bottom menu with the D-pad and A, and close it with B or R3.
9. **Item strip:** ZL / ZR open the strip. Choose an item, then cancel.
10. **Bindings:** rebind a button in Esc menu > Controls, then Reset bindings.

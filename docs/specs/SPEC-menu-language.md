# SPEC: The Esc Menu in Every Supported Language

| | |
|---|---|
| Status | **Rev 3 (2026-12-22): the review by another model family is answered (section 14). Admitted by the owner during the feature freeze on 2026-12-22. PR 1 (#198) and PR 2 (#200) are merged, their reviews answered (14.2 to 14.6); PR 3 is built on them, with the corrected English texts (14.7); its reviews are answered (14.8, 14.9); the row's English name (14.11, 14.13)** |
| Base | branch `menu-event-order`, on `origin/master` @ `6408ed38` |
| Asked for by | GitHub issue #193 (a Chinese-speaking player) and the project owner: the Esc menu in all in-game languages, easy to change for someone who cannot read an English menu |
| Related | [SPEC-player-names-i18n.md](SPEC-player-names-i18n.md), [UI-BASELINE.md](../testing/UI-BASELINE.md), [AGENTS.md](../../AGENTS.md) sections 1, 2, 6, 10; for translators: [GLOSSARY.md](../../translations/menu/GLOSSARY.md), [STYLE-GUIDE.md](../../translations/menu/STYLE-GUIDE.md) |
| Decision owner | Sean |

Paths are relative to the repository root. Line numbers are for `6408ed38` and drift: when they disagree, go by the
named symbol. *(verified)* means read in this checkout or run for this SPEC. *(measured)* means run with
`msdf-atlas-gen` 1.4.0 and the repo's own packer. *(estimate)* means neither. "dp" is the menu's own unit
(`UiMetrics.scale` pixels).

## 1. What the player gets

- The Esc menu, and everything else the port draws in the game window, in English, French, German, Italian, Spanish,
  Arabic, Brazilian Portuguese and Simplified Chinese.
- It starts in the right language by itself for most people: the game language they chose, else the language of their
  computer or phone.
- A globe button with the current language's own name, at the top right of the menu on every section. It opens a list
  where each language is written in its own script. A choice applies at once, with no restart.
- The way out of a wrong language is the way in: same button, same place, same list, same order, in every language.
- A mouse or a finger alone is enough: a small globe on the title screen opens that list (question 3; PR 4). Past the title,
  opening the menu still takes a key, a controller button or, on a phone, a finger.
- Logs, the bug report and the config files stay in English.

**Decided before this SPEC:** D1 own setting, Auto by default; D2 the globe and the picker; D3 a Chinese font with
only the characters needed; D4 plain text files and a host test; D5 logs and reports in English; D6 correct Arabic.
Neither the research nor the reviews found a reason to change any of them.

## 2. Facts the design rests on

- **All port text goes through one path.** `ui_font_glyph` (`native/platform/ui_layout.c:150`) knows Inter's 171
  glyphs and answers `?` for the rest; `ui_text_width_n` measures, `ui_text_mode_n` draws. Only Name Entry shapes
  Arabic (`rtl_visual_line`, `native/arabic/hooks.cpp:596`), through its own `ui_text_u16`. *(verified)*
- **About 520 different texts** are drawn in the window (6 sections, about 82 labels, 75 values, 78 help texts, 68
  notes, toasts, legends, cards), 76 with a `%` *(counted by script, approximate)*.
- **The code reads its own English text**, so a translation alone would break it *(verified)*:
  - a toggle is green when its value is `"On"` or `"Smooth"` (`menu.c:2758`, `:2763`);
  - a slot is empty when its text is `"empty"` (`menu.c:1021`, `:1798`);
  - a save-state toast is red when the note holds "cannot", "fail" or "no " (`ui_draw.c:746`);
  - **the bug report is built from the menu's rows** (`qol_plat.c:636-650`): in a Chinese menu it would be Chinese.
- **Texts are glued from pieces** (`menu_scope_suffix`, `"Particles %s"`, `"%s: save here%s"`), which cannot be
  translated.
- **Buffers are short in bytes:** labels and values 96 (`menu.c:2571`), notes 160, toasts 48 / 64 (`ui_draw.c:656`),
  and a dozen locals (6.4). A Chinese character takes 3 bytes, an Arabic letter 2, and `snprintf` cuts inside one.
- **The header is the only strip seen on every section in every style** (`ui_layout.c:444`). The longest own name with
  globe and padding needs 158 dp and fits beside X in 60 modelled windows, 320x240 at 150% included *(computed)*.
- **Save states do not hold the platform code** (`tools/gen_ssmap.py`, `EXCLUDE`), but they do hold `sdk/services.o`
  with `cfg_language`'s cache, `albw_arabic` and `albw_files_lang`. Auto must not read those, or loading a state could
  change the menu's language. The menu's language itself, its tables and atlases are in no state. *(verified)*
- **The computer's language, as the game reads it, is not good enough for the menu:** on Windows the loader sets
  `LANG` from the regional format (`windows/loader.c:2788`), on Android nothing sets it, and `LC_ALL=C` ends the
  search (`native/sdk/services.c`, `cfg_language`). *(verified)*
- **The name box follows Inter.** `name_chars_test.c` demands that every letter both stock fonts *and* the box's font
  have may be typed, so new letters in Inter widen the player-name rule (5.1). *(verified)*

## 3. The setting and Auto

### 3.1 Setting

- `layout.cfg`: `menu_language auto|en|fr|de|it|es|ar|pt|zh`, written next to `language`. Missing or unknown value:
  `auto`. It is read with the same first-two-letters rule as `language` (`layout.c:663`), `chinese` and `portuguese`
  included.
- `LayoutConfig.menu_language`: an `int` with the numbers of `LayoutConfig.language` (0 Auto, 1 English ... 6 Arabic,
  7 Portuguese, 8 Chinese).
- `ALBW_MENU_LANGUAGE=<same values>` replaces the saved setting at start-up, for tests and support. The picker still
  works and saves. An unknown value is ignored.
- An older build ignores the key and drops it when it saves. Accepted.

### 3.2 Auto

First match wins:

1. `ALBW_LANGUAGE`, when it is valid (`cfg_language_forced`) and names one of the eight. The numeric 3DS codes 1-5, 6
   (Chinese) and 9 (Portuguese) count.
2. `language` in `layout.cfg`, when it is not `system`. What the player chose counts even if the ROM or the
   translation files lack it.
3. The computer's list of preferred languages: the first entry that is one of the eight.
4. English.

| System tag | Menu |
|---|---|
| `en*`, `fr*`, `de*`, `it*`, `es*`, `ar*`, `pt*` (any country) | that language |
| `zh`, `zh_CN`, `zh_SG`, `zh_MY`, anything with `Hans` | 简体中文 |
| `zh_TW`, `zh_HK`, `zh_MO`, anything with `Hant` | not a match: go to the next entry (question 1) |
| anything else, `C`, `POSIX` | not a match |

Subtags are split at `_ - . @`; case does not matter. `Hans` beats the country.

**Where the list comes from:**
- Windows and Android: `SDL_GetPreferredLocales` (the display languages, in order).
- Linux: the environment, not SDL, which skips `LC_ALL`. Base = the first of `LC_ALL`, `LC_MESSAGES`, `LANG` that is
  set and is not `C`, `C.*` or `POSIX`. With a base, `LANGUAGE`'s entries (split at `:`) come first, then the base.
  Without one: an empty list. Unlike the game, a `C` is skipped rather than obeyed, because Steam is reported to set
  `LC_ALL=C`.

It is worked out once at start-up, and again when the player picks Auto. The game language only changes with a
restart, so nothing else can change the answer. One English log line: `menu: language fr (auto: game language)`.

**Cases the test holds** (setting `auto` unless given):

| Setting | `ALBW_LANGUAGE` | `language` | System list | Menu |
|---|---|---|---|---|
| auto | - | system | `de_DE` | German |
| auto | - | system | `zh_CN, en_US` | Chinese (the game: English) |
| auto | - | system | `zh_TW, ja_JP, fr_FR` | French |
| auto | - | system | `zh_TW` | English |
| auto | - | system | `zh_Hans_HK` | Chinese |
| auto | - | system | `ja_JP` | English |
| auto | - | system | empty | English |
| auto | - | system | `pt_PT` | Portuguese (Brazil) |
| auto | - | it | `de_DE` | Italian |
| auto | - | en | `zh_CN` | English (chosen on purpose) |
| auto | - | zh, files missing | `en_US` | Chinese |
| auto | - | de, USA ROM | `en_US` | German |
| auto | `ar` | fr | `de_DE` | Arabic |
| auto | `9` | system | `de_DE` | Portuguese |
| auto | `ru` | fr | `de_DE` | French |
| auto | `xx` | system | `de_DE` | German |
| en | `ar` | fr | `zh_CN` | English |
| zh | - | system | `en_US` | Chinese |

Linux list: `LC_ALL=C` + `LANG=es_ES.UTF-8` gives `es`; `LANG=de_DE` + `LANGUAGE=fr:en` gives `fr, en, de`;
`LC_ALL=C.UTF-8` alone gives nothing; `LANG=C` + `LANGUAGE=fr` gives nothing.

## 4. The way in: globe button and picker

### 4.1 The button

- **Place:** directly left of X, as high as X, 8 dp gap. In every style, size and section, and never moved for Arabic.
- **Look:** globe, then the language's own name at 13 dp. Under Auto too it names the language shown. No flag, no
  "Language:", never cut. The globe is drawn, not a glyph: a ring (`ui_circle_ring`), an upright rounded outline half
  as wide (`ui_round_rect_outline`), one horizontal and one vertical line. Inter has no globe, and four shapes need no
  font.
- **Finger size with touch.** `UiMetrics.touch_px` (new) = `min(48 x display_scale, 12% of the window's short side)`
  with touch, else 0. The scale is the uncapped one: `ui_compute_metrics` caps the menu's own at 1.2 (4.4 for phones),
  where X was 43 px on a 1080x2400 phone, 16 Android dp of the advised 48. The header row (X, button, search pill)
  becomes at least `touch_px` high. The name is 0.30 of that height, down to 0.24 where the search pill would not fit
  otherwise. In the compact style the panel is at least 5.5 `touch_px` wide (a 1440 px phone needs it). On 1080x2400
  this gives 126 px, 48 Android dp, with the name at 37 px, 14 Android dp; the button and the pill fit on all
  modelled phones at the normal menu size *(computed)*.
- **Room:** the header is filled from the right: X, button, search pill, then from the left the title, then the
  section tag. What does not fit is left out, in the order tag, title, search pill, arrow (next point). While a query is
  typed, the pill takes 180 dp or what is left, and where a few letters would not show the button is the globe alone until
  the search ends (400x240 at 150% in Portuguese). This moves out of `menu_draw` into `ui_header_compute` in
  `ui_layout.c`, so that a host test covers it.
- **Cue without words:** unless the last input was touch (`g_input_hint_kind`), the button starts with a small `↑`
  (in Inter already): Up leads here. A touch counts once the finger is lifted: without the arrow the button is narrower
  and the search pill moves, and the tap that comes after a controller must meet what it went down on. (On Android the end
  of a second finger, which does nothing, does not count while the first is down: `vpad_menu_finger`.) The same in the
  picker, whose bottom line goes. A controller's button that opens the menu counts as well, before any press in it.
- **With focus:** the look of a selected row (thicker outline and the solid bar at the left, so not colour alone) and
  the name in the bright text colour. No row is drawn as selected then. The detail card shows the Menu language row's
  title (with its English name, 4.3) and help, the footer only the actions that work there. Under the mouse it lights up as a tab does.
- **Touch area:** larger than the drawing: up to the panel's top edge, down to the tabs, half the gap to each side.

**Ways in:**

| Input | How |
|---|---|
| Keyboard | Up from the first row (or Down from the last), then Enter or Space |
| Controller | the same with D-pad or stick, then the confirm button |
| Both, from anywhere | change the section first (Tab, Shift+Tab, LB or RB): it selects the first row (`menu_switch`), so one Up reaches the button. In a search too, whether it finds something or not |
| Mouse, touch | click or tap it, with the menu open |
| Any | `File > Menu language`, the row above Game language; settings search finds it |

- The button is one more stop in the row circle: Up/Down by one goes button, first row ... last row, button. Page keys
  keep to the rows. A new flag `g_menu_lang_focus` holds it; `g_menu_sel` stays a valid row. While it is set, only
  accept, Up, Down, section change, search and close act; Left/Right, reset, T, P and Delete do nothing. It is asked
  before the search, whose Enter would jump to a row. A section change, opening the menu or the mouse over a row clears
  it. With a search that finds nothing, Up still reaches it.
- **How far to English** from any place in the open menu and any language: two clicks or taps; by keyboard or controller
  at most eight presses (section, Up, confirm, up to four in the nine-entry circle, confirm). Not counted: a row that
  waits for a key (4.3) must be left first, with Esc, the cancel button or a click.
- **Tab in a search:** today the search swallows Tab. That Tab and Shift+Tab leave it for the next section, as LB and RB
  do, is fixed in the menu bug PR (section 7); this SPEC builds on it.
- No new shortcut key or trigger: the arrow and "section, then Up" do the same, and a trigger held on closing could
  open the item strip.

### 4.2 The picker

Nine entries, in the settings' order: Auto, English, Français, Deutsch, Italiano, Español, العربية, Português (Brasil),
简体中文. The Auto entry is one text, `"Auto: %s"` (German: "Automatisch: Deutsch"), with the result's own name; the row
in File uses the same text. A tick (U+2713, already in the font) marks the saved setting, and that entry starts
selected. Selection is the outline and bar of a selected row, so it differs from the tick in shape. The title is the
globe alone. **The picker is drawn the same in every language:** tick at the left, names from the left, no swap in
Arabic (5.4).

Desktop (rail, 1024 dp or wider), one column, centred over the dimmed menu:

```
+--------------------------------------------------------------------------+
| ALBW Workspace [ Display ]        [ Search  / ] [ ^ (globe) English ] [X] |
| +--------+ +----------------------------------------+ +-----------------+ |
| | File   | |   +------------------------------+     | |                 | |
| | Display| |   | (globe)                  [X] |     | |  live preview   | |
| | Screens| |   | v Auto: English              |     | |                 | |
| | Contr. | |   |------------------------------|     | |                 | |
| | Support| |   |   English                    |     | +-----------------+ |
| | Advan. | |   |   Français                   |     | |                 | |
| |        | |   |   Deutsch                    |     | |                 | |
| |        | |   |   Italiano                   |     | |                 | |
| |        | |   |   Español                    |     | |                 | |
| |        | |   |   العربية                      |     | |                 | |
| |        | |   |   Português (Brasil)         |     | |                 | |
| |        | |   |   简体中文                   |     | |                 | |
| |        | |   | Enter v    Esc X             |     | |                 | |
| +--------+ +---+------------------------------+-----+ +-----------------+ |
+--------------------------------------------------------------------------+
```

The other styles differ only in the menu behind it. The header on a 1080x2400 phone (compact; X and the button 126 px
high, no room for the title):

```
+------------------------------------------------------------------+
|                                                                  |
| [ Suche  / ]              [ (globe)  Deutsch ]  [       X      ] |
|                                                                  |
| [Spiel] [Grafik] [Bildschirme] [Steuerung] [Support] [Erweitert] |
```

Where one column does not fit (landscape phone, short window), two columns, filled downwards:

```
+----------------------------------------------+
| (globe)                                  [X] |
| v Automatisch: Deutsch                       |
|----------------------------------------------|
|   English            |   Español             |
|   Français           |   العربية               |
|   Deutsch            |   Português (Brasil)  |
|   Italiano           |   简体中文            |
+----------------------------------------------+
```

**Sizes** (`ui_lang_picker_compute` in `ui_layout.c`):
- Entry height = `max(touch ? 46 dp : 38 dp, touch_px)`, title row the same height, 4 dp between entries.
- Text = `max(14 dp, 0.36 x touch_px)`; all entries use one size, the largest at which the widest fits, not under 11 px
  (30 px, 11 Android dp, on the 1080 px phone). The panel is as wide as the widest entry needs, at least 360 dp, at
  most 90% of the window.
- One column when title and nine entries fit the panel's height, else two columns with Auto across the top. If five
  lines still do not fit, all entries shrink equally. No scrolling.
- **A bottom line shows the two buttons without words,** unless the last input was touch: the confirm button's name
  with a tick, the cancel button's name with X, from `input_menu_labels` (keyboard: Enter, Esc). The X has the
  frame of the X above, so that it is not read as a button called X. On Android the two
  follow the game's layout, so a player cannot know them. It is left out where the entries would shrink for it.

**Behaviour:**

| Input | Effect |
|---|---|
| Up / Down | previous / next entry, round the end |
| Left / Right (two columns) | the entry beside it in the other column; nothing on Auto or towards the outer edge |
| Mouse over an entry | selects it |
| Enter, Space, confirm button, click, tap | apply, save, close the picker |
| Esc, Android Back, cancel button, Start, Back/View, L3, X, a click outside | close the picker only; nothing changes |
| Window closed, F11, Alt+Enter, focus and hot-plug events | as in the menu |
| Everything else | swallowed |

- **Focus returns to where it was opened from:** the globe button or the Menu language row. A wrong pick is corrected
  with confirm, choose, confirm.
- Opening it first disarms any confirmation (`menu_disarm_confirm`), ends a slider drag and, on a phone, a wait for a
  key.
- Opened during a search: closing returns to the query; choosing closes the search.
- If saving fails, the language still applies for this run, and a note says: "The menu language could not be saved. It
  lasts until you close the game."
- **A double click counts once:** for 350 ms after the picker opened or closed, a click or a tap does nothing. It counts when
  it was made (`menu_confirm_event`), not when a slow picture let it be found (`menu_confirm_test`). A finger is
  judged as it goes down (`vpad_menu_event`), whenever it is lifted, for sliders too. The second one
  would land beside the picker and close it, or on a row that came under the pointer ("Save state").
- No "keep this language?" countdown: the way back is short and needs no reading.
- The two script atlases (5.2) are loaded when the picker opens, for its two names. If one cannot be loaded, its entry
  reads "Chinese" or "Arabic" in Latin letters, and choosing it saves the setting but shows English for this run. The
  same holds at start-up. A menu of question marks never appears.
- **Fingers:** on Android they stay with `vpad_menu_event` (`vpad.c:203`), whose rules remain: act on release, not after a
  slide. **A tap is for what the finger went down on:** it acts only if the same thing is under it when it is lifted, the same
  item, the same button of it, and that would do the same (`menu_touch_at`), whatever a controller, a clock, another finger or a
  new list has changed meanwhile; an entry of the picker, too. A slider that is dragged stays the one it was wherever its row
  goes. The mouse acts as its button goes down, on the row that is drawn there; if another one has replaced it since, on none
  (`menu_row_item`). While the picker is open `menu_touch_scroll_px` does nothing. Opening and closing the picker call
  `vpad_menu_reset`, so a finger that was already down does nothing until it is lifted. On desktop a finger only sets
  `g_ui_touch_seen`, as today; the tap arrives as SDL's mouse click, so nothing acts twice.
- Code: `g_lang_pick`, `menu_lang_open`, `menu_lang_event`, `menu_lang_click`, all inside `ALBW_MENU_EVENT_BLOCK`, so
  that `name_event_test.c` runs them. `menu_event` asks `menu_lang_event` before `AC_BACK`, the search and the rows.

### 4.3 Rows, and the wait for a key

- **`MI_MENU_LANG` "Menu language"** in File, directly above Game language. Value: `"Auto: %s"`, or the own name.
  **The label has its English name behind it in every other language,** for who cannot read the menu: "Menüsprache (Menu
  language)", "菜单语言 (Menu language)"; in English only "Menu language" (`menu_lang_label`; asked for by the maintainer, #201).
  The same as the detail card's title, for the row and for the globe button with focus, and in search results; the picker has
  no title. The bracket is no text to translate, and the space in it is a no-break one: with two lines it has the second to
  itself. In Arabic it stands at the left of the label and reads from left to right. The search finds the row by "menu
  language" in every language, and both language rows by the shown own name and by the English one, in the English menu too.
  The value's box has half the row (`UI_ROW_PICK`), or less where the label needs the room and the value leaves it; with a long
  name the value gets smaller, like a button, instead of being cut. **The label is never cut** (`ui_pick_place`): where it
  would be, it has the whole width, one line or two, above the value, and the row gets as high as that needs; in a list too low
  for that its letters get smaller, down to those of a menu of 100%, and last the value gives way. In a low and narrow window
  (400x240 at 150%) it has the line of its own first, as the game language's. A changed setting then shows only its reset
  button, not the dot too, whose room the label needs. This holds from 320x200 on; in a window lower than 132 units (238 px
  at 150% with a display scale of 1.5) no list shows a whole row.
  Accept, Left or Right open the picker;
  reset goes to Auto. Help: "Language of this menu. Auto: the game language if
  you chose one, else the language of your computer or phone. Changes at once."
- **Game language** shows own names (the picker's table) instead of "French", "German" ...; "System" stays,
  translated. It is not called Auto, because it does something else: it never looks at the menu's language.
  `"%s (USA ROM: English)"` becomes one format. The restart confirmation is unchanged. The log line at `menu.c:1540`
  prints the `layout.cfg` key instead of the name.
- **One helper for both rows, the button and the picker,** `ui_lang_name(lang)`: the own name, but the English name
  ("Chinese") where its letters did not load, and (`menu_lang_shown_name`) while English is forced for the bug report (D5).
  The own names do not pass `albw_tr`, so forcing English alone would put
  "简体中文" in the report.
- **A row that waits for a key** ("Press key...") must let go of someone who cannot read it. The menu bug PR (section 7)
  does that: with a keyboard target the controller's cancel button ends the wait; **a mouse click ends it for either
  target and is used up by that,** so a click on the globe then does not also open the picker. The next one does. (A finger on a phone opens it at once: 4.2.)

### 4.4 The menu's size on phones and tablets

Built after PR 3, for question 2 of section 11. Android gives SDL a pixel density of 1 and its real density as the display's scale,
which `ui_compute_metrics` caps at 1.2 (a rule for desktop windows). So every phone had 1.2 pixels per dp upright: row labels of
7.5 sp and help of 6.4 sp on a Pixel 8 Pro at 1008x2244, where Android's own texts have 14 and at least 12.

- **The rule** (`ui_metrics_phone`, after `ui_compute_metrics`): 1 dp of the menu is 1 sp of Android, so labels have 14 sp,
  values 13, help and footer 12; but at most what the window has room for inside its safe area, 360x760 dp upright and 800x465
  dp sideways. That is 100%; the menu size multiplies it, up to the same room again, and nothing gets smaller than before. With
  that much every text of the eight languages is whole, also beside a cut-out and at a font size of 1.3 (`menu_fit_test`; with
  450 or 720 dp of height some were not), and five rows show or more.
- **Android's font size is in it.** `ALBWActivity.albwTextSize` answers the pixels of 1 sp as they are now, density and font size
  together; `ui_get_menu_metrics` asks once a second while the menu, the name box or the title's globe is drawn, so a change shows at once.
  Without an answer the display's scale serves.
- **Where:** the Esc menu, its picker and the name box, on Android only. What is drawn over the game's picture (toasts, the FPS
  pill, the zoom line, the update notice, the shader card) keeps its size: long toasts would not fit. The title's globe takes its rows'
  size as its least (14.14). Desktop, with a touch
  screen too, is as it was.
- **Sideways** a phone gets two panes with rows of one line (46 dp) where 780 dp of width and 430 of height are free; of the
  higher rows of the narrow style only about three would show. Less than 780 dp gives the narrow style, also in a window that
  keeps its size of before (a part of the screen, 900x720 at density 2.25: 750 dp): with two panes a value and the lines under
  the preview were cut. The place of the scrollbar stays free without one, so that the arrows do not move when rows come and go.
- **The menu size** (`ui_scale`, 80 to 150%) is unchanged and a chosen one stays. It multiplies what 100% is in this window
  until the room is used up: on the Pixel 8 Pro above about 120% upright, and above 100% sideways, a higher value changes
  nothing. Less than 100% is always smaller by that much, also where the room decides: at 2244x900 (2.25) 100% is 1.94 pixels
  per dp and 80% is 1.55. (80% of 1 sp would be 1.80 there, hardly smaller.)
- **While the menu is open its sizes can change** (the font size, the menu size, a turned phone, split screen, a window's width
  alone, which can give the menu language's row a second line). The row at the top of the list stays there, and the selected row
  stays in view if it was (`menu_place_rows`): the list moves only if more of that row is cut than before, or if it was too low
  for the whole row (a window of about 200 pixels) and gets another size. A list scrolled away from the row by a finger or the
  wheel is not scrolled back. Whatever is held then, a finger or the mouse button on a slider or the
  scroll bar, does nothing more until it is let go (`menu_let_go`), except for a change of the menu size, whose own slider is
  dragged, or of the other one of two separate windows. A question whose buttons have moved has to be seen for 350 ms again
  before an answer counts (`menu_confirm_moved`): Confirm can be where Cancel was. It gets no more time by that (6.4).

**What a tap does is settled as the finger goes down** (`menu_touch_at`, `menu_touch_on`). Meanwhile a controller, a clock, another
program or the phone can change the menu. Lifted, the finger does what it would have done then, or nothing: the kind of thing
under it, whose it is and what it would act on are compared as one number each. It counts again if all is back as it was (the
slot changed there and back), except that an answer also needs its question seen for 350 ms (6.4). The mouse acts as its button
goes down and needs none of this. A finger that goes down before the picture of a change is drawn means the new state, as a key
does.

| Pressed | What it would act on | If that changes meanwhile |
|---|---|---|
| every row | its own words and value: the question, the version, the scope, the value that a step, a switch or a reset starts from | nothing |
| Save state, Load state | the slot, and the state in it (none; when it was saved, to the second; by this build or another) | nothing: a state that was saved there meanwhile is neither replaced nor loaded unseen |
| Save state slot | its value | nothing |
| Switch save folder | the chosen folder's name | nothing |
| the update's rows | the version, for "Remind me later" too, which does not name it | nothing |
| Update status | the row alone: its value only tells something, the same page opens | it opens |
| Game language, Restart | the language that the row or the question shows | nothing |
| a binding, Reset controls, Button layout | keyboard or controller, and which controller; for a controller's binding also the button that all controllers share, which its reset gives back | nothing |
| Edit custom screen layout | where the two screens are, and whether that is the player's own layout: any other one replaces it | nothing |
| Warp now, Warp room; Spawn | the area and the room; the enemy | nothing |
| Confirm, Cancel | the question's words, with all of the above | nothing |
| the preview | what the press does: nothing, the zoom, this or the other screen | nothing |
| a search result | the row it leads to, not its value | it leads there |
| an entry of the picker, the globe, Search, a section, X | the entry, the button, whether a search is on, the section | nothing |
| a slider, tapped | as every row: its words and value | nothing |
| a slider that is dragged, the list | the row it holds: it follows the finger | ends with a new size (above) |

**A finger on a slider's track is a swipe or a drag** (`vpad_menu_event`), as in Android's own lists. With texts this large the
lists scroll and nearly every swipe begins on a slider: one from Brightness set it from 100 to 78% and scrolled nothing (Pixel 8
Pro). So a finger that goes down there changes nothing yet. The first move of more than 1.8% of the window's height
(`VP_M_SLOP`, the distance that every swipe needs, the same pixels sideways) decides for the rest of the touch: more up or down than
sideways scrolls the list, if it has more rows than fit, and the slider keeps its value; else the slider goes to the finger and
follows it, wherever it moves. Lifted before that it is a tap: the slider goes to the finger's place, if that is still on its
track; beside it or on the next row nothing happens. Resting on the track does nothing by itself. The mouse on desktop moves a slider as its button goes down.

A new row is covered by its words and value. One that acts on something it does not show belongs in `menu_touch_on`, and in
`test_held_action`.

| Window (density) | labels before | now | rows before | now |
|---|---|---|---|---|
| Pixel 8 Pro, 1008x2077 (2.25) | 7.5 sp | 14.0 | 20 | 8 |
| the same sideways, 2244x900 | 7.5 | 12.0 | 10 | 5.7 |
| Pixel 8 Pro, 1344x2992 (3.0) | 5.6 | 14.0 | 30 | 9 |
| Pixel 6 sideways, 2400x954 (2.625) | 6.6 | 10.9 | 10 | 5.7 |
| small phone, 720x1504 (2.0) | 8.4 | 13.9 | 13 | 6 |
| the same sideways, 1600x624 | 8.4 | 9.4 | 6 | 5.7 |
| tablet, 2560x1600 (2.0) | 13.2 | 14.0 | 11 | 11 |

*(computed with `ui_layout.c`; at a menu size of 100% and a font size of 1.0)*. Sideways a phone is too low for Android's 14 sp and five rows
at once; the rows were put first.

## 5. Text and fonts

### 5.1 Inter (always loaded)

- Add 15 characters: `Ã Õ Æ Ÿ ẞ ª º « » „ ‚ ¿ ¡ €` and the no-break space. That covers all letters and marks of the
  five European languages and Portuguese.
- 512x256 does not hold them (3 of 186 left over); **512x272 does** *(measured)*: 186 glyphs, 183,759 bytes packed
  (167,902 today), 544 KB of texture memory (512 today). `ATLAS_H = 272` in `tools/gen_menu_font.py`. Nothing else
  about Inter may change: the advances, boxes and kerning of the 171 present characters equal the old header's, only
  their places in the atlas move. Another Inter version would shift all English text, hence the pinned file (5.2).
- **Player names gain `Ã Æ Õ Ÿ`:** both stock fonts have them, so `name_chars_test` fails until `nc_latin_stock`
  (`native/platform/name_chars.c`) has them too (54 letters become 58). That is wanted, for typed and for composed
  input: `name_compose` (`name_chars.c:47`) gets `A` and `O` with tilde and `Y` with diaeresis (48 pairs become 51).
  Its `base[12]` and `letter[11]` must grow by one: the 12 letters of the longer row would leave no room for the end
  mark, which C accepts silently. By hand in `name_chars_test.c`: both counts, `ÃÕŸ` in the refused list (now refused
  only by the other two fonts), the pairs, and the line that refuses `A` and `O` + U+0303. Also the comment in
  `name_chars.c`, D4 of SPEC-player-names-i18n and the README table ("not upper-case `Ã Õ`"). The Arabic list does not change.

### 5.2 Script atlases (loaded on first need)

| | Chinese | Arabic |
|---|---|---|
| Font | Noto Sans SC Medium 2.004, SIL OFL 1.1 | Noto Kufi Arabic Regular, as today |
| Characters | those in `zh.po`, the four of 简体中文, the Chinese column of `GLOSSARY.md` and the nine full-width marks of `STYLE-GUIDE.md`, less what Inter has | today's 127 forms and `، ؛ ؟` |
| Atlas | one-channel SDF, 32 px em, range 4, padding 2, 1024 wide, height in steps of 16 | one-channel SDF, 27 px em, 512x512 (rows to 310 are used) |
| Size | 502 characters: 1024x752, 752 KB, 359 KB packed; 700: 1024x1024, 1 MB, 528 KB packed *(measured)*. With the seven translations (PR 3): 509 characters, 1024x736, 736 KB, 364 KB packed *(measured)* | 256 KB (1 MB today, as RGBA) |
| File | `menu_font_zh.h`: glyph boxes and the packed atlas as a C array, like the other two; the 509 characters are 2.4 MB of text *(measured)* | `menu_font_ar.h`, as today |

- **One channel, not Inter's four:** in a copy of the shader's formula it was as good at 12 to 31 px, at a quarter of
  the memory.
- Not `.incbin`: its path counts from the current folder, and `native/render/test/build.sh`, `build_h3d.sh` and
  `native/assets/build.sh` compile `platform.c` from other folders than the root.
- Both are uploaded as `GL_R8` with `GL_TEXTURE_SWIZZLE_R/G/B/A` = red (core in GL 3.3 and ES 3.0), so the shader
  reads them as it reads today's Arabic one. One loader, `ui_script_atlas_ready(which)`, replaces `ui_ar_atlas_ready`.
  A loaded atlas stays until the GL context goes (the reset that calls `plat_qol_gl_reset`).
- **The loader checks what it did.** Unpack; `gl_err_drain()` (older errors are not its own); create the texture (name 0
  is a failure), bind it and ask which one is bound (GL keeps the one before when it refuses, and no write may reach that),
  set it up and upload; `gl_err_drain()` again (`gl.h:160`: every GL error goes through these wrappers).
  On every way out it restores the active unit, that unit's binding, the unpack buffer and `GL_UNPACK_*`
  (`qol_plat.c:1021` shows how). On a failure it also deletes the texture, frees the memory and remembers the failure
  until the GL context is reset; the log says whether unpacking or uploading failed.
- **When it is loaded:** the menu language's own atlas at start-up, as soon as there is a GL context, and in
  `menu_lang_apply`, never at the first toast in the middle of play (up to 1 MB to unpack and upload). The other one
  when a text needs it: `ui_glyph` asks `ui_draw.c` (a function pointer, always "yes" in host tests) before it answers.
  So a text is measured and drawn with the same glyphs: either the atlas is there, or both use `?`. What the
  player sees after a failed load is in 4.2.
- **Texture units 8 (Chinese) and 9 (Arabic)**, bound in `ui_flush` when loaded; the active unit goes back to 0. The
  renderer saves and restores units 0 to 7 only (`native/render/render.c`, `RGL_UNITS`). A sampler whose atlas is not
  loaded gets Inter's texture; no vertex uses it.
- **The atlas is chosen per vertex.** Four new shader modes: 6 / 7 fill / halo from Chinese, 8 / 9 from Arabic (3 / 4
  stay Inter's, 5 stays the circle), and a range uniform per atlas. `ui_use_atlas` and `g_ui_atlas` go away. Today's
  way, a flush at each change of atlas, would flush dozens of times a frame in mixed Chinese and Latin text and
  rewrite the same vertex buffer each time, which weak phone GPUs punish *(reasoned, not measured)*.
- Text outside the translations (audio devices, folders, typed search text) can still hold a character no atlas has:
  `?`, as today.

**Generator:** `gen_menu_font.py`, `--chinese [font]`, `--arabic [font]`. No font is committed. For each of the three the
script knows the address, version and SHA-256, refuses another file, and writes them and the `msdf-atlas-gen` version
into the header:

| Font | SHA-256 |
|---|---|
| Inter Medium 4.0 (Debian `fonts-inter` 4.0+ds-1); has the advances and boxes of today's header *(verified; the digits get their equal width from the script)* | `1e65171fccd6f445b7742728454620ec2867356c849af78e71bf2c4f0e3d97ba` |
| Noto Sans SC Medium 2.004 | `7633f5a016d4dd95e685a69633d818aabc4644c4b08e26bd35b1b30c45ed5dda` |
| Noto Kufi Arabic Regular (Debian `fonts-noto-core` 20201225-2); today's header does not say which file it came from | `befb9d07506942ba2a7e0e85c65a24a76792c937d812bc80f1095d0f660cf330` |

After a change to `zh.po` a maintainer runs, in Linux with `msdf-atlas-gen` 1.4, Pillow and NumPy,

```
python3 tools/gen_menu_font.py --chinese NotoSansSC-Medium.otf
```

It reads `zh.po` and the glossary itself; without the font's path it says where the file comes from. The other two atlases
do not depend on the translations. `menu_font_test.c` checks all three headers: every character once, boxes inside the
atlas and apart, unpacks to the stated size; and that every character of every translated text is in one of them.

Builds, CI and translators never run it. The host test checks that every character has a glyph, not that a rebuilt atlas
is the same bytes.

### 5.3 One text path

`ui_layout.c`:

```c
const UiGlyph *ui_glyph(uint32_t cp, int *atlas);      /* 0 Inter, 1 Chinese, 2 Arabic: the first loaded one that has cp; else Inter's '?' */
void ui_text_set_rtl(int on);                          /* the menu's language is Arabic */
int  ui_text_visual(const char *s, int max_bytes, uint16_t *v, int cap);  /* 5.4; 0 = draw left to right as it is */
```

- `ui_text_width_n`, `ui_text_mode_n`, `ui_text_clipped_left`, `ui_text_wrap` and `ui_fit_line` use them, so
  measuring, cutting, wrapping and drawing agree. `ui_text_u16` stays for the name box and uses `ui_glyph`.
- Left-to-right text takes the loop it takes today; English must look the same.
- `ui_text_centered_y` cuts text wider than its box instead of drawing past it. A cut ends in "…", not "...".
- **Arabic is measured shaped, never letter by letter.** The atlas has only the joined forms, not the base letters U+0621
  to U+064A, and a letter's width depends on its neighbours, so today's loops (add one character's advance at a time:
  `ui_text_wrap`, `ui_text_clipped_left`) would add up the width of `?`. For a text that holds Arabic, `ui_text_wrap`
  breaks only at spaces and measures each candidate line as a whole, word by word (a space ends joining); a cut takes
  whole letters off the logical end, shapes again, then adds "…". A longer start can be narrower ("خانة فا" than "خانة ف"),
  so the search also tries the next four letters; two were enough in every text of `ar.po` *(measured)*. A path wider
  than the line is broken where both parts keep their order: not behind a loose `.`, `-` or `_`, nor inside a pair of
  brackets. `ui_draw_wrapped_text` keeps its last result (text, language, size, width), because the help text would
  otherwise be wrapped again on every frame.
- **Chinese line breaks** (`ui_text_wrap`): a break is allowed at a space and next to any character from U+2E80 on,
  except
  - before `、 。 ， ． ： ； ！ ？ ） 》 〉 」 』 】 〕 〗 ］ ｝ ’ ” — – … · ‧ ～ ／ ％ ‰ ° %` and the half-width
    `, . : ; ! ? ) ] } / ~ -`,
  - after `（ 《 〈 「 『 【 〔 〖 ［ ｛ ‘ “ ／` and `( [ { /`,
  - inside `——` and `……` (a dash or an ellipsis starts no line).

  The last allowed break before the edge is taken, never only the last space, so a Latin word or a number is not cut.
  Text without such characters wraps as today. The lists follow 6.1.1 (strict level) and 6.1.2 of W3C's [Requirements for
  Chinese Text Layout](https://www.w3.org/TR/clreq/), read on 2026-12-22. That text names the kinds of marks; the
  half-width forms were added here. A space is a break also behind a `/`, and after a word that fits when the space
  itself does not (in a text without Chinese the word then goes to the next line, as today); and a word that is wider
  than the line with its brackets is still cut.
- **Chinese sizes:** small text 14 dp instead of 12, values 14 instead of 13, body 15 instead of 14; at 12 px, dense
  characters are a blur in any font. Chinese texts are about 0.7 times as long as English, which pays for it.
  Smaller texts (badges 10.5, preview note 11.5, the name box's legend 11) get 14 dp too. A value that does not fit at
  14 dp gets smaller, down to 13: "100%" beside a slider would be cut otherwise (seen in the game).
- **Arabic sizes:** not under 12 dp (badges 10.5, preview note 11.5, the name box's legend 11 in English): the letters are
  low and only their dots tell many of them apart.
- **The name box's buttons** (`ui_ne_button_px`): today the Latin page's four return the wished size unfitted, and the
  letter switch is measured by a fixed list of Arabic glyphs. It now fits all sets, the Latin-only page included, with
  the label's real glyphs, shaped (`ui_text_visual`), across and up and down. English labels that fit keep their size.
  Confirm, Cancel and Restart in a row get smaller too when they do not fit (down to 10 px; before, only Restart did).
- **The name box's legend** (`ui_ne_split2`): today it returns one number and takes the second line to start one byte after
  it, which holds for `, ` only. It returns the first line's length in bytes and the second line's start: `، ` is a
  2-byte mark and a space, `，` a 3-byte mark with no space.
- **Section tabs** share one size: the largest at which all six fit, not under 11 px. The compact style shows them in
  two rows of three when one row would need less (today only under 420 dp, `ui_layout.c:510`): the caller passes the
  widest name's width in `UiMetrics.tab_label_em`.

### 5.4 Arabic

- **Shaping and order** stay in `native/arabic/rtl_core.h`. A new header `native/arabic/ui_line.h`, included at the
  end of `hooks.cpp`, holds `rtl_ui_line(s, n, para, runs, out, cap, rtl)` and `mirror_of`; `rtl_visual_line` becomes
  a call of it with today's behaviour. No link script changes, and a host test compiles the header through a two-line
  `.cpp` of its own, without the game's code. The weak stand-in moves from `platform.c:36` to `ui_layout.c`. Longest
  line 512 units (today 128).
- **Paragraph direction:** right to left for every text while the menu is Arabic. In other languages, and for a typed
  player name, from the first strong letter, as today.
- **Latin runs keep their own order.** By the standard, "120 Hz" after an Arabic word shows as "Hz 120", and a date as
  "22-12-2026". So before ordering, `rtl_ui_line` (with `runs`) puts U+200E before each Latin run and U+200E U+200F
  after it, and takes them out again afterwards. The U+200F keeps two runs with only a `|` between them apart. A run:
  1. starts at a Latin letter or a digit, or at `/ ~ . \ - + @ # _` directly before one at the start of a word;
  2. goes on over spaces and signs, ends after its last letter or digit, and stops at an Arabic letter or mark, at
     `|` or `·`, and at `.`, `:` or `;` followed by a space. What a pair of brackets holds stays whole: "(error 5: Access
     denied.)";
  3. takes a closing bracket when it holds the opening one; a bracket left open cuts the run before it;
  4. takes `/ \ + *` directly after its end, and `%` when it has a letter ("Speed 100%"), unless an Arabic letter follows
     directly: there the sign parts the two;
  5. gets no marks when it is digits alone, but a U+200F when `%` follows: "100%" by itself would otherwise keep the
     sign on the right, and "50%" in a sentence have it on the left.

- **Names from outside the translations** can be a sign alone or end with one: the keys `[`, `]`, `Keypad +`, `Keypad (`,
  a device `[USB] Pad`. By the rules above 26 of SDL's 247 key names would be drawn wrong, `[` as `]`. So the names of
  keys, devices and save folders go into a text through `UI_NAME()` (`ui_layout.h`), and so do the reasons in English behind a
  message (`thread 3 is busy: file` has a colon, `unknown action "JUMP"` ends with a quote): in an Arabic menu it puts them
  between U+2066 and U+2069, and `rtl_ui_line` treats what stands there as letters of one run and leaves the two marks
  out. A line in the middle of a name has neither mark; `UiWrapLines.in_name` tells it apart. In other languages, in the
  bug report, and for a name with Arabic or Hebrew letters nothing is added.

  Translators never type an invisible mark, and code only with `UI_NAME()`. The rule was tried on real menu lines with the
  repo's own bidi code (test vectors, section 8).
- **Percent:** typed `100%`, drawn with the sign on the left, as Microsoft's Arabic guide shows it. Digits are 0-9.
- **Alignment:** in Arabic, "left" and "right" inside a box swap (`ui_text_clipped_left`, `ui_text_centered_y`,
  `ui_draw_wrapped_text`); the cut is at the left end, and the signs directly before it go too: a path cut at `~/save-`
  would be drawn as `…-~/save`. In a toast and in the title hint the first part goes on the right. A row's violet
  "changed" dot (`menu.c:2702`) goes to the right end of the label, with the text to its left. The picker does not swap
  (4.2), nor does "Paused" at the right of the preview card, whose badge stays at the left (`ui_text_at_right`).
- **Signs keep their direction:** the arrows `<` and `>` of a row, X and the FPS pill are drawn left to right in every
  language (`ui_text_sign`); in a right-to-left line `<` would be drawn as `>`. What is typed into the search has its own
  direction, as a name has: the caret after `volume` would stand before it otherwise.
- **The layout is not mirrored.** Panels, sliders, arrows, tabs and the globe stay where they are. D6 asks for correct
  text, and the text is correct without mirroring. Mirroring would touch every place that reads the pointer, the safe
  areas, Left/Right and LB/RB, and it would move the one button that gets a lost player out. If Arabic readers ask for
  it, it is a change of its own.

## 6. The translations

### 6.1 In the code

`native/platform/menu_lang.h` and `menu_lang.c` (no SDL, no GL; `ui_layout.c` includes the `.c` file, so everything
that builds `ui_layout.c` has it; the three tests without `ui_layout.c` compile it themselves, section 8):

```c
enum { ML_AUTO, ML_EN, ML_FR, ML_DE, ML_IT, ML_ES, ML_AR, ML_PT, ML_ZH, ML_COUNT };   /* LayoutConfig.language's numbers */

const char *albw_tr(const char *en);                                    /* the text in the menu's language, else en */
const char *albw_trc(const char *key);                                  /* the same for "context\004text" */
const char *albw_trf(const char *en) __attribute__((format_arg(1)));    /* the same for a printf format */
#define TR(slot, en)        albw_tr(en)               /* plain text: a % is a percent sign; never a format argument */
#define TRF(slot, en)       albw_trf(en)              /* a printf format: conversions compared, %% for the sign */
#define TRC(slot, ctx, en)  albw_trc(ctx "\004" en)   /* one English word that needs two translations */
#define N_(slot, en)        en                        /* plain text in a table; TRV(p) where it is shown */
#define NC_(slot, ctx, en)  ctx "\004" en             /* the same with a context (the values of "vibration", "show fps") */
#define NF_(slot, en)       en                        /* a format in a table or header; TRFV(p) where it is used */
#define TRV(p)              albw_trc(p)               /* plain text too: without a "\004" the whole text is the key */
#define TRFV(p)             albw_trf(p)

void menu_lang_set(int lang);            /* ML_EN .. ML_ZH */
int  menu_lang_get(void);
int  menu_lang_force_english(int on);    /* the bug report; returns the state before */
int  menu_lang_from_tag(const char *tag);                                /* "pt-BR", "zh_Hans_CN", "fr_FR.UTF-8"; 0 = none */
int  menu_lang_linux_list(const char *language, const char *lc_all, const char *lc_messages, const char *lang,
                          char out[][24], int max);
int  menu_lang_resolve(int setting, const char *albw_language, int game_language,
                       const char *const *system_tags, int n, const char **why);
const char *menu_lang_own_name(int lang);
const char *menu_lang_english_name(int lang);
const char *menu_lang_shown_name(int lang);   /* 4.3: the own name, or the English one while English is forced */
const char *menu_lang_key(int lang);     /* "fr": the layout.cfg value */
```

- **The key is the English text,** not a number: the code stays readable, a missing text shows English by itself, and
  changed English makes its translation stale by itself.
- **Plain texts and formats are kept apart,** because C reads "50% to 150%" as the conversion `% t` and a translator's
  "100 % est" as `% e`. A choice of plain texts used as a format today (`snprintf(lbl, ln, armed ? "Quit ALBW now?" :
  "Quit game")`) becomes `"%s"` and `TR`. `menu_set_note` (`menu.c:138`) gets `format(printf, 1, 2)`, which lets the
  compiler check its roughly 70 calls for the first time.
- `slot` says where the text shows (6.3). The compiler ignores it; the script and the test read it.
- In English `albw_tr` returns its argument: one test. Otherwise a binary search over about 560 sorted strings. The
  busiest section makes about 130 lookups a frame, only while the menu is open. While playing there is none, except
  when a toast is made.
- The name box's texts in `ui_layout.h` (`UI_NE_*`) are wrapped in `N_(NAME, ...)`, its legends in `NF_`, there, and in
  `TRV` / `TRFV` where they are used.
- **An English text stands in few places,** so that the script can prove what each use shows: `N_`, `NC_` and `NF_` go into
  a `static const char *const NAME[] = {...}` of one kind (`NF_`, or `N_` and `NC_`) or are a whole `#define`; `N_` is also a
  toast's name. Such a name means nothing else anywhere in `native/platform`, and no variable holds one of these texts.
- **A printf format is a string literal, `TRF("...")`, or `TRFV` of an `NF_` table's entry or `#define`,** never a variable.
  `TRV` takes the same of `N_` / `NC_`, or one of the four functions that answer in English (below); a name from outside (a
  device, a folder) never goes through it. The macros, the drawing functions and the printf functions stand in the code only as
  `NAME(...)`: no `(ui_fmt)(...)`, no second name, no pointer to one; a printf function that the script does not list
  (`asprintf`, `SDL_snprintf`) is refused.
- **An `#if` stands around whole statements, functions or entries of a table** (their comma included), or in the condition
  of an `if`; never inside a call or a `return`, and each branch closes the brackets it opens. So the script can read the
  branches one after the other.
- `ui_osd_toast` and `ui_osd_on_off` take the toast's name in English and translate it: the queue compares names to
  replace a toast, and two English names may be one word in another language. The name is an `N_` literal, an entry of an
  `N_` table, or one of the four functions.
- What also feeds the log or Qt stays English: the functions `layout_preset_name`, `pace_sub_reason_name`,
  `bind_action_label` and `qol_cvd_name` (the script lists them: each returns an entry of an `N_` table) and the table
  `UI_SEC_NAMES`. The place that draws them has the `TRV`.
- **`menu_language()` in `menu.c:773`, which returns the *game's* language, becomes `menu_game_language()`,** with
  `ui_menu_check.py` and the grep in `run_host_tests.sh:1151`. Beside `LayoutConfig.menu_language` the old name would
  mean the opposite, with the same numbers, and no compiler would notice a mix-up.
- Only the drawing thread calls this. No translated text or pointer to one is stored outside `native/platform`.

**`menu_lang_apply(lang)`** in `menu.c`, for start-up and the picker: load the language's atlas (5.2; if that fails, use
English), set the language, `ui_text_set_rtl`, clear the notes and the toast queue, drop the search cache, set
`g_menu_wl_valid = 0` (a queued click cannot land on a moved row). The row stays selected by its id.

### 6.2 Files

```
translations/menu/fr.po de.po it.po es.po ar.po pt.po zh.po     what a volunteer edits
translations/menu/README.md GLOSSARY.md STYLE-GUIDE.md          how to, the fixed words, the rules
tools/gen_menu_lang.py                                          the script
native/platform/menu_lang_data.h                                generated and committed
```

`.po`, because it is plain text and free editors (Poedit, Weblate) know it. The script reads and writes a small part
of the format, UTF-8, LF, sorted by the order in the code:

```
msgid ""
msgstr ""
"Language: fr\n"
"X-Made-By: <model or person>\n"
"X-Checked-By: <model or person>\n"
"X-Native-Reviewer: none yet\n"

#. label
#: native/platform/menu.c
msgid "Save state (F6)"
msgstr "Sauvegarder l'état (F6)"

#. note
#. %s is a file error, e.g. "disk full"
#: native/platform/menu.c
#, c-format
msgid "Cannot save: %s"
msgstr "Impossible de sauvegarder : %s"

#. value (context: show fps)
#. where the FPS number shows: in the window's title
#: native/platform/menu.c
msgctxt "show fps"
msgid "Title"
msgstr "Titre"
```

- A `TRF` or `NF_` text has the line `#, c-format`; only there are `%` signs conversions, and a percent sign is `%%`.
- `#.` lines come from the code: the slots, then a comment `/* TR: ... */` on the line before the text. A text with
  `%s` must have one that says what each `%s` is, with an example in quotes; the test uses the example. **A label or
  value the English leaves unclear has one that says what is meant** (6.4). `#:` names files without line numbers, so
  that the files do not change for nothing.
- The script reads every branch of an `#if` (6.1), so the Android texts are always there.
- A text has at least one letter or sign, and no control characters but `\n` and `\t`; a context is not empty and has none.
- `update` loses no work of a translator: notes and a "needs work" mark (`#, fuzzy`, Poedit's button; newer gettext also
  writes `#=`, read alike and written back as `#,`) stay until the translator takes them away (`check` fails on the
  mark, and the menu shows English until then); of a text that is in a file twice, retired (`#~`) entries included, the
  translated entry stays with the notes and the marks of both, and two different translations stop `update`. **A
  translation that comes back from a `#~` entry is marked `fuzzy`,** so the menu shows it only after a look. A text that
  leaves the code untranslated is kept as `#~` too: it may be a translation that was typed into the English text's
  field. `update` puts right line ends, a byte-order mark, the header's language line and the no-break spaces that an
  editor (Weblate) typed where the script puts its own. **It writes nothing when it cannot read a file whole:** a line
  it does not know, a second `msgstr`, fields out of order, an entry only partly marked `#~`, a note with no text after
  it, a second header, a `Language:` line that names another language (`fr_FR` or none is fine); nor when the code
  breaks a rule.
- What `update` is about to write is read again first. If a translation, a note or a mark is missing in it, or a second
  `update` would change it, nothing is written.
- A write that fails leaves every file as it was: all texts are first written whole beside their files, and put in their
  place when every file has shown that it can be written and replaced (one that is read-only, or open in another program on
  Windows, stops `update` before that). Only if a file is locked in the instant after that can some be new and some old,
  each of them whole; the message names the new ones.
- A `.po` file that an editor saves while the script runs keeps what was saved: right before the first file is replaced, each
  one is compared with what was read. If one differs, nothing changes, and the message asks to run `update` again.
- **The header holds only translations that pass `check`.** `update` and `header` leave any other out (the menu shows
  English), name it and exit 1.
- No plural forms (no menu text needs one), no `%1$s`: the same conversions in the same order. A `{A}`
  in the text is the button picture of the title hint and must stay.
- **Agreement:** a value stands beside many labels, so the glossary picks words that need no agreement (French "Oui" /
  "Non", not "Activé" / "Activée"). Where a language has no such word, the text gets a context. To start with: `"show
  fps"` for the value "Title", `"bug report"` for the value "Save", `"save folder"` for "None", `"vibration"` for "Low",
  "Medium", "High". Another is added when a language needs one: change `TR` to `TRC` and run `update`.
- The script puts in the no-break spaces of French, German and Spanish; volunteers type normal ones. In a `c-format` text
  it parses the conversions first: **only a literal percent sign (`%%`) gets a no-break space before it,** never `%s` or
  `%d`. In a plain text every `%` is literal. A percentage that the code writes goes through `ui_percent`, whose format is a text
  like any other (`%d %%` in French).

| Command | Does |
|---|---|
| `python3 tools/gen_menu_lang.py update` | reads the code, adds new texts with an empty `msgstr`, moves texts no longer in the code to the end as `#~` lines, writes the header |
| `python3 tools/gen_menu_lang.py header` | writes the header only |
| `... check` | the checks of section 8 that need no C; exit 1 with file, text and reason |
| `... fit-list LANG` | the texts, formatted with their examples, for the C test |
| `... chars zh` | the characters, for `gen_menu_font.py` |

`menu_lang_data.h`: the sorted English keys, and per language one block of text with a table of offsets (no pointers,
so no relocations at load). One text per line, so that a diff can be read. About 170 KB in the binary for all seven
*(estimate)*.

### 6.3 Slots

| Slot | Where | When too long |
|---|---|---|
| `TAB` | section names | common size down to 11 px |
| `LABEL` | row label; the detail card's title | its box takes the room that a short value leaves; smaller, down to 12 dp (title: 11); two lines, at a size that breaks no word if there is one ("Menüspra / che"); cut |
| `VALUE` | value pill | the pill takes the room that the label leaves; a smaller margin; smaller, down to 11 dp; cut. **A date is never cut:** `2026-12-22 14:05 (other build)`, `12-22 14:05 (other build)`, `12-22 14:05` |
| `PILL` | "Default: %s", conflict line | smaller, down to 11 dp; cut |
| `HELP` | detail card, wrapped | the card's title goes (the row says the same), then smaller, down to 11 dp, then the "Default" pill goes; cut at the card's end, with "…" |
| `NOTE` | result of an action | as many lines as the card has, in the place of the "Default" pill, then as the help; in the footer smaller, then two lines, and then smaller still, down to 9 dp, before the end is cut (`ui_footer_note`: a Chinese note at 150% in a window of 640x480). It goes when another row is selected |
| `BUTTON` | Confirm, Cancel, Restart, name-box buttons | smaller, down to 10 px; an armed row's: see below |
| `LEGEND` | footer, zoom pill | smaller, down to 11 dp; then whole pieces between `   \|   ` drop out, the one before the last first; the last piece (Close) stays. The warning of lost progress (6.4): two lines, then smaller down to 9 px; never cut |
| `PAUSE` | the pause pages' help line (`pause_help`, `pause_view.c:131`; parts joined by four spaces) | smaller, as today |
| `BADGE` | preview and slot badges | the badge is as wide as its text; a little smaller (10 dp); a date as in `VALUE`; cut at the card |
| `TOAST` | toast name and value | smaller, down to 11 dp; cut |
| `ENTRY` | the picker's Auto entry | all entries smaller, down to 11 px |
| `CARD` | shader card, title hint, update notice | smaller, then cut |
| `NAME` | name-box title, notes, hint | `ui_ne_legend`, which also splits after `، ` and `，` |

"Smaller" never means under 13 dp in Chinese or 12 dp in Arabic (`ui_least_dp`). A row with arrows whose values can be long
(`UiRowSpec.wide`) has one width for all of them, worked out from its label, so that the arrows stay under the pointer. The
detail card of an upright phone is up to 112 dp high instead of 72.

**A question and its buttons** stand side by side where the question is whole there and the buttons' texts are at least 10 dp
high. Else (`ui_question_place`) the question gets the row's whole width, in one line or two, and the buttons stand below it:
the row grows as far as the list's height allows, the rows after it move down, and the menu keeps it in view as long as the
question waits (`menu_place_rows`). Without room for buttons of 14 dp below it (560x120) they stay beside it. In a low and narrow window the game language's row has a line for its label too, armed or
not, so that its arrows stay under the pointer. Upright phones and small windows of the compact style had that already.

**One source for the boxes.** Today `menu_draw` works out the detail card's boxes itself, `ui_osd_draw`,
`ui_draw_prewarm_card`, `menu_update_banner`, `plat_qol_slot_preview` and `ui_draw_live_preview` theirs, and
`menu_help_fit_test.c` copies the card's arithmetic by hand. A host test can reach none of them. So `ui_layout.c` gets
`ui_detail_compute` (title, pill, note and help boxes) and `ui_slot_box(slot, metrics, layout)` (toast, zoom pill, card,
notice, badges). The drawing code, `menu_text_test` and `menu_help_fit_test` all call them. In PR 1 they gave the
boxes there were, which the unchanged screenshots proved; PR 3 fits the texts (the table above).

### 6.4 Changes to the code around the texts

| Now | Then |
|---|---|
| Label + scope suffix | whole formats: `"%s (this controller)"`, `"%s (all controllers)"`; one sentence per scope in notes |
| 43 pills `"Default: Off"` ... | `"Default: %s"` with the row's own value text. This also ends four mismatches: "At start" / "At startup", swap "Off" / "Default" (its pill says "Default: Not swapped", because "Default: Default" says nothing), front screen "Bottom front" / "Bottom", update check "On" / "Every launch". The 3D scale keeps "Default: 1x (400x240)" beside a row that says "1x (240p)" |
| `"Particles %s"`, `"Fog %s"`, `"Single-screen: %s shown"`, `"%s: save here%s"`, `"Get / Skip / Update to %s"` with "the update" | a whole text per case |
| `"Press"` (A) `"or Enter"` on the title | one text, `"Press {A} or Enter"`, split at `{A}` |
| Conflict list joined by `", "` | the separator is a text of its own (`، ` in Arabic, `、` in Chinese) |
| Toggle colour by `strcmp` | `UiRowSpec.on` |
| Slot text `"empty"` | `int albw_ss_slot_when(int slot, int64_t *when, int *older)`: 0 empty, 1 filled, -1 the folder's path is too long. The menu writes the date (`2026-12-22 14:05`) and "other build" (it knows only that the build is another one). `albw_ss_slot_info` stays for its tests |
| Red toast by word search | `int albw_ss_note_kind(int *slot, const char **reason)`: none, saved, saved for this run only, loaded, cannot save, cannot load, cannot load because the slot is empty (the usual one, so all of it is translated), cannot save now and cannot load now (trying again can help), cannot save in this run, unavailable. In English the toast is the log's sentence, word for word (`ss_load_mem_test`), except for a state of this run only: the toast says that first, because its end can be cut. The toast says the outcome in the menu's language and adds the English reason (after a save: the state's size). `g_note`, the log and the window title stay as they are. Both functions have weak default bodies in `platform.c` (-2, nothing to say) for programs without save states |
| "Updated to ..." | the texts the launchers send (`Updated to X`, on Windows with ` (backup in FOLDER/)`, `Rolled back to X`, `Update to X failed to start - went back to Y`) are recognised and shown translated; others as they come. Launchers keep sending ASCII English |
| Buffers | one constant per kind in `ui_layout.h`: `UI_LABEL_BYTES` and `UI_VALUE_BYTES` 192, `UI_NOTE_BYTES` 384, `UI_TOAST_BYTES` 96 / 192, `UI_LEGEND_BYTES` 400. Every buffer that holds shown text uses one, also `def_txt`, `conf_txt`, `msg`, `pnote` (`menu_draw`), `shown` (the language row), `txt` (`menu_update_banner`), `zbuf` (`ui_osd_draw`), `v` (`ui_ne_legend`), `hint`, `badge_txt` and those of `qol_report_text` (`qol_plat.c`), `lbl` and `val` (`menu_search_items`) |
| `snprintf` into them | `ui_fmt()` (`menu_lang.h`, so that `update_ui.c` has it too): the same, checked by the compiler, and a character cut at the end is removed. At every level: a list cut inside a letter and then put into "Shared key with: %s" cannot be repaired from outside |
| Search | each row is matched in the menu's language **and** in English; accents are folded (`resolution` finds `Résolution`) |
| The build's date, `__DATE__` ("Dec 22 2026") | `2026-12-22`, as the save slots (`ui_build_date`) |
| "Controller", for one without a name | `input_active_pad` gives "" and the row shows `TR`; a name from SDL is never translated; the log keeps English |
| Bug report | `qol_report_text` runs under `menu_lang_force_english(1)`, which also makes the two language rows give English names (4.3), and adds `menu language: zh (set)` |

**What a question may cost.** Five questions can lose unsaved progress: game language, reset, quit, save folder, update.
While one waits, the footer says "Unsaved progress will be lost!" and nothing else but Confirm and Cancel with their keys
(`menu_loss_question`, `menu_loss_keys`; a finger has the row's buttons), so the question itself stays short and says what
happens. `ui_warn_lines` puts both on one line, or on two where that lets them be larger, down to 9 px; if not even that
fits (a window of 400x240) the keys go and never the warning. `menu_rows_test` fails on a new question without a ruling,
`ui_layout_test` measures the footer in every window and menu style.

**When a question is answered, and when it is over** (branch `menu-questions`). An answer counts if it was made when the
question had been seen for 350 ms (`menu_confirm_ready`): the second press of a double press is none, nor is one that was only
found late, after a slow picture or a slow disk.

- **When it was made:** SDL's timestamp of the event; a tap's is the finger's down. A timestamp after the start of this poll,
  or more than 2 s before the last one, only says that the event came since that one (`menu_confirm_event`).
- **Since when the question is seen** (`menu_confirm_shown`): since the first buffer swap that worked with the question's first
  words (in Arabic the right end of its box) and most of its Confirm button in the window and in the list
  (`menu_confirm_visible`), the window not minimized, hidden or covered, and the focus not lost. After any break the time starts
  again: the 350 ms, and the 3 or 8 s below, because nobody may have seen it. Buttons that have moved in the picture (4.4) are no
  break: only the 350 ms start again (`menu_confirm_moved`), and the question ends when it would have. Nothing keeps an answer
  away for ever: a press shows that somebody is there although the window manager gives no focus, and if no swap has worked since
  the menu opened the question is taken for seen 2 s later.
- **With separate windows** a key pressed in the one without the menu answers nothing: the menu's window comes to the front and
  the question has to be seen again. If the focus stays where it was, the next key counts.

The question is over when another row is selected or pressed, when the section, the search or the language picker is opened, when
the list is scrolled, and 3 s (save folder) or 8 s (update) after it was first seen (since a break, if there was one), by the
time of the press too (`menu_confirm_check`). The pointer selects no row while a question waits: on its way to Confirm it passes
over others.

**What "Replace saves & restart?" does** (`set_load`, `set_switch`). The game's own saving is held first (`albw_save_hold`,
`native/sdk/fs.c`); while it is under way nothing is switched ("Backup failed: save files left unchanged"). The folder's files
are copied beside the game's as new files (`NAME.new`, or `NAME.new2` and so on if that name is taken), the game's are backed up
where they differ, then the copies take their places by rename. If one cannot, those before it are put back; if that fails too,
the note says "Only some saves were replaced; the old ones are in save-backup/%s". A read error is neither "the same" nor "not
there": it stops the switch. A save file that is a symbolic link stops it before anything is written ("Cannot write %s"); the
folder `savedata` may be one.

| Text | Was | Now |
|---|---|---|
| update | Quit & install %s? (unsaved progress is lost) | Quit & update to %s? / Quit & update now? |
| save folder | Apply save set & restart? | Replace saves & restart? |
| reset, a controller with bindings of its own | Reset this controller's bindings? | Remove controller's own bindings? (footer: Remove own bindings?) |
| reset, the shared bindings | Reset bindings for all controllers? | Reset shared controller bindings? (footer: Reset shared bindings?) |
| their notes and toasts | one toast, "Defaults restored", for all | one each: own bindings removed, shared bindings reset, defaults restored (keyboard only) |
| one binding of a controller's own reset | %s reset (saved (this controller)) | %s uses the shared binding again (saved); the toast shows that binding |
| save state of this run only | Saved state %d (%s) - this run only | This run only: state %d saved (%s) |
| save into a slot that holds a state | %s: save here (replaces this slot) | %s: replace this state |
| reload `input.cfg` | Cannot read %s (defaults kept), for everything but a perfect file | what happened: no file (defaults), some lines skipped (which), unreadable (nothing changed). A read error counted as the end of the file; now nothing changes |
| help with controller buttons, slot hint | "A" and "X" | the names on the player's controller (`input_menu_labels`), as in the footer |
| update status | not drawn: an action row has no value box; values with "(Enter: ...)" | drawn, and short enough for the box |

**No English label or value of a setting is renamed** (Game language showing own names, 4.3, is part of the picker). Questions,
notes, help, toasts and results are corrected where they were not true (the table above; section 14.7). What is unclear
in English gets a clearer help text, in PR 1, before seven languages copy it, and a `TR:` comment that tells translators
what the label means. A help line quotes a value in the row's own word.

| Label (unchanged) | New help |
|---|---|
| Resume game | Close the menu and go back to the game. |
| Prewarm shaders | At startup: prepare all shaders before the game starts, so that play does not stutter. In game: prepare each one when it is first needed. Takes effect at the next start. |
| Emulation speed | Speed of the game (default 100%). |
| Menu UI scale | Size of this menu (80% to 150%). |
| Pause menu layout | Workspace: the sections at the side. Compact: the sections in a bar on top. |
| On-screen controls | On-screen buttons for touchscreens. Auto hides them when a controller is used. |
| A binding row that can be hold-to-toggle (`A`, `X`: the controller's own names) | Enter / A binds; Delete clears; Backspace / X restores default. T / right-stick click: hold-to-toggle (one press holds it, the next lets go). (Kept short: on an upright phone the card shows three lines. Without the word "start", which would bring every binding up in a search for it.) |
| Walk | Hold for a slow walk (Walk speed). Enter / A binds. T / right-stick click: hold-to-toggle (one press holds it, the next lets go). |

`TR:` comments at least for: those labels, the value "In game", "Camera zoom out" (the distance of the camera), "Warming
Graphics Shaders", "Shared key with: %s" (a key **or** a controller button), "(toggle)", "Hold", "Hold-to-toggle".

### 6.5 What stays in English

On an allow-list in `gen_menu_lang.py`, each with its reason: "ALBW Workspace", the FPS pill, GitHub, VSync, 1x
(400x240) and the like; the picker's "Enter" and "Esc", there only (4.2); key and button names as `input.cfg` and SDL write them; the touch buttons (A, B, START, MENU
...); device names, paths, versions; error reasons from SDL, the system, `input.cfg` and save states; the warp area
and enemy names in Advanced (developer tools; the official area names would need someone with each version).

### 6.6 Making and checking the translations

1. Input for every translator, human or model: `GLOSSARY.md`, `STYLE-GUIDE.md`, the `.po` comments. The glossary gives the
   preferred word in its base form; it may be inflected as the sentence needs.
2. A second model family reviews every translation against the English and the comments.
3. Every text about losing, deleting or overwriting progress is translated back by a fresh session and compared.
4. Screenshots of every section and language go to the reviewer too.
5. All automatic checks (section 8).
6. One native reader per language if one can be found: for Chinese ask the reporter of #193, for Arabic the makers of
   the shipped translation. Not a condition for merging.

The `.po` header records who made and checked it. The README says plainly that models made the translations, which
languages no native speaker has read, and how to correct one.

## 7. The PRs, by layer

Each is complete by itself, passes the host tests and its own gates (section 9), and is reviewed separately. Before
PR 3 players see only clearer help texts and four more letters in names, so no release mixes languages.

| PR | Contents | Language of the menu after it |
|---|---|---|
| **Menu bugs** (branch `menu-event-order`, not part of this SPEC's work) | what happens after an event closes the menu; the wait for a key (4.3); Tab in a search (4.1); whole characters in the search: Backspace, and typed or pasted text (`menu.c:2110`, `:2123`) | English |
| 1. **Marking** | `menu_lang.*` with an empty table, the script, `TR` everywhere, section 6.4, `ui_fmt`, `ui_detail_compute` and `ui_slot_box` (6.3), `menu_game_language`. `check` accepts no `.po` files | English |
| 2. **Fonts and text path** | 5.1 to 5.4. The Chinese atlas holds the glossary's characters and the picker's name for now. The wider player-name rule is a commit of its own | English |
| 3. **Languages** | setting, Auto, button, picker, rows; seven `.po` files; the Chinese atlas baked again from `zh.po`; the documents (section 10). From here `check` demands all seven, complete | all eight |
| 4. **Globe on the title screen** (small, after PR 3) | the way in for a mouse or a finger that question 3 decides (14.14) | all eight |

- All seven languages come in one PR: the search opens the name box and the F-keys reuse the menu's words, so a part of
  them would mix languages in the first minute. The translations can be made and checked (6.6) as soon as PR 1 has
  fixed the English.
- The menu bug PR changes the same event code. It goes first; the other three are built on it.

**Not included:** everything outside the window: the wrong-ROM box (`native/sdk/fs.c:217`), Android's dialogs
(`android.c`, `TextureFolder.java`), the Windows loader's and updater's boxes, the AppImage's dialogs, window titles,
save-state reasons, the Qt frontend, `HOW TO PLAY.txt`. The wrong-ROM box and Android's first dialogs come first when
that is taken up, because a new player sees them before any menu. The answer to #193 should say so.

## 8. Tests

All in `tools/run_host_tests.sh`; every fix of an existing bug red first.

**`tools/gen_menu_lang.py check`** (and `tools/tests/gen_menu_lang_test.py`, which feeds it one bad file per rule, and
"50% to 150%" with "dal 50% al 150%" as a good one, and tries the no-break space on "%d %%", "Slot %d %s" and "100 % sûr")
fails on:
- a text in the code that a `.po` lacks or leaves empty; a `.po` text no longer in the code; a duplicate; a file it
  cannot read whole (6.2); two different translations of a text, a retired one included;
- in a `TRF` / `NF_` text: other `%` conversions than the English, or another order. In plain text `%` is free;
- a `TRF` text used as anything but a printf format; a format argument, or what `TRV`, `TRFV` or a toast's name gets, that
  is not one of the forms of 6.1; an `N_`, `NC_` or `NF_` anywhere else than 6.1 allows;
- a lost `F1`..`F12`, `ALBW_*`, file or folder name. A name stands by itself: beside it only a space, quotes, brackets,
  the marks of a sentence, a letter of another script or, in German only, a whole noun (`input.cfg-Datei`), so
  `input.cfg2`, `input.cfg~` and `save-sets/../y` do not count; `{A}` more or less often than in the English;
- a `%s` without a `TR:` comment and example; an empty text or context, a control character;
- an `#if` anywhere else than 6.1 allows, a listed function or macro without its `( )`, a printf function not on the list;
- a forbidden word (`ecrã`, `ficheiro`, `emulat`, `您`, `插槽`, `Spielstand` in a save-state text), a vowel mark in Arabic,
  `?` without `¿` in Spanish, a half-width comma next to a Chinese character;
- a string literal passed to `ui_text*`, `ui_osd_toast`, `menu_set_note`, or written into a label, value or legend,
  without one of the macros of 6.1 and not on the allow-list; also one that a function that draws keeps in a variable, or
  gets from a helper. Every function of `ui_draw.c` and `ui_layout.h` that takes a text is on its list (the script's test
  compares them);
- the text of an `N_`, `NC_` or `NF_` shown without `TRV` or `TRFV`: a table's, a header's, or one that a function returns;
- shown text compared in code;
- a `TR:` comment that reaches no text, or also a text that is used elsewhere;
- other line breaks than the English has, or nothing but spaces; a `.po` file of another name than the seven;
- `menu_lang_data.h` that differs from a fresh one.

**`native/platform/test/menu_text_test.c`** (new, with `ui_line.h`), for every language and text:
- (that every character has a glyph after shaping, the picker's names included, is checked by `menu_font_test.c`;)
- (that it fits its slot's box is checked by `menu_fit_test.c`, below;)
- the name box's buttons and legend fit in every menu language on both pages, **the Latin-only page with the Arabic and the
  Chinese menu included,** also at 300x400 and at 800x288 with density 2, each at 150%; a legend split in Chinese and in
  Arabic gives two valid lines with nothing lost but the space after the mark;
- it is under its slot's `UI_*_BYTES` with the examples filled in; the conflict line with every action in it is cut but
  stays valid UTF-8;
- Arabic wrap: every line is as wide as it is drawn and inside the box, and no base letter is ever asked of `ui_glyph`;
- Chinese wrap: "启用 120 Hz 显示后，画面更平滑。" and four more, all with glyphs, at every width from 60 to 400 px: no line
  starts or ends with a forbidden mark, "120" and "Hz" are never cut, and no line could hold more;
- Arabic order, as glyphs from left to right (`aa` = an Arabic word):

| Typed | Drawn |
|---|---|
| `aa aa 120 Hz aa aa` | `aa aa 120 Hz aa aa` |
| `aa 1x (400x240)` | `1x (400x240) aa` |
| `aa aa (F5)` | `(F5) aa aa` |
| `Xbox aa A aa aa` | `aa aa A aa Xbox` |
| `Enter aa aa   \|   Esc aa` | `aa Esc   \|   aa aa Enter` |
| `aa Esc   \|   Tab aa` | `aa Tab   \|   Esc aa` |
| `B/Start/L3 aa` | `aa B/Start/L3` |
| `aa 1: 2026-12-22 14:05 (aa aa)` | `(aa aa) 2026-12-22 14:05 :1 aa` |
| `aa: ~/.local/state/albw-port/last-run.log` | `~/.local/state/albw-port/last-run.log :aa` |
| `aa: Joy-Con (R) aa` | `aa Joy-Con (R) :aa` |
| `aa save-sets/ aa` | `aa save-sets/ aa` |
| `aa = Left Shift, Backspace (aa aa)` | `(aa aa) Left Shift, Backspace = aa` |
| `aa aa: cannot write file (No space left on device)` | `cannot write file (No space left on device) :aa aa` |
| `aa 50% aa 150%` | `%150 aa %50 aa` |
| `Emulation speed 100%` | `Emulation speed 100%` |
| `aa = [ (aa aa)`, the key `[` with `UI_NAME()` | `(aa aa) [ = aa` |

**`native/platform/test/menu_fit_test.c`** (new): every text fits its slot's box in every language, computed by the functions that
draw it (`ui_workspace_compute`, `ui_detail_compute`, `ui_slot_box` and the fitting ones of 6.3), in 1920x1080, 1280x720, 1280x800
handheld, 800x480, 640x480 and the phones 1080x2400, 720x1600 (display scale 2.625, 2) both ways round, in both menu styles:
- the rows as the menu makes them (its own code, through `menu_rows_test.c`) with the real translations, in 31 settings that show
  each value, question and scope: label, value, buttons, the detail card's title, pill and whole help text, at a menu size of
  100% and 150%; a label, value or pill that no setting shows is a fault; once for the desktop's rows, once for Android's;
- the arrows of a row stand still whatever its value;
- a question: whole, its buttons whole and at least 10 dp, all of the row to be seen as soon as it comes up at the lower end of
  the list, no box over another, a click on each button reaches it. This, the arrows, the warning and the label and value of the menu language's row (14.11) also at 400x240 and at
  640x480 with a display scale of 1.5: other rows are cut there in English too (13);
- the footer: no piece cut, the last there, never the last alone; the warning of lost progress whole, with its keys, not under
  10 dp (Chinese 13, Arabic 12); section names; at 100% and 150%;
- a note in the footer, at 100% and 150%: whole where the English one is;
- notes in the detail card, toasts, badges and cards at 100%, with the examples of their comments and the longest button names (`fit-list`). Where the
  English does not fit either, the translation may take no more room than the English;
- each is shorter than its `UI_*_BYTES`;
- as Android, the sizes of 4.4 in more windows of phones, tablets and handhelds, some with a cut-out and a bar, at menu sizes of 80, 100, 125
  and 150% and at font sizes of 1.0 and 1.3.

- the name box: its title, note, buttons and legends, on the three pages, with no controller and with the longest button names, also at
  300x400 and at 800x288 with density 2, each at 150%.

- the header while a search is on, in every language, in the windows above and in the twelve sizes of 14.11 at 80 to 150%: a
  box with room for a few letters, and the globe button; the name in it only left out then.
- no word in two in a label that smaller letters keep whole (6.3), in boxes just wide enough for its longest word.

The header and the picker are in `ui_layout_test`; `menu_text_test` has the name box in more windows, with sample texts.

**`native/platform/test/menu_atlas_test.c`** (new): the part of `ui_draw.c` that draws text, with a mock GL. The loader,
one case each: unpacking fails (no GL call); `glGenTextures` gives 0; the new texture cannot be bound (no write at all); the
upload reports an error; an error was pending before (not the loader's); all well. After each: binding, active unit and
unpack state as before, no texture left over after a failure, no second try before the context reset, one after it. The
drawing: every glyph samples its own atlas and gets the colour Inter's path of the shader gives (`ui_fs_cpu.cpp` runs
the shader's text as C++), with and without a halo; the textures go and come with the GL context; a wrapped text is
wrapped anew when text, size, width or language change.

**`native/platform/test/menu_lang_test.c`** (new): the tables of 3.2; tags; the lookup (found, missing, context,
English); `menu_lang_force_english`; `plat_system_languages` from the environment and from SDL's list, compiled as Linux, Windows and Android do.

**Of the English source** (6.4): `menu_rows_test` (which questions warn, the keys, help and slot hint with a PlayStation
controller's names, the notes and toasts of the resets and the reload, the F4 row's help, the update status row has a value
box), `ui_layout_test` (`test_loss_warning_fits`), `input_test` (a missing, a partly wrong and an unreadable `input.cfg`).

**Existing tests:**

| Test | Add |
|---|---|
| `layout_test.c` | `menu_language` read, written, missing, bad |
| `ui_layout_test.c` | what goes first where a text is too long (6.3): labels, footer pieces, the detail card, value boxes; percent signs; glyph count and atlas size; header: in every style, section, window of the test's list, UI scale 80 to 150%, touch on and off: button present, whole own name for all eight (the globe alone only in a search that needs its room), inside the header, clear of X and pill, hit at its centre and in its touch area. On the phones at 100%: button and X at least `touch_px` high, the name at least 11 Android dp, the search pill there. Picker: nine entries and the bottom line inside the panel, none overlapping, hit at their centres; on the phones at least `touch_px` high with text of at least 11 Android dp |
| `name_event_test.c` | **The real code in place of its stand-ins:** `menu_move`, `menu_switch` (into the event block it takes from `menu.c`), a menu with all sections, `menu_touch_*`, and in the Android variant the real `vpad_menu_event`. Picker opened, chosen from and closed by keys, controller, mouse and finger; from the rows, a search with results, a search without, an armed prompt. Closing it leaves the menu open and the setting alone; focus back where it was opened from. Up from the first row, Down from the last; Tab, Shift+Tab, LB and RB, then Up, from the middle of Controls and from both searches. Nothing but accept acts on the button; Left / Right at the picker's edges. During a wait for a key, for either target, a click on the globe ends the wait and opens nothing. An atlas that fails: English for this run, the setting kept |
| the same, Android variant | finger down and up on an entry; down, slide to another entry, up; down, cancel; a second finger; a finger already down when the picker opens, then moved and lifted over an entry: nothing is chosen, and the next tap works; the second tap of a double tap on each entry, over rows and over sliders, lifted early and late; a tap anywhere on the button or an entry right after a controller's press, also with a second finger put down and lifted in between |
| `update_ui_test.c`, `update_flow_test.c`, `pause_view_test.c` | they include one source file without `ui_layout.c`: `menu_lang.c` joins their compile line, so their exact English also tests the lookup |
| `menu_help_fit_test.c` | `ui_detail_compute` in place of its copy |
| `name_chars_test.c`, `native/arabic/test.cpp` | `Ã Æ Õ Ÿ` and their composed forms on the stock font (5.1); `rtl_visual_line` unchanged |
| `ui_menu_check.py` | `menu_game_language()`; `MI_MENU_LANG` in `REQUIRED`, both platforms; `--android-lang-help` reads through `TR` and prints the two path texts in every language for `menu_help_fit_test` |
| `qol_test.c` | search: folded accents |
| `menu_rows_test.c` (new) | the menu's own row code on made-up settings: value, green and "Default" pill of each switch, the labels' scopes, the search in two languages, the toast of a save state, two toasts whose names are one word in French; the same in a program without save states |
| `menu_confirm_test.c` (new, from `menu-questions`) | `menu.c` up to its loop, on the desktop and as on Android: when a question is answered and when it is over (6.4), beside the picker, in every language in four windows, two of them with the buttons below the question, and in eleven usual sizes; late events, swaps that fail, windows without focus, minimized or too small, Arabic too; the switch of the save folder with every call for the disk failing once and from there on. A menu that changes (4.4): a finger put down, then another text size, a turned phone, split screen, a scrolled list, another section, a question that comes, goes or ends, a row of another shape, new rows, a search or another menu size, then the finger lifted at each of 480 places: it does what a tap does there now if the same thing is under it, else nothing; sliders, swipes and the scroll bar, also while the other window gets a new size; each of the seven sliders in five windows under a finger that swipes, drags, slants, turns back, hardly moves, is lifted or cancelled, or sees a new size, another value or section first; a press just after a question's buttons moved, and its end all the same; the selected row and the list's place in new sizes and new widths, from every row of three sections in every language, and after a list too low for the row; for each row of the table in 4.4 whose action is about something else, that changed and changed back, with the slot, the room or the version that the action got |
| `run_host_tests.sh` | its greps for texts in `menu.c` follow the new form and stay as strict |
| for the title's globe (14.14) | `menu_control_test.c`: the five states, a fade, other tasks. `ui_layout_test.c`: 17 windows from 320x200 to 3840x2160, every preset, one screen, a window each, widescreen, eight languages, no key, Esc, L3, both, three menu sizes, with touch, with the FPS figure: there, whole, clear of all texts, the notice and that; its touch area clear of the prompt and, where there is room, the bottom screen; its letters and globe at 1280x720, 1920x1080 and 1024x768, no larger anywhere than the prompt's or 13 dp (0.30 of a finger). `ui_reach_test.c`: rule R10, with the size of the menu's rows on Android, through `title_globe_event`, also with a cut-out and gesture edges. `name_event_test.c`, also as Android: press, double click, a held button, the eight ways to leave it, a choice, the ways out of the menu after it and after Esc, the press after each, the window closed, no question to the game without the app core. `input_test.c`: what is held is hidden until its release |
| new, in `platform_standalone` | `qol_report_text` with the game language `zh` and the menu language `ar` is ASCII, device and folder names aside |

**`ALBW_QOL_SCRIPT`** gets `lang CODE` (this run only, not saved; in PR 2 already) and `langmenu` (open the picker), for
screenshots, and `drawtime N` (draw the open menu N times and log the median), for gate 4.

## 9. Gates before merging

Each PR: 1, 7 and the parts of 8 it touches. PR 1: also 2 and 3. PR 2: also 2. PR 3: all but 2.
PR 4: also screenshots of the title screen, desktop and phone, with the update notice and with the on-screen buttons.

1. `bash tools/run_host_tests.sh`, and the Linux, Windows and Android builds, with no `albw_*` or `rtl_*` stub.
2. **English is unchanged:** screenshots of the six sections, a toast, the name box and the slot card at 1280x720 and
   1920x1080 on software GL, before and after PR 1 and PR 2. Only the texts named in 6.4, the "…" at a cut
   and name-box labels that did not fit before (5.3) differ, and no other pixel by more than 2 of 255. A bigger difference
   is explained in the PR or fixed. After PR 2 a few pixels at the edges of letters differ by 3 to 5, because the letters
   have other places in Inter's atlas (5.1).
3. `tools/route_gate.sh check vane` passes (`savestate.c` is touched). **A state saved by a build loads in that same build:**
   in the same process and in a fresh one; in PR 3 also in a fresh process with another menu language.
4. **Drawing time (PR 3):** the menu's drawing alone, from before `menu_draw` to after a `glFinish`, without swap and
   pacing, in the busiest section on the weakest device at hand (`drawtime`, section 8). Five runs of 300 draws per
   language, in turn. The median for Chinese and for Arabic is at most 1 ms above English. If one language's own runs lie
   more than 1 ms apart, the measurement is not good enough and is repeated.
5. Screenshots of every section and the picker in all eight languages, desktop 1280x720 and phone portrait, in the PR;
   also the button with focus, the picker with tick and selection on different entries, and an Arabic section with a
   changed setting.
6. The result of each step of 6.6, per language, in the PR.
7. Reviewed by a model family other than the author's; confirmed findings fixed red first; both families named in the
   merge basis.
8. The by-hand list below. Phone steps not done are named in the PR.

**By hand**

Desktop, once by keyboard only and once by controller only; steps 1 to 4 also by mouse only, **with the menu opened by
Esc** (a mouse cannot open it):
1. Open the menu, reach the globe without the search or a row's text, choose Arabic, and get back to English from
   there without reading.
2. From each of the six sections: the button is in the same place. Controller only, from the middle of Controls: reach it
   by LB or RB and Up; it is plain to see where the focus is.
3. Arm "Reset game", open the picker, close it: nothing restarts, and no prompt is left.
4. Open it from a search; close it (the query is still there); open it again and choose (the search is gone).
5. Close and restart the game: the choice is kept. Set Auto: it follows the game language.
6. Windows with a German display language and an English regional format, or the other way round: Auto follows the
   display language (the game follows the format: section 13).
7. Menu size 150% and a 640x480 window, in French and German: tabs, buttons and legend can be read.
8. Save and load a state in Chinese (F6, F7): the toasts are Chinese. Close the game, start it with an English menu, load
   that state: it loads, and the menu stays English.
9. Create a bug report in Chinese: `report.txt` is English.
10. Two windows, single-screen mode, and Name Entry with the game in Arabic and the menu in Chinese.

Phone (Pixel 6 or another), no controller:

11. Portrait and landscape: tap the globe, choose 简体中文, then English. No missed taps; the notch covers nothing.
12. Phone set to Portuguese, fresh install: the menu is Portuguese.
13. UI-BASELINE.md section 5, steps 1 to 6.

## 10. Documents to update

In PR 3, except the player-name rule and the font licences, which come in PR 2.

- **`translations/menu/README.md`** (new, one page): edit the `.po`, run `update` and `check`, what a missing Chinese
  character means (say so in the PR, a maintainer rebuilds the font), how to report a wrong word without any of that.
- **`README.md`**, a new part "Menu language" at the start of "Language":

  > The port's own menu (Esc) has the same eight languages. It follows the game language you chose, else your
  > computer's or phone's language. To change it at any time, use the button with the globe at the top right of the
  > menu; no restart is needed. With a keyboard or controller, change the section (Tab, LB or RB) and press Up: that
  > selects the button. The setting is `menu_language` in `layout.cfg` (`auto`, `en`, `fr`, `de`, `it`, `es`, `ar`,
  > `pt`, `zh`).
  >
  > - Français : Échap, puis le bouton au globe, en haut à droite.
  > - Deutsch: Esc, dann die Schaltfläche mit dem Globus oben rechts.
  > - Italiano: Esc, poi il pulsante con il globo in alto a destra.
  > - Español: Esc y luego el botón del globo, arriba a la derecha.
  > - العربية: اضغط Esc ثم الزر الذي عليه الكرة الأرضية في أعلى اليمين.
  > - Português (Brasil): Esc e depois o botão com o globo, no canto superior direito.
  > - 简体中文：按 Esc，再点击右上角的地球按钮。
  >
  > The translations were made with AI models and checked by a second one. **No native speaker has reviewed them
  > yet**: \<the languages this is still true for\>. If something reads wrong, tell us in an issue, in any language,
  > or edit the file in [`translations/menu/`](translations/menu/). Logs and bug reports are always in English.

  The seven lines are drafts and go through 6.6 with the rest; the release notes repeat them, and #193 is answered in
  Chinese as well.

  Also: "File" in "Pause menu sections" gets Menu language, `ALBW_MENU_LANGUAGE` goes next to `ALBW_LANGUAGE`, the
  player-name table loses "not upper-case `Ã Õ`".
- **`STATUS.md`**: under "Feature freeze", "work already in flight": "the Esc menu in the supported languages
  ([SPEC-menu-language](docs/specs/SPEC-menu-language.md); admitted by the owner on 2026-12-22, #193; no new game
  language)". A row in the SPEC table: "Admitted during the freeze by the owner. \<state\>; does not block 1.0. Text
  outside the game window: parked until after 1.0".
- **`docs/testing/UI-BASELINE.md`**: section 1, a row "Menu language: Up from the first row (from anywhere:
  Tab, then Up), Enter | Up from the first row (from anywhere: LB or RB, then Up), confirm | tap the globe; also Esc
  menu > File > Menu language". Section 3, File gets Menu language. Section 5, step 6 also: set
  Game language to Arabic with Menu language on Auto, see the menu in Arabic, and bring it back to English with the
  globe.
- **`AGENTS.md`** section 10, one point: "**Every text the port draws is wrapped** (`TR(slot, "...")`, a printf format in
  `TRF`, `native/platform/menu_lang.h`) and translated in the seven files of `translations/menu/`: run `python3
  tools/gen_menu_lang.py update`, fill in the new entries by the glossary and style guide, then `check`. A key's, device's
  or folder's name goes into it through `UI_NAME`. Never compare shown text in code, never build a sentence from pieces,
  never log a translated text." Section 6: the suite count, if it changes.
- **`packaging/licenses/`**: `NotoSansSC-OFL.txt`, and its line and Noto Kufi's ("menu and Name Entry") in
  `README.txt`.
- **[SPEC-player-names-i18n](SPEC-player-names-i18n.md)**: D4 and the LATIN_STOCK list (5.1).
- **`GLOSSARY.md`**: corrections found on the way.

## 11. Open questions for the owner

Each has a default, so none stops the work.

1. **Traditional Chinese systems (Taiwan, Hong Kong, Macau):** the next preferred language, else English (default;
   Android does the same), or Simplified Chinese, which some of these players read better than English? It is one line
   in `menu_lang_from_tag`.
2. **Text and rows are small on phones** (the scale is capped at 1.2). The header row and the picker
   get finger size here (4.1, 4.2). Shall the rest of the menu follow? **Built** as a change of its own: 4.4.
3. **A small globe on the title screen** for players who do not know that the menu exists? **A mouse alone cannot open the
   menu today,** so for someone with only a mouse in hand it is the only way in. **Decided by the owner on 2026-12-22:
   yes,** as a small PR of its own after PR 3:
   - the globe of 4.1 with the button that opens the menu (Esc; with a controller its menu button, as the footer names
     it), on the title screen only;
   - a click or a tap on it opens the menu, as Esc does. It is one more way in: UI-BASELINE.md section 1 and
     `ui_reach_test` get it;
   - it stands clear of the "Press A or Enter" hint, the update notice (top middle of the top screen) and Android's
     on-screen MENU button, in every window, layout and language; a host test computes all four boxes.

   **Built** (PR 4), as 14.14 says. One thing goes further than the second point: the click opens the menu **with the picker
   in front**, because who needs the globe cannot read the menu behind it.
4. **The game's "System" language can differ from the menu's Auto:** on phones nothing sets `LANG`, so a German phone
   gets a German menu over an English game; on Windows the game follows the regional format
   (`windows/loader.c:2788`) and the menu the display language. Default: left as it is here, listed in section 13, and
   the game's side fixed separately, because that changes the language in which some players' game starts.

## 12. Rejected

| Idea | Why |
|---|---|
| Follow the game language only | #193 asks for a menu that can differ, and the game cannot be Chinese without the player's own files |
| Numbered text ids | unreadable code, and a table to keep; the English text is the key and the fallback |
| JSON or CSV | no context for the translator, no free editor |
| Translations as loose files read at run time | paths and errors on every platform, and text a save state or a crash could meet; a few KB of const data have neither problem |
| Building the header at build time | a new input for every link script and the build cache; `menu_font.h` is committed too |
| Four-channel atlas for Chinese | four times the memory, no visible gain (5.2) |
| All common Chinese characters (3,770) | 2.9 MB in the package and 5.5 MB of memory, for device names and typed search text |
| A reserve of 200 characters nobody uses yet | D3 says only what is needed; the glossary's words are the reserve |
| The picker's names and the globe inside Inter's atlas | a second font pipeline to save one load of the script atlases when the picker opens |
| Both atlases in one RGBA texture | 3 MB more |
| Marks (U+200E) typed by translators or added by each `snprintf` | invisible, easy to lose; one rule at one place does it, and one macro for names (5.4) |
| L key and left trigger as shortcuts | 4.1 |
| `.incbin` for the Chinese atlas | 5.2 |
| Flags | a flag is a country, not a language |
| A language question at the first start | Auto is right for most, and the button is always there |
| A notice after the update that the menu is now translated | the button shows it |
| Mirrored layout for Arabic (one researcher for, one against) | 5.4 |
| Leaving the player-name rule alone when Inter grows (as one researcher advised) | the existing test forbids it, and it helps Portuguese names (5.1) |
| Several PRs, a few languages each | #193 asks for the hardest one, and a menu in two languages at once helps nobody (7) |
| Everything in one PR (rev 1) | too large to review or to undo during a freeze, and nothing could land before seven languages are checked (7) |

## 13. Known limits and risks

- **No native speaker has read the glossary or any translation.** Models share mistakes; agreement between them proves
  little. From the open menu English is two clicks or taps away, by keyboard or controller at most eight presses (4.1).
- A menu that turns German after an update makes English guides harder to follow. Search finds English words in every
  language, and the globe is the same everywhere.
- Every new English text now needs seven translations before the tests pass. That is D4's price.
- By controller or touch, the settings search takes ASCII only (`plat_text_entry`), so French, Arabic and Chinese
  players type English words there.
- The menu's Auto and the game's "System" can give two languages at once: on phones, and on Windows with a display
  language and a regional format that differ (question 4). The Menu language help says what Auto follows.
- On a Steam Deck in Gaming Mode `LANG` may be English whatever the Deck's language (SteamOS issue #2389, about a
  Proton game), so Auto can be wrong there.
- SDL keeps only the language and the last part of a tag (`zh_Hans_HK` arrives as `zh` + `HK`), so Simplified Chinese
  with region Hong Kong counts as Traditional on Windows and Android.
- With touch the header row grows, on a Windows laptop at the first touch.
- In a window of 400x240 with a menu of 150% most labels and values are cut, in English too: a slider or two arrows leave the
  label a few pixels. Less so at 640x480 with a display scale of 1.5. Only the questions and their warning are made to fit.
- The English label "Reset controls to default" still says "default", though a controller's own bindings give way to the shared
  ones; the translations do not (14.9), and the help and the question say it in English as well.
- Binding rows show key names as `input.cfg` has them ("Return"), also where the help says "Entrée".
- The Portuguese and Chinese words for Items, Gear and Pouch may differ from the fan translations the player adds.

**Measured with PR 2** (2026-12-23, a throwaway build with the drafted translations; llvmpipe, 1280x720, the desktop of the
build machine; medians of five runs of 300 draws, over the six sections):

| | Before PR 2, English | After, English | Chinese | Arabic |
|---|---|---|---|---|
| the menu drawn, to the end of `glFinish` | 3.36 to 3.61 ms | 3.38 to 3.60 ms | 3.25 to 3.47 ms | 3.46 to 3.65 ms |
| of it texts, layout and vertices, without GL | 0.54 to 0.75 ms | 0.54 to 0.76 ms | 0.54 to 0.74 ms | 0.67 to 0.84 ms |
| batches in a picture | 5 | 5 | 5 | 5 |
| font textures | 512 KB (and 1 MB once Arabic letters were shown) | 544 KB | 544 + 736 KB | 544 + 256 KB |

Arabic costs up to 0.16 ms more processor time here. A phone is several times slower, so gate 4 has to be measured on one.

**Measured with PR 3** (2026-12-23, the same machine and size, Controls, `drawtime 300`, five runs per language in turn):
English 3.58 to 3.61 ms, Chinese 3.52 to 3.54 ms, Arabic 3.81 to 3.89 ms.

**Not verified:** not checked on a device: the Android sizes, the cost of drawing,
`SDL_GetPreferredLocales` from the 32-bit Windows loader and on Android. How an AppImage started from Steam sees `LC_ALL`
and `LANG` was not tested. The Steam, SteamOS, Android and W3C statements come from the research and were not read again.

## 14. Review record

### 14.1 This document

Author family: Claude (Anthropic). Reviewer family: OpenAI (Codex, GPT-6.3 Astra), on rev 2. Rulings:

| Finding | Ruling | Where |
|---|---|---|
| F1 a mouse cannot open the menu | partly: said plainly, by-hand list corrected; the pill was the owner's question: yes, as PR 4 (section 11) | 1, 4.1, 9, 11 |
| F2 Tab in a search | accepted; the eight presses exclude a wait for a key | 4.1, 8 |
| F3 tests against stand-ins | accepted: the real handlers, the real touch bridge | 4.2, 8 |
| F4 name-box buttons unfitted | accepted | 5.3, 8 |
| F5 atlas upload unchecked | accepted | 5.2, 8 |
| F6 a click during a wait for a key | accepted: cancels, for either target, and is used up | 4.3, 8 |
| F7 legend split by bytes | accepted | 5.3, 8 |
| F8 performance gate | accepted: PR 3, drawing alone, tolerance | 9 |
| F9 stack-frame rule | accepted: removed; same-build save and load stays | 6.1, 9 |
| F10 admission | given by the owner on 2026-12-22 | head |
| F11 inflection and agreement | accepted | 6.2, 6.6, glossary |
| F12 to F14 wording, terms | accepted, each term judged by itself | glossary, style guide, 6.4 |
| F15 no-break space before `%` | accepted | 6.2, 8 |
| F16 scope | partly: the PRs stay; no English label or value is renamed; planted faults and the blind second translation dropped | 6.4, 6.6, 7 |

### 14.2 PR 1

Author family: Claude (Anthropic). Reviewer family: OpenAI (Codex, GPT-6.3 Astra), on PR #198 at `1418dd6f`. All nine
findings are accepted; each was reproduced by a failing test before the fix.

| Finding | Answer | Where |
|---|---|---|
| F1 `update` deletes a retired translation that differs from the active one, and the note of an untranslated text that leaves the code | both kinds of entry are compared, `check` too; notes are kept. Also: a note above a blank line, the note of a retired copy with the same translation | 6.2, 8 |
| F2 a second `msgstr` or a field out of order is accepted and then deleted | the file is refused and nothing written. Also: an entry half marked `#~`, an escape the script does not write, a note at the end of the file; `header` refuses as well | 6.2, 8 |
| F3 a table of plain texts and formats counts as what its last entry is; a plain translation in a variable can become a format | one kind per table, function or variable; the format argument is a literal, `TRF` or `TRFV`. Also: `N_` shown as it is, `TRV` and `TRFV` around the wrong macro | 6.1, 8 |
| F4 `update` writes a translation with wrong conversions into the header and reports success | the header holds only what `check` accepts; `update` and `header` name the rest and exit 1 | 6.2, 8 |
| F5 two weak functions without bodies in `platform.c` | default bodies, no pointer tests; `menu_rows_test` also runs as a program without save states | 6.4, 8 |
| F6 a controller called "Display" is shown as "Graphismes" | only our word for a controller without a name is translated; `check` refuses `TRV` of a name from outside | 6.1, 6.4, 8 |
| F7 the toast queue compares translated names | it compares the English ones and translates when it queues; `check` refuses a translated name there | 6.1, 8 |
| F8 protected words are found inside longer ones; one `{A}` for two | whole words; as many `{A}` as in the English | 8 |
| F9 the log's sentence for a save refused by a full range table changed | the old sentence, with an outcome of its own ("Cannot save state 1: ...") for the toast | 6.4 |

### 14.3 PR 1, second round

The same families, on PR #198 after those fixes. All six findings are accepted, each shown by a failing test first. The rule
since then: the script accepts what it can prove and refuses the rest with a message that says what to write.

| Finding | Answer | Where |
|---|---|---|
| R1 a write that fails (full disk) destroys a `.po` file | every text whole into a file beside its own, then all put in place; any failure leaves the old files | 6.2 |
| R2 a variable that may hold a translated text passes as a printf format | formats only in the proven forms, never a variable; `NF_` only in its own tables and `#define`s. One variable in the code (`g_upd.err`) became a number, four tables got names of their own | 6.1, 8 |
| R3 `update` drops a "needs work" mark and shows a retired translation | marks are always merged; a translation from a `#~` entry is marked `fuzzy` | 6.2 |
| R4 a file of another language is accepted, or two headers | refused before anything is written | 6.2 |
| R5 a toast's name in a translated variable | only `N_`, an entry of an `N_` table, or one of four listed functions, whose answers are checked too | 6.1, 8 |
| R6 `input.cfg~`, `input.cfg/../x`, `save-sets/../y` count as the name | what may stand beside a name is listed | 8 |

### 14.4 PR 1, third round

Random tests of the script by a fresh session of the author's family (Claude), on `335f10cc`: 32,400 `.po` files, 70,000
changes of the code, the seven finished files rewritten by gettext, polib and translate-toolkit. All seven findings are
accepted. A small random test with a fixed seed is now part of `gen_menu_lang_test.py`.

| Finding | Answer | Where |
|---|---|---|
| F1 the branches of an `#if` inside a call or a function's first line are read as one, so a plain text passes as a format | an `#if` stands only around whole statements, functions and entries. Also: after a `#define` with a `;` inside a function no format in it was checked | 6.1, 8 |
| F2 a translation typed into `msgid` is deleted | every text that leaves the code is kept as `#~` | 6.2 |
| F3 `update` writes files it cannot read again (an empty text, a line break in a context, `\r`) | such texts are refused; what is written is read again first | 6.2, 8 |
| F4 a read-only or open file on Windows: some files new, some old, a temporary file left | every file is tried before the first is replaced | 6.2 |
| F5 `(ui_fmt)(...)`, a second name, `asprintf`, a variable called like a `#define` | known names only as `NAME(...)`, other printf functions refused, a name that is also a variable is no format | 6.1, 8 |
| F6 Weblate's no-break spaces in French are refused | read as normal spaces where the script puts its own | 6.2 |
| F7 the header's marks are dropped; an empty context is never found | kept; refused | 6.2, 8 |

Found while fixing: a file with the line ends of old Macs (CR alone) that begins with a comment was read as one comment, and
emptied.

### 14.5 PR 1, fourth round

Author family: Claude (Anthropic). Reviewer family: OpenAI (Codex), on `51c13906`. All seven findings are accepted, each shown
by a failing test first.

| Finding | Answer | Where |
|---|---|---|
| G1 `TRFV(name)` passes inside the toast helpers | only `TRV(name)` | 6.1, 8 |
| G2 `#= fuzzy` is read as a comment, and the translation is shown | a mark like `#, fuzzy` | 6.2 |
| G3 an indented `Language:` line of another language is accepted | every such line counts, indented or not | 6.2 |
| G4 a `.po` file saved while `update` runs is overwritten | compared again right before the files are replaced | 6.2 |
| G5 `input.cfg-Backup.bak` counts as the name, in every language | German only, a whole noun, then what may end a name | 8 |
| G6 `if (name == NULL)` is reported as a change of the name | a comparison is none | 8 |
| G7 messages with examples that do not compile; an unnamed invisible character; a no-break space before a percent sign refused | whole calls with a slot; its name and what to type; read as a normal space where the script puts its own | 6.2 |

### 14.6 PR 2

Author family: Claude (Anthropic). Reviewer family: OpenAI (GPT-6.3 Astra), on PR #200 at `98f4ea9f`. All six findings are
accepted, each shown by a failing test first.

| Finding | Answer | Where |
|---|---|---|
| F1 when `glBindTexture` fails, the loader writes into the texture bound before | the binding is read back; a refused one is a failed load without a write | 5.2, 8 |
| F2 a word that fits goes to the next line when the space after it does not fit: a Chinese help text needed four lines, of which three are drawn | the space counts first, in a text with Chinese. All others keep their lines: compared at 0.5 million widths for each of six languages | 5.3, 8 |
| F3 the search for right-to-left letters reads one byte past a text of given length | not read | 8 |
| F4 an Arabic text is cut too early, because a longer start can be narrower | the next four letters are tried too | 5.3, 8 |
| F5 a name wrapped over three lines or more has its signs the wrong way round on the lines between | the lines know that they begin inside a name | 5.4, 8 |
| F6 `menu_text_test` fails where `char` is unsigned, and its Chinese samples have characters without a glyph | ASCII words are asked for as such, the suite runs it with `-funsigned-char` too; every Chinese sample is checked for its glyphs first | 8 |

### 14.7 The English source, before PR 3

Reviewer family: OpenAI (Codex, GPT-6.3 Astra), two reviews of the first translations. What both found wrong in the English
itself was checked against the code and corrected there first; the translations follow.

| Finding | Ruling |
|---|---|
| questions that cost progress: the warning is cut, or missing | accepted: the footer (6.4) |
| the reset of a controller removes its own bindings, or resets the shared ones | accepted: question, footer, help, notes, toasts |
| "(older build)" | accepted: only the build's hash is compared |
| "this run only", "replaces this slot" at the cut end | accepted: they come first |
| "folder name too long" | accepted: it is the path; in the log it stays |
| "(defaults kept)" | accepted, and a fault behind it: a read error counted as the end of the file |
| A and X in help and slot hint | accepted |
| "not a 120 Hz display"; the F4 help in the custom arrangement; the save set's help; "Zoom" | accepted |
| the update status has no value box | accepted. The same holds for the values of all action rows ("Resume", "Open", "24 h", the date beside "Load state"): they are only searched, never drawn. Left as it is |
| "Arabic names show only in Arabic" needs "the game" | the comment says so; each language writes it out |
| "Cannot load state %d: empty" | stays: the comment says that the slot is empty |

### 14.8 PR 3, two checks before its review

At `71f77714`: the menu used as its players would, with injected events and pictures, and the code read, run and changed line by
line to see what the tests notice. All seven findings hold, each shown by a failing test first (the French word aside).

| Finding | Ruling | Where |
|---|---|---|
| "Search  /", but "/" needs Shift on a German, French, Italian or Spanish keyboard, and the event names the key without it | accepted: what key and Shift give together counts (`SDL_GetKeyFromScancode`), and the number pad's "/". In part for Arabic: SDL names the keys of a keyboard without Latin letters as an American one does, so the key at the place of the American "/" worked; now the one that types it works too | `menu_key_search` |
| at 150% in a small window a Chinese note in the footer is cut, and with it the folder | accepted, and wider: the longest note (bug report saved) was cut in French, Italian, Spanish and Arabic too, where the English one is whole | 6.3 |
| "Retour arrière : défaut" reads as "fault" | accepted: "par défaut" | `fr.po` |
| opened with a controller, the menu names keys until the first press | accepted; older than this work | 4.1 |
| the second tap of a double tap moves a slider, or presses a row when it is lifted after the 350 ms | accepted | 4.2 |
| the first tap after a controller's press can miss the button or an entry | accepted | 4.1 |
| eleven changed lines that no test notices | accepted: each is noticed now | 8 |

### 14.9 PR 3, the second model's two reviews

Author family: Claude (Anthropic). Reviewer: the second model family of 14.6 and 14.7. One review of the code, one of the texts;
all findings are accepted, each fault of the code shown by a failing test first. The findings on armed questions (confirmed
before they are drawn, hover, expiry, Back held down) and on the message of a failed copy of the saves are faults of the menu
from before this work: they have a PR of their own, from `master` (branch `menu-questions`).

| Finding | Ruling | Where |
|---|---|---|
| F3 questions and their buttons are cut at 400x240, and at 640x480 with a display scale of 1.5, both with a menu of 150% | accepted: a line of its own for the question. At 400x240 five of them were cut at 100% too (Italian, German, Spanish) | 6.3, 8 |
| F6 Android: the end of an ignored second finger switches the hints to touch and moves the picker under the first | accepted: also the button, and a touch that is taken away | 4.1, 8 |
| F7 `ui_text_from_left` and other new helpers are not on the script's lists | accepted: 22 helpers were missing, and the picker's functions; the test finds the next one | 8 |
| ar, it, pt: "Reset controls to default" promises defaults that a controller with its own bindings does not get | accepted; French, German, Spanish and Chinese do not promise them. The English label had no comment and has one now; the label itself stays (13) | the `.po` files, glossary |
| ar, zh: the help of Walk reads as if Link walked by himself | accepted: the press switches slow walking on and off. The other languages speak of the action | |
| ar "Press button...": which button | accepted: the controller's; it fits | |
| zh "swap interval 1 refused", "Both"; de "no frame interpolation here"; pt "Reset shared bindings?" | accepted | |
| fr "Undo", "Remove controller's own bindings?", "Replace saves & restart?" | accepted: the questions are whole sentences now that they may take a line of their own | |

No character is new: the Chinese atlas is the same. The questions were looked at in the game too, at 400x240 and at 640x480 with a
display scale of 1.5, a menu of 150% and a controller, in all eight languages (Linux, llvmpipe); not on a device.

### 14.10 Questions that wait: `menu-questions`, merged here

The branch (#204) answers the findings on armed questions of 14.9 and was merged here twice. The first time, up to `bb7d60bb`,
an independent check of it drove the real `menu.c` and `vpad.c` with
random events and made every file operation of a save-folder switch fail in turn: no action without its own question, no save
lost. Its findings, each shown by a failing test first:

| Finding | Ruling | Where |
|---|---|---|
| F1 the pointer, on its way to Confirm, ends the question when it passes over another row | accepted: it selects none meanwhile | 6.4 |
| F2 the test does not pin the 350 ms, and one of its checks cannot fail | accepted: 340 and 360 ms, a menu that cannot be drawn | 8 |
| F3 a failed `fsync` counts as a copy | accepted: it is a failed one, as in `save_guard.h` | |
| F4 a press made while the question's first picture hangs in the buffer swap answers it | accepted: the time starts after the swap (since then by the press's own time, below) | 6.4 |
| F5 a file cannot take its place, and those before it cannot be put back: a mix of two save folders, and no word of it | accepted: the note names the folder in `save-backup/` with the old ones (one new text). A process that ends between two renames still leaves a mix; the old saves are whole in that folder | |
| F6 Enter on a search result and a click in one poll: the click is looked up in the old picture | accepted, though older than this work | |

The new text uses no new character.

The second time, up to `693525a7`, with the answers to #204's two reviews:

| Finding | Ruling | Where |
|---|---|---|
| a copy written into a `NAME.new` that was a link to the live save; a read error taken for the end of a file; a link that leads nowhere taken for no file | accepted: copies are always new files, an error stops the switch | 6.4 |
| a press found late, after a slow picture or a slow list of folders, counts as an answer | accepted: the time it was made decides, the question's end too | 6.4 |
| the question is taken for seen when the swap failed, or the window is minimized, covered, without focus or too small | accepted, with a way out where the system never says otherwise | 6.4 |
| a key in the other of two separate windows answers | accepted: it brings the menu's window to the front | 6.4 |
| the game writes a save while its folder is switched | accepted: its saving is held from before the copies to the restart | 6.4 |
| a save that is a link is replaced, or its target is | accepted: no save folder is loaded over it | 6.4 |
| a file that could not be removed again when the switch was undone is not mentioned | accepted: the log names it | 6.4 |

No English text is new or changed, so the seven translations are the same. For a switch that cannot be undone #204 says "Some
saves were switched"; here it stays "Only some saves were replaced", as translated. Found while merging: an Arabic question in a
window of 100x200 (separate windows) could be answered though its beginning, at the right, was outside; and the same window has a
place for the English question here, because its buttons stand below it (6.3).

### 14.11 The row's English name

Asked for by the maintainer (cmcrann), whose own draft of the menu's languages (#201) has it: the row in File always says "(Menu
language)" too (4.3). `menu_fit_test` asks for the label, for the search in every language, for the order of the Arabic line,
and for a label that is whole and has no word in two, in twelve windows at 80 to 150% and with a display scale of 1 and 1.5. It
failed first: at 400x240 and 150% the row's label was cut in every language but Chinese, the English one too, once the setting was changed,
and the German one was broken as "Menüspra / che" there and at 640x480 with a display scale of 1.5.

### 14.12 The search box in a small window

A check of the Windows build found no search box at 400x240 with a menu of 150% in Portuguese: "Português (Brasil)" and the
arrow left about 63 px of the header, less than the 90 px a box needed, so what was typed did not show, though the search worked. The
button is the globe alone there while the search is on (4.1). `menu_fit_test` failed first, at 140 and 150% in that window only.
The same check found that no test noticed when a word was broken in two although smaller letters kept it whole (now `menu_fit_test`).

### 14.13 The row's label in every window

The review by another model family: the label was cut at 400x480 and 150% in Chinese, and at 640x240 with a display scale of 1.5 and
150% in Portuguese; `menu_fit_test`'s twelve windows missed both. A sweep from 320x200 to 1300x800 (menu 80 to 150%, display
scales, touch, Auto and chosen, eight languages) found 13,415 cut labels in 1.1 million rows (every 40 px) before the rule of 4.3, and
none in 4.2 million (every 20 px) after it. `menu_fit_test` keeps a part of it that covers each layout. It also found the detail
card's title cut in Arabic and Chinese at 80%: its two lines are higher than 34 dp there. Two smaller findings: the English menu's
search did not find the shown "Français", and no test noticed when Android's languages were read as Linux's. The next
review: a language chosen in a small window made the row higher than the list still showed; the list now scrolls to it.

### 14.14 PR 4: the globe on the title screen

**When.** The game itself says it (`albw_title_shown`, `native/sdk/menu_control.c`): the running task is TaskFileSelect, its state
machine is in `cState_Wait` (2 of 0 black, 1 the triangles, 2 the logo and "Press A", 3 the logo fades, 4 the file list), and no
fade runs. No timer and no look at the picture. `at_title()`, which the update notice uses, would not do: it is true in all five
states and in every task that is not the game. Seen in the real game: the triangles, the file list and the story's pictures, which
come after about 45 s without a press and are the game's own task as play is, have no globe; after a save state made at the title is
loaded, and after the return from the story, it is there; with the European and the American ROM. The game is asked once a frame,
while its app core is held (`title_globe_frame`, after a state was loaded); every picture and `menu_run_end` go by that answer.

**Size.** The name has 18 dp (17.9 px at 1280x720, 25.2 at 1920x1080), with touch 0.41 of a finger (20 sp), the globe is about 1.15 times
as wide as it was beside letters of 13 dp, the box 1.8 times the letters' height. Both were smaller at first (13 dp, 0.30 of a finger); the owner found
the text too small and the globe a little. They grow no larger than the prompt's own (0.068 of its screen's height): so
15 to 18 sp on an upright phone, 14 to 15 where a phone lying down shows both screens. With a controller an upright phone shows the button's "L3" too, in
every language at that same size (PR 4 first made the name smaller for it, 14 to 16 sp in most languages, or left "L3" out).
The name goes before the key: at a large menu size, or with integer scaling, a phone can lack the room for both, and "L3" is left out.
Two sizes go before the prompt's limit: the 13 dp (0.30 of a finger) of before, and on Android the menu's rows (4.4), which the name is not below wherever there is room, also at a larger font size
of the system. Where one of them is larger than the prompt, so is the name: by up to a tenth on phones (简体中文 upright in
widescreen: 45 px beside 41), by more on nearly square windows and foldables, where it was so before.

**Where.** `ui_title_globe_compute`: the window's lower left corner, else the lower right, else the same at the top screen's lower
edge, else above the copyright line in that; in each place first with the key, then without it, in four sizes down to 13 dp (on
Android to the menu's rows). One exception: where at the full size, with the key, only the copyright line is in the way, it stands just
above that line before it gets smaller and, on Android, before the key is left out. That is where it is on an upright phone with a
controller and on some lying down; on a PC only where the name would be smaller otherwise, as in small windows. Then in the same places and an upper corner as small as 11 px, with touch 0.24 of a finger: a smaller name
rather than none. It must miss the
logo, the copyright line, the FPS figure, the prompt in its language and the bottom screen's "Press A". Its whole touch area misses
the prompt and the bottom screen, where any press starts the game: rather than take some of that it stands without the name; only a
bottom screen that leaves no room at all loses a corner to it. Below is first because the notice, the toasts and the FPS figure
are above: it never moves when one of them comes. Android's controls push it along the edge, by all a finger can hit of them; in portrait it stays beside or in the
top screen's picture: beside the copyright line, above it with a controller's key and for the longest name (Português (Brasil)). In windows up to 400 px wide it can stand above, where the notice (12 s) and the toasts come: it
waits there until they have gone. It also keeps clear of the edges a phone reports as not safe (the camera's cut-out, where the system's
gestures begin). Where that leaves no room for the name, the globe stands alone; where not even for that, it uses the gesture
edges too, in which a tap works. In smaller windows it is left out where it does not fit.

**What it does.** A press opens the menu with the picker over File. Left without a choice (Esc, B, X, a click beside it), menu and
picker close together: one step back to the title. After a choice the menu stays, in that language, with the focus on its globe
button: who came this way sees that there is a menu. The press never reaches the game, however long it is held. The same holds for
whatever closes the menu at the title, by the globe or by its key, with a choice or without: the click, the key, the controller's
button are not the game's (each of them would start it; `menu_run_end`), nor is the second half of a double click or double tap
that closed it: the same button or a finger, within 350 ms, near the same place. Any other press at once is the game's. It names
what is really bound: Esc, "Esc / L3" with a controller connected, as the update notice does, because the one that is plugged in need not
be the one in the player's hands; on Android only L3, and nothing without a controller, as MENU is on the screen. The picker opened by it names keys after a mouse, none after a finger. The update notice stays as it was.

**Not part of it.** It takes no focus: a controller or a keyboard opens the menu with the button it names. It is no picture of the
game: screenshots of the bug report, save-state previews and the route gate's hashes read the game's own two screens.

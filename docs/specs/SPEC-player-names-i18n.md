# SPEC: Player Names in Every Supported Language

| | |
|---|---|
| Status | **APPROVED (rev 4, 2026-12-20); rev 5 (2026-12-21) re-bases it on `master` after #182 and #183; rev 6 (2026-12-21) takes in rev 5's review; rev 7 (2026-12-22) the review of the code; rev 8 (2026-12-22) that review's second round; rev 9 (2026-12-22) adds `Ã Æ Õ Ÿ`. Phase 1 is implemented; the owner's checks of 7.3 are open.** Phase 0 is done (section 6). Phase 1 ships before 1.0; Phase T comes right after it and does not block 1.0; Phase 2 waits until after 1.0 unless asked. The owner's decisions are settled (section 10) |
| Base | `origin/master` @ `980bdd74` |
| Related | PR #182 (Arabic player names, `9c928765`), PR #183 (20 December Arabic translation, USA ROM, `6e54afc5`), PR #180 (Windows UTF-8 manifest), #169 / #176 (translation packs), [SPEC-android-translation-import.md](SPEC-android-translation-import.md), README "Language" |
| Decision owner | Sean |

All paths are relative to the repository root; links are written relative to this file. Line numbers were checked
against `980bdd74` and drift: when they disagree, go by the named symbol. *(verified)* facts were re-read in this
checkout. Other facts carry a confidence: **H** (our own source, the decomp, or data parsed from committed files or
in Phase 0), **M** (public libctru / SDL3 documentation, recalled), **L** (inference). Decomp function names use USA
numbering.

**Guiding rule.** A name typed in the port's name box may hold only characters that the font the game *actually
mounted* can draw *and* that the port's own name box can draw. Where the mounted font is not one we know, the box
falls back to a best-effort ASCII set. No engine change to the font code, no new font, no ROM data in the repository.

## 1. Problem

The owner's goal: what #182 does for Arabic (type a name in your language's script and see it in game) should hold
for every supported language: en, fr, de, it, es (the USA ROM has en / fr / es; de and it fall back to en), Arabic
(bundled, both ROMs), and the two fan translations the player adds, Brazilian Portuguese and Simplified Chinese.

On `master`:

- **French, German, Italian, Spanish and Portuguese players cannot type an accent in the name box.** `ne_add`
  (`native/platform/menu.c:3168`, test at `:3170`) takes U+0020-007E, plus the 36 Arabic letters when
  `g_ne_arabic_ok`. `é ü ñ ß ç` are dropped without a message. *(verified)*
- **The box accepts two characters the stock fonts cannot draw**, `@` and `\`; they show as blanks in game (the
  Arabic font has `\`, not `@`). `%` draws, but the original keyboard refused it (D3).
- **A refused first key wipes the default name:** `ne_add` clears the fresh `"Link"` before it checks the character
  (`menu.c:3169-3170`). *(verified)*
- **A letter typed as base + combining mark loses its mark** (`e` + U+0301 gives `e`).
- **A name in letters the active font lacks draws blank** (an Arabic name under English, `Zoë` under Arabic). Policy
  in 5.4; the fix for the common cases is Phase T.

### 1.1 Already delivered: do not redo in Phase 1

| Delivered on `master` | By | Where |
|---|---|---|
| Arabic letters, keypad, D-pad cycle, letter switch, shaped drawing in the box | #182 | `menu.c` Name Entry, `ui_layout.c`, `menu_font_ar.h` |
| Forms the game font lacks (U+FBE8 / FBE9) never produced; every form Name Entry can produce is in the overlay's Arabic atlas, tested | #182 | `native/arabic/rtl_core.h`, `native/arabic/test.cpp`, `ui_layout_test.c` |
| The hint line fits at every UI scale and on compact windows, one or two lines, own wording with no controller | #182 | `ui_ne_legend`, `ui_ne_layout_compute_page` |
| README sentence and in-box note: Arabic names show only in Arabic (5.4) | #182 | README "Language", `UI_NE_NOTE_AR` |
| UTF-8 to UTF-16 with whole characters and the 10-unit limit; `ALBW_PLAYER_NAME` in any UTF-8 | #182 | `services.c` `ALBW_SWKBD_TEXT_BLOCK`, `swkbd_text_test.c` |
| Arabic on the USA ROM, and its recipes checked without a ROM | #183 | `archive.c`, `recipes_usa.bin`, `check_recipes.py`, `files_lang_test.c` `arabic()` |

## 2. Research

### 2.1 Where the name lives and how it is drawn *(verified, H)*

- Stored in `Save_N.bin` at `0xD60..0xD75`: UTF-16LE, at most 10 code units plus NUL
  (`docs/research/save-layout-notes.md:49`). Logical order, unshaped. An empty name is filled at save time with a
  default text from the message data (`func_00320DB0`).
- The original called the system keyboard with max length 10, "not empty, not blank" and filter flags `0x1F` (digit
  cap, no `@ % \`, profanity) (`decomp/src/src/work7/ds2/f_0019ACC8.cpp`; field meanings M).
- `func_00584084` copies the live name into a caller's buffer. It has exactly two callers
  (`native/refs/tools/callers.pkl`): the player-name tag (`native/compilefix/func_00179BC4.c:79-117`, case 0, capacity
  11, spliced by `func_00178AE8`) and `func_002E2A54` (`native/compilefix/func_002E2A54.c:186`). The second is **not a
  display path**: it fills a CRC-32-checked 0x3C-byte record for `func_002E29F8` <- `func_00281798` case 0, which case
  6 hands to `func_004C684C`, next to the CECD code; most likely the StreetPass record (L). How the file-select slots
  get each file's name is **not traced** (Phase T step T0).
- Every text the game draws, the file-select name bar included, uses the region's MessageFont (Phase 0). In Arabic the
  reader hook `func_004204D8` (`native/arabic/hooks.cpp:172`) shapes and reorders at draw time; otherwise it returns
  each unit as is.
- **A missing character draws the font's alternate glyph:** `func_0056F70C` uses the FINF alternate index on a CMAP
  miss, with no bounds check. In every font we know that is glyph 0 = U+0020, so it draws blank. A malformed fan
  font has no such guarantee (the game's own text would hit it first).
- The port's box draws `?` for a glyph its atlas lacks (`ui_font_glyph`, `native/platform/ui_layout.c:150-167`: it
  never returns NULL, so "has a glyph" means `g->cp == cp`).

### 2.2 Which font draws the name: decided by what is mounted *(verified, H)*

The font is whatever `<R>/RegionBoot.szs` (`R` = `EU` or `US`, the running ROM) is once the RomFS overlay is mounted,
fallbacks included. The language alone does not decide it:

- **Arabic** owns this ROM's `<R>/RegionBoot.szs`, on either ROM: `vrom_walk_locked` sends every path
  `arabic_archive_size` names in this ROM's own region folders (and the shared ones) to `translate_file` before it
  looks at a host file (`native/sdk/fs.c:737-746`). If any archive does not match, Arabic is dropped and the loader
  mounts again in English (`fs.c:1035-1038`).
- **Translation packs** (`files_langs[]`, `fs.c:820-825`): `need[]` lists only the files that must be there
  (Portuguese: `_English/LanguageBoot.szs`; Chinese: that and `/RegionBoot.szs`). The walk mounts **every** archive the
  pack has in a region folder (`convert_file` / `check_file`, `fs.c:751-756`), so a Portuguese pack that ships
  `RegionBoot.szs` replaces the font too. A pack that fails falls back to English and mounts again (`fs.c:1026-1029`).
- **Plain RomFS overrides** (`ALBW_ROMFS_DIR`, or `albw-port/romfs` in the data folder) mount any file they hold
  (`vrom_try_override_file`, `fs.c:757`), `RegionBoot.szs` included. The fallback mounts above read this folder too.

Every mounted file goes through `vrom_add` (`fs.c:440`; its four callers are the four functions above), so one place
sees them all:

| Font source after mount | When | Coverage |
|---|---|---|
| **STOCK** | Nothing mounted at `<R>/RegionBoot.szs` (no overlay; a Portuguese pack without it; a fallback that mounts nothing there) | Known exactly (section 6) |
| **ARABIC** | It came from `translate_file` | Known exactly (2.3), the same for both ROMs |
| **REPLACED** | It came from a host file (Chinese always; Portuguese or a plain override if they ship it) | Unknown: best effort |

**Not seen by this: a ROM whose own RomFS already holds another font** (a dump with a fan translation patched in).
Nothing is mounted, so it counts as STOCK. The port checks a ROM's product code, not its RomFS (`fs.c:1180-1203`).
Decided: a known limit, documented, with no detection (section 10).

### 2.3 The Arabic font's character map *(verified on `980bdd74`: parsed from the committed recipes, no ROM)*

The `EU/RegionBoot.szs` recipe (`recipes.bin`) and the `US/RegionBoot.szs` one (`recipes_usa.bin`, whose `FROM_EU`
copies read the EU recipe's instruction bytes) both rebuild a font whose CMAP (method 2, 294 entries, U+0020-FF1F)
lies wholly in bytes the repository holds. The two CMAPs are **identical**, and #183's new translation did not change
them. Glyph 0 is U+0020 and nothing else. The USA recipe's FINF is literal, alternate index 0; the EU one is copied
from the ROM (the stock font's, index 0 per Phase 0: L).

- **Has:** ASCII except `@`; `¡ © « º » ¿ À Á Ç È É Ê Í Ï Ô × Ú à á â ç è é ê í î ï ñ ó ô ù ú û ü Œ œ`; Arabic
  punctuation and harakat (not U+064C); every form U+FE80-FEF4; arrows, `♥ ♪`, 22 PUA button icons.
- **Lacks,** of the letters the overlay can draw, **`Â Ã Ä Æ Ë Ì Î Ñ Ò Ó Õ Ö Ù Û Ü Ÿ ß ã ä å æ ë ì ð ò õ ö ø ÿ`** (29). Also
  the lam-alef ligatures U+FEF5-FEFC: the game shapes with ligatures off (`hooks.cpp:165`), the overlay with them on
  (`hooks.cpp:610`; cosmetic, N6).

So under Arabic "Hélène", "José" and "Müller" render; "Zoë", "Björn", "João" and upper-case `Ñ` / `Ü` show blanks.

### 2.4 Input paths *(verified unless marked)*

| Path | On `master` |
|---|---|
| Physical keyboard, Android soft keyboard | `SDL_EVENT_TEXT_INPUT`, each code point into `ne_add` (`menu.c:3261-3262`). OS layouts and dead keys deliver precomposed letters (M); some IMEs and macOS deliver a base letter plus a combining mark (M) |
| Controller | D-pad cycles `ne_chars` (68 characters, none of `@ % \`; `menu.c:3144`) or `ne_ar_chars` (36 letters) per page (`ne_cycle`, `:3185`); North switches pages (`:3293`) |
| Touch / mouse | `ne_hit_tap` (`menu.c:3242`): keypad letters (`NE_ROWS`, `ui_layout.c:893`, rows of at most 16; `keys[68]`, `ui_layout.h:166`) |
| `ALBW_PLAYER_NAME` | `getenv`, UTF-8, cut to 10 units; no filter, by ruling; skips the box (`services.c:471-491`) |
| Initial text | Always `"Link"` (`services.c:479`): the initial-text offset is -1, and the game's localized default name arrives as arg4, which `func_003E426C` ignores (N5) |
| Settings search | The box is its editor (`menu_search_pad`, through `plat_text_entry`) when it is opened **with a controller** (Back / View in the Esc menu, also while a search is on) or **by touch** (Android: a tap on the search field, `vpad.c` `vpad_menu_event` -> `menu.c` `menu_touch_click_norm`). A key or a mouse click opens the menu's own search line, which never calls `ne_add` |

`plat_name_entry` (`menu.c:3526`) passes `albw_arabic != 0` to `ne_open`. `platform.c` is one translation unit: it
`#include`s `ui_layout.c`, `ui_draw.c` and `menu.c` (`platform.c:3989-3991`), and neither link script takes other
`native/platform/*.c` files by itself.

### 2.5 Saves across languages and devices *(H for the code, L for the 3DS)*

Language changes need a restart, so scripts mix through save files, not live. Save sets take the same four `.bin`
files. A 3DS save with an accented name renders under any stock font. An Arabic name saved by the port draws blank on a
real 3DS.

## 3. What is achievable, per font source

| Font source | Achievable | Verdict |
|---|---|---|
| **STOCK** (en, fr, de, it, es on either ROM; Portuguese unless its pack ships `RegionBoot.szs`) | ASCII minus `@ % \` (92) and the 58 accented letters both stock fonts and the overlay draw | **Do it**: keyboard in Phase 1, controller / touch in Phase 2 |
| **ARABIC** | The 36 Arabic letters (delivered), ASCII minus `@ % \`, and the 29 accented letters the Arabic font has | Phase 1 adds the accented letters |
| **REPLACED** (Chinese; any pack or override that ships `RegionBoot.szs`) | Best effort: ASCII minus `@ % \` | **No CJK entry** (N1); runtime CMAP reading is Phase 4 |

## 4. Goals and non-goals

**Goals**

- G1. One rule, `name_cp_allowed(font, cp)`, for the **mounted** font source, used by every interactive input path of
  the player-name box. Not by the settings search, not by `ALBW_PLAYER_NAME`.
- G2. For a known font the rule is "game font has it AND overlay has it", ASCII included. For an unknown font it is a
  fixed best-effort ASCII set, documented as such.
- G3. Players of all five stock-font languages and Portuguese (unless its pack replaces the font, section 9) type
  accented names on a keyboard (Phase 1); controller / touch later (Phase 2).
- G4. A defined language-switch behaviour (5.4), with no change to stored names.
- G5. Host tests for the rule, the font-source detection, the editing helpers, and both Arabic recipes.

**Non-goals**

- N1. **CJK name entry**: the fan font is unknown, the atlas costs MBs, no demand.
- N2. **Per-glyph font fallback in `nw::font`**: risky for determinism and performance; Phase T covers the need.
- N3. **Rewriting the stored name.** The save keeps what the player typed; Phase T changes only what is drawn.
- N4. **Profanity filter, 5-digit cap, "not blank"** (swkbd flag parity).
- N5. **Restoring the game's localized default name** (arg4, 2.4). A separate small bug; file it.
- N6. **Matching the overlay's lam-alef ligatures to the game** (cosmetic, separate).
- N7. **3DS save import / export** guarantees.
- N8. Any ROM data, font bytes or glyph images in the repository. Lists of code points only: they are facts about what
  a font covers, not a part of it.
- N9. **Filtering `ALBW_PLAYER_NAME`** (owner ruling: any UTF-8).
- N10. **Growing the Latin overlay atlas for names alone** (D4).

## 5. Design

### 5.1 Phases

| Phase | Ships | Depends on |
|---|---|---|
| 0 (**done**) | Coverage of both stock MessageFonts, FINF alternate, the file-select font (section 6) | - |
| #182, #183 (**merged**) | Section 1.1 | - |
| 1 (before 1.0) | Font-source detection, the character tables, `ne_add` that validates first and composes marks, the code-point lists and tests. Work list: section 7 | - |
| T (right after Phase 1; does not block 1.0, D6) | Display-only, name-scoped transliteration of letters the mounted font lacks (5.5) | Phase 1; ships only if T0 finds name-scoped hooks for the tag and the file-select slots, else the owner decides |
| 2 (after 1.0 unless asked) | Accents keypad page and D-pad cycle for STOCK; Android `TEXT_NAME` input properties (5.6) | Phase 1 |
| 3, 4 (not recommended) | Restart-prompt warning about a name the target font cannot show; runtime CMAP read of the mounted font (makes REPLACED exact) | Phase 1 |

### 5.2 The character rule (Phase 1)

New module `native/platform/name_chars.{c,h}` (no SDL, host-testable):

```c
/* the font that draws the player's name: what is mounted at <R>/RegionBoot.szs (sdk/fs.c) */
enum { NAME_FONT_NONE = -1, NAME_FONT_STOCK, NAME_FONT_ARABIC, NAME_FONT_REPLACED };
int albw_name_font(void);                             /* sdk/fs.c; weak in platform.c: STOCK */
int name_cp_allowed(int font, uint32_t cp);           /* 1 when cp may be typed into the player name */
uint32_t name_compose(uint32_t base, uint32_t mark);  /* the precomposed letter, or 0 */
```

- **`name_chars.c` must be `#include`d by `platform.c`** before `menu.c` (2.4). Left out, its functions are undefined
  at the link and `gen_stubs.py` turns them into fatal stubs, and the forbidden-stub check does not see them: it
  matches `albw_*`, not `name_*`. The source check in 7.1 covers it.
- The font query is named **`albw_name_font`**, not rev 4's `fs_name_font`: the `albw_` prefix puts it under the
  link's forbidden-stub check (`tools/link_checks.py`), and `platform.c` gives it a weak default next to
  `albw_rom_usa` (`platform.c:31`), as AGENTS.md section 1 asks.
- **In `fs.c`:** `VromWalkCtx` and `vrom` each get an `int name_font` (0 = STOCK). `vrom_add` sets `ctx->name_font =
  NAME_FONT_REPLACED` on success when `rel` is this ROM's `<R>/RegionBoot.szs`; `translate_file`, for that same path
  only, then raises it to `NAME_FONT_ARABIC`. `vrom_mount_locked` copies it into `vrom` with the other fields when it
  commits the walk (`fs.c:1003-1010`). A failed walk's context is thrown away, so the fallback mount's answer stands
  and no reset is needed. Setting it in `vrom_add` rather than in its callers means a skipped file never counts and a
  future caller cannot be missed. Host-side state, not in save states, like the rest of `vrom`.
- **`albw_name_font()` is written exactly like `albw_rom_usa()`:** take `fs_lock`, `rom_open_locked()`, read
  `vrom.name_font`, unlock. `rom.ready` becomes 1 *before* `vrom_init_locked` mounts, so a read without the lock can
  see STOCK while Arabic or a pack is still being mounted. `plat_name_entry` calls it before `ne_open` takes any lock,
  so no two locks are held at once; the box's drawing and events use the stored `g_ne_font`, never the accessor.

Tables (sorted, binary search):

- **ASCII_COMMON** (92) = U+0020-007E minus `%`, `@` and `\`. The four fonts share the 93 without `@ \`; D3 removes
  `%`. So an ASCII name survives every switch between known fonts.
- **LATIN_STOCK** (58) = letters above U+007E in both stock fonts and the overlay: `À Á Â Ã Ä Æ Ç È É Ê Ë Ì Í Î Ï Ñ Ò Ó
  Ô Õ Ö Ù Ú Û Ü Œ Ÿ` (27) and `ß à á â ã ä å æ ç è é ê ë ì í î ï ð ñ ò ó ô õ ö ø ù ú û ü ÿ œ` (31). The same for both
  regions. The **overlay is the limit**: `Å Ð Ø Ý Þ ý þ`, Latin Extended-A, Greek, Cyrillic and kana are in the
  stock fonts but not in the overlay.
- **LATIN_AR** (29) = the Arabic font's letters that the overlay has: `À Á Ç È É Ê Í Ï Ô Ú à á â ç è é ê í î ï ñ ó ô ù
  ú û ü Œ œ`.
- **ARABIC_LETTERS** (36) = U+0621-063A, U+0641-064A (`ne_is_arabic` on `master`).

| Font source | Allowed |
|---|---|
| STOCK | ASCII_COMMON + LATIN_STOCK |
| ARABIC | ASCII_COMMON + LATIN_AR + ARABIC_LETTERS |
| REPLACED | ASCII_COMMON |
| NONE (the settings search) | U+0020-007E, as on `master` |

Non-letters the stock fonts and the overlay share (`° · × ÷ – — ‘ ’ “ ” …` and arrows) stay out. Static tables, not a
runtime CMAP read: STOCK and ARABIC are fixed and measured; a runtime read needs an unverified hook on the loaded font
or a second large decode of `RegionBoot.szs` at mount, and helps only REPLACED (Phase 4).

### 5.3 Applying the rule (Phase 1)

- `ne_open` takes the font source: `plat_name_entry` passes `albw_name_font()`, `plat_text_entry` passes
  `NAME_FONT_NONE`. A new `g_ne_font` holds it; `g_ne_arabic_ok` stays as `font == NAME_FONT_ARABIC` (equal to
  `albw_arabic` after the mount), so the page, legend, note and layout code of #182 does not change. The test is
  `== NAME_FONT_ARABIC`, never "not zero": NONE is -1 and REPLACED is 2. The "name entry: open" log line names the
  source.
- **A request owns its data.** The box's variables belong to the thread that draws. Another thread asks with an
  `NeRequest` on its own stack (initial text, output, limit, font), published in `g_ne_req` with a release store, and
  waits until it is done; `ne_service` loads it with acquire, and `ne_answer` fills the box, runs it and writes the
  answer into the request. So the settings search may open while a request waits, or before its answer is taken. A
  second asker waits until `g_ne_req` is free. In the game today none of this is needed: one place asks
  (`func_0019AAFC`, only from `func_0032274C`), and it runs on the thread that draws (seen in a real run), which opens
  the box directly. The tests cover the request path all the same. `ne_service` does not take the mutex to look: that
  would be a lock per frame.
- **The first answer stands:** once the box is confirmed or cancelled, the rest of that poll's events changes neither
  the name nor the answer. The box still takes them all, as on `master`: the settings search opens it inside the Esc
  menu's own poll loop, so a Return left in the queue after Escape would press the menu's selected row ("Save state"
  overwrites a state). They only keep the books: input.c hears of keys let go and of controllers, a moved window is
  noted, and a closed window still quits, without changing the answer. `menu_search_pad` opens no box once the window is
  closed. Known limit (Android): SDL sends a commit's keys before its text, so a keyboard that commits new letters and
  a newline **in one go** (a pasted `Zoé\n`) confirms the box without them; Enter as its own commit, the usual case, is
  fine.
- **Broken UTF-8 is a refused character** (`ne_type`; `ui_utf8_next`, which gives `?` for it, stays as it is). SDL 3.4.20
  hands on Android's `commitText` as `GetStringUTFChars` gives it. JNI specifies modified UTF-8 there (an emoji as two
  surrogates of three bytes each), but Android's own runtime writes a proper pair as normal four-byte UTF-8 (AOSP
  sources of 7.0, our minimum, 10, 14, 16 and main); only an unpaired surrogate comes as three bytes.
- **`ne_add` validates first:** a refused character returns before `g_ne_fresh` clears the text. The settings search
  shares this, intended: a refused first key (`é`) no longer clears the query the box opened with.
- **Combining marks:** U+0300, 0301, 0302, 0303, 0308, 030A and 0327. A mark composes only with **the letter that the
  input directly before it appended** (`g_ne_base`), when the two compose (`name_compose`: 51 pairs, every LATIN_STOCK
  letter but `Æ ß æ ð ø Œ œ`) to a letter the rule allows: that letter is replaced. Any other mark is dropped. "The text's
  last letter" is not enough: in a full `123456789a`, `e` + U+0301 has its `e` refused, and the mark would turn the `a`
  into `á`. So a refused character, a letter past the limit, Delete, the D-pad cycle, a page switch, a mark (used or
  dropped) and opening the box all clear `g_ne_base`. A mark on the still fresh `"Link"` is dropped and leaves it fresh.
  Composing works at the 10-letter limit (it replaces), and whether base and mark come in one event or two. The
  settings search does no composition.
- The existing two-byte append covers every allowed code point (all < U+0800), and each is one UTF-16 unit.
- `ne_is_arabic` moves out of the `ALBW_NE_EDIT_BLOCK`: once `ne_add` uses the rule, only `ne_has_arabic` (outside the
  block) calls it, and `name_entry_test.c`, which compiles the block with `-Wall -Werror`, would fail on an unused
  static function.
- `ALBW_PLAYER_NAME` and the initial text: unchanged (N9, N5). Rev 4's optional log line for the variable is dropped:
  `services.c` also builds without the platform layer, and nobody needs it.

### 5.4 Language switch and missing letters

**Policy: the save keeps what the player typed; a letter the mounted font lacks draws as that font's alternate glyph
(blank in every known font), unless a transliteration exists (Phase T).**

- Among en / fr / de / it / es / pt on STOCK nothing breaks: EU and USA have the same letters.
- Into or out of ARABIC, letters the new font lacks draw blank: no crash, no save change, and switching back restores
  the name. An all-Arabic name under English shows as an empty name. Phase T fixes that case.
- Into REPLACED the save is safe too, but the drawing is **not guaranteed**: the font's alternate glyph is unknown and
  its index is not bounds-checked (2.1). A font that fails here already fails in the game's own dialogue.
- **Save states and plain overrides (known limit):** a save state holds the font that was in memory when it was made,
  and nothing records a plain RomFS override (only a translation pack's files are, `vrom_files_mix`). A state loaded
  after `RegionBoot.szs` was added to or removed from the override folder can therefore draw with the other font than
  the flag says. After changing overrides, start the game fresh and load a regular save. README, "RomFS overrides".
- #182 ships the documentation: the README sentence and the note in the Arabic name box. Phase T rewords both.
- Rejected: font fallback in the engine (N2); one character set for all languages (removes Arabic names);
  substituting "Link" for a name the font cannot show (hides the player's name).

### 5.5 Phase T: transliteration of letters the font lacks (right after Phase 1, D6)

Display only: stored bytes never change (N3). **Name-scoped only:** the transform runs on a buffer the code knows
holds a player name, at the point that buffer is made for display, and on nothing else.

- **T0, research first:** find every path that puts the player name on screen. Known: the player-name tag,
  `func_00179BC4` case 0, between `func_00584084` and `func_00178AE8`. Known non-display path: `func_002E2A54` (2.1),
  which must stay byte-identical, so **the hook is not inside `func_00584084`**, which serves both. Not known: the
  file-select slots, which show three files' names. T0 lists each path with its name buffer and purpose, checked in
  the decomp.
- **The hook:** at each display caller, after the name copy and before the name meets other text; output capped by
  that caller's capacity (11 units at the tag: a long result is cut at 10 letters).
- **Rejected: the text reader** `func_004204D8`. It cannot tell a name from other text: under REPLACED it would fold a
  pack's own translated text. A display path with no name-scoped hook stays untransliterated (blank, documented).
  Phase T ships only if the tag and the file-select slots both have hooks; otherwise T0 reports and the owner decides.
- **T1, Arabic to Latin** (font source not ARABIC): a 36-entry table of ASCII letters and `'`. A "word's start" is the
  name's start or the position after a space. `ا a, أ a, إ i, آ a, ب b, ت t, ث th, ج j, ح h, خ kh, د d, ذ dh, ر r, ز z,
  س s, ش sh, ص s, ض d, ط t, ظ z, ع a at a word's start else ', غ gh, ف f, ق q, ك k, ل l, م m, ن n, ه h, ة a, و w at a
  word's start else u, ي y at a word's start else i, ى a`; `ء a, ؤ u, ئ i` at a word's start, else `'`. First letter of
  each word upper case. Every letter gives at least one ASCII letter at a word's start, so every nonblank name in the
  supported set gives a nonblank result. Harakat (only through `ALBW_PLAYER_NAME`) map to a / u / i or drop; if a name
  outside the supported set would come out blank, the stored units are drawn unchanged. Honest limit: Arabic omits
  short vowels, so the result is a skeleton ("علي" -> "Ali", "محمد" -> "Mhmd"); readable, and better than blanks.
- **T2, Latin fold under ARABIC:** each of the 25 letters of 2.3's "Lacks" list maps to letters the Arabic font has (`ä
  a, ë e, ö o, Ü U, Ñ N, ß ss, æ ae, ø o, å a, ð d, Â A`, ...). Under REPLACED, T1 applies and T2 folds every
  non-ASCII letter of the **name** to ASCII; the surrounding text is never touched.
- **Tests:** each of the 36 letters alone gives a nonempty result from ASCII_COMMON, at a word's start and mid-word for
  `ء ؤ ئ ع و ي`; the cut at 10 letters; names the font can draw pass through byte-identical; `func_002E2A54`'s record
  is byte-identical with T on; under REPLACED, accented text around the tag is unchanged.

### 5.6 Phase 2: controller and touch (after 1.0 unless asked)

- **Accents page** for STOCK only: the 58 LATIN_STOCK letters in four rows (14 + 13 upper, 16 + 15 lower) and **no
  digits row**, so they fit `keys[68]`. Under ARABIC the accents stay keyboard-only.
- **Page-aware D-pad cycle:** on the accents page Up / Down cycle its 58 letters and Right / South adds its first one,
  as the Arabic page does. North / Tab / the switch key go Latin -> accents -> Latin.
- **The switch key now means "Arabic" in the code of #182:** any page but `UI_NE_LATIN` gets the Arabic note, the
  Arabic label on the key and in `ui_ne_button_px`, and `ne_draw` draws every non-ASCII key as an Arabic isolated form.
  Phase 2 has to separate "has a switch key" from "is Arabic" first, then label the key `ÀÉÜ`. The legend goes through
  `ui_ne_legend` and the existing fit tests.
- **Android:** `SDL_StartTextInputWithProperties` with `SDL_TEXTINPUT_TYPE_TEXT_NAME`, autocorrect off, capitalise
  words (M; check the pinned SDL 3 headers).

### 5.7 Save states and determinism

Phase 1 touches only input and a host-side mount flag: stored bytes, the player-name tag and font drawing are
unchanged, so no `never_blocks[]` or `ss_convert` change. States are saved at the end of a frame on the drawing thread,
never inside the box, and the game asks for the name on that thread. Another thread that waited in `ne_open` would not
be at a park point, so a save would be refused; only after its answer, while it waits for the core
(`albw_sched_block_end`), could a state hold `ne_open`, and then the answer is already on that thread's own stack.
Automated runs never open the box. Phase T writes only into
the display callers' name buffers; automated runs use ASCII names.

## 6. Phase 0 results (2026-12-20)

Two independent parsers, run locally on the owner's EU and USA ROMs, agree. Phase 1 commits their code-point lists
(one `U+XXXX` per line; N8).

- Each region has **exactly one text font**, `<R>/Font/MessageFont.bffnt` in `RegionBoot.szs`, for every language of
  that region and for the file-select name bar: all 82 BFLYT font lists name only MessageFont. `HyliaFont` is
  decorative (49 code points).
- **EU 687 code points, USA 686**; they differ only in the PUA icon U+E068 (EU only).
- Both lack only `@` and `\` among printable ASCII, and only U+00A0 / U+00AD in Latin-1.
- **FINF alternate index 0 = glyph 0 = U+0020** in both; no other code point maps to glyph 0. A missing character draws
  blank, as in the Arabic font.
- Recounted for rev 5 from the lists, `menu_font.h` (171 glyphs) and `master`'s recipes: ASCII in all four 93,
  LATIN_STOCK 54 (23 + 31), LATIN_AR 29, the Arabic "Lacks" list 25, `name_compose` 48 pairs with the seven marks,
  `Ã Õ` in the stock fonts only. All as in rev 4. Since the menu's translation (rev 9) the overlay has 186 glyphs:
  LATIN_STOCK 58 (27 + 31), LATIN_AR 29, "Lacks" 29, 51 pairs.

## 7. Phase 1 work list

One PR, five commits, each of which builds and passes `bash tools/run_host_tests.sh`. Commits 2 to 4 are red-first:
the new test is seen to fail before the code (not the `swkbd_text_test.c` cases, which pass on `master` already and
only guard it). The ROM is not needed.

| # | Commit | Files |
|---|---|---|
| 1 | `test(names)`: the fonts' code-point lists; the Arabic recipes' character map checked against its list | new `native/platform/test/data/messagefont_eu.txt`, `messagefont_us.txt` (Phase 0's `EU-` / `US-MessageFont.txt`, unchanged) and `messagefont_ar.txt` (294, from the recipes); `native/arabic/check_recipes.py` |
| 2 | `feat(names)`: which characters a player name may hold, per font | new `native/platform/name_chars.h`, `name_chars.c`, `test/name_chars_test.c`; `tools/run_host_tests.sh` (`suite_layout`) |
| 3 | `feat(names)`: the font source of the mounted RomFS | `native/sdk/fs.c`; `native/platform/platform.c` (weak `albw_name_font`); `native/sdk/test/files_lang_test.c`; `tools/run_host_tests.sh` (its `-lpthread`) |
| 4 | `feat(names)`: Name Entry takes the letters the game's font can draw | `native/platform/menu.c`; `platform.c` (`#include "name_chars.c"`); `native/sdk/services.c` (comments only); `test/name_entry_test.c`, new `test/name_open_test.c`; `native/sdk/test/swkbd_text_test.c`; `tools/run_host_tests.sh` |
| 5 | `docs`: accented player names | README "Language" (which letters each language takes; an accented letter Arabic or a replaced font lacks; a ROM with a translation patched in) and "RomFS overrides" (5.4's save-state limit), `docs/testing/UI-BASELINE.md` (the "Name box" row), `STATUS.md`, this SPEC's Status |

No change to `ui_layout.{c,h}`, `ui_draw.c`, `hooks.cpp`, `rtl_core.h`, the font atlases, `tools/link.sh`,
`tools/arm64/link.py` or the save-state code. A diff there means the work left its scope.

### 7.1 Host tests

**Commit 1, `check_recipes.py`** (`check_set` already returns each archive's instructions): rebuild the known bytes of
both `RegionBoot.szs`, `FROM_EU` copies included, find the CMAP and assert that it is wholly known, that the two are
equal, that their code points are exactly `messagefont_ar.txt`, that only U+0020 maps to glyph 0, that U+FE80-FEF4 is
complete, that the code points are strictly increasing (the game uses a binary search; `check_recipes_test.py`), and that
the USA FINF alternate index is 0. Entries are found through the index files, not fixed offsets.
Prove it with a mutation (one entry of the list changed: red).

**Commit 2, `name_chars_test.c`** (linked with `ui_layout.c`; takes the data folder as its argument):

- Tables against data, over U+0000-FFFF and some code points above: STOCK's accented letters are exactly the letters
  above U+007E in both stock lists and the overlay; ARABIC's exactly those in `messagefont_ar.txt` and the overlay;
  ASCII_COMMON is in all three lists and the overlay. A letter here is U+00C0-017F without `× ÷`; overlay
  membership is `ui_font_glyph(cp)->cp == cp` (2.1).
- Per source: `é ñ ç ü ß ã õ œ Ã Æ Õ Ÿ` allowed under STOCK; `ë ä ö ß ò ì ã õ Ñ Â Ü Ó Ã Æ Õ Ÿ` refused and `é è ü ñ ç` allowed under
  ARABIC; any non-ASCII refused under REPLACED; `@ % \` refused under all three and the other 92 allowed; `Å Ø ý ẞ`,
  Greek, Cyrillic, U+4E00, U+FBE8, surrogates and > U+FFFF refused everywhere; Arabic letters only under ARABIC; NONE
  is U+0020-007E.
- `name_compose`: 51 pairs, `å` through U+030A; `ß` with any mark and an unknown pair give 0.

**Commit 3, `files_lang_test.c`** (extends the made-up EU and USA RomFS already there; clear `ALBW_ROMFS_DIR`; a plain
override needs its own path helper, since `path_in` uses the selected pack's folder): no overlay -> STOCK; Portuguese
without `RegionBoot.szs` -> STOCK, with it -> REPLACED; Chinese -> REPLACED, and from the other release's files
(converted) too; a plain override with `RegionBoot.szs` -> REPLACED, without -> STOCK; Arabic -> ARABIC, also with an
override folder holding one; through `vrom_init_locked`, a refused Chinese pack and refused Arabic -> STOCK, or
REPLACED when the plain override folder has the file. The refusal must come **after** the font was added, or the case
passes even when a failed walk leaks its flag. The walk reads `<R>/` before `<R>_English/`, so: a good
`RegionBoot.szs` with a `BAD` `LanguageBoot.szs`, and an `arabic_archive` stand-in that refuses only
`LanguageBoot.szs` (today's `refuse_arabic` refuses the font first). The STOCK cases alone pass with a function that
returns 0; the REPLACED and ARABIC ones are the red ones. The cases ask the real `albw_name_font`, so the made-up ROM is
marked ready (`make_romfs` sets only its descriptor, sizes and region; without that the accessor opens a real ROM).
One more case holds `fs_lock` with the ROM ready and nothing mounted yet: a second thread's `albw_name_font` must wait
and return the font committed before the unlock.

**Commit 4, `name_entry_test.c`:** `reset()` takes a font source. The existing "other languages" case (U+00EB refused)
becomes the search's (NONE); the Arabic cases stay as they are. New:

- STOCK: "Zoë", Delete, "é" gives `Zoé`; `e` + U+0301 gives `é`; a mark at the 10-letter limit composes; ten two-byte
  letters fill the limit; the D-pad cycle from an accented last letter gives an allowed letter.
- A refused first key (`@`, a lone U+0301, `ë` under ARABIC) leaves `Link` and leaves it fresh; the next allowed key
  replaces it.
- ARABIC: "Zoë" gives `Zo`; "Zo", `e`, U+0308 gives `Zoe` (the mark is dropped); "Hélène" and "Ali علي" are taken
  whole. REPLACED: "Zoé" gives `Zo`.
- NONE: `@ % \` are taken, U+0301 is dropped.
- A mark only touches the letter typed directly before it: `123456789a`, then `e` + U+0301, stays; so does `a`, a refused
  character, U+0301; the same after Delete, a cycle and a page switch. Each also with the base and the mark in separate
  events.

**Commit 4, wiring:** no host test compiles the whole `platform.c`, so every test above passes with the feature
unconnected, or with the Arabic page open for NONE or REPLACED.

- New `name_open_test.c` compiles the real opening code (`ne_service`, `ne_open`, `plat_text_entry`, `plat_name_entry`:
  menu.c `ALBW_NE_OPEN_BLOCK`) with the edit block and `name_chars.c`; the window, the drawing loop and
  `albw_name_font` are stand-ins. For STOCK, ARABIC and REPLACED through `plat_name_entry`, and NONE through
  `plat_text_entry` (whatever font is mounted): the page the box opens on, whether the switch key works, and which of
  `é`, `ب` and `@` are taken. Both ways in: on the drawing thread, and asked from another thread. Where the host's
  clang or gcc has ThreadSanitizer (64-bit), it also runs under it: the handoff is red with the `volatile` state.
  It also opens the search while a request waits and before its answer is taken, and has two threads ask in turn.
- `name_event_test.c` runs `ne_event` and the box's loop (`ALBW_NE_EVENT_BLOCK`) on scripted events: the text event
  reaches the name, the first answer stands, the bookkeeping goes on after it. It also runs the box inside the real menu
  (`ALBW_MENU_EVENT_BLOCK`: `menu_search_pad`, `menu_event`, `menu_run`) with "Save state" selected: Escape + Return and
  Back + South in one poll save nothing, and a closed window + Back opens no second box.
- `run_host_tests.sh`: `platform.c` includes `name_chars.c` before `menu.c`.

**Commit 4, `swkbd_text_test.c`** (guards, green before the change)**:** "Hélène" and "Zoé علي" through `put_utf16`
into 11 units, read back unchanged with `get_utf16` (N3). `func_003E426C` itself asks `plat_name_entry`, not
`plat_text_entry`. `"Zoë"`, mixed Arabic and Latin, and the 10-unit cut are
there already.

### 7.2 Builds and gates

- Host suite, 32 and 64 bit. Linux and Windows builds; Android armv7 and ARM64 when the PR's CI does not cover them.
- `tools/route_gate.sh check quick` in WSL: Phase 1 changes no save, render or game code, but it touches the RomFS mount.
- UI (AGENTS.md section 10): no way in is added, removed or moved, so `ui_reach_test` and `ui_menu_check.py` must pass
  unchanged.
- Review by another model family before the merge, findings fixed red-first.

### 7.3 Manual (owner, short; each with save, quit, reload)

- EU, French: type "Hélène" on a keyboard; check the file select after the reload and a dialogue line with the name.
- USA, Spanish: "Begoña". EU, German: "Weiß", then switch to Arabic: `ß` shows a blank there.
- Arabic (either ROM): "Hélène" and "علي"; then switch to English: the Arabic name is blank, and switching back
  restores it.
- Portuguese pack: "João"; Chinese pack: only ASCII is taken.

## 8. Cost

A few hundred bytes of tables, one binary search per typed character, no new font. One module, tests mostly in
existing files; the tables are checked automatically against the committed lists, the overlay and both Arabic
recipes. Phase T: about 100 more bytes and one pass over at most 10 units per name copy at each display caller.

## 9. Risks

| Risk | Likelihood | Mitigation |
|---|---|---|
| An unknown replacement font lacks ASCII, has a visible alternate glyph, or an out-of-range alternate index | M for fan fonts | REPLACED gets only ASCII_COMMON, documented as best effort (5.4) |
| A pack ships `RegionBoot.szs` with the stock font (REPLACED by rule): accents refused needlessly. **The Portuguese pack's file list is still unverified**; no copy is on the development PC | M | The README's wording is true either way: accents with the game's own font, plain letters when the added files bring their own `RegionBoot.szs` |
| A ROM with a fan translation already patched in has another font but counts as STOCK (2.2), so accents its font lacks are taken and draw as its alternate glyph | M | Decided: a documented limit, no detection (section 10). README: unsupported accents may show as blanks or another sign |
| A mount path that replaces the font is missed | L | The flag is set in `vrom_add`, which every mounted file passes; tests per path |
| A future Arabic translation changes the font | L | `check_recipes.py` fails when the CMAP leaves its list |
| Names the font cannot draw (the variable, save sets, Arabic saves) | L | Never rewritten; blanks; README; Phase T |
| Phase T changes text that is not a name, or the StreetPass record | L | Name-scoped hooks at display callers only; byte-identity tests (5.5) |
| T0 finds a display path with no name-scoped hook | M | That path stays blank, documented; the owner decides (5.5) |

## 10. Decisions (settled by Sean; D7 with the rev 5 review; none open)

- Switch policy: blanks, README and box note now, Phase T later. `ALBW_PLAYER_NAME` takes any UTF-8. Phases 0 + 1
  before 1.0, Phase 2 after unless asked. REPLACED fonts get best-effort ASCII (no Chinese letters).
- **D3. `%` in names: blocked**, with `@` and `\`. Every font has `%`; it goes because the original keyboard's filter
  blocked it.
- **D4. Upper-case `Ã Õ`: first left out**, with no atlas change for names alone (N10). They came with `Æ` and `Ÿ` when
  the menu's translation put them into the overlay's font ([SPEC-menu-language](SPEC-menu-language.md) 5.1).
- **D6. Phase T: right after Phase 1, not blocking 1.0.**
- **D7. A ROM file that is already patched: a known limit**, documented; its font counts as STOCK and is not detected.

## 11. Is it worth doing?

- **Phase 1: yes**, before 1.0: every French, German, Italian, Spanish and Portuguese keyboard player gets accents,
  `@ \` stop drawing as blanks, and a refused key no longer wipes the default name.
- **Phase T: yes**, right after Phase 1: an Arabic name invisible under English becomes readable, if T0 finds the
  hooks.
- **Phase 2: after 1.0** unless asked. **Phases 3, 4 and Chinese names: no.**

## 12. Review log

- rev 1 to 4 (2026-12-20): draft; Phase 0 results; two adversarial rounds by Codex GPT-6.3 Astra (high), F1-F8 and
  F1-F5, all resolved; owner decisions D3, D4, D6. **Approved at rev 4.** Author family: Claude (Opus); reviewer family:
  OpenAI.
- rev 5 (2026-12-21, Claude Opus): re-based on `980bdd74` after #182 and #183 merged; Phase 1's code facts re-read,
  the counts redone from `master`'s recipes and atlas. Delivered work moved to 1.1. Design corrections, none touching a
  decision: `albw_name_font` in place of `fs_name_font`; the flag set in `vrom_add` with no reset; `name_chars.c`
  included by `platform.c`; `ne_is_arabic` leaves the edit block; the Arabic CMAP as a committed list; Phase 2 must
  first separate the switch key from Arabic. Section 7 is new.
- rev 5 check (2026-12-21, a second Claude Opus session): counts re-derived from the lists, the recipes and the atlas,
  all correct; line references correct. Added: the patched-ROM gap (2.2, 9), a refusal order that tests the fallback,
  the wiring check, and which cases are not red-first.
- rev 6 (2026-12-21, Claude Opus): rev 5 reviewed by Codex GPT-6.3 Astra (medium), APPROVE-WITH-CHANGES; all four findings
  checked against the source and adopted. F1 (High): a mark composes only with the letter typed directly before it
  (5.3). F2: the accessor under `fs_lock`, release / acquire for the box's handoff (5.2, 5.3). F3: the opening code is
  run by a test for all four sources (7.1). F4: save states and plain overrides (5.4). D7 added.
- rev 7 (2026-12-22, Claude Opus): the code reviewed by another model family; five findings, all adopted, red-first
  (5.3, 5.7, 7.1). F1: events after the answer. F2: broken UTF-8. F3: the order of the Arabic CMAP. F4: the search's
  kept query is intended, and touch opens its editor too (2.4). F5: a request owns its data. Two gaps closed: the text
  event, and which box the software keyboard asks.
- rev 8 (2026-12-22, Claude Opus): the second round on the code, by the other model family: two regressions of F1's first
  fix, which stopped polling at the answer and left the rest queued. Both adopted, red-first (5.3, 7.1). N1 (medium):
  Escape + Return in one poll pressed the menu's selected row. N2 (low): a closed window + Back opened the box again.
- rev 9 (2026-12-22, Claude Opus): the menu's translation (#193) put `Ã Æ Õ Ÿ` into the overlay's font, so a stock-font name
  takes them too: LATIN_STOCK 58, 51 pairs, D4. The Arabic list does not change.

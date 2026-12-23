# The menu's translations

The texts that the port draws itself: the Esc menu, its messages, the name box. English is in the code; the other seven
languages are the files here. The game's own text is not here.

| File | |
|---|---|
| `fr.po` `de.po` `it.po` `es.po` `ar.po` `pt.po` `zh.po` | French, German, Italian, Spanish, Arabic, Brazilian Portuguese, Simplified Chinese |
| [GLOSSARY.md](GLOSSARY.md) | the word to use for each term |
| [STYLE-GUIDE.md](STYLE-GUIDE.md) | how to address the player, punctuation, what must stay English |

**AI models made these translations, and a second one checked them. No native speaker has read any of them yet:** the first
lines of each file say who did what. If you know one of these languages, ten minutes of reading help.

## A word is wrong

Open an [issue](https://github.com/spacestate1/albw-native/issues/new), in any language: which text, what it should say, and why if
it is not plain. That is all we need.

## Changing a file

1. Edit the `.po` file, with a text editor or with [Poedit](https://poedit.net/). Change only the lines that start with `msgstr`.
   The comments above a text say where it shows, what it means and what each `%s` is.
   ```
   #. toast
   #. %d is the save-state slot, which holds nothing
   #, c-format
   msgid "Cannot load state %d: empty"
   msgstr "Impossible de charger l'état %d : emplacement vide"
   ```
2. Keep every `%s`, `%d`, `%%` and `{A}`, in the same order, and file names and keys (`input.cfg`, `F6`) as they are. Type normal
   spaces: the no-break ones of French, German and Spanish are added for you.
3. Run, with Python 3, from the folder above `translations`:
   ```sh
   python3 tools/gen_menu_lang.py update   # puts your texts into the program's table
   python3 tools/gen_menu_lang.py check    # says what breaks a rule, with the line
   ```
4. Open a pull request with the `.po` file and `native/platform/menu_lang_data.h`. If you read the whole file as a native speaker,
   put your name into the line `X-Native-Reviewer`.

You cannot run Python? Send the `.po` file alone; a maintainer does the rest.

**Too long.** `tools/run_host_tests.sh` (Linux) measures every text in its place, in small windows and on phones, and names one that
does not fit (`menu_fit_test`). Warnings must keep their whole meaning: shorten another word, or say so in the pull request, and we
look for room in the menu.

**A new Chinese character.** The Chinese font in the program holds only the characters that `zh.po` uses. A test names a missing
one. You need not do anything about it: say it in the pull request, and a maintainer builds the font again
(`tools/gen_menu_font.py --chinese`).

## A new or changed English text

A changed English text needs a new translation in all seven files, or the tests fail. `update` adds it to each file with an empty
`msgstr`; a translation whose English text is gone moves to the end of the file as a comment (`#~`) and comes back, marked `fuzzy`,
when the text does. How the code marks its texts: [menu_lang.h](../../native/platform/menu_lang.h); the design:
[SPEC-menu-language](../../docs/specs/SPEC-menu-language.md).

A language that is not in this list needs more than a file: a font, a line in the code, and the game itself in that language. It is
out of scope until version 1.0 ([STATUS.md](../../STATUS.md)).

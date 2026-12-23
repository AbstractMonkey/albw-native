# Style guide for the menu's translations

For everyone who translates the port's menu, person or model. The fixed words are in [GLOSSARY.md](GLOSSARY.md); the design is
[SPEC-menu-language.md](../../docs/specs/SPEC-menu-language.md). **No native speaker has read this guide yet.**

Sources: Microsoft Localization Style Guides (current PDFs through aka.ms/<language>-styleguide, page numbers below),
the game's own system messages, and four emulators' translations. "Choice" marks a decision of ours.

## 1. Rules for every language

1. Translate the meaning, not the English word. Every entry needs a context note (what the row does, what `%s` can be, the widest
   place it is shown). Without it "Display", "Reset", "State", "File" and "Clear" go wrong.
2. Labels: a noun or a short action, no full stop. Help lines: full sentences with a full stop. Status notes: short sentence.
3. Use the glossary's word every time, inflected as the sentence needs. Two words for one thing is a fault even if both are correct.
4. Keep as they are: ALBW, GitHub, FPS, Hz, MB, GPU, PNG, F1..F12, A B X Y L R ZL ZR, Start, Select, HOME, Xbox, Nintendo, Azahar, file and
   folder names (`input.cfg`, `save-sets/`), environment variables, `1x (400x240)`, addresses.
5. Never build a sentence from pieces ("Particles " + "enabled", "Reset" + " (this controller)"): gender, case and word order
   differ. One full sentence per case.
6. No jokes, no exclamation mark except where data is lost, no slang. Never "emulator".
7. If the English is unclear, go by the entry's comment, which says what is meant; if there is none, ask for one instead of guessing.
   English labels are not renamed. A help line that names a value uses exactly the word the row shows.
   Put a label or value of several words in the language's quotation marks when it stands inside a sentence.
   A value should need no agreement with its label ("Oui", not "Activé"); where that is impossible the entry has a context (`msgctxt`) that
   names the label.
8. In an entry marked `c-format`, keep every `%s`, `%d` and `%%`, in the same order as in the English; everywhere else `%` is a plain percent sign. If your language wants another order, rephrase. Keep `{A}`
   (a button picture) and the separators `   |   `.
9. Type only visible characters: no direction marks, no no-break spaces, no zero-width characters. The script and the menu add
   what is needed.
10. **A question that cannot be undone says what happens:** quit, restart, replace, remove. Shorten anything else first. That unsaved
    progress is lost stands in the footer while such a question waits, so the question need not repeat it, and must not hint at it
    instead of saying what happens ("Update without saving?").
11. **What restricts comes first,** because the end of a line can be cut: "This run only: ...", "replace", "nothing changed".
    A result that is only half of what was asked for says "only": of two pictures, "top screen only".
12. A reset names its object: the bindings, never the keyboard or the controller itself. Say which bindings: shared, own, the
    keyboard's (glossary, section 3). Its result names the same object: "Keyboard bindings restored", not "Restored".
13. A verb that needs an object gets one. "Une pression maintient" or "ein Druck hält" explains nothing: "keeps **the action** on".
14. Numbers in the menu are whole, apart from the FPS pill, which keeps its decimal point in every language (it also goes into bug reports).

## 2. Per language

| | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese |
|---|---|---|---|---|---|---|---|
| Address | **vous** (the game's system messages; its characters say tu; Microsoft p. 27) | **du** (the game's system messages). Microsoft uses Sie for adults and du for the young (p. 39) | **tu** (the game) | **tú** (the game; Microsoft p. 33-34) | avoid address; verbal nouns, or يمكن / يرجى. The masculine imperative only for a direct instruction | **você**, usually left out (Microsoft p. 31) | leave the pronoun out; if needed 你, not 您 (Microsoft p. 27) |
| Buttons, action rows | infinitive: Sauvegarder, Annuler | infinitive last: Savestate laden | 2nd person singular: Salva, Annulla, Elimina (the game) | infinitive: Guardar, Cancelar (the game; Microsoft p. 33-34) | verbal noun: حفظ، إلغاء، حذف (as in the shipped translation) | infinitive: Salvar, Cancelar | bare verb: 保存 取消 |
| Help line (what a row does) | infinitive: "Fermer le menu…" | 3rd person: "Schließt das Menü…" | 3rd person: "Chiude il menu…" | 3rd person: "Cierra el menú…" | verbal noun: إغلاق القائمة… | 3rd person: "Fecha o menu…" | bare verb: 关闭菜单… |
| What the player must do | vous imperative: "Redémarrez le jeu…" | du imperative: "Starte das Spiel neu…" | "Riavvia il gioco…" | "Reinicia el juego…" | أعد تشغيل اللعبة… | "Reinicie o jogo…" | 重新启动游戏后生效。 |
| Capitals | first word and names only (Microsoft p. 22) | nouns, as always; after a colon a full sentence starts with a capital | first word only (p. 27-28); key names in capitals | first word only (p. 25) | none | first word only (choice: Microsoft p. 27-28 follows the English source, which the game's languages here do not) | none; Latin words as they are |
| Before : ; ! ? | a no-break space (Microsoft p. 33). The game's American French has none, the European has one | none | none (p. 34) | none; ¿…? and ¡…! open and close (p. 35) | none | none | none |
| Marks | « … » with no-break spaces inside; straight apostrophe ' (as in the game; easier to type than ’) | „…“ | "…" | «…» | ، ؛ ؟ (Microsoft p. 22-23); quotation « » as in the shipped translation | "…" | full width ，。、：；！？（）and “ ” (choice; Microsoft p. 27-28 uses half width : ! ? ( ) in software, full width ，。、) |
| Footer lines (key and what it does) | "Entrée : valider" | "EINGABE: Ausführen" | "INVIO: conferma" | "Intro: activar" | "Enter: تنفيذ" | "Enter: ativar" | a space: "Enter 确定" |
| Percent | 60 % (no-break space, Microsoft p. 33) | 60 % (no-break space; own knowledge, DIN 5008) | 60% | 60 % (no-break space; own knowledge, RAE) | 60% typed in that order; the menu draws the sign on the left (Microsoft p. 24) | 60% | 60% |
| Units | 120 Hz, 25 MB (choice: one unit sign everywhere, not Mo) | 120 Hz | 120 Hz | 120 Hz | 120 Hz, in Latin letters, left to right | 120 Hz | 120 Hz; a space between Chinese and Latin is optional: choose **one** space, as the emulators do |
| Digits | 0-9 | 0-9 | 0-9 | 0-9 | 0-9, not ٠-٩ (Microsoft p. 21) | 0-9 | 0-9 |
| Key names | see the glossary, section 3 | the same | the same | the same | the same | the same | the same |
| Watch | elision before %s ("d'%s"); plural of Hz none | compounds: join or hyphenate, never a gap ("Menü Größe" is wrong) | accents è / é, È not E' | agreement with ranura, pantalla (feminine) | no vowel marks (Microsoft p. 19: not needed; the font has none). Prefer يتم الحفظ to جارٍ الحفظ; dual and plural after numbers: write "العدد: %d" instead. **Two parts of a line that would meet Latin to Latin with only spaces between ("على Y    X:") are drawn as one left-to-right run, and the player reads the wrong button:** put an Arabic word (زر) or a "\|" between them | after the colon lower case (p. 33); Brazil's words: tela, arquivo, salvar, mouse, never ecrã, ficheiro, guardar | no space before a full-width mark; no lone mark at the start of a line |

The French, German and Spanish no-break spaces should not be typed by volunteers: the script turns the space in " :", " ;", " !", " ?", " »" and "« "
into U+00A0 in French, and the one before a percent sign in French, German and Spanish. **Only a literal percent sign counts:** in a
`c-format` entry the script finds the conversions first, so "%d %%" gets it before `%%` and "Slot %d %s" stays as it is. The menu does not
break a line there.

## 3. Reference sentences (tone)

All are our own words, unreviewed.

| English | fr | de | it | es | ar | pt | zh |
|---|---|---|---|---|---|---|---|
| Unsaved progress will be lost. (In the footer with "!", see rule 10.) | La progression non sauvegardée sera perdue. | Nicht gespeicherter Fortschritt geht verloren. | I progressi non salvati andranno persi. | El progreso sin guardar se perderá. | سيضيع التقدم غير المحفوظ. | O progresso não salvo será perdido. | 未保存的进度将会丢失。 |
| Cannot save: %s | Impossible de sauvegarder : %s | Speichern nicht möglich: %s | Impossibile salvare: %s | No se puede guardar: %s | تعذر الحفظ: %s | Não foi possível salvar: %s | 无法保存：%s |
| Restart the game to apply. | Redémarrez le jeu pour appliquer la modification. | Starte das Spiel neu, um die Änderung zu übernehmen. | Riavvia il gioco per applicare la modifica. | Reinicia el juego para aplicar el cambio. | أعد تشغيل اللعبة لتطبيق التغيير. | Reinicie o jogo para aplicar a alteração. | 重新启动游戏后生效。 |
| Save slot %d is empty | L'emplacement %d est vide | Slot %d ist leer | Lo slot %d è vuoto | La ranura %d está vacía | الخانة %d فارغة | O slot %d está vazio | 存档位 %d 为空 |
| The first press starts the action and keeps it on, the second ends it. | Le premier appui lance l'action et la maintient, le second l'arrête. | Beim ersten Drücken startet die Aktion und bleibt an, beim zweiten endet sie. | La prima pressione avvia l'azione e la mantiene, la seconda la termina. | La primera pulsación inicia la acción y la mantiene; la segunda la termina. | الضغطة الأولى تبدأ الفعل وتبقيه مستمرا، والثانية تنهيه. | A primeira pressão inicia a ação e a mantém; a segunda a encerra. | 按一次持续生效，再按一次停止。 |
| Close the menu and go back to the game. | Fermer le menu et reprendre la partie. | Schließt das Menü und setzt das Spiel fort. | Chiude il menu e riprende il gioco. | Cierra el menú y reanuda la partida. | إغلاق القائمة ومتابعة اللعب. | Fecha o menu e volta ao jogo. | 关闭菜单并返回游戏。 |

## 4. Length compared with English

Measured on the four emulators' translations: the drawn width with Inter's advances from `menu_font.h` (Chinese at 1 em a character;
letters Inter lacks count as "o"; Arabic is a character count, because its width depends on the font). Median / the longest tenth starts at.

| English length | fr | de | it | es | ar (characters) | pt | zh |
|---|---|---|---|---|---|---|---|
| 3-8 letters | 1.22 / 2.16 | 1.26 / 2.30 | 1.18 / 2.20 | 1.22 / 2.20 | 1.00 / 2.00 | 1.22 / 2.22 | 0.77 / 1.29 |
| 9-14 | 1.31 / 1.98 | 1.23 / 1.82 | 1.18 / 1.80 | 1.27 / 1.98 | 1.00 / 1.56 | 1.27 / 1.92 | 0.69 / 0.99 |
| 15-24 | 1.34 / 1.96 | 1.25 / 1.78 | 1.19 / 1.74 | 1.30 / 1.95 | 0.95 / 1.53 | 1.26 / 1.83 | 0.66 / 0.96 |
| 25-50 | 1.33 / 1.72 | 1.25 / 1.58 | 1.18 / 1.51 | 1.29 / 1.69 | 0.90 / 1.20 | 1.25 / 1.60 | 0.64 / 0.84 |
| 51-200 (help) | 1.25 / 1.49 | 1.22 / 1.44 | 1.15 / 1.36 | 1.23 / 1.51 | 0.89 / 1.06 | 1.19 / 1.42 | 0.62 / 0.79 |

Measure a label with the longest thing that can stand in it: "(this controller)", "(all controllers)", a version, a button named
"Triangle". Working budget: a short label up to 1.6 times the English width (beyond that look for a shorter word), a help line up to 1.35 times. The
real limit is the fit test, not this table. Keep a key hint such as "(F6)": a test looks for it. Shorten in this order: drop articles, use a noun in place of a
sentence, then ask for a layout change. Do not invent abbreviations
(the one there is: Portuguese "Tab/analógico dir.", a value whose help line writes it out).

## 5. Characters the menu can draw

All letters and marks of the eight languages, including « » „ “ ” ¿ ¡ Ã Õ ª º € and the Arabic ، ؛ ؟. Not Arabic vowel marks.
For Chinese only the characters that the translation uses are in the font: a test names each missing one. You need not fix that
yourself: say so in the pull request, and a maintainer builds the font again.

## 6. Checking quality without native speakers

1. **Review by a second model family,** of every translation: it gets the English, the comments, the glossary and the finished file, and lists faults
   by class: wrong meaning, wrong term, grammar or agreement, address, punctuation, too long, unnatural. It must quote the string and
   give a corrected one. Its silence proves little: models share errors.
2. **Back-translation** of every string about losing, deleting or overwriting progress, by a fresh session that sees only the translation and the kind
   of row, never the English. Good for wrong meanings and lost negations; blind to stiff wording.
3. **Automatic checks:** printf formats, forbidden words (ecrã, ficheiro, Spielstand, emulat-, 您, 插槽), marks (¿ with ?, no half-width comma beside
   Chinese), no vowel marks in Arabic, glyphs, width. Glossary words are the reviewer's job, because they are inflected.
4. **Look at it.** Screenshots of every section in every language go to the reviewing model too: many faults (a settings row reading like a command,
   wrong agreement with its value) only show in place.
5. **People.** One native reader for 20 minutes beats all of the above. Ask the person who opened #193 for Chinese and the Arabic translation's
   contributor for Arabic first; for the others put a note in the README and the release. Rank strings to read: `o` terms, warnings, section names.

What none of this shows: whether it sounds natural. Say so.

### Say who checked it

The first lines of each `.po` file name who made the translation, who checked it and the native reviewer ("none yet"). The README
tells players which languages no native speaker has read, and follows from those lines. Never write "official", and do not name
Nintendo as a source of the texts.

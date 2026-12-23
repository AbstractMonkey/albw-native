#!/usr/bin/env python3
"""tools/gen_menu_lang.py on the made-up tree in tools/tests/menu_lang_fixture: `check` passes it, and names the fault of
each copy with one thing wrong; `update` keeps, adds and retires texts; the no-break spaces.
Run from the repository root (run_host_tests.sh)."""
import contextlib
import io
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import gen_menu_lang as g  # noqa: E402

FIXTURE = os.path.join(HERE, 'menu_lang_fixture')
C, FR, IT = 'native/platform/sample.c', 'translations/menu/fr.po', 'translations/menu/it.po'
failures = 0


def expect(name, ok, got=''):
    global failures
    if not ok:
        failures += 1
        print(f'gen_menu_lang_test: {name}: {got}', file=sys.stderr)


def run(root, *cmd):
    """-> (exit code, everything printed)"""
    out = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
        rc = g.main(['--root', root, *cmd])
    return rc, out.getvalue()


@contextlib.contextmanager
def tree(*edits):
    """a copy of the fixture with (file, old text, new text) replaced; old None: new is appended"""
    with tempfile.TemporaryDirectory() as d:
        root = os.path.join(d, 't')
        shutil.copytree(FIXTURE, root)
        for path, old, new in edits:
            p = os.path.join(root, path)
            s = open(p, encoding='utf-8', newline='').read() if os.path.exists(p) else ''
            assert old is None or s.count(old) == 1, (path, old, s.count(old))
            with open(p, 'w', encoding='utf-8', newline='') as f:
                f.write(s + new if old is None else s.replace(old, new))
        yield root


def read(root, path):
    with open(os.path.join(root, path), encoding='utf-8', newline='') as f:
        return f.read()


def code(old, new):
    return [(C, old, new)]


def fr(old, new):
    return [(FR, f'msgstr "{old}"', f'msgstr "{new}"')]


# (name, what check must say, edits)
BAD = [
    # the code
    ('text without a macro', 'shown without', code('TR(LABEL, "Save state (F6)")', '"Load state"')),
    ('format without a macro', 'shown without', code('TRF(VALUE, "Slot %d")', '"Slot %d"')),
    ('toast without a macro', 'shown without', code('TR(TOAST, "Off"), 1', 'on ? "Fog on" : "Fog off", 1')),
    ('table without a macro', 'shown without', code('N_(TAB, "Display")', '"Display"')),
    ('return without a macro', 'shown without', code('TR(HELP, "Brightness of the picture (50% to 150%).")', '"Brightness"')),
    ('#define without a macro', 'shown without', code('N_(NAME, "Enter Name")', '"Enter Name"')),
    ('text in a variable', 'shown without', code('*what = on ? TR(PILL, "Off")', '*what = on ? "Fog off"')),
    ('text from a helper', 'stays English: "Two hats"', code('return n ? TR(BADGE, "Off")', 'return n ? "Two hats"')),
    ('text in a helper\'s table', 'stays English: "Fog"', code('N_(PILL, "Off"), /* sizes */', '"Fog", /* sizes */')),
    ('separator without a macro', 'stays English: ", "', code('ui_fmt(val, vn, "%d%%", i);', 'ui_fmt(val, vn, "%s%s", ", ", lbl);')),
    ('the compiler\'s date', '__DATE__', code('ui_fmt(val, vn, "%d%%", i);', 'ui_fmt(val, vn, "%s", __DATE__);')),
    ('unknown slot', 'unknown slot LABLE', code('TR(LABEL, "Save state (F6)")', 'TR(LABLE, "Save state (F6)")')),
    ('a choice inside a macro', 'string literals only', code('TR(TOAST, "Off")', 'TR(TOAST, on ? "On" : "Off")')),
    ('plain text as a format', 'plain text, used here as a printf format',
     code('menu_set_note("%s", TR(NOTE,', 'menu_set_note(TR(NOTE,')),
    ('table text as a format', 'plain text, used here as a printf format',
     code('"%s", i ? TRV(nm[i & 1]) :', 'i ? TRV(nm[i & 1]) :')),
    ('format as plain text', 'only for the format argument', code('TR(TOAST, "Off"), 1', 'TRF(TOAST, "Slot %d"), 1')),
    ('plain text with %s', 'marked as plain text', code('TR(LABEL, "Save state (F6)")', 'TR(LABEL, "Slot %s")')),
    ('one text of both kinds', 'both plain text', code('TR(LABEL, "Save state (F6)")', 'TR(LABEL, "Zoom %d%% saved")')),
    ('a lone % in a format', 'that is no conversion', code('"Zoom %d%% saved"', '"Zoom %d% , saved"')),
    ('%s without a comment', 'no comment', code('    /* TR: %s is a file error, e.g. "disk full" */\n', '')),
    ('%s without an example', 'no comment', code('e.g. "disk full"', 'such as disk full')),
    ('two %s, one example', '2 x %s', code('"Cannot save: %s"', '"Cannot save %s: %s"')),
    ('snprintf into a label', 'ui_fmt()', code('ui_fmt(lbl, ln, "%s"', 'snprintf(lbl, ln, "%s"')),
    ('compared label', 'is compared', code('ui_fmt(val, vn, "%d%%", i);', 'if (!strcmp(val, "Off")) return;')),
    ('compared label, the other way round', 'is compared',
     code('ui_fmt(val, vn, "%d%%", i);', 'if (!strcmp("Off", val)) return;')),
    ('compared start of a label', 'is compared', code('ui_fmt(val, vn, "%d%%", i);', 'if (!strncmp(val, "Off", 3)) return;')),
    ('compared translation', 'is compared', code('ui_fmt(val, vn, "%d%%", i);', 'if (!strcmp(s, TR(VALUE, "Off"))) return;')),
    ('translated log', 'in the log', code('i ? TRV(nm[i & 1]) :', 'fprintf(stderr, "%s", TRV(nm[i & 1])) ? "" :')),
    ('header text used raw', 'without TRV()', code('0, TRV(UI_NE_TITLE)', '0, UI_NE_TITLE')),
    ('header format as text', 'without TRFV()', code('TRFV(UI_NE_LEGEND)', 'TRV(UI_NE_LEGEND)')),
    ('header text raw in a table', 'note is shown without TRV()', code('{ TRV(UI_NE_TITLE), "%d" }', '{ UI_NE_TITLE, "%d" }')),
    ('table text raw', 'nm is shown without TRV()', code('i ? TRV(nm[i & 1])', 'i ? nm[i & 1]')),
    ('table of the file raw', 'UI_SEC_NAMES is shown without TRV()', code('TRV(UI_SEC_NAMES[on])', 'UI_SEC_NAMES[on]')),
    ('table text raw from a function', 'size_name is shown without TRV()', code('TRV(size_name(on))', 'size_name(on)')),
    ('... kept in a variable', 'size_name is shown without TRV()',
     code('ui_text(0, 0, 0, 0, TRV(size_name(on)));', 'const char *z = size_name(on); ui_text(0, 0, 0, 0, z);')),
    ('kept text raw', 'g_s.err is shown without TRV()', code('TRV(g_s.err)', 'g_s.err')),
    ('table format raw', 'sent is shown without TRFV()', code('TRFV(sent[0])', 'sent[0]')),
    ('comment too far from its text', 'before it: "where the FPS number',
     code("title */\n", "title */\n\n")),
    ('comment inside another text\'s line', 'before it: "lost"', code('ui_fmt(val, vn, "%d%%", i);', '/* TR: lost */ ui_fmt(val, vn, "%d%%", i);')),
    ('one comment, two texts', 'also goes to "Save state (F6)", "Off"', code('    ui_osd_toast(TR(TOAST, "Save state (F6)")',
     '    /* TR: of which? */\n    ui_osd_toast(TR(TOAST, "Save state (F6)")')),
    # the .po files
    ('empty translation', 'not translated: "Off"', fr('Non', '')),
    ('text missing from the .po', 'missing: run update: "Off"', [(FR, 'msgid "Off"\nmsgstr "Non"\n', '')]),
    ('text no longer in the code', 'no longer in the code: run update: "Off "',
     [(FR, 'msgid "Off"', 'msgid "Off "')]),
    ('text twice', 'twice in this file', [(FR, None, 'msgid "Off"\nmsgstr "Non"\n')]),
    ('unreadable line', 'cannot read this line', [(FR, 'msgstr "Non"', 'msgstr "Non')]),
    ('msgid without msgstr', 'msgid without msgstr', [(FR, '\nmsgstr "Non"\n', '\n')]),
    ('CR LF', 'CR LF', [(FR, 'msgstr "Non"\n', 'msgstr "Non"\r\n')]),
    ('fuzzy', 'marked fuzzy', [(FR, 'msgid "Off"', '#, fuzzy\nmsgid "Off"')]),
    ('another name for a language', 'pt_BR.po: not read', [('translations/menu/pt_BR.po', None, 'msgid ""\nmsgstr ""\n')]),
    ('a language the game lacks', 'ru.po: not read', [('translations/menu/ru.po', None, 'rubbish')]),
    ('a byte-order mark', 'byte-order mark', [(FR, 'msgid ""\nmsgstr ""\n', '\ufeffmsgid ""\nmsgstr ""\n')]),
    ('a country in the header', 'Language: fr": run update', [(FR, 'Language: fr', 'Language: fr_FR')]),
    ('two texts, one of them empty', 'twice in this file', [(FR, None, 'msgid "Off"\nmsgstr ""\n')]),
    ('a line break', 'line breaks', fr('Non', 'Non\\nplus')),
    ('only spaces', 'not translated: "Off"', fr('Non', '   ')),
    ('another language in the header', 'Language: it', [(IT, 'Language: it', 'Language: fr')]),
    ('lost conversion', 'conversions', fr('Emplacement %d', 'Emplacement')),
    ('changed conversion', 'conversions', fr('Emplacement %d', 'Emplacement %s')),
    ('% t in a format', 'conversions', fr('Zoom %d %% enregistré', 'Zoom %d % enregistré')),
    ('lost F6', 'F6 is missing', fr("Sauvegarder l'état (F6)", "Sauvegarder l'état")),
    ('F6 became F60', 'F6 is missing', fr("Sauvegarder l'état (F6)", "Sauvegarder l'état (F60)")),
    ('lost folder', 'save-sets/ is missing',
     fr('Copiez les fichiers dans le dossier save-sets/, puis redémarrez.', 'Copiez les fichiers.')),
    ('lost path', 'Android/data/x.y/files is missing',
     fr('Copiez les fichiers dans Android/data/x.y/files, puis redémarrez.', 'Copiez les fichiers.')),
    ('typed no-break space', 'invisible character', fr('Non', 'Non\u00a0')),
    ('forbidden word', 'emulat', fr('Jeu', 'Émulation')),
    # the header
    ('old header', 'not made from these texts', fr('Non', 'Nein')),
]

# rules of single languages: (language, English, translation, what must be said)
RULES = [
    ('pt', 'File', 'Ecrã', 'ecrã'), ('pt', 'File', 'Ficheiro', 'ficheiro'), ('pt', 'File', 'Jogo', ''),
    ('zh', 'File', '您的游戏', '您'), ('zh', 'File', '插槽', '插槽'), ('zh', 'File', '游戏,画面', 'half-width comma'),
    ('zh', 'File', 'A, B', ''), ('zh', 'File', '游戏，画面', ''),
    ('de', 'Save state (F6)', 'Spielstand sichern (F6)', 'Spielstand'), ('de', 'File', 'Spielstand', ''),
    ('ar', 'File', 'اللُّعبة', 'vowel mark'), ('ar', 'File', 'اللعبة', ''),
    ('it', 'File', 'Gio\nco', 'line breaks'), ('it', 'File', 'Gio\tco', 'line breaks'),
    ('es', 'File', 'Juego?', '¿'), ('es', 'File', '¿Juego?', ''),
    ('it', 'From 50% to 150%', 'dal 50% al 150%', ''), ('fr', 'From 50% to 150%', '100 % sûr', ''),
    ('it', 'Press {A} or Enter', 'Premi A o Invio', '{A}'), ('it', 'Saved; ALBW_RUMBLE overrides it', 'Salvato', 'ALBW_RUMBLE'),
    ('it', 'Reload input.cfg', 'Ricarica', 'input.cfg'), ('it', 'Left/Right Adjust', 'Sinistra/Destra', ''),
    ('it', 'attach it at github.com/a/b/issues/new', 'allegalo', 'github.com/a/b/issues/new'),
]

NBSP = [   # (language, printf format, typed, drawn; ~ stands for the no-break space)
    ('fr', 1, '%d %%', '%d~%%'), ('fr', 1, 'Slot %d %s', 'Slot %d %s'), ('fr', 0, '100 % sûr', '100~% sûr'),
    ('fr', 1, '%s : « %s » !', '%s~: «~%s~»~!'), ('fr', 0, 'A   |   B', 'A   |   B'), ('de', 1, 'Zoom %d %% : ja', 'Zoom %d~%% : ja'),
    ('es', 0, 'de 50 % a 150 %', 'de 50~% a 150~%'), ('it', 0, '50 % : sì', '50 % : sì'), ('de', 1, '%%s %%', '%%s~%%'),
]


def main():
    rc, out = run(FIXTURE, 'check')
    expect('the fixture passes', rc == 0, out)
    for name, want, edits in BAD:
        with tree(*edits) as root:
            rc, out = run(root, 'check')
            expect(name, rc == 1 and want in out, f'exit {rc}, wanted "{want}" in:\n{out}')
    for lang_, en, s, want in RULES:
        t = g.Text('', en)
        got = g.check_translation(lang_, t, s)
        expect(f'{lang_} "{s}"', want in '; '.join(got) if want else not got, got)
    for lang_, fmt, typed, drawn in NBSP:
        got = g.add_nbsp(lang_, typed, fmt).replace('\u00a0', '~')
        expect(f'no-break spaces {lang_} "{typed}"', got == drawn, got)

    # no .po files: English only, and an empty table
    with tree() as root:
        shutil.rmtree(os.path.join(root, 'translations'))
        run(root, 'header')
        rc, out = run(root, 'check')
        expect('no .po files', rc == 0 and '#define MENU_LANG_TEXTS 0\n' in read(root, g.HEADER), out)

    # update: changes nothing when nothing changed; a changed English text loses its translation, which stays as #~
    # and comes back with the text; what the translator wrote around it stays; a new language is an empty file
    with tree() as root:
        before = read(root, FR), read(root, g.HEADER)
        run(root, 'update')
        expect('update without a change', (read(root, FR), read(root, g.HEADER)) == before)
    renamed = [(C, m + '(VALUE, "Slot %d")', m + '(VALUE, "Slot no. %d")') for m in ('TRF', ' NF_')]
    with tree(*renamed,
              (FR, 'msgid ""\nmsgstr ""\n', '# Traduction de test\nmsgid ""\nmsgstr ""\n'),
              (FR, '#. note\n#. %s is a file error', '# plus court ?\n#. note\n#. %s is a file error'),
              ('translations/menu/zh.po', None, '')) as root:
        rc, out = run(root, 'update')
        s = read(root, FR)
        expect('update: the new text is empty', 'msgid "Slot no. %d"\nmsgstr ""\n' in s, s)
        expect('update: the old text is kept', '#~ msgid "Slot %d"\n#~ msgstr "Emplacement %d"\n' in s, s)
        expect('update: the translator\'s notes are kept', s.startswith('# Traduction de test\n') and '\n# plus court ?\n#. note' in s, s)
        expect('update: a stale translation is not in the header', 'Emplacement' not in read(root, g.HEADER))
        z = read(root, 'translations/menu/zh.po')
        expect('update: a new language', '"Language: zh\\n"' in z and z.count('\nmsgstr ""\n') == len(g.read_code(root)[0]) + 1, z[:400])
        rc, out = run(root, 'check')
        expect('update: what is left to translate', rc == 1 and 'not translated: "Slot no. %d"' in out and
               'missing' not in out and 'no longer' not in out, out)
        with open(os.path.join(root, C), encoding='utf-8') as f:
            src = f.read()
        with open(os.path.join(root, C), 'w', encoding='utf-8', newline='\n') as f:
            f.write(src.replace('Slot no. %d', 'Slot %d'))
        run(root, 'update')
        expect('update: the text is back', 'msgid "Slot %d"\nmsgstr "Emplacement %d"\n' in read(root, FR) and
               '#~' not in read(root, FR), read(root, FR))
    for name, new in (('a mark "needs work"', '#, fuzzy\nmsgid "Off"'), ('it stays with others', '#, fuzzy, no-wrap\nmsgid "Off"')):
        with tree((FR, 'msgid "Off"', new)) as root:   # Poedit's "Needs work": only the translator takes it away
            before = read(root, FR)
            run(root, 'update')
            expect(f'update keeps {name}', read(root, FR) == before, read(root, FR))
            expect(f'{name}: English in the menu', '"Non\\0"' not in read(root, g.HEADER))
            rc, out = run(root, 'check')
            expect(f'check still names {name}', rc == 1 and 'marked fuzzy' in out, out)
    with tree(*renamed, (FR, '#, c-format\nmsgid "Slot %d"', '# trop long ?\n#, fuzzy, c-format\nmsgid "Slot %d"')) as root:   # also on a text that left the code
        run(root, 'update')
        run(root, 'update')
        expect('update keeps the notes of a retired text', '# trop long ?\n#, fuzzy\n#~ msgid "Slot %d"' in read(root, FR), read(root, FR))
    # a text twice (a git conflict solved by keeping both sides): the filled one stays; two different ones: hands off
    for name, more in (('an empty copy', 'msgid "Off"\nmsgstr ""\n'), ('the same copy', 'msgid "Off"\nmsgstr "Non"\n')):
        with tree((FR, None, more)) as root:
            before = read(FIXTURE, FR)
            rc, out = run(root, 'update')
            expect(f'update with {name}', rc == 0 and read(root, FR) == before, out + read(root, FR))
    with tree((FR, 'msgstr "Non"', 'msgstr ""'), (FR, None, '#~ msgid "Off"\n#~ msgstr "Non"\n')) as root:
        run(root, 'update')
        expect('update with a retired copy', read(root, FR) == read(FIXTURE, FR), read(root, FR))
    with tree((FR, None, 'msgid "Off"\nmsgstr "Arrêt"\n')) as root:
        before = read(root, FR)
        rc, out = run(root, 'update')
        expect('update with two different copies', rc == 1 and 'two translations' in out and read(root, FR) == before, out)
    # what update puts right by itself
    for name, edits in (('a country in the header', [(FR, 'Language: fr', 'Language: fr_FR')]),
                        ('no language in the header', [(FR, '"Language: fr\\n"\n', '')]),
                        ('a byte-order mark', [(FR, 'msgid ""\nmsgstr ""\n', '\ufeffmsgid ""\nmsgstr ""\n')])):
        with tree(*edits) as root:
            run(root, 'update')
            rc, out = run(root, 'check')
            expect(f'update puts right: {name}', rc == 0 and read(root, FR) == read(FIXTURE, FR), out + read(root, FR)[:300])
    with tree() as root:
        with open(os.path.join(root, FR), encoding='utf-8', newline='') as f:
            crlf = f.read().replace('\n', '\r\n')
        with open(os.path.join(root, FR), 'w', encoding='utf-8', newline='') as f:
            f.write(crlf)
        run(root, 'update')
        rc, out = run(root, 'check')
        expect('update puts right: CR LF', rc == 0 and read(root, FR) == read(FIXTURE, FR), out)
    with tree() as root:   # another encoding: the file and the line, no traceback
        latin = read(root, FR).split('msgid "Off"')[0].encode('cp1252', 'replace')
        with open(os.path.join(root, FR), 'wb') as f:
            f.write(latin)
        for cmd in ('check', 'update'):
            rc, out = run(root, cmd)
            expect(f'{cmd} of another encoding', rc == 1 and re.search(r'fr\.po:\d+: .*UTF-8', out) and out.count('fr.po') == 1, out)
        with open(os.path.join(root, FR), 'rb') as f:
            expect('update leaves it alone', f.read() == latin)
    with tree(('translations/menu/pt_BR.po', None, '')) as root:
        rc, out = run(root, 'update')
        expect('update names a file it does not read', rc == 1 and 'pt_BR.po' in out and 'pt.po' in out, out)
    # chars: what gen_menu_font.py puts in the Chinese atlas
    with tree(('translations/menu/zh.po', None, 'msgid ""\nmsgstr "Language: zh\\n"\n\nmsgid "Off"\nmsgstr "关"\n\n'
               'msgid "On"\nmsgstr ""\n"开，"\n"关"\n\nmsgid "New"\nmsgstr ""\n\n#~ msgid "Old"\n#~ msgstr "旧"\n')) as root:
        rc, out = run(root, 'chars', 'zh')
        expect('chars', rc == 0 and out == '关开，\n', out)
    expect('chars without a file', g.chars(FIXTURE, 'zh') == '')
    # C joins a line that ends in a backslash with the next one
    with tree((C, 'TR(LABEL, "Save state (F6)")', 'TR(LABEL, "Save \\\nstate (F6)")')) as root:
        rc, out = run(root, 'check')
        expect('a string over two lines', rc == 0, out)
    with tree((FR, 'msgstr "Non"', 'msgstr "Non')) as root:   # what it cannot read, it must not drop
        before = read(root, FR)
        rc, out = run(root, 'update')
        expect('update of an unreadable file', rc == 1 and read(root, FR) == before, out)

    if failures:
        print(f'gen_menu_lang_test: {failures} failed', file=sys.stderr)
        return 1
    print(f'gen_menu_lang_test: ok ({len(BAD)} faults, {len(RULES)} language rules, {len(NBSP)} no-break spaces)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

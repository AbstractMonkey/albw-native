#!/usr/bin/env python3
"""tools/gen_menu_lang.py on the made-up tree in tools/tests/menu_lang_fixture: `check` passes it, and names the fault of
each copy with one thing wrong; `update` keeps, adds and retires texts; the no-break spaces.
Run from the repository root (run_host_tests.sh)."""
import contextlib
import errno
import io
import os
import random
import re
import shutil
import stat
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import gen_menu_lang as g  # noqa: E402

LANGUAGES, g.NEEDED = g.NEEDED, ('fr', 'it')   # the fixture's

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


WHAT = '    ui_text(0, 0, 0, 0, what);'
CHOICE = 'ui_osd_toast(on ? N_(TOAST, "Screenshot") : N_(TOAST, "Picture")'
SAMPLE_F = code('#define UI_NE_TITLE ', '#ifdef ALBW_X\n#define SAMPLE_F "x"\n#endif\n#define UI_NE_TITLE ')
TOASTS = 'static void ui_osd_toast(const char *name, const char *value) {{\n    if (name == NULL) name = "";\n    {}\n}}\nstatic void sample_actions('
A, IF = '#ifdef ALBW_ANDROID\n', 'this #if line stands inside'


# (name, what check must say, edits)
BAD = [
    # the code
    ('text without a macro', 'shown without TR(LABEL, "...")', code('TR(LABEL, "Save state (F6)")', '"Load state"')),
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
    ('text of the picker without a macro', 'shown without TR(LABEL, "...")', code(WHAT, '    ui_text_from_left(p->entry[0], x, px, c, "Choose a language");')),
    ('... among its names', 'shown without TR(LABEL, "...")', code('static void sample_actions(', '''static void menu_lang_draw(const UiMetrics *m) {
    const char *names[2] = { 0 };
    names[1] = "Automatic";
    ui_draw_lang_picker(&g_lang_box, m, names, 0, 0, "A", "B");
}
static void sample_actions(''')),
    ('... a key\'s name elsewhere', 'shown without TR(LABEL, "...")', code(WHAT, '    ui_text_from_left(p->ok, x, px, c, "Enter");')),
    ('... for its keys', 'shown without TR(LABEL, "...")', code(WHAT, '    ui_draw_lang_picker(p, m, names, 0, 0, "Return key", "B");')),
    ('unknown slot', 'unknown slot LABLE', code('TR(LABEL, "Save state (F6)")', 'TR(LABLE, "Save state (F6)")')),
    ('a choice inside a macro', 'string literals only', code('TR(TOAST, "Off")', 'TR(TOAST, on ? "On" : "Off")')),
    ('plain text as a format', 'TR(NOTE,"Lost on \\"Reset\\": are you sure?") as a printf format',
     code('menu_set_note("%s", TR(NOTE,', 'menu_set_note(TR(NOTE,')),
    ('table text as a format', 'TRV(nm[i&1]) as a printf format',
     code('"%s", i ? TRV(nm[i & 1]) :', 'i ? TRV(nm[i & 1]) :')),
    ('format as plain text', 'only for the format argument', code('TR(TOAST, "Off"), 1', 'TRF(TOAST, "Slot %d"), 1')),
    ('format in a variable', 'only for the format argument',
     code(WHAT, '    const char *f = TRF(VALUE, "Slot %d");')),
    ('plain text with %s', 'marked as plain text: write TRF(LABEL, "...")', code('TR(LABEL, "Save state (F6)")', 'TR(LABEL, "Slot %s")')),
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
    ('header text raw in a table', 'UI_NE_TITLE is shown without TRV()', code('{ TRV(UI_NE_TITLE), "%d" }', '{ UI_NE_TITLE, "%d" }')),
    ('table text raw', 'nm is shown without TRV()', code('i ? TRV(nm[i & 1])', 'i ? nm[i & 1]')),
    ('table of the file raw', 'UI_SEC_NAMES is shown without TRV()', code('TRV(UI_SEC_NAMES[on])', 'UI_SEC_NAMES[on]')),
    ('table text raw from a function', 'layout_preset_name is shown without TRV()',
     code('TRV(layout_preset_name(on))', 'layout_preset_name(on)')),
    ('... kept in a variable', 'layout_preset_name is shown without TRV()',
     code('ui_text(0, 0, 0, 0, TRV(layout_preset_name(on)));', 'const char *z = layout_preset_name(on); ui_text(0, 0, 0, 0, z);')),
    ('English text in a variable', 'N_() stands only', code(WHAT, '    g_s.err = N_(PILL, "Off");')),
    ('English text from a function not on the list', 'N_() stands only', code('n ? TR(BADGE, "Off")', 'n ? N_(BADGE, "Off")')),
    ('table that can change', 'NF_() stands only', code('const char *const sent[]', 'const char *sent[]')),
    ('table\'s name used for something else', 'sent is shown without TRFV()',
     code('TRFV(sent[0]), on);', 'TRFV(sent[0]), on);\n    { const char *sent[] = { what }; ui_fmt(val, vn, TRFV(sent[0]), 37); }')),
    ('#define with one more meaning', 'UI_NE_LEGEND is shown without TRFV()',
     code('#define UI_NE_TITLE ', '#undef UI_NE_LEGEND\n#define UI_NE_LEGEND what\n#define UI_NE_TITLE ')),
    ('listed function with another answer', 'layout_preset_name() answers', code('return N[n & 1];', 'return n > 1 ? g_s.name : N[n & 1];')),
    ('table format raw', 'sent is shown without TRFV()', code('TRFV(sent[0])', 'sent[0]')),
    ('comment too far from its text', 'before it: "where the FPS number',
     code("title */\n", "title */\n\n")),
    ('comment inside another text\'s line', 'before it: "lost"', code('ui_fmt(val, vn, "%d%%", i);', '/* TR: lost */ ui_fmt(val, vn, "%d%%", i);')),
    ('one comment, two texts', 'also goes to "Save state (F6)", "Off"', code('    ui_osd_toast(N_(TOAST, "Save state (F6)")',
     '    /* TR: of which? */\n    ui_osd_toast(N_(TOAST, "Save state (F6)")')),
    ('table of both kinds', 'NF_() stands only', code('{ NF_(VALUE, "Slot %d") }', '{ N_(VALUE, "Off"), NF_(VALUE, "Slot %d") }')),
    ('table of both kinds, the plain text last', 'NF_() stands only',
     code('{ NF_(VALUE, "Slot %d") }', '{ NF_(VALUE, "Slot %d"), N_(VALUE, "Off") }')),
    ('table of formats with a translated text', 'NF_() stands only',
     code('{ NF_(VALUE, "Slot %d") }', '{ NF_(VALUE, "Slot %d"), TR(VALUE, "Off") }')),
    ('table of formats taken from a header', 'UI_NE_LEGEND is shown without TRFV()',
     code(WHAT, '    static const char *const both[] = { UI_NE_TITLE, UI_NE_LEGEND };')),
    ('function of both kinds', 'NF_() stands only', code('return N[n & 1];', 'return n > 8 ? NF_(PILL, "Slot %d") : N[n & 1];')),
    # a printf format: only what is proven to be one
    ('plain text of a variable as a format', 'what as a printf format', code(WHAT, '    ui_fmt(g_legend, sizeof g_legend, what);')),
    ('... in one of two cases', 'what as a printf format', code(WHAT, '    menu_set_note(on ? TRF(VALUE, "Slot %d") : (what), on);')),
    ('... given to snprintf', 'what as a printf format', code(WHAT, '    snprintf(g_s.name, sizeof g_s.name, what);')),
    ('... given on by a function of ours', 'what as a printf format', code(WHAT, '    in_err_add(what);')),
    ('... given on by a macro of ours', 'what as a printf format', code(WHAT, '    QOL_PUT(what);')),
    ('... in a new macro of ours', 'f as a printf format', code(WHAT, '#define SAMPLE_PUT(f) ui_fmt(g_legend, sizeof g_legend, f)\n    SAMPLE_PUT(what);')),
    ('... in a new function of ours', 'fmt as a printf format',
     code('static void sample_actions(', 'static void put(const char *fmt, ...) {\n    vsnprintf(g_s.name, 9, fmt, ap);\n}\nstatic void sample_actions(')),
    ('... in sprintf', 'what as a printf format', code(WHAT, '    sprintf(g_s.name, what);')),
    ('... after a macro for two arguments', 'as a printf format', code(WHAT, '    ui_fmt(BUFFER(g_legend), what);')),
    ('plain text of a function as a format', 'sample_state(on) as a printf format', code(WHAT, '    menu_set_note(sample_state(on));')),
    ('plain text of a table\'s field as a format', 'g_s.title as a printf format', code(WHAT, '    menu_set_note(g_s.title);')),
    ('a choice of a format and a translated text', 'TRFV(fmt)',
     code(WHAT, '    const char *fmt = on ? NF_(VALUE, "Slot %d") : TR(PILL, "Off");\n    ui_fmt(g_legend, sizeof g_legend, TRFV(fmt), 37);')),
    ('a format variable that changes', 'TRFV(fmt)',
     code(WHAT, '    const char *fmt = sent[0];\n    fmt = what;\n    ui_fmt(g_legend, sizeof g_legend, TRFV(fmt), 37);')),
    ('a format argument, with what to write', 'TRF(NOTE, "...") or TRFV(NAME[i])', code(WHAT, '    menu_set_note(what);')),
    ('a pointer to a table\'s format', 'sent is shown without TRFV()', code(WHAT, '    const char *const *p = sent;')),
    ('a sum with a table\'s format', 'TRFV(sent[0]+on)', code('TRFV(sent[0])', 'TRFV(sent[0] + on)')),
    ('two formats in one TRFV()', 'write TRF(VALUE, "..."), or TRFV(', code('TRFV(sent[0])', 'TRFV(on ? sent[0] : UI_NE_LEGEND)')),
    ('a format behind a #define', 'as a printf format',
     code(WHAT, '#define SAMPLE_FMT TR(PILL, "Off")\n    snprintf(g_s.name, sizeof g_s.name, SAMPLE_FMT);')),
    ('the format argument changed on its way', 'fmt only goes on',
     code('static void sample_actions(', 'static void menu_set_note(const char *fmt, ...) {\n    fmt = g_s.title;\n    vsnprintf(g_s.name, 9, fmt, ap);\n}\n'
          'static void sample_actions(')),
    ('plain text called a format', 'TRFV(N_(', code('TRFV(sent[0])', 'TRFV(N_(PILL, "Off"))')),
    ('table\'s format called plain text', 'TRV(NF_(', code('TRV(layout_preset_name(on)));', 'TRV(NF_(VALUE, "Slot %d")));')),
    ('TRV() of a name from outside', 'TRV(sdl_name())', code(WHAT, '    ui_text(0, 0, 0, 0, TRV(sdl_name()));')),
    ('... in one of two cases', 'sdl_name()', code('TRV(UI_SEC_NAMES[on])', 'TRV(on ? UI_SEC_NAMES[on] : sdl_name())')),
    ('TRV() of a text already translated', 'TRV(what): write TR(LABEL, "...")', code(WHAT, '    ui_text(0, 0, 0, 0, TRV(what));')),
    ('N_() where a text is shown', 'Elsewhere: TR(PILL, "..."), or TRF(PILL, "...")', code(WHAT, '    ui_text(0, 0, 0, 0, N_(PILL, "Off"));')),
    # a toast's name: the queue compares it
    ('toast\'s name translated before the queue', 'takes the English text',
     code('ui_osd_toast(N_(TOAST, "Save state (F6)")', 'ui_osd_toast(TR(TOAST, "Save state (F6)")')),
    ('... by TRV()', 'takes the English text', code(CHOICE, 'ui_osd_toast(TRV(layout_preset_name(on))')),
    ('... in a variable', 'write N_(TOAST, "...")', code(CHOICE, 'ui_osd_toast(what')),
    ('... in one of two cases', 'takes the English text', code(CHOICE, 'ui_osd_toast(on ? N_(TOAST, "Screenshot") : (what)')),
    ('... by another function', 'takes the English text', code(CHOICE, 'ui_osd_on_off(sample_state(on)')),
    ('... on its way to the queue', 'name is changed',
     code('static void sample_actions(', 'static void ui_osd_on_off(const char *name, int on) {\n    name = g_s.title;\n    ui_osd_toast(name, "", 1, 9);\n}\n'
          'static void sample_actions(')),
    ('... in the queue\'s function, as a format', 'TRFV(name)',
     code('static void sample_actions(', TOASTS.format('ui_fmt(g_legend, sizeof g_legend, TRFV(name), 1);'))),
    ('... in the queue\'s function, changed after a comparison', 'name is changed',
     code('static void sample_actions(', TOASTS.format('if (name == value) name = value;'))),
    ('a format as a toast\'s name', 'takes the English text', code(CHOICE, 'ui_osd_toast(sent[0]')),
    # the same calls in another dress: a function whose arguments the script has to know stands only as NAME(...)
    ('a call with its name in brackets', 'ui_fmt stands without its ( )', code(WHAT, '    (ui_fmt)(g_legend, sizeof g_legend, what);')),
    ('another name for a call', 'ui_fmt stands without its ( )', code(WHAT, '#define PUT ui_fmt\n    PUT(g_legend, sizeof g_legend, what);')),
    ('a pointer to a call', 'menu_set_note stands without its ( )', code(WHAT, '    void (*put)(const char *, ...) = menu_set_note;\n    put(what);')),
    ('a toast\'s call in brackets', 'ui_osd_toast stands without its ( )', code(CHOICE, '(ui_osd_toast)(what')),
    ('another name for a macro', 'TR stands without its ( )', code(WHAT, '#define SAMPLE_TR TR\n    ui_text(0, 0, 0, 0, SAMPLE_TR(PILL, "Off"));')),
    ('a word before a call', 'what as a printf format', code(WHAT, '    UNLIKELY ui_fmt(g_legend, sizeof g_legend, what);')),
    ('a printf function not on the list', 'asprintf() is not one', code(WHAT, '    asprintf(&z, what);')),
    ('... SDL\'s', 'SDL_snprintf() is not one', code(WHAT, '    SDL_snprintf(g_s.name, 9, what);')),
    ('... SDL\'s log', 'SDL_LogError() is not one', code(WHAT, '    SDL_LogError(0, what);')),
    ('a variable with the name of a #define', 'SAMPLE_F as a printf format', SAMPLE_F +
     code(WHAT, '    { const char *SAMPLE_F = what; snprintf(g_s.name, 9, SAMPLE_F); }')),
    ('an argument with the name of a #define', 'SAMPLE_F as a printf format', SAMPLE_F + code(WHAT, '    snprintf(g_s.name, 9, SAMPLE_F);') +
     code('static void sample_actions(int on,', 'static void sample_actions(int on, const char *const SAMPLE_F,')),
    ('a format after a #define inside a function', 'what as a printf format',
     code(WHAT, '#define SAMPLE_SET(x) x = 1;\n    ui_fmt(g_legend, sizeof g_legend, what);')),
    ('a format in the second function of a line', 'what as a printf format',
     code('static void sample_actions(', 'static int one(void) { return 1; } static void two(void) { in_err_add(what); }\nstatic void sample_actions(')),
    # #if only around whole statements, functions and entries of a table: then what is read is what each branch says
    ('#if around an argument', IF, code(WHAT, f'    ui_fmt(g_legend, sizeof g_legend,\n{A}  "%d",\n#else\n  what,\n#endif\n  on);')),
    ('#if around a toast\'s name', IF, code(CHOICE, f'ui_osd_toast(\n{A}  N_(TOAST, "Picture")\n#else\n  what\n#endif\n')),
    ('#if around a function\'s first line', IF, code('static void sample_actions(int on, const char *err) {',
     f'{A}static void sample_actions(int on,\n#else\nstatic void sample_actions(long on,\n#endif\n    const char *err) {{')),
    ('... the whole of it', IF, code('static void sample_actions(int on, const char *err) {',
     f'{A}static void sample_actions(int on, const char *err) {{\n#else\nstatic void sample_actions(long on, const char *err) {{\n#endif')),
    ('#if around an opening bracket', IF, code(WHAT, f'{A}    if (on) {{\n#endif\n{WHAT}\n    }}')),
    ('#if around a closing bracket', IF, code(WHAT, f'    if (on) {{\n{A}    }}\n#endif\n{WHAT}')),
    ('#if around an answer', IF, code('return N[n & 1];', f'return n ? N[0] :\n{A}  N[1];\n#else\n  g_s.name;\n#endif')),
    ('#if around a part of an entry', IF, code('{ NF_(VALUE, "Slot %d") }', f'{{ NF_(VALUE, "Slot %d")\n{A}  , what\n#endif\n }}')),
    ('#if around an initializer', IF, code('= { NF_(VALUE, "Slot %d") };', f'\n{A}  = {{ NF_(VALUE, "Slot %d") }};\n#else\n  = {{ what }};\n#endif')),
    ('#if in brackets of an expression', IF, code(WHAT, f'    int z = (on\n{A}  + 1\n#endif\n  );')),
    ('#if without #endif', IF, code(WHAT, f'{A}{WHAT}')),
    # texts that no .po file or lookup can hold
    ('an empty text', 'an empty text', code(WHAT, '    ui_text(0, 0, 0, 0, on ? what : TR(PILL, ""));')),
    ('a text of spaces', 'an empty text', code('N_(TOAST, "Picture")', 'N_(TOAST, " ")')),
    ('an empty text with a context', 'an empty text', code('"show fps", "Title"', '"show fps", ""')),
    ('an empty context', 'write TR(VALUE, "...")', code('"show fps", "Title"', '"", "Title"')),
    ('a line break in a context', 'control character', code('"show fps", "Title"', '"show fps\\n", "Title"')),
    ('a carriage return', 'control character', code('"Picture"', '"Pic\\rture"')),
    ('a separator of contexts in a text', 'control character', code('"Picture"', '"Pic\\004ture"')),
    ('a byte that is not UTF-8', 'not UTF-8', code('"Picture"', '"Pic\\xffture"')),
    # the .po files
    ('empty translation', 'not translated: "Off"', fr('Non', '')),
    ('text missing from the .po', 'missing: run update: "Off"', [(FR, 'msgid "Off"\nmsgstr "Non"\n', '')]),
    ('text no longer in the code', 'no longer in the code: run update: "Off "',
     [(FR, 'msgid "Off"', 'msgid "Off "')]),
    ('text twice', 'twice in this file', [(FR, None, 'msgid "Off"\nmsgstr "Non"\n')]),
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
    ('typed no-break space', 'NO-BREAK SPACE (U+00A0): type a normal space', fr('Non', 'Non\u00a0')),
    ('... before a conversion', 'NO-BREAK SPACE (U+00A0)', fr('Emplacement %d', 'Emplacement\u00a0%d')),
    ('a soft hyphen', 'SOFT HYPHEN (U+00AD): delete it', fr('Non', 'N\u00adon')),
    ('fuzzy, as gettext 1.0 writes it', 'marked fuzzy', [(FR, 'msgid "Off"', '#= fuzzy\nmsgid "Off"')]),
    ('forbidden word', 'emulat', fr('Jeu', 'Émulation')),
    # the header
    ('old header', 'not made from these texts', fr('Non', 'Nein')),
]

# .po files that cannot be read whole: `update` and `header` must leave everything as it is
OFF = 'msgid "Off"\nmsgstr "Non"\n'
BROKEN = [
    ('a line break of another kind in a text', 'cannot read this line', 'msgid "Off"\nmsgstr "No\rn"\n'),
    ('an unreadable line', 'cannot read this line', 'msgid "Off"\nmsgstr "Non\n'),
    ('a plural', 'cannot read this line', 'msgid "Off"\nmsgid_plural "Offs"\nmsgstr "Non"\n'),
    ('an escape no menu text has', 'cannot read this line', 'msgid "Off"\nmsgstr "Non\\xff"\n'),
    ('msgid without msgstr', 'msgid without msgstr', 'msgid "Off"\n'),
    ('msgctxt without msgid', 'msgid without msgstr', OFF + '\nmsgctxt "x"\n'),
    ('a second msgstr', 'msgstr without a msgid', OFF + 'msgstr "Arrêt"\n'),
    ('a second msgstr after a comment', 'msgstr without a msgid', OFF + '# ou :\nmsgstr "Arrêt"\n'),
    ('a msgstr alone', 'msgstr without a msgid', OFF + '\nmsgstr "Arrêt"\n'),
    ('a retired msgstr alone', 'msgstr without a msgid', OFF + '\n#~ msgstr "Arrêt"\n'),
    ('two msgid', 'msgid without msgstr', 'msgid "On"\n' + OFF),
    ('msgctxt after msgid', 'msgctxt after its msgid', 'msgid "Off"\nmsgctxt "x"\nmsgstr "Non"\n'),
    ('msgctxt after msgstr', 'msgid without msgstr', OFF + 'msgctxt "x"\n'),
    ('two msgctxt', 'msgid without msgstr', OFF + '\nmsgctxt "x"\nmsgctxt "y"\nmsgid "Off"\nmsgstr "Arrêt"\n'),
    ('an entry half retired', 'only partly marked #~', 'msgid "Off"\n#~ msgstr "Non"\n'),
    ('a text half retired', 'only partly marked #~', '#~ msgid "Off"\n#~ msgstr ""\n"Non"\n'),
    ('two translations', 'two translations', OFF + '\nmsgid "Off"\nmsgstr "Arrêt"\n'),
    ('two translations, one retired', 'two translations', OFF + '\n# mieux ?\n#~ msgid "Off"\n#~ msgstr "Arrêt"\n'),
    ('two translations, the first one retired', 'two translations', '#~ msgid "Off"\n#~ msgstr "Arrêt"\n\n' + OFF),
]

HEAD = 'msgid ""\nmsgstr ""\n"Language: fr\\n"\n'
OTHER_HEADS = [   # ... because the file may be another language's
    ('another language', 'write "Language: fr"', HEAD, HEAD.replace('fr', 'it')),
    ('another language of that country', 'write "Language: fr"', HEAD, HEAD.replace('fr', 'it_FR')),
    ('a second language', 'write "Language: fr"', HEAD, HEAD + '"Language: it\\n"\n'),
    ('a second language, in small letters', 'write "Language: fr"', HEAD, HEAD + '"language: it\\n"\n'),
    ('a second language, indented', 'write "Language: fr"', HEAD, HEAD + '" Language: it\\n"\n'),
    ('a second header', 'a second header', OFF, OFF + '\nmsgid ""\nmsgstr "Language: it\\n"\n'),
    ('the same header twice', 'a second header', OFF, OFF + '\n' + HEAD),
    ('a retired header', 'a second header', OFF, OFF + '\n#~ msgid ""\n#~ msgstr "Language: it\\n"\n'),
]

# translations `check` refuses: left out of the header, and `update` says so
INVALID = [
    ('wrong conversions', 'conversions', 'Emplacement %d', 'Emplacement %s'),
    ('a lone %', 'conversions', 'Zoom %d %% enregistré', 'Zoom %d % enregistré'),
    ('a lost key', 'F6 is missing', "Sauvegarder l'état (F6)", "Sauvegarder l'état"),
    ('a line break', 'line breaks', 'Non', 'Non\\nplus'),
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
    ('it', 'attach it at github.com/a/b/issues/new', 'allegalo su github.com/a/b/issues/newer', 'github.com/a/b/issues/new'),
    # whole words: a longer name is another one
    ('it', 'Saved; ALBW_RUMBLE overrides it', 'Salvato; vale ALBW_RUMBLE_OFF', 'ALBW_RUMBLE is missing'),
    ('it', 'Saved; ALBW_RUMBLE overrides it', 'Salvato; vale MY_ALBW_RUMBLE', 'ALBW_RUMBLE is missing'),
    ('it', 'Saved; ALBW_RUMBLE overrides it', 'Salvato (vale ALBW_RUMBLE=1).', ''),
    ('it', 'Reload input.cfg', 'Ricarica input.cfg2', 'input.cfg is missing'), ('it', 'Reload input.cfg', 'Ricarica myinput.cfg', 'input.cfg is missing'),
    ('it', 'Reload input.cfg', 'Ricarica input.cfg.bak', 'input.cfg is missing'), ('it', 'Reload input.cfg', 'Ricarica old/input.cfg', 'input.cfg is missing'),
    ('it', 'Reload input.cfg', 'Ricarica «input.cfg».', ''), ('fr', 'Reload input.cfg', "Recharger l'input.cfg...", ''),
    ('de', 'Reload input.cfg', 'input.cfg-Datei neu laden', ''), ('zh', 'Reload input.cfg', '重新加载input.cfg文件', ''),
    ('ar', 'Reload input.cfg', 'إعادة تحميل input.cfg', ''),
    ('it', 'the folder save-sets/, then', 'la cartella save-sets/nuovi, poi', 'save-sets/ is missing'),
    ('it', 'the folder save-sets/, then', 'la cartella my-save-sets/, poi', 'save-sets/ is missing'),
    ('zh', 'the folder save-sets/, then', '复制到save-sets/文件夹', ''),
    ('pt', 'copy them to the portuguese folder', 'copie para a pasta portugueses', 'portuguese is missing'),
    ('it', 'See README', 'Vedi README2', 'README is missing'), ('it', 'See README', 'Vedi README.', ''),
    # the name alone, not a path that goes on from it or another file beside it
    *(('it', 'Reload input.cfg', f'Ricarica {x}', 'input.cfg is missing') for x in (
        'input.cfg~', 'input.cfg/../x', 'input.cfg/', 'input.cfg./x', 'input.cfg..x', 'input.cfg\\x', 'input.cfg-old', 'input.cfg#1',
        'input.cfg.~1~', '../input.cfg', '~input.cfg', 'C:\\input.cfg', '#input.cfg#', '$input.cfg', 'input.cfg%',
        'C:input.cfg', 'input.cfg:x', 'input.cfg?x', 'input.cfg(1)')),
    *(('it', 'the folder save-sets/, then', f'la cartella {x}, poi', 'save-sets/ is missing') for x in (
        'save-sets/../y', 'save-sets/..', 'save-sets//y', 'save-sets/~', '../save-sets/', 'save-sets/.hidden', 'save-sets/-x')),
    ('it', 'Saved; ALBW_RUMBLE overrides it', 'Salvato; vale $ALBW_RUMBLE~', 'ALBW_RUMBLE is missing'),
    *(('it', 'Reload input.cfg', x, '') for x in (
        'Ricarica input.cfg.', 'Ricarica input.cfg...', 'Ricarica (input.cfg).', 'Ricarica "input.cfg"?', 'input.cfg: ricarica', 'input.cfg, poi',
        'Ricarica input.cfg…', 'Ricarica “input.cfg”; poi')),
    ('de', 'Reload input.cfg', '„input.cfg“ und die input.cfg-Änderung', ''), ('de', 'Reload input.cfg', 'die input.cfg-Datei.', ''),
    *(('de', 'Reload input.cfg', f'{x} neu laden', 'input.cfg is missing') for x in (
        'input.cfg-Backup.bak', 'input.cfg-Datei2', 'input.cfg-Backup~', 'input.cfg-Backup/x', 'input.cfg-Backup_x', 'input.cfg-B', 'input.cfg-datei')),
    *(('de', 'Reload input.cfg', x, '') for x in ('„input.cfg-Datei“ laden', 'input.cfg-Datei...', 'Datei laden (input.cfg-Datei)')),
    ('it', 'Reload input.cfg', 'Ricarica input.cfg-Datei', 'input.cfg is missing'), ('fr', 'Reload input.cfg', 'input.cfg-Datei', 'input.cfg is missing'),
    ('de', 'the folder save-sets/, then', 'der save-sets/-Ordner', ''), ('de', 'Press F6 now', 'F6-Taste, Umschalt+F6/F8', ''),
    ('zh', 'Reload input.cfg', '请重新加载“input.cfg”。', ''), ('zh', 'Reload input.cfg', '重新加载（input.cfg），然后', ''),
    ('ar', 'Reload input.cfg', 'إعادة تحميل الملف input.cfg؟', ''), ('ar', 'Reload input.cfg', 'لـinput.cfg، ثم', ''),
    # as often as in English
    ('it', 'Press {A} or Enter', 'Premi {A} o Invio', ''), ('it', 'Press {A} or Enter', 'Premi {A} o {A}', '2 x {A}'),
    ('it', 'Press Enter', 'Premi {A} o Invio', '1 x {A}'),
]

NBSP = [   # (language, printf format, typed, drawn; ~ stands for the no-break space)
    ('fr', 1, '%d %%', '%d~%%'), ('fr', 1, 'Slot %d %s', 'Slot %d %s'), ('fr', 0, '100 % sûr', '100~% sûr'),
    ('fr', 1, '%s : « %s » !', '%s~: «~%s~»~!'), ('fr', 0, 'A   |   B', 'A   |   B'), ('de', 1, 'Zoom %d %% : ja', 'Zoom %d~%% : ja'),
    ('es', 0, 'de 50 % a 150 %', 'de 50~% a 150~%'), ('it', 0, '50 % : sì', '50 % : sì'), ('de', 1, '%%s %%', '%%s~%%'),
]


def files(root):
    return {p: open(p, 'rb').read() for d, _, names in os.walk(root) for p in (os.path.join(d, n) for n in names)}


@contextlib.contextmanager
def full_disk(nth):
    """the nth file opened for writing takes a part of what it is given"""
    seen = []

    def opened(path, mode='r', *a, **k):
        f = open(path, mode, *a, **k)
        if mode[0] != 'r':
            seen.append(path)
            if len(seen) == nth:
                whole = f.write

                def write(data):
                    whole(data[:len(data) // 2])
                    raise OSError(errno.ENOSPC, 'No space left on device')
                f.write = write
        return f
    g.open = opened
    try:
        yield
    finally:
        del g.open


@contextlib.contextmanager
def refused(name):
    """os.<name> fails"""
    def fail(*a, **k):
        raise PermissionError(errno.EACCES, 'Permission denied')
    with patched(os, name, fail):
        yield


@contextlib.contextmanager
def patched(where, name, new):
    old = getattr(where, name)
    setattr(where, name, new)
    try:
        yield
    finally:
        setattr(where, name, old)


@contextlib.contextmanager
def held(root):
    """another program has it.po open: it cannot be replaced"""
    if os.name == 'nt':
        with open(os.path.join(root, IT), 'rb'):
            yield
        return
    replace = os.replace

    def fail(a, b):
        if b.endswith('it.po'):
            raise PermissionError(errno.EACCES, 'Permission denied')
        replace(a, b)
    with patched(os, 'replace', fail):
        yield


@contextlib.contextmanager
def read_only(root):
    path = os.path.join(root, IT)
    os.chmod(path, stat.S_IREAD)
    try:
        yield
    finally:
        os.chmod(path, stat.S_IREAD | stat.S_IWRITE)


@contextlib.contextmanager
def small_files():
    import resource
    old = resource.getrlimit(resource.RLIMIT_FSIZE)
    resource.setrlimit(resource.RLIMIT_FSIZE, (1000, old[1]))
    try:
        yield
    finally:
        resource.setrlimit(resource.RLIMIT_FSIZE, old)


FAILURES = [('a full disk', lambda root: full_disk(1)), ('a disk full at the second file', lambda root: full_disk(2)),
            ('a disk full at the header', lambda root: full_disk(3)), ('a disk that keeps nothing', lambda root: refused('fsync')),
            ('files that cannot be replaced', lambda root: refused('replace')), ('a second file that cannot be replaced', held)]
if os.name == 'posix':
    FAILURES.append(('a limit on file sizes', lambda root: small_files()))
if os.name == 'nt' or os.geteuid():   # root writes them
    FAILURES.append(('a read-only file', read_only))


def random_po(rnd, texts):
    """a French .po file: every translation and note a word of its own (T1z, N2z), then up to two lines damaged"""
    count, out = [0], [HEAD]

    def word(kind):
        count[0] += 1
        return f'{kind}{count[0]}z'
    entries = [(t, rnd.random() < .1) for t in texts if rnd.random() < .9] + [(rnd.choice(texts), rnd.random() < .5)] * (rnd.random() < .3)
    for t, old in entries:
        en = rnd.choice((t.en, t.en, t.en, t.en, word('T')))
        s = rnd.choice(('', word('T'), ' '.join([word('T'), *g.conversions(en), *g.kept_words(en)]) + rnd.choice((' : ça !', ' "x" \\', ''))))
        q = [f'{k} {g.po_string(v)}' for k, v in (('msgctxt', t.ctx), ('msgid', en), ('msgstr', s)) if v or k == 'msgstr']
        out += [f'# {word("N")}\n'] * (rnd.random() < .3) + ['#, fuzzy\n'] * (rnd.random() < .15)
        out.append('\n'.join('#~ ' * old + x for x in q) + '\n' * rnd.choice((1, 2, 2, 2, 2, 3)))
    lines = ''.join(out).split('\n')
    for _ in range(rnd.choice((0, 0, 1, 2))):
        i, j = rnd.randrange(len(lines)), rnd.randrange(len(lines))
        what = rnd.randrange(7)
        if what == 0:
            del lines[i]
        elif what == 1:
            lines.insert(i, rnd.choice(('=======', '#, fuzzy', '# N901z', '"T902z"', 'msgstr "T903z"', 'msgid "Off"', 'msgid ""', '#~', '')))
        elif what == 2:
            lines[i:i] = lines[j:j + 4]
        elif what == 3:
            lines[i], lines[j] = lines[j], lines[i]
        elif what == 4:
            k = rnd.randrange(len(lines[i]) + 1)
            lines[i] = lines[i][:k] + rnd.choice('"\\#~ \t\r\x0b\u00a0%') + lines[i][k:]
        elif what == 5:
            lines[i] = '#~ ' + lines[i]
        else:
            del lines[i:]
            lines = lines or ['']
    return rnd.choice(('\n',) * 8 + ('\r\n', '\r')).join(lines)


def random_po_files(rnd, count):
    """whatever is in a .po file, and whatever changes in the code: a run that refuses changes nothing; one that writes keeps
    every word; a second one changes nothing; the header holds what check accepts, and nothing that is marked"""
    words, wrote = re.compile(r'[TN]\d+z'), 0
    code_edits = [('"Off"', '"Of f"'), ('"Slot %d"', '"Slot no. %d"'), ('N_(TAB, "File"), N_(TAB, "Display")', 'N_(TAB, "Display"), N_(TAB, "File")')]
    with tree() as root, patched(os, 'fsync', lambda fd: None):
        src, texts = read(root, C), list(g.read_code(root)[0].values())
        for n in range(count):
            po, name = random_po(rnd, texts), f'random .po file {n}'
            for path, s in ((FR, po), (C, src.replace(*rnd.choice(code_edits)) if rnd.random() < .5 else src)):
                with open(os.path.join(root, path), 'w', encoding='utf-8', newline='') as f:
                    f.write(s)
            before = files(root)
            rc, out = run(root, 'update')
            after = files(root)
            if 'nothing written' in out:
                expect(f'{name}: refused, but changed', after == before, po)
                continue
            wrote += 1
            new, head = read(root, FR), read(root, g.HEADER)
            expect(f'{name}: words lost', set(words.findall(po)) <= set(words.findall(new)), (set(words.findall(po)) - set(words.findall(new)), po))
            expect(f'{name}: a second update', run(root, 'update')[0] == rc and files(root) == after, po)
            rc, out = run(root, 'check')
            expect(f'{name}: check after update', 'run update' not in out, out)
            now = g.read_code(root)[0]
            good = {w for e in g.read_po('fr', new.encode()).entries for w in words.findall(e['msgstr'])
                    if 'fuzzy' not in e['flags'] and not g.check_translation('fr', now[e['key']], e['msgstr'])}
            expect(f'{name}: the header', set(words.findall(head)) == good, (set(words.findall(head)) ^ good, po))
    expect('random .po files: both kinds', count / 4 < wrote < count, wrote)


def random_formats(rnd, count):
    """a text that is no proven format, somewhere in a printf call: check names it, whatever stands around it"""
    plain = ['what', 'TR(PILL, "Off")', 'TRV(UI_NE_TITLE)', 'note[0]', 'g_s.title', 'sample_state(on)', 'sent[0]', 'UI_NE_LEGEND', 'TRFV(what)', '*sent']
    good = ['"%d"', 'TRF(VALUE, "Slot %d")', 'TRFV(sent[0])', 'TRFV(UI_NE_LEGEND)']
    inside = ['{0}', '({0})', 'on ? {0} : {1}', 'on ? {1} : {0}', 'on ? {1} : on > 1 ? {0} : {1}', '(on, {0})', '(const char *){0}', '{0} + 0', '&{0}[0]',
              '{0} ?: {1}', f'\n{A} {{0}}\n#else\n {{1}}\n#endif\n', f'\n{A} {{1}}\n#else\n {{0}}\n#endif\n', 'ID({0})', '/* , */ {0}']
    calls = ['ui_fmt(g_s.name, 9, {}, on);', 'menu_set_note({}, on);', 'snprintf(g_s.name, 9, {}, on);', 'in_err_add({});', 'LOG({}, on);',
             'fprintf(stderr, {}, on);', 'QOL_PUT({});', 'sprintf(g_s.name, {});', '(menu_set_note)({});', 'asprintf(&z, {});', 'ui_fmt\n(g_s.name, 9,\n{});']
    around = ['{}', 'if (on) {}', 'if (!on) {{ on = 1; }} else {}', 'do {} while (0);', 'switch (on) {{ case 0: {} }}', '{{ int q = 1; {} }}', 'out: {}', 'UNLIKELY {}',
              '(void){}', '#define M(x) x = 1;\n    {}', '#define M {}\n    M', f'{A}    {{}}\n#endif', f'{A}    on = 1;\n#else\n    {{}}\n#endif',
              f'{A}    if (on) {{{{\n#else\n    if (!on) {{{{\n#endif\n    {{}} }}}}']
    with tree() as root:
        src = read(root, C)
        for n in range(count):
            value = rnd.choice(inside).format(rnd.choice(plain), rnd.choice(good))
            if rnd.random() < .3:
                value = rnd.choice(inside[:5]).format(value, rnd.choice(good))
            line = '    ' + rnd.choice(around).format(rnd.choice(calls).format(value))
            with open(os.path.join(root, C), 'w', encoding='utf-8', newline='') as f:
                f.write(src.replace(WHAT, line))
            expect(f'random format {n}', g.read_code(root)[1], line)


def main():
    rnd = random.Random(193)
    random_po_files(rnd, 100)
    random_formats(rnd, 200)
    rc, out = run(FIXTURE, 'check')
    expect('the fixture passes', rc == 0, out)
    for name, want, edits in BAD:
        with tree(*edits) as root:
            rc, out = run(root, 'check')
            expect(name, rc == 1 and want in out, f'exit {rc}, wanted "{want}" in:\n{out}')
            expect(f'{name}: an example without a slot', not re.search(r'\b(TRF?|N_|NF_)\("', out), out)
    for lang_, en, s, want in RULES:
        t = g.Text('', en)
        got = g.check_translation(lang_, t, s)
        expect(f'{lang_} "{s}"', want in '; '.join(got) if want else not got, got)
    for lang_, fmt, typed, drawn in NBSP:
        got = g.add_nbsp(lang_, typed, fmt).replace('\u00a0', '~')
        expect(f'no-break spaces {lang_} "{typed}"', got == drawn, got)
        for c in '\u00a0\u202f':   # an editor typed them itself
            got = g.read_po(lang_, f'msgid "{"x %%" if fmt else "x 1%"}"\nmsgstr "{drawn.replace("~", c)}"\n'.encode()).entries[0]['msgstr']
            expect(f'no-break spaces {lang_} "{drawn}" in the file', got == typed, ascii(got))
    for lang_, en, s in (('de', 'Slot %d', 'Platz\u00a0%d'), ('it', '50%', '50\u00a0%'), ('de', 'Off', 'Aus\u00a0: x'),
                         ('de', 'Slot %02d', 'Platz\u00a0%02d'), ('de', 'Log (%zu KB)', 'Log\u00a0%zu'), ('de', '%-5.1f', 'x\u00a0%-5.1f')):
        got = g.read_po(lang_, f'msgid "{en}"\nmsgstr "{s}"\n'.encode()).entries[0]['msgstr']
        expect(f'no-break space {lang_} "{s}" elsewhere', got == s, ascii(got))
    got = g.read_po('de', '#, c-format\nmsgid "% i"\nmsgstr "x\u00a0% i"\n'.encode()).entries[0]['msgstr']   # the file's own mark counts
    expect('no-break space before a conversion the mark names', got == 'x\u00a0% i', ascii(got))
    for c in ('%d', '%02d', '%u', '%zu', '%hhu', '%jd', '%td', '%E', '%G'):   # a retired text has no mark
        got = g.read_po('de', f'#~ msgid "a {c}"\n#~ msgstr "x\u00a0{c}"\n'.encode()).old[0]['msgstr']
        expect(f'no-break space before {c} in a retired text', got == f'x\u00a0{c}', ascii(got))
    # a toast's own function: the name is compared, and translated as a plain text
    with tree(*code('static void sample_actions(', TOASTS.format('ui_fmt(g_legend, sizeof g_legend, "%s", TRV(name));'))) as root:
        rc, out = run(root, 'check')
        expect('the toast\'s own function', rc == 0, out)

    # no .po files: English only, and an empty table
    with tree() as root:
        shutil.rmtree(os.path.join(root, 'translations'))
        run(root, 'header')
        g.NEEDED = ()
        rc, out = run(root, 'check')
        g.NEEDED = ('fr', 'it')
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
        s = read(root, FR)
        expect('update: the text is back, for a look', '#, fuzzy, c-format\nmsgid "Slot %d"\nmsgstr "Emplacement %d"\n' in s and
               s.count('Emplacement') == 1, s)
        expect('... and not in the header before that', 'Emplacement' not in read(root, g.HEADER))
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
    # an empty text whose translation is a retired one: it needs a look, whatever mark stood where
    for name, new, more in (('', '', ''), (', the empty one marked', '#, fuzzy\n', ''), (', the retired one marked', '', '#, fuzzy\n'),
                            (', both marked', '#, no-wrap\n', '#, fuzzy\n')):
        with tree((FR, OFF, new + OFF.replace('Non', '')), (FR, None, more + '#~ msgid "Off"\n#~ msgstr "Non"\n')) as root:
            for _ in range(2):
                rc, out = run(root, 'update')
                s = read(root, FR)
                expect('update with a retired copy' + name, re.search(r'\n#, (no-wrap, )?fuzzy\n' + OFF, s) and '#~' not in s, out + s)
                expect('... not in the header' + name, '"Non\\0"' not in read(root, g.HEADER))
    for name, one, two in (('the empty one marked', '#, fuzzy\n' + OFF.replace('Non', ''), OFF), ('the other one marked', OFF, '#, fuzzy\n' + OFF)):
        with tree((FR, OFF, one), (FR, None, two)) as root:
            run(root, 'header')
            expect(f'header with a text twice, {name}', '"Non\\0"' not in read(root, g.HEADER))
            run(root, 'update')
            expect(f'update with a text twice, {name}', '\n#, fuzzy\n' + OFF in read(root, FR), read(root, FR))
    # what cannot be read whole, or would lose one of two translations: check says why, nothing is written
    for name, want, old, text in [(name, want, OFF, text) for name, want, text in BROKEN] + OTHER_HEADS:
        with tree((FR, old, text), (C, 'N_(TAB, "File")', 'N_(TAB, "Game")')) as root:
            before = read(root, FR), read(root, IT), read(root, g.HEADER)
            for cmd in ('check', 'update', 'header'):
                rc, out = run(root, cmd)
                expect(f'{cmd} with {name}', rc == 1 and want in out, f'exit {rc}, wanted "{want}" in:\n{out}')
                expect(f'{cmd} with {name} writes nothing', (read(root, FR), read(root, IT), read(root, g.HEADER)) == before)
    with tree((FR, None, '\n# à revoir\n')) as root:
        before = read(root, FR)
        for cmd in ('check', 'update'):
            rc, out = run(root, cmd)
            expect(f'{cmd} with a comment at the end', rc == 1 and 'comment with no text after it' in out and read(root, FR) == before, out)
    # a retired copy that says the same: its comment stays
    with tree((FR, None, '# demandé en #193\n#~ msgid "Off"\n#~ msgstr "Non"\n')) as root:
        rc, out = run(root, 'update')
        s = read(root, FR)
        expect('update keeps the comment of a retired copy', rc == 0 and '# demandé en #193\n#. value' in s and '#~' not in s, out + s)
    # a text that leaves the code before it is translated: the translator's comment stays, and comes back with it
    with tree(*renamed, (FR, '#, c-format\nmsgid "Slot %d"\nmsgstr "Emplacement %d"', '# que veut dire Slot ?\n#, c-format\nmsgid "Slot %d"\nmsgstr ""')) as root:
        run(root, 'update')
        run(root, 'update')
        s = read(root, FR)
        expect('update keeps the comment of an untranslated text', '# que veut dire Slot ?\n#~ msgid "Slot %d"\n#~ msgstr ""\n' in s, s)
        src = read(root, C).replace('Slot no. %d', 'Slot %d')
        with open(os.path.join(root, C), 'w', encoding='utf-8', newline='\n') as f:
            f.write(src)
        run(root, 'update')
        s = read(root, FR)
        expect('... and gives it back', '# que veut dire Slot ?\n#. value\n' in s and s.count('que veut') == 1, s)
    # a blank line between a comment and its text
    with tree((FR, '#. value, pill, badge, toast\n', '# à revoir\n\n#. value, pill, badge, toast\n')) as root:
        rc, out = run(root, 'update')
        expect('update keeps a comment above a blank line', rc == 0 and '# à revoir\n#. value, pill, badge, toast\n' in read(root, FR), out + read(root, FR))
    # gettext 1.0 writes "#=" for some marks; every mark goes back as "#,"
    with tree((FR, HEAD, '#= fuzzy\n' + HEAD), (FR, OFF, '#= fuzzy, no-wrap\n' + OFF)) as root:
        run(root, 'update')
        s = read(root, FR)
        expect('update reads "#=" as marks', s.startswith('#, fuzzy\n' + HEAD) and '\n#, fuzzy, no-wrap\n' + OFF in s and '#=' not in s and '# =' not in s, s)
        expect('... not in the header', '"Non\\0"' not in read(root, g.HEADER))
    # msgmerge's and Poedit's "previous text" lines are no text of ours
    with tree((FR, OFF, '#| msgid "Of"\n' + OFF), (FR, None, '\n#~| msgid "Old"\n#~ msgid "Older"\n#~ msgstr "Ancien"\n')) as root:
        rc, out = run(root, 'update')
        expect('update with previous texts', rc == 0 and '#~ msgstr "Ancien"' in read(root, FR), out)
    # a mark in the wrong place: the texts read may not be all
    with tree(*code(WHAT, '    g_s.err = N_(PILL, "Slow");')) as root:
        for cmd in ('update', 'header'):
            rc, out = run(root, cmd)
            expect(f'{cmd} with a fault in the code', rc == 1 and 'nothing written' in out and read(root, FR) == read(FIXTURE, FR), out)
    # a write that fails: every file stays as it was, and nothing else is left
    for name, patch in FAILURES:
        with tree((C, 'N_(TAB, "File")', 'N_(TAB, "Game")')) as root:
            before = files(root)
            with patch(root):
                try:
                    rc, out = run(root, 'update')
                except OSError as e:
                    rc, out = -1, repr(e)
            expect(f'update with {name}', rc == 1 and 'cannot write' in out, f'exit {rc}: {out}')
            expect(f'update with {name} leaves the files alone', files(root) == before, [k for k, v in files(root).items() if before.get(k) != v])
            rc, out = run(root, 'update')
            expect(f'update after {name}', rc == 0 and 'msgid "Game"' in read(root, IT), out)
    # an editor saves a .po file while the script runs, at the last moment before the files are replaced: its text stays
    for cmd in ('update', 'header'):
        with tree((C, 'N_(TAB, "File")', 'N_(TAB, "Game")')) as root:
            fr_path, replace = os.path.realpath(os.path.join(root, FR)), os.replace

            def saved(a, b):
                if a == b and b.endswith('menu_lang_data.h'):
                    with open(fr_path, 'ab') as f:
                        f.write('\n#~ msgid "Older"\n#~ msgstr "Ancien"\n'.encode())
                replace(a, b)
            before = files(root)
            with patched(os, 'replace', saved):
                rc, out = run(root, cmd)
            now = files(root)
            expect(f'{cmd} while an editor saves', rc == 1 and 'fr.po' in out and 'run update again' in out and 'written' not in out, f'exit {rc}: {out}')
            expect(f'{cmd} while an editor saves: its text stays', '"Ancien"' in read(root, FR), read(root, FR))
            expect(f'{cmd} while an editor saves: nothing else changes', [k for k in {**before, **now} if before.get(k) != now.get(k)] == [
                k for k in before if k.endswith('fr.po')])
            rc, out = run(root, 'update')
            expect(f'update after {cmd}', rc == 0 and '"Ancien"' in read(root, FR) and 'msgid "Game"' in read(root, FR), out)
    # what was written is read again before anything is replaced: a fault of the script itself loses nothing
    for name, broken in (('a lost note', lambda s: s.replace('# à revoir\n', '')), ('a lost translation', lambda s: s.replace('"Non"', '""')),
                         ('a line it cannot read', lambda s: s + 'x\n')):
        with tree((FR, OFF, '# à revoir\n' + OFF)) as root, patched(g, 'write_po', lambda *a, f=g.write_po, b=broken: b(f(*a))):
            before = files(root)
            rc, out = run(root, 'update')
            expect(f'update that would write {name}', rc == 1 and 'fault of this script' in out and files(root) == before, out)
    # a translation typed into the English text's field: the entry is unknown and empty, but not worthless
    for name, new, kept in (('in its place', 'msgid "Non"\nmsgstr ""\n', 'Non'), ('under it', 'msgid "Off"\n"Non"\nmsgstr ""\n', 'OffNon')):
        with tree((FR, OFF, new)) as root:
            for _ in range(2):
                rc, out = run(root, 'update')
                expect(f'update keeps a translation typed {name}', f'#~ msgid "{kept}"\n#~ msgstr ""\n' in read(root, FR), read(root, FR))
    # the marks of the header, as msginit writes them
    with tree((FR, HEAD, '#, fuzzy\n' + HEAD)) as root:
        before = read(root, FR)
        rc, out = run(root, 'update')
        expect('update keeps the header\'s mark', rc == 0 and read(root, FR) == before, out + read(root, FR)[:200])
    # Weblate types the no-break spaces of French itself; one anywhere else stays a fault (BAD)
    with tree((FR, 'Impossible de sauvegarder : %s', 'Impossible de sauvegarder\u00a0: %s'),
              (FR, 'Perdu avec « Reset » : êtes-vous sûr ?', 'Perdu avec «\u00a0Reset\u202f»\u00a0: êtes-vous sûr\u202f?')) as root:
        rc, out = run(root, 'check')
        expect('check with Weblate\'s no-break spaces', rc == 0, out)
        rc, out = run(root, 'update')
        expect('update with Weblate\'s no-break spaces', rc == 0 and read(root, FR) == read(FIXTURE, FR) and
               read(root, g.HEADER) == read(FIXTURE, g.HEADER), out)
    with tree(*fr('Zoom %d %% enregistré', 'Zoom %d\u202f%% enregistré')) as root:
        rc, out = run(root, 'check')
        expect('check with a no-break space before a percent sign', rc == 0, out)
    with tree(*renamed, *fr('Emplacement %d', 'Emplacement\u00a0%d')) as root:   # a wrong one stays as it is, also in a retired text
        for _ in range(2):
            rc, out = run(root, 'update')
            expect('update keeps a wrong no-break space', rc == 0 and '#~ msgstr "Emplacement\u00a0%d"' in read(root, FR), out)
    for name, want, old, new in INVALID:
        with tree(*fr(old, new)) as root:
            for cmd in ('update', 'header'):
                rc, out = run(root, cmd)
                expect(f'{cmd} with {name}', rc == 1 and want in out and 'fr.po:' in out and 'left out' in out, f'exit {rc}: {out}')
                h = read(root, g.HEADER)
                expect(f'{cmd} with {name}: not in the header', g.c_literal(new.replace('\\n', '\n')) + '\\0' not in h and '"Jeu\\0"' in h, h)
            left = [e['msgstr'] for e in g.read_po('fr', read(root, FR).encode()).entries]
            expect(f'update with {name}: the translation stays in the file', new.replace('\\n', '\n') in left, left)
    # what update puts right by itself
    for name, edits in (('a country in the header', [(FR, 'Language: fr', 'Language: fr_FR')]),
                        ('two countries in the header', [(FR, 'Language: fr\\n', 'Language: fr_FR\\n"\n"language: fr-CA\\n')]),
                        ('an indented language in the header', [(FR, 'Language: fr', ' Language: fr')]),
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
        with open(os.path.join(root, FR), 'w', encoding='utf-8', newline='') as f:   # one long "#. " line, for who knows only LF
            f.write(crlf[crlf.index('#. name'):].replace('\r\n', '\r'))
        rc, out = run(root, 'update')
        expect('update puts right: CR alone', rc == 0 and read(root, FR) == read(FIXTURE, FR), out + read(root, FR)[:300])
    with tree((FR, HEAD, 'msgid ""\nmsgstr ""\n')) as root:   # a file whose header is not filled in: a new one
        src = read(root, FR)
        with open(os.path.join(root, FR), 'w', encoding='utf-8', newline='') as f:
            f.write(src[src.index('#. name'):])
        rc, out = run(root, 'update')
        expect('update of a file without a header', rc == 0 and read(root, FR) == read(FIXTURE, FR), out)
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
    # every function that draws or measures a text is on the list of those whose texts are checked
    own = {'ui_utf8_next', 'ui_utf8_next_n', 'ui_name', 'ui_build_date'}   # one sign; what a name is wrapped in; the compiler's __DATE__
    found = set()
    for path in ('ui_draw.c', 'ui_layout.h'):
        src = re.sub(r'/\*.*?\*/', '', read(os.path.join(HERE, '..', '..'), 'native/platform/' + path), flags=re.S)
        found |= {name for name, args in re.findall(r'^\w[\w *]*?\b(\w+)\(([^;{}()]*)\)(?:\s*\{|;)', src, re.M) if 'const char' in args}
    expect('the helpers of the picker', {'ui_text_from_left', 'ui_draw_lang_picker', 'ui_text', 'ui_text_width'} <= found, found)
    expect('helpers whose texts are not checked', found - own <= set(g.SINKS), sorted(found - own - set(g.SINKS)))
    expect('chars without a file', g.chars(FIXTURE, 'zh') == '')
    # every language of the menu has its file
    expect('the languages', len(LANGUAGES) == 7 and LANGUAGES == g.LANGS, LANGUAGES)
    g.NEEDED = ('fr', 'it', 'zh')
    rc, out = run(FIXTURE, 'check')
    expect('a missing file', rc == 1 and 'translations/menu/zh.po: missing' in out, out)
    g.NEEDED = ('fr', 'it')
    # the texts with their examples, twice where they name a button
    with tree(*code('e.g. "Cross"', 'e.g. "A"')) as root:
        rc, out = run(root, 'fit-list', 'fr')
    lines = [line.split('\t') for line in out.splitlines()]
    expect('fit-list', rc == 0 and len(lines) == len(g.read_code(FIXTURE)[0]) + 1 and all(len(x) == 4 for x in lines), out)
    for want in (['note', 'Cannot save: %s', 'Cannot save: disk full', 'Impossible de sauvegarder\u00a0: disk full'],
                 ['name', 'Right/%s add', 'Right/Cross add', 'Droite/Cross ajouter'],
                 ['note', 'Zoom %d%% saved', 'Zoom 150% saved', 'Zoom 150\u00a0% enregistré']):
        expect('fit-list', want in lines, [x for x in lines if x[1] == want[1]])
    expect('numbers and examples', g.filled('%d%% of %d, %s and %s', ['a', 'b']) == '150% of 10, a and b')
    # #if where it may stand: around statements, whole functions and entries, after a label or an if ( ), in the ( ) of an if
    with tree(*code(WHAT, f'''    switch (on) {{
    case 1:
{A}        ui_fmt(g_legend, sizeof g_legend, "%d", on);
#elif defined ALBW_X
        ui_fmt(g_legend, sizeof g_legend, TRF(VALUE, "Slot %d"), on);
#else
        if (on) {{ ui_text(0, 0, 0, 0, what); }}
#endif
    }}
    if (on < 9 && (on || (on > 2
#ifdef ALBW_X
        && on > 3
#endif
        )))
#ifndef ALBW_X
        ui_text(0, 0, 0, 0, what); else
#endif
        on = 1;'''), *code('N_(TAB, "File"), N_(TAB, "Display")', f'N_(TAB, "File"),\n{A}    N_(TAB, "Display"),\n#else\n    N_(TAB, "Display")  ,\n#endif\n')) as root:
        rc, out = run(root, 'check')
        expect('#if around whole statements and entries', rc == 0, out)
    # C joins a line that ends in a backslash with the next one
    with tree((C, 'TR(LABEL, "Save state (F6)")', 'TR(LABEL, "Save \\\nstate (F6)")')) as root:
        rc, out = run(root, 'check')
        expect('a string over two lines', rc == 0, out)

    if failures:
        print(f'gen_menu_lang_test: {failures} failed', file=sys.stderr)
        return 1
    print(f'gen_menu_lang_test: ok ({len(BAD) + len(BROKEN)} faults, {len(RULES)} language rules, {len(NBSP)} no-break spaces, 300 random ones)')
    return 0


if __name__ == '__main__':
    sys.exit(main())

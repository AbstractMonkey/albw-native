#!/usr/bin/env python3
"""The menu's translations (docs/specs/SPEC-menu-language.md 6): the texts marked in native/platform/ with the macros
of menu_lang.h, translations/menu/<language>.po (what a translator edits) and native/platform/menu_lang_data.h (made
of both, committed).

    gen_menu_lang.py extract    list the marked texts: slots, text, comments, places
    gen_menu_lang.py update     bring the .po files up to date with the code, then write the header; an empty .po
                                file (a new language) is filled with every text
    gen_menu_lang.py header     write the header only. update and header exit 1 when a translation breaks a rule (it is left
                                out of the header); when the code breaks one, or a .po file cannot be read whole, they
                                write nothing
    gen_menu_lang.py check      every rule below; exit 1 with place, reason and text
    gen_menu_lang.py fit-list fr   every text with its examples filled in, in English and in one language, for
                                native/platform/test/menu_fit_test.c
    gen_menu_lang.py chars zh   the characters one language's translations use (for gen_menu_font.py)

--root DIR: another tree than this one (tools/tests/gen_menu_lang_test.py)."""
import contextlib
import os
import re
import shutil
import sys
import unicodedata

LANGS = ('fr', 'de', 'it', 'es', 'ar', 'pt', 'zh')
NEEDED = LANGS   # check asks for these files (its test's tree has two)
SRC = 'native/platform'
PO = 'translations/menu'
HEADER = SRC + '/menu_lang_data.h'
SKIP = {'menu_lang.h', 'menu_lang.c', 'menu_lang_data.h', 'menu_font.h', 'menu_font_ar.h', 'menu_font_zh.h'}
SLOTS = ('TAB', 'LABEL', 'VALUE', 'PILL', 'HELP', 'NOTE', 'BUTTON', 'LEGEND', 'PAUSE', 'BADGE', 'TOAST', 'ENTRY', 'CARD',
         'NAME')

# ---------------------------------------------------------------------- what may stay in English (SPEC 6.5)
ALLOWED = {
    'names': ['ALBW Workspace', 'GitHub', 'VSync', 'ABC', 'عربي'],
    'keys and buttons, as input.cfg, SDL and the controller write them': ['A', 'B', 'X', 'Y', 'L', 'R', 'ZL', 'ZR', 'Start', 'Select', 'Xbox',
                                                                          'Nintendo'],
    'numbers and units': ['60 Hz', '120 Hz', '24 h', '%dx (%dp)', '1x (400x240)', '%d Hz'],
    'version of a build without one': ['dev'],
    'the months of the compiler\'s __DATE__ (ui_build_date)': ['JanFebMarAprMayJunJulAugSepOctNovDec'],
    'pace_sub_reason_name: only in the log': ['ok', 'frame rate 60'],
}
ALLOWED_TEXTS = {t for texts in ALLOWED.values() for t in texts}
# ... in one function only: the picker is the same in every language, for who cannot read the menu (SPEC 4.2), and the row that
# opens it has its English name too (4.3); so is the title screen's globe (14.14)
ALLOWED_IN = {('menu_lang_draw', 'Enter'), ('menu_lang_draw', 'Esc'), ('menu_lang_label', '%s (Menu\u00a0language)'),
              ('menu_open_key', 'Esc'), ('menu_open_key', 'L3'), ('menu_open_key', 'Esc / L3')}

# ---------------------------------------------------------------------- where the code shows text
# calls whose string arguments are shown (from this argument on)
SINKS = {'ui_text': 0, 'ui_text_n': 0, 'ui_text_halo': 0, 'ui_text_outlined': 0, 'ui_text_centered_y': 0,
         'ui_text_clipped_left': 0, 'ui_text_in': 0, 'ui_text_sign': 0, 'ui_text_fit': 0, 'ui_text_place': 0, 'ui_text_visual': 0,
         'ui_draw_wrapped_text': 0, 'ui_text_fitted': 0, 'ui_slot_line': 0, 'ui_text_lines': 0, 'ui_legend_fit': 0,
         'ui_text_width': 0, 'ui_text_width_n': 0, 'ui_text_wrap': 0, 'ui_text_wrap_kept': 0, 'ui_osd_toast': 0, 'ui_osd_on_off': 0, 'menu_set_note': 0, 'ui_fmt': 2,
         'ui_text_from_left': 0, 'ui_text_at_right': 0, 'ui_text_drawn': 0, 'ui_text_line': 0, 'ui_text_mode_n': 0, 'ui_text_fit_visual': 0,
         'ui_wrap_visual': 0, 'ui_draw_lang_button': 0, 'ui_draw_lang_picker': 0, 'ui_draw_live_preview': 0, 'ui_header_compute': 0,
         'ui_lang_picker_compute': 0, 'ui_ne_layout_compute_page': 0, 'ui_ne_legend': 0, 'ui_state_note': 0, 'ui_fit_line': 0,
         'ui_warn_lines': 0, 'ui_footer_note': 0, 'ui_value_px': 0, 'ui_row_measure': 0, 'ui_confirm_px': 0, 'ui_detail_compute': 0,
         'ui_title_hint_compute': 0, 'ui_title_globe_compute': 0, 'ui_draw_title_globe': 0}
# their arguments that take the English text, called name in them: the function compares it, and translates it when it shows it
ENGLISH_ARG = {'ui_osd_toast': 0, 'ui_osd_on_off': 0}
# functions that answer with a text of a table of N_(), in English, also for the log: TRV() where it is shown
ENGLISH = {'bind_action_label', 'layout_preset_name', 'pace_sub_reason_name', 'qol_cvd_name'}
# functions, tables and #defines (a name ending in * is a prefix) in which every string is shown
SCOPES = ('menu_lang_draw', 'menu_lang_entry', 'menu_lang_label', 'menu_slot_hint', 'menu_loss_keys', 'ui_draw_lang_button', 'ui_draw_lang_picker', 'ui_lang_name',
          'UI_SEC_NAMES', 'language_names', 'bind_action_label', 'menu_scoped_label', 'menu_upd_install_label',
          'menu_bind_conflict', 'menu_value_name', 'menu_item_modified', 'menu_help', 'menu_describe_row', 'menu_slot_value', 'menu_pad_legend', 'menu_draw',
          'menu_title_hint', 'title_hint_text', 'menu_title_globe', 'ne_draw', 'ui_blit_preview_target', 'ui_draw_live_preview', 'ui_osd_draw',
          'ui_draw_prewarm_card', 'plat_qol_slot_preview', 'pause_help_text', 'qol_cvd_name', 'layout_preset_name', 'NAMES',
          'pace_sub_reason_name', 'update_ui_startup_text', 'update_ui_status_text', 'update_ui_banner_text',
          'update_ui_open_releases', 'ui_state_date', 'ui_percent', 'ui_state_note', 'ui_ne_legend', 'ui_ne_hint_lines', 'UI_NE_*')
# text that a function above may keep in English: file names
FILE_NAME = re.compile(r'[\w.-]+\.(?:bin|cfg|log|txt)$')
# where a table's text is used in English on purpose, outside the log: (function, name of the table or of its function)
RAW_USES = {
    ('plat_layout_title', 'layout_preset_name'): 'the window\'s title (SPEC 6.5)',
}
RAW_CALLS = {'update_ui_match'}   # functions that want the English text: the launchers' messages are recognised by it
# buffers of shown text: written with ui_fmt, never compared
SHOWN = {'lbl', 'val', 'lbls', 'vals', 'def_buf', 'def_txt', 'conf_txt', 'pnote', 'zbuf', 'zval', 'sbuf', 'badge_txt',
         'padleg'}
# calls whose strings are not shown
NOT_SHOWN = {'getenv', 'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'strchr', 'strrchr', 'strcspn', 'fprintf',
             'printf', 'fopen', 'SDL_OpenURL', 'ui_strcasestr', 'ui_build_date'}
COMPARES = {'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'ui_strcasestr', 'memcmp'}
LOGS = {'fprintf', 'printf', 'SDL_Log', 'LOG'}
FORMAT_ARG = {'ui_fmt': 2, 'snprintf': 2, 'menu_set_note': 0, 'fprintf': 1, 'printf': 0, 'vsnprintf': 2, 'dprintf': 1,
              'sprintf': 1, 'vsprintf': 1, 'vfprintf': 1, 'vprintf': 0, 'SDL_Log': 0, 'SDL_SetError': 0,
              'in_err_add': 0, 'perf_note': 0, 'ps_cat': 3,   # these and menu_set_note give their fmt on to vsnprintf,
              'LOG': 0, 'QOL_PUT': 0}   # these their __VA_ARGS__ to fprintf and snprintf

MARKS = {'TR': (0, 0), 'TRF': (0, 1), 'TRC': (1, 0), 'N_': (0, 0), 'NC_': (1, 0), 'NF_': (0, 1)}   # (context, format)
RAW = {'N_', 'NC_', 'NF_'}   # English where they stand (see tables()); TRV() or TRFV() where the text is shown
PLACED = {'TR', 'TRC', 'TRV', 'TRF', 'TRFV'}   # translated where they stand
LOOKUPS = {'TRV': 0, 'TRFV': 1}   # of a text marked elsewhere
KNOWN = {*SINKS, *FORMAT_ARG, *MARKS, *LOOKUPS}   # their arguments are checked, so they stand only as NAME(...)
OTHER_PRINTF = re.compile(r'\w*printf$|SDL_Log\w+$|__android_log_v?print$')
CONV = re.compile(r'%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+)?)?(?:hh|h|ll|l|z|j|t)?[diouxXeEfgGcsp%]')


# ---------------------------------------------------------------------- C
class Tok:
    __slots__ = ('kind', 'val', 'line', 'col', 'notes', 'calls', 'scope', 'define', 'tab', 'ret')

    def __init__(self, kind, val, line, col=0, notes=()):
        self.kind, self.val, self.line, self.col, self.notes = kind, val, line, col, notes
        self.calls, self.scope, self.define, self.tab, self.ret = (), '', '', '', False


TOKEN = re.compile(r"""(?P<comment>/\*.*?\*/|//[^\n]*)|(?P<splice>\\\r?\n)|(?P<nl>\n)|(?P<space>[ \t\r\f\v]+)
    |(?P<str>"(?:[^"\\\n]|\\.)*")|(?P<chr>'(?:[^'\\\n]|\\.)*')|(?P<id>[A-Za-z_]\w*)|(?P<num>\.?\d[\w.]*)|(?P<p>->|.)""",
                   re.S | re.X)
ESC = re.compile(r'\\(?:x([0-9A-Fa-f]+)|([0-7]{1,3})|u([0-9A-Fa-f]{4})|(.))', re.S)
SIMPLE = {'n': '\n', 't': '\t', 'r': '\r', 'a': '\a', 'b': '\b', 'f': '\f', 'v': '\v'}


def c_string(lit):
    """the text of a C string literal (its bytes are UTF-8); a backslash at the end of a line joins it with the next"""
    def rep(m):
        x, o, u, s = m.groups()
        b = bytes([int(x, 16) & 255]) if x else bytes([int(o, 8) & 255]) if o else \
            chr(int(u, 16)).encode() if u else SIMPLE.get(s, s).encode('latin-1')
        return b.decode('latin-1')
    return ESC.sub(rep, re.sub(r'\\\r?\n', '', lit[1:-1]).encode().decode('latin-1')).encode('latin-1').decode('utf-8', 'replace')


def lex(src):
    """-> (tokens, {line: texts} of the TR: comments that end their line, the lines of the #if, #elif, #else and #endif
    whose branches cannot be read one after the other). A TR: comment with code after it on its line is in that token's
    notes. Every branch of an #if is read; #include, #error and the like are not. A #define's body stands between a
    'define' and an 'enddef' token."""
    toks, tr, line, bol, start, skip, define, notes, ifs = [], {}, 1, 0, True, False, False, (), []
    for m in TOKEN.finditer(src):
        k, v, col = m.lastgroup, m.group(), m.start() - bol
        if k == 'comment':
            c = re.match(r'/\*\s*TR:\s*(.*?)\s*\*/$', v, re.S)
            if c:
                note = re.sub(r'\s*\n\s*(?:\*\s*)?', ' ', c.group(1))
                notes += (note,)
        elif k == 'nl':
            if notes:
                tr[line], notes = list(notes), ()
            start, skip = True, False
            if define:
                toks.append(Tok('enddef', '', line))
                define = False
        elif k not in ('space', 'splice') and not skip:
            if start and v == '#':
                cond = re.match(r'#[ \t]*(if|el|endif)', src[m.start():])
                if cond:
                    ifs.append((len(toks), cond.group(1), line))
                word = re.match(r'#[ \t]*define[ \t]+(\w+)', src[m.start():])
                define, skip = word is not None, True
                if word:
                    toks.append(Tok('define', word.group(1), line))
                    skip = False
            else:
                toks.append(Tok(k, v, line, col, notes))
                notes = ()
            start = False
        if '\n' in v:
            line += v.count('\n')
            bol = m.start() + v.rfind('\n') + 1
    if define:
        toks.append(Tok('enddef', '', line))
    return toks, tr, scan(toks, ifs)


NOT_CALLS = {'if', 'while', 'for', 'switch', 'return', 'sizeof'}
BEFORE_IF = {';', '{', '}', ',', ':', ')', 'else'}   # the last token of a statement, a table's entry, a label or an if ( )


def scan(toks, ifs):
    """for each token: the calls it is an argument of ((name, argument number), innermost last), the function,
    file-scope table or #define it belongs to, the variable whose { } initializer it stands in (tab), and whether it stands
    in a return statement (ret). ifs: the #if, #elif, #else and #endif as (number of the next token, word, line); -> the
    lines of those that do not stand between whole statements, functions or entries of a table (or in the ( ) of an if or
    while), and of those whose branch closes other brackets than it opens"""
    stack, kept, scope, define, prev, ret, opened, bad = [], [], '', '', None, False, [], []
    for i, t in enumerate(toks + [None]):
        while ifs and ifs[0][0] == i:
            _, word, line = ifs.pop(0)
            if word == 'if':
                opened.append((line, list(stack)))
            now = opened[-1][1] if opened else [None]
            ends = prev is None or prev.val in BEFORE_IF and not prev.ret or stack and stack[-1][1] == ''
            if not ends or any(b in ('(', '[') and n != '' for b, n, _, _ in stack) or [*map(id, stack)] != [*map(id, now)]:
                bad.append(line)
            if opened:
                stack = list(now)
            if word == 'endif':
                opened = opened[:-1]
        if t is None:
            return bad + [line for line, _ in opened]
        if t.kind == 'define':
            define, kept, stack = t.val, (stack, prev, ret), []
            continue
        if t.kind == 'enddef':
            define, (stack, prev, ret) = '', kept
            continue
        p = t.val if t.kind == 'p' else ''
        if p in (')', ']', '}') and stack:
            stack.pop()
            if p == '}' and not stack and not define:
                scope = ''
        ret = t.val == 'return' or ret and p not in (';', '{', '}')
        t.scope, t.define, t.ret = define or scope, define, ret
        t.calls = tuple((n, a) for b, n, a, _ in stack if b == '(' and n)
        tabs = [v for b, _, _, v in stack if b == '{=']
        t.tab = tabs[0] if tabs else ''
        if p in ('(', '[', '{'):
            if p == '{' and i > 1 and toks[i - 1].kind == 'str' and toks[i - 2].val == 'extern':
                prev = t
                continue
            before = prev.val if p == '(' and prev is not None else ''
            name = before if before and prev.kind == 'id' and before not in NOT_CALLS else None
            if before in ('if', 'while') or before and prev.kind == 'p' and stack and stack[-1][1] == '':
                name = ''   # a condition, or brackets in one
            if p == '{' and not stack and not define:
                scope = owner(toks, i)
            tab = ''
            if p == '{' and prev is not None and (prev.val == '=' or tabs):
                p, tab = '{=', declared(toks, i - 1) if prev.val == '=' else ''
            stack.append([p, name, 0, tab])
        elif p == ',' and stack:
            stack[-1][2] += 1
        elif p == ';' and not stack and not define:
            scope = ''
        prev = t


def declared(toks, i):
    """the variable whose initializer the = at token i starts"""
    i -= 1
    while i > 0 and toks[i].val == ']':
        while i > 0 and toks[i].val != '[':
            i -= 1
        i -= 1
    return toks[i].val


def owner(toks, i):
    """the function or table whose { is token i at file scope ('' for a struct or enum)"""
    a = i
    while a > 0 and not (toks[a - 1].val in (';', '}') or toks[a - 1].kind == 'enddef'):
        a -= 1
    depth, j = 0, a
    while j < i:
        v = toks[j].val
        if v == '__attribute__':   # its ((...))
            j += 1
            d = 0
            while j < i:
                d += (toks[j].val == '(') - (toks[j].val == ')')
                j += 1
                if d == 0:
                    break
            continue
        if depth == 0 and v in ('(', '[', '=') and j > a and toks[j - 1].kind == 'id':
            return toks[j - 1].val
        depth += (v in ('(', '[')) - (v in (')', ']'))
        j += 1
    return ''


def args_of(toks, i):
    """the arguments of the call whose name is token i: lists of tokens"""
    out, depth, j = [[]], 0, i + 1
    while j < len(toks):
        v = toks[j].val if toks[j].kind == 'p' else ''
        depth += (v in ('(', '[', '{')) - (v in (')', ']', '}'))
        if depth == 0:
            return out
        if v == ',' and depth == 1:
            out.append([])
        elif j > i + 1:
            out[-1].append(toks[j])
        j += 1
    return out


def cases(toks):
    """the values an expression can have: itself, or those of a ? b : c"""
    while len(toks) > 1 and toks[0].val == '(' and closing(toks, 0) == len(toks) - 1:
        toks = toks[1:-1]
    depth, first, inner = 0, None, 0
    for i, t in enumerate(toks):
        v = t.val if t.kind == 'p' else ''
        depth += (v in ('(', '[', '{')) - (v in (')', ']', '}'))
        if depth == 0 and v == '?':
            first, inner = i if first is None else first, inner + 1
        elif depth == 0 and v == ':' and first is not None:
            inner -= 1
            if inner == 0:
                return cases(toks[first + 1:i] or toks[:first]) + cases(toks[i + 1:])
    return [toks]


def closing(toks, i):
    """the bracket that closes the one at i"""
    depth = 0
    for j in range(i, len(toks)):
        v = toks[j].val if toks[j].kind == 'p' else ''
        depth += (v in ('(', '[', '{')) - (v in (')', ']', '}'))
        if depth == 0:
            return j
    return len(toks)


def whole_call(toks, opens='('):
    """whether toks is NAME(...), or NAME[...], and nothing else"""
    return len(toks) > 2 and toks[1].val == opens and closing(toks, 1) == len(toks) - 1


def is_format(toks, fn, scope, macros):
    """whether this value is proven to be a printf format for a call of fn: string literals, TRF() or TRFV(); in the log and in
    snprintf also a #define of literals. A function or macro in FORMAT_ARG gives its own on"""
    if toks and toks[0].val in ('TRF', 'TRFV'):
        return whole_call(toks)
    own = {'vsnprintf': 'fmt', 'fprintf': '__VA_ARGS__', 'snprintf': '__VA_ARGS__'}.get(fn) if scope in FORMAT_ARG else None
    macros = macros if fn in LOGS or fn == 'snprintf' else ()
    return bool(toks) and all(t.kind == 'str' or t.val == own or t.val in macros for t in toks)


def literal(toks):
    """the text of adjacent string literals, else None"""
    return ''.join(c_string(t.val) for t in toks) if toks and all(t.kind == 'str' for t in toks) else None


def quote(s):
    return '"' + s.replace('\004', '|').replace('\n', '\\n') + '"'


def conversions(s):
    return CONV.findall(s)


class Text:
    """one key: an English text, with its context if it has one"""
    def __init__(self, ctx, en):
        self.ctx, self.en = ctx, en
        self.slots, self.notes, self.files, self.places, self.kinds = [], [], [], [], set()

    @property
    def key(self):
        return self.ctx + '\004' + self.en if self.ctx else self.en

    @property
    def cformat(self):
        return 1 in self.kinds

    @property
    def examples(self):
        """what each %s stands for: the quoted text after each "e.g." of the comment"""
        for n in self.notes:
            e = re.findall(r'e\.g\. "([^"]*)"', n)
            if e:
                return e
        return []


def add_new(lst, items):
    for x in items:
        if x not in lst:
            lst.append(x)


def read_code(root):
    """-> (texts by key in the order of the code, problems [(place, reason, text)])"""
    texts, bad, files = {}, [], []
    folder = os.path.join(root, SRC)
    for f in sorted(os.listdir(folder)):
        if f.endswith(('.c', '.h')) and f not in SKIP:
            with open(os.path.join(folder, f), encoding='utf-8') as fh:
                toks, tr, ifs = lex(fh.read())
            files.append((f'{SRC}/{f}', toks, tr))
            bad += [(f'{SRC}/{f}:{line}', 'this #if line stands inside a call, an expression or a return, or its branches do not '
                     'close the brackets they open: write the whole statement, function or table entry in each branch', '')
                    for line in ifs]
    names, own, placed, macros = tables(files)
    bad += raw_uses(files, names, own)
    marked = set()   # the string tokens inside a mark
    lost = []        # for the comments that go to no text, or to one too many
    for path, toks, tr in files:
        used = {}    # {line of a comment: the keys of the texts that got it}
        lost.append((path, tr, used))
        for i, t in enumerate(toks):
            here = f'{path}:{t.line}'
            if t.kind != 'id' or t.val not in MARKS or toks[i + 1:i + 2] == [] or toks[i + 1].val != '(':
                bad += [(here, 'this TR: comment reaches no text: put it on the line before the macro, or right before it', n)
                        for n in t.notes]
                continue
            has_ctx, fmt = MARKS[t.val]
            args = args_of(toks, i)
            marked.update(id(x) for a in args for x in a)
            want = 3 if has_ctx else 2
            parts = [literal(a) for a in args[1:]]
            if len(args) != want or None in parts:
                bad.append((here, f'{t.val}() takes a slot and string literals only (one macro for each text)', ''))
                continue
            slot = args[0][0].val if len(args[0]) == 1 else '?'
            en, ctx = parts[-1], parts[0] if has_ctx else ''
            if slot not in SLOTS:
                bad.append((here, f'unknown slot {slot}', en))
            if has_ctx and not ctx:
                bad.append((here, f'an empty context: the menu does not find such a text. Without a context: write '
                            f'TR({slot}, "..."), or N_({slot}, "...") in a table', en))
            e = Text(ctx, en)
            e = texts.setdefault(e.key, e)
            add_new(e.slots, [slot.lower()])
            add_new(e.notes, tr.get(t.line - 1, []) + list(t.notes))
            add_new(e.files, [path])
            e.places.append(here)
            e.kinds.add(fmt)
            add_new(used.setdefault(t.line - 1, []), [e.key])
            if t.val in RAW and id(t) not in placed and (fmt or t.calls[-1:] not in ((x,) for x in ENGLISH_ARG.items())):
                bad.append((here, f'{t.val}() stands only in a "static const char *const NAME[] = {{...}}" of its own kind (NF_, or '
                            'N_ and NC_), as a whole #define, or as a toast\'s name (N_). Elsewhere: '
                            f'TR({slot}, "..."), or TRF({slot}, "...") for a format', en))
    for path, tr, used in lost:
        for line, notes in tr.items():
            keys, at = used.get(line, []), f'{path}:{line + 1}'
            shared = [k for k in keys if len(keys) > 1 and any(x != at for x in texts[k].places)]
            if not keys:
                why = 'this TR: comment reaches no text: put it on the line before the macro, or right before it'
            elif shared:
                why = f'this TR: comment also goes to {", ".join(map(quote, shared))}, used elsewhere too: put it right before ' \
                      'the macro it is for'
            else:
                continue
            bad += [(f'{path}:{line}', why, n) for n in notes]
    drawing = {(p, t.scope) for p, toks, _ in files for i, t in enumerate(toks)
               if t.val in SINKS and t.kind == 'id' and t.scope and toks[i + 1].val == '('}
    called = {t.val for p, toks, _ in files for i, t in enumerate(toks[:-1])   # functions whose answer such a function shows
              if t.kind == 'id' and (p, t.scope) in drawing and toks[i + 1].val == '(' and
              not any(n in NOT_SHOWN for n, _ in t.calls)}
    given = {(p, t.scope, t.val) for p, toks, _ in files for t in toks if t.kind == 'id' and t.ret}   # what a function returns
    for path, toks, _ in files:
        for i, t in enumerate(toks):
            here = f'{path}:{t.line}'
            call = t.kind == 'id' and i + 1 < len(toks) and toks[i + 1].val == '('
            if t.val in PLACED and call:
                name, arg = t.calls[-1] if t.calls else ('', 0)
                if t.val in ('TRF', 'TRFV') and FORMAT_ARG.get(name) != arg:
                    bad.append((here, f'{t.val}() is only for the format argument of ui_fmt or menu_set_note', ''))
                if any(n in LOGS for n, _ in t.calls):
                    bad.append((here, 'a translated text in the log: logs stay in English', ''))
                if any(n in COMPARES for n, _ in t.calls):
                    bad.append((here, 'shown text is compared: it is another text in another language', ''))
            if t.val in KNOWN and t.kind == 'id' and not call and toks[i - 2].val != 'format':   # format(printf, 1, 2)
                bad.append((here, f'{t.val} stands without its ( ): it is only called, by this name, so that its text can be checked', ''))
            if t.kind == 'id' and t.val not in FORMAT_ARG and OTHER_PRINTF.match(t.val):
                bad.append((here, f'{t.val}() is not one of the printf functions whose format is checked: ui_fmt(), snprintf(), fprintf()', ''))
            if t.val in FORMAT_ARG and call and t.scope and toks[i - 2].kind != 'define':   # else a declaration, or its #define
                args = args_of(toks, i)
                n = FORMAT_ARG[t.val] - any(a[0].val == 'PERF_FMT' for a in args[:1] if a)   # a macro for two arguments
                for c in cases(args[n]) if n < len(args) else [[]]:
                    if not is_format(c, t.val, t.scope, macros):
                        bad.append((here, f'{code(c)} as a printf format: write a string literal ("%s", for a plain text), '
                                    'TRF(NOTE, "...") or TRFV(NAME[i]) there', ''))
            if t.val == 'fmt' and t.scope in FORMAT_ARG and not any(n in ('va_start', 'vsnprintf') for n, _ in t.calls):
                bad.append((here, f'fmt only goes on to vsnprintf() in {t.scope}()', ''))
            if t.val == 'snprintf' and call and not t.define:
                dst = args_of(toks, i)[0]
                if dst and (dst[0].val in SHOWN or in_scope(t.scope)):
                    bad.append((here, 'shown text is written with ui_fmt(), which cuts no character in half', ''))
            if t.val in COMPARES and call and any(len(a) == 1 and a[0].val in SHOWN for a in args_of(toks, i)[:2]):
                bad.append((here, 'shown text is compared: it is another text in another language', ''))
            if t.val in ('__DATE__', '__TIME__') and shown(t):
                bad.append((here, f'{t.val} has an English month: ui_build_date()', ''))
        i = 0
        while i < len(toks):
            j = i
            while j < len(toks) and toks[j].kind == 'str':
                j += 1
            if j > i:
                t, s = toks[i], literal(toks[i:j])
                wide = i and toks[i - 1].kind == 'id' and toks[i - 1].val in ('u', 'L', 'U')
                if id(t) not in marked and not wide and s not in ALLOWED_TEXTS and (t.scope, s) not in ALLOWED_IN and \
                        has_words(s) and (
                        shown(t) or not t.calls and not FILE_NAME.match(s) and
                        ((path, t.scope) in drawing or t.scope in called and (t.ret or (path, t.scope, t.tab) in given))):
                    bad.append((f'{path}:{t.line}', 'shown without TR(LABEL, "...") or another macro of menu_lang.h (TRF, TRC, '
                                'N_, NC_, NF_), and not on the list of what stays English', s))
            i = max(j, i + 1)
    for e in texts.values():
        bad += check_text(e)
    return texts, bad


def code(toks):
    return ''.join(t.val for t in toks)


def tables(files):
    """-> ({name: 1 when it stands for printf formats, else 0} of the #defines that are one N_(), NC_() or NF_() and of the
    constant tables of N_() and NC_(), or of NF_(), only; the tokens of those names there and of the marks in them, by id;
    the names that are always a #define of string literals)"""
    names, own, placed, literals, other = {}, set(), set(), set(), set()
    for _, toks, _ in files:
        other |= {t.val for i, t in enumerate(toks[:-1]) if t.kind == 'id' and (   # a variable, or an argument of a function
            toks[i - 1].val in ('*', 'const', 'char') or toks[i + 1].val in ('=', '['))}
        for i, t in enumerate(toks):
            if t.kind == 'define':   # and then the words "define" and its name
                name, items = toks[i + 2], [toks[i + 3:next(j for j in range(i, len(toks)) if toks[j].kind == 'enddef')]]
                (other if literal(items[0]) is None else literals).add(t.val)
            elif t.val == '=' and toks[i - 1].val == ']' and toks[i + 1].val == '{':
                n = next((j for j in range(i, 0, -1) if toks[j].val == '['), 1) - 1
                if [x.val for x in toks[n - 4:n]] != ['const', 'char', '*', 'const']:
                    continue
                name, items = toks[n], [a for a in args_of(toks, i) if a]
            else:
                continue
            marks = [a[0] for a in items if a and a[0].val in RAW and whole_call(a)]
            kinds = {MARKS[m.val][1] for m in marks}
            plain = [a for a in items if literal(a) in ALLOWED_TEXTS or literal(a) == '']   # "A" among the actions
            if len(kinds) == 1 and len(marks) + (0 in kinds and len(plain)) == len(items) and \
                    kinds == {names.setdefault(name.val, *kinds)}:
                own.add(id(name))
                placed.update(map(id, marks))
    return names, own, placed, literals - other


def raw_uses(files, names, own):
    """-> the problems: a name of tables(), or a function of ENGLISH, whose text is not translated where it is used, or that
    stands for something else there too; TRV(), TRFV() and toasts with anything but these"""
    def kind(c):
        """1: a printf format, 0: another text, None: not proven to be an English one"""
        if whole_call(c) and c[0].val in ENGLISH:
            return 0
        return names.get(c[0].val) if len(c) == 1 or whole_call(c, '[') else None

    bad, english = [], 'an entry of a table of N_(), a #define of one, or ' + ', '.join(f'{f}()' for f in sorted(ENGLISH))
    for path, toks, _ in files:
        for i, t in enumerate(toks):
            if t.kind != 'id':
                continue
            at, call, last = f'{path}:{t.line}', toks[i + 1:i + 2] and toks[i + 1].val == '(', t.calls[-1:]
            toast = last and last[0] in ENGLISH_ARG.items()
            if (t.val in names or t.val in ENGLISH and t.scope) and id(t) not in own and toks[i - 1].val not in ('.', '->'):
                want = 'TRFV' if names.get(t.val) else 'TRV'
                if not (last and last[0][0] == want or want == 'TRV' and (toast or t.ret and not last and t.scope in ENGLISH) or
                        'sizeof' in (toks[i - 1].val, toks[i - 2].val) or (t.scope, t.val) in RAW_USES or
                        any(n in LOGS or n in RAW_CALLS for n, _ in t.calls)):
                    bad.append((at, f'{t.val} is shown without {want}(), or stands for something else here: then it needs another '
                                'name', ''))
            if t.val in LOOKUPS and call:
                a = args_of(toks, i)[0]
                if kind(a) != LOOKUPS[t.val] and not (t.val == 'TRV' and t.scope in ENGLISH_ARG and code(a) == 'name'):
                    bad.append((at, f'{t.val}({code(a)}): ' + ('write TRF(VALUE, "..."), or TRFV() of one entry of a table of NF_() or of a '
                                '#define of one' if LOOKUPS[t.val] else f'write TR(LABEL, "..."), or TRV() of {english}'), ''))
            if t.val in ENGLISH_ARG and call and t.scope:
                bad += [(at, f'{t.val}() takes the English text, not {code(c)}: write N_(TOAST, "..."), {english}', '')
                        for c in cases(args_of(toks, i)[ENGLISH_ARG[t.val]])
                        if not (whole_call(c) and c[0].val == 'N_' or kind(c) == 0 or t.scope in ENGLISH_ARG and code(c) == 'name')]
            if t.val == 'name' and t.scope in ENGLISH_ARG and toks[i - 1].val != '->' and \
                    toks[i + 1].val == '=' and toks[i + 2].val not in ('""', '='):
                bad.append((at, f'name is changed in {t.scope}(), which compares the English text', ''))
            if t.val == 'return' and t.scope in ENGLISH:
                end = next((j for j in range(i, len(toks)) if toks[j].val == ';'), len(toks))
                bad += [(at, f'{t.scope}() answers with {code(c)}: only an entry of a table of N_(), or "?"', '')
                        for c in cases(toks[i + 1:end]) if kind(c) != 0 and (literal(c) is None or has_words(literal(c)))]
    return bad


def in_scope(name):
    return bool(name) and any(name == s or s.endswith('*') and name.startswith(s[:-1]) for s in SCOPES)


def sink(t):
    """whether the text is an argument that is shown; None: of no call that says so"""
    for name, arg in reversed(t.calls):
        if name in NOT_SHOWN:
            return False
        if name in SINKS:
            return arg >= SINKS[name]
    return None


def shown(t):
    s = sink(t)
    return in_scope(t.scope) if s is None else s


def has_words(s):
    """letters, or the sign between the names of a list, which is another one in Arabic and Chinese"""
    return any(c.isalpha() for c in CONV.sub('', s)) or s.strip() in (',', ';')


def check_text(e):
    """the rules for an English text by itself"""
    bad, at, slot = [], e.places[0], e.slots[0].upper()
    if not e.en.strip():
        bad.append((at, 'an empty text: write "" without a macro', e.ctx))
    if any(c < ' ' for c in e.ctx + re.sub('[\n\t]', '', e.en)):
        bad.append((at, 'a control character: only \\n and \\t, and none in a context', e.en))
    if '\ufffd' in e.key:
        bad.append((at, 'not UTF-8', e.en))
    if len(e.kinds) > 1 and '%' in e.en:
        bad.append((at, f'both plain text (TR) and a printf format (TRF, {e.places[-1]})', e.en))
    if e.cformat:
        if '%' in CONV.sub('', e.en):
            bad.append((at, 'a % in a printf format that is no conversion: %% for the sign', e.en))
        n = sum(c.endswith('s') for c in conversions(e.en))
        if len(e.examples) < n:
            bad.append((at, f'{n} x %s, but no comment /* TR: ... e.g. "..." */ with an example for each, on the line before '
                        'or right before the macro', e.en))
    elif re.search(r'%[sd%]', e.en):
        bad.append((at, f'a printf format marked as plain text: write TRF({slot}, "..."), or NF_({slot}, "...") in a table', e.en))
    return bad


# ---------------------------------------------------------------------- .po
class Po:
    def __init__(self):
        self.head, self.head_notes, self.head_flags = None, [], []
        self.entries, self.old, self.bad = [], [], []   # entries, #~ entries: dicts; problems (line, reason, text)
        self.form = []         # problems that `update` puts right
        self.readable = True   # False: not UTF-8, nothing was read
        self.data = b''        # the file as it was read

    def torn(self):
        """problems: a text with two different translations, retired (#~) ones too, of which `update` would have to drop one"""
        bad, first = [], {}
        for e in self.entries + self.old:
            if translated(e) and first.setdefault(e['key'], e)['msgstr'] != e['msgstr']:
                other = first[e['key']]
                bad.append((e['line'], f'two translations of this text in this file (the other: line {other["line"]}): keep one',
                            e['key']))
        return bad

    def work(self):
        """what a translator wrote: (text it belongs to, translation, note or mark)"""
        return {('', x) for x in self.head_notes + self.head_flags} | {
            (e['key'], x) for e in self.entries + self.old for x in [e['msgstr']] * translated(e) + e['notes'] + own_flags(e)}


def translated(e):
    return bool(e['msgstr'].strip())


def own_flags(e):
    """the marks a translator or an editor set ("fuzzy"): c-format comes from the code"""
    return [f for f in dict.fromkeys(e['flags']) if f and f != 'c-format']


def by_key(entries):
    """{key: entry}. Of a text that is there twice: the first one with a translation, with the notes and the marks of both"""
    out = {}
    for e in entries:
        a = out.setdefault(e['key'], e)
        if a is not e:
            out[e['key']] = {**(e if translated(e) and not translated(a) else a), 'flags': a['flags'] + e['flags'],
                             'notes': list(dict.fromkeys(a['notes'] + e['notes']))}
    return out


PO_HEAD = 'Language: {}\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\nX-Made-By: \n' \
          'X-Checked-By: \nX-Native-Reviewer: none yet\n'


PO_LINE = re.compile(r'(msgctxt|msgid|msgstr)?\s*("(?:[^"\\]|\\[nt"\\])*")$')   # the escapes po_string() writes


def read_po(lang, data):
    """a line, or an order of lines, that this does not know is a problem in po.bad: `update` writes only what is read here"""
    po = Po()
    po.data = data
    try:
        src = data.decode('utf-8')
    except UnicodeDecodeError as x:
        po.bad.append((data.count(b'\n', 0, x.start) + 1, 'this file is not UTF-8: save it with that encoding (Poedit: '
                       'Translation > Properties > Charset)', ''))
        po.readable = False
        return po
    if src.startswith('\ufeff'):
        po.form.append((1, 'a byte-order mark at the start of the file: run update', ''))
        src = src[1:]
    if '\r' in src:
        po.form.append((1, 'line ends are CR LF, not LF: run update', ''))
        src = src.replace('\r\n', '\n').replace('\r', '\n')
    new = lambda: {'notes': [], 'auto': [], 'refs': [], 'flags': [], 'old': False, 'line': 0}  # noqa: E731
    e, field, n = new(), None, 0

    def end(last=False):
        nonlocal e, field
        if 'msgid' in e and 'msgstr' in e:
            e['key'] = e['msgctxt'] + '\004' + e['msgid'] if 'msgctxt' in e else e['msgid']
            if not e['msgid']:
                if po.head is not None or po.entries or po.old or e['old'] or e['key']:
                    po.bad.append((e['line'], 'a second header (msgid ""), or one that does not come first: keep one, at the start', ''))
                po.head, po.head_notes, po.head_flags = e['msgstr'], e['notes'], own_flags(e)
                po.bad += [(e['line'], f'the header says "Language: {x}". Is this the right file? Then write "Language: {lang}"', '')
                           for x in LANGUAGE.findall(po.head) if x and re.split(r'[-_.@]', x.lower())[0] != lang]
            else:
                # a retired text has no c-format mark any more: then by its look ("50% to" is no conversion)
                cformat = 'c-format' in e['flags'] or any(' ' not in c for c in CONV.findall(e['msgid']))
                e['msgstr'] = without_nbsp(lang, e['msgstr'], cformat)
                (po.old if e['old'] else po.entries).append(e)
        elif 'msgid' in e or 'msgctxt' in e:
            po.bad.append((e['line'], 'msgid without msgstr', e.get('msgid', '')))
        elif 'msgstr' in e:
            po.bad.append((e['line'], 'msgstr without a msgid before it', e['msgstr']))
        elif not last and (e['notes'] or e['flags']):   # a blank line: they belong to the next text
            return
        elif e['notes'] or e['flags']:
            po.bad.append((n, 'a comment with no text after it', (e['notes'] + e['flags'])[-1]))
        e, field = new(), None

    for n, raw in enumerate(src.split('\n'), 1):
        s = raw.strip()
        if not s:
            end()
            continue
        old = s.startswith('#~')
        if old:
            s = s[2:].strip()
            if s.startswith('|'):   # like #|: the English text before msgmerge changed it
                continue
        elif s.startswith('#'):
            if field == 'msgstr':
                end()
            kind, rest = s[1:2], s[2:].strip()
            if kind == '.':
                e['auto'].append(rest)
            elif kind == ':':
                e['refs'] += rest.split()
            elif kind in (',', '='):   # gettext 1.0 writes some of the marks as "#="
                e['flags'] += [x.strip() for x in rest.split(',')]
            elif kind != '|':
                e['notes'].append(s[1:].strip())
            continue
        m = PO_LINE.match(s)
        if not m or not (m.group(1) or field):
            po.bad.append((n, 'cannot read this line', s))
            continue
        if m.group(1):
            if field == 'msgstr' or m.group(1) in e:
                end()
            if m.group(1) == 'msgctxt' and 'msgid' in e:
                po.bad.append((n, 'msgctxt after its msgid', e['msgid']))
            if not field:
                e['old'], e['line'] = old, n
            field = m.group(1)
            e[field] = ''
        if e['old'] != old:
            po.bad.append((n, 'an entry that is only partly marked #~', s))
        e[field] += c_string(m.group(2))
    end(last=True)
    return po


def po_string(s):
    s = s.replace('\\', '\\\\').replace('"', '\\"').replace('\t', '\\t')
    if '\n' not in s:
        return f'"{s}"'
    return '\n'.join(['""'] + [f'"{x}\\n"' for x in s.split('\n')[:-1]] + ([f'"{s.split(chr(10))[-1]}"'] if s[-1] != '\n' else []))


LANGUAGE = re.compile(r'^[ \t]*Language[ \t]*:[ \t]*(.*?)[ \t]*$\n?', re.M | re.I)


def header_of(lang, po):
    """the header with its Language line put right"""
    if not po.head:
        return PO_HEAD.format(lang)
    if [m.group().rstrip() for m in LANGUAGE.finditer(po.head)] == [f'Language: {lang}']:
        return po.head
    return f'Language: {lang}\n' + LANGUAGE.sub('', po.head)


def write_po(lang, texts, po):
    """the file's text: the marked texts in the order of the code, then what is no longer in it as #~ lines, also without a
    translation: it may be one, typed into the wrong field. A translation that comes from such a line is marked fuzzy:
    somebody has to look at it before the menu shows it"""
    have, none = by_key(po.entries + po.old), {'notes': [], 'flags': [], 'msgstr': '', 'old': False}
    out = [f'# {n}' if n else '#' for n in po.head_notes]
    out += [f'#, {", ".join(po.head_flags)}'] if po.head_flags else []
    out += ['msgid ""', 'msgstr ' + po_string(header_of(lang, po)), '']
    for t in texts.values():
        e = have.get(t.key, none)
        out += [f'# {n}' if n else '#' for n in e['notes']]
        context = f' (context: {t.ctx})' if t.ctx else ''
        out += [f'#. {", ".join(t.slots)}{context}'] + [f'#. {n}' for n in t.notes]
        flags = own_flags(e)
        flags += ['fuzzy'] * (e['old'] and translated(e) and 'fuzzy' not in flags) + ['c-format'] * t.cformat
        out += [f'#: {" ".join(t.files)}'] + ([f'#, {", ".join(flags)}'] if flags else [])
        out += ([f'msgctxt {po_string(t.ctx)}'] if t.ctx else []) + [f'msgid {po_string(t.en)}']
        out += [f'msgstr {po_string(e["msgstr"])}', '']
    for key, e in have.items():
        if key not in texts:
            out += [f'# {n}' if n else '#' for n in e['notes']]
            out += [f'#, {", ".join(own_flags(e))}'] if own_flags(e) else []
            for f in ('msgctxt', 'msgid', 'msgstr'):
                if f in e:
                    out += ['#~ ' + x for x in f'{f} {po_string(e[f])}'.split('\n')]
            out.append('')
    return '\n'.join(out)


NBSP = '\u00a0'


def add_nbsp(lang, s, cformat):
    """the no-break spaces a translator does not type: French « : ; ! ? », and the one before a percent sign in French,
    German and Spanish: in a printf format only before %%, never before a conversion"""
    if lang == 'fr':
        s = re.sub(r' (?=[:;!?»])', NBSP, s).replace('« ', '«' + NBSP)
    if lang in ('fr', 'de', 'es'):
        if cformat:
            out, at = '', 0
            for m in CONV.finditer(s):
                before = s[at:m.start()]
                if m.group() == '%%' and before.endswith(' '):
                    before = before[:-1] + NBSP
                out, at = out + before + m.group(), m.end()
            s = out + s[at:]
        else:
            s = s.replace(' %', NBSP + '%')
    return s


def without_nbsp(lang, s, cformat):
    """normal spaces where add_nbsp() puts a no-break one: some editors (Weblate) type these by themselves"""
    drawn = add_nbsp(lang, re.sub('[\u00a0\u202f]', ' ', s), cformat)
    return ''.join(' ' if d == NBSP else c for c, d in zip(s, drawn))


FORBIDDEN = {'pt': ('ecrã', 'ficheiro'), 'zh': ('您', '插槽')}
KEEP = re.compile(r'(?<![A-Za-z0-9])F(?:[1-9]|1[0-2])(?![0-9A-Za-z])|ALBW_\w+|\bREADME\b|\b(?:portuguese|chinese)\b(?= folder)')
FILE = re.compile(r'\.(?:cfg|log|bin|png|txt|md)$|^[\w.~-]+/$|/.*[.~]|[.~].*/')


def kept_words(en):
    """what every translation must hold as it is: keys F1..F12, ALBW_ variables, file and folder names"""
    words = [w.strip('.,:;()"!?') for w in re.split(r'[\s|]+', en)]
    return KEEP.findall(en) + [w for w in words if FILE.search(w) and '%' not in w] + \
        [w for w in re.split(r'[\s|:]+', en) if re.fullmatch(r'[\w.~-]+/', w)]


LATIN = 'A-Za-z0-9_\u00c0-\u024f'


# what may stand beside a name: a space, a sign that no path goes on with, a letter of another script; after it also the
# dots that end a sentence, and in German first a noun ("input.cfg-Datei")
BESIDE = r'\s"\'«»“…|=،؛؟，。、；：！？（）《》「」\u0621-\u064a\u3400-\u9fff'
NAMED = rf'(?:(?<=[{BESIDE}(‘‚„])|^)%s(?:\.|\.\.\.)?(?:[{BESIDE})’”]|[,;:!?](?![{LATIN}])|$)'
KEY = rf'(?<![{LATIN}])%s(?![{LATIN}])'


def holds(lang, s, word):
    """whether the name stands in s by itself, not as a part of a longer one"""
    noun = '(?:-[A-ZÄÖÜ][a-zäöüß]+)?' if lang == 'de' else ''
    return re.search(KEY % word if re.fullmatch(r'F\d+', word) else NAMED % (re.escape(word) + noun), s) is not None


def fold(s):
    return ''.join(c for c in unicodedata.normalize('NFD', s.lower()) if not unicodedata.combining(c))


CJK = r'[\u3040-\u30ff\u3400-\u9fff\uff00-\uffef]'


def check_translation(lang, t, s):
    """what is wrong with s as t in this language"""
    bad = []
    if t.cformat and conversions(s) != conversions(t.en):
        bad.append(f'conversions {conversions(s)} for {conversions(t.en)}: the same ones in the same order')
    elif t.cformat and '%' in CONV.sub('', s):
        bad.append('a % that is no conversion: %% for the sign')
    elif len(t.kinds) > 1 and '%' in s:
        bad.append('a % in a text that is used both as plain text and as a printf format')
    for w in dict.fromkeys(kept_words(t.en)):
        if not holds(lang, s, w):
            bad.append(f'{w} is missing')
    if s.count('{A}') != t.en.count('{A}'):
        bad.append(f'{s.count("{A}")} x {{A}} for {t.en.count("{A}")}: the button\'s picture, as often as in English')
    for w in FORBIDDEN.get(lang, ()):
        if w in s.lower():
            bad.append(f'forbidden word {w}')
    if 'emulat' in fold(s):
        bad.append('forbidden word emulat...')
    if lang == 'de' and 'spielstand' in s.lower() and re.search(r'\bstates?\b', t.en, re.I):
        bad.append('Spielstand is the game\'s own save, not a save state')
    if lang == 'ar' and re.search('[\u064b-\u0652\u0670]', s):
        bad.append('an Arabic vowel mark')
    if lang == 'es' and s.count('?') != s.count('¿'):
        bad.append('? without ¿')
    if lang == 'zh' and re.search(CJK + ',|,' + CJK, s):
        bad.append('a half-width comma next to a Chinese character')
    if [c for c in s if c < ' '] != [c for c in t.en if c < ' ']:
        bad.append('other line breaks or tabs than in the English text: nothing after one is shown')
    for c in dict.fromkeys(re.findall('[\u00a0\u00ad\u061c\u200b-\u200f\u202a-\u202f\u2060-\u2069\ufeff]', s)):
        bad.append(f'an invisible character, {unicodedata.name(c, "without a name")} (U+{ord(c):04X}): ' + (
            'type a normal space' if c in '\u00a0\u202f' else 'delete it') + '. The script and the menu add what is needed')
    return bad


def read_pos(root):
    """-> (what each language's file holds, problems: files nobody reads)"""
    out, bad, folder = {}, [], os.path.join(root, PO)
    names = [lang + '.po' for lang in LANGS]
    for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if f.lower().endswith('.po') and f not in names:
            bad.append((f'{PO}/{f}', f'not read: the menu\'s languages are {", ".join(names)}', ''))
    for lang, f in zip(LANGS, names):
        if os.path.exists(os.path.join(folder, f)):
            with open(os.path.join(folder, f), 'rb') as fh:
                out[lang] = read_po(lang, fh.read())
    return out, bad


def chars(root, lang):
    """the characters of the translated texts in this language's file, sorted; '' without a file"""
    po = read_pos(root)[0].get(lang)
    if not po:
        return ''
    for n, why, _ in po.bad + po.torn():
        raise SystemExit(f'{PO}/{lang}.po:{n}: {why}')
    return ''.join(sorted({c for e in po.entries for c in e['msgstr'] if c >= ' '}))


PADS = {'A': 'Cross', 'B': 'Circle', 'X': 'Square', 'Y': 'Triangle'}   # an example's button on the controller with the longest names


def filled(s, examples):
    """the printf format s with its examples, each number a long one"""
    left = list(examples)

    def one(m):
        c = m[0]
        if c == '%%':
            return '%'
        if c[-1] == 's':
            return left.pop(0) if left else '?'
        return '150' if s[m.end():].lstrip(' \u00a0').startswith('%%') else '10'
    return CONV.sub(one, s)


def fit_list(texts, po, lang):
    """a line for each text of the menu, for native/platform/test/menu_fit_test.c: slots, key, English, translation, the
    formats with their examples; one that names buttons a second time, with the long names of another controller"""
    done, out = by_key(po.entries), []
    for key, t in texts.items():
        tr = add_nbsp(lang, done[key]['msgstr'] if key in done and translated(done[key]) else t.en, t.cformat)
        for ex in [t.examples] + ([[PADS.get(e, e) for e in t.examples]] if set(t.examples) & set(PADS) else []):
            shown = [filled(s, ex) if t.cformat else s for s in (t.en, tr)]
            out.append('\t'.join([','.join(t.slots), key, *shown]).replace('\n', '\\n'))
    return out


def check_pos(texts, pos):
    bad = []
    for lang, po in pos.items():
        path = f'{PO}/{lang}.po'
        bad += [(f'{path}:{n}', why, s) for n, why, s in po.bad + po.torn() + po.form]
        if not po.readable:
            continue
        if header_of(lang, po) != po.head:
            bad.append((path, f'the header does not say "Language: {lang}": run update', ''))
        seen = set()
        for e in po.entries:
            at, key = f'{path}:{e["line"]}', e['key']
            if key in seen:
                bad.append((at, 'twice in this file', key))
            seen.add(key)
            t = texts.get(key)
            if not t:
                bad.append((at, 'no longer in the code: run update', key))
            elif not translated(e):
                bad.append((at, 'not translated', key))
            elif 'fuzzy' in e['flags']:
                bad.append((at, 'marked fuzzy: check the translation, then remove the mark', key))
            else:
                bad += [(at, why, key) for why in check_translation(lang, t, e['msgstr'])]
        bad += [(path, 'missing: run update', key) for key in texts if key not in seen]
    return bad


# ---------------------------------------------------------------------- menu_lang_data.h
def c_literal(s):
    out = s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\t', '\\t').replace('\004', '\\004')
    return out.replace(NBSP, '\\302\\240')


def numbers(vals, indent):
    rows = [', '.join(map(str, vals[i:i + 16])) for i in range(0, len(vals), 16)]
    return (',\n' + indent).join(rows)


def make_header(texts, pos):
    """-> (the header, the translations left out of it because check refuses them). keys: every text that has a translation;
    an untranslated one, one marked fuzzy and one left out show their English"""
    done, bad = {}, []
    for lang, po in pos.items():
        done[lang] = {}
        for k, e in by_key(po.entries).items():
            if k in texts and translated(e) and 'fuzzy' not in e['flags']:
                wrong = check_translation(lang, texts[k], e['msgstr'])
                bad += [(f'{PO}/{lang}.po:{e["line"]}', f'left out, the menu shows the English text: {why}', k) for why in wrong]
                if not wrong:
                    done[lang][k] = e['msgstr']
    keys = sorted((k for k in texts if any(k in d for d in done.values())), key=lambda k: k.encode())
    out = ['/* Made by "tools/gen_menu_lang.py update" from the texts marked in native/platform/ and translations/menu/: do not',
           ' * edit. Offsets, not pointers, so that nothing is relocated at load; 0 = not translated. */',
           '#include <stdint.h>', '', f'#define MENU_LANG_TEXTS {len(keys)}', '',
           'static const char menu_lang_keys[] =   /* sorted by strcmp */']
    at, off = [], 0
    for k in keys:
        out.append(f'    "{c_literal(k)}\\0"')
        at.append(off)
        off += len(k.encode()) + 1
    out += ['    "";', 'static const uint32_t menu_lang_key_at[MENU_LANG_TEXTS + 1] = {', '    ' + numbers(at + [off], '    '),
            '};', '', 'static const char menu_lang_text[] =', '    "\\0"']
    off, rows = 1, {}
    for lang in LANGS:
        if lang not in done:
            continue
        out.append(f'    /* {lang} */')
        rows[lang] = []
        for k in keys:
            s = done[lang].get(k)
            rows[lang].append(off if s else 0)
            if s:
                s = add_nbsp(lang, s, texts[k].cformat)
                out.append(f'    "{c_literal(s)}\\0"')
                off += len(s.encode()) + 1
    out += ['    "";', 'static const uint32_t menu_lang_text_at[ML_COUNT][MENU_LANG_TEXTS + 1] = {']
    out += [f'    [ML_{lang.upper()}] = {{{numbers(r + [0], "        ")}}},' for lang, r in rows.items()]
    out += ['    [ML_AUTO] = {0},', '};', '']
    return '\n'.join(out), bad


# ---------------------------------------------------------------------- commands
def write(root, texts, read):
    """texts: {path: text}, read: {path: the bytes they were made from}. First every text whole into a file beside its own, then
    all of them in place of the old ones, once each old one has shown that it can be written and replaced, and each one read that
    it is still the same: a write that fails leaves the old files"""
    new = {}
    try:
        for path, text in texts.items():
            old = os.path.realpath(os.path.join(root, path))
            if os.path.exists(old):
                with open(old, 'rb') as f:
                    if f.read() == text.encode():
                        continue
                with open(old, 'r+b'):   # refused when it is read-only
                    pass
            tmp = f'{old}.{os.getpid()}.tmp'
            with open(tmp, 'xb') as f:
                new[path] = tmp, old
                f.write(text.encode())
                f.flush()
                os.fsync(f.fileno())
            if os.path.exists(old):
                shutil.copymode(old, tmp)
        for _, old in new.values():
            if os.path.exists(old):
                os.replace(old, old)   # changes nothing; Windows refuses it while another program has the file open
        for path, data in read.items():
            with open(os.path.join(root, path), 'rb') as f:
                if f.read() != data:
                    raise OSError(f'{path} was changed by another program in the meantime: run update again')
        for path in list(new):
            os.replace(*new[path])
            del new[path]
            print(f'{path} written')
    finally:
        for tmp, _ in new.values():
            with contextlib.suppress(OSError):
                os.remove(tmp)


def report(bad):
    for at, why, text in bad:
        print(f'{at}: {why}' + (f': {quote(text)}' if text else ''), file=sys.stderr)


def main(argv):
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    if argv[:1] == ['--root']:
        root, argv = argv[1], argv[2:]
    if len(argv) == 2 and argv[0] == 'chars' and argv[1] in LANGS:
        print(chars(root, argv[1]))
        return 0
    if len(argv) == 2 and argv[0] == 'fit-list' and argv[1] in LANGS:
        texts, po = read_code(root)[0], read_pos(root)[0].get(argv[1])
        if not po:
            raise SystemExit(f'{PO}/{argv[1]}.po is missing')
        print('\n'.join(fit_list(texts, po, argv[1])))
        return 0
    if len(argv) != 1 or argv[0] not in ('extract', 'update', 'header', 'check'):
        print(__doc__, file=sys.stderr)
        return 2
    texts, bad = read_code(root)
    if argv[0] == 'extract':
        for t in texts.values():
            print(f'{", ".join(t.slots)}{" c-format" if t.cformat else ""}: {quote(t.key)}  [{" ".join(t.places)}]')
            for n in t.notes:
                print(f'    {n}')
        print(f'{len(texts)} texts')
        return 0
    pos, strange = read_pos(root)
    if argv[0] in ('update', 'header'):
        bad += strange + [(f'{PO}/{lang}.po:{n}', why, s) for lang, po in pos.items() for n, why, s in po.bad + po.torn()]
        if bad:   # what was not read, or is there twice, would be lost
            report(bad)
            print('nothing written')
            return 1
        out, was = {}, {f'{PO}/{lang}.po': po.data for lang, po in pos.items()}
        if argv[0] == 'update':
            for lang in pos:
                out[f'{PO}/{lang}.po'] = text = write_po(lang, texts, pos[lang])
                old, pos[lang] = pos[lang], read_po(lang, text.encode())
                if pos[lang].bad or pos[lang].form or old.work() - pos[lang].work() or write_po(lang, texts, pos[lang]) != text:
                    print(f'{PO}/{lang}.po: what update would write does not say the same as the file now: a fault of this script. '
                          'nothing written', file=sys.stderr)
                    return 1
        out[HEADER], left_out = make_header(texts, pos)
        try:
            write(root, out, was)
        except OSError as e:
            print(f'cannot write: {e}. The files not named above are as they were', file=sys.stderr)
            return 1
        report(left_out)
        return 1 if left_out else 0
    bad += strange + check_pos(texts, pos) + [(f'{PO}/{lang}.po', 'missing: the menu has this language', '') for lang in NEEDED if lang not in pos]
    path, head = os.path.join(root, HEADER), make_header(texts, pos)[0]
    if not os.path.exists(path) or open(path, encoding='utf-8', newline='').read() != head:
        bad.append((HEADER, 'not made from these texts and translations: run update', ''))
    report(bad)
    print(f'gen_menu_lang: {len(texts)} texts, {len(pos)} languages, {len(bad)} problems')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8', newline='\n')   # on Windows a pipe has another encoding
    sys.exit(main(sys.argv[1:]))

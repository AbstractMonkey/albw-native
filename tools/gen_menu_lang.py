#!/usr/bin/env python3
"""The menu's translations (docs/specs/SPEC-menu-language.md 6): the texts marked in native/platform/ with the macros
of menu_lang.h, translations/menu/<language>.po (what a translator edits) and native/platform/menu_lang_data.h (made
of both, committed).

    gen_menu_lang.py extract    list the marked texts: slots, text, comments, places
    gen_menu_lang.py update     bring the .po files up to date with the code, then write the header; an empty .po
                                file (a new language) is filled with every text
    gen_menu_lang.py header     write the header only. update and header exit 1 when a translation breaks a rule (it is left
                                out of the header); when a .po file cannot be read whole, they write nothing
    gen_menu_lang.py check      every rule below; exit 1 with place, reason and text

--root DIR: another tree than this one (tools/tests/gen_menu_lang_test.py)."""
import os
import re
import sys
import unicodedata

LANGS = ('fr', 'de', 'it', 'es', 'ar', 'pt', 'zh')
SRC = 'native/platform'
PO = 'translations/menu'
HEADER = SRC + '/menu_lang_data.h'
SKIP = {'menu_lang.h', 'menu_lang.c', 'menu_lang_data.h', 'menu_font.h', 'menu_font_ar.h'}
SLOTS = ('TAB', 'LABEL', 'VALUE', 'PILL', 'HELP', 'NOTE', 'BUTTON', 'LEGEND', 'PAUSE', 'BADGE', 'TOAST', 'ENTRY', 'CARD',
         'NAME')

# ---------------------------------------------------------------------- what may stay in English (SPEC 6.5)
ALLOWED = {
    'names': ['ALBW Workspace', 'GitHub', 'VSync', 'ABC'],
    'keys and buttons, as input.cfg, SDL and the controller write them': ['A', 'B', 'X', 'Y', 'L', 'R', 'ZL', 'ZR', 'Start', 'Select', 'Xbox',
                                                                          'Nintendo'],
    'numbers and units': ['60 Hz', '120 Hz', '24 h', '%dx (%dp)', '1x (400x240)', '%d Hz'],
    'version of a build without one': ['dev'],
    'the months of the compiler\'s __DATE__ (ui_build_date)': ['JanFebMarAprMayJunJulAugSepOctNovDec'],
    'pace_sub_reason_name: only in the log': ['ok', 'frame rate 60'],
}
ALLOWED_TEXTS = {t for texts in ALLOWED.values() for t in texts}

# ---------------------------------------------------------------------- where the code shows text
# calls whose string arguments are shown (from this argument on)
SINKS = {'ui_text': 0, 'ui_text_n': 0, 'ui_text_halo': 0, 'ui_text_outlined': 0, 'ui_text_centered_y': 0,
         'ui_text_clipped_left': 0, 'ui_draw_wrapped_text': 0, 'ui_text_width': 0, 'ui_text_width_n': 0,
         'ui_text_wrap': 0, 'ui_osd_toast': 0, 'ui_osd_on_off': 0, 'menu_set_note': 0, 'ui_fmt': 2}
# their arguments that take the English text, N_(): the function compares it, and translates it when it shows it
ENGLISH_ARG = {'ui_osd_toast': 0, 'ui_osd_on_off': 0}
# functions, tables and #defines (a name ending in * is a prefix) in which every string is shown
SCOPES = ('UI_SEC_NAMES', 'language_names', 'bind_action_label', 'menu_scoped_label', 'menu_upd_install_label',
          'menu_bind_conflict', 'menu_value_name', 'menu_item_modified', 'menu_help', 'menu_describe_row', 'menu_pad_legend', 'menu_draw',
          'menu_title_hint', 'ne_draw', 'ui_blit_preview_target', 'ui_draw_live_preview', 'ui_osd_draw',
          'ui_draw_prewarm_card', 'plat_qol_slot_preview', 'pause_help_text', 'qol_cvd_name', 'layout_preset_name', 'NAMES',
          'pace_sub_reason_name', 'update_ui_startup_text', 'update_ui_status_text', 'update_ui_banner_text',
          'update_ui_open_releases', 'ui_state_date', 'ui_state_note', 'ui_ne_legend', 'ui_ne_hint_lines', 'UI_NE_*')
# text that a function above may keep in English: file names
FILE_NAME = re.compile(r'[\w.-]+\.(?:bin|cfg|log|txt)$')
# where a table's text is used in English on purpose, outside the log: (function, name of the table or of its function)
RAW_USES = {
    ('plat_layout_title', 'layout_preset_name'): 'the window\'s title (SPEC 6.5)',
}
RAW_CALLS = {'update_ui_match'}   # ... and functions that want the English text: the launchers' messages are recognised by it
# buffers of shown text: written with ui_fmt, never compared
SHOWN = {'lbl', 'val', 'lbls', 'vals', 'def_buf', 'def_txt', 'conf_txt', 'pnote', 'zbuf', 'zval', 'sbuf', 'badge_txt',
         'padleg'}
# calls whose strings are not shown
NOT_SHOWN = {'getenv', 'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'strchr', 'strrchr', 'strcspn', 'fprintf',
             'printf', 'fopen', 'SDL_OpenURL', 'ui_strcasestr', 'ui_build_date'}
COMPARES = {'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'ui_strcasestr', 'memcmp'}
LOGS = {'fprintf', 'printf', 'SDL_Log'}
FORMAT_ARG = {'ui_fmt': 2, 'snprintf': 2, 'menu_set_note': 0, 'fprintf': 1, 'printf': 0, 'vsnprintf': 2, 'dprintf': 1,
              'in_err_add': 0, 'perf_note': 0, 'ps_cat': 3}   # the last three and menu_set_note give theirs on to vsnprintf

MARKS = {'TR': (0, 0), 'TRF': (0, 1), 'TRC': (1, 0), 'N_': (0, 0), 'NC_': (1, 0), 'NF_': (0, 1)}   # (context, format)
RAW = {'N_', 'NC_', 'NF_'}   # English where they stand; TRV() or TRFV() where the text is shown
PLACED = {'TR': 0, 'TRC': 0, 'TRV': 0, 'TRF': 1, 'TRFV': 1}   # used where shown: 1 = as a printf format
LOOKUPS = {'TRV': 0, 'TRFV': 1}   # of a text marked elsewhere
CONV = re.compile(r'%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+)?)?(?:hh|h|ll|l|z|j|t)?[diouxXeEfgGcsp%]')


# ---------------------------------------------------------------------- C
class Tok:
    __slots__ = ('kind', 'val', 'line', 'col', 'notes', 'calls', 'scope', 'define', 'table', 'tab', 'ret', 'decl')

    def __init__(self, kind, val, line, col=0, notes=()):
        self.kind, self.val, self.line, self.col, self.notes = kind, val, line, col, notes
        self.calls, self.scope, self.define, self.table = (), '', '', False
        self.tab, self.ret, self.decl = '', False, False


TOKEN = re.compile(r"""(?P<comment>/\*.*?\*/|//[^\n]*)|(?P<splice>\\\r?\n)|(?P<nl>\n)|(?P<space>[ \t\r\f\v]+)
    |(?P<str>"(?:[^"\\\n]|\\.)*")|(?P<chr>'(?:[^'\\\n]|\\.)*')|(?P<id>[A-Za-z_]\w*)|(?P<num>\.?\d[\w.]*)|(?P<p>.)""",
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
    """-> (tokens, {line: texts} of the TR: comments that end their line). A TR: comment with code after it on its
    line is in that token's notes. Every branch of an #if is read; #include, #error and the like are not. A #define's
    body stands between a 'define' and an 'enddef' token."""
    toks, tr, line, bol, start, skip, define, notes = [], {}, 1, 0, True, False, False, ()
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
    scan(toks)
    return toks, tr


NOT_CALLS = {'if', 'while', 'for', 'switch', 'return', 'sizeof'}
BEFORE_CALL = {'return', 'else', 'do'}   # any other word before a function's name: its definition


def scan(toks):
    """for each token: the calls it is an argument of ((name, argument number), innermost last), the function,
    file-scope table or #define it belongs to, whether it stands in a { } initializer and of which variable (tab), whether
    in a return statement (ret), and whether it is that variable's name in its declaration (decl)"""
    stack, kept, scope, define, prev, ret = [], [], '', '', None, False
    for i, t in enumerate(toks):
        if t.kind == 'define':
            define, kept, stack = t.val, stack, []
            continue
        if t.kind == 'enddef':
            define, stack = '', kept
            continue
        p = t.val if t.kind == 'p' else ''
        if p in (')', ']', '}'):
            if p == '}' and t.col == 0 and not define:   # the end of a function, whatever the #if branches left open
                stack, scope = [], ''
            elif stack:
                stack.pop()
        ret = t.val == 'return' or ret and p not in (';', '{', '}')
        t.scope, t.define, t.ret = define or scope, define, ret
        t.calls = tuple((n, a) for b, n, a, _ in stack if b == '(' and n)
        tabs = [v for b, _, _, v in stack if b == '{=']
        t.table, t.tab = bool(tabs), tabs[0] if tabs else ''
        if p in ('(', '[', '{'):
            if p == '{' and i > 1 and toks[i - 1].kind == 'str' and toks[i - 2].val == 'extern':
                continue
            name = prev.val if p == '(' and prev is not None and prev.kind == 'id' and prev.val not in NOT_CALLS else None
            if p == '{' and not stack and not define:
                scope = owner(toks, i)
            tab = ''
            if p == '{' and prev is not None and (prev.val == '=' or t.table):
                p, tab = '{=', declared(toks, i - 1) if prev.val == '=' else ''
            stack.append([p, name, 0, tab])
        elif p == ',' and stack:
            stack[-1][2] += 1
        elif p == ';' and not stack:
            scope = ''
        prev = t


def declared(toks, i):
    """the variable whose initializer the = before token i starts: marks its name in the declaration"""
    i -= 1
    while i > 0 and toks[i].val == ']':
        while i > 0 and toks[i].val != '[':
            i -= 1
        i -= 1
    toks[i].decl = True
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


def is_format(toks, fn, scope):
    """whether this value may be the printf format of a call of fn: string literals, TRF() or TRFV(); a function in
    FORMAT_ARG gives its own on to vsnprintf; in the log also literals behind #defines"""
    if not toks:
        return False
    if toks[0].val in PLACED:   # the wrong ones of them have a message of their own
        return closing(toks, 1) == len(toks) - 1
    if fn == 'vsnprintf':
        return scope in FORMAT_ARG and [t.val for t in toks] == ['fmt']
    macros = fn in LOGS or fn == 'snprintf'
    return all(t.kind == 'str' or macros and t.kind == 'id' and t.val.upper() == t.val for t in toks)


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
                files.append((f'{SRC}/{f}', *lex(fh.read())))
    raw = RawTexts()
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
            e = Text(ctx, en)
            e = texts.setdefault(e.key, e)
            add_new(e.slots, [slot.lower()])
            add_new(e.notes, tr.get(t.line - 1, []) + list(t.notes))
            add_new(e.files, [path])
            e.places.append(here)
            e.kinds.add(fmt)
            add_new(used.setdefault(t.line - 1, []), [e.key])
            if t.val in RAW:
                raw.mark(path, toks, i, fmt)
                call = t.calls[-1] if t.calls else ('', 0)
                if LOOKUPS.get(call[0], fmt) != fmt:
                    bad.append((here, 'TRV() of a printf format' if fmt else 'TRFV() of a plain text', en))
                elif call[0] not in LOOKUPS and call not in ENGLISH_ARG.items() and sink(t):
                    bad.append((here, f'{t.val}() is shown in English here: {"TRF" if fmt else "TRC" if has_ctx else "TR"}()', en))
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
    bad += raw.uses(files)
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
                fmt = PLACED[t.val]
                name, arg = t.calls[-1] if t.calls else ('', 0)
                in_format = FORMAT_ARG.get(name) == arg
                if fmt and not in_format:
                    bad.append((here, f'{t.val}() is only for the format argument of ui_fmt or menu_set_note', ''))
                elif not fmt and in_format:
                    bad.append((here, f'{t.val}() is plain text, used here as a printf format: "%s", or TRF()', ''))
                if (name, arg) in ENGLISH_ARG.items():
                    bad.append((here, f'{name}() takes the English text: N_(), not {t.val}()', ''))
                if any(n in LOGS for n, _ in t.calls):
                    bad.append((here, 'a translated text in the log: logs stay in English', ''))
                if any(n in COMPARES for n, _ in t.calls):
                    bad.append((here, 'shown text is compared: it is another text in another language', ''))
            if t.val in FORMAT_ARG and call and t.scope and not (toks[i - 1].kind == 'id' and toks[i - 1].val not in BEFORE_CALL):
                args = args_of(toks, i)
                n = FORMAT_ARG[t.val] - any(a[0].val == 'PERF_FMT' for a in args[:1] if a)   # a macro for two arguments
                for c in cases(args[n]) if n < len(args) else []:
                    if not is_format(c, t.val, t.scope):
                        what = member(c, 0) if c and c[0].kind == 'id' else ' '.join(x.val for x in c)
                        bad.append((here, f'{what} as a printf format: only string literals, TRF() and TRFV() can be one', ''))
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
                if id(t) not in marked and not wide and s not in ALLOWED_TEXTS and has_words(s) and (
                        shown(t) or not t.calls and not FILE_NAME.match(s) and
                        ((path, t.scope) in drawing or t.scope in called and (t.ret or (path, t.scope, t.tab) in given))):
                    bad.append((f'{path}:{t.line}', 'shown without TR(), TRF(), TRC(), N_(), NC_() or NF_(), and not on the '
                                'list of what stays English', s))
            i = max(j, i + 1)
    for e in texts.values():
        bad += check_text(e)
    return texts, bad


def member(toks, i):
    """the name at token i, with the fields after it: g_upd.err"""
    name = toks[i].val
    while i + 2 < len(toks) and toks[i + 1].val in ('.', '->') and toks[i + 2].kind == 'id':
        i += 2
        name += '.' + toks[i].val
    return name


class RawTexts:
    """the names that stand for an English text of an N_(), NC_() or NF_(): #defines, tables, variables it is assigned to,
    and the functions that return one. Where such a text is shown, TRV() or TRFV() goes around it"""
    def __init__(self):
        self.names = {}   # {(file, function, name): format}: inside a function; ('', '', name): any other
        self.mixed = {}   # {the same of a name that stands for texts of both kinds: place}

    def add(self, key, fmt, path, t):
        if self.names.setdefault(key, fmt) != fmt:
            self.mixed.setdefault(key, f'{path}:{t.line}')

    def mark(self, path, toks, i, fmt):
        t = toks[i]
        if t.define:
            self.add(('', '', t.define), fmt, path, t)
        elif t.tab:
            self.add(self.table(path, t), fmt, path, t)
        elif t.ret:
            self.add(('', '', t.scope), fmt, path, t)
        elif not t.calls:   # err = N_(...), g_upd.err = N_(...)
            while i > 0 and toks[i].val not in ('=', ';', '{', '}'):
                i -= 1
            a = i
            while a > 1 and toks[a - 2].val in ('.', '->'):
                a -= 2
            if toks[i].val == '=':
                name = member(toks, a - 1)
                self.add(('', '', name) if '.' in name else (path, t.scope, name), fmt, path, t)

    @staticmethod
    def table(path, t):
        return ('', '', t.tab) if t.tab == t.scope else (path, t.scope, t.tab)

    def uses(self, files):
        """-> the problems. A table or a return that takes such a text over as it is makes one more such name"""
        bad = self.shown(files)
        bad += [(at, f'{name} has plain texts (N_) and printf formats (NF_): one table, function or variable for each kind', '')
                for (_, _, name), at in self.mixed.items()]
        for path, toks, _ in files:
            for i, t in enumerate(toks[:-1]):
                if t.kind != 'id' or t.val not in LOOKUPS or toks[i + 1].val != '(' or t.scope in ENGLISH_ARG:
                    continue
                for c in cases(args_of(toks, i)[0]):
                    c = c[next((k for k, x in enumerate(c) if x.kind != 'p'), 0):]   # not the * and ( before it
                    name = member(c, 0) if c else ''
                    if not c or c[0].val not in RAW and not {(path, t.scope, name), ('', '', name)} & self.names.keys():
                        bad.append((f'{path}:{t.line}', f'{t.val}(): {name} is no text of N_(), NC_() or NF_()', ''))
        return bad

    def shown(self, files):
        """-> where such a text is shown as it is"""
        while True:
            bad, before = [], len(self.names)
            for path, toks, _ in files:
                for i, t in enumerate(toks):
                    if t.kind != 'id' or toks[i - 1].val in ('.', '->'):
                        continue
                    name = member(toks, i)
                    fmt = self.names.get((path, t.scope, name), self.names.get(('', '', name)))
                    after = i + 1 + 2 * name.count('.')
                    if fmt is None or t.define or t.decl or not (t.scope or t.table) or toks[after:] and toks[after].val == '=':
                        continue
                    want = 'TRFV' if fmt else 'TRV'
                    size = toks[i - 1].val == 'sizeof' or toks[i - 1].val == '*' and toks[i - 2].val == 'sizeof'
                    if size or any(n in LOGS or n in RAW_CALLS for n, _ in t.calls) or t.calls and t.calls[-1][0] == want or \
                            (t.scope, t.val) in RAW_USES or t.calls and t.calls[-1] in ENGLISH_ARG.items():
                        continue
                    if t.table and not t.calls:
                        self.add(self.table(path, t), fmt, path, t)
                    elif t.ret and not t.calls:
                        self.add(('', '', t.scope), fmt, path, t)
                    else:
                        bad.append((f'{path}:{t.line}', f'{name} is shown without {want}()', ''))
            if len(self.names) == before:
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
    bad, at = [], e.places[0]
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
        bad.append((at, 'a printf format marked as plain text: TRF(), or NF_()', e.en))
    return bad


# ---------------------------------------------------------------------- .po
class Po:
    def __init__(self):
        self.head, self.head_notes = None, []
        self.entries, self.old, self.bad = [], [], []   # entries, #~ entries: dicts; problems (line, reason, text)
        self.form = []         # problems that `update` puts right
        self.readable = True   # False: not UTF-8, nothing was read

    def map(self):
        """the entries by key. Of a text that is in the file twice, the translated one, with the notes of both"""
        out = {}
        for e in self.entries:
            out[e['key']] = both(out[e['key']], e) if e['key'] in out else e
        return out

    def retired(self):
        """the #~ entries by key"""
        out = {}
        for e in self.old:
            out[e['key']] = both(out[e['key']], e) if e['key'] in out else e
        return out

    def torn(self):
        """problems: a text with two different translations, retired (#~) ones too, of which `update` would have to drop one"""
        bad, first = [], {}
        for e in self.entries + self.old:
            if translated(e) and first.setdefault(e['key'], e)['msgstr'] != e['msgstr']:
                other = first[e['key']]
                bad.append((e['line'], f'two translations of this text in this file (the other: line {other["line"]}): keep one',
                            e['key']))
        return bad


def translated(e):
    return bool(e['msgstr'].strip())


def both(a, b):
    """two entries of one text as one"""
    keep, other = (b, a) if translated(b) and not translated(a) else (a, b)
    e = dict(keep)
    e['notes'] = list(dict.fromkeys(a['notes'] + b['notes']))
    if translated(other):
        e['flags'] = list(dict.fromkeys(a['flags'] + b['flags']))
    return e


PO_HEAD = 'Language: {}\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\nX-Made-By: \n' \
          'X-Checked-By: \nX-Native-Reviewer: none yet\n'


PO_LINE = re.compile(r'(msgctxt|msgid|msgstr)?\s*("(?:[^"\\]|\\[nt"\\])*")$')   # the escapes po_string() writes


def read_po(path):
    """a line, or an order of lines, that this does not know is a problem in po.bad: `update` writes only what is read here"""
    po = Po()
    with open(path, 'rb') as f:
        data = f.read()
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
    new = lambda: {'notes': [], 'auto': [], 'refs': [], 'flags': [], 'old': False, 'line': 0}  # noqa: E731
    e, field, n = new(), None, 0

    def end(last=False):
        nonlocal e, field
        if 'msgid' in e and 'msgstr' in e:
            e['key'] = e['msgctxt'] + '\004' + e['msgid'] if 'msgctxt' in e else e['msgid']
            if e['key'] == '' and po.head is None and not po.entries:
                po.head, po.head_notes = e['msgstr'], e['notes']
            else:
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
            elif kind == ',':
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


def own_flags(e):
    """the marks a translator or an editor set ("fuzzy"): c-format comes from the code"""
    return [f for f in dict.fromkeys(e.get('flags', [])) if f and f != 'c-format']


def language_in(po):
    m = re.search(r'^Language:[ \t]*(.*?)[ \t]*$', po.head or '', re.M)
    return m.group(1) if m else ''


def header_of(lang, po):
    """the header with its Language line put right, unless that names another language: a file under a wrong name"""
    said = language_in(po)
    if not po.head:
        return PO_HEAD.format(lang)
    if said == lang or said and re.split(r'[-_.@]', said.lower())[0] != lang:
        return po.head
    head = re.sub(r'^Language:.*\n?', '', po.head, flags=re.M)
    return f'Language: {lang}\n{head}'


def write_po(lang, texts, po):
    """the file's text: the marked texts in the order of the code, then what is no longer in it as #~ lines"""
    old, have = po.retired(), po.map()
    for key, e in old.items():
        have[key] = both(have[key], e) if key in have else e
    out = [f'# {n}' if n else '#' for n in po.head_notes]
    out += ['msgid ""', 'msgstr ' + po_string(header_of(lang, po)), '']
    for t in texts.values():
        e = have.get(t.key, {})
        out += [f'# {n}' if n else '#' for n in e.get('notes', [])]
        context = f' (context: {t.ctx})' if t.ctx else ''
        out += [f'#. {", ".join(t.slots)}{context}'] + [f'#. {n}' for n in t.notes]
        flags = own_flags(e) + ['c-format'] * t.cformat
        out += [f'#: {" ".join(t.files)}'] + ([f'#, {", ".join(flags)}'] if flags else [])
        out += ([f'msgctxt {po_string(t.ctx)}'] if t.ctx else []) + [f'msgid {po_string(t.en)}']
        out += [f'msgstr {po_string(e.get("msgstr", ""))}', '']
    for key, e in have.items():
        if key not in texts and (translated(e) or e['notes'] or own_flags(e)):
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


FORBIDDEN = {'pt': ('ecrã', 'ficheiro'), 'zh': ('您', '插槽')}
KEEP = re.compile(r'(?<![A-Za-z0-9])F(?:[1-9]|1[0-2])(?![0-9A-Za-z])|ALBW_\w+|\bREADME\b|\b(?:portuguese|chinese)\b(?= folder)')
FILE = re.compile(r'\.(?:cfg|log|bin|png|txt|md)$|^[\w.~-]+/$|/.*[.~]|[.~].*/')


def kept_words(en):
    """what every translation must hold as it is: keys F1..F12, ALBW_ variables, file and folder names"""
    words = [w.strip('.,:;()"!?') for w in re.split(r'[\s|]+', en)]
    return KEEP.findall(en) + [w for w in words if FILE.search(w) and '%' not in w] + \
        [w for w in re.split(r'[\s|:]+', en) if re.fullmatch(r'[\w.~-]+/', w)]


LATIN = 'A-Za-z0-9_\u00c0-\u024f'


def holds(s, word):
    """word stands in s by itself, not as a part of a longer name: Latin letters and digits go on with a name, and a file's
    name also over . / ~ - before it and . / after it. "input.cfg-Datei" and a letter of another script are fine"""
    after = f'(?![{LATIN}])' if re.fullmatch(r'F\d+', word) else f'(?![{LATIN}]|[./][{LATIN}])'
    before = f'(?<![{LATIN}])' if re.fullmatch(r'F\d+', word) else f'(?<![{LATIN}./~-])'
    return re.search(before + re.escape(word) + after, s) is not None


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
        if not holds(s, w):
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
    if re.search('[\u00a0\u00ad\u061c\u200b-\u200f\u202a-\u202f\u2060-\u2069\ufeff]', s):
        bad.append('an invisible character: the script and the menu add those')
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
            out[lang] = read_po(os.path.join(folder, f))
    return out, bad


def check_pos(texts, pos):
    bad = []
    for lang, po in pos.items():
        path = f'{PO}/{lang}.po'
        bad += [(f'{path}:{n}', why, s) for n, why, s in po.bad + po.torn() + po.form]
        if not po.readable:
            continue
        said = language_in(po)
        if said != lang and header_of(lang, po) == po.head:
            bad.append((path, f'the header says "Language: {said}", not "Language: {lang}": is this the right file?', ''))
        elif said != lang:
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
        for k, e in po.map().items():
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
def write(path, text):
    if os.path.exists(path):
        with open(path, 'rb') as f:
            if f.read() == text.encode():
                return False
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    return True


def report(bad):
    for at, why, text in bad:
        print(f'{at}: {why}' + (f': {quote(text)}' if text else ''), file=sys.stderr)


def main(argv):
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    if argv[:1] == ['--root']:
        root, argv = argv[1], argv[2:]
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
        unread = strange + [(f'{PO}/{lang}.po:{n}', why, s) for lang, po in pos.items() for n, why, s in po.bad + po.torn()]
        if unread:   # what cannot be read, or is there twice, would be lost
            report(unread)
            print('nothing written')
            return 1
    if argv[0] == 'update':
        for lang in pos:
            path = os.path.join(root, PO, lang + '.po')
            if write(path, write_po(lang, texts, pos[lang])):
                print(f'{PO}/{lang}.po written')
            pos[lang] = read_po(path)
    head, left_out = make_header(texts, pos)
    if argv[0] in ('update', 'header'):
        if write(os.path.join(root, HEADER), head):
            print(f'{HEADER} written')
        if bad and argv[0] == 'update':
            print(f'{len(bad)} problems in the code: run check')
        report(left_out)
        return 1 if left_out else 0
    bad += strange + check_pos(texts, pos)
    path = os.path.join(root, HEADER)
    if not os.path.exists(path) or open(path, encoding='utf-8', newline='').read() != head:
        bad.append((HEADER, 'not made from these texts and translations: run update', ''))
    report(bad)
    print(f'gen_menu_lang: {len(texts)} texts, {len(pos)} languages, {len(bad)} problems')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

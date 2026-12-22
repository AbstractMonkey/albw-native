#!/usr/bin/env python3
"""The menu's translations (docs/specs/SPEC-menu-language.md 6): the texts marked in native/platform/ with the macros
of menu_lang.h, translations/menu/<language>.po (what a translator edits) and native/platform/menu_lang_data.h (made
of both, committed).

    gen_menu_lang.py extract    list the marked texts: slots, text, comments, places
    gen_menu_lang.py update     bring the .po files up to date with the code, then write the header; an empty .po
                                file (a new language) is filled with every text
    gen_menu_lang.py header     write the header only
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
    'pace_sub_reason_name: only in the log': ['ok', 'frame rate 60'],
}
ALLOWED_TEXTS = {t for texts in ALLOWED.values() for t in texts}

# ---------------------------------------------------------------------- where the code shows text
# calls whose string arguments are shown (from this argument on)
SINKS = {'ui_text': 0, 'ui_text_n': 0, 'ui_text_halo': 0, 'ui_text_outlined': 0, 'ui_text_centered_y': 0,
         'ui_text_clipped_left': 0, 'ui_draw_wrapped_text': 0, 'ui_text_width': 0, 'ui_text_width_n': 0,
         'ui_text_wrap': 0, 'ui_osd_toast': 0, 'menu_set_note': 0, 'ui_fmt': 2}
# functions, tables and #defines (a name ending in * is a prefix) in which every string is shown
SCOPES = ('UI_SEC_NAMES', 'language_names', 'bind_action_label', 'menu_scoped_label', 'menu_upd_install_label',
          'menu_bind_conflict', 'menu_value_name', 'menu_item_modified', 'menu_help', 'menu_describe_row', 'menu_pad_legend', 'menu_draw',
          'menu_title_hint', 'ne_draw', 'ui_blit_preview_target', 'ui_draw_live_preview', 'ui_osd_draw',
          'ui_draw_prewarm_card', 'plat_qol_slot_preview', 'pause_help_text', 'qol_cvd_name', 'layout_preset_name', 'NAMES',
          'pace_sub_reason_name', 'update_ui_startup_text', 'update_ui_status_text', 'update_ui_banner_text',
          'update_ui_open_releases', 'ui_state_date', 'ui_state_note', 'ui_ne_legend', 'ui_ne_hint_lines', 'UI_NE_*')
# buffers of shown text: written with ui_fmt, never compared
SHOWN = {'lbl', 'val', 'lbls', 'vals', 'def_buf', 'def_txt', 'conf_txt', 'pnote', 'zbuf', 'zval', 'sbuf', 'badge_txt',
         'padleg'}
# calls whose strings are not shown
NOT_SHOWN = {'getenv', 'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'strchr', 'strrchr', 'strcspn', 'fprintf',
             'printf', 'fopen', 'SDL_OpenURL', 'ui_strcasestr'}
LOGS = {'fprintf', 'printf', 'SDL_Log'}
FORMAT_ARG = {'ui_fmt': 2, 'snprintf': 2, 'menu_set_note': 0, 'fprintf': 1, 'printf': 0, 'vsnprintf': 2}

MARKS = {'TR': (0, 0), 'TRF': (0, 1), 'TRC': (1, 0), 'N_': (0, 0), 'NC_': (1, 0), 'NF_': (0, 1)}   # (context, format)
PLACED = {'TR': 0, 'TRC': 0, 'TRV': 0, 'TRF': 1, 'TRFV': 1}   # used where shown: 1 = as a printf format
CONV = re.compile(r'%[-+ #0]*(?:\*|\d+)?(?:\.(?:\*|\d+)?)?(?:hh|h|ll|l|z|j|t)?[diouxXeEfgGcsp%]')


# ---------------------------------------------------------------------- C
class Tok:
    __slots__ = ('kind', 'val', 'line', 'col', 'notes', 'calls', 'scope', 'define', 'table')

    def __init__(self, kind, val, line, col=0, notes=()):
        self.kind, self.val, self.line, self.col, self.notes = kind, val, line, col, notes
        self.calls, self.scope, self.define, self.table = (), '', '', False


TOKEN = re.compile(r"""(?P<comment>/\*.*?\*/|//[^\n]*)|(?P<splice>\\\r?\n)|(?P<nl>\n)|(?P<space>[ \t\r\f\v]+)
    |(?P<str>"(?:[^"\\\n]|\\.)*")|(?P<chr>'(?:[^'\\\n]|\\.)*')|(?P<id>[A-Za-z_]\w*)|(?P<num>\.?\d[\w.]*)|(?P<p>.)""",
                   re.S | re.X)
ESC = re.compile(r'\\(?:x([0-9A-Fa-f]+)|([0-7]{1,3})|u([0-9A-Fa-f]{4})|(.))', re.S)
SIMPLE = {'n': '\n', 't': '\t', 'r': '\r', 'a': '\a', 'b': '\b', 'f': '\f', 'v': '\v'}


def c_string(lit):
    """the text of a C string literal (its bytes are UTF-8)"""
    def rep(m):
        x, o, u, s = m.groups()
        b = bytes([int(x, 16) & 255]) if x else bytes([int(o, 8) & 255]) if o else \
            chr(int(u, 16)).encode() if u else SIMPLE.get(s, s).encode('latin-1')
        return b.decode('latin-1')
    return ESC.sub(rep, lit[1:-1].encode().decode('latin-1')).encode('latin-1').decode('utf-8', 'replace')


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


def scan(toks):
    """for each token: the calls it is an argument of ((name, argument number), innermost last), the function,
    file-scope table or #define it belongs to, and whether it stands in a { } initializer"""
    stack, kept, scope, define, prev = [], [], '', '', None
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
        t.scope, t.define = define or scope, define
        t.calls = tuple((n, a) for b, n, a in stack if b == '(' and n)
        t.table = any(b == '{=' for b, _, _ in stack)
        if p in ('(', '[', '{'):
            if p == '{' and i > 1 and toks[i - 1].kind == 'str' and toks[i - 2].val == 'extern':
                continue
            name = prev.val if p == '(' and prev is not None and prev.kind == 'id' and prev.val not in NOT_CALLS else None
            if p == '{' and not stack and not define:
                scope = owner(toks, i)
            if p == '{' and prev is not None and (prev.val == '=' or t.table):
                p = '{='
            stack.append([p, name, 0])
        elif p == ',' and stack:
            stack[-1][2] += 1
        elif p == ';' and not stack:
            scope = ''
        prev = t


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
    texts, bad, defs, uses = {}, [], {}, []
    folder = os.path.join(root, SRC)
    for f in sorted(os.listdir(folder)):
        if not f.endswith(('.c', '.h')) or f in SKIP:
            continue
        path = f'{SRC}/{f}'
        with open(os.path.join(folder, f), encoding='utf-8') as fh:
            toks, tr = lex(fh.read())
        marked = set()   # the string tokens inside a mark
        for i, t in enumerate(toks):
            if t.kind != 'id':
                continue
            call = i + 1 < len(toks) and toks[i + 1].val == '('
            here = f'{path}:{t.line}'
            if t.val in MARKS and call:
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
                if t.define:
                    defs[t.define] = fmt
            if t.val in PLACED and call:
                fmt = PLACED[t.val]
                name, arg = t.calls[-1] if t.calls else ('', 0)
                in_format = FORMAT_ARG.get(name) == arg
                if fmt and not in_format:
                    bad.append((here, f'{t.val}() is only for the format argument of ui_fmt or menu_set_note', ''))
                elif not fmt and in_format:
                    bad.append((here, f'{t.val}() is plain text, used here as a printf format: "%s", or TRF()', ''))
                if any(n in LOGS for n, _ in t.calls):
                    bad.append((here, 'a translated text in the log: logs stay in English', ''))
            if t.val == 'snprintf' and call and not t.define:
                dst = args_of(toks, i)[0]
                if dst and (dst[0].val in SHOWN or in_scope(t.scope)):
                    bad.append((here, 'shown text is written with ui_fmt(), which cuts no character in half', ''))
            if t.val in ('strcmp', 'strcasecmp', 'strstr', 'ui_strcasestr') and call:
                a = args_of(toks, i)[0]
                if a and a[0].val in SHOWN:
                    bad.append((here, 'shown text is compared: it is another text in another language', ''))
            uses.append((t, here))
        i = 0
        while i < len(toks):
            j = i
            while j < len(toks) and toks[j].kind == 'str':
                j += 1
            if j > i:
                t, s = toks[i], literal(toks[i:j])
                wide = i and toks[i - 1].kind == 'id' and toks[i - 1].val in ('u', 'L', 'U')
                if id(t) not in marked and not wide and shown(t) and has_words(s) and s not in ALLOWED_TEXTS:
                    bad.append((f'{path}:{t.line}', 'shown without TR(), TRF(), TRC(), N_(), NC_() or NF_(), and not on the '
                                'list of what stays English', s))
            i = max(j, i + 1)
    for t, here in uses:   # a #define's text is translated where it is used
        if t.val in defs and not t.define:
            want = 'TRFV' if defs[t.val] else 'TRV'
            if not t.table and not (t.calls and t.calls[-1][0] == want):
                bad.append((here, f'{t.val} is shown without {want}()', ''))
    for e in texts.values():
        bad += check_text(e)
    return texts, bad


def in_scope(name):
    return bool(name) and any(name == s or s.endswith('*') and name.startswith(s[:-1]) for s in SCOPES)


def shown(t):
    for name, arg in reversed(t.calls):
        if name in NOT_SHOWN:
            return False
        if name in SINKS:
            return arg >= SINKS[name]
    return in_scope(t.scope)


def has_words(s):
    return any(c.isalpha() for c in CONV.sub('', s))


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

    def map(self, old=False):
        return {e['key']: e for e in (self.old + self.entries if old else self.entries)}


PO_HEAD = 'Language: {}\nContent-Type: text/plain; charset=UTF-8\nContent-Transfer-Encoding: 8bit\nX-Made-By: \n' \
          'X-Checked-By: \nX-Native-Reviewer: none yet\n'


def read_po(path):
    po = Po()
    with open(path, encoding='utf-8', newline='') as f:
        src = f.read()
    if '\r' in src:
        po.bad.append((1, 'line ends are CR LF, not LF', ''))
    new = lambda: {'notes': [], 'auto': [], 'refs': [], 'flags': [], 'old': False, 'line': 0}  # noqa: E731
    e, field = new(), None

    def end():
        nonlocal e, field
        if 'msgid' in e and 'msgstr' in e:
            e['key'] = e['msgctxt'] + '\004' + e['msgid'] if 'msgctxt' in e else e['msgid']
            if e['key'] == '' and po.head is None and not po.entries:
                po.head, po.head_notes = e['msgstr'], e['notes']
            else:
                (po.old if e['old'] else po.entries).append(e)
        elif 'msgid' in e or 'msgctxt' in e:
            po.bad.append((e['line'], 'msgid without msgstr', e.get('msgid', '')))
        e, field = new(), None

    for n, raw in enumerate(src.split('\n'), 1):
        s = raw.strip()
        if not s:
            end()
            continue
        old = s.startswith('#~')
        if old:
            s = s[2:].strip()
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
        m = re.match(r'(msgctxt|msgid|msgstr)?\s*("(?:[^"\\]|\\.)*")$', s)
        if not m or not (m.group(1) or field):
            po.bad.append((n, 'cannot read this line', s))
            continue
        if m.group(1):
            if field == 'msgstr' or m.group(1) in e:
                end()
            field = m.group(1)
            e[field], e['old'] = '', old
            e['line'] = e['line'] or n
        e[field] += c_string(m.group(2))
    end()
    return po


def po_string(s):
    s = s.replace('\\', '\\\\').replace('"', '\\"').replace('\t', '\\t')
    if '\n' not in s:
        return f'"{s}"'
    return '\n'.join(['""'] + [f'"{x}\\n"' for x in s.split('\n')[:-1]] + ([f'"{s.split(chr(10))[-1]}"'] if s[-1] != '\n' else []))


def write_po(lang, texts, po):
    """the file's text: the marked texts in the order of the code, then what is no longer in it as #~ lines"""
    have = po.map(old=True)
    out = [f'# {n}' if n else '#' for n in po.head_notes]
    out += ['msgid ""', 'msgstr ' + po_string(po.head or PO_HEAD.format(lang)), '']
    for t in texts.values():
        e = have.get(t.key, {})
        out += [f'# {n}' if n else '#' for n in e.get('notes', [])]
        context = f' (context: {t.ctx})' if t.ctx else ''
        out += [f'#. {", ".join(t.slots)}{context}'] + [f'#. {n}' for n in t.notes]
        out += [f'#: {" ".join(t.files)}'] + (['#, c-format'] if t.cformat else [])
        out += ([f'msgctxt {po_string(t.ctx)}'] if t.ctx else []) + [f'msgid {po_string(t.en)}']
        out += [f'msgstr {po_string(e.get("msgstr", ""))}', '']
    for key, e in have.items():
        if key not in texts and e['msgstr']:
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
KEEP = re.compile(r'(?<![A-Za-z0-9])F(?:[1-9]|1[0-2])(?![0-9A-Za-z])|ALBW_\w+|\{A\}|\bREADME\b|\b(?:portuguese|chinese)\b(?= folder)')
FILE = re.compile(r'\.(?:cfg|log|bin|png|txt|md)$|^[\w.~-]+/$|/.*[.~]|[.~].*/')


def kept_words(en):
    """what every translation must hold as it is: keys F1..F12, ALBW_ variables, {A}, file and folder names"""
    words = [w.strip('.,:;()"!?') for w in re.split(r'[\s|]+', en)]
    return KEEP.findall(en) + [w for w in words if FILE.search(w) and '%' not in w] + \
        [w for w in re.split(r'[\s|:]+', en) if re.fullmatch(r'[\w.~-]+/', w)]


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
        if w not in s or re.fullmatch(r'F\d+', w) and w not in KEEP.findall(s):
            bad.append(f'{w} is missing')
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
    if re.search('[\u00a0\u00ad\u061c\u200b-\u200f\u202a-\u202f\u2060-\u2069\ufeff]', s):
        bad.append('an invisible character: the script and the menu add those')
    return bad


def read_pos(root):
    out = {}
    for lang in LANGS:
        path = os.path.join(root, PO, lang + '.po')
        if os.path.exists(path):
            out[lang] = read_po(path)
    return out


def check_pos(texts, pos):
    bad = []
    for lang, po in pos.items():
        path = f'{PO}/{lang}.po'
        bad += [(f'{path}:{n}', why, s) for n, why, s in po.bad]
        if not re.search(rf'^Language: {lang}$', po.head or '', re.M):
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
            elif not e['msgstr']:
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
    """keys: every text that has a translation; an untranslated one shows its English"""
    done = {lang: {k: e['msgstr'] for k, e in po.map().items() if k in texts and e['msgstr']} for lang, po in pos.items()}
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
    return '\n'.join(out)


# ---------------------------------------------------------------------- commands
def write(path, text):
    if os.path.exists(path):
        with open(path, encoding='utf-8', newline='') as f:
            if f.read() == text:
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
    pos = read_pos(root)
    if argv[0] == 'update':
        unread = [(f'{PO}/{lang}.po:{n}', why, s) for lang, po in pos.items() for n, why, s in po.bad]
        if unread:   # what cannot be read would be lost
            report(unread)
            return 1
        for lang in pos:
            path = os.path.join(root, PO, lang + '.po')
            if write(path, write_po(lang, texts, pos[lang])):
                print(f'{PO}/{lang}.po written')
            pos[lang] = read_po(path)
    head = make_header(texts, pos)
    if argv[0] in ('update', 'header'):
        if write(os.path.join(root, HEADER), head):
            print(f'{HEADER} written')
        if bad and argv[0] == 'update':
            print(f'{len(bad)} problems in the code: run check')
        return 0
    bad += check_pos(texts, pos)
    path = os.path.join(root, HEADER)
    if not os.path.exists(path) or open(path, encoding='utf-8', newline='').read() != head:
        bad.append((HEADER, 'not made from these texts and translations: run update', ''))
    report(bad)
    print(f'gen_menu_lang: {len(texts)} texts, {len(pos)} languages, {len(bad)} problems')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

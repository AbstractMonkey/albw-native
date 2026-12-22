#!/usr/bin/env python3
"""save_compare.py -- check and compare the game's own save files (GPU-independent; SPEC-route-gate 4.3)

  tools/save_compare.py REF_DIR NEW_DIR [--rom ROM]    validity of NEW_DIR, then a masked compare with REF_DIR
  tools/save_compare.py check DIR                      validity only
  tools/save_compare.py expect DIR                     print a .save expectation file (masked md5s + facts)
  tools/save_compare.py patch DIR --set 0xC3=1 [--slot N ...]   set block-1 bytes and fix the CRC

A save folder is what ALBW_SAVE_DIR holds: savedata/Save_N.bin (0x1604 bytes), savedata/SaveCommon.bin
(0x200), savedata.format (text), backup/latest/ (save_guard.h: a copy of the last committed set) and
sharedext/.../gamecoin.dat (the Play Coin file, dated by host local time: never compared). backup/auto-NN/
(the start-up copies of the saves a run began with) is not compared either. A valid folder has SaveCommon.bin
and Save_0..2.bin in savedata/ and backup/latest/ (every committed save writes them all).

Layout: docs/research/save-layout-notes.md (the one table; tools/item_save.py writes the same offsets).
Save_N.bin has three CRC-32 (zlib, little-endian) blocks: 0x000..0xDFB -> 0xDFC, 0xE00..0x13FB -> 0x13FC,
0x1400..0x15FB -> 0x15FC; SaveCommon.bin 0x000..0x1FB -> 0x1FC. The CRC words are validated, never
compared. Mask: 0x260..0x261 of each Save_N.bin (a u16 set at random when the slot is created,
SPEC-route-gate section 3); it grows only by observed, explained bytes.

With --rom, an event-flag difference also names the game flag id (saved bit = ro_0069BC52[id]: the table is
read from the ROM's code at run time, never stored here). Standard library only. Exit status: 0 same / valid,
1 different / invalid, 2 usage.
"""
import argparse
import hashlib
import os
import struct
import sys
import zlib

SAVE_SIZE = 0x1604
COMMON_SIZE = 0x200
SAVE_BLOCKS = ((0x0000, 0x0DFC), (0x0E00, 0x13FC), (0x1400, 0x15FC))   # (start, CRC offset)
COMMON_BLOCKS = ((0x000, 0x1FC),)
MASK = {'save': [(0x260, 0x262)], 'common': []}
SKIP = ('gamecoin.dat',)
SLOTS = 3
REQUIRED = ['SaveCommon.bin'] + [f'Save_{i}.bin' for i in range(SLOTS)]   # in savedata/ and backup/latest/

COURSES = ['FieldLight', 'FieldDark', 'IndoorLight', 'IndoorDark', 'CaveLight', 'CaveDark', 'Dummy7',
           'CrossBattle', 'Demo', 'DungeonEast', 'DungeonWind', 'DungeonWater', 'DungeonDokuro',
           'DungeonKame', 'DungeonHera', 'DungeonSand', 'DungeonIce', 'DungeonHagure', 'DungeonGanon',
           'DungeonDark', 'DungeonBoss', 'AttractionLight', 'AttractionDark', 'EnemyAttackS', 'EnemyAttackM',
           'EnemyAttackL']
BOTTLE = {0: 'empty', 1: 'fairy', 2: 'red potion', 3: 'yellow potion', 4: 'purple potion', 5: 'blue potion'}
ITEMS = {0xC8: 'sword', 0xC9: 'shield', 0xCA: 'bombs', 0xCB: 'boomerang', 0xCC: 'bow', 0xCD: 'bow of light',
         0xCE: 'hammer', 0xCF: 'sand rod', 0xD0: 'fire rod', 0xD1: 'ice rod', 0xD2: 'tornado rod',
         0xD3: 'hookshot', 0xD4: 'lamp', 0xD5: 'net', 0xD6: 'hint glasses', 0xD7: 'bell', 0xD8: 'fruit 1',
         0xD9: 'fruit 2', 0xDA: 'bottle 1 owned', 0xDB: 'bottle 2 owned', 0xDC: 'bottle 3 owned',
         0xDD: 'bottle 4 owned', 0xDE: 'bottle 5 owned', 0xDF: "Ravio's bracelet"}


def crc32(b):
    return zlib.crc32(bytes(b)) & 0xFFFFFFFF


def _blocks(kind):
    return SAVE_BLOCKS if kind == 'save' else COMMON_BLOCKS


def fix_crcs(buf, kind):
    """recompute every block CRC of a bytearray in place"""
    for start, at in _blocks(kind):
        struct.pack_into('<I', buf, at, crc32(buf[start:at]))
    return buf


def crc_problems(buf, kind, label):
    out = []
    for start, at in _blocks(kind):
        if len(buf) < at + 4:
            continue
        want = crc32(buf[start:at])
        got = struct.unpack_from('<I', buf, at)[0]
        if want != got:
            out.append(f'{label}: CRC at 0x{at:X} is {got:08x}, block 0x{start:X}..0x{at - 1:X} gives {want:08x}')
    return out


def kind_of(name):
    if name == 'SaveCommon.bin':
        return 'common'
    if name.startswith('Save_') and name.endswith('.bin'):
        return 'save'
    return None


def size_of(kind):
    return SAVE_SIZE if kind == 'save' else COMMON_SIZE


def name_offset(off, rom_table=None):
    """the field a Save_N.bin byte belongs to (save-layout-notes.md section 2)"""
    if off < 0x0C:
        return ('course id', 'scene', 'entry point')[off // 4] + ' of the last save'
    if off < 0x40:
        return 'area key (message label)'
    if off < 0xC0:
        bit0 = (off - 0x40) * 8
        return f'event flag bit {bit0}..{bit0 + 7}'
    if off == 0xC0:
        return 'current hearts (quarter hearts)'
    if off == 0xC1:
        return 'max hearts (quarter hearts)'
    if off == 0xC2:
        return 'heart pieces'
    if 0xC3 <= off <= 0xC7:
        return f'bottle {off - 0xC2} contents'
    if off in ITEMS:
        return f'item level: {ITEMS[off]}'
    if 0xC8 <= off <= 0xF4:
        return f'item level slot {off - 0xC8:#x}'
    if off in (0x18E, 0x18F):
        return 'rupees (u16)'
    if off == 0x190:
        return 'Maiamai found'
    if off == 0x191:
        return 'Maiamai on hand'
    if off < 0x260:
        return f'item record +{off - 0xC0:#x}'
    if off < 0x262:
        return 'slot id (random, masked)'
    if off < 0x560:
        return f'block-1 data {off:#x} (not decoded)'
    if off < 0xD60:
        c, r = divmod(off - 0x560, 0x40)
        cn = COURSES[c] if c < len(COURSES) else 'dummy'
        if r < 0x20:
            return f'course {c} ({cn}) local flags {r * 8}..{r * 8 + 7}'
        if r < 0x30:
            return f'course {c} ({cn}) shared flags {0x100 + (r - 0x20) * 8:#x}..{0x100 + (r - 0x20) * 8 + 7:#x}'
        return f'course {c} ({cn}) entry +{r:#x} (untouched by the flag copiers)'
    if off < 0xD76:
        return 'player name (UTF-16LE)'
    if off == 0xD76:
        return 'hero-mode flag (0xD76)'
    if off < 0xDFC:
        return f'block-1 data {off:#x} (not decoded)'
    if off < 0xE00:
        return 'block-1 CRC'
    if off < 0x13FC:
        return f'block 2 (records) +{off - 0xE00:#x}'
    if off < 0x1400:
        return 'block-2 CRC'
    if off < 0x15FC:
        return f'block 3 +{off - 0x1400:#x}'
    if off < 0x1600:
        return 'block-3 CRC'
    if off == 0x1600:
        return 'never-started flag'
    return f'tail {off:#x}'


def _rom_flag_ids(rom):
    """saved bit -> game flag id, from the u16 table ro_0069BC52 in the game's code (code.bin is loaded at
    0x00100000). ROM: a code.bin, or a .3ds whose code tools/extract_code.py already wrote to
    build/rom/eu_code.bin. None when it cannot be read (the names then go without the id)."""
    code = rom if rom and rom.endswith('.bin') else \
        os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'rom', 'eu_code.bin')
    if not os.path.isfile(code):
        return None
    data = open(code, 'rb').read()
    off = 0x0069BC52 - 0x00100000
    if off + 2 * 1017 > len(data):
        return None
    inv = {}
    for gid in range(1017):
        bit = struct.unpack_from('<H', data, off + 2 * gid)[0]
        inv.setdefault(bit, gid)
    return inv


def describe(off, old, new, flag_ids=None):
    where = name_offset(off)
    if 0x40 <= off < 0xC0:
        parts = []
        for k in range(8):
            if (old ^ new) >> k & 1:
                bit = (off - 0x40) * 8 + k
                st = 'set' if new >> k & 1 else 'cleared'
                gid = f' (game flag {flag_ids[bit]})' if flag_ids and bit in flag_ids else ''
                parts.append(f'event flag bit {bit}{gid} {st}')
        return f'{off:#06x}: ' + ', '.join(parts)
    if 0xC3 <= off <= 0xC7:
        return f'{off:#06x} {where}: {BOTTLE.get(old, old)} -> {BOTTLE.get(new, new)}'
    return f'{off:#06x} {where}: {old:#04x} -> {new:#04x}'


def masked(buf, kind):
    b = bytearray(buf)
    for s, e in MASK[kind]:
        b[s:e] = bytes(e - s)
    for _, at in _blocks(kind):
        if len(b) >= at + 4:
            b[at:at + 4] = bytes(4)
    return bytes(b)


def masked_md5(path):
    kind = kind_of(os.path.basename(path))
    data = open(path, 'rb').read()
    if kind:
        data = masked(data, kind)
    return hashlib.md5(data).hexdigest()[:10]


def _files(d):
    """relative paths of the compared files of a save folder (not backup/auto-NN: the start-up copies the game
    makes of the saves it found, save_guard.h; a run that starts from a save always has one more)"""
    out = []
    for root, dirs, names in os.walk(d):
        if os.path.relpath(root, d).replace(os.sep, '/') == 'backup':
            dirs[:] = [x for x in dirs if not x.startswith('auto-')]
        dirs.sort()
        for n in sorted(names):
            if n in SKIP:
                continue
            out.append(os.path.relpath(os.path.join(root, n), d).replace(os.sep, '/'))
    return out


def validate_dir(d, complete=True):
    """sizes and CRCs of every save file; backup/latest equals savedata. complete: savedata/ has SaveCommon.bin
    and Save_0..2.bin and backup/latest/ exists (every save the game commits writes them all: Codex review F5)"""
    probs = []
    sd = os.path.join(d, 'savedata')
    if not os.path.isdir(sd):
        return [f'{d}: no savedata/ folder']
    names = sorted(n for n in os.listdir(sd) if kind_of(n))
    for n in (REQUIRED if complete else ['SaveCommon.bin']):
        if n not in names:
            probs.append(f'savedata/{n} missing')
    if complete and not os.path.isdir(os.path.join(d, 'backup', 'latest')):
        probs.append('backup/latest/ missing (save_guard: the copy of the last committed set)')
    for sub in ('savedata', 'backup/latest'):
        p = os.path.join(d, sub)
        if not os.path.isdir(p):
            continue
        for n in sorted(os.listdir(p)):
            k = kind_of(n)
            if not k:
                continue
            b = open(os.path.join(p, n), 'rb').read()
            if len(b) != size_of(k):
                probs.append(f'{sub}/{n}: size {len(b):#x}, expected {size_of(k):#x}')
                continue
            probs += crc_problems(b, k, f'{sub}/{n}')
    lat = os.path.join(d, 'backup', 'latest')
    if os.path.isdir(lat):
        for n in names:
            a, b = os.path.join(sd, n), os.path.join(lat, n)
            if not os.path.isfile(b):
                probs.append(f'backup/latest/{n} missing')
            elif open(a, 'rb').read() != open(b, 'rb').read():
                probs.append(f'backup/latest/{n} differs from savedata/{n} (save_guard: latest is the last committed set)')
    return probs


def compare_files(ref, new, rel, flag_ids=None, limit=40):
    a, b = open(ref, 'rb').read(), open(new, 'rb').read()
    kind = kind_of(os.path.basename(rel))
    if rel.endswith('.format'):
        return [] if a == b else [f'{rel}: text differs ({a[:60]!r} -> {b[:60]!r})']
    if not kind:
        return [] if a == b else [f'{rel}: differs']
    if len(a) != len(b):
        return [f'{rel}: size {len(a):#x} -> {len(b):#x}']
    ma, mb = masked(a, kind), masked(b, kind)
    out = []
    for off in range(len(ma)):
        if ma[off] != mb[off]:
            what = describe(off, ma[off], mb[off], flag_ids) if kind == 'save' else f'{off:#05x}: {ma[off]:#04x} -> {mb[off]:#04x}'
            out.append(f'{rel} {what}')
            if len(out) >= limit:
                out.append(f'{rel}: ... more differences')
                break
    return out


def compare_dirs(ref, new, rom=None):
    flag_ids = _rom_flag_ids(rom) if rom else None
    out = []
    rf, nf = _files(ref), _files(new)
    for rel in sorted(set(rf) | set(nf)):
        if rel not in nf:
            out.append(f'{rel}: missing in {new}')
        elif rel not in rf:
            out.append(f'{rel}: not in the reference')
        else:
            out += compare_files(os.path.join(ref, rel), os.path.join(new, rel), rel, flag_ids)
    return out


# ------------------------------------------------------------- expectation files (tools/routes/NAME.save)
# md5 <relpath> <masked md5, 10 hex>
# fact <relpath> <offset> <hex bytes>  [# what]
FACTS = ((0x00, 4), (0x04, 4), (0x08, 4), (0x40, 2), (0xC0, 2), (0xE7, 1), (0x18E, 2))


def make_expect(d):
    lines = []
    for rel in _files(d):
        if rel.startswith('backup/'):
            continue   # validated against savedata/ instead
        lines.append(f'md5 {rel} {masked_md5(os.path.join(d, rel))}')
    for rel in _files(d):
        if rel.startswith('savedata/') and kind_of(os.path.basename(rel)) == 'save':
            b = open(os.path.join(d, rel), 'rb').read()
            if len(b) != SAVE_SIZE:
                continue
            for off, n in FACTS:
                lines.append(f'fact {rel} {off:#06x} {b[off:off + n].hex()}  # {name_offset(off)}')
    return '\n'.join(lines) + '\n'


def parse_expect(text):
    md5s, facts = {}, []
    for ln in text.splitlines():
        ln = ln.split('#', 1)[0].strip()
        if not ln:
            continue
        p = ln.split()
        if p[0] == 'md5' and len(p) == 3:
            md5s[p[1]] = p[2]
        elif p[0] == 'fact' and len(p) == 4:
            facts.append((p[1], int(p[2], 0), bytes.fromhex(p[3])))
        else:
            raise ValueError(f'bad expectation line: {ln}')
    return {'md5': md5s, 'facts': facts}


def check_expect(exp, d):
    out = []
    for rel, (_, off, want) in [(f[0], f) for f in exp['facts']]:
        p = os.path.join(d, rel)
        if not os.path.isfile(p):
            out.append(f'{rel}: missing')
            continue
        got = open(p, 'rb').read()[off:off + len(want)]
        if got != want:
            out.append(f'{rel} {off:#06x} {name_offset(off)}: expected {want.hex()}, got {got.hex()}')
    for rel, m in sorted(exp['md5'].items()):
        p = os.path.join(d, rel)
        if not os.path.isfile(p):
            out.append(f'{rel}: missing')
        elif masked_md5(p) != m:
            out.append(f'{rel}: masked md5 {masked_md5(p)}, expected {m}')
    return out


def patch_dir(d, sets, slots=(0,)):
    """write block-1 bytes of Save_N.bin (savedata/ and backup/latest/) and fix the CRC"""
    for off in sets:
        if not 0 <= off < SAVE_BLOCKS[0][1]:
            raise ValueError(f'{off:#x} is outside block 1 (0x000..0xDFB)')
    for n in slots:
        for sub in ('savedata', os.path.join('backup', 'latest')):
            p = os.path.join(d, sub, f'Save_{n}.bin')
            if not os.path.isfile(p):
                continue
            b = bytearray(open(p, 'rb').read())
            for off, v in sets.items():
                b[off] = v & 0xFF
            fix_crcs(b, 'save')
            with open(p, 'wb') as f:
                f.write(b)


def _kv(s):
    k, v = s.split('=', 1)
    return int(k, 0), int(v, 0)


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] in ('check', 'expect', 'patch'):
        ap = argparse.ArgumentParser(prog='save_compare.py ' + argv[0])
        ap.add_argument('dir')
        if argv[0] == 'patch':
            ap.add_argument('--set', action='append', default=[], type=_kv, required=True)
            ap.add_argument('--slot', action='append', type=int)
        a = ap.parse_args(argv[1:])
        if argv[0] == 'check':
            probs = validate_dir(a.dir)
            for p in probs:
                print(p)
            print('save-compare: ' + ('INVALID' if probs else 'VALID'))
            return 1 if probs else 0
        if argv[0] == 'expect':
            sys.stdout.write(make_expect(a.dir))
            return 0
        patch_dir(a.dir, dict(a.set), a.slot or [0])
        return 0
    ap = argparse.ArgumentParser(prog='save_compare.py', description=__doc__.split('\n')[0])
    ap.add_argument('ref')
    ap.add_argument('new')
    ap.add_argument('--rom')
    a = ap.parse_args(argv)
    probs = validate_dir(a.new) + compare_dirs(a.ref, a.new, a.rom)
    for p in probs:
        print(p)
    print('save-compare: ' + ('DIFFERENT' if probs else 'SAME'))
    return 1 if probs else 0


if __name__ == '__main__':
    sys.exit(main())

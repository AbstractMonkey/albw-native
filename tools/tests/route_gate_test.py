#!/usr/bin/env python3
"""tools/route_gate.py and tools/save_compare.py on synthetic files: route files, outcome-class verdicts,
log checks, the save-state stress verdict, the isolated environment, the game-save compare and its CRC
patcher. Standard library only; no ROM, no build, no game run (the real runs are WSL-only:
tools/route_gate.sh check)."""
import argparse
import contextlib
import hashlib
import io
import os
import struct
import sys
import tempfile
import unittest
import unittest.mock
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
sys.dont_write_bytecode = True

import route_gate as rg  # noqa: E402
import save_compare as sc  # noqa: E402


def md10(data):
    return hashlib.md5(data).hexdigest()[:10]


def hash_file(n, series=()):
    """n hash lines; series: (line, tag) branch points of a timing class (each class equals the previous one up
    to its own branch line, as the real classes do)"""
    out = []
    for i in range(1, n + 1):
        t = 'a'
        for at, tag in series:
            if i >= at:
                t = tag
        out.append(f'{i} {t}{i:08x} {i:08x}\n')
    return ''.join(out).encode()


PREFIX = 2667
A = hash_file(7001)
B = hash_file(7001, [(2668, 'b')])
C = hash_file(7001, [(2668, 'b'), (2669, 'c')])
BLOCK = rg.ClassBlock(renderer='Mesa | llvmpipe', prefix_lines=PREFIX, prefix_md5=md10(b''.join(A.splitlines(True)[:PREFIX])),
                      classes=[rg.Cls('A', 7001, md10(A), '-'), rg.Cls('B', 7001, md10(B), '2668')])
GL_LINE = 'GL: Mesa | llvmpipe (LLVM 20.1.2, 256 bits) | 4.5 (Core Profile) Mesa 25.2.8-0ubuntu1 (context 4.5)\n'
GOOD_LOG = (GL_LINE + 'route: f=7000 course 0 scene 26 (file 27)\n'
            'interp-producer: hash-summary lines=7001 read-failed=0 write-failed=0 unpresented=0 status=COMPLETE\n'
            'route: quit at f=7000\n')


class RouteFiles(unittest.TestCase):
    def test_parse_basic(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, 'tools', 'overnight'))
            with open(os.path.join(d, 'tools', 'overnight', 'p.txt'), 'w') as f:
                f.write('1:A,2:B,3:START,4:X\n')
            r = rg.parse_route('# comment\npress=@tools/overnight/p.txt:3\nroute=at 10;log\nroute=quit\n'
                               'expect=^route: quit at f=\\d+$\nforbid=route: blocked\nhash=classes\nlines=7001\n'
                               'env=ALBW_SS_AT=5600:save:1\nfrom=vane\nsave=unchanged\ntimeout=900\n'
                               'save_patch=0xC3=1 0xDA=1\nexperimental=1\n', name='x', root=d)
        self.assertEqual(r.press, '1:A,2:B,3:START')
        self.assertEqual(r.route, 'at 10;log;quit')
        self.assertEqual(r.hash, 'classes')
        self.assertEqual(r.lines, 7001)
        self.assertEqual(r.env, {'ALBW_SS_AT': '5600:save:1'})
        self.assertEqual(r.from_route, 'vane')
        self.assertEqual(r.save, 'unchanged')
        self.assertEqual(r.timeout, 900)
        self.assertEqual(r.save_patch, {0xC3: 1, 0xDA: 1})
        self.assertTrue(r.experimental)
        self.assertTrue(any(p.search('route: quit at f=12') for p in r.expect))
        self.assertTrue(any(p.search('route: blocked goto 1 2') for p in r.forbid))

    def test_unknown_key_and_bad_values_refused(self):
        for bad in ('colour=red\n', 'hash=maybe\n', 'save=sometimes\n', 'lines=many\n', 'expect=(\n',
                    'save_patch=0xC3\n', 'noequals\n', 'check=other\n', 'expect_end=x\n'):
            with self.assertRaises(rg.RouteError, msg=bad):
                rg.parse_route(bad, name='bad', root=ROOT)

    def test_hash_classes_needs_lines(self):
        with self.assertRaises(rg.RouteError):
            rg.parse_route('route=quit\nhash=classes\n', name='x', root=ROOT)

    def test_committed_routes_parse(self):
        names = rg.list_routes(ROOT)
        for need in ('r7000', 'vane', 'ss', 'ssfresh', 'death', 'ssstress'):
            self.assertIn(need, names)
        for n in names:
            r = rg.load_route(n, ROOT)
            self.assertTrue(r.route.rstrip().endswith('quit'), n)
            if r.hash == 'classes':
                blocks = rg.load_classes(n, ROOT)
                self.assertTrue(blocks, n)
                for b in blocks.values():
                    self.assertTrue(all(c.lines == r.lines for c in b.classes), n)
            if r.save == 'compare':
                rg.load_save_expect(n, ROOT)   # parses

    def test_sets(self):
        self.assertEqual(rg.expand_targets(['quick'], ROOT), ['r7000'])
        self.assertEqual(rg.expand_targets(['ss'], ROOT), ['ss'])   # a route name is never a set name
        self.assertEqual(rg.expand_targets(['states'], ROOT), ['ss', 'ssfresh'])
        for name in rg.SETS:
            self.assertNotIn(name, rg.list_routes(ROOT))
        self.assertEqual(rg.expand_targets([], ROOT), ['vane'])
        allr = rg.expand_targets(['all'], ROOT)
        self.assertIn('vane', allr)
        self.assertNotIn('death_fairy', allr)   # experimental routes stay out of "all"
        with self.assertRaises(rg.RouteError):
            rg.expand_targets(['nosuchroute'], ROOT)


class Classes(unittest.TestCase):
    def test_classes_roundtrip(self):
        text = rg.format_classes({BLOCK.renderer: BLOCK})
        got = rg.parse_classes(text)
        self.assertEqual(got[BLOCK.renderer].prefix_md5, BLOCK.prefix_md5)
        self.assertEqual([c.name for c in got[BLOCK.renderer].classes], ['A', 'B'])

    def test_listed_class_passes(self):
        v = rg.classify(A, BLOCK, 7001)
        self.assertEqual((v.status, v.cls), ('PASS', 'A'))
        v = rg.classify(B, BLOCK, 7001)
        self.assertEqual((v.status, v.cls), ('PASS', 'B'))

    def test_prefix_change_fails(self):
        lines = A.splitlines(True)
        lines[100] = b'101 deadbeef 0\n'
        v = rg.classify(b''.join(lines), BLOCK, 7001)
        self.assertEqual(v.status, 'FAIL')
        self.assertIn('prefix', v.why)

    def test_unlisted_class_undecided(self):
        v = rg.classify(C, BLOCK, 7001)
        self.assertEqual(v.status, 'UNDECIDED')
        self.assertEqual(v.fp, md10(C))

    def test_wrong_line_count_fails(self):
        v = rg.classify(A[:-len(A.splitlines(True)[-1])], BLOCK, 7001)
        self.assertEqual(v.status, 'FAIL')
        self.assertIn('lines', v.why)

    def test_first_diff_hint(self):
        self.assertEqual(rg.first_diff(A, B), 2668)
        self.assertEqual(rg.first_diff(A, A), None)

    def test_renderer_key(self):
        self.assertEqual(rg.renderer_key(GOOD_LOG), 'Mesa | llvmpipe')
        self.assertIsNone(rg.renderer_key('no gl here\n'))

    def test_route_decision(self):
        P, F, U = 'PASS', 'FAIL', 'UNDECIDED'
        self.assertEqual(rg.route_decision([P]), P)
        self.assertEqual(rg.route_decision([U, P]), P)   # a rerun landed in a listed class
        self.assertEqual(rg.route_decision([U, U]), U)
        self.assertEqual(rg.route_decision([P, F]), F)   # a crash in any run fails the route
        self.assertEqual(rg.route_decision([F, P]), F)
        self.assertEqual(rg.route_decision([]), 'SETUP')
        self.assertEqual(rg.exit_code(['PASS', 'PASS']), 0)
        self.assertEqual(rg.exit_code(['PASS', 'FAIL']), 1)
        self.assertEqual(rg.exit_code(['PASS', 'UNDECIDED']), 3)
        self.assertEqual(rg.exit_code(['PASS', 'SETUP']), 2)
        self.assertEqual(rg.exit_code(['FAIL', 'SETUP']), 1)

    def test_strict_pairs(self):
        # baseline / variant pairs: strict needs one same-class pair with identical hash files
        self.assertTrue(rg.strict_pair_ok([('A', A), ('B', B)], [('A', A)]))
        self.assertFalse(rg.strict_pair_ok([('B', B)], [('A', A)]))
        lines = A.splitlines(True)
        lines[5000] = b'5001 00 00\n'   # same class letter by a fluke is not identity
        self.assertFalse(rg.strict_pair_ok([('A', A)], [('A', b''.join(lines))]))

    def test_accept_and_rebaseline(self):
        blocks = {BLOCK.renderer: BLOCK}
        self.assertEqual(rg.accept_class(blocks, BLOCK.renderer, 'E', C, 7001)[BLOCK.renderer].classes[-1].first_diff,
                         '?')   # without the previous class's file
        out = rg.accept_class(blocks, BLOCK.renderer, 'E', C, 7001, prev_hash=B)
        b = out[BLOCK.renderer]
        self.assertEqual([c.name for c in b.classes], ['A', 'B', 'E'])
        self.assertEqual(b.classes[-1].md5, md10(C))
        self.assertEqual(b.classes[-1].first_diff, '2669')   # against the previous listed class (B)
        with self.assertRaises(rg.RouteError):   # a prefix mismatch is never accepted as a class
            lines = C.splitlines(True)
            lines[3] = b'x\n'
            rg.accept_class(blocks, BLOCK.renderer, 'F', b''.join(lines), 7001)
        with self.assertRaises(rg.RouteError):   # a name in use
            rg.accept_class(blocks, BLOCK.renderer, 'A', C, 7001)
        nb = rg.rebaseline({BLOCK.renderer: BLOCK}, 'New | gpu', [A, B, A], 7001, PREFIX)
        self.assertIn('New | gpu', nb)
        self.assertIn(BLOCK.renderer, nb)   # other renderers' blocks are kept
        self.assertEqual([c.name for c in nb['New | gpu'].classes], ['A', 'B'])
        with self.assertRaises(rg.RouteError):   # runs that disagree before the branch point
            lines = B.splitlines(True)
            lines[10] = b'x\n'
            rg.rebaseline({}, 'New | gpu', [A, b''.join(lines)], 7001, PREFIX)


class LogChecks(unittest.TestCase):
    def route(self, extra=''):
        return rg.parse_route('route=at 7000;quit\nhash=classes\nlines=7001\n' + extra, name='t', root=ROOT)

    def test_good_log(self):
        self.assertEqual(rg.check_log(GOOD_LOG, self.route(), 0), [])

    def test_default_forbids(self):
        for bad in ('\n==== ALBW crash: SIGSEGV\n', 'route: FAILED goto 1 2 at f=9\n',
                    "route: unknown step 'jump', route stopped\n", 'interp-hash-fail: submission 9: x\n',
                    'stub func_00123456 called\n', 'savestate: Save state 1 failed: compression\n',
                    'savestate: Cannot load state 1: not a state file\n', 'savestate: Cannot save state 1 now: x\n'):
            probs = rg.check_log(GOOD_LOG + bad, self.route(), 0)
            self.assertTrue(probs, bad)

    def test_ss_needs_a_state_another_process_can_load(self):
        # Codex round 2, H3: a state "this run only" (no fixed addresses) is refused by a fresh process
        # (savestate.c read_state), so ssfresh could not use it, but `save ss` made it the reference
        r = rg.load_route('ss', ROOT)
        log = GOOD_LOG.replace('lines=7001', 'lines=6400') + 'savestate: Loaded state 1\n'
        self.assertEqual(rg.check_log(log + 'savestate: Saved state 1 (24 MB)\n', r, 0), [])
        self.assertTrue(rg.check_log(log + 'savestate: Saved state 1 (24 MB) - this run only\n', r, 0))

    def test_interp_verify(self):
        # Codex review F11: an interp-verify-fail line passed, and with ALBW_INTERP_VERIFY set a failing (or
        # missing: verification never ran) verify-summary was not read
        self.assertTrue(rg.check_log(GOOD_LOG + 'interp-verify-fail: submission 9: MISMATCH\n', self.route(), 0))
        ok = ('interp-producer: final verify-summary verified=7000 mismatched=0 read-failed=0 unpresented=0 '
              'probe-fallbacks=0 skin=10/0 status=PASS\n')
        env = {'ALBW_INTERP': '1', 'ALBW_INTERP_VERIFY': '1'}
        self.assertEqual(rg.check_log(GOOD_LOG + ok, self.route(), 0, env), [])
        for bad in (ok.replace('mismatched=0', 'mismatched=2').replace('PASS', 'FAIL'),
                    ok.replace('unpresented=0', 'unpresented=1').replace('PASS', 'INCOMPLETE'), ''):
            self.assertTrue(rg.check_log(GOOD_LOG + bad, self.route(), 0, env), bad)
        # the route's own env= counts as well
        self.assertTrue(rg.check_log(GOOD_LOG, self.route('env=ALBW_INTERP_VERIFY=1\n'), 0))
        self.assertEqual(rg.check_log(GOOD_LOG, self.route(), 0, {'ALBW_INTERP_VERIFY': '0'}), [])

    def test_blocked_only_where_forbidden(self):
        log = GOOD_LOG + 'route: blocked goto 1 2 at f=9 pos 0 0 0\n'
        self.assertEqual(rg.check_log(log, self.route(), 0), [])
        self.assertTrue(rg.check_log(log, self.route('forbid=^route: blocked\n'), 0))

    def test_exit_quit_expect_summary(self):
        self.assertTrue(rg.check_log(GOOD_LOG, self.route(), 1))   # exit status
        self.assertTrue(rg.check_log(GOOD_LOG.replace('route: quit at f=7000\n', ''), self.route(), 0))
        self.assertTrue(rg.check_log(GOOD_LOG, self.route('expect=^route: reached\n'), 0))
        self.assertTrue(rg.check_log(GOOD_LOG.replace('status=COMPLETE', 'status=INCOMPLETE'), self.route(), 0))
        self.assertTrue(rg.check_log(GOOD_LOG.replace('lines=7001', 'lines=7000'), self.route(), 0))
        self.assertTrue(rg.check_log(GOOD_LOG.replace('interp-producer', 'other'), self.route(), 0))
        off = rg.parse_route('route=quit\nhash=off\n', name='t', root=ROOT)
        self.assertEqual(rg.check_log('route: quit at f=5\n', off, 0), [])

    def test_death_continue_must_not_end_at_the_title(self):
        # at the title the game has a player (1000, 1000, 1000) with full hearts: waitalive passes there, so a
        # Continue that lands on the title (or a Quit chosen by mistake) must not pass the death route
        r = rg.load_route('death', ROOT)
        log = self.DEATH_GOOD.replace('pos 0.000 0.000 -3.500', 'pos 1000.000 1000.000 1000.000')
        self.assertTrue(any('1000.000' in p for p in rg.check_log(log, r, 0)), rg.check_log(log, r, 0))
        self.assertEqual(rg.check_log(self.DEATH_GOOD, r, 0), [])

    DEATH_GOOD = (GL_LINE + 'route: f=3201 course 0 scene 26 (file 27)\n'
                  'route: death at f=3203 hp 0/12 action 0\n'
                  'route: player death (action 0x98, hp 0/12) at f=3204\n'
                  'route: f=3604 course 0 scene 26 (file 27)\n'
                  'route: alive at f=4100 hp 12/12 action 0\n'
                  'perf: t=200 fps=24\n'
                  'route: f=4400 course 2 scene 0 (file 1)\n'   # Link's house, as the run after PR #190 logged
                  'route: f=4400 pos 0.000 0.000 -3.500\n'
                  'route: f=4400 hp 12/12 action 0\n'
                  'interp-producer: hash-summary lines=4401 read-failed=0 write-failed=0 unpresented=0 status=COMPLETE\n'
                  'route: quit at f=4401\n')

    def test_death_continue_needs_link_alive_at_home_at_the_end(self):
        # Codex review F3: the expects matched anywhere and in any order; a run whose last log after Continue
        # has no player (or another course, or 0 hearts) passed
        r = rg.load_route('death', ROOT)
        self.assertEqual(rg.check_log(self.DEATH_GOOD, r, 0), [])
        bad = (GL_LINE + 'route: death at f=3203 hp 0/12 action 0\n'
               'route: player death (action 0x98, hp 0/12) at f=3204\n'
               'route: alive at f=4100 hp 12/12 action 0\n'
               'route: f=5200 course 8 scene 1 (file 2)\n'
               'route: f=5200 no player\n'
               'interp-producer: hash-summary lines=5201 read-failed=0 write-failed=0 unpresented=0 status=COMPLETE\n'
               'route: quit at f=5201\n')
        self.assertTrue(rg.check_log(bad, r, 0))
        no_hearts = self.DEATH_GOOD.replace('route: f=4400 hp 12/12', 'route: f=4400 hp 0/12')
        self.assertTrue(rg.check_log(no_hearts, r, 0))
        # still where he died: Continue did nothing
        field = self.DEATH_GOOD.replace('f=4400 course 2 scene 0 (file 1)', 'f=4400 course 0 scene 26 (file 27)')
        self.assertNotEqual(field, self.DEATH_GOOD)
        self.assertTrue(rg.check_log(field, r, 0))
        # a good block before the last "alive" line does not count: after it, no player
        early = (GL_LINE + 'route: death at f=3203 hp 0/12 action 0\n'
                 'route: player death (action 0x98, hp 0/12) at f=3204\n'
                 'route: f=3300 course 2 scene 0 (file 1)\n'
                 'route: f=3300 pos 0.000 0.000 -3.500\n'
                 'route: f=3300 hp 12/12 action 0\n'
                 'route: alive at f=4100 hp 12/12 action 0\n'
                 'route: f=4400 no player\n'
                 'interp-producer: hash-summary lines=4401 read-failed=0 write-failed=0 unpresented=0 status=COMPLETE\n'
                 'route: quit at f=4401\n')
        self.assertTrue(rg.check_log(early, r, 0))
        # #175 before PR #190: the crash and exit status come first
        crash = self.DEATH_GOOD.split('route: alive at')[0] + '==== ALBW crash: SIGSEGV (invalid memory access)\n'
        probs = rg.check_log(crash, r, -11)
        self.assertTrue(probs[0].startswith('exit status'), probs)
        self.assertTrue(probs[2].startswith('forbidden: ==== ALBW crash'), probs)

    DQ_GOOD = (GL_LINE + 'route: f=3201 course 0 scene 26 (file 27)\n'
               'route: f=3201 pos 6.000 3.000 50.000\n'
               'route: f=3201 hp 12/12 action 0\n'
               'route: hp 0 (was 12/12) at f=3202\n'
               'route: death at f=3203 hp 0/12 action 0\n'
               'route: player death (action 0x98, hp 0/12) at f=3204\n'
               'perf: t=200 fps=24\n'
               'route: f=4961 course 0 scene 26 (file 27)\n'
               'route: f=4961 pos 1000.000 1000.000 1000.000\n'
               'route: f=4961 hp 52/52 action 0x90\n'
               'route: quit at f=4962\n'
               'interp-producer: final hash-summary lines=4962 read-failed=0 write-failed=0 unpresented=0 '
               'status=COMPLETE\n')

    def test_death_quit_needs_field_game_over_and_title_at_the_end(self):
        # Codex review F4: the title expect matched the f=3200 log of a run that never left the title, and
        # waitdeath took the injected 0 hearts without a death action: such a run must fail
        r = rg.load_route('death_quit', ROOT)
        self.assertEqual(rg.check_log(self.DQ_GOOD, r, 0), [])
        bad = (GL_LINE + 'route: f=3200 pos 1000.000 1000.000 1000.000\n'
               'route: hp 0 (was 52/52) at f=3201\n'
               'route: death at f=3202 hp 0/52 action 0x90\n'
               'route: f=5000 no player\n'
               'interp-producer: final hash-summary lines=5001 read-failed=0 write-failed=0 unpresented=0 '
               'status=COMPLETE\n'
               'route: quit at f=5001\n')
        self.assertTrue(rg.check_log(bad, r, 0))
        # Game Over entered, but the run ends without a player (the title never came)
        no_player = self.DQ_GOOD.replace('route: f=4961 pos 1000.000 1000.000 1000.000\n'
                                         'route: f=4961 hp 52/52 action 0x90\n', 'route: f=4961 no player\n')
        self.assertTrue(rg.check_log(no_player, r, 0))
        # the title before the death, the field at the end
        swapped = self.DQ_GOOD.replace('pos 6.000 3.000 50.000', 'pos X').replace(
            'pos 1000.000 1000.000 1000.000', 'pos 6.000 3.000 50.000').replace('pos X', 'pos 1000.000 1000.000 1000.000')
        self.assertTrue(rg.check_log(swapped, r, 0))
        # no Game Over (no death action): 0 hearts alone is not a death
        self.assertTrue(rg.check_log(self.DQ_GOOD.replace('route: player death (action 0x98, hp 0/12) at f=3204\n', ''),
                                     r, 0))

    def test_judge_classes_without_hash_file_fails(self):
        with tempfile.TemporaryDirectory() as tree:
            os.makedirs(os.path.join(tree, 'tools', 'routes'))
            with open(os.path.join(tree, 'tools', 'routes', 't.classes'), 'w') as f:
                f.write(rg.format_classes({BLOCK.renderer: BLOCK}))
            run_dir = os.path.join(tree, 'run')
            os.makedirs(run_dir)
            with open(os.path.join(run_dir, 'log.txt'), 'w') as f:
                f.write(GOOD_LOG)
            gate = rg.Gate(tree, '/nonexistent', '/nonexistent', os.path.join(tree, 'ref'), 'x', out=lambda s: None)
            run = rg.Run('t', run_dir)
            gate.judge(self.route(), run)
            self.assertEqual(run.status, rg.FAIL, run.problems)
            with open(os.path.join(run_dir, 'hash.txt'), 'wb') as f:
                f.write(A)
            gate.judge(self.route(), run)
            self.assertEqual((run.status, run.cls), (rg.PASS, 'A'), run.problems)

    def judge_tree(self, tree, classes=True, bad_crc=True, hash_data=C):
        """a tree whose route t is hash=classes + save=compare, and a run of it with hash_data and a save
        (Save_0.bin with a bad block-1 CRC when bad_crc)"""
        os.makedirs(os.path.join(tree, 'tools', 'routes'))
        if classes:
            with open(os.path.join(tree, 'tools', 'routes', 't.classes'), 'w') as f:
                f.write(rg.format_classes({BLOCK.renderer: BLOCK}))
        good = os.path.join(tree, 'good')
        write_dir(good)
        with open(os.path.join(tree, 'tools', 'routes', 't.save'), 'w') as f:
            f.write(sc.make_expect(good))
        run_dir = os.path.join(tree, 'run')
        os.makedirs(run_dir)
        with open(os.path.join(run_dir, 'log.txt'), 'w') as f:
            f.write(GOOD_LOG)
        with open(os.path.join(run_dir, 'hash.txt'), 'wb') as f:
            f.write(hash_data)
        write_dir(os.path.join(run_dir, 'save'))
        if bad_crc:
            for sub in ('savedata', 'backup/latest'):
                p = os.path.join(run_dir, 'save', sub, 'Save_0.bin')
                b = bytearray(open(p, 'rb').read())
                b[0xC0] = 4   # hearts changed, CRC not
                open(p, 'wb').write(b)
        gate = rg.Gate(tree, '/nonexistent', '/nonexistent', os.path.join(tree, 'ref'), 'x', out=lambda s: None)
        return gate, rg.Run('t', run_dir)

    def test_save_problems_fail_whatever_the_class(self):
        # Codex review F1: an unlisted class (UNDECIDED) or a renderer without classes (SETUP) kept that status
        # when the save was bad, so a rerun landing in a class made the route PASS
        r = self.route('save=compare\n')
        for classes in (True, False):
            with tempfile.TemporaryDirectory() as tree:
                gate, run = self.judge_tree(tree, classes=classes)
                gate.judge(r, run)
                self.assertEqual(run.status, rg.FAIL, (classes, run.problems))
                self.assertTrue(any(p.startswith('save: ') for p in run.problems), run.problems)
                self.assertEqual(rg.route_decision([run.status, rg.PASS]), rg.FAIL)
        # the same runs with a good save keep the class verdict
        for classes, want in ((True, rg.UNDECIDED), (False, rg.SETUP)):
            with tempfile.TemporaryDirectory() as tree:
                gate, run = self.judge_tree(tree, classes=classes, bad_crc=False)
                gate.judge(r, run)
                self.assertEqual(run.status, want, run.problems)

    def test_stress_problems_fail_whatever_the_class(self):
        r = self.route('route=mem;save 0;mem\ncheck=ssstress\nvm_growth_mb=9\n')
        with tempfile.TemporaryDirectory() as tree:
            gate, run = self.judge_tree(tree, bad_crc=False)
            os.makedirs(os.path.join(run.dir, 'states'))
            gate.judge(r, run)   # no state saved: stress problems
            self.assertEqual(run.status, rg.FAIL, run.problems)

    def test_accept_refuses_a_run_with_save_problems(self):
        # Codex review F1: `save --accept-class` recorded a class from a run whose save was bad
        r = self.route('save=compare\n')
        with tempfile.TemporaryDirectory() as tree:
            gate, run = self.judge_tree(tree)
            with open(os.path.join(run.dir, 'verdict.txt'), 'w') as f:   # as judged before the fix
                f.write('UNDECIDED class=- fp=x renderer=Mesa | llvmpipe\n'
                        'save: savedata/Save_0.bin: CRC at 0xDFC is 0, block 0x0..0xDFB gives 1\n')
            before = open(os.path.join(tree, 'tools', 'routes', 't.classes')).read()
            a = type('A', (), {'run': run.dir, 'accept_class': 'E'})()
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertNotEqual(rg._accept(a, gate, r, tree), 0)
            self.assertEqual(open(os.path.join(tree, 'tools', 'routes', 't.classes')).read(), before)
            # a clean UNDECIDED run is accepted
            with open(os.path.join(run.dir, 'verdict.txt'), 'w') as f:
                f.write('UNDECIDED class=- fp=x renderer=Mesa | llvmpipe\nprefix matches, whole file x is no '
                        'recorded class\n')
            self.assertEqual(rg._accept(a, gate, r, tree), 0)
            self.assertIn('E 7001', open(os.path.join(tree, 'tools', 'routes', 't.classes')).read())

    def test_crash_log_tail(self):
        log = GOOD_LOG + '\n==== ALBW crash: SIGSEGV at 0x1234\n#0 func_00100000\n#1 func_00100004\n'
        self.assertIn('#0 func_00100000', rg.crash_excerpt(log))
        self.assertEqual(rg.crash_excerpt(GOOD_LOG), '')


class StressVerdict(unittest.TestCase):
    """check=ssstress on logs of the committed route's own steps: the baseline reading, then 31 saves with a
    `mem` reading each (Codex round 2, H1, H2, H5: the /proc sampler this replaced missed all of these)"""
    R = rg.load_route('ssstress', ROOT)
    STEPS = rg.stress_steps(R.route)
    LIMIT = R.vm_growth_mb
    FILES = ['slot1.state', 'slot1.state.png']

    def log(self, vm=lambda i: 0, fds=lambda i: 8, steps=None):
        """vm(i), fds(i): MB over the floor and open files at reading i (0: the baseline, i: after judged save i)"""
        out, i = [], 0
        for s in steps or self.STEPS:
            if s == 'mem':
                kb = int((1744 + vm(i)) * 1024)
                out.append(f'route: f={5600 + i} mem vm={kb} rss=900000 peak={kb + 235000} fds={fds(i)}')
                i += 1
            else:
                op, slot = s.split()
                out.append(f'savestate: Saved state {slot} (24 MB)' if op == 'save' else f'savestate: Loaded state {slot}')
        return '\n'.join(out) + '\n'

    def verdict(self, log, files=FILES):
        return rg.stress_verdict(log, self.STEPS, files, self.LIMIT)[0]

    def test_route_shape(self):
        judged = self.STEPS[self.STEPS.index('mem') + 1:]
        self.assertEqual(judged.count('save 1'), 31)
        self.assertEqual(judged.count('mem'), 31)
        self.assertEqual(judged[0], 'load 1')   # after the baseline: a load that keeps its state fails (#163)
        self.assertEqual(judged[-3:], ['load 1', 'save 1', 'mem'])
        for bad in ('at 9;quit', 'mem;save 0;save 0;mem;quit', 'mem;save 0;mem;mem;quit', 'save 0;mem;quit',
                    'mem;save 0;wait 9;quit', 'mem;save 0;load 0;mem;quit'):
            with self.assertRaises(rg.RouteError, msg=bad):
                rg.parse_route(f'route={bad}\ncheck=ssstress\nvm_growth_mb=9\n', name='x', root=ROOT)
        rg.parse_route('route=mem;save 0;wait 9;mem;quit\ncheck=ssstress\nvm_growth_mb=9\n', name='x', root=ROOT)

    def test_pass(self):
        probs, line = rg.stress_verdict(self.log(), self.STEPS, self.FILES, self.LIMIT)
        self.assertEqual(probs, [])
        self.assertIn('fds 8', line)

    def test_a_leak_from_any_save_on(self):
        for n in range(1, 32):
            for mb in (self.LIMIT + 1, 100, 229, 1000):
                probs = self.verdict(self.log(lambda i: mb if i >= n else 0))
                self.assertIn(f'from judged save {n} on', ''.join(probs), mb)
            probs = self.verdict(self.log(fds=lambda i: 9 if i >= n else 8))
            self.assertIn(f'from judged save {n} on', ''.join(probs))

    def test_a_drop_does_not_hide_a_later_leak(self):
        # a buffer of a state's size (about 101 MB) freed after the baseline, then a leak of its size
        probs = self.verdict(self.log(lambda i: 0 if i < 3 or i >= 12 else -101))
        self.assertIn('address space grew 101 MB', ''.join(probs))
        self.assertIn('from judged save 12 on', ''.join(probs))
        self.assertEqual(self.verdict(self.log(lambda i: 0 if i < 3 else -101)), [])   # only the drop

    def test_a_slow_leak(self):
        for step in (0.05, 0.2, self.LIMIT / 32):   # MB a save: under the limit at the end
            self.assertIn('climbs', ''.join(self.verdict(self.log(lambda i: i * step))), step)
        self.assertIn('climbs', ''.join(self.verdict(self.log(lambda i: i // 3 * 0.13))))   # the heap grows in steps
        self.assertIn('grew', ''.join(self.verdict(self.log(lambda i: i * 0.6))))
        # ... also when it starts from below the baseline
        self.assertIn('climbs', ''.join(self.verdict(self.log(lambda i: 0 if i < 1 else i * 0.125 - 6))))

    def test_a_file_closed_and_leaked(self):
        self.assertIn('from judged save 20 on', ''.join(self.verdict(self.log(fds=lambda i: 7 if 5 <= i < 20 else 8))))
        self.assertEqual(self.verdict(self.log(fds=lambda i: 8 if i < 5 else 7)), [])

    def test_states_of_this_run_only(self):
        log = self.log().replace('(24 MB)', '(24 MB) - this run only', 1)
        self.assertIn('this run only', ''.join(self.verdict(log)))

    def test_no_runs_is_no_pass(self):
        for n in ('0', '-1', 'x'):
            with self.assertRaises((argparse.ArgumentTypeError, ValueError)):
                rg.positive(n)
        self.assertEqual(rg.positive('2'), 2)

    def test_steps_of_clean_runs_pass(self):
        # seen in WSL: the same kB after every save, up to 5.5 MB more once in the frames after a load
        self.assertEqual(self.verdict(self.log(lambda i: 5.5 if i >= 31 else 0)), [])
        self.assertEqual(self.verdict(self.log(lambda i: 0.2 * (i >= 4) + 5.3 * (i >= 20) - 3 * (i >= 25))), [])

    def test_the_steps_in_order(self):
        s = self.STEPS
        i = s.index('mem') + 10   # inside the run of saves
        self.assertEqual(s[i:i + 2], ['save 1', 'mem'])
        for name, steps in (('a save missing', s[:i] + s[i + 1:]), ('a reading missing', s[:i + 1] + s[i + 2:]),
                            ('the end missing', s[:-2]), ('another slot', s[:i] + ['save 2'] + s[i + 1:]),
                            ('the load first', ['load 1'] + [x for x in s if x != 'load 1']), ('one more', s + ['save 1'])):
            self.assertTrue(self.verdict(self.log(steps=steps)), name)
        self.assertIn('without a reading', ''.join(self.verdict(self.log().replace(
            'f=5603 mem vm=', 'f=5603 mem unavailable '))))

    def test_state_folder(self):
        self.assertTrue(self.verdict(self.log(), ['slot1.state', 'slot1.state.tmp.12.3']))
        self.assertTrue(self.verdict(self.log(), []))


class Inputs(unittest.TestCase):
    """from= / state= inputs between routes of one check (Codex review F10)"""

    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.tree = self.t.name
        self.ref = os.path.join(self.tree, 'ref')
        os.makedirs(os.path.join(self.ref, 'ss', 'states'))
        with open(os.path.join(self.ref, 'ss', 'states', 'slot1.state'), 'wb') as f:
            f.write(b'reference')
        self.gate = rg.Gate(self.tree, '/nonexistent', '/nonexistent', self.ref, 'x', out=lambda s: None)

    def tearDown(self):
        self.t.cleanup()

    def run_dir(self, name, state=None):
        d = os.path.join(self.tree, name)
        os.makedirs(os.path.join(d, 'states'))
        if state is not None:
            with open(os.path.join(d, 'states', 'slot1.state'), 'wb') as f:
                f.write(state)
        return rg.Run('ss', d, status=rg.PASS)

    def test_passing_run_without_state_is_no_input(self):
        # the dependency passed in this check: its own state or nothing, never an older reference
        self.gate.passed[('ss', 'base')] = self.run_dir('ss-r1')
        self.assertIsNone(self.gate._input_state('ss', 1))
        r = rg.parse_route('state=ss:1\nroute=at 10;quit\n', name='ssfresh', root=ROOT)
        run = self.gate.run_once(r, 'r1')
        self.assertEqual(run.status, rg.SETUP, run.problems)
        # not run in this check: the reference
        self.gate.passed.clear()
        self.assertEqual(open(self.gate._input_state('ss', 1), 'rb').read(), b'reference')

    def test_variant_inputs_per_run(self):
        # --variant: each run of a dependent route loads the state of the same run of the route before it. Codex
        # round 2, H4: with --pairs 2 both variant runs took the first variant run's state, so a second state
        # that does not load was never tried
        loaded = {}

        def launch(binary, rom, env, log_path, timeout):
            name, tag = os.path.basename(os.path.dirname(log_path)).split('-')
            state = os.path.join(env['ALBW_STATE_DIR'], 'slot1.state')
            if name == 'ssfresh':
                loaded[tag] = open(state).read()
            else:
                with open(state, 'w') as f:
                    f.write('state of ' + tag)
            with open(log_path, 'w') as f:
                f.write(GL_LINE + 'route: quit at f=10\n')
            return 0, 0.0
        real, rg.launch = rg.launch, launch
        a = type('A', (), {'variant': 'ALBW_X=1', 'pairs': 2, 'strict_class': False})()
        try:
            for name, text in (('ss', ''), ('ssfresh', 'state=ss:1\n')):
                r = rg.parse_route('route=at 10;quit\n' + text, name=name, root=ROOT)
                self.assertEqual(rg._variant(a, self.gate, r), rg.PASS)
        finally:
            rg.launch = real
        self.assertEqual(loaded, {t: 'state of ' + t for t in ('base1', 'var1', 'base2', 'var2')})


class SaveCommand(unittest.TestCase):
    """`tools/route_gate.sh save`: references only from good runs (Codex review F2)"""
    A = type('A', (), {'accept_class': None, 'rebaseline': False, 'runs': 1})

    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.tree = self.t.name
        self.ref = os.path.join(self.tree, 'ref')
        self.gate = rg.Gate(self.tree, '/nonexistent', '/nonexistent', self.ref, 'x', out=lambda s: None)

    def tearDown(self):
        self.t.cleanup()

    def snapshot(self, d):
        return {os.path.relpath(os.path.join(p, n), d): open(os.path.join(p, n), 'rb').read()
                for p, _, ns in os.walk(d) for n in ns}

    def test_setup_run_keeps_the_reference(self):
        # death with no vane save: run_once is SETUP (empty save/ made by build_env); the reference save was
        # replaced by that empty folder
        dst = os.path.join(self.ref, 'death', 'save')
        write_dir(dst)
        before = self.snapshot(dst)
        with contextlib.redirect_stdout(io.StringIO()):
            rc = rg._cmd_save(self.A(), self.gate, ['death'], ROOT)
        self.assertNotEqual(rc, 0)
        self.assertEqual(self.snapshot(dst), before)

    def fake_runs(self, save_ok=True):
        os.makedirs(os.path.join(self.tree, 'tools', 'routes'))
        with open(os.path.join(self.tree, 'tools', 'routes', 't.route'), 'w') as f:
            f.write('route=at 10;quit\nsave=compare\n')

        def run_once(r, tag, variant=None, side='base'):
            d = os.path.join(self.gate.base, f'{r.name}-{tag}')
            while os.path.exists(d):   # one gate for several saves here
                d += 'x'
            os.makedirs(d)
            with open(os.path.join(d, 'log.txt'), 'w') as f:
                f.write(GL_LINE + 'route: quit at f=10\n')
            write_dir(os.path.join(d, 'save'))
            if not save_ok:
                p = os.path.join(d, 'save', 'savedata', 'Save_0.bin')
                b = bytearray(open(p, 'rb').read())
                b[0x50] ^= 1
                open(p, 'wb').write(b)
            run = rg.Run(r.name, d)
            self.gate.judge(r, run)
            return run
        self.gate.run_once = run_once

    def fake_class_runs(self, *files):
        """route t (hash=classes, 4 lines, prefix 2) with a recorded block; its runs give these hash files"""
        d = os.path.join(self.tree, 'tools', 'routes')
        os.makedirs(d)
        with open(os.path.join(d, 't.route'), 'w') as f:
            f.write('route=at 10;quit\nhash=classes\nlines=4\nprefix=2\n')
        old = rg.rebaseline({}, 'Mesa | llvmpipe', [b'1\n2\n3\n4\n'], 4, 2)
        self.classes = os.path.join(d, 't.classes')
        with open(self.classes, 'w') as f:
            f.write(rg.format_classes(old))
        files = iter(files)

        def run_once(r, tag, variant=None, side='base'):
            d = os.path.join(self.gate.base, f'{r.name}-{tag}')
            os.makedirs(d)
            data = next(files)
            with open(os.path.join(d, 'hash.txt'), 'wb') as f:
                f.write(data)
            with open(os.path.join(d, 'log.txt'), 'w') as f:
                f.write(GL_LINE + f'interp-producer: final hash-summary lines={data.count(10)} hashed=1 '
                        'status=COMPLETE\nroute: quit at f=10\n')
            run = rg.Run(r.name, d)
            self.gate.judge(r, run)
            return run
        self.gate.run_once = run_once

    def test_rebaseline_takes_a_new_prefix(self):
        # Codex round 2, H6: an intended render change or a Mesa update changes the prefix as well; the documented
        # `save NAME --rebaseline` refused every such run while the renderer had a block
        a = type('A', (self.A,), {'rebaseline': True, 'runs': 2})()
        self.fake_class_runs(b'x\ny\n3\n4\n', b'x\ny\n3\n5\n')
        self.assertEqual(rg._cmd_save(a, self.gate, ['t'], self.tree), 0)
        b = rg.load_classes('t', self.tree)['Mesa | llvmpipe']
        self.assertEqual(b.prefix_md5, rg.md10(b'x\ny\n'))
        self.assertEqual([c.md5 for c in b.classes], [rg.md10(b'x\ny\n3\n4\n'), rg.md10(b'x\ny\n3\n5\n')])

    def test_rebaseline_still_refuses(self):
        for rebaseline, files in ((True, (b'x\ny\n3\n4\n', b'x\nz\n3\n4\n')),   # the fresh runs disagree
                                  (True, (b'x\ny\n3\n', b'x\ny\n3\n')),          # not the route's length
                                  (False, (b'x\ny\n3\n4\n',))):                   # no --rebaseline
            self.tearDown(), self.setUp()
            self.fake_class_runs(*files)
            before = open(self.classes).read()
            a = type('A', (self.A,), {'rebaseline': rebaseline, 'runs': 2})()
            try:
                self.assertEqual(rg._cmd_save(a, self.gate, ['t'], self.tree), 1)
            except rg.RouteError:
                pass
            self.assertEqual(open(self.classes).read(), before)

    def test_bad_save_writes_no_expectation(self):
        self.fake_runs(save_ok=False)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(rg._cmd_save(self.A(), self.gate, ['t'], self.tree), 1)
        self.assertFalse(os.path.exists(os.path.join(self.tree, 'tools', 'routes', 't.save')))
        self.assertFalse(os.path.exists(os.path.join(self.ref, 't', 'save')))

    def test_first_save_and_failed_copy(self):
        # the first `save` of a save=compare route (no .save yet) writes it
        self.fake_runs()
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(rg._cmd_save(self.A(), self.gate, ['t'], self.tree), 0)
        self.assertTrue(os.path.isfile(os.path.join(self.tree, 'tools', 'routes', 't.save')))
        dst = os.path.join(self.ref, 't', 'save')
        before = self.snapshot(dst)
        self.assertTrue(before)
        # a copy that fails part-way leaves the old reference whole
        real = rg.shutil.copytree

        def broken(src, dst, *a, **k):
            os.makedirs(dst, exist_ok=True)
            raise OSError('disk full')
        rg.shutil.copytree = broken
        try:
            with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(OSError):
                rg._cmd_save(self.A(), self.gate, ['t'], self.tree)
        finally:
            rg.shutil.copytree = real
        self.assertEqual(self.snapshot(dst), before)

    def failing(self, fail_at):
        """os.rename and os.replace that fail at the call number fail_at (from 1)"""
        calls = []

        def wrap(real):
            def f(*a):
                calls.append(a)
                if len(calls) == fail_at:
                    raise OSError('no space left')
                return real(*a)
            return f
        return unittest.mock.patch.multiple(rg.os, rename=wrap(os.rename), replace=wrap(os.replace))

    def test_failed_swap_keeps_the_old_reference(self):
        # Codex round 2, H7: the old folder was renamed away, then a failing second rename left no reference
        src, dst = os.path.join(self.tree, 'new'), os.path.join(self.ref, 'x', 'save')
        write_dir(src)
        os.makedirs(dst)
        open(os.path.join(dst, 'old'), 'w').close()
        for fail_at in (1, 2):
            with self.failing(fail_at), self.assertRaises(OSError):
                rg._swap_dir(src, dst)
            self.assertEqual(os.listdir(dst), ['old'], fail_at)
            self.assertEqual(os.listdir(os.path.dirname(dst)), ['save'], fail_at)
        rg._swap_dir(src, dst)
        self.assertEqual(self.snapshot(dst), self.snapshot(src))

    def test_failed_accept_keeps_the_classes(self):
        # Codex round 2, H7: --accept-class wrote over .classes in place, so a failed write cut it short
        self.fake_class_runs(b'1\n2\n3\n5\n')
        before = open(self.classes).read()
        run = self.gate.run_once(rg.load_route('t', self.tree), 'r1')
        self.assertEqual(run.status, rg.UNDECIDED)
        a = type('A', (self.A,), {'accept_class': 'B', 'run': run.dir})()
        for fail_at in (1, 2):   # the raw hash file, then the classes
            with self.failing(fail_at), self.assertRaises(OSError):
                rg._cmd_save(a, self.gate, ['t'], self.tree)
            self.assertEqual(open(self.classes).read(), before, fail_at)
            self.assertEqual(sorted(os.listdir(os.path.dirname(self.classes))), ['t.classes', 't.route'])
        self.assertEqual(rg._cmd_save(a, self.gate, ['t'], self.tree), 0)
        self.assertEqual([c.name for c in rg.load_classes('t', self.tree)['Mesa | llvmpipe'].classes], ['A', 'B'])


class Isolation(unittest.TestCase):
    def test_env(self):
        os.environ['ALBW_SECRET_CALLER_VAR'] = 'leak'
        with tempfile.TemporaryDirectory() as d:
            env = rg.build_env(d, rom='/r/eu.3ds', tree='/t', extra={'ALBW_SS_AT': '1:save:1'},
                               hash_file=os.path.join(d, 'hash.txt'), shots='10,20')
        self.assertNotIn('ALBW_SECRET_CALLER_VAR', env)
        for k in ('HOME', 'XDG_CONFIG_HOME', 'XDG_DATA_HOME', 'XDG_STATE_HOME', 'XDG_CACHE_HOME', 'XDG_RUNTIME_DIR',
                  'ALBW_DATA_DIR', 'ALBW_SAVE_DIR', 'ALBW_STATE_DIR', 'ALBW_LAYOUT_CFG', 'ALBW_PROGRAM_CACHE',
                  'ALBW_PROGRAM_BIN', 'ALBW_TEXTURE_PACK', 'ALBW_SHOT_DIR'):
            self.assertTrue(env[k].startswith(d), k)
        self.assertEqual(env['ALBW_ROM'], '/r/eu.3ds')
        self.assertEqual(env['SDL_VIDEO_DRIVER'], 'offscreen')
        self.assertEqual(env['ALBW_SPEED'], '0')
        self.assertEqual(env['ALBW_SS_AT'], '1:save:1')
        self.assertEqual(env['ALBW_SHOT'], '10,20')
        self.assertIn('ALBW_INTERP_HASH', env)
        self.assertEqual(env['WSLENV'], '')   # nothing crosses to a Windows process (F6)
        del os.environ['ALBW_SECRET_CALLER_VAR']

    def test_extra_env_cannot_break_isolation(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(rg.RouteError):
                rg.build_env(d, rom='/r', tree='/t', extra={'HOME': '/root'}, hash_file=None, shots=None)
            with self.assertRaises(rg.RouteError):
                rg.build_env(d, rom='/r', tree='/t', extra={'ALBW_SAVE_DIR': '/root/x'}, hash_file=None, shots=None)

    def test_extra_env_paths_stay_in_the_run(self):
        # Codex review F7: env= / --variant could point ALBW_INPUT_CFG at the live config or ALBW_PROFILE (and
        # other path variables) at any file
        with tempfile.TemporaryDirectory() as d:
            env = rg.build_env(d, rom='/r', tree='/t', extra={}, hash_file=None, shots=None)
            self.assertTrue(env['ALBW_INPUT_CFG'].startswith(d))   # the gate's own input config
            for bad in ({'ALBW_INPUT_CFG': '/root/.config/albw-port/input.cfg'}, {'ALBW_PROFILE': '/tmp/p'},
                        {'ALBW_CRASH_LOG': '/root/crash.txt'}, {'ALBW_LOG_FILE': '../../x.log'},
                        {'ALBW_RECORD': os.path.join(d, '..', 'rec.bin')},
                        {'MESA_SHADER_CACHE_DIR': '/root/.cache/mesa'}, {'ALBW_SOME_DUMP': '~/x'}):
                with self.assertRaises(rg.RouteError, msg=bad):
                    rg.build_env(d, rom='/r', tree='/t', extra=bad, hash_file=None, shots=None)
            env = rg.build_env(d, rom='/r', tree='/t', extra={'ALBW_PROFILE': 'prof.txt', 'ALBW_INTERP_VERIFY_DUMP':
                                                              os.path.join(d, 'dumps'), 'ALBW_SS_AT': '1:save:1'},
                               hash_file=None, shots=None)
            self.assertEqual(env['ALBW_PROFILE'], os.path.join(d, 'prof.txt'))   # relative: in the run folder
            self.assertEqual(env['ALBW_INTERP_VERIFY_DUMP'], os.path.join(d, 'dumps'))
            self.assertEqual(env['ALBW_SS_AT'], '1:save:1')
            # Codex round 2, H8: ALBW_QOL_SCRIPT is the menu script itself, not a file; it became RUN/menu;row ...
            env = rg.build_env(d, rom='/r', tree='/t', extra={'ALBW_QOL_SCRIPT': 'menu;row save;activate'},
                               hash_file=None, shots=None)
            self.assertEqual(env['ALBW_QOL_SCRIPT'], 'menu;row save;activate')
            with self.assertRaises(rg.RouteError):   # "shot" writes a file: never outside the run folder
                rg.build_env(d, rom='/r', tree='/t', extra={'ALBW_QOL_SCRIPT': 'menu;shot ../../x'}, hash_file=None,
                             shots=None)
            # verifier nit: files the game opens for writing from these variables; a bare name was passed through
            # and opened in the game's working folder (the tree), not the run folder (ALBW_INTERP_CAMTRACE: interp.c)
            for k in ('ALBW_SS_CONVERT_LOG', 'ALBW_UPD_BOOT_MARKER', 'ALBW_UPD_REQ_FILE', 'ALBW_INTERP_CAMTRACE'):
                env = rg.build_env(d, rom='/r', tree='/t', extra={k: 'out.txt'}, hash_file=None, shots=None)
                self.assertEqual(env[k], os.path.join(d, 'out.txt'), k)

    def test_rom_lookup(self):
        with tempfile.TemporaryDirectory() as d:
            rom = os.path.join(d, 'eu.3ds')
            open(rom, 'wb').close()
            cfg = os.path.join(d, 'cfg')
            os.makedirs(os.path.join(cfg, 'albw-port'))
            with open(os.path.join(cfg, 'albw-port', 'rom_path'), 'w') as f:
                f.write(rom + '\n')
            self.assertEqual(rg.find_rom({'ALBW_ROM': rom}), rom)
            self.assertEqual(rg.find_rom({'XDG_CONFIG_HOME': cfg}), rom)
            self.assertIsNone(rg.find_rom({'XDG_CONFIG_HOME': os.path.join(d, 'none'), 'HOME': d}))
            self.assertIsNone(rg.find_rom({'ALBW_ROM': os.path.join(d, 'missing.3ds')}))

    def test_relative_rom_paths_made_absolute(self):
        # Codex review F13: the game runs from the build tree, so a relative path checked against the caller's
        # folder named another file there; ALBW_ROM is taken from the caller's folder, rom_path's from its own
        with tempfile.TemporaryDirectory() as d:
            open(os.path.join(d, 'eu.3ds'), 'wb').close()
            cfg = os.path.join(d, 'cfg')
            os.makedirs(os.path.join(cfg, 'albw-port'))
            open(os.path.join(cfg, 'albw-port', 'rel.3ds'), 'wb').close()
            with open(os.path.join(cfg, 'albw-port', 'rom_path'), 'w') as f:
                f.write('rel.3ds\n')
            cwd = os.getcwd()
            os.chdir(d)
            try:
                self.assertEqual(rg.find_rom({'ALBW_ROM': 'eu.3ds'}), os.path.join(os.path.abspath(d), 'eu.3ds'))
                self.assertEqual(rg.find_rom({'XDG_CONFIG_HOME': 'cfg'}),
                                 os.path.join(os.path.abspath(d), 'cfg', 'albw-port', 'rel.3ds'))
            finally:
                os.chdir(cwd)

    def test_invocations_never_share_a_run_folder(self):
        # Codex review F12: two checks started in the same second got the same build/route-gate/<stamp>/ and
        # removed each other's run folders
        with tempfile.TemporaryDirectory() as tree:
            g1 = rg.Gate(tree, '/nonexistent', '/nonexistent', os.path.join(tree, 'ref'), '20261220-120000',
                         out=lambda s: None)
            g2 = rg.Gate(tree, '/nonexistent', '/nonexistent', os.path.join(tree, 'ref'), '20261220-120000',
                         out=lambda s: None)
            self.assertNotEqual(g1.base, g2.base)
            self.assertTrue(os.path.isdir(g1.base) and os.path.isdir(g2.base))
            self.assertIsNone(rg._latest_undecided(tree, 'r7000'))   # beside the lock file
            # one check / save per tree (and one save per reference store) at a time
            lock = os.path.join(tree, 'build', 'route-gate', '.lock')
            first = rg.take_lock(lock)
            self.assertIsNotNone(first)
            self.assertIsNone(rg.take_lock(lock))
            first.close()
            again = rg.take_lock(lock)
            self.assertIsNotNone(again)
            again.close()
            self.assertIsNone(rg._latest_undecided(tree, 'r7000'))

    def test_refusals_exit_2(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(rg.main(['check', 'r7000'], platform='win32'), 2)
            with tempfile.TemporaryDirectory() as d:
                env = {'HOME': d, 'XDG_CONFIG_HOME': d}
                self.assertEqual(rg.main(['check', 'r7000', '--bin', os.path.join(d, 'nobin')], platform='linux',
                                         environ=env), 2)
                open(os.path.join(d, 'albw'), 'wb').close()   # a binary but no ROM
                self.assertEqual(rg.main(['check', 'r7000', '--bin', os.path.join(d, 'albw')], platform='linux',
                                         environ=env), 2)
        self.assertIn('Linux (WSL) only', out.getvalue())
        self.assertIn('no ROM', out.getvalue())

    def test_windows_binary_refused(self):
        # Codex review F6: WSL interop runs a PE file (ALBW.exe) as a Windows process, which gets none of the
        # isolated HOME / save folders (only WSLENV variables cross) and falls back to the signed-in user's
        # profile: only a Linux ELF binary may be launched
        launched = []

        class NoGate:
            def __init__(self, *a, **k):
                launched.append(a)
                raise AssertionError('a run was started')
        saved = rg.Gate, rg.running_instances
        rg.Gate, rg.running_instances = NoGate, lambda b: []
        try:
            with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()) as out:
                rom = os.path.join(d, 'eu.3ds')
                open(rom, 'wb').close()
                env = {'HOME': d, 'XDG_CONFIG_HOME': d, 'ALBW_ROM': rom}
                for name, head in (('ALBW.exe', b'MZ\x90\x00' + bytes(60)), ('albw', b'#!/bin/sh\n'), ('empty', b'')):
                    exe = os.path.join(d, name)
                    with open(exe, 'wb') as f:
                        f.write(head)
                    self.assertEqual(rg.main(['check', 'r7000', '--bin', exe], platform='linux', environ=env), 2, name)
        finally:
            rg.Gate, rg.running_instances = saved
        self.assertEqual(launched, [])
        self.assertIn('not a Linux ELF', out.getvalue())


# ---------------------------------------------------------------- save_compare

def make_save(event=b'\x02\x22', slot_id=0x1234, hearts=(12, 12)):
    b = bytearray(0x1604)
    b[0x0C:0x0C + 5] = b'house'
    b[0x40:0x42] = event
    b[0xC0], b[0xC1] = hearts
    b[0xE7] = 2
    struct.pack_into('<H', b, 0x260, slot_id)
    b[0x1600] = 1
    sc.fix_crcs(b, 'save')
    return b


def make_common():
    b = bytearray(0x200)
    b[0] = 1
    sc.fix_crcs(b, 'common')
    return b


def write_dir(d, saves=None, common=None, latest=True, fmt='format v1\n'):
    saves = saves or [make_save(slot_id=0x100 + i) for i in range(3)]
    common = common or make_common()
    for sub in (['savedata'] + (['backup/latest'] if latest else [])):
        os.makedirs(os.path.join(d, sub), exist_ok=True)
        for i, s in enumerate(saves):
            with open(os.path.join(d, sub, f'Save_{i}.bin'), 'wb') as f:
                f.write(s)
        with open(os.path.join(d, sub, 'SaveCommon.bin'), 'wb') as f:
            f.write(common)
    with open(os.path.join(d, 'savedata.format'), 'w') as f:
        f.write(fmt)
    os.makedirs(os.path.join(d, 'sharedext', '00000000_f000000b'), exist_ok=True)
    with open(os.path.join(d, 'sharedext', '00000000_f000000b', 'gamecoin.dat'), 'wb') as f:
        f.write(os.urandom(20))


class SaveCompare(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.ref = os.path.join(self.t.name, 'ref')
        self.new = os.path.join(self.t.name, 'new')

    def tearDown(self):
        self.t.cleanup()

    def test_valid_and_equal_under_mask(self):
        write_dir(self.ref)
        write_dir(self.new, saves=[make_save(slot_id=0x9999 + i) for i in range(3)])   # only 0x260 + CRC differ
        self.assertEqual(sc.validate_dir(self.new), [])
        self.assertEqual(sc.compare_dirs(self.ref, self.new), [])
        self.assertEqual(sc.masked_md5(os.path.join(self.ref, 'savedata', 'Save_0.bin')),
                         sc.masked_md5(os.path.join(self.new, 'savedata', 'Save_0.bin')))

    def test_event_flag_named(self):
        write_dir(self.ref)
        write_dir(self.new, saves=[make_save(event=b'\x02\x23')] + [make_save() for _ in range(2)])
        diffs = sc.compare_dirs(self.ref, self.new)
        self.assertTrue(diffs)
        text = '\n'.join(diffs)
        self.assertIn('Save_0.bin', text)
        self.assertIn('event flag bit 8', text)   # 0x41 bit 0 -> saved bit 8

    def test_field_names(self):
        self.assertIn('hearts', sc.name_offset(0xC0))
        self.assertIn('rupees', sc.name_offset(0x18E))
        self.assertIn('course 0', sc.name_offset(0x560))
        self.assertIn('shared', sc.name_offset(0x560 + 0x20))
        self.assertIn('bottle', sc.name_offset(0xC3))
        self.assertIn('course id', sc.name_offset(0x00))
        self.assertIn('area key', sc.name_offset(0x0C))
        self.assertIn('event flag bit 0', sc.name_offset(0x40))

    def test_bad_crc_size_latest(self):
        write_dir(self.new)
        p = os.path.join(self.new, 'savedata', 'Save_1.bin')
        b = bytearray(open(p, 'rb').read())
        b[0x50] ^= 1   # block 1 changed, CRC not
        open(p, 'wb').write(b)
        probs = '\n'.join(sc.validate_dir(self.new))
        self.assertIn('Save_1.bin', probs)
        self.assertIn('0xDFC', probs)
        self.assertIn('backup/latest', probs)   # latest no longer equals savedata
        open(p, 'wb').write(b[:100])
        self.assertIn('size', '\n'.join(sc.validate_dir(self.new)))

    def test_block_crcs(self):
        b = make_save()
        for off, crc_at in ((0x0F00, 0x13FC), (0x1500, 0x15FC)):
            x = bytearray(b)
            x[off] ^= 1
            self.assertIn(f'{crc_at:#06X}'.replace('0X', '0x'), '\n'.join(sc.crc_problems(x, 'save', 'S')))
        c = make_common()
        c[3] ^= 1
        self.assertTrue(sc.crc_problems(c, 'common', 'C'))
        self.assertEqual(sc.crc_problems(make_save(), 'save', 'S'), [])

    def test_gamecoin_ignored_format_compared(self):
        write_dir(self.ref)
        write_dir(self.new)   # random gamecoin bytes in both
        self.assertEqual(sc.compare_dirs(self.ref, self.new), [])
        write_dir(self.new, fmt='format v2\n')
        self.assertTrue(sc.compare_dirs(self.ref, self.new))

    def test_startup_backups_ignored(self):
        write_dir(self.ref)
        write_dir(self.new)
        os.makedirs(os.path.join(self.new, 'backup', 'auto-01'))
        with open(os.path.join(self.new, 'backup', 'auto-01', 'Save_0.bin'), 'wb') as f:
            f.write(make_save(event=b'\x00\x00'))
        self.assertEqual(sc.compare_dirs(self.ref, self.new), [])
        self.assertEqual(sc.validate_dir(self.new), [])

    def test_validate_needs_latest_and_every_slot(self):
        # Codex review F5: a folder without backup/latest/, or without Save_2.bin, was valid (real vane runs have
        # backup/latest/ and SaveCommon.bin + Save_0..2.bin in both)
        write_dir(self.new, latest=False)
        self.assertIn('backup/latest', '\n'.join(sc.validate_dir(self.new)))
        write_dir(self.ref)
        for sub in ('savedata', 'backup/latest'):
            os.remove(os.path.join(self.ref, sub, 'Save_2.bin'))
        self.assertIn('Save_2.bin', '\n'.join(sc.validate_dir(self.ref)))
        # backup/latest/ short of a file that savedata/ has
        write_dir(self.new)
        os.remove(os.path.join(self.new, 'backup', 'latest', 'Save_1.bin'))
        self.assertIn('backup/latest/Save_1.bin', '\n'.join(sc.validate_dir(self.new)))

    def test_missing_file(self):
        write_dir(self.ref)
        write_dir(self.new)
        os.remove(os.path.join(self.new, 'savedata', 'Save_2.bin'))
        self.assertTrue(sc.compare_dirs(self.ref, self.new))

    def test_patch_fixes_crcs(self):
        write_dir(self.new)
        sc.patch_dir(self.new, {0xC3: 1, 0xDA: 1}, slots=[0])
        self.assertEqual(sc.validate_dir(self.new), [])
        b = open(os.path.join(self.new, 'savedata', 'Save_0.bin'), 'rb').read()
        self.assertEqual((b[0xC3], b[0xDA]), (1, 1))
        b1 = open(os.path.join(self.new, 'savedata', 'Save_1.bin'), 'rb').read()
        self.assertEqual(b1[0xC3], 0)
        with self.assertRaises(ValueError):   # outside block 1: refused (other CRCs not covered by tests)
            sc.patch_dir(self.new, {0x1600: 0}, slots=[0])

    def test_expect_file(self):
        write_dir(self.ref)
        text = sc.make_expect(self.ref)
        exp = sc.parse_expect(text)
        self.assertEqual(sc.check_expect(exp, self.ref), [])
        write_dir(self.new, saves=[make_save(hearts=(8, 12))] + [make_save() for _ in range(2)])
        probs = '\n'.join(sc.check_expect(exp, self.new))
        self.assertIn('Save_0.bin', probs)
        self.assertIn('hearts', probs)

    def test_cli(self):
        write_dir(self.ref)
        write_dir(self.new)
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(sc.main([self.ref, self.new]), 0)
            write_dir(self.new, saves=[make_save(event=b'\xff\xff')] + [make_save() for _ in range(2)])
            self.assertEqual(sc.main([self.ref, self.new]), 1)
            self.assertEqual(sc.main(['check', self.new]), 0)   # different from the reference, but valid
        self.assertIn('save-compare: DIFFERENT', out.getvalue())


if __name__ == '__main__':
    unittest.main(verbosity=1)

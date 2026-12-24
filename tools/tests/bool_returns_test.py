#!/usr/bin/env python3
"""tools/bool_returns.py: which functions leave junk above a bool in %al (GitHub #151), on hand-written i386 code and on the
decomp's own animation-finished test, run with and without the adapter tools/boolret.py makes. Needs clang and llvm-objdump."""
import glob
import os
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import bool_returns  # noqa: E402

BOOL = {   # these need the adapter
    'one form': 'cmpl $0, 4(%esp); sete %al; ret',
    'two forms (0058A880)': 'movl 4(%esp), %eax; testl %eax, %eax; je 1f; ucomiss %xmm1, %xmm0; jae 2f; setae %al; ret;'
                            '1: movb $1, %al; ret; 2: movd %xmm0, %eax; andl $1, %eax; ret',
    'through another register (0051D960)': 'pushl %esi; call other; cmpl %edi, %ebp; setge %dl; testl %esi, %esi; sete %cl;'
                                           'andb %dl, %cl; movl %ecx, %eax; popl %esi; ret',
    'a bit test in the low byte (0055DC98)': 'movl 4(%esp), %ecx; cmpl $8, %ecx; setb %dl; movb $-42, %al; shrb %cl, %al;'
                                             'andb %dl, %al; ret',
    'a flipped call (0053F72C)': 'call other; xorb $1, %al; ret',
    'or a call\'s result': 'cmpl $0, 4(%esp); je 1f; movb $1, %al; ret; 1: call other; ret',
    'position-independent code': 'cmpl $0, 4(%esp); sete %al; call 1f; 1: popl %ebx; ret',
    'a stack check that fails': 'cmpl $0, 4(%esp); sete %al; jne 1f; ret; 1: call __stack_chk_fail; movl 4(%esp), %eax; ret',
    'a loop': 'movl 4(%esp), %ecx; 1: decl %ecx; jne 1b; cmpl $3, %edx; sete %al; ret',
}
BOOL_64 = {
    'a stack check that fails': 'cmpl $0, %edi; sete %al; jne 1f; ret; 1: call __stack_chk_fail@PLT; movl 4(%rsp), %eax; ret',
    'a flipped call': 'call other@PLT; xorb $1, %al; ret',
}
NOT_BOOL = {   # an adapter would be wrong, or is not needed
    'three-way compare (00429F14)': 'cmpl %ecx, %edx; setne %al; jge 1f; movl $-1, %eax; 1: ret',
    'cleared first': 'xorl %eax, %eax; cmpl %ecx, %edx; sete %al; ret',
    'extended': 'cmpl %ecx, %edx; sete %al; movzbl %al, %eax; ret',
    'a pointer': 'movl 4(%esp), %eax; ret',
    'a pointer or 0': 'cmpl $0, 4(%esp); sete %cl; je 1f; movl 4(%esp), %eax; ret; 1: xorl %eax, %eax; ret',
    'a call\'s result': 'call other; ret',
    'an int flipped': 'call other; xorl $1, %eax; ret',
    'overwritten after': 'sete %al; movl 8(%esp), %eax; ret',
    'pops its arguments': 'cmpl %ecx, %edx; sete %al; ret $4',
    'a signed byte (0053FEF0)': 'movb $1, %al; cmpl $0, 4(%esp); je 1f; movzbl 8(%esp), %eax; 1: ret',
    'a bit set': 'cmpl %ecx, %edx; sete %al; btsl $4, %eax; ret',
    'compare and exchange': 'cmpl %ecx, %edx; sete %al; lock cmpxchgl %ecx, (%edx); ret',
    'a lock taken (00100174)': 'xorl %ecx, %ecx; xorl %eax, %eax; lock; cmpxchgl %esi, (%edx); sete %cl; movl %ecx, %eax; ret',
    'bits shifted in': 'cmpl %ecx, %edx; sete %al; shrdl $31, %edx, %eax; ret',
    'only 16 bits cleared': 'movl 4(%esp), %eax; andw $1, %ax; ret',
    'a counter read': 'cmpl %ecx, %edx; sete %al; rdtsc; ret',
    'a bool, or 16 bits written': 'cmpl %ecx, %edx; sete %al; je 1f; movl 4(%esp), %eax; movw $1, %ax; 1: ret',
    'a bool, or its second byte exchanged': 'xorl %eax, %eax; cmpl %ecx, %edx; sete %al; je 1f; xchgb %cl, %ah; 1: ret',
    'a jump table': 'sete %al; jmp *%ecx',
}


def run(*args, **kw):
    return subprocess.run(args, check=True, capture_output=True, text=True, **kw).stdout


def functions_of(obj):
    return bool_returns.functions(run('llvm-objdump', '-dr', '--no-show-raw-insn', obj), run('llvm-objdump', '--syms', obj))


class Kinds(unittest.TestCase):
    def verdicts(self, cases, target='i686-linux-gnu'):
        with tempfile.TemporaryDirectory() as tmp:
            src = os.path.join(tmp, 'a.s')
            with open(src, 'w') as f:
                for n, code in enumerate(cases.values()):
                    f.write(f'.section .text.f{n},"ax",@progbits\n.globl f{n}\nf{n}:\n' + code.replace(';', '\n') + '\n')
            run('clang', '--target=' + target, '-c', src, '-o', src + '.o')
            found = {name: bool_returns.returns_dirty_bool(ins) for names, ins in functions_of(src + '.o') for name in names}
        return {case: found[f'f{n}'] for n, case in enumerate(cases)}

    def test_bools(self):
        self.assertEqual(self.verdicts(BOOL), dict.fromkeys(BOOL, True))

    def test_bools_64(self):
        self.assertEqual(self.verdicts(BOOL_64, 'x86_64-linux-gnu'), dict.fromkeys(BOOL_64, True))

    def test_others(self):
        self.assertEqual(self.verdicts(NOT_BOOL), dict.fromkeys(NOT_BOOL, False))


class Compiled(unittest.TestCase):
    """what clang makes of C, on both targets of tools/boolret.py"""
    SOURCE = '''
    typedef struct { char off; float now, end, speed; } A;
    _Bool other(A *);
    _Bool finished(A *a) { if (a->off) return 0; if (a->speed >= 0) return a->now == a->end; return a->now <= 0; }
    int compared(A *a) { return a->now < a->end ? -1 : a->now > a->end; }
    int truth(A *a) { return a->now == a->end; }
    A *pointer(A *a) { return a->off ? a : 0; }
    int called(A *a) { return other(a); }
    '''

    def test_both_targets(self):
        for target in ('i686-linux-gnu', 'x86_64-linux-gnu'):
            with self.subTest(target), tempfile.TemporaryDirectory() as tmp:
                obj = os.path.join(tmp, 'a.o')
                run('clang', '--target=' + target, '-O2', '-msse2', '-mfpmath=sse', '-xc', '-', '-c', '-o', obj, input=self.SOURCE)
                found = {n for names, ins in functions_of(obj) if bool_returns.returns_dirty_bool(ins) for n in names}
                self.assertEqual(found & {'finished', 'compared', 'truth', 'pointer', 'called'}, {'finished'})


class Native(unittest.TestCase):
    def test_native_functions_return_int(self):
        """tools/boolret.py makes adapters for decomp functions only. A native func_<ADDR> returns int, so that the compiler
        extends its result for the callers that read all of %eax (0037EB40, 0052EB98 ...)"""
        small = r'bool|_Bool|undefined[12]|byte|uchar|ushort|[us]8|[us]16|u?int8_t|u?int16_t|(?:(?:un)?signed )?(?:char|short)'
        definition = re.compile(r'^(?:__attribute__\(\([^\n]*?\)\)\s*)?(?:extern "C" )?(?:' + small +
                                r')\s+(func_[0-9A-F]{8})\s*\([^;{]*\)\s*\{', re.M)
        found = []
        for path in glob.glob(os.path.join(ROOT, 'native', '**', '*.c*'), recursive=True):
            where = os.path.relpath(path, ROOT)
            if where.endswith(('.c', '.cpp')) and not re.search(r'[/\\](test|tests|tools|alt)[/\\]', where):
                with open(path, encoding='utf-8', errors='replace') as f:
                    found += [f'{where}: {name}' for name in definition.findall(f.read())]
        self.assertEqual(found, [])


CALLER = '''
#include <stdio.h>
#include <string.h>
int func_0058A880(void *);
int main(void) {   /* an animation that runs backwards and has not reached its start: not finished */
    static struct { char pad[8]; float now; unsigned c; float speed, end; unsigned d; unsigned char off; } unit = { .now = 5, .speed = -1 };
    static struct { char pad[12]; int num, max; void *data; } list = { .num = 1, .data = &unit };
    static char owner[0x500];
    void *p = &list;
    memcpy(owner + 0x418, &p, 4);
    printf("%d", func_0058A880(owner) ? 1 : 0);
}
'''


@unittest.skipIf(os.environ.get('ALBW_HOST_TESTS_NO_32BIT') == '1', 'links and runs an i386 program')
class Adapter(unittest.TestCase):
    """the decomp's 0058A880 as the build compiles it, called the way the Ghidra callers do: all of %eax"""

    def test_unfinished_animation(self):
        source = os.path.join(ROOT, 'decomp', 'src', 'src', 'work8', 'auto', 'var', 'v_0058A880_from_00583B1C.cpp')
        with tempfile.TemporaryDirectory() as tmp:
            at = lambda name: os.path.join(tmp, name)   # noqa: E731
            with open(at('main.c'), 'w') as f:
                f.write(CALLER)
            run('clang++', '-m32', '-O2', '-w', '-fno-exceptions', '-fno-rtti', '-msse2', '-mfpmath=sse', '-c', source, '-o', at('raw.o'))
            run('llvm-objcopy', '--redefine-sym', '_Z1fP1X=func_0058A880', '--weaken', at('raw.o'), at('func.o'))
            for name, text in (('objs.txt', at('func.o') + '\n'), ('native.txt', ''), ('none.txt', '')):
                with open(at(name), 'w') as f:
                    f.write(text)
            run(sys.executable, os.path.join(ROOT, 'tools', 'boolret.py'), at('func.o'), at('objs.txt'), at('out.txt'),
                at('adapters.s'), at('native.txt'), env=dict(os.environ, ALBW_BOOLRET_LIST=at('none.txt')))
            with open(at('out.txt')) as f:
                fixed = f.read().split()
            run('clang', '-m32', '-w', at('main.c'), *fixed, at('adapters.s'), '-o', at('test'))
            self.assertEqual(run(at('test')), '0')


if __name__ == '__main__':
    unittest.main()

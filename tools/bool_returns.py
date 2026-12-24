"""Which i386 / x86-64 functions return a C bool with undefined bits above %al (tools/boolret.py, GitHub #151).

returns_dirty_bool() follows the values in the registers along every path of a function. A value is a set of the kinds it
can have, one per path:
    CLEAN   the whole register is 0 or 1
    DIRTY   the low byte is 0 or 1, the bits above it are not known to be 0
    CALL    the result of a call, passed on as it came
    WIDE0   not a truth value, but the bits above the low byte are 0 (movzbl)
    OTHER   anything else
A function that can return DIRTY and otherwise only CLEAN or CALL returns a bool: a caller that reads the whole %eax can
take false for true. An int function never leaves DIRTY in %eax, so its result is not changed by a zero-extending adapter.
With WIDE0 the byte can be more than 0 or 1, and maybe signed: such a function is not decided here, but listed by hand in
decomp/boolret.txt after a look at its source.

An instruction this file does not know makes every register OTHER. A setcc after that gives DIRTY even where the bits above
were 0; the adapter then changes nothing."""
import re

CLEAN, DIRTY, CALL, WIDE0, OTHER = 'clean', 'dirty', 'call', 'wide0', 'other'
TRUTH = {CLEAN, DIRTY}
ANY = frozenset([OTHER])

REGISTERS = {}   # name -> (register, width in bytes)
for _r, _names in {'a': ('al', 'ax', 'eax', 'rax'), 'b': ('bl', 'bx', 'ebx', 'rbx'), 'c': ('cl', 'cx', 'ecx', 'rcx'),
                   'd': ('dl', 'dx', 'edx', 'rdx'), 'si': ('sil', 'si', 'esi', 'rsi'), 'di': ('dil', 'di', 'edi', 'rdi'),
                   'bp': ('bpl', 'bp', 'ebp', 'rbp')}.items():
    for _name, _width in zip(_names, (1, 2, 4, 8)):
        REGISTERS[_name] = (_r, _width)
for _n in range(8, 16):
    for _suffix, _width in (('b', 1), ('w', 2), ('d', 4), ('', 8)):
        REGISTERS['r%d%s' % (_n, _suffix)] = ('r%d' % _n, _width)
HIGH_BYTES = {'ah': 'a', 'bh': 'b', 'ch': 'c', 'dh': 'd'}
SAVED_BY_CALLS = {'b', 'si', 'di', 'bp', 'r12', 'r13', 'r14', 'r15'}   # (x86-64 may lose si / di: they only get OTHER sooner)

NO_RESULT = re.compile(r'(cmp|test|push|bt)[bwlq]?|nop[wlq]?|u?comis[sd]|ptest|int3|[lms]fence|endbr(32|64)|prefetch\w*|f\w+')
IMPLICIT = {'cltd': 'd', 'cqto': 'd', 'cwtd': 'd', 'cwtl': 'a', 'cbtw': 'a', 'cltq': 'a', 'fnstsw': 'a', 'fstsw': 'a'}
MUL_DIV = re.compile(r'i?(mul|div)[bwlq]?')
NEVER_RETURN = {'<__stack_chk_fail>', '<abort>', '<__cxa_throw>', '<__cxa_rethrow>', '<__cxa_pure_virtual>', '<_Unwind_Resume>', '<exit>'}


def operands(arg):
    """the operands of an AT&T instruction: commas inside a memory operand's brackets do not count"""
    return [o.strip() for o in re.split(r',\s*(?![^()]*\))', arg)] if arg else []


def register(operand):
    return REGISTERS.get(operand[1:]) if operand.startswith('%') else None


def immediate(operand):
    m = re.fullmatch(r'\$(-?)(0x[0-9a-f]+|\d+)', operand)
    return None if not m else int(m.group(2), 0) * (-1 if m.group(1) else 1)


def byte_written(old, is_truth):
    """a register's kinds after its low byte was written"""
    clear_above = {CLEAN, WIDE0}
    if is_truth:
        return frozenset(CLEAN if k in clear_above else DIRTY for k in old)
    return frozenset(WIDE0 if k in clear_above else OTHER for k in old)


def combined(op, a, b):
    """and / or / xor of two whole registers"""
    if op == 'and' and (a == {CLEAN} or b == {CLEAN}):
        return frozenset([CLEAN])
    if op == 'and' and (a <= TRUTH or b <= TRUTH):   # anything & 0 or 1, in the low byte
        return frozenset([DIRTY])
    if not (a | b) <= TRUTH:
        return ANY
    return frozenset([CLEAN]) if a | b == {CLEAN} else frozenset([DIRTY])


def moved(op, src, src_kinds, width, old):
    value = immediate(src)
    if width == 1:
        return byte_written(old, value in (0, 1) or bool(src_kinds and src_kinds <= TRUTH))
    if width < 4:
        return ANY
    if value is not None:
        return frozenset([CLEAN]) if value in (0, 1) else ANY
    return src_kinds if src_kinds is not None else ANY


def logic(op, src, src_reg, src_kinds, width, reg, old):
    value = immediate(src)
    if width == 1:
        src_truth = value in (0, 1) or bool(src_kinds and src_kinds <= TRUTH)
        if op == 'and':
            return byte_written(old, src_truth or old <= TRUTH)
        flipped_call = op == 'xor' and value == 1 and old == {CALL}   # `return !f();`, f a bool
        return byte_written(old, flipped_call or (src_truth and old <= TRUTH))
    if width < 4:
        return ANY
    if op == 'and' and value == 1:
        return frozenset([CLEAN])
    if value is not None:
        return old if value in (0, 1) and op != 'and' and old <= TRUTH else ANY
    if op == 'xor' and src_reg == reg:
        return frozenset([CLEAN])
    return combined(op, src_kinds, old) if src_kinds is not None else ANY


def step(op, arg, regs):
    """the registers' kinds after one instruction (no jump, no return)"""
    get = lambda r: regs.get(r, ANY)   # noqa: E731
    new = dict(regs)
    if op.startswith('call'):
        new = {r: k for r, k in regs.items() if r in SAVED_BY_CALLS}
        new['a'] = frozenset([CALL])
        return new
    if op in IMPLICIT:
        new[IMPLICIT[op]] = ANY
        return new
    if NO_RESULT.fullmatch(op):
        return new
    ops = operands(arg)
    if MUL_DIV.fullmatch(op) and len(ops) == 1:
        new['a'] = new['d'] = ANY
        return new
    if op == 'lock' or (op.startswith('rep') and not ops):   # a prefix on a line of its own
        return new
    if op.startswith('rep') or '%es:' in arg or '%ds:' in arg:   # string instructions
        return {r: k for r, k in regs.items() if r not in ('a', 'c', 'si', 'di')}
    if re.match(r'xchg|cmpxchg|xadd', op):
        written = {r[0] for r in map(register, ops) if r} | {HIGH_BYTES.get(o[1:]) for o in ops}
        if op.startswith('cmpxchg'):
            written.add('a')
        return {r: k for r, k in regs.items() if r not in written}
    if not ops:
        return {}
    dst = register(ops[-1])
    if dst is None:
        if ops[-1][1:] in HIGH_BYTES:
            new[HIGH_BYTES[ops[-1][1:]]] = ANY
        return new
    reg, width = dst
    src = ops[0] if len(ops) == 2 else ''
    src_reg = register(src) if src else None
    src_kinds = get(src_reg[0]) if src_reg else None
    logic_op = re.fullmatch(r'(and|or|xor)[bwlq]?', op)
    if op.startswith('set'):
        new[reg] = byte_written(get(reg), True)
    elif op.startswith(('movzb', 'movzx')):
        truth = bool(src_kinds and src_kinds <= TRUTH)
        new[reg] = frozenset([CLEAN if truth else WIDE0]) if width >= 4 else ANY
    elif op.startswith('cmov'):
        new[reg] = get(reg) | (src_kinds or ANY)
    elif re.fullmatch(r'mov(abs)?[bwlq]?', op) and len(ops) == 2:
        new[reg] = moved(op, src, src_kinds, width, get(reg))
    elif logic_op and len(ops) == 2:
        new[reg] = logic(logic_op.group(1), src, src_reg and src_reg[0], src_kinds, width, reg, get(reg))
    elif op in ('shr', 'shrl') and len(ops) == 2 and immediate(src) == 31 and width == 4:
        new[reg] = frozenset([CLEAN])
    else:
        new[reg] = byte_written(get(reg), False) if width == 1 else ANY
    return new


def joined(a, b):
    """what is known where two paths meet"""
    return {r: a[r] | b[r] for r in a.keys() & b.keys()}


def next_instructions(ins, at, i):
    """the indexes that can run after ins[i], or None when that cannot be told"""
    op, arg, _ = ins[i]
    if op.startswith(('ret', 'ud2', 'hlt')) or (op.startswith('call') and arg in NEVER_RETURN):
        return []
    if not op.startswith('j'):
        return [i + 1]
    if arg.startswith('*'):
        return None
    m = re.match(r'(?:0x)?([0-9a-f]+)\b', arg)
    target = at.get(int(m.group(1), 16)) if m else None   # None: a tail call, that function's own result
    return ([] if target is None else [target]) + ([] if op.startswith('jmp') else [i + 1])


def reads_own_address(ins, at, i):
    """`call next; popl %ebx`, which position-independent code uses to find its data: no function is called"""
    op, arg, _ = ins[i]
    m = re.match(r'(?:0x)?([0-9a-f]+)\b', arg)
    return op.startswith('call') and bool(m) and at.get(int(m.group(1), 16)) == i + 1


def returned_kinds(ins):
    """the kinds of %eax over every return of a function, or None when a jump cannot be followed.
    ins: [(mnemonic, operands, address)] in the order of the code, as functions() gives them"""
    at = {address: i for i, (_, _, address) in enumerate(ins)}
    known, todo = {0: {}}, [0]
    while todo:
        i = todo.pop()
        op, arg, _ = ins[i]
        following = next_instructions(ins, at, i)
        if following is None or (op.startswith('ret') and arg):
            return None   # (ret with a number pops the arguments, a struct result: an adapter would unbalance the stack)
        after = known[i]
        if not op.startswith(('j', 'ret')) and not reads_own_address(ins, at, i):
            after = step(op, arg, after)
        for n in following:
            if n >= len(ins):
                continue
            state = joined(known[n], after) if n in known else after
            if n not in known or state != known[n]:
                known[n] = state
                todo.append(n)
    returns = [known[i].get('a', ANY) for i in known if ins[i][0].startswith('ret')]
    return frozenset().union(*returns)


def returns_dirty_bool(ins):
    kinds = returned_kinds(ins) if ins else None
    return bool(kinds) and DIRTY in kinds and kinds <= {CLEAN, DIRTY, CALL}


RELOCATION = re.compile(r'^\s+[0-9a-f]+:\s+R_(?:386|X86_64)_\w+\s+(\S+?)(?:[-+]0x[0-9a-f]+)?$')


def functions(disassembly, symbols):
    """[(names, instructions)] of an object file. disassembly: llvm-objdump -dr --no-show-raw-insn (with the relocations: a
    call or jump to another function has that name as its operand, not a made-up address); symbols: llvm-objdump --syms.
    A function has every global name at its address: a matched C++ source has its own name there besides func_<ADDR>. A
    private function has none: Ghidra texts hold private copies of other functions under the same func_<ADDR>."""
    names, section, out = {}, None, []
    sections = re.findall(r'^Disassembly of section (.+):$', disassembly, re.M)
    repeated = {s for s in sections if sections.count(s) > 1} if len(set(sections)) < len(sections) else set()
    for line in symbols.splitlines():
        m = re.match(r'^([0-9a-f]+) [^l].{6} (\S+)\s+[0-9a-f]+ (?:\.hidden )?(\S+)$', line)
        if m:
            names.setdefault((m.group(2), int(m.group(1), 16)), set()).add(m.group(3))
    for line in disassembly.splitlines():
        m = RELOCATION.match(line)
        if m:
            if out and out[-1][1] and out[-1][1][-1][0].startswith(('call', 'j')):
                op, _, address = out[-1][1][-1]
                out[-1][1][-1] = (op, '<' + m.group(1) + '>', address)   # (< >: never read as a number)
            continue
        m = re.match(r'^Disassembly of section (.+):$', line)
        if m:
            section = m.group(1)
            continue
        m = re.match(r'^([0-9a-f]+) <(.+)>:$', line)
        if m:   # two sections of one name: which of them a symbol is in cannot be told, only the label counts
            own = set() if section in repeated else names.get((section, int(m.group(1), 16)))
            out.append((own if own else {m.group(2)} if section in repeated else set(), []))
            continue
        m = re.match(r'^\s+([0-9a-f]+):\s+(\S+)\s*(.*)$', line)
        if m and out:
            out[-1][1].append((m.group(2), m.group(3).split('#')[0].strip(), int(m.group(1), 16)))
    return out

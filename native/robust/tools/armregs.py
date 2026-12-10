"""Register reads of an ARM memory operand, from capstone's operand text.

capstone's regs_access() is not reliable for the address registers of loads and stores: 5.0.1
reports `ldr r0, [r0, #0x39c]` as reading nothing (and carries no memory operand in `operands`
for integer loads/stores at all), so a function that starts with it looked parameterless
(USA 00521064, the 00521060 crash). 4.0.2 and 5.0.6 report the base. Every register named at or
after the first `[` of the operand text (base, index, a post-indexed register offset) is read,
whatever the capstone version.
"""
import re

RE_REG = re.compile(r"\b(r1[0-5]|r[0-9]|sb|sl|fp|ip|sp|lr|pc)\b")


def mem_operand_reads(op_str):
    """Registers an ARM load/store reads to form its address: `ldr r0, [r0, #4]` -> {'r0'},
    `strb r0, [r1, r2, lsl #2]` -> {'r1', 'r2'}, `ldr r0, [r1], r2` -> {'r1', 'r2'}; no memory
    operand (no `[`) -> set()."""
    i = op_str.find("[")
    if i < 0:
        return set()
    return set(RE_REG.findall(op_str[i:]))

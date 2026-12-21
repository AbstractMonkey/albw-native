/* compilefix: USA 004CE004 (EU 4CDFDC) is one ARM instruction, `b 4CD4AC`: a thunk to the event
 * manager's 004CD4D4 (end the current event, start the next queued one). The snapshot builds it from
 * ghidra_fallback/ghidra_analyzed5_v4/004/func_004CE004.c, a second copy of the unfixed Ghidra body
 * of 004CD4D4 (`(*pcVar4)()`), and tools/build_decomp.py exports func_004CE004 as a weak alias of that
 * local copy, so native/compilefix/func_004CD4D4.c (BOOT_LOG 159d, `this` restored) never covered it.
 * Since PR #90 the reset that runs on Game Over -> Continue (matched 004EFCE8) calls func_004CE004:
 * the queued event's start virtual +0x10 got the empty list head (manager + 0x14) as `this` and
 * 002FDCEC jumped to the list-2 sentinel (0x4654C5CC, GitHub #175). CLASS stale thunk alias
 * (BOOT_LOG 235). Forward to the fixed function, as the ARM does. Confidence: high. */
extern void func_004CD4D4(int param_1);

void func_004CE004(int param_1)
{
    func_004CD4D4(param_1);
}

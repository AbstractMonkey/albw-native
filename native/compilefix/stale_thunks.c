/* Stale thunk aliases (BOOT_LOG 236, the follow-up of #175 / BOOT_LOG 235; tools/link_checks.py thunks).
 *
 * Each function here is one ARM instruction, `b <target>` (EU address -> branch target checked in
 * build/rom/eu_code.bin against decomp/eu_usa_map.json), so on the 3DS it IS its target. The snapshot built
 * each from a second copy of the target's Ghidra body (ghidra_fallback/ghidra_analyzed5_v4/<USA>.c) and
 * tools/build_decomp.py exported it as a weak alias of that local copy; the target's native definition
 * (a returns-this thunk tools/link.sh writes around a matched source, a native/hot rewrite) replaced only
 * the target's own name. Callers of these names (vtable words, mostly) ran the copy.
 *
 * Audit (2026-12-21): the copies of 004A1520 / 0012C718 / 00232468 / 0036746C do what the matched sources
 * do and return `this` as the ARM does; 0025D6E4's copy returns nothing (the ARM and the returns-this thunk
 * return `this`); 0012C790's and 004C1300's copies return nothing where native/hot returns r0 as the ARM
 * does. No body was found wrong, but forwarding is exact (r0 included) and keeps them right when a target's
 * definition changes. Prototypes: the target's native definition (hot: uint32_t self, hot.h) or the words
 * the matched source and its thunk pass (int). Confidence: high. */
#include <stdint.h>

/* sead::IDisposer::~IDisposer (EU 004A14F8; matched source + returns-this thunk): 17 destructor vtable slots
 * of classes whose destructor is only the IDisposer base's */
int func_004A1520(int self);
int func_0019D018(int self) { return func_004A1520(self); }   /* EU 0019D018: b 4A14F8 (vtable word 006CE268) */
int func_001B9684(int self) { return func_004A1520(self); }   /* EU 001B9684: b 4A14F8 (006CEF2C) */
int func_00222BFC(int self) { return func_004A1520(self); }   /* EU 00222BFC: b 4A14F8 (006D36CC) */
int func_00261C80(int self) { return func_004A1520(self); }   /* EU 00261CA8: b 4A14F8 (006D7124) */
int func_002D13A0(int self) { return func_004A1520(self); }   /* EU 002D137C: b 4A14F8 (006DD678) */
int func_002D4184(int self) { return func_004A1520(self); }   /* EU 002D4160: b 4A14F8 (006DD688) */
int func_0031E548(int self) { return func_004A1520(self); }   /* EU 0031E524: b 4A14F8 (006E0744) */
int func_003446B0(int self) { return func_004A1520(self); }   /* EU 0034468C: b 4A14F8 (006E2FFC) */
int func_00346B20(int self) { return func_004A1520(self); }   /* EU 00346AFC: b 4A14F8 (006E3024) */
int func_00351D3C(int self) { return func_004A1520(self); }   /* EU 00351D18: b 4A14F8 (006E3498) */
int func_00351FBC(int self) { return func_004A1520(self); }   /* EU 00351F98: b 4A14F8 (006E34A8) */
int func_00394FCC(int self) { return func_004A1520(self); }   /* EU 00394FA8: b 4A14F8 (006E747C) */
int func_003AB15C(int self) { return func_004A1520(self); }   /* EU 003AB138: b 4A14F8 (006E8B38) */
int func_004CD4CC(int self) { return func_004A1520(self); }   /* EU 004CD4A4: b 4A14F8 (006EBEE0) */
int func_004F70A4(int self) { return func_004A1520(self); }   /* EU 004F707C: b 4A14F8 (006F8108) */
int func_004F7A58(int self) { return func_004A1520(self); }   /* EU 004F7A30: b 4A14F8 (006F8118) */
int func_0050D47C(int self) { return func_004A1520(self); }   /* EU 0050D454: b 4A14F8 (006EEAA0) */

/* matched sources + returns-this thunks */
int func_0012C718(int self);
int func_00232468(int self);
int func_0025D6E4(int self);
int func_0036746C(int self);
int func_0044F2B8(int self) { return func_0012C718(self); }   /* EU 0044F290: b 12C718 (006F1B1C) */
int func_00474894(int self) { return func_00232468(self); }   /* EU 0047486C: b 232468 (006F32A0) */
int func_0034B33C(int self) { return func_0025D6E4(self); }   /* EU 0034B318: b 25D70C (006E30F8) */
int func_004D9D5C(int self) { return func_0036746C(self); }   /* EU 004D9D34: b 367448 (006EC888) */

/* native/hot: StateFlag::onEvent (direct calls from decomp code) and Actor::emitNearPlayer (vtables) */
int func_0012C790(uint32_t self_w);
int func_004C1300(uint32_t self_w);
int func_004441E4(uint32_t self_w) { return func_0012C790(self_w); }   /* EU 004441C4: b 12C790 */
int func_00472E60(uint32_t self_w) { return func_0012C790(self_w); }   /* EU 00472E38: b 12C790 */
int func_00486240(uint32_t self_w) { return func_0012C790(self_w); }   /* EU 00486218: b 12C790 */
int func_00652FB8(uint32_t self_w) { return func_004C1300(self_w); }   /* EU 00652F90: b 4C12D8 (006A02C8) */
int func_00653580(uint32_t self_w) { return func_004C1300(self_w); }   /* EU 00653558: b 4C12D8 (006A023C) */
int func_00653D58(uint32_t self_w) { return func_004C1300(self_w); }   /* EU 00653D30: b 4C12D8 (006A03CC) */

// 0x36174C: forward to 0x29218C(child m14, a, Arg{0}, false, c). The 3rd argument is a one-word POD struct passed
// by value (built in ip, then copied to r2/r3 - KB #17 family); the 5th is a float-or-bits union (not an
// HFA, so it travels in core registers/stack and the callee vldr's it from the stack).
typedef unsigned int u32; typedef int s32; typedef float f32;
struct Arg29 { u32 v; };
union FloatBits29 { f32 f; u32 u; };
extern bool func_0029218C(void* obj, s32 a, Arg29 x, bool y, FloatBits29 c);
// port: m14 is a 32-bit game-memory word (a pointer member would sit at +0x18 on x86-64) and the
// float-or-bits argument arrives as the 32-bit word the Ghidra callers pass (r2 on ARM)
struct Obj36174C { char pad[0x14]; u32 m14; bool start(s32 a, u32 cbits); };
bool Obj36174C::start(s32 a, u32 cbits) {
  Arg29 z = {0}; FloatBits29 c; c.u = cbits;
  return func_0029218C((void*)(unsigned long)m14, a, z, false, c);
}

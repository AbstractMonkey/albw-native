typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
typedef short s16;
typedef int s32;
typedef unsigned int u32;
typedef float f32;
extern "C" s32 func_0058A204(void*, s32);
/* port: declared in the order of the linked Ghidra definition of 004FBA18 (int, undefined1,
 * undefined1, int, int param_5, undefined1 param_6, ushort param_7, float, float). The ARM call is the
 * same (r0-r3, s0 = 0.4f, s1 = 0.0f, stack 16 / flag / 0x7fff); declaring the floats fifth and sixth
 * put 0.4f in the i386 slot 004FBA18 reads as its int param_5, so a killed Ice Hinox held its
 * death-reaction pose until the 180-frame fallback ended it */
extern "C" void func_004FBA18(void*, s32, s32, s32, s32, s32, s32, f32, f32);

struct Actor {
    char prefix[0x508];
    s16 count;
};
static bool handles(u32 ev) {
    u32 id = ev & 0xff;
    return id == 0x1e || id - 0xe <= 3;
}
u32 func_00263D84(Actor* self, u32 ev, void* sender) {
    if (self->count <= 0 && handles(ev)) {
        if (func_0058A204(sender, 0))
            func_004FBA18(self, 9, 10, -1, 16, 1, 0x7fff, 0.4f, 0.0f);
        else
            func_004FBA18(self, 11, 12, -1, 16, 0, 0x7fff, 0.4f, 0.0f);
    }
    return handles(ev) ? 15 : ev;
}

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef float f32;
/* port: declared in the order of the linked Ghidra definition of 002AFEF0 (param_1..param_5, then
 * float fparam_0). The ARM call is the same (r0-r3 = p, 0, w, 1; s0 = 0.0f; stack 0); with the float
 * declared fourth, i386 passed param_4 = 0 and param_5 = 1 */
extern void func_002AFEF0(void*,u32,u32,u32,u32,f32);
void func_002AE550(void* p){
    u8* a = *(u8**)((u8*)p+0x34) + 0x700;
    u16 v = *(u16*)(a+0x84);
    if (v == 0) { v = *(u16*)(a+0x82); *(u16*)(a+0x84) = v; }
    u8* b = *(u8**)((u8*)p+0x34) + 0x700;
    u32 w = *(u16*)(b+0x84);
    func_002AFEF0(p,0,w,1,0,0.0f);


}

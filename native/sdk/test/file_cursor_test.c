/* Isolated i386 file-selection state and two cursor layouts. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define P(a) ((uint32_t)(uintptr_t)(a))
#define W(a,o) (*(uint32_t *)((uint8_t *)(a)+(o)))
static _Alignas(4) uint8_t page[0x240], rows[3][32], hits[3][32], pad[1600];
static _Alignas(4) uint8_t cursor[128], manager[64], title[128], map[128], target[128];
static uint32_t audio, channel, layout[8], layout_ptr, frame[32], focus, moves, decides;
uint32_t *DAT_0045bb00 = &audio, *DAT_0045bb08 = &channel, DAT_0045bb04 = 17;
char s_SE_S_FILE_DECIDE_0045bb20[] = "SE_S_FILE_DECIDE";
char s_SE_S_FILE_SELECT_0045bb0c[] = "SE_S_FILE_SELECT";
uint32_t DAT_004501dc, DAT_004501e0;
void func_0045B84C(uint32_t);
void func_00450178(uint32_t, uint32_t);
void func_00450180(uint32_t, uint32_t);
void func_0010BEB4(void) { assert(0); }
void func_00459A84(uint32_t p, uint32_t i)
{
    assert(p == P(page) && i < 3);
    W(page,0x210) = i;
    ++moves;
}
void func_0066D544(uint32_t p, int state)
{
    assert(p == P(page)+0x17c && state == 1);
    ++decides;
}
void func_00587F74(uint32_t a, uint32_t *name, int flags)
{
    assert(a == audio && name[0] == 17 && !flags);
    assert(name[1] == (decides ? P(s_SE_S_FILE_DECIDE_0045bb20) : P(s_SE_S_FILE_SELECT_0045bb0c)));
    ++focus;
}
uint32_t func_005229AC(uint32_t p, uint32_t name)
{
    if (p == P(target)) return p;
    assert(p == P(&layout_ptr) && name == DAT_004501dc);
    return P(frame);
}
void func_001119F4(void *out, void *in) { memcpy(out,in,48); }

/* Use the linked Copy/Delete neighbour table when available. */
static uint32_t buttons[8][48], table[8][4], title_manager, sounds, confirms;
uint32_t *DAT_004589c0 = &channel, DAT_004589c4, *DAT_004589d4, *DAT_004589f0;
uint32_t DAT_004589f4, DAT_00458a10;
uint32_t *DAT_004578ec = &title_manager, DAT_004578f0 = 42, DAT_004578f4 = 1;
float DAT_004578e8 = 1;
char s_SE_S_SELECT_004578f8[] = "SE_S_SELECT";
char s_SE_S_BACK_004589c8[1], s_SE_S_FILE_COPY_DECIDE_004589d8[1], s_SE_S_FILE_DELETE_DECIDE_004589f8[1];
uint32_t func_00458694(uint32_t, int, int, int);
void func_00457510(void) { assert(0); }
void func_0054D224(void) { assert(0); }
void func_0054D240(void) { assert(0); }
int func_0045918C(void) { return 0; }
int func_00459280(void) { return 0; }
int func_00459388(void) { ++confirms; return 0; }
float func_002317C0(void *track, float rate) { assert(track && rate == 1); return rate; }
int func_0023194C(uint32_t track, int mode) { assert(track && !mode); return 0; }
int func_002DFB78(uint32_t m) { assert(m == title_manager); return 0; }
int func_00533078(uint32_t button, uint32_t *name, int flags)
{
    assert(button && !flags && name[0] == 42 && name[1] == P(s_SE_S_SELECT_004578f8));
    ++sounds;
    return 0;
}

static void file_buttons(const char *ro)
{
    FILE *f = fopen(ro,"rb");
    assert(f && !fseek(f,0x12db0,SEEK_SET));
    assert(fread(table,sizeof table,1,f) == 1);
    fclose(f);
    title_manager = P(manager);
    DAT_00458a10 = P(table);
    page[0x180] = 1;
    for (int i = 0; i < 8; ++i) {
        W(page,0x1c4+4*i) = P(buttons[i]);
        W(buttons[i],0x1c) = P(target);
    }
    unsigned active[] = {1,2,6,7};
    for (int i = 0; i < 4; ++i) {
        unsigned from = active[i];
        for (int d = 0; d < 4; ++d) {
            unsigned to = table[from][d], before = sounds;
            W(page,0x210) = from;
            W(pad,0x4d0) = 0x10000u << d;
            func_00458694(P(page),0,0,0);
            assert(W(page,0x210) == to && sounds == before + (to != from));
            W(pad,0x4d0) = 0;
            W(pad,0x4d8) = 0x10000u << d;
            func_00458694(P(page),0,0,0);
            assert(W(page,0x210) == to && sounds == before + (to != from));
        }
    }
    W(page,0x210) = 1;
    W(pad,0x4d0) = 1 | 0x880000;
    func_00458694(P(page),0,0,0);
    assert(confirms == 1 && W(page,0x210) == 1);
    puts("file_buttons: original table, select sound, no repeat and A priority passed");
}

int main(int argc, char **argv)
{
    channel = P(pad);
    page[0x70] = 3;
    page[0x224] = 1;
    for (int i = 0; i < 3; ++i) {
        W(page,0x1e4+4*i) = P(rows[i]);
        W(rows[i],0x14) = P(hits[i]);
    }
    W(pad,0x4d0) = 0x100000;
    func_0045B84C(P(page));
    assert(moves == 1 && focus == 1 && W(page,0x210) == 2);
    W(pad,0x4d0) = 0;
    W(pad,0x4d8) = 0x110000;
    for (int i = 0; i < 100; ++i) func_0045B84C(P(page));
    assert(moves == 1 && focus == 1);
    W(pad,0x4d0) = 0x20000;
    func_0045B84C(P(page));
    assert(moves == 2 && focus == 2 && !W(page,0x210));
    W(pad,0x4d0) = 1;
    func_0045B84C(P(page));
    assert(decides == 1 && focus == 3 && !W(page,0x214));

    W(manager,0x28) = P(cursor);
    W(cursor,0x1c) = P(&layout_ptr);
    layout_ptr = P(layout);
    for (int i = 1; i <= 3; ++i) {
        W(target,60) = 40*i;
        W(target,64) = 32*i;
        W(target,84) = 81*i;
        W(target,100) = 27*i;
        layout[4] = P(title);
        func_00450178(P(manager),P(target));
        assert(W(frame,60) == 40u*i && W(frame,64) == 32u*i);
        memset(frame,0,sizeof frame);
        layout[4] = P(map);
        func_00450180(P(cursor),P(target));
        assert(W(frame,60) == 40u*i && W(frame,64) == 32u*i);
        assert(W(map,28) == 81u*i && W(map,32) == 27u*i);
        assert(!memcmp(title,map,sizeof map));
    }
    if (argc == 2) file_buttons(argv[1]);
    puts("file_cursor: row wrap, triggers, A and immediate title/map attachment passed");
}

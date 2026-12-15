/* i386 only. Exercise original isolated menu decisions, with presentation,
 * sound and manager calls replaced by spies. No runtime or assets linked. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define W(a,o) (*(int *)((uint8_t *)(a) + (o)))
#define PTR(p) ((int)(uintptr_t)(p))
#define LAYOUT(n) _Alignas(4) static unsigned char n

extern unsigned func_002BFF00(int *, int, int, float *);
extern unsigned func_0044A798(int);
extern unsigned func_004655F0(int, unsigned, unsigned, int);
extern unsigned func_004778C8(int);
extern void func_00462E04(int, unsigned, unsigned, void *);
extern unsigned func_0043939C(int);

LAYOUT(pad[400]);
static int controller, unused, target, step, moves;
int *DAT_00463054 = &unused, *DAT_00463058 = &controller, *DAT_0046305c = &unused;
int *DAT_00477c04 = &unused, *DAT_00477c08 = &controller;
int *DAT_00439a20 = &controller, *DAT_00439154 = &controller, *DAT_00439a3c = &unused;
int *DAT_0046591c = &unused, *DAT_00465920 = &unused;
int *DAT_0044a998 = &unused, *DAT_0044a99c = &unused;
int DAT_00439a1c, DAT_0044a9a0, DAT_00463060;
float DAT_00463050, DAT_00477c0c;
char s_SE_S_MAP_CHANGE_END_0044a9a4[1], s_SE_S_MAP_CHANGE_START_0044a9b8[1];
char s_SE_S_WARP_CANCEL_DECIDE_00439a24[1];

int func_004077E4(int p, float *v) { return p == 123 && v[0] == 10; }
int func_00478CB8(int p, unsigned i, int a, int b) { target = i; return 0; }
int func_00463E98(int p, int *a, unsigned b, unsigned char *c) { target = p; return 0; }
int func_0066DCB0(unsigned *p, unsigned char s) { step = s; return 0; }
int func_0066C2E0(unsigned *p, unsigned char s) { step = s; return 0; }
int func_0066E7A0(unsigned *p, char s) { step = s; return 0; }
int func_00439178(unsigned page, unsigned point) { ++moves; return 0; }
int func_005228A4(int m, int p) { return 1; }
int func_0058D768(int ui) { return 1; }
int func_0058DBA4(int ui) { return 1; }
float func_002317C0(unsigned short *p, float f) { return f; }
int func_0010BEB4(int a, int *b) { return 0; }
int func_00167E04(int a,int b,unsigned c) { return 0; }
int func_00231340(short *p) { return 0; }
int func_00231448(int a) { return 0; }
int func_002BEE00(int a) { return 0; }
int func_0031B6A0(int a,int b,int c) { return 0; }
int func_00446668(int p) { return 0; }
int func_00446828(int p) { return 0; }
int func_00447E28(int a,int b,int *c,int d) { return 0; }
int func_00449FD0(int a,int *b) { return 0; }
int func_004653D0(int a,unsigned char b,unsigned c,unsigned d) { return 0; }
int func_00466B38(int p) { return 0; }
int func_004671E4(int a,unsigned b,unsigned c,int d) { return 0; }
int func_00467DC4(int p) { return 0; }
int func_00467F44(int p) { return 0; }
int func_004683CC(int p) { return 0; }
int func_0051B7D8(int a,int b,unsigned c,int d) { return 0; }
int func_00533078(unsigned p,int *s,unsigned f) { return 0; }
int func_00581C5C(int a) { return 0; }
int func_0058DEA4(int p) { return 0; }
int func_0066BE5C(unsigned *p,char s) { return 0; }
int func_0066BF2C(unsigned *p,char s) { return 0; }
int func_0066DB6C(unsigned *p,unsigned char s) { return 0; }

/* Tab requests go through the shipped Normal/Map decision. All game
 * eligibility checks succeed here except the explicit modal test. */
extern unsigned func_002BEEA8(int, unsigned, unsigned char *, int);
int *DAT_002bf1c0 = &unused, *DAT_002bf1c8 = &unused;
float DAT_002bf1c4;
static int modal;
int func_001CB9B8(void) { return 0; }
int func_00290468(int p) { return 1; }
int func_002BECAC(int p,int k) { return 0; }
int func_002BED00(int p) { return 0; }
int func_002C00A8(int p) { return 0; }
int func_0043E11C(int p) { return 0; }
int func_00477024(int p) { return 1; }
int func_005190C8(int p) { return 1; }
int func_00532C78(int p) { return 0; }
int func_00537B38(int p) { return 0; }
int func_0053FB24(int p) { return 0; }
int func_00556898(int p) { return 0; }
int func_0055696C(int p,int k) { return 0; }
int func_00579CEC(int p) { return 0; }
int func_0058D888(int p) { return !modal; }
int func_00662B58(unsigned *p,unsigned char s) { return 0; }
int func_0066C424(unsigned *p,unsigned char s) { ((unsigned char *)p)[4] = s; return 0; }

static void tabs(void)
{
    LAYOUT(root[0x1a0]);
    LAYOUT(buttons[4][0x70]);
    int offsets[] = {0x120,0x130,0x140,0x144};
    int expected[] = {1,3,4,4};
    root[0xee] = root[0xef] = 255;
    root[0x19e] = 1;
    for (int i = 0; i < 4; ++i) W(root,offsets[i]) = PTR(buttons[i]);
    for (int i = 0; i < 4; ++i) {
        root[0x78] = 0;
        buttons[i][0x5f] = 1;
        modal = 1;
        func_002BEEA8(PTR(root),0,NULL,0);
        assert(root[0x78] == 0);
        modal = 0;
        func_002BEEA8(PTR(root),0,NULL,0);
        assert(root[0x78] == expected[i]);
        buttons[i][0x5f] = 0;
    }
}

static void map_actions(void)
{
    LAYOUT(map[0x450]);
    LAYOUT(button[0xb8]);
    LAYOUT(up[0x98]);
    LAYOUT(down[0x98]);
    int hit[8] = {PTR(button),123};
    float pt[] = {10,0};
    button[13] = button[14] = 3;
    ((unsigned char *)hit)[22] = 64;
    assert(!func_002BFF00(hit,0,0,pt));
    assert(func_002BFF00(hit,1,1,pt) && (((unsigned char *)hit)[22] & 8));
    assert(!func_002BFF00(hit,0,0,pt) && (((unsigned char *)hit)[22] & 16));
    assert(!func_002BFF00(hit,0,0,pt) && !(((unsigned char *)hit)[22] & 16));
    W(map,0x214) = PTR(button);
    button[0x54] = 1;
    assert(func_0044A798(PTR(map)) && map[0x244]);
    button[0x54] = 0;
    assert(!func_0044A798(PTR(map)) && !map[0x244]);
    W(button,24) = 4;
    for (int i = 0; i < 4; ++i) W(map,0x108+4*i) = PTR(button);
    W(map,0x11c) = PTR(up);
    W(map,0x120) = PTR(down);
    map[0x124] = 8;
    map[0x127] = 2;
    for (int d = 0; d < 3; ++d) {
        up[0x5e] = d == 1;
        down[0x5e] = d == 2;
        func_004655F0(PTR(map),0,0,0);
        assert(step == d);
    }
}

static void items(void)
{
    LAYOUT(page[0x80]);
    LAYOUT(item[0x324]);
    LAYOUT(slot[0x100]);
    LAYOUT(dest[0x100]);
    LAYOUT(icon[0x100]);
    W(item,0x10) = PTR(page);
    item[0x229] = 1;
    for (int i = 0; i < 20; ++i) {
        int neighbors[] = {i/4*4 + (i+3)%4, i/4*4 + (i+1)%4, (i+4)%20, (i+16)%20};
        for (int dir = 0; dir < 8; ++dir) {
            item[0x308] = i;
            W(pad,32) = 1 << (16+dir);
            target = -1;
            assert(func_004778C8(PTR(item)) == (unsigned)neighbors[dir%4]);
            assert(target == item[0x308] && target == neighbors[dir%4]);
        }
    }
    W(item,0x168) = PTR(slot);
    W(slot,0x1c) = PTR(icon);
    W(icon,0) = PTR(icon);
    W(icon,16) = PTR(icon);
    W(item,0x200) = PTR(icon);
    slot[0xe1] = dest[0xf7] = 1;
    for (int k = 0; k < 2; ++k) {
        W(item,0x1f4+4*k) = PTR(dest);
        item[0x308] = step = 0;
        W(pad,32) = 8 << k;
        func_004778C8(PTR(item));
        assert(step == 3 && item[0x308] == 20+k);
    }
}

static void warp(void)
{
    LAYOUT(page[0x1bc]);
    LAYOUT(points[13][0x140]);
    LAYOUT(ok[0x60]);
    LAYOUT(cancel[0x60]);
    LAYOUT(hit[32]);
    W(page,0x160) = 13;
    for (int i = 0; i < 13; ++i) {
        W(page,0xec+4*i) = PTR(points[i]);
        W(page,0x164+4*i) = i;
        W(points[i],20) = PTR(hit);
    }
    W(page,0x1a8) = PTR(ok);
    W(page,0x1ac) = PTR(cancel);
    W(ok,20) = W(cancel,20) = PTR(hit);
    ok[13] = ok[14] = 3;
    for (int i = 1; i <= 13; ++i) {
        W(pad,32) = W(pad,300) = i % 2 ? 0x80000 : 0x800000;
        func_0043939C(PTR(page));
        assert(page[0x1b0] == i%13 && !page[0x1b2] && moves == i);
    }
    step = 0;
    W(pad,32) = W(pad,300) = 1;
    func_0043939C(PTR(page));
    assert(page[0x1b2] && step == 3);
}

static void gear(const char *path)
{
    LAYOUT(page[0x80]);
    LAYOUT(body[0x150]);
    LAYOUT(slots[26][0x58]);
    int table[26][4];
    FILE *fp = fopen(path,"rb");
    assert(fp && !fseek(fp,0x124f8,SEEK_SET));
    assert(fread(table,sizeof table,1,fp) == 1);
    fclose(fp);
    DAT_00463060 = PTR(table);
    W(body,16) = PTR(page);
    for (int i = 0; i < 26; ++i) W(body,200+4*i) = PTR(slots[i]);
    for (int start = 0; start < 26; ++start) {
        int q[26] = {start}, count = 1, seen = 1 << start;
        for (int i = 0; i < count; ++i) {
            for (int d = 0; d < 8; ++d) {
                W(body,0x130) = q[i];
                W(pad,32) = 1 << (16+d);
                target = 0;
                func_00462E04(PTR(body),0,0,NULL);
                int to = W(body,0x130);
                assert(to == table[q[i]][d%4] && to >= 0 && to < 26 && target == PTR(slots[to]));
                if (!(seen & (1 << to))) seen |= 1 << to, q[count++] = to;
            }
        }
        assert(count == 26);
    }
    puts("gear: 26/26 reachable from every slot with the local neighbor table");
}

extern void func_0044A108(int);
extern void func_0047E8C4(int,int,int);
extern void func_00485648(int);
int DAT_0047e930, *DAT_0047e934 = &unused;
int *DAT_00485718 = &controller;
float DAT_0048571c = 1;
static int touching;
int func_00584B94(int p,int f) { return 0; }
int func_0046A1D4(int p,int enable) { assert(!enable); return 0; }
int func_004727B8(int p,int enable) { assert(!enable); return 0; }
int func_00522958(int p) { return touching; }
int func_0066F2B8(unsigned *p,unsigned char s) { step = s; return 0; }

extern unsigned func_0044B758(int);
extern void func_0043D4F4(int);
int *DAT_0044bb00 = &unused, *DAT_0044bb20 = &unused, *DAT_0044bb38 = &unused;
int *DAT_0043d53c = &unused;
unsigned *DAT_0044bb24, *DAT_0044bb28, DAT_0044bb2c, DAT_0044bb34;
int DAT_0044bb1c;
float DAT_0044bb30;
char s_SE_S_MAP_KINSTA_ON_AREA_0044bb04[1];
int func_00100174(int *p) { return 0; }
int func_004484E0(int p) { return 0; }
int func_00448A94(int p) { return 0; }
int func_00449B1C(int p) { return 0; }
int func_00449C40(int p) { return 0; }
int func_0044AEC8(int p,unsigned a,unsigned b,int c) { return 0; }
int func_0044AFE8(int p) { return 0; }
int func_0044D0EC(int p,unsigned a,unsigned b,int c) { return 0; }
int func_0051B0B4(int p) { return 0; }
int func_0058D8C8(int p) { return 0; }
int func_0058DE90(int p) { return 0; }
int func_0058E1A8(int p) { return 0; }
int func_0066CC58(unsigned *p,unsigned char s) { step = s; return 0; }
int func_00556AF8(int p) { return 0; }
int func_00556BE0(int p) { return 0; }

/* 00425D24 creates talk answers with an A mask and no touch flag.
 * The highlighted answer (00425BAC) gets the decision bit (00425A04). */
extern unsigned func_002C0174(int, unsigned *);
static void talk_answer(void)
{
    LAYOUT(answer[32]);
    unsigned keys[68] = {1};
    W(answer,12) = 1;
    assert(!func_002C0174(PTR(answer),keys));
    answer[22] = 2;
    assert(func_002C0174(PTR(answer),keys) && (answer[22] & 4));
}

static void tutorial_and_skip(void)
{
    LAYOUT(map[0x298]);
    LAYOUT(button[0x88]);
    LAYOUT(hit[32]);
    LAYOUT(surface[32]);
    W(map,0x210) = PTR(button);
    W(map,0x14) = PTR(surface);
    surface[22] = 64;
    W(button,0x14) = PTR(hit);
    W(button,0x84) = 123;
    func_0047E8C4(PTR(button),1,0);
    assert(!W(hit,4));
    func_0044A108(PTR(map));
    assert(map[0x293] && !(surface[22] & 64));
    func_0047E8C4(PTR(button),0,map[0x293]);
    assert(W(hit,4) == 123 && (hit[22] & 64));

    LAYOUT(scope[0x60]);
    LAYOUT(world[0x60]);
    W(map,0x20c) = PTR(scope);
    W(map,0x214) = PTR(world);
    scope[0x5d] = 1;
    button[0x5f] = 1;
    map[0x293] = 0;
    func_0044B758(PTR(map));
    assert(step == 0);
    map[0x293] = 1;
    func_0044B758(PTR(map));
    assert(step == 4);

    LAYOUT(viewer[0x1a0]);
    viewer[0x78] = 5;
    for (int i = 0; i < 159; ++i) func_0043D4F4(PTR(viewer));
    assert(viewer[0x78] == 5);
    func_0043D4F4(PTR(viewer));
    assert(!viewer[0x78]);
    viewer[0x78] = 5;
    viewer[0x19c] = 2;
    func_0043D4F4(PTR(viewer));
    assert(viewer[0x78] == 5);

    LAYOUT(skip[0xb8]);
    W(skip,0xb0) = 123;
    touching = 1;
    step = 0;
    func_00485648(PTR(skip));
    assert(!skip[0xb4] && !step);
    float x = 10;
    memcpy(pad+16,&x,sizeof x);
    func_00485648(PTR(skip));
    assert(skip[0xb4] && !step);
    touching = 0;
    func_00485648(PTR(skip));
    assert(!skip[0xb4] && step == 3);
    step = 0;
    memset(pad,0,sizeof pad);
    puts("original KinSta tutorial, area action, viewer timer and Skip press/release passed");
}

int main(int argc, char **argv)
{
    controller = PTR(pad);
    talk_answer();
    tutorial_and_skip();
    tabs();
    map_actions();
    items();
    warp();
    if (argc == 2) gear(argv[1]);
    puts("menu handlers: tabs, touch, world switch, floor arrows, items and warp passed");
}

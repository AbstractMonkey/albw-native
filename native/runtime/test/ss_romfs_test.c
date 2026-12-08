/* The game's cached RomFS tables in save states (ss_convert.h): ss_convert.c must find them from
 * the archive object and leave them alone, and savestate.c restores bytes older conversions
 * rewrote. Values from slot10.state (USA 002761A0 crash on the FieldDark11 -> FieldDark12 change):
 * FieldDark12.szs data offset 0x09399A30 had been rewritten to 0x093BCBF0. */
#include <stdio.h>
#include <string.h>

#include "../ss_convert.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ss_romfs_test:%d: %s\n", __LINE__, #c); fails++; } } while (0)

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

static void make_arch(uint8_t *a, uint32_t va) {
    static const uint32_t tab[4][2] = {
        {0x440005B8u, 0x94u}, {0x4400064Cu, 0x4B4u}, {0x44000B00u, 0x163Cu}, {0x4400213Cu, 0x18C70u}};
    memset(a, 0, SS_ROMFS_ARCH_BYTES);
    for (int i = 0; i < 4; i++) {
        put32(a + 0x70 + i * 0x10, tab[i][0]);
        put32(a + 0x74 + i * 0x10, tab[i][1]);
        put32(a + 0x7C + i * 0x10, va);
    }
    put32(a + 0xB0, 0x1A820u);
}

int main(void) {
    const uint32_t va = 0x30100000u + SS_ROMFS_ARCH_OFF;
    uint8_t a[SS_ROMFS_ARCH_BYTES];
    SsSpan t[SS_ROMFS_NTABLES];

    CHECK(va == 0x30105940u);
    make_arch(a, va);
    CHECK(ss_romfs_tables(a, va, t));
    CHECK(t[0].va == 0x440005B8u && t[0].size == 0x94u);
    CHECK(t[3].va == 0x4400213Cu && t[3].size == 0x18C70u);

    /* the corrupted word (file meta entry at 0x44004DF0, data offset at +8) is inside a span */
    CHECK(ss_span_skip(t, 4, 0x44004DF8u) == 0x4400213Cu + 0x18C70u - 0x44004DF8u);
    CHECK(ss_span_skip(t, 4, 0x440005B8u) == 0x94u);
    CHECK(ss_span_skip(t, 4, 0x4400213Cu + 0x18C70u) == 0);   /* first word after the file table */
    CHECK(ss_span_skip(t, 4, 0x440005B4u) == 0);
    CHECK(ss_span_skip(t, 0, 0x44004DF8u) == 0);

    /* not the archive (owner), not mounted (zero), uncached (+8), empty, overlap, wrap, unaligned */
    make_arch(a, va);
    put32(a + 0xAC, va + 4);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0x70, 0);
    CHECK(!ss_romfs_tables(a, va, t));
    memset(a, 0, sizeof a);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0x78, 1);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0x74, 0);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0xA0, 0x440005B8u);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0xA0, 0xFFFFFF00u);
    CHECK(!ss_romfs_tables(a, va, t));
    make_arch(a, va);
    put32(a + 0x80, 0x4400064Eu);
    CHECK(!ss_romfs_tables(a, va, t));

    /* unaligned size / size < 4 in reloc()-style step loop visits adjacent words cleanly once */
    static const SsSpan tiny[2] = {{0x44001004u, 2u}, {0x4400100Cu, 7u}};
    int seen[8] = {0};
    size_t len = 32;
    for (size_t o = 0; o + 4 <= len; o += 4) {
        uint32_t skip = ss_span_skip(tiny, 2, 0x44001000u + (uint32_t)o);
        if (skip) {
            size_t max_step = (len - o) & ~(size_t)3u, step = ((size_t)skip + 3u) & ~(size_t)3u;
            o += (step < max_step ? step : max_step) - 4u;
            continue;
        }
        seen[o / 4]++;
    }
    CHECK(seen[0] == 1 && seen[1] == 0 && seen[2] == 1 && seen[3] == 0 &&
          seen[4] == 0 && seen[5] == 1 && seen[6] == 1 && seen[7] == 1);

    /* level-3 header validation: sequential offsets [0x28, data_off] and exact table sizes */
    make_arch(a, va);
    CHECK(ss_romfs_tables(a, va, t));
    uint32_t hdr[10] = {0x28u, 0x28u, 0x94u, 0xBCu, 0x4B4u, 0x570u, 0x163Cu, 0x1BACu, 0x18C70u, 0x1A820u};
    CHECK(ss_romfs_hdr_ok(hdr, 0x1A820u, t));
    hdr[7] = 0x1A820u;   /* bad offset pointing into file payload */
    CHECK(!ss_romfs_hdr_ok(hdr, 0x1A820u, t));
    hdr[7] = 0x1BACu;
    hdr[0] = 0x20u;
    CHECK(!ss_romfs_hdr_ok(hdr, 0x1A820u, t));
    hdr[0] = 0x28u;
    CHECK(!ss_romfs_hdr_ok(hdr, 0x1A818u, t));
    hdr[8] = 0x18C74u;
    CHECK(!ss_romfs_hdr_ok(hdr, 0x1A820u, t));
    hdr[8] = 0x18C70u;
    hdr[9] = 0x20u;
    CHECK(!ss_romfs_hdr_ok(hdr, 0x20u, t));

    /* the repair restores exactly the rewritten bytes */
    uint8_t have[32], want[32];
    for (int i = 0; i < 32; i++) have[i] = want[i] = (uint8_t)(i * 7);
    put32(want + 8, 0x09399A30u);
    put32(have + 8, 0x093BCBF0u);
    CHECK(ss_restore_bytes(have, want, sizeof have) == 3);
    CHECK(!memcmp(have, want, sizeof have));
    CHECK(ss_restore_bytes(have, want, sizeof have) == 0);

    if (fails) return 1;
    printf("ss_romfs_test: ok\n");
    return 0;
}

/* A terrain copy (native/runtime/neighbour_terrain.c) shows the meshes the game's own model shows: slot_load
 * must do what the MapField constructor (004D1E9C) does after creating the model. 004D18B4 shows the fissure
 * meshes (slit_on*) or the whole wall (slit_off*); the game calls it in Hyrule, never in Lorule, whose models
 * have slit_on* meshes that are always there. 001340A4 shows the after* or before* meshes by the map object's
 * event flag: 233 for FieldLight27 (Ravio's shop sign on Link's House), 250 for FieldLight2, no other area.
 * Without these every mesh showed: fissure stones on a plain cliff before the fissures open.
 * Links the real neighbour_terrain.c on stub game functions that record their calls (-no-pie: game pointers
 * are 32 bits). */
#include "../neighbour_terrain.c"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s (%s, flags %s)\n", __FILE__, __LINE__, #c, \
                                          g_area->model, g_flag ? "set" : "clear"); fails++; } } while (0)

/* ------------------------------------------------------------------ the game, made up */
static const FieldArea *g_area;
static int g_flag;                             /* the value of every event flag */
static uint32_t g_flag_id;                     /* the last event flag asked for */
static int g_slit_calls, g_event_calls, g_event_model;
static uint32_t g_slit_model, g_event_value;
static char g_order[8];                        /* the calls in order: S fissures, F the flag, E events */
static void called(char c) { size_t n = strlen(g_order); if (n + 1 < sizeof g_order) g_order[n] = c; }

static char g_heap[0x100], g_model[0x200], g_res[0x120], g_flags_obj[4];
static uint8_t g_data[0x100], g_block[0x100];
static uint32_t g_vtable[16];

char data_00709DF8[4];
uint32_t data_00715210[1], data_0070B960[1], data_0070B728[1], data_006F5988[1];
long g_plat_frames;

float albw_view_zoom(void) { return 1.f; }
const float *albw_debug_player_pos(void) { return NULL; }
const char *albw_rom_path(void) { return "rom"; }
void *pmem_alloc(size_t n) { (void)n; return g_block; }
void pmem_free(void *p) { (void)p; }

static void do_create(void *self, void *data, uint32_t size, void *heap) { (void)self; (void)data; (void)size; (void)heap; }
void *func_0010CC7C(void *addr, uint32_t size, route_safestr *name, int lock) {
    (void)addr; (void)size; (void)name; (void)lock;
    return g_heap;
}
void *func_0010983C(void *heap_mgr, void *heap) { (void)heap_mgr; (void)heap; return NULL; }
void *func_0010CF28(uint32_t size, void *heap, int32_t align) { (void)size; (void)heap; (void)align; return g_data; }
void *func_006893EC(void *factory, void *heap, int32_t align) {
    (void)factory; (void)heap; (void)align;
    g_vtable[0x18 / 4] = GPTR_OF(do_create);
    RF(g_res, 0, uint32_t) = GPTR_OF(g_vtable);
    return g_res;
}
int func_0023387C(void *res, void *heap) { (void)res; (void)heap; return 0; }
uint32_t func_00533400(void *res, route_safestr *name) { (void)name; return GPTR_OF(res); }
uint32_t func_002C2D00(void *arg) { (void)arg; return GPTR_OF(g_model); }
void func_004CEAF0(int model) { (void)model; }

void func_004D18B4(int model) { called('S'); g_slit_calls++; g_slit_model = (uint32_t)model; }
void func_001340A4(uint32_t unused, int model, uint32_t after) {
    (void)unused;
    called('E');
    g_event_calls++;
    g_event_model = model;
    g_event_value = after;
}
_Bool func_00584B94(uint32_t flags, uint32_t id) {
    called('F');
    CHECK(flags != 0 && flags == data_0070B728[0]);   /* the game asks no missing flag object */
    g_flag_id = id;
    return g_flag;
}

/* the ROM: every archive holds the area's model, 16 bytes */
int romfs_open(const char *path) { (void)path; return 0; }
uint8_t *romfs_read(const char *path, size_t *size) { (void)path; *size = 16; return calloc(1, 16); }
uint8_t *yaz0_decompress_alloc(const uint8_t *src, size_t n, size_t *out) { (void)src; *out = n; return calloc(1, n); }
int sarc_open(Sarc *s, const uint8_t *buf, size_t n) { (void)s; (void)buf; (void)n; return 0; }
void sarc_close(Sarc *s) { (void)s; }
const SarcFile *sarc_find(const Sarc *s, const char *name) {
    static const uint8_t bytes[16];
    static const SarcFile f = {.data = bytes, .size = sizeof bytes};
    (void)s; (void)name;
    return &f;
}

/* ------------------------------------------------------------------ the test */
int main(void) {
    enum { N_AREAS = sizeof field_areas / sizeof *field_areas };
    int events = 0;
    data_0070B728[0] = GPTR_OF(g_flags_obj);
    for (int i = 0; i < N_AREAS; i++) {
        g_area = &field_areas[i];
        uint32_t event = !strcmp(g_area->model, "fld_o_2C") ? 233 : !strcmp(g_area->model, "fld_o_02") ? 250 : 0;
        events += event != 0;
        for (g_flag = 0; g_flag < 2; g_flag++) {
            NtSlot s = {.area = -1};
            g_slit_calls = g_event_calls = 0;
            memset(g_order, 0, sizeof g_order);
            g_flag_id = 0;
            CHECK(slot_load(&s, i) == 0 && s.model == GPTR_OF(g_model));
            if (g_area->course == COURSE_FIELD_LIGHT)
                CHECK(g_slit_calls == 1 && g_slit_model == s.model);
            else
                CHECK(g_slit_calls == 0);
            if (event)
                CHECK(g_event_calls == 1 && (uint32_t)g_event_model == s.model && g_flag_id == event &&
                      g_event_value == (uint32_t)g_flag);
            else
                CHECK(g_event_calls == 0);
            CHECK(!strcmp(g_order, g_area->course != COURSE_FIELD_LIGHT ? "" : event ? "SFE" : "S"));
        }
        if (event) {   /* no flag object yet: the event counts as not reached, as in the game's 005822A0 */
            NtSlot s = {.area = -1};
            g_flag = 1;
            g_event_value = 1;
            data_0070B728[0] = 0;
            memset(g_order, 0, sizeof g_order);
            CHECK(slot_load(&s, i) == 0 && !strcmp(g_order, "SE") && g_event_value == 0);
            data_0070B728[0] = GPTR_OF(g_flags_obj);
        }
    }
    g_flag = 0;
    CHECK(events == 2);
    if (fails) { fprintf(stderr, "neighbour_flags_test: %d failures\n", fails); return 1; }
    printf("neighbour_flags_test: %d areas ok\n", (int)N_AREAS);
    return 0;
}

/* sead::Thread::~Thread (native/sdk/os.c func_0049C008, ALBW_THREAD_DTOR_BLOCK), -m32: a running thread
 * (state 1) is asked to quit through 0049BC44(self, 0). The 0 puts the quit message at the back of the
 * thread's queue (0049BC70); os.c called it with one argument, so a leftover value decided (BOOT_LOG 236).
 * The prototype below is the matched function's: a block that declares another does not compile. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ALBW_GP
#define U32(p, o) (*(uint32_t *)((uint8_t *)(p) + (o)))
#define S32(p, o) (*(int32_t *)((uint8_t *)(p) + (o)))
#define PTR(p, o) (*(void **)((uint8_t *)(p) + (o)))
#define NNTHREAD_HANDLE(t) U32(t, 0)
#define NNTHREAD_JOINED(t) (*((uint8_t *)(t) + 4))

static char calls[64];
static void note(const char *s) { strcat(calls, s); strcat(calls, " "); }
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s (calls: %s)\n", __FILE__, __LINE__, #c, calls); fails++; } } while (0)

static uint8_t self[0x90], mgr[0x30], thread[8], stack[8];
uint32_t data_006F751C[32];
void *data_00715430[1];
static uint32_t quit_front;

void func_0049BC44(void *t, uint32_t front) { note(t == self ? "quit" : "quit?"); quit_front = front; }
void func_0010F1F8(void *node) { note(node == self + 0x58 ? "unlink" : "unlink?"); }
void func_0058FA5C(void *p) { note(p == thread ? "delete" : "delete?"); }
void func_0058FA08(void *p) { note(p == stack ? "delete[]" : "delete[]?"); }
void func_0048C0C0(void *q) { note(q == self + 0x1C ? "queue" : "queue?"); }
void *func_0048C144(void *q) { return q; }
void *func_004A1520(void *p) { return p; }
static uint32_t albw_os_wait1(uint32_t h, int64_t ns) { note(h == 77 && ns == -1 ? "wait" : "wait?"); return 0; }
static void result_check(uint32_t r) { (void)r; }
static void nnthread_finalize(void *t) { (void)t; }

#include "thread_dtor_block.inc"

static void run(int state, const char *want) {
    memset(self, 0, sizeof self); memset(mgr, 0, sizeof mgr); memset(thread, 0, sizeof thread);
    calls[0] = 0; quit_front = 0xA5A5A5A5u;
    data_00715430[0] = mgr;
    U32(thread, 0) = 77;
    U32(self, 0x64) = 1; S32(mgr, 0x1C) = 3; S32(self, 0x78) = state;
    PTR(self, 0x7C) = thread; PTR(self, 0x80) = stack;
    CHECK(func_0049C008(self) == self);
    CHECK(!strcmp(calls, want));
    CHECK(S32(mgr, 0x1C) == 2);
}

int main(void) {
    run(1, "unlink quit delete delete[] queue ");
    CHECK(quit_front == 0);
    run(2, "unlink wait delete delete[] queue ");
    CHECK(NNTHREAD_JOINED(thread) == 1 && S32(self, 0x78) == 4);
    run(4, "unlink delete delete[] queue ");
    if (fails) return 1;
    printf("thread_dtor_test: ok\n");
    return 0;
}

/* memstat.h (the route step "mem"): it sees 100 MB of new address space and newly opened files, both gone again
 * after they are released, VmPeak keeps the most, and reading twice changes nothing. With -DALBW_WINDOWS: -1. */
#include <stdio.h>
#include <sys/mman.h>
#include "../memstat.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "memstat_test: line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
    MemStat a, b, c;
#ifdef ALBW_WINDOWS
    (void)b; (void)c;
    CHECK(mem_stat(&a) == -1);
#else
    const size_t big = 100u << 20;
    int fd[5];
    CHECK(mem_stat(&a) == 0 && mem_stat(&b) == 0);
    CHECK(a.vm_kb > 0 && a.rss_kb > 0 && a.peak_kb >= a.vm_kb && a.fds >= 1);
    CHECK(b.vm_kb == a.vm_kb && b.fds == a.fds);
    void *p = mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(p != MAP_FAILED);
    for (int i = 0; i < 5; i++) CHECK((fd[i] = open("/dev/null", O_RDONLY)) >= 0);
    CHECK(mem_stat(&b) == 0);
    CHECK(b.vm_kb == a.vm_kb + (long)(big >> 10) && b.fds == a.fds + 5);
    munmap(p, big);
    for (int i = 0; i < 5; i++) close(fd[i]);
    CHECK(mem_stat(&c) == 0);
    CHECK(c.vm_kb == a.vm_kb && c.fds == a.fds && c.peak_kb >= b.vm_kb);
#endif
    return 0;
}

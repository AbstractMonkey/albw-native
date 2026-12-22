/* The route step "mem" (platform.c route_step): the process's own address space, resident memory, the most
 * address space it ever had (VmPeak) and its open files, at the moment of the call. Uses the stack only and
 * counts the open files without opening one (fcntl over the FDSize slots), so a reading does not change the
 * next one. Linux only (the Windows build is Linux ELF code too, but has no /proc: -1).
 * Test: test/memstat_test.c */
#pragma once
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct { long vm_kb, rss_kb, peak_kb, fds; } MemStat;

static int mem_stat(MemStat *m) {
#if defined(__linux__) && !defined(ALBW_WINDOWS)
    static const char *const names[] = {"\nVmSize:", "\nVmRSS:", "\nVmPeak:", "\nFDSize:"};
    char b[8192];
    long v[4];
    size_t n = 0;
    ssize_t k;
    int fd = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    while (n < sizeof b - 1 && (k = read(fd, b + n, sizeof b - 1 - n)) > 0) n += (size_t)k;
    close(fd);
    b[n] = 0;
    for (int i = 0; i < 4; i++) {
        const char *p = strstr(b, names[i]);
        if (!p) return -1;
        v[i] = atol(p + strlen(names[i]));
    }
    *m = (MemStat){v[0], v[1], v[2], 0};
    for (int i = 0; i < v[3]; i++) m->fds += fcntl(i, F_GETFD) != -1;
    return 0;
#else
    (void)m;
    return -1;
#endif
}

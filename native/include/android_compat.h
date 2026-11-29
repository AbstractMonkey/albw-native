/* Android (bionic, API 24): what the native layer uses from glibc that bionic lacks or hides.
 * Force-included into every native source of the Android build (tools/link.sh, ALBW_ARCH=android);
 * the definitions are in native/platform/android.c. */
#pragma once
#ifdef __ANDROID__
#include <pthread.h>

/* <execinfo.h>: declared by bionic only from API 33 */
int albw_backtrace(void **buf, int size);
void albw_backtrace_symbols_fd(void *const *buf, int size, int fd);
#define backtrace albw_backtrace
#define backtrace_symbols_fd albw_backtrace_symbols_fd

/* glibc's non-blocking join: the one caller (sdk/os.c) joins only threads it saw finish */
#define pthread_tryjoin_np(t, ret) pthread_join((t), (ret))
#endif

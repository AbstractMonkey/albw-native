#pragma once
#include <stddef.h>
#include <stdint.h>

extern int albw_arabic;
extern int albw_arabic_trace;
int cfg_language(void);
int cfg_language_forced(void);
size_t arabic_archive_count(void);
size_t arabic_archive_size(const char *path);
/* Input must contain exactly arabic_archive_size(path) bytes. Caller frees output. */
uint8_t *arabic_archive(const char *path, const uint8_t *src, size_t *size);

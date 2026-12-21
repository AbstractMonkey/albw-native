#pragma once
#include <stddef.h>
#include <stdint.h>

extern int albw_arabic;
extern int albw_arabic_trace;
/* a translation the player supplies as files (sdk/services.c sets it, sdk/fs.c mounts it) */
enum { FILES_LANG_NONE, FILES_LANG_PORTUGUESE, FILES_LANG_CHINESE, FILES_LANG_COUNT };
extern int albw_files_lang;
int cfg_language(void);
int cfg_language_forced(void);
/* how many archives Arabic replaces in the European (usa 0) or the American (usa 1) ROM */
size_t arabic_archive_count(int usa);
/* the size of the player's archive at this RomFS path that Arabic replaces (EU_English/..., US_English/...), 0 = none */
size_t arabic_archive_size(const char *path);
/* Input must contain exactly arabic_archive_size(path) bytes. Caller frees output. */
uint8_t *arabic_archive(const char *path, const uint8_t *src, size_t *size);

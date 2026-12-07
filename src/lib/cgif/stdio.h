#pragma once
#include <stddef.h>

/* cgif only writes through its callback here; file output is not available. */
typedef struct cgif_file FILE;
static inline FILE *fopen(const char *path, const char *mode) { (void)path; (void)mode; return NULL; }
static inline size_t fwrite(const void *p, size_t size, size_t n, FILE *f) { (void)p; (void)size; (void)n; (void)f; return 0; }
static inline int fclose(FILE *f) { (void)f; return -1; }

/*
 * Ra OS — Freestanding Memory, String, and Formatting Utilities
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_STRING_H
#define RA_STRING_H

#include "ra/types.h"

void *memset(void *dst, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int   memcmp(const void *a, const void *b, size_t n);

size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strncpy(char *dst, const char *src, size_t n);
char   ra_toupper(char c);
int    ra_strcasecmp(const char *a, const char *b);

/* Minimal printf-style formatter into a bounded buffer */
int k_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int k_snprintf(char *buf, size_t size, const char *fmt, ...);

#endif /* RA_STRING_H */

/*
 * Ra OS — Freestanding Memory, String, and Formatting Implementation
 * License: GPL-2.0 (see ra-os/LICENSE)
 *
 * Because Ra OS links with -nostdlib (no libc), we provide compact,
 * alignment-safe implementations of standard memory/string primitives and
 * a bounded formatter (k_vsnprintf / k_snprintf).
 */

#include "ra/string.h"

void *memset(void *dst, int c, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint8_t val = (uint8_t)c;
    while (n--) {
        *p++ = val;
    }
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || n == 0) {
        return dst;
    }
    if (d < s) {
        while (n--) {
            *d++ = *s++;
        }
    } else {
        d += n;
        s += n;
        while (n--) {
            *--d = *--s;
        }
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    while (n--) {
        if (*pa != *pb) {
            return (int)*pa - (int)*pb;
        }
        pa++;
        pb++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t len = 0;
    while (s[len] != '\0') {
        len++;
    }
    return len;
}

int strcmp(const char *a, const char *b)
{
    while (*a && (*a == *b)) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n-- > 0) {
        if (*a != *b || *a == '\0') {
            return (int)(uint8_t)*a - (int)(uint8_t)*b;
        }
        a++;
        b++;
    }
    return 0;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i] != '\0'; i++) {
        dst[i] = src[i];
    }
    for (; i < n; i++) {
        dst[i] = '\0';
    }
    return dst;
}

char ra_toupper(char c)
{
    if (c >= 'a' && c <= 'z') {
        return (char)(c - ('a' - 'A'));
    }
    return c;
}

int ra_strcasecmp(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = ra_toupper(*a);
        char cb = ra_toupper(*b);
        if (ca != cb) {
            return (int)(uint8_t)ca - (int)(uint8_t)cb;
        }
        a++;
        b++;
    }
    return (int)(uint8_t)ra_toupper(*a) - (int)(uint8_t)ra_toupper(*b);
}

static void emit_char(char *buf, size_t size, size_t *pos, char c)
{
    if (*pos + 1 < size) {
        buf[*pos] = c;
    }
    (*pos)++;
}

static void emit_uint(char *buf, size_t size, size_t *pos,
                      uint64_t val, uint32_t base, bool upper,
                      int width, char pad)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[32];
    int len = 0;

    if (val == 0) {
        tmp[len++] = '0';
    } else {
        while (val > 0 && len < (int)sizeof(tmp)) {
            tmp[len++] = digits[val % base];
            val /= base;
        }
    }

    while (len < width) {
        emit_char(buf, size, pos, pad);
        width--;
    }
    while (len > 0) {
        emit_char(buf, size, pos, tmp[--len]);
    }
}

int k_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    size_t pos = 0;
    if (size == 0) {
        return 0;
    }

    while (*fmt != '\0') {
        if (*fmt != '%') {
            emit_char(buf, size, &pos, *fmt++);
            continue;
        }
        fmt++; /* skip '%' */

        char pad = ' ';
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }

        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        bool is_long = false;
        while (*fmt == 'l') {
            is_long = true;
            fmt++;
        }

        switch (*fmt) {
        case '%':
            emit_char(buf, size, &pos, '%');
            break;
        case 'c': {
            char c = (char)va_arg(ap, int);
            emit_char(buf, size, &pos, c);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) {
                s = "(null)";
            }
            size_t slen = strlen(s);
            while ((int)slen < width) {
                emit_char(buf, size, &pos, ' ');
                width--;
            }
            while (*s) {
                emit_char(buf, size, &pos, *s++);
            }
            break;
        }
        case 'd':
        case 'i': {
            int64_t v = is_long ? va_arg(ap, int64_t) : (int64_t)va_arg(ap, int);
            if (v < 0) {
                emit_char(buf, size, &pos, '-');
                if (width > 0) {
                    width--;
                }
                emit_uint(buf, size, &pos, (uint64_t)(-(v + 1)) + 1ULL, 10, false, width, pad);
            } else {
                emit_uint(buf, size, &pos, (uint64_t)v, 10, false, width, pad);
            }
            break;
        }
        case 'u': {
            uint64_t v = is_long ? va_arg(ap, uint64_t) : (uint64_t)va_arg(ap, unsigned int);
            emit_uint(buf, size, &pos, v, 10, false, width, pad);
            break;
        }
        case 'x':
        case 'X': {
            uint64_t v = is_long ? va_arg(ap, uint64_t) : (uint64_t)va_arg(ap, unsigned int);
            emit_uint(buf, size, &pos, v, 16, (*fmt == 'X'), width, pad);
            break;
        }
        case 'p': {
            uintptr_t v = (uintptr_t)va_arg(ap, void *);
            emit_char(buf, size, &pos, '0');
            emit_char(buf, size, &pos, 'x');
            emit_uint(buf, size, &pos, (uint64_t)v, 16, false, 16, '0');
            break;
        }
        default:
            emit_char(buf, size, &pos, '%');
            if (*fmt) {
                emit_char(buf, size, &pos, *fmt);
            }
            break;
        }
        if (*fmt) {
            fmt++;
        }
    }

    buf[(pos < size) ? pos : (size - 1)] = '\0';
    return (int)pos;
}

int k_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int ret = k_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return ret;
}

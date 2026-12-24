/*
 * Ra OS — Freestanding Base Types and Compiler Helpers
 * Target: Raspberry Pi 3 Model B+ (BCM2837B0, ARM Cortex-A53, AArch64)
 * License: GPL-2.0 (see ra-os/LICENSE)
 */

#ifndef RA_TYPES_H
#define RA_TYPES_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Signed size type for freestanding environments */
typedef int64_t ssize_t;

/* Compiler attribute shortcuts */
#define RA_PACKED          __attribute__((packed))
#define RA_ALIGNED(n)      __attribute__((aligned(n)))
#define RA_UNUSED(x)       ((void)(x))
#define RA_NORETURN        __attribute__((noreturn))
#define RA_LIKELY(x)       __builtin_expect(!!(x), 1)
#define RA_UNLIKELY(x)     __builtin_expect(!!(x), 0)

#define RA_ARRAY_LEN(arr)  (sizeof(arr) / sizeof((arr)[0]))
#define RA_MIN(a, b)       ((a) < (b) ? (a) : (b))
#define RA_MAX(a, b)       ((a) > (b) ? (a) : (b))

#define RA_ALIGN_UP(val, align)   (((val) + ((align) - 1)) & ~((align) - 1))
#define RA_ALIGN_DOWN(val, align) ((val) & ~((align) - 1))

/* Standard Ra OS status codes */
#define RA_OK              0
#define RA_ERR_INVALID    -1
#define RA_ERR_NOMEM      -2
#define RA_ERR_IO         -3
#define RA_ERR_TIMEOUT    -4
#define RA_ERR_NOTFOUND   -5
#define RA_ERR_UNSUP      -6

#endif /* RA_TYPES_H */

/*
 * compat_types.h -- Cross-compiler (VC++ 9.0 C89/C++98 & GCC) base types and macros
 *
 * Part of WMSSTV (GPLv2).
 */

#ifndef WMSSTV_COMPAT_TYPES_H
#define WMSSTV_COMPAT_TYPES_H

#include <stddef.h>

/* Compiler detection */
#if defined(_MSC_VER)
#define WMSSTV_COMPILER_MSVC 1
#else
#define WMSSTV_COMPILER_MSVC 0
#endif

#if defined(__GNUC__)
#define WMSSTV_COMPILER_GCC 1
#else
#define WMSSTV_COMPILER_GCC 0
#endif

/* Platform detection */
#if defined(_WIN32_WCE) || defined(UNDER_CE)
#define WMSSTV_PLATFORM_WINCE 1
#define WMSSTV_PLATFORM_WIN32 0
#elif defined(_WIN32)
#define WMSSTV_PLATFORM_WINCE 0
#define WMSSTV_PLATFORM_WIN32 1
#else
#define WMSSTV_PLATFORM_WINCE 0
#define WMSSTV_PLATFORM_WIN32 0
#endif

/* Architecture detection */
#if defined(_M_ARM) || defined(ARM) || defined(_ARM_) || defined(__arm__)
#define WMSSTV_ARCH_ARM 1
#define WMSSTV_ARCH_X86 0
#elif defined(_M_IX86) || defined(__i386__)
#define WMSSTV_ARCH_ARM 0
#define WMSSTV_ARCH_X86 1
#else
#define WMSSTV_ARCH_ARM 0
#define WMSSTV_ARCH_X86 0
#endif

/* Fixed-width integer types (VC++ 9.0 lacks <stdint.h> / <cstdint>) */
#if defined(_MSC_VER) && (_MSC_VER < 1600)

typedef signed char        int8_t;
typedef unsigned char      uint8_t;
typedef signed short       int16_t;
typedef unsigned short     uint16_t;
typedef signed int         int32_t;
typedef unsigned int       uint32_t;
typedef signed __int64     int64_t;
typedef unsigned __int64   uint64_t;

#ifndef _INTPTR_T_DEFINED
#define _INTPTR_T_DEFINED
#if defined(_WIN64)
typedef __int64            intptr_t;
#else
typedef int                intptr_t;
#endif
#endif

#ifndef _UINTPTR_T_DEFINED
#define _UINTPTR_T_DEFINED
#if defined(_WIN64)
typedef unsigned __int64   uintptr_t;
#else
typedef unsigned int       uintptr_t;
#endif
#endif

#ifndef INT8_MIN
#define INT8_MIN   (-127 - 1)
#define INT8_MAX   127
#define UINT8_MAX  0xFFU
#define INT16_MIN  (-32767 - 1)
#define INT16_MAX  32767
#define UINT16_MAX 0xFFFFU
#define INT32_MIN  (-2147483647 - 1)
#define INT32_MAX  2147483647
#define UINT32_MAX 0xFFFFFFFFU
#define INT64_MIN  (-9223372036854775807i64 - 1)
#define INT64_MAX  9223372036854775807i64
#define UINT64_MAX 0xFFFFFFFFFFFFFFFFui64
#endif

#else /* GCC / C99 / MSVC 2010+ */

#include <stdint.h>

#endif

/* Calling / linkage / inline helpers */
#ifdef __cplusplus
#define WMSSTV_EXTERN_C_BEGIN extern "C" {
#define WMSSTV_EXTERN_C_END   }
#define WMSSTV_INLINE         inline
#else
#define WMSSTV_EXTERN_C_BEGIN
#define WMSSTV_EXTERN_C_END
#if defined(_MSC_VER)
#define WMSSTV_INLINE         __inline
#elif defined(__GNUC__)
#define WMSSTV_INLINE         __inline__
#else
#define WMSSTV_INLINE
#endif
#endif

/* C89/C++98 compile-time assertion */
#define WMSSTV_CONCAT_IMPL(a, b) a##b
#define WMSSTV_CONCAT(a, b)      WMSSTV_CONCAT_IMPL(a, b)
#define WMSSTV_STATIC_ASSERT(cond, name) \
	typedef char WMSSTV_CONCAT(wmsstv_static_assert_, name)[(cond) ? 1 : -1]

#define WMSSTV_ARRAY_LEN(arr) (sizeof(arr) / sizeof((arr)[0]))
#define WMSSTV_UNUSED(x)      ((void)(x))

/* Sanity checks on type widths */
WMSSTV_STATIC_ASSERT(sizeof(int8_t)   == 1, int8_size);
WMSSTV_STATIC_ASSERT(sizeof(uint8_t)  == 1, uint8_size);
WMSSTV_STATIC_ASSERT(sizeof(int16_t)  == 2, int16_size);
WMSSTV_STATIC_ASSERT(sizeof(uint16_t) == 2, uint16_size);
WMSSTV_STATIC_ASSERT(sizeof(int32_t)  == 4, int32_size);
WMSSTV_STATIC_ASSERT(sizeof(uint32_t) == 4, uint32_size);
WMSSTV_STATIC_ASSERT(sizeof(int64_t)  == 8, int64_size);
WMSSTV_STATIC_ASSERT(sizeof(uint64_t) == 8, uint64_size);

#endif /* WMSSTV_COMPAT_TYPES_H */

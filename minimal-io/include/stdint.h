/*
 * port9/include/stdint.h -- ISO C99 <stdint.h> for 9front/kencc.
 *
 * int64_t is vlong, i.e. what kencc maps `long long' to.  That matters:
 * mruby formats mrb_int/uint64_t with "lld"/"llu"/"llx", and Plan 9's fmt
 * expects vlong/uvlong for those verbs (see /sys/include/libc.h's
 * #pragma varargck entries).
 *
 * Plan 9 C is ILP32 with 64-bit pointers, so `long' is 32-bit and the
 * pointer-sized types must come from u.h: uintptr (not ulong) for
 * uintptr_t, vlong for intptr_t.  Getting this wrong makes SET_OBJ_VALUE
 * emit "conversion of pointer to shorter integer" and SET_SYM_VALUE emit
 * "stupid shift: 32".
 *
 * SIZE_MAX and UINT64_MAX are spelled identically so that the
 * `#if UINT64_MAX == SIZE_MAX' architecture probe in mruby.h picks
 * MRB_64BIT; the build also passes -DMRB_64BIT explicitly.
 */
#ifndef _PORT9_STDINT_H
#define _PORT9_STDINT_H

#include <libc.h>

typedef signed char	int8_t;
typedef unsigned char	uint8_t;
typedef short		int16_t;
typedef unsigned short	uint16_t;
typedef int		int32_t;
typedef unsigned int	uint32_t;
typedef vlong		int64_t;
typedef uvlong		uint64_t;

typedef int8_t		int_least8_t;
typedef uint8_t		uint_least8_t;
typedef int16_t		int_least16_t;
typedef uint16_t	uint_least16_t;
typedef int32_t		int_least32_t;
typedef uint32_t	uint_least32_t;
typedef int64_t		int_least64_t;
typedef uint64_t	uint_least64_t;

typedef int8_t		int_fast8_t;
typedef uint8_t		uint_fast8_t;
typedef int16_t		int_fast16_t;
typedef uint16_t	uint_fast16_t;
typedef int32_t		int_fast32_t;
typedef uint32_t	uint_fast32_t;
typedef int64_t		int_fast64_t;
typedef uint64_t	uint_fast64_t;

typedef vlong		intptr_t;
typedef uintptr		uintptr_t;

typedef int64_t		intmax_t;
typedef uint64_t	uintmax_t;

#define INT8_MIN	(-128)
#define INT8_MAX	127
#define UINT8_MAX	255

#define INT16_MIN	(-32767-1)
#define INT16_MAX	32767
#define UINT16_MAX	65535

#define INT32_MIN	(-2147483647-1)
#define INT32_MAX	2147483647
#define UINT32_MAX	4294967295U

#define INT64_MIN	(-9223372036854775807LL-1)
#define INT64_MAX	9223372036854775807LL
#define UINT64_MAX	18446744073709551615ULL

#define INTPTR_MIN	INT64_MIN
#define INTPTR_MAX	INT64_MAX
#define UINTPTR_MAX	UINT64_MAX

#define INTMAX_MIN	INT64_MIN
#define INTMAX_MAX	INT64_MAX
#define UINTMAX_MAX	UINT64_MAX

#define SIZE_MAX	UINT64_MAX
#define PTRDIFF_MIN	INT64_MIN
#define PTRDIFF_MAX	INT64_MAX

#define INT8_C(x)	(x)
#define UINT8_C(x)	(x)
#define INT16_C(x)	(x)
#define UINT16_C(x)	(x)
#define INT32_C(x)	(x)
#define UINT32_C(x)	(x##U)
#define INT64_C(x)	(x##LL)
#define UINT64_C(x)	(x##ULL)
#define INTMAX_C(x)	(x##LL)
#define UINTMAX_C(x)	(x##ULL)

#endif

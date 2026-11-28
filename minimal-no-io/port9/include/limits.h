/*
 * port9/include/limits.h -- ISO C <limits.h> for 9front/kencc.
 *
 * Plan 9 C is ILP32 with 64-bit pointers: int and long are both 32-bit
 * (cmd/7c/txt.c: SZ_INT=4, SZ_LONG=4), vlong is 64-bit.  So LONG_MAX is
 * 2^31-1, NOT 2^63-1.  Do not "fix" these to LP64 values.
 */
#ifndef _PORT9_LIMITS_H
#define _PORT9_LIMITS_H

#include <libc.h>

#ifndef CHAR_BIT
#define CHAR_BIT	8
#endif

#ifndef SCHAR_MIN
#define SCHAR_MIN	(-128)
#endif
#ifndef SCHAR_MAX
#define SCHAR_MAX	127
#endif
#ifndef UCHAR_MAX
#define UCHAR_MAX	255
#endif

#ifndef SHRT_MIN
#define SHRT_MIN	(-32767-1)
#endif
#ifndef SHRT_MAX
#define SHRT_MAX	32767
#endif
#ifndef USHRT_MAX
#define USHRT_MAX	65535
#endif

#ifndef INT_MIN
#define INT_MIN		(-2147483647-1)
#endif
#ifndef INT_MAX
#define INT_MAX		2147483647
#endif
#ifndef UINT_MAX
#define UINT_MAX	4294967295U
#endif

#ifndef LONG_MIN
#define LONG_MIN	(-2147483647-1)
#endif
#ifndef LONG_MAX
#define LONG_MAX	2147483647
#endif
#ifndef ULONG_MAX
#define ULONG_MAX	4294967295U
#endif

#ifndef LLONG_MIN
#define LLONG_MIN	(-9223372036854775807LL-1)
#endif
#ifndef LLONG_MAX
#define LLONG_MAX	9223372036854775807LL
#endif
#ifndef ULLONG_MAX
#define ULLONG_MAX	18446744073709551615ULL
#endif

#ifndef MB_LEN_MAX
#define MB_LEN_MAX	4
#endif

#endif

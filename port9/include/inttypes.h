/*
 * port9/include/inttypes.h -- ISO C99 <inttypes.h> for 9front/kencc.
 *
 * The 64-bit verbs are "lld"/"llu"/"llx" because int64_t is vlong here and
 * that is what /sys/include/libc.h declares for vlong/uvlong.
 * The 8/16-bit verbs are plain "d"/"u"/"x": those arguments are promoted to
 * int by the default argument promotions, and Plan 9's fmt does not need the
 * "h" modifier to print them.
 */
#ifndef _PORT9_INTTYPES_H
#define _PORT9_INTTYPES_H

#include <libc.h>
#include <stdint.h>

#define PRId8		"d"
#define PRIi8		"i"
#define PRIo8		"o"
#define PRIu8		"u"
#define PRIx8		"x"
#define PRIX8		"X"

#define PRId16		"d"
#define PRIi16		"i"
#define PRIo16		"o"
#define PRIu16		"u"
#define PRIx16		"x"
#define PRIX16		"X"

#define PRId32		"d"
#define PRIi32		"i"
#define PRIo32		"o"
#define PRIu32		"u"
#define PRIx32		"x"
#define PRIX32		"X"

#define PRId64		"lld"
#define PRIi64		"lld"
#define PRIo64		"llo"
#define PRIu64		"llu"
#define PRIx64		"llx"
#define PRIX64		"llX"

#define PRIdPTR		"lld"
#define PRIiPTR		"lld"
#define PRIoPTR		"llo"
#define PRIuPTR		"llu"
#define PRIxPTR		"llx"
#define PRIXPTR		"llX"

#define PRIdMAX		"lld"
#define PRIiMAX		"lld"
#define PRIoMAX		"llo"
#define PRIuMAX		"llu"
#define PRIxMAX		"llx"
#define PRIXMAX		"llX"

#endif

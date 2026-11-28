/*
 * port9/include/stddef.h -- ISO C <stddef.h> for 9front/kencc.
 *
 * IMPORTANT: Plan 9 C is ILP32 with 64-bit pointers (cmd/7c/txt.c ewidth[]:
 * SZ_INT=4, SZ_LONG=4, SZ_IND=8, SZ_VLONG=8).  `long' is 32-bit even on
 * arm64, so size_t/ptrdiff_t must NOT be `unsigned long'/`long'.
 * u.h supplies the pointer-sized types: `usize' (unsigned) and vlong (64-bit
 * signed).  Using u.h's usize also keeps our size_t identical to the one in
 * libc.h's prototypes (memset(void*, int, usize) ...).
 */
#ifndef _PORT9_STDDEF_H
#define _PORT9_STDDEF_H

#include <libc.h>

#ifndef _PORT9_SIZE_T
#define _PORT9_SIZE_T
typedef usize size_t;
#endif

#ifndef _PORT9_PTRDIFF_T
#define _PORT9_PTRDIFF_T
typedef vlong ptrdiff_t;
#endif

#ifndef NULL
#define NULL ((void*)0)
#endif

/* <libc.h> already defines offsetof; keep ours compatible. */
#ifndef offsetof
#define offsetof(s, m) (ulong)(&(((s*)0)->m))
#endif

#endif

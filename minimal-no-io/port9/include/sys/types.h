/*
 * port9/include/sys/types.h -- <sys/types.h> for 9front/kencc.
 *
 * mruby.h includes it unconditionally.  Plan 9 has no such header and no
 * ssize_t/off_t; provide the LP64 definitions.
 */
#ifndef _PORT9_SYS_TYPES_H
#define _PORT9_SYS_TYPES_H

#include <libc.h>

#ifndef _PORT9_SIZE_T
#define _PORT9_SIZE_T
typedef usize size_t;
#endif

#ifndef _PORT9_SSIZE_T
#define _PORT9_SSIZE_T
typedef vlong ssize_t;
#endif

#ifndef _PORT9_OFF_T
#define _PORT9_OFF_T
typedef vlong off_t;
#endif

#endif

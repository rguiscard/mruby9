/*
 * port9/include/stdlib.h -- ISO C <stdlib.h> for 9front/kencc.
 *
 * <libc.h> provides malloc/calloc/realloc/free, abort, atexit, getenv,
 * strtod, strtoll, qsort, abs ...  Missing pieces are added here.
 *
 * Plan 9 has exits(char*) and _exits(char*) but no exit(int); compat.c
 * supplies one because mruby's error path calls exit(EXIT_FAILURE).
 */
#ifndef _PORT9_STDLIB_H
#define _PORT9_STDLIB_H

#include <libc.h>

#ifndef EXIT_SUCCESS
#define EXIT_SUCCESS	0
#endif
#ifndef EXIT_FAILURE
#define EXIT_FAILURE	1
#endif
#ifndef RAND_MAX
#define RAND_MAX	0x7fffffff
#endif

extern void exit(int);		/* port9/compat.c */

/*
 * Plan 9 has no alloca, and Bison's parser skeleton hardcodes
 * `#define YYSTACK_USE_ALLOCA 1' (mruby.c:46723), so it calls alloca() as
 * soon as the parse stack grows past YYINITDEPTH.  compat.c supplies one.
 */
extern void *alloca(usize);

#endif

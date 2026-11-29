/*
 * port9/include/string.h -- ISO C <string.h> for 9front/kencc.
 *
 * <libc.h> declares the full mem/str set.  Its prototypes take non-const
 * char* (Plan 9 style); kencc does not compare const qualifiers when
 * checking type compatibility (cc/dcl.c rsametype() only looks at etype and
 * GNORET), so mruby passing `const char *' everywhere is accepted.
 *
 * strndup() is not part of libc; the amalgamation only reaches it through
 * the parser's own `strndup(s,len) -> parser_strndup(p,s,len)' macro, and
 * compat.c provides a fallback definition as insurance.
 *
 * strerror() is also missing from native libc (Plan 9 errors are strings, not
 * numbers) and mruby-errno calls it from mrb_sce_init(); without this
 * prototype kencc assumes `int' and the call to mrb_str_new_cstr() fails with
 *     argument prototype mismatch "INT" for "IND CONST CHAR"
 */
#ifndef _PORT9_STRING_H
#define _PORT9_STRING_H

#include <libc.h>

extern char* strerror(int);

#endif

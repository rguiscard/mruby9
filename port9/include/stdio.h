/*
 * port9/include/stdio.h -- <stdio.h> for 9front/kencc.
 *
 * The real header is /sys/include/stdio.h (libstdio): FILE, stdin/stdout/
 * stderr, printf/fprintf/fputs/putc/fread/fwrite/fopen/fflush/fileno and
 * snprintf/vsnprintf, all ANSI-declared.  It is a separate library,
 * /$objtype/lib/libstdio.a.
 *
 * Note that `#pragma lib "libstdio.a"' in that header is dropped when the
 * compiler runs the external cpp (-p), so the mkfile links libstdio.a and
 * libc.a explicitly.
 *
 * snprintf() here is libstdio's bounded string-stream implementation: it
 * never writes past the buffer and always leaves a NUL, but it truncates
 * Plan 9-style.  mruby's four call sites (presym/irep dump helpers) ignore
 * the return value, so this is fine.
 */
#ifndef _PORT9_STDIO_H
#define _PORT9_STDIO_H

#include <libc.h>
#include "/sys/include/stdio.h"

#endif

/*
 * port9/include/unistd.h -- <unistd.h> for 9front/kencc.
 *
 * mruby.c includes <unistd.h> unconditionally on non-Windows platforms
 * (the printstr/printcstr helpers), but only uses isatty()/fileno() from it.
 * fileno() comes from libstdio; isatty() is supplied by compat.c using the
 * same fd2path()/"/dev/cons" test that libstdio's internal isatty() uses.
 */
#ifndef _PORT9_UNISTD_H
#define _PORT9_UNISTD_H

#include <libc.h>

extern int isatty(int);		/* port9/compat.c */

#endif

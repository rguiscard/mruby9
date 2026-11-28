/*
 * port9/include/ctype.h -- <ctype.h> for 9front/kencc.
 *
 * /sys/include/ctype.h supplies the is*() macros.  It does not declare the
 * toupper()/tolower() functions, which do exist in libc (port/toupper.c) and
 * which mruby's parser calls (mruby.c, tokadd(p, tolower(c))).
 */
#ifndef _PORT9_CTYPE_H
#define _PORT9_CTYPE_H

#include <libc.h>
#include "/sys/include/ctype.h"

extern int toupper(int);
extern int tolower(int);

#endif

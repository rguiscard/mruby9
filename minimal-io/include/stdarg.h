/*
 * port9/include/stdarg.h -- <stdarg.h> for 9front/kencc.
 *
 * Plan 9 provides va_list, va_start, va_arg and va_end through <u.h>
 * (every native libc source such as /sys/src/libc/fmt/dofmt.c uses them
 * after including only <u.h> and <libc.h>).  So there is nothing to add.
 *
 * NOTE: verify on the target box with
 *     grep -n 'va_start\|va_arg\|va_list' /sys/include/u.h
 * If your u.h turns out not to define them, this is the one place to fix.
 */
#ifndef _PORT9_STDARG_H
#define _PORT9_STDARG_H

#include <libc.h>

#endif

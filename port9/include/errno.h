/*
 * port9/include/errno.h -- <errno.h> for 9front/kencc.
 *
 * Plan 9 has no errno; errors travel through errstr().  mruby's readnum.c
 * and readfloat.c check errno == ERANGE after strtoll()/strtod(), and
 * error.c's mrb_sys_fail() reads errno.
 *
 * compat.c defines `int errno;'.  libc never sets it, so overflow in
 * Integer()/Float() parsing is NOT detected: the value saturates or becomes
 * infinity instead of raising RangeError.  Documented behaviour delta.
 * (mruby-io, the only other errno consumer, is not in this gem set.)
 */
#ifndef _PORT9_ERRNO_H
#define _PORT9_ERRNO_H

#include <libc.h>

extern int errno;

#define EPERM		1
#define ENOENT		2
#define EINTR		4
#define EIO		5
#define ENXIO		6
#define E2BIG		7
#define ENOEXEC		8
#define EBADF		9
#define ECHILD		10
#define EAGAIN		11
#define ENOMEM		12
#define EACCES		13
#define EFAULT		14
#define EBUSY		16
#define EEXIST		17
#define EXDEV		18
#define ENODEV		19
#define ENOTDIR		20
#define EISDIR		21
#define EINVAL		22
#define ENFILE		23
#define EMFILE		24
#define ENOSPC		28
#define ESPIPE		29
#define EROFS		30
#define EPIPE		32
#define EDOM		33
#define ERANGE		34

#endif

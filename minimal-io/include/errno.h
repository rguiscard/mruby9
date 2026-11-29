/*
 * port9/include/errno.h -- <errno.h> for 9front/kencc.
 *
 * Plan 9 has no errno; errors travel through errstr().  mruby's
 * error.c:mrb_sys_fail() reads errno, and that is now the only consumer:
 * the amalgamation parses numbers with its own mrb_read_int()/
 * mrb_read_float() (src/readnum.c, src/readfloat.c) and makes no libc
 * strtod()/strtoll() call, so the old "ERANGE is never detected" note no
 * longer applies to anything.
 *
 * compat.c defines `int errno;' and mrb9_seterrno(), which fills it in from
 * the 9front error string (see PORTING.md 7.3).
 *
 * The numbers below are NOT taken from 9front's APE header (which uses
 * EPLAN9 1002, ENOENT 20, ...) and NOT from the generator host.  They are
 * resolved at *compile* time on 9front, because mruby-errno builds its
 * e2c[] table with `#ifdef EPERM' and the macro values come from this file:
 *
 *     static const struct { mrb_sym sym; int eno; } e2c[] = {
 *     #ifdef EPERM
 *       { MRB_SYM(EPERM), EPERM },
 *     ...
 *
 * So this header decides both which Errno::E* classes exist and what
 * Errno::E*::Errno returns.  The values follow Linux/glibc, purely for
 * internal consistency -- nothing outside this build reads them.  Adding a
 * name here is what makes the corresponding Errno class appear.
 */
#ifndef _PORT9_ERRNO_H
#define _PORT9_ERRNO_H

#include <libc.h>

extern int errno;

#define EPERM		1
#define ENOENT		2
#define ESRCH		3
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
#define ENOSYS		38
#define ENOTEMPTY	39
#define ESHUTDOWN	108
#define ETIMEDOUT	110
#define ECONNREFUSED	111

#endif

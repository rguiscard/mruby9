/*
 * port9/include/u.h -- guarded shadow of Plan 9's <u.h>.
 *
 * <u.h> is not in /sys/include; it lives in /$objtype/include, it has no
 * include guard, and it defines the union tag FPdbleword.  It gets pulled in
 * from two places (this directory's libc.h wrapper, and on this 9front build
 * /sys/include/libc.h itself), so an unguarded inclusion surfaces as:
 *
 *     /arm64/include/u.h:59[...] redeclare tag: FPdbleword
 *
 * Shadowing it here gives it the guard it lacks.  The path is per-objtype;
 * the prototype target is arm64, so the arch path is /arm64/include/u.h
 * (confirmed by that very error message).  For another objtype, change the
 * one line below (amd64 -> /amd64/include/u.h).
 */
#ifndef _PORT9_U_H
#define _PORT9_U_H

#include "/arm64/include/u.h"

#endif

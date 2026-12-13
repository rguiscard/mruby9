/*
 * port9/include/fcntl.h -- <fcntl.h> for 9front/kencc.
 *
 * prism's file loader includes <fcntl.h> and calls open(path, O_RDONLY).
 * Plan 9 spells the flags OREAD/OWRITE/ORDWR, and open() takes two arguments
 * (create() is the one that takes a mode), so O_RDONLY maps onto OREAD and
 * the two-argument call works unchanged.
 *
 * O_NONBLOCK and O_CLOEXEC have no 9P equivalent; they are accepted as 0 so
 * code that mentions them still compiles.  O_CREAT/O_TRUNC are not mapped
 * here: prism never opens for writing.
 */
#ifndef _PORT9_FCNTL_H
#define _PORT9_FCNTL_H

#include <libc.h>

#ifndef O_RDONLY
#define O_RDONLY	OREAD
#endif
#ifndef O_WRONLY
#define O_WRONLY	OWRITE
#endif
#ifndef O_RDWR
#define O_RDWR		ORDWR
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK	0
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC	0
#endif

#endif

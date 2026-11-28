/*
 * port9/include/sys/time.h -- <sys/time.h> for 9front/kencc.
 *
 * Only gettimeofday() is needed (mruby-time asks for it to get sub-second
 * resolution); 9front has nsec() instead, so time9.c builds a timeval from
 * it.  There is no gettimeofday, struct timeval or struct timezone in
 * <libc.h>, so nothing here shadows anything.
 */
#ifndef _PORT9_SYS_TIME_H
#define _PORT9_SYS_TIME_H

#include <libc.h>

struct timeval {
	long	tv_sec;
	long	tv_usec;
};

struct timezone {
	int	tz_minuteswest;
	int	tz_dsttime;
};

int	gettimeofday(struct timeval*, void*);

#endif

/*
 * port9/include/time.h -- ISO C / POSIX <time.h> for 9front/kencc.
 *
 * 9front's own time API is Tm-based and lives in <libc.h>:
 *
 *	long	time(long*)
 *	Tm*	localtime(long), gmtime(long)
 *	Tm*	tmtime(Tm*, vlong, Tzone*)
 *	vlong	tmnorm(Tm*), tm2sec(Tm*)
 *	Tzone*	tzload(char*)
 *
 * POSIX code (mruby-time) wants time_t, struct tm, localtime_r/gmtime_r,
 * mktime, timegm, difftime, gettimeofday, clock_gettime.
 *
 * Two things make this cheap:
 *
 *   - Tm.year is *years since 1900* (tmfill() does `tm->year = y - 1900';
 *     the "year A.D." comment in libc.h is wrong), exactly like tm_year,
 *     and Tm.tzoff is seconds east of UTC, exactly like tm_gmtoff.
 *   - tmtime() takes vlong seconds, so localtime_r/gmtime_r do not inherit
 *     the 32-bit limit of localtime(long).
 *
 * The one real limitation: time_t is `long', i.e. 32-bit, because that is
 * what Plan 9's time() returns and what struct timeval will hold.  Time
 * values past 2038 cannot be represented -- see PORTING.md 7.5.
 */
#ifndef _PORT9_TIME_H
#define _PORT9_TIME_H

#include <libc.h>
#include <stddef.h>	/* size_t: libc.h does not define it */

typedef long time_t;

struct tm {
	int	tm_sec;
	int	tm_min;
	int	tm_hour;
	int	tm_mday;
	int	tm_mon;		/* 0-11 */
	int	tm_year;	/* years since 1900 (same convention as Tm.year) */
	int	tm_wday;	/* 0-6, Sunday = 0 */
	int	tm_yday;	/* 0-365 */
	int	tm_isdst;	/* always 0: 9front has no DST flag */
	long	tm_gmtoff;	/* seconds east of UTC (Tm.tzoff) */
	char	*tm_zone;
};

struct timespec {
	long	tv_sec;
	long	tv_nsec;
};

typedef int clockid_t;

/* our own values; nothing outside this build reads them */
#define CLOCK_REALTIME	0
#define CLOCK_MONOTONIC	1

struct tm*	localtime_r(const time_t*, struct tm*);
struct tm*	gmtime_r(const time_t*, struct tm*);
time_t		mktime(struct tm*);
time_t		timegm(struct tm*);
double		difftime(time_t, time_t);
void		tzset(void);
int		clock_gettime(clockid_t, struct timespec*);
int		nanosleep(const struct timespec*, struct timespec*);

/*
 * 9front has no strftime at all (APE has a partial one that lacks %z), and
 * mruby-strftime hands user formats straight through to it, so time9.c
 * implements the standard set.  Returns 0 if the result does not fit.
 */
size_t		strftime(char*, size_t, const char*, const struct tm*);

/*
 * libc.h already declares `Tm* localtime(long)' and `Tm* gmtime(long)',
 * i.e. they take a *value* where POSIX takes a pointer.  Code written for
 * POSIX calls localtime(&t); redirect that to a pointer-taking wrapper.
 * The macros must come after libc.h's prototypes, or those get rewritten
 * too (same pattern as open/fstat in sys/stat.h).
 */
struct tm*	mrb9_localtime(const time_t*);
struct tm*	mrb9_gmtime(const time_t*);
#define localtime(t)	mrb9_localtime(t)
#define gmtime(t)	mrb9_gmtime(t)

#endif

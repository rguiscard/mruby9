/*
 * port9/time9.c -- POSIX time layer and Kernel#sleep, on top of 9front's
 * Tm-based time API.
 *
 * 9front gives us Tm, tmtime(Tm*, vlong, Tzone*), tmnorm(Tm*), tm2sec(Tm*),
 * tzload(char*) and nsec().  POSIX code wants time_t, struct tm,
 * localtime_r/gmtime_r, mktime, timegm, difftime, gettimeofday and
 * clock_gettime.  See port9/include/time.h for why the struct conversion is
 * nearly a memcpy.
 *
 * Kernel#sleep is here rather than in the mruby-sleep gem because of a unit
 * trap: 9front's sleep(n) sleeps n *milliseconds* (9/port/sysproc.c:714 ->
 * tsleep(..., ms)), while Ruby's sleep takes seconds.  The gem passes its
 * argument straight through, so sleep(1) would return after 1 ms.  Doing the
 * conversion here keeps it explicit and testable.
 */
#include <u.h>
#include <libc.h>
#include <time.h>
#include <sys/time.h>
#include "mruby.h"
#include "port9.h"

/* ------------------------------------------------------- Tm <-> struct tm */

static void
tm2stm(Tm *tm, struct tm *stm)
{
	stm->tm_sec = tm->sec;
	stm->tm_min = tm->min;
	stm->tm_hour = tm->hour;
	stm->tm_mday = tm->mday;
	stm->tm_mon = tm->mon;
	stm->tm_year = tm->year;	/* both are years since 1900 */
	stm->tm_wday = tm->wday;
	stm->tm_yday = tm->yday;
	stm->tm_isdst = 0;		/* 9front has no DST flag */
	stm->tm_gmtoff = tm->tzoff;
	stm->tm_zone = tm->zone;
}

static void
stm2tm(struct tm *stm, Tm *tm)
{
	memset(tm, 0, sizeof *tm);
	tm->sec = stm->tm_sec;
	tm->min = stm->tm_min;
	tm->hour = stm->tm_hour;
	tm->mday = stm->tm_mday;
	tm->mon = stm->tm_mon;
	tm->year = stm->tm_year;
	tm->wday = stm->tm_wday;
	tm->yday = stm->tm_yday;
	tm->tzoff = stm->tm_gmtoff;
}

/* ------------------------------------------------------------ POSIX entry */

struct tm*
localtime_r(const time_t *t, struct tm *out)
{
	Tm tm;

	tmtime(&tm, *t, tzload("local"));
	tm2stm(&tm, out);
	return out;
}

struct tm*
gmtime_r(const time_t *t, struct tm *out)
{
	Tm tm;

	tmtime(&tm, *t, NULL);
	tm2stm(&tm, out);
	return out;
}

/* libc's localtime(long)/gmtime(long) return a static Tm; these do the same
 * for the pointer-taking POSIX shape (see include/time.h). */
struct tm*
mrb9_localtime(const time_t *t)
{
	static struct tm stm;

	return localtime_r(t, &stm);
}

struct tm*
mrb9_gmtime(const time_t *t)
{
	static struct tm stm;

	return gmtime_r(t, &stm);
}

/*
 * mktime: interpret the fields in the local zone.  tmnorm() converts a Tm to
 * seconds assuming its tzoff, so do it in two passes: first as if UTC, then
 * ask the local zone what the offset was at that instant and correct.
 * A caller that set tm_gmtoff explicitly keeps its own offset.
 */
time_t
mktime(struct tm *stm)
{
	Tm tm, probe;
	vlong abs;

	stm2tm(stm, &tm);
	tm.nsec = 0;
	tm.tz = NULL;
	tm.tzoff = 0;
	abs = tmnorm(&tm);
	if(stm->tm_gmtoff == 0){
		tmtime(&probe, abs, tzload("local"));
		abs -= probe.tzoff;
	}
	return abs;
}

time_t
timegm(struct tm *stm)
{
	Tm tm;

	stm2tm(stm, &tm);
	tm.nsec = 0;
	tm.tz = NULL;
	tm.tzoff = 0;
	return tmnorm(&tm);
}

double
difftime(time_t t1, time_t t0)
{
	return (double)t1 - (double)t0;
}

void
tzset(void)
{
	/* 9front reads the zone on every tzload("local"); nothing to do */
}

int
gettimeofday(struct timeval *tv, void *tz)
{
	vlong ns;

	USED(tz);
	ns = nsec();
	tv->tv_sec = ns / 1000000000;
	tv->tv_usec = (ns % 1000000000) / 1000;
	return 0;
}

/*
 * Both clocks come from nsec() for now: CLOCK_MONOTONIC would need cycles()
 * and a conversion, and nothing in the gem set asks for it yet.
 */
int
clock_gettime(clockid_t clk, struct timespec *ts)
{
	vlong ns;

	USED(clk);
	ns = nsec();
	ts->tv_sec = ns / 1000000000;
	ts->tv_nsec = ns % 1000000000;
	return 0;
}

int
nanosleep(const struct timespec *req, struct timespec *rem)
{
	USED(rem);
	sleep(req->tv_sec * 1000 + req->tv_nsec / 1000000);
	return 0;
}

/* ------------------------------------------------------------ Kernel#sleep */

static mrb_value
kernel_sleep(mrb_state *mrb, mrb_value self)
{
	mrb_value arg;
	mrb_float sec;
	vlong ms;

	mrb_get_args(mrb, "o", &arg);
	sec = mrb_as_float(mrb, arg);
	if(sec < 0)
		mrb_raise(mrb, E_ARGUMENT_ERROR, "time interval must not be negative");
	ms = (vlong)(sec * 1000.0);
	sleep(ms);			/* 9front: milliseconds, not seconds */
	return mrb_fixnum_value((mrb_int)sec);
}

void
mrb9_time_init(mrb_state *mrb)
{
	mrb_define_method(mrb, mrb->kernel_module, "sleep", kernel_sleep,
		MRB_ARGS_REQ(1));
}

/* --------------------------------------------------------------- strftime */

/*
 * POSIX strftime.  9front's APE has one (ape/lib/ap/gen/strftime.c) but it
 * lacks %z, %e, %D, %F, %R, %T, %u, %V, %g, %G and the -/_/0 flags, and
 * hardcodes EST/EDT for %Z.  mruby needs %z for Time#to_s, and the
 * mruby-strftime gem hands *user* formats straight through to this function,
 * so the standard set plus the common GNU flags is worth having.
 *
 * Locale modifiers (%E, %O) and the ^/# extensions are ignored rather than
 * rejected: the output stays C-locale.
 */
static char *wdshort[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static char *wdlong[] = {"Sunday", "Monday", "Tuesday", "Wednesday",
	"Thursday", "Friday", "Saturday"};
static char *moshort[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
	"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static char *molong[] = {"January", "February", "March", "April", "May", "June",
	"July", "August", "September", "October", "November", "December"};

struct sbuf {
	char	*p;
	char	*end;
	int	over;
};

static void
sb_put(struct sbuf *b, char *s, int n)
{
	if(b->over)
		return;
	if(b->end - b->p < n){
		b->over = 1;
		return;
	}
	memmove(b->p, s, n);
	b->p += n;
}

static void
sb_str(struct sbuf *b, char *s)
{
	sb_put(b, s, strlen(s));
}

static void
sb_num(struct sbuf *b, vlong v, int width, int pad)
{
	char digits[24];
	char out[40];
	int nd, n, i;
	vlong a;

	nd = 0;
	a = v < 0 ? -v : v;
	do {
		digits[nd++] = '0' + a % 10;
		a /= 10;
	} while(a > 0);
	n = 0;
	if(v < 0)
		out[n++] = '-';
	for(i = nd + (v < 0); i < width; i++)
		out[n++] = pad;
	for(i = nd - 1; i >= 0; i--)
		out[n++] = digits[i];
	sb_put(b, out, n);
}

/* width 0 with nopad means "no padding at all" */
static void
sb_numf(struct sbuf *b, vlong v, int width, int nopad, int padc, int defpad)
{
	sb_num(b, v, nopad ? 0 : width, padc ? padc : defpad);
}

static int
idx(int v, int n)
{
	return ((v % n) + n) % n;
}

static int
leapyear(int y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* ISO 8601 week number, and the week-based year in *iy */
static int
isoweek(struct tm *tm, int *iy)
{
	int y, yday, wdmon, jan1sun, jan1mon, week, weeks, prevjan1mon, leap;

	y = tm->tm_year + 1900;
	yday = tm->tm_yday;
	wdmon = (idx(tm->tm_wday, 7) + 6) % 7;			/* Monday = 0 */
	jan1sun = ((idx(tm->tm_wday, 7) - yday) % 7 + 7) % 7;	/* Sunday = 0 */
	jan1mon = (jan1sun + 6) % 7;

	leap = leapyear(y);
	weeks = (jan1mon == 3 || (leap && jan1mon == 2)) ? 53 : 52;
	week = (yday - wdmon + 10) / 7;
	if(week < 1){
		y--;
		leap = leapyear(y);
		prevjan1mon = ((jan1mon - (leap ? 366 : 365)) % 7 + 7) % 7;
		weeks = (prevjan1mon == 3 || (leap && prevjan1mon == 2)) ? 53 : 52;
		week = weeks;
	}
	else if(week > weeks){
		y++;
		week = 1;
	}
	*iy = y;
	return week;
}

static void
sb_rec(struct sbuf *b, char *fmt, struct tm *tm)
{
	char tmp[128];
	size_t n;

	n = strftime(tmp, sizeof tmp, fmt, tm);
	if(n == 0){
		b->over = 1;
		return;
	}
	sb_put(b, tmp, n);
}

size_t
strftime(char *s, size_t maxsize, const char *format, const struct tm *tm0)
{
	struct sbuf b;
	struct tm *tm;
	char *f, tzbuf[16];
	int nopad, padc, v, iy, i;
	vlong vv;

	if(maxsize == 0)
		return 0;
	tm = (struct tm*)tm0;
	b.p = s;
	b.end = s + maxsize - 1;		/* leave room for the NUL */
	b.over = 0;

	for(f = (char*)format; *f != 0; f++){
		if(*f != '%'){
			sb_put(&b, f, 1);
			continue;
		}
		f++;
		nopad = 0;
		padc = 0;
		for(;; f++){
			if(*f == '-')
				nopad = 1;
			else if(*f == '_')
				padc = ' ';
			else if(*f == '0')
				padc = '0';
			else if(*f == 'E' || *f == 'O' || *f == '^' || *f == '#')
				;	/* locale/extension modifiers: ignore */
			else
				break;
		}
		switch(*f){
		case 'a': sb_str(&b, wdshort[idx(tm->tm_wday, 7)]); break;
		case 'A': sb_str(&b, wdlong[idx(tm->tm_wday, 7)]); break;
		case 'b':
		case 'h': sb_str(&b, moshort[idx(tm->tm_mon, 12)]); break;
		case 'B': sb_str(&b, molong[idx(tm->tm_mon, 12)]); break;
		case 'c': sb_rec(&b, "%a %b %e %H:%M:%S %Y", tm); break;
		case 'C': sb_numf(&b, (tm->tm_year + 1900) / 100, 2, nopad, padc, '0'); break;
		case 'd': sb_numf(&b, tm->tm_mday, 2, nopad, padc, '0'); break;
		case 'D': sb_rec(&b, "%m/%d/%y", tm); break;
		case 'e': sb_numf(&b, tm->tm_mday, 2, nopad, padc, ' '); break;
		case 'F': sb_rec(&b, "%Y-%m-%d", tm); break;
		case 'g':
			isoweek(tm, &iy);
			sb_numf(&b, iy % 100, 2, nopad, padc, '0');
			break;
		case 'G':
			isoweek(tm, &iy);
			sb_numf(&b, iy, 4, nopad, padc, '0');
			break;
		case 'H': sb_numf(&b, tm->tm_hour, 2, nopad, padc, '0'); break;
		case 'I':
			v = tm->tm_hour % 12;
			if(v == 0)
				v = 12;
			sb_numf(&b, v, 2, nopad, padc, '0');
			break;
		case 'j': sb_numf(&b, tm->tm_yday + 1, 3, nopad, padc, '0'); break;
		case 'm': sb_numf(&b, tm->tm_mon + 1, 2, nopad, padc, '0'); break;
		case 'M': sb_numf(&b, tm->tm_min, 2, nopad, padc, '0'); break;
		case 'n': sb_put(&b, "\n", 1); break;
		case 'p': sb_str(&b, tm->tm_hour < 12 ? "AM" : "PM"); break;
		case 'r': sb_rec(&b, "%I:%M:%S %p", tm); break;
		case 'R': sb_rec(&b, "%H:%M", tm); break;
		case 's': sb_numf(&b, timegm(tm), 1, 1, 0, '0'); break;
		case 'S': sb_numf(&b, tm->tm_sec, 2, nopad, padc, '0'); break;
		case 't': sb_put(&b, "\t", 1); break;
		case 'T': sb_rec(&b, "%H:%M:%S", tm); break;
		case 'u':
			v = idx(tm->tm_wday, 7);
			sb_numf(&b, v == 0 ? 7 : v, 1, 1, 0, '0');
			break;
		case 'U':
			sb_numf(&b, (tm->tm_yday + 7 - idx(tm->tm_wday, 7)) / 7, 2, nopad, padc, '0');
			break;
		case 'V': sb_numf(&b, isoweek(tm, &iy), 2, nopad, padc, '0'); break;
		case 'w': sb_numf(&b, idx(tm->tm_wday, 7), 1, 1, 0, '0'); break;
		case 'W':
			sb_numf(&b, (tm->tm_yday + 7 - ((idx(tm->tm_wday, 7) + 6) % 7)) / 7,
				2, nopad, padc, '0');
			break;
		case 'x': sb_rec(&b, "%m/%d/%y", tm); break;
		case 'X': sb_rec(&b, "%H:%M:%S", tm); break;
		case 'y':
			v = (tm->tm_year + 1900) % 100;
			if(v < 0)
				v += 100;
			sb_numf(&b, v, 2, nopad, padc, '0');
			break;
		case 'Y': sb_numf(&b, tm->tm_year + 1900, 4, nopad, padc, '0'); break;
		case 'z':
			vv = tm->tm_gmtoff;
			i = 0;
			if(vv < 0){
				tzbuf[i++] = '-';
				vv = -vv;
			}
			else
				tzbuf[i++] = '+';
			tzbuf[i++] = '0' + (vv / 3600) / 10;
			tzbuf[i++] = '0' + (vv / 3600) % 10;
			tzbuf[i++] = '0' + ((vv % 3600) / 60) / 10;
			tzbuf[i++] = '0' + ((vv % 3600) / 60) % 10;
			tzbuf[i] = 0;
			sb_str(&b, tzbuf);
			break;
		case 'Z':
			if(tm->tm_zone != NULL && tm->tm_zone[0] != 0)
				sb_str(&b, tm->tm_zone);
			break;
		case '%': sb_put(&b, "%", 1); break;
		case 0:
			f--;
			break;
		default:
			sb_put(&b, f, 1);
			break;
		}
	}
	if(b.over)
		return 0;
	*b.p = 0;
	return b.p - s;
}

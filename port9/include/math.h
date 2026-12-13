/*
 * port9/include/math.h -- <math.h> for 9front/kencc.
 *
 * Plan 9's libc carries a C89-era libm (libc/port/{sin,asin,atan,atan2,exp,
 * log,pow,sqrt,floor,fabs,fmod,frexp,hypot,sinh,tanh}.c) plus the NaN/Inf
 * primitives in libc/port/nan.c.  The C99 names mruby expects are mapped
 * onto those primitives here, and the genuinely missing functions are
 * implemented in port9/math9.c.
 *
 * This header is self-contained (it does not chain to a system math.h)
 * because 9front does not ship a native /sys/include/math.h: the only
 * <math.h> in the tree is the APE one, which must not leak in here.
 */
#ifndef _PORT9_MATH_H
#define _PORT9_MATH_H

#include <libc.h>

/* ---- C89 set: provided by libc ---- */
extern double acos(double);
extern double asin(double);
extern double atan(double);
extern double atan2(double, double);
extern double ceil(double);
extern double cos(double);
extern double cosh(double);
extern double exp(double);
extern double fabs(double);
extern double floor(double);
extern double fmod(double, double);
extern double frexp(double, int*);
extern double hypot(double, double);	/* overridden by math9.c: libc's is not correctly rounded */
extern double ldexp(double, int);
extern double log(double);
extern double log10(double);
extern double modf(double, double*);
extern double pow(double, double);
extern double sin(double);
extern double sinh(double);
extern double sqrt(double);
extern double tan(double);
extern double tanh(double);

/* ---- Plan 9 IEEE primitives (libc/port/nan.c) ---- */
extern double NaN(void);
extern double Inf(int);
extern int isNaN(double);
extern int isInf(double, int);

/* ---- C99 names mruby uses, mapped onto the Plan 9 primitives ---- */
#ifndef isnan
#define isnan(x)	isNaN(x)
#endif
#ifndef isinf
#define isinf(x)	isInf((x), 0)
#endif
/* mruby.h only defines isfinite for old MSVC (mruby.h:642) */
#ifndef isfinite
#define isfinite(x)	(!isinf(x) && !isnan(x))
#endif
#ifndef INFINITY
#define INFINITY	Inf(1)
#endif
#ifndef NAN
#define NAN		NaN()
#endif
#ifndef HUGE_VAL
#define HUGE_VAL	Inf(1)
#endif

/*
 * signbit() is a function rather than a macro so that it evaluates its
 * argument once; kencc has no compound literals, hence no FPdbleword trick.
 * Correct for all finite values and for infinities; returns 0 for NaN
 * (mruby tests isinf/isnan before looking at the sign).
 */
static inline int
signbit(double d)
{
	return d < 0.0 || (d == 0.0 && 1.0/d < 0.0);
}

/* ---- C99 additions: port9/math9.c ---- */
extern double acosh(double);
extern double asinh(double);
extern double atanh(double);
extern double cbrt(double);
extern double copysign(double, double);
extern double erf(double);
extern double erfc(double);
extern double expm1(double);
extern double fmax(double, double);
extern double fmin(double, double);
extern double log1p(double);
extern double log2(double);
extern double round(double);
extern double trunc(double);

#endif

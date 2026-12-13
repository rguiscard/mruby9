/*
 * port9/math9.c -- C99 math functions missing from 9front's libc.
 *
 * Plan 9's libm is the C89 set plus NaN()/Inf()/isNaN()/isInf(); these are
 * the C99 functions mruby's core numeric code and mruby-math gem reference
 * but that libc does not export:
 *
 *     asinh acosh atanh cbrt copysign erf erfc expm1 fmax fmin log1p log2
 *     round trunc
 *
 * Two C89 functions that libc does export are overridden here because the
 * 9front versions are not correctly rounded for common inputs: hypot(3,4)
 * comes out as 5.000000000000001 instead of 5.0, and pow(x, 1/3) makes
 * cbrt(27) come out as 3.0000000000000004.  See cbrt()/hypot() below.
 *
 * Accuracy: log2/log1p/expm1 are double-precision for the ranges that
 * matter; erf uses Abramowitz & Stegun 7.1.26 (|error| < 1.5e-7) and erfc
 * is 1-erf, so erfc loses precision for large positive x.  Good enough for
 * a prototype; replace with fdlibm if the Math tests demand it.
 */
#include <u.h>
#include <libc.h>
#include <math.h>

#define LN2	0.693147180559945309417232121458176568

double
log2(double x)
{
	int e;
	double m;

	if(x <= 0.0)
		return log(x)/LN2;	/* -Inf, or NaN for x < 0 */
	m = frexp(x, &e);		/* x = m * 2^e, 0.5 <= m < 1 */
	if(m == 0.5)
		return (double)(e - 1);
	return (double)(e - 1) + log(2.0*m)/LN2;
}

/*
 * cbrt: pow(x, 1/3) is off by up to an ulp because 1/3 is not representable,
 * so perfect cubes come out wrong: cbrt(27) is 3.0000000000000004.  One
 * Newton step on r^3 - a = 0 puts it back on the correctly rounded value:
 *
 *	r -= (r*r*r - a) / (3*r*r)
 *
 * For a == 0 the step would divide by zero, and Inf/NaN must pass through
 * with their sign, so those are handled first.
 */
double
cbrt(double x)
{
	double a, r;

	a = fabs(x);
	if(isInf(a, 1) || isNaN(a) || a == 0.0)
		return x;
	r = pow(a, 1.0/3.0);
	r -= (r*r*r - a)/(3.0*r*r);
	return signbit(x) ? -r : r;
}

/*
 * hypot: libc's Moler-Morrison iteration converges to within an ulp but is
 * not correctly rounded: hypot(3,4) is 5.000000000000001, not 5.0, which
 * also shows up as Complex(3,4).abs.  The scaled form below is exact for
 * the common small cases and overflows only when the true result does:
 *
 *	hypot(x,y) = a*sqrt(1 + (b/a)^2),  a = max(|x|,|y|)
 *
 * This definition overrides libc.a's member: 9front builds one function per
 * file (libc/port/hypot.c), and the port objects are linked before the
 * archives, so the archive member is never pulled.
 */
double
hypot(double x, double y)
{
	double a, b, t;

	a = fabs(x);
	b = fabs(y);
	if(a < b) {
		t = a;
		a = b;
		b = t;
	}
	if(isInf(a, 1) || isInf(b, 1))
		return Inf(1);
	if(isNaN(a) || isNaN(b))
		return NaN();
	if(a == 0.0)
		return 0.0;
	t = b/a;
	return a*sqrt(1.0 + t*t);
}

double
copysign(double x, double y)
{
	double a;

	a = signbit(x) ? -x : x;
	return signbit(y) ? -a : a;
}

double
trunc(double x)
{
	return x < 0.0 ? ceil(x) : floor(x);
}

double
round(double x)
{
	if(x < 0.0)
		return -floor(-x + 0.5);
	return floor(x + 0.5);
}

double
fmax(double x, double y)
{
	if(isnan(x))
		return y;
	if(isnan(y))
		return x;
	return x > y ? x : y;
}

double
fmin(double x, double y)
{
	if(isnan(x))
		return y;
	if(isnan(y))
		return x;
	return x < y ? x : y;
}

double
log1p(double x)
{
	double t, s;
	int n;

	if(fabs(x) > 0.25)
		return log(1.0 + x);
	/* log(1+x) = x - x^2/2 + x^3/3 - x^4/4 + ... */
	s = 0.0;
	t = x;
	for(n = 1; n <= 60; n++) {
		if(n & 1)
			s += t/n;
		else
			s -= t/n;
		t *= x;
		if(fabs(t) < 1e-18)
			break;
	}
	return s;
}

double
expm1(double x)
{
	double t, s;
	int n;

	if(fabs(x) > 0.25)
		return exp(x) - 1.0;
	/* exp(x)-1 = x + x^2/2! + x^3/3! + ... */
	s = x;
	t = x;
	for(n = 2; n <= 30; n++) {
		t *= x/n;
		s += t;
		if(fabs(t) < 1e-18)
			break;
	}
	return s;
}

/*
 * erf: Maclaurin series for |x| <= 1 (exact 0 at 0, and more accurate than
 * the rational approximation near the origin), Abramowitz & Stegun 7.1.26
 * for the tail (|error| < 1.5e-7).  erfc below is 1-erf, so it loses
 * precision for large positive x -- see PORTING.md.
 */
double
erf(double x)
{
	double a, t, s, x2;
	int n;

	a = fabs(x);
	if(a > 1.0) {
		t = 1.0/(1.0 + 0.3275911*a);
		s = t*(0.254829592 + t*(-0.284496736 +
		    t*(1.421413741 + t*(-1.453152027 + t*1.061405429))));
		s = 1.0 - s*exp(-a*a);
		return signbit(x) ? -s : s;
	}
	/* erf(x) = 2/sqrt(pi) * sum (-1)^n x^(2n+1) / (n! (2n+1)) */
	x2 = x*x;
	t = x;
	s = x;
	for(n = 0; n < 40; n++) {
		t *= -x2*(2*n + 1)/((n + 1.0)*(2*n + 3.0));
		s += t;
		if(fabs(t) < 1e-17)
			break;
	}
	return s*1.12837916709551257390;
}

double
erfc(double x)
{
	return 1.0 - erf(x);
}

/*
 * Inverse hyperbolics.  mruby.c carries fallbacks for these too, but they
 * sit inside `#if defined _MSC_VER && _MSC_VER <= 1700', so kencc needs them
 * here.  Same formulas as mruby's, using this port's signbit()/log1p().
 */
double
asinh(double x)
{
	double xa, ya;

	xa = fabs(x);
	if(xa > 3.16227E+18)
		ya = log(xa) + LN2;	/* avoid xa*xa overflow */
	else
		ya = log(xa + sqrt(xa*xa + 1.0));
	return signbit(x) ? -ya : ya;
}

double
acosh(double x)
{
	if(x > 3.16227E+18)
		return log(x) + LN2;
	return log(x + sqrt(x*x - 1.0));
}

double
atanh(double x)
{
	double x2;

	if(fabs(x) < 1E-2) {
		/* 1+x and 1-x lose precision for small x: use the series */
		x2 = x*x;
		return x*(1.0 + x2*(1.0/3.0 + x2*(1.0/5.0 + x2*(1.0/7.0))));
	}
	return 0.5*(log1p(x) - log1p(-x));
}

/*
 * port9/include/locale.h -- <locale.h> for 9front/kencc.
 *
 * 9front has no locales.  prism reads exactly one member of struct lconv,
 * decimal_point, when it normalises a float literal, so the implementation
 * in compat.c returns a fixed "." and the rest of the struct stays NULL.
 */
#ifndef _PORT9_LOCALE_H
#define _PORT9_LOCALE_H

#include <libc.h>

struct lconv {
	char *decimal_point;
	char *thousands_sep;
	char *grouping;
	char *int_curr_symbol;
	char *currency_symbol;
	char *mon_decimal_point;
	char *mon_thousands_sep;
	char *mon_grouping;
	char *positive_sign;
	char *negative_sign;
	char int_frac_digits;
	char frac_digits;
	char p_cs_precedes;
	char p_sep_by_space;
	char n_cs_precedes;
	char n_sep_by_space;
	char p_sign_posn;
	char n_sign_posn;
};

extern struct lconv *localeconv(void);	/* port9/compat.c */

#endif

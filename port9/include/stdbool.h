/*
 * port9/include/stdbool.h -- ISO C99 <stdbool.h> for 9front/kencc.
 *
 * kencc has no _Bool, so bool is an int here.  mruby.h decides mrb_bool
 * before it includes this header (mrb_bool stays uint8_t), and prism's bool
 * fields live entirely inside the compiler section, so the wider type is
 * harmless.
 *
 * Consequence: bool does not normalise to 0/1 -- `bool b = 2;' keeps 2.
 * prism only uses bool in tests and as a return value, so that is safe here.
 */
#ifndef _PORT9_STDBOOL_H
#define _PORT9_STDBOOL_H

#ifndef bool
#define bool int
#endif
#ifndef true
#define true 1
#endif
#ifndef false
#define false 0
#endif
#ifndef __bool_true_false_are_defined
#define __bool_true_false_are_defined 1
#endif

#endif

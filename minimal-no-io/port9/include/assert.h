/*
 * port9/include/assert.h -- <assert.h> for 9front/kencc.
 *
 * <libc.h> supplies `assert(x)' (expanding to _assert("x"), which prints
 * and aborts).  mruby only includes <assert.h> for user code: with MRB_DEBUG
 * off, mrb_assert() compiles away, so this is not on the hot path.
 */
#ifndef _PORT9_ASSERT_H
#define _PORT9_ASSERT_H

#include <libc.h>

#endif

/*
 * port9/include/libc.h -- guarded wrapper around Plan 9's <libc.h>.
 *
 * Three problems this solves:
 *
 *  1. <libc.h> has no include guard, while mruby.h pulls in a dozen headers
 *     that each need it, so repeated inclusion must be harmless.
 *
 *  2. <libc.h> uses usize, uintptr, Rune, Tm, jmp_buf and va_list, all of
 *     which come from <u.h>.  Whether /sys/include/libc.h includes <u.h>
 *     itself varies between builds; including it here first is correct
 *     either way, because our include/u.h shadow is guarded (the real u.h
 *     is not, and a second inclusion reports
 *     "redeclare tag: FPdbleword").
 *
 *  3. Two Plan 9/mruby name clashes are neutralised below: the `nil' macro
 *     and mruby.h's portable static_assert.
 */
#ifndef _PORT9_LIBC_H
#define _PORT9_LIBC_H

#include <u.h>
#include "/sys/include/libc.h"

/*
 * Plan 9's <u.h> defines nil as ((void*)0).  mruby also uses `nil' as a
 * plain C identifier, e.g.
 *
 *     mrb_value nil = mrb_nil_value();          (mruby.c, ary_fill_with_nil)
 *     NEW_NODE(nil, NODE_NIL)                   (mruby.c, parser)
 *
 * which the macro turns into a cast expression and a syntax error
 * ("syntax error, last name: void").  Nothing in libc.h/stdio.h/ctype.h
 * uses the macro, so dropping it is safe.
 */
#ifdef nil
#undef nil
#endif

/*
 * mruby.h's portable static_assert expands to
 *
 *     struct _mrb_static_assert_NN { char x[(exp) ? 1 : -1]; }
 *
 * kencc does not constant-fold the `?:' inside an array size, so the 12
 * uses in this build (mruby.c:8991, 14957, 30971, ...) fail with
 * "array size must be a positive constant".  mruby.h guards its dispatcher
 * with `#ifndef mrb_static_assert', so defining it here makes mruby.h skip
 * its own.  A block-scope extern declaration is valid both at file scope
 * and inside a function body.
 *
 * CONSEQUENCE: the layout invariants those asserts check (RVALUE size,
 * RHash/RArray/RObject iv offsets, catch-handler size) are NOT verified.
 * See port9/README.md -- verify them separately.
 */
#ifndef mrb_static_assert
#define mrb_static_assert(...) extern int _mrb_static_assert_noop
#endif

/*
 * prism's PM_STATIC_ASSERT is
 *
 *	#if defined(_Static_assert)
 *	  _Static_assert(cond, msg)
 *	#else
 *	  typedef char ...[ (cond) ? 1 : -1 ]
 *
 * and kencc cannot fold the `?:' in an array size either (same problem as
 * mrb_static_assert above).  Defining the keyword as a no-op makes the first
 * branch win, which is valid at file scope and inside a function body.
 */
#ifndef _Static_assert
#define _Static_assert(...) extern int _mrb_static_assert_noop
#endif

/*
 * __has_builtin is a GCC/clang extension.  9front's cpp does not know it and
 * would report a syntax error in #if, so answer 0.  4.1.1's bigint has two
 * unguarded `#if defined(__GNUC__) || __has_builtin(...)' tests.
 */
#ifndef __has_builtin
#define __has_builtin(x) 0
#endif

#endif

/*
 * port9/include/setjmp.h -- <setjmp.h> for 9front/kencc.
 *
 * Plan 9 keeps jmp_buf/setjmp()/longjmp() in <libc.h> (the buffer type
 * itself comes from <u.h>), and the per-architecture implementation is in
 * /sys/src/libc/$objtype/setjmp.s.  mruby's MRB_TRY/MRB_CATCH map straight
 * onto them: mruby.h picks the plain setjmp()/longjmp() pair because
 * neither __APPLE__ nor __MINGW64__ is defined here.
 */
#ifndef _PORT9_SETJMP_H
#define _PORT9_SETJMP_H

#include <libc.h>

#endif

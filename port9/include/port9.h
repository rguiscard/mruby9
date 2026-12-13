/*
 * port9/include/port9.h -- the port layer's own API.
 *
 * Included by port9/*.c and by the host programs (hello.c, selftest.c).
 * mruby.c never sees this header: it is not part of mruby, it is what the
 * port adds around it.
 */
#ifndef _PORT9_H
#define _PORT9_H

#include <u.h>
#include <libc.h>
#include "mruby.h"

/*
 * errno emulation (compat.c).
 *
 * Plan 9 has no errno: a failed syscall leaves a string in errstr().  mruby's
 * mrb_sys_fail() wants a number, so the port keeps a string->number table and
 * fills it in from mruby-errno at startup:
 *
 *	mrb9_errno_init(mrb);		once, after mrb_open()
 *	if(open(...) < 0)
 *		mrb9_seterrno();	right after the failed call
 *	mrb9_errmsg()			the 9front string, for messages
 *
 * If mruby-errno is not linked, the table stays empty, mrb9_seterrno() leaves
 * errno at 0, and mrb9_errmsg() still works.
 */
void	mrb9_errno_init(mrb_state *mrb);
void	mrb9_seterrno(void);
void	mrb9_sys_fail(mrb_state *mrb, const char *what);
char*	mrb9_errmsg(void);

/*
 * IO/File layer (io9.c).  Call after mrb9_errno_init(), since its error paths
 * go through mrb_sys_fail().  Defines IO, File, IOError/EOFError, $stdout,
 * $stderr and Kernel#puts/print/p.
 */
void	mrb9_io_init(mrb_state *mrb);

/*
 * Dir layer (dir9.c).  mruby 4.1.1 no longer ships mruby-dir, so this
 * supplies Dir over 9front's open/dirread/dirstat/create/remove/getwd/chdir.
 * Call after mrb9_io_init() so that a read on a closed directory raises
 * IOError; without it, RuntimeError is used instead.
 */
void	mrb9_dir_init(mrb_state *mrb);

/*
 * POSIX time layer + Kernel#sleep (time9.c).  Provides time_t, struct tm,
 * localtime_r/gmtime_r, mktime, timegm, difftime, gettimeofday,
 * clock_gettime and nanosleep on top of 9front's Tm API, and defines
 * Kernel#sleep with the millisecond conversion 9front needs.  Independent of
 * the IO layer; call after mrb_open().
 */
void	mrb9_time_init(mrb_state *mrb);

/*
 * JSON layer (json9.c).  Defines JSON.parse and JSON::ParserError on top of
 * 9front's libjson.  parse returns Hash, Array, String, Integer, Float, true,
 * false or nil.  Call after mrb_open(); it has no dependency on the other
 * port layers.
 */
void	mrb9_json_init(mrb_state *mrb);

#endif

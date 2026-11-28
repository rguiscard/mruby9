/*
 * port9/compat.c -- small libc gaps for the mruby 9front port.
 *
 *   errno   Plan 9 has none; mruby's readint/readfloat/sys_fail reference it.
 *   exit()  Plan 9 has exits()/_exits(), not exit(int).
 *   isatty  libstdio has a static one; mruby calls it from mrb_p()/
 *           mrb_show_version().
 *   strndup insurance for a call site outside the parser's macro scope.
 */
#include <u.h>
#include <libc.h>
#include <errno.h>
#include <unistd.h>
#include "mruby.h"

/*
 * Never written by libc.  Consequence: the ERANGE checks in mruby's
 * Integer()/Float() parsing never fire, so overflow saturates or becomes
 * infinity instead of raising RangeError.  See port9/include/errno.h.
 */
int errno;

void
exit(int status)
{
	if(status == 0)
		exits(0);
	exits("exit");
}

int
isatty(int fd)
{
	char buf[64];

	if(fd2path(fd, buf, sizeof buf) != 0)
		return 0;
	return strlen(buf) >= 9 && strcmp(buf+strlen(buf)-9, "/dev/cons") == 0;
}

char*
strndup(char *s, ulong n)
{
	char *d;
	ulong l;

	for(l = 0; l < n && s[l] != 0; l++)
		;
	d = malloc(l+1);
	if(d == 0)
		return 0;
	memmove(d, s, l);
	d[l] = 0;
	return d;
}

/*
 * Bison's skeleton hardcodes `#define YYSTACK_USE_ALLOCA 1' (mruby.c:46723)
 * and then, with no __GNUC__/__BUILTIN_VA_ARG_INCR/_AIX/_MSC_VER, expands
 * YYSTACK_ALLOC to plain alloca() (mruby.c:50268).  Plan 9 has no alloca and
 * kencc has no __builtin_alloca, so supply one.
 *
 * The initial parser stack is a local array (YYINITDEPTH entries), so this is
 * only reached by inputs that grow the stack.  We cannot reach Bison's
 * YYMALLOC/YYFREE path: the `#define YYSTACK_ALLOC alloca' is unconditional
 * and would override any -D, and in that path YYSTACK_FREE is a no-op, so
 * each grown stack leaks a few hundred bytes per large parse.  The clean fix
 * is regenerating the amalgam with YYSTACK_USE_ALLOCA 0; until then this is
 * safe, just not free.
 */
void*
alloca(usize n)
{
	return malloc(n);
}

/*
 * mrb_protect() is declared in mruby.h:6342 but the amalgamation never
 * defines it -- only mrb_protect_error() (mruby.c:27030) is generated, and
 * mruby.c's own callers use that.  Host code following the documented API
 * would fail to link, so build mrb_protect() on top of mrb_protect_error().
 *
 * If a future amalgam starts emitting mrb_protect(), remove this (duplicate
 * symbol at link time).
 */
struct mrb9_protect {
	mrb_func_t body;
	mrb_value data;
};

static mrb_value
mrb9_protect_body(mrb_state *mrb, void *ud)
{
	struct mrb9_protect *p = ud;

	return p->body(mrb, p->data);
}

mrb_value
mrb_protect(mrb_state *mrb, mrb_func_t body, mrb_value data, mrb_bool *state)
{
	struct mrb9_protect p;

	p.body = body;
	p.data = data;
	return mrb_protect_error(mrb, mrb9_protect_body, &p, state);
}

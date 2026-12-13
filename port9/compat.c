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
#include <string.h>
#include <locale.h>
#include "mruby.h"
#include "port9.h"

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

/*
 * 9front has no locales.  prism reads only decimal_point, when it normalises
 * a float literal (prism.c), so a fixed "." is enough; the rest of struct
 * lconv stays NULL.
 */
struct lconv *
localeconv(void)
{
	static struct lconv lc = { "." };

	return &lc;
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
 * Bison's skeleton hardcodes `#define YYSTACK_USE_ALLOCA 1' (mruby.c:46803)
 * and then, with no __GNUC__/__BUILTIN_VA_ARG_INCR/_AIX/_MSC_VER, expands
 * YYSTACK_ALLOC to plain alloca() (mruby.c:50348).  Plan 9 has no alloca and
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
 * mrb_protect() is declared in mruby.h:6382 but the amalgamation never
 * defines it -- only mrb_protect_error() (mruby.c:27110) is generated, and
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

/*
 * errno, continued: mapping 9front's error strings onto POSIX errno numbers.
 *
 * The fragments below are substrings of the strings the kernel produces from
 * /sys/src/9/port/error.h -- see 9/port/mkerrstr, which turns each comment
 * into the string literal.  Matching is strstr(), like
 * ape/lib/ap/plan9/_errno.c, which is where the table comes from; one
 * correction: the kernel says "file already exists", so APE's "file exists"
 * fragment would never match, and "already exists" is used here instead.
 *
 * The numbers are deliberately NOT hardcoded.  mruby-errno bakes in whatever
 * the *generator host's* errno.h said -- macOS here: EAGAIN 35, ETIMEDOUT 60,
 * ENOTEMPTY 66 -- which differs from Linux and from 9front's own APE
 * (EPLAN9 1002, ENOENT 20).  mrb9_errno_init() resolves every name against
 * the Errno module at startup, so the two can never disagree.  Without the
 * gem every number stays 0 and mrb9_seterrno() leaves errno alone.
 *
 * Order matters: the first fragment that matches wins, so the general
 * "permission denied" must precede "access permission denied" (APE order).
 */
static struct errmap {
	char	*frag;		/* substring of errstr() output */
	char	*name;		/* Errno::<name> */
	char	*text;		/* POSIX text, for strerror() */
	mrb_int	no;		/* resolved from Errno::<name>::Errno */
} errmap[] = {
	{ "does not exist",			"ENOENT",	"No such file or directory",	0 },
	{ "already exists",			"EEXIST",	"File exists",			0 },
	{ "permission denied",			"EPERM",	"Operation not permitted",	0 },
	{ "access permission denied",		"EACCES",	"Permission denied",		0 },
	{ "not a directory",			"ENOTDIR",	"Not a directory",		0 },
	{ "file is a directory",		"EISDIR",	"Is a directory",		0 },
	{ "directory not empty",		"ENOTEMPTY",	"Directory not empty",		0 },
	{ "file system full",			"ENOSPC",	"No space left on device",	0 },
	{ "read only",				"EROFS",	"Read-only file system",	0 },
	{ "bad character in file name",		"EINVAL",	"Invalid argument",		0 },
	{ "inappropriate use of fd",		"EPERM",	"Operation not permitted",	0 },
	{ "fd out of range",			"EBADF",	"Bad file descriptor",		0 },
	{ "no free file descriptors",		"EMFILE",	"Too many open files",		0 },
	{ "seek on a stream",			"ESPIPE",	"Illegal seek",			0 },
	{ "i/o on hungup channel",		"ESHUTDOWN",	"Cannot send after transport endpoint shutdown", 0 },
	{ "read or write too large",		"EIO",		"Input/output error",		0 },
	{ "read or write too small",		"EIO",		"Input/output error",		0 },
	{ "i/o error",				"EIO",		"Input/output error",		0 },
	{ "interrupted",			"EINTR",	"Interrupted system call",	0 },
	{ "connection timed out",		"ETIMEDOUT",	"Connection timed out",		0 },
	{ "connection refused",			"ECONNREFUSED",	"Connection refused",		0 },
	{ "exec header invalid",		"ENOEXEC",	"Exec format error",		0 },
	{ "virtual memory allocation failed",	"ENOMEM",	"Cannot allocate memory",	0 },
};

static mrb_int	errmap_eio;			/* fallback for unknown strings */
static char	mrb9_lasterr[ERRMAX];

/*
 * Resolve errmap[] against the Errno module.  A no-op when mruby-errno is not
 * linked, which is why it can be called unconditionally after mrb_open().
 *
 * The classes are created lazily -- mrb_mruby_errno_gem_init() only defines
 * Errno::ENOMEM up front and leaves the rest to Errno.__errno_define(), which
 * consults the e2c[] table built from <errno.h> at compile time.  So we must
 * go through that method rather than looking the constants up; for a name this
 * platform does not have it returns Errno::NOERROR, whose number is 0, and
 * mrb9_seterrno() then treats the entry as unmapped.
 */
void
mrb9_errno_init(mrb_state *mrb)
{
	mrb_value obj, mod, cls;
	mrb_sym dsym, nsym;
	int i;

	obj = mrb_obj_value(mrb->object_class);
	if(!mrb_const_defined(mrb, obj, mrb_intern_lit(mrb, "Errno")))
		return;
	mod = mrb_const_get(mrb, obj, mrb_intern_lit(mrb, "Errno"));
	dsym = mrb_intern_lit(mrb, "__errno_define");
	if(!mrb_respond_to(mrb, mod, dsym))
		return;

	for(i = 0; i < nelem(errmap); i++){
		nsym = mrb_intern_cstr(mrb, errmap[i].name);
		cls = mrb_funcall(mrb, mod, "__errno_define", 1, mrb_symbol_value(nsym));
		if(mrb_nil_p(cls))
			continue;
		nsym = mrb_intern_lit(mrb, "Errno");
		if(!mrb_const_defined(mrb, cls, nsym))
			continue;
		errmap[i].no = mrb_fixnum(mrb_const_get(mrb, cls, nsym));
		if(strcmp(errmap[i].name, "EIO") == 0)
			errmap_eio = errmap[i].no;
	}
}

/*
 * Call right after a syscall that returned -1.  Unknown strings fall back to
 * EIO, which is the honest answer for "something went wrong in the file
 * server"; the original text is still available from mrb9_errmsg().
 */
void
mrb9_seterrno(void)
{
	int i;

	mrb9_lasterr[0] = 0;
	errstr(mrb9_lasterr, sizeof mrb9_lasterr);
	errno = errmap_eio;
	for(i = 0; i < nelem(errmap); i++)
		if(errmap[i].no != 0 && strstr(mrb9_lasterr, errmap[i].frag) != 0){
			errno = errmap[i].no;
			break;
		}
}

/*
 * The 9front error string from the last mrb9_seterrno() call.  Worth
 * preferring over the POSIX text in messages: "file does not exist: /x"
 * beats "No such file or directory - /x" on this system.
 */
char*
mrb9_errmsg(void)
{
	return mrb9_lasterr;
}

/*
 * strerror(): native libc has none -- Plan 9 errors are strings, not numbers.
 * mruby-errno builds its exception message with it:
 *
 *     str = mrb_str_new_cstr(mrb, strerror(n));     (mruby.c:96991)
 *
 * Without a prototype (include/string.h now supplies one) kencc assumes the
 * function returns int, and the call above fails with
 *
 *     argument prototype mismatch "INT" for "IND CONST CHAR"
 *
 * Prefer the live 9front string: "file does not exist" is more useful here
 * than "No such file or directory".  Fall back to the POSIX text for the
 * number so SystemCallError.new(2).message still reads sensibly when there is
 * no live error to report.
 */
char*
strerror(int n)
{
	static char buf[32];
	int i;

	if(n == errno && mrb9_lasterr[0] != 0)
		return mrb9_lasterr;
	for(i = 0; i < nelem(errmap); i++)
		if(errmap[i].no != 0 && errmap[i].no == n)
			return errmap[i].text;
	snprint(buf, sizeof buf, "error %d", n);
	return buf;
}

/*
 * Shared failure path for the port layer's own filesystem wrappers: read the
 * 9front error string, map it to an errno the Errno module knows, and raise
 * the matching SystemCallError with `what` (a path or operation) appended.
 */
void
mrb9_sys_fail(mrb_state *mrb, const char *what)
{
	mrb9_seterrno();
	mrb_sys_fail(mrb, what);
}

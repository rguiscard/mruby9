/*
 * port9/mruby9.c -- the script runner: `mruby9 script.rb [args...]`.
 *
 * Why not mruby-bin-mruby: its distinguishing features are -b (load bytecode)
 * and -c (compile to bytecode), and .mrb interoperability is precisely what
 * does not work on this port -- kencc lays struct mrb_irep_catch_handler out
 * as 16 bytes where RITE says 13 (PORTING.md 3.4), so -b would misparse catch
 * tables and -c would write files no other mruby can read.  Everything else it
 * does is the ~200 lines below.
 *
 * Usage:
 *	mruby9 script.rb [args...]	run a file
 *	mruby9 -e 'code' [args...]	run a string
 *	mruby9 - [args...]		run standard input
 *	mruby9 -v ...			print the version first
 *
 * Sets $0 to the script name ("-e" or "-" for the other forms) and ARGV to
 * the remaining arguments.
 *
 * Exit status: 0 on success; otherwise a short string, because that is what
 * Plan 9's exits() carries.  A script that calls exit(n) is reported as
 * "exit n" rather than as an uncaught exception with a backtrace.
 */
#include <u.h>
#include <libc.h>
#include "mruby.h"
#include "port9.h"

/* set by ARGBEGIN, used by usage() and the error messages */
char *argv0;

/*
 * Read a whole file (or stdin for "-") into a NUL-terminated buffer.  The
 * compiler is already linked, so mrb_load_nstring() avoids pulling stdio into
 * the picture and lets us report open failures in 9front's own words.
 */
static char*
slurp(char *path, mrb_int *lenp)
{
	int fd, isstdin;
	char *buf, *nb;
	mrb_int cap, got;
	long n;

	isstdin = strcmp(path, "-") == 0;
	if(isstdin)
		fd = 0;
	else {
		fd = open(path, OREAD);
		if(fd < 0)
			return NULL;
	}

	cap = 8192;
	got = 0;
	buf = malloc(cap + 1);
	if(buf == NULL){
		if(!isstdin)
			close(fd);
		return NULL;
	}
	for(;;){
		if(got == cap){
			cap *= 2;
			nb = realloc(buf, cap + 1);
			if(nb == NULL){
				free(buf);
				if(!isstdin)
					close(fd);
				return NULL;
			}
			buf = nb;
		}
		n = read(fd, buf + got, cap - got);
		if(n < 0){
			free(buf);
			if(!isstdin)
				close(fd);
			return NULL;
		}
		if(n == 0)
			break;
		got += n;
	}
	if(!isstdin)
		close(fd);
	buf[got] = 0;
	*lenp = got;
	return buf;
}

static void
usage(void)
{
	fprint(2, "usage: %s [-v] [-e code | file | -] [args...]\n", argv0);
	exits("usage");
}

void
main(int argc, char **argv)
{
	mrb_state *mrb;
	mrb_ccontext *cxt;
	mrb_value ary, src;
	char *code, *file, *text, status[32];
	mrb_int len, i;
	int verbose;

	code = NULL;
	verbose = 0;
	ARGBEGIN{
	case 'e':
		code = EARGF(usage());
		break;
	case 'v':
		verbose = 1;
		break;
	default:
		usage();
	}ARGEND;

	if(code == NULL && argc == 0)
		usage();

	mrb = mrb_open();
	if(mrb == NULL){
		fprint(2, "%s: cannot initialise mruby\n", argv0);
		exits("mruby9");
	}
	mrb9_errno_init(mrb);
	mrb9_io_init(mrb);
	mrb9_dir_init(mrb);
	mrb9_time_init(mrb);
	mrb9_json_init(mrb);

	if(verbose)
		mrb_show_version(mrb);

	if(code != NULL){
		file = "-e";
		text = code;
		len = strlen(code);
	}
	else {
		file = argv[0];
		text = slurp(file, &len);
		if(text == NULL){
			fprint(2, "%s: %s: %r\n", argv0, file);
			mrb_close(mrb);
			exits("open");
		}
	}

	/*
	 * ARGV is the rest: after ARGBEGIN argv[0] is the first non-option, so
	 * skip it when it is the script name and keep it for -e.
	 */
	ary = mrb_ary_new(mrb);
	for(i = (code != NULL) ? 0 : 1; i < argc; i++)
		mrb_ary_push(mrb, ary, mrb_str_new_cstr(mrb, argv[i]));
	mrb_define_const(mrb, mrb->object_class, "ARGV", ary);
	mrb_gv_set(mrb, mrb_intern_lit(mrb, "$0"), mrb_str_new_cstr(mrb, file));

	/* the context gives backtraces and __FILE__ the real name */
	cxt = mrb_ccontext_new(mrb);
	mrb_ccontext_filename(mrb, cxt, file);
	src = mrb_load_nstring_cxt(mrb, text, len, cxt);
	mrb_ccontext_free(mrb, cxt);
	(void)src;

	if(mrb->exc != NULL){
		if(MRB_EXC_EXIT_P(mrb->exc)){
			int n = MRB_EXC_EXIT_STATUS(mrb, mrb->exc);

			mrb_close(mrb);
			if(n == 0)
				exits(0);
			snprint(status, sizeof status, "exit %d", n);
			exits(status);
		}
		mrb_print_error(mrb);
		mrb_close(mrb);
		exits("mruby9");
	}
	mrb_close(mrb);
	exits(0);
}

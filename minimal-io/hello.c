/*
 * port9/hello.c -- smoke test: does the amalgamation run on 9front?
 *
 * The Ruby program prints its own result through the port's IO layer
 * (io9.c: Kernel#puts, $stdout on fd 1, string interpolation), so a
 * successful run also proves IO/$stdout work, not just the VM.
 *
 * The "negative integers" block is a live diagnostic for the one open
 * correctness bug (PORTING.md 4.13, RUBY.md 0): negative integer *constants*
 * are miscompiled by kencc, while values computed at runtime are not.  The
 * expected values are printed as text on purpose -- putting them in the code
 * as literals would make them wrong too.
 *
 *   mk && ./hello
 *   Result: [2, 4, 6]
 *   -- negative integers
 *   constant  -7         = 4294967289   (want -7)        <- known bug
 *   runtime   0 - n      = -7           (want -7)
 *   runtime   n * -1     = -7           (want -7)
 *   runtime   -n         = -7           (want -7)
 *   runtime   n - 14     = -7           (want -7)
 *   runtime   (0-n)%3    = 2            (want 2)
 *   runtime   divmod     = [-4, 1]      (want [-4, 1])
 *
 * Verified on 9front/arm64: only the constant line is wrong, so Integer
 * arithmetic, divmod and % are sound and the workaround in RUBY.md holds.
 * selftest's int.negrt asserts the runtime half permanently.
 */
#include <u.h>
#include <libc.h>
#include "mruby.h"
#include "port9.h"

static char *code =
	"result = [1, 2, 3].map { |x| x * 2 }\n"
	"puts \"Result: #{result.inspect}\"\n"
	"\n"
	"def show(label, v, want)\n"
	"  puts sprintf(\"%-20s = %-12s (want %s)\", label, v.inspect, want)\n"
	"end\n"
	"n = 7\n"
	"puts \"-- negative integers\"\n"
	"show(\"constant  -7\",    -7,     \"-7\")\n"
	"show(\"runtime   0 - n\", 0 - n,  \"-7\")\n"
	"show(\"runtime   n * -1\", n * -1, \"-7\")\n"
	"show(\"runtime   -n\",     -n,     \"-7\")\n"
	"show(\"runtime   n - 14\", n - 14, \"-7\")\n"
	"show(\"runtime   (0-n)%3\", (0 - n) % 3, \"2\")\n"
	"show(\"runtime   divmod\",  (0 - n).divmod(2), \"[-4, 1]\")\n"
	"result\n";

void
main(void)
{
	mrb_state *mrb;

	mrb = mrb_open();
	if(mrb == NULL)
		exits("mrb_open");

	/* errno table first: the IO error paths go through mrb_sys_fail() */
	mrb9_errno_init(mrb);
	mrb9_io_init(mrb);
	mrb9_time_init(mrb);

	mrb_load_string(mrb, code);
	if(mrb->exc){
		mrb_print_error(mrb);
		mrb_close(mrb);
		exits("mruby");
	}
	mrb_close(mrb);
	exits(0);
}

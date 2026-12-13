/*
 * port9/hello.c -- smoke test: does the amalgamation run on 9front?
 *
 * The Ruby program prints its own result through the port's IO layer
 * (io9.c: Kernel#puts, $stdout on fd 1, string interpolation), so a
 * successful run also proves IO/$stdout work, not just the VM.
 *
 */
#include <u.h>
#include <libc.h>
#include "mruby.h"
#include "port9.h"

static char *code =
	"result = [1, 2, 3].map { |x| x * 2 }\n"
	"puts \"Result: #{result.inspect}\"\n"
	"\n";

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
	mrb9_dir_init(mrb);
	mrb9_time_init(mrb);
	mrb9_json_init(mrb);

	mrb_load_string(mrb, code);
	if(mrb->exc){
		mrb_print_error(mrb);
		mrb_close(mrb);
		exits("mruby");
	}
	mrb_close(mrb);
	exits(0);
}

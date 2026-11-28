/*
 * port9/rodata.c -- mrb_ro_data_p() for 9front, plus a one-shot layout check.
 *
 * mruby.c is compiled with -DMRB_USE_CUSTOM_RO_DATA_P, so mruby.h declares
 *
 *     mrb_bool mrb_ro_data_p(const char *p);
 *
 * and we must supply it.  The predicate tells the GC/string code whether a
 * pointer refers to read-only (static) storage, so that string literals and
 * static ireps are not copied/freed.
 *
 * Default: conservative FALSE.  Everything is then copied to the heap and
 * symbols are interned as heap strings -- correct, slightly slower startup.
 *
 * With -DMRB9_ETEXT_RODATA the linker-provided etext/edata bounds are used
 * instead.  9front's loaders define both symbols (cmd/6l,7l,8l obj.c call
 * zerosig("etext")/zerosig("edata")), and libc's sbrk() already relies on
 * the related `end' symbol, so `extern char etext[], edata[]' resolves.
 * Static string literals and const arrays live between the two.
 */
#include <u.h>
#include <libc.h>
#include "mruby.h"

/*
 * kencc cannot fold the `?:' that mruby.h's portable static_assert puts in
 * an array size, so those checks are compiled out via include/libc.h.  The
 * ones that matter for a new ABI are re-checked here at runtime instead,
 * once, the first time mruby asks us anything.  Mismatches are reported,
 * not fatal: this is a bring-up aid.
 */
static void
layout_check(void)
{
	/*
	 * Expected 16, not 13: kencc rounds a struct's total size up to 8 bytes
	 * ("Asu2" in cmd/7c/swt.c:595 sets w = SZ_VLONG), so
	 * struct mrb_irep_catch_handler (1 + 3*4 bytes) becomes 16.  That is
	 * normal here and not reported; see README.md.
	 *
	 * Every in-memory use of the table goes through
	 * sizeof(struct mrb_irep_catch_handler) -- codegen allocates and packs
	 * with it (mruby.c:46545, 46559), irep copy uses it (mruby.c:46428),
	 * and the VM walks the table with struct pointer arithmetic
	 * (mruby.c:27914, 28748) -- so rescue/ensure are consistent and correct.
	 * The one incompatibility is the RITE binary format, which fixes the
	 * entry stride at 13 bytes: mrb_dump_irep() and mrb_load_irep() will
	 * not interoperate with other mruby builds (read_irep's own guard is
	 * mrb_static_assert(sizeof(...) == 13), disabled above).  Loading Ruby
	 * source is unaffected.
	 */
	if (sizeof(struct mrb_irep_catch_handler) != 13 &&
	    sizeof(struct mrb_irep_catch_handler) != 16)
		fprintf(stderr, "port9: catch handler struct is %d bytes, expected 13 or 16\n",
			(int)sizeof(struct mrb_irep_catch_handler));
	if (sizeof(mrb_value) != sizeof(union mrb_value_))
		fprintf(stderr, "port9: sizeof(mrb_value)=%d != sizeof(union mrb_value_)=%d\n",
			(int)sizeof(mrb_value), (int)sizeof(union mrb_value_));
	if (offsetof(struct RHash, iv) != offsetof(struct RObject, iv))
		fprintf(stderr, "port9: RHash.iv and RObject.iv offsets differ\n");
	if (sizeof(void*) != 8)
		fprintf(stderr, "port9: pointers are %d bytes, mruby expects 8\n",
			(int)sizeof(void*));
}

mrb_bool
mrb_ro_data_p(const char *p)
{
	static int checked;

	if (!checked) {
		checked = 1;
		layout_check();
	}

#ifdef MRB9_ETEXT_RODATA
	{
		extern char etext[], edata[];

		return (const char*)etext < p && p < (const char*)edata;
	}
#else
	(void)p;
	return FALSE;
#endif
}

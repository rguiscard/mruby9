/*
 * port9/selftest.c -- regression test for the 9front port.
 *
 * hello.c only proves the VM can evaluate one expression.  This exercises
 * what the port actually had to touch:
 *
 *   exceptions   the catch-handler table (whose struct is 16 bytes under
 *                kencc, not the 13 the RITE format assumes), ensure/retry/
 *                throw paths, multiple handlers in one irep
 *   bigint       -DMRB_BIGINT_POOL_SIZE=0 plus include/mruby9.h
 *   math         the C99 fill-ins in math9.c, including log2()/round()
 *   strings      the mrb_ro_data_p() == FALSE path (literals are heap-copied)
 *   gc           allocation churn and cycles
 *   parser       a large program, the only thing that grows Bison's parse
 *                stack past YYINITDEPTH and so exercises alloca()
 *
 * Each case compares `result.inspect` against an expected string, so
 * "0 failed" is a real statement and any regression shows the actual value.
 *
 * Every snippet runs under mrb_protect().  Without it a raise() longjmps to
 * mrb->jmp, which is NULL in a plain host program, and exc_throw() calls
 * mrb_print_error() + abort() (mruby.c:25468) -- the process dies before the
 * exception can be inspected.
 */
#include <u.h>
#include <libc.h>
#include "mruby.h"
#include "port9.h"

static char *cur;
static int ncase, nfail;

static mrb_value
load_body(mrb_state *mrb, mrb_value data)
{
	(void)data;
	return mrb_load_string(mrb, cur);
}

static void
section(char *name)
{
	print("\n-- %s\n", name);
}

/* want == 0: informational only, value is printed but not checked */
static void
check(mrb_state *mrb, char *label, char *code, char *want)
{
	mrb_value v, s;
	mrb_bool err = 0;
	char *got;

	ncase++;
	cur = code;
	v = mrb_protect(mrb, load_body, mrb_nil_value(), &err);
	if(err || mrb->exc) {
		/*
		 * Report what raised.  "raised" alone cost a whole debugging round
		 * trip once (mruby's defined? is a stub that always evaluates false), so
		 * the exception text is worth the extra code.
		 */
		mrb_value exc, ins;
		char *why = "unknown";

		if(mrb->exc != NULL) {
			exc = mrb_obj_value(mrb->exc);
			ins = mrb_inspect(mrb, exc);
			if(mrb->exc == NULL)
				why = mrb_str_to_cstr(mrb, ins);
		}
		mrb->exc = NULL;
		print("FAIL %-16s raised: %s\n", label, why);
		nfail++;
		return;
	}
	s = mrb_funcall(mrb, v, "inspect", 0);
	if(mrb->exc) {
		mrb->exc = 0;
		print("FAIL %-16s inspect raised\n", label);
		nfail++;
		return;
	}
	got = mrb_str_to_cstr(mrb, s);
	if(want == 0) {
		print("     %-16s %s\n", label, got);
		return;
	}
	if(strcmp(got, want) == 0) {
		print("ok   %-16s %s\n", label, got);
		return;
	}
	print("FAIL %-16s got %s, expected %s\n", label, got, want);
	nfail++;
}

/*
 * A program big enough to grow Bison's parse stack.  YYINITDEPTH is 200
 * entries and the initial stack is a local array, so anything past that goes
 * through YYSTACK_ALLOC -> alloca() (compat.c).
 */
#define BIGSTMT 2000
static char bigprog[BIGSTMT * 12 + 32];

static void
build_big(void)
{
	int i, n;

	n = snprint(bigprog, sizeof bigprog, "x = 0\n");
	for(i = 0; i < BIGSTMT; i++)
		n += snprint(bigprog + n, sizeof bigprog - n, "x = x + 1\n");
	snprint(bigprog + n, sizeof bigprog - n, "x\n");
}

/*
 * Deeply nested brackets: exercises parser *recursion* (C stack) rather than
 * the Bison stack, plus recursive Array#flatten.
 */
#define DEPTH 200
static char deepprog[2 * DEPTH + 32];

static void
build_deep(void)
{
	int i, n = 0;

	for(i = 0; i < DEPTH; i++)
		deepprog[n++] = '[';
	deepprog[n++] = '1';
	for(i = 0; i < DEPTH; i++)
		deepprog[n++] = ']';
	snprint(deepprog + n, sizeof deepprog - n, ".flatten.size");
}

/*
 * sleep() is measured in C because Ruby has no clock until mruby-time is
 * linked.  It is the only test that would catch the unit trap: 9front's
 * sleep(n) sleeps n milliseconds, Ruby's sleeps n seconds, so sleep(0.05)
 * has to take ~50 ms, not 0.05 ms.
 */
static void
check_sleep(mrb_state *mrb)
{
	vlong t0, t1, ms;
	mrb_bool err = 0;

	ncase++;
	t0 = nsec();
	cur = "sleep(0.05)";
	mrb_protect(mrb, load_body, mrb_nil_value(), &err);
	mrb->exc = 0;
	t1 = nsec();
	ms = (t1 - t0) / 1000000;
	if(err){
		print("FAIL %-16s raised\n", "time.sleep");
		nfail++;
		return;
	}
	/* generous upper bound: a loaded machine may oversleep */
	if(ms >= 40 && ms <= 2000)
		print("ok   %-16s %lld ms\n", "time.sleep", ms);
	else {
		print("FAIL %-16s %lld ms, expected 40..2000\n", "time.sleep", ms);
		nfail++;
	}
}

int
main(void)
{
	mrb_state *mrb;

	mrb = mrb_open();
	if(mrb == 0) {
		print("mrb_open failed\n");
		return 1;
	}
	/* no-op unless mruby-errno is linked; see port9/include/port9.h */
	mrb9_errno_init(mrb);
	mrb9_io_init(mrb);
	mrb9_dir_init(mrb);
	mrb9_time_init(mrb);
	mrb9_json_init(mrb);

	section("basics");
	check(mrb, "map",	"[1,2,3].map { |x| x * 2 }",		"[2, 4, 6]");
	check(mrb, "nested",	"def f(n); n == 0 ? 0 : f(n-1) + 1; end; f(200)", "200");
	check(mrb, "string",	"\"abc\".inspect",			"\"\\\"abc\\\"\"");
	check(mrb, "hash",	"h = Hash.new { |h,k| h[k] = k.to_s }; h[1]", "\"1\"");

	section("exceptions (catch-handler table)");
	check(mrb, "rescue",	"begin; raise 'boom'; rescue => e; e.message; end", "\"boom\"");
	check(mrb, "ensure",	"a = []; begin; a << 1; ensure; a << 2; end; a", "[1, 2]");
	check(mrb, "rescue.multi",
		"def h; begin; raise 'a'; rescue; 1; end + begin; raise 'b'; rescue; 2; end; end; h", "3");
	check(mrb, "rescue.nest",
		"begin; begin; raise 'in'; rescue; raise 'out'; end; rescue => e; e.message; end", "\"out\"");
	check(mrb, "ensure.ret",  "def g; begin; return 1; ensure; end; 2; end; g", "1");
	check(mrb, "ensure.err",  "def g; begin; raise 'x'; ensure; end; rescue; 2; end; g", "2");
	check(mrb, "ensure.break",
		"a = []; 3.times { |i| begin; break if i == 1; ensure; a << i; end }; a", "[0, 1]");
	check(mrb, "retry",	"n = 0; begin; n += 1; raise 'x' if n < 3; rescue; retry; end; n", "3");
	check(mrb, "catch.throw",
		"catch(:done) { 1.upto(5) { |i| throw :done, i if i == 3 }; 0 }", "3");

	section("blocks, procs, dispatch");
	check(mrb, "lambda",	"f = ->(x) { x * 2 }; f.(21)",			"42");
	check(mrb, "closure",	"a = 10; f = proc { |x| a + x }; f.call(5)",	"15");
	check(mrb, "symproc",	"%w[a b].map(&:upcase)",			"[\"A\", \"B\"]");
	check(mrb, "defmethod",	"class C; define_method(:twice) { |x| x * 2 }; end; C.new.twice(4)", "8");
	check(mrb, "missing",
		"class M; def method_missing(n, *a); \"mm:#{n}\"; end; end; M.new.zzz", "\"mm:zzz\"");

	section("fiber and enumerator");
	check(mrb, "fiber",	"f = Fiber.new { Fiber.yield 1; 2 }; [f.resume, f.resume]", "[1, 2]");
	check(mrb, "enum.next",	"e = [10,20].each; [e.next, e.next]",		"[10, 20]");
	check(mrb, "enum.slice", "(1..3).each_slice(2).to_a",			"[[1, 2], [3]]");
	check(mrb, "enum.lazy",
		"(1..Float::INFINITY).lazy.map { |x| x * 2 }.first(3)",		"[2, 4, 6]");

	section("integers and bignums");
	check(mrb, "int.edge",	"[2**62, 2**63, -(2**63), 2**64]",
		"[4611686018427387904, 9223372036854775808, -9223372036854775808, 18446744073709551616]");
	check(mrb, "int.bits",	"(2**100).to_s(2).size",			"101");
	check(mrb, "int.divmod", "[-7.divmod(2), -7 % 3]",			"[[-4, 1], 2]");
	/*
	 * Same arithmetic, but from a runtime value instead of a negative
	 * constant: this is the half that is NOT broken by the kencc bug, and it
	 * is what makes the workaround in RUBY.md sound.  Expected values live in
	 * the comparison string, so no broken literal is involved.
	 */
	check(mrb, "int.negrt",
		"n = 7; [(0 - n), (0 - n).divmod(2), (0 - n) % 3, n - 14]",
		"[-7, [-4, 1], 2, -7]");
	check(mrb, "int.roundtrip", "[(2**200).to_s.to_i == 2**200, \"-123456789012345678\".to_i]",
		"[true, -123456789012345678]");
	check(mrb, "bigint",	"(2**200).to_s",
		"\"1606938044258990275541962092341162602522202993782792835301376\"");

	section("floats and math9.c");
	check(mrb, "float.inf",	"1.0/0",					"Infinity");
	check(mrb, "float.nan",	"[(0.0/0.0).nan?, (1.0/0.0).infinite?]",	"[true, 1]");
	check(mrb, "float.max",	"Float::MAX > 1.0e308",				"true");
	check(mrb, "float.round", "[-2.5.round, 2.5.round]",			"[-3, 3]");
	/*
	 * String#to_f uses mruby's own mrb_read_float() (src/readfloat.c), not libc
	 * strtod() -- the new amalgamation makes no strtod/strtoll call at all.
	 * So this is not a libc test; it pins mruby's parser behaviour, which is
	 * worth knowing because it is off by one ulp for some inputs:
	 * "0.3".to_f is computed as 3.0 * 1e-1, i.e. 0.30000000000000004, not the
	 * nearest double to 0.3.  Same on every platform (diag.fparse shows it).
	 */
	check(mrb, "float.parse",
		"[\"0.3333333333333333\".to_f == 1.0/3,"
		" \"0.30000000000000004\".to_f == 0.1 + 0.2,"
		" \"1e10\".to_f == 1.0e10,"
		" \"-0.0\".to_f == 0.0]",				"[true, true, true, true]");
	check(mrb, "math.cbrt",	"Math.cbrt(27)",				"3.0");
	check(mrb, "math.log2",	"Math.log2(8)",					"3.0");
	check(mrb, "math.log1p", "Math.log1p(0.0)",				"0.0");
	check(mrb, "math.expm1", "Math.expm1(0.0)",				"0.0");
	check(mrb, "math.asinh", "Math.asinh(0.0)",				"0.0");
	check(mrb, "math.atanh", "Math.atanh(0.0)",				"0.0");
	check(mrb, "math.erf",	"Math.erf(0.0)",				"0.0");
	check(mrb, "math.hypot", "Math.hypot(3,4)",				"5.0");
	check(mrb, "rational",	"[(Rational(1,3) * 3).to_i, (Rational(1,3) + Rational(1,6)).to_s]",
		"[1, \"1/2\"]");
	check(mrb, "complex",	"Complex(3,4).abs",				"5.0");

	section("strings and collections");
	check(mrb, "str.nul",	"\"a\\0b\".bytes",				"[97, 0, 98]");
	check(mrb, "str.mul",	"\"ab\" * 3",					"\"ababab\"");
	check(mrb, "str.chars",	"\"abc\".each_char.to_a",			"[\"a\", \"b\", \"c\"]");
	check(mrb, "array.nils", "Array.new(3)",				"[nil, nil, nil]");
	check(mrb, "array.gap",	"a = []; a[3] = 1; a",				"[nil, nil, nil, 1]");
	check(mrb, "hash.default", "h = Hash.new(0); h[:a] += 1; h[:a]",	"1");
	check(mrb, "set.ops",	"(Set[1,2] | Set[2,3]).to_a.sort",		"[1, 2, 3]");

	section("phase 1 gems: sprintf, struct, pack, metaprog");
	check(mrb, "sprintf.int",
		"[sprintf(\"%d|%s|%x|%X|%o|%#x|%#o\", 42, \"ok\", 255, 255, 8, 255, 8)]",
		"[\"42|ok|ff|FF|10|0xff|010\"]");
	check(mrb, "sprintf.float",
		"[sprintf(\"%.2f|%05.2f|%.2e|%g\", 3.14159, 3.14159, 1234.5678, 0.5)]",
		"[\"3.14|03.14|1.23e+03|0.5\"]");
	check(mrb, "sprintf.width",
		"[sprintf(\"%*d|%-*d|%.3s|%c%c|%%\", 5, 42, 5, 42, \"abcdef\", 72, 105)]",
		"[\"   42|42   |abc|Hi|%\"]");
	check(mrb, "sprintf.percent",
		"[\"%s-%d\" % [\"a\", 1], \"%b\" % 5, \"%{a}/%{b}\" % {a: 1, b: 2}]",
		"[\"a-1\", \"101\", \"1/2\"]");
	check(mrb, "sprintf.p",	"[sprintf(\"%p\", [1, 2])]",		"[\"[1, 2]\"]");

	check(mrb, "struct.basic",
		"S1 = Struct.new(:a, :b); s = S1.new(1, 2); [s.a, s.b, s.to_a, s.members]",
		"[1, 2, [1, 2], [:a, :b]]");
	check(mrb, "struct.eq",
		"S2 = Struct.new(:a, :b); [S2.new(1,2) == S2.new(1,2), S2.new(1,2) == S2.new(1,3)]",
		"[true, false]");
	check(mrb, "struct.set",
		"S3 = Struct.new(:a); s = S3.new(1); s.a = 5; [s.a, s.to_h[:a]]",
		"[5, 5]");
	check(mrb, "struct.sub",
		"Pt = Struct.new(:x) { def dbl; x * 2; end }; Pt.new(21).dbl",
		"42");

	check(mrb, "pack.bytes",
		"[[1,2,3].pack(\"C*\").bytes, [0x01020304].pack(\"N\").bytes,"
		" [0x01020304].pack(\"V\").bytes]",
		"[[1, 2, 3], [1, 2, 3, 4], [4, 3, 2, 1]]");
	check(mrb, "pack.unpack",
		"[\"\\x01\\x02\".unpack(\"C2\"), [255].pack(\"C\").unpack1(\"c\"),"
		" [0x01020304].pack(\"N\").unpack1(\"N\")]",
		"[[1, 2], -1, 16909060]");
	check(mrb, "pack.float",
		"[[1.5].pack(\"f\").unpack1(\"f\"), [1.5].pack(\"d\").unpack1(\"d\")]",
		"[1.5, 1.5]");
	check(mrb, "pack.str",
		"[[\"abc\"].pack(\"a5\").bytes, [65].pack(\"U\")]",
		"[[97, 98, 99, 0, 0], \"A\"]");

	check(mrb, "metaprog.const",
		"[Object.const_get(:String) == String, (Object.const_set(:Zz9, 5); Zz9)]",
		"[true, 5]");
	check(mrb, "metaprog.define",
		"k = Class.new { define_method(:v) { 42 } }; k.new.v",
		"42");
	check(mrb, "metaprog.ivar",
		"o = Object.new; o.instance_variable_set(:@v, 7);"
		" [o.instance_variable_get(:@v), o.instance_variables]",
		"[7, [:@v]]");
	check(mrb, "metaprog.class_eval",
		"S4 = Class.new; S4.class_eval { def hi; \"hi\"; end }; S4.new.hi",
		"\"hi\"");

	section("io (port9/io9.c)");
	/*
	 * Redirect $stdout to a file, so the whole chain is exercised: write(2),
	 * the Ruby sugar for puts/print/p, $stdout reassignment, and reading the
	 * result back with File.read.
	 */
	check(mrb, "io.puts",
		"f = IO.open(\"/tmp/port9.io1\", \"w\");"
		" old = $stdout; $stdout = f;"
		" puts \"a\"; print \"b\"; p 1;"
		" $stdout = old; f.close;"
		" File.read(\"/tmp/port9.io1\")",
		"\"a\\nb1\\n\"");
	check(mrb, "io.puts.args",
		"f = IO.open(\"/tmp/port9.io2\", \"w\");"
		" old = $stdout; $stdout = f;"
		" puts [1, [2, 3]], nil, \"x\\n\"; $stdout = old; f.close;"
		" File.read(\"/tmp/port9.io2\")",
		"\"1\\n2\\n3\\n\\nx\\n\"");
	check(mrb, "io.file",
		"File.write(\"/tmp/port9.io3\", \"hello\");"
		" r = [File.exist?(\"/tmp/port9.io3\"), File.size(\"/tmp/port9.io3\"),"
		"      File.file?(\"/tmp/port9.io3\"), File.directory?(\"/tmp\"),"
		"      File.read(\"/tmp/port9.io3\")];"
		" File.delete(\"/tmp/port9.io3\");"
		" r << File.exist?(\"/tmp/port9.io3\")",
		"[true, 5, true, true, \"hello\", false]");
	check(mrb, "io.block",
		"File.write(\"/tmp/port9.io4\", \"abcd\");"
		" n = File.open(\"/tmp/port9.io4\", \"r\") { |f| f.read.size };"
		" File.delete(\"/tmp/port9.io4\"); n",
		"4");
	/*
	 * The full error chain: open() fails -> mrb9_seterrno() reads errstr()
	 * -> mrb_sys_fail() -> Errno::ENOENT via the resolved table.
	 */
	check(mrb, "io.enoent",
		"begin; File.read(\"/tmp/port9.nonexistent\"); rescue => e;"
		" [e.class.to_s, e.errno]; end",
		"[\"Errno::ENOENT\", 2]");
	check(mrb, "io.closed",
		"f = IO.open(\"/tmp/port9.io5\", \"w\"); f.close;"
		" r = [f.closed?, f.fileno];"
		" begin; f.write(\"x\"); rescue => e; r << e.class.to_s; end;"
		" File.delete(\"/tmp/port9.io5\"); r",
		"[true, -1, \"IOError\"]");

	section("io step 2 (gets, seek, stat)");
	check(mrb, "io.gets",
		"File.write(\"/tmp/port9.s1\", \"l1\\nl2\\nl3\\n\");"
		" f = IO.open(\"/tmp/port9.s1\");"
		" r = [f.gets, f.gets, f.gets, f.gets];"
		" f.close; File.delete(\"/tmp/port9.s1\"); r",
		"[\"l1\\n\", \"l2\\n\", \"l3\\n\", nil]");
	check(mrb, "io.each_line",
		"File.write(\"/tmp/port9.s2\", \"a\\nb\\nc\\n\");"
		" r = File.readlines(\"/tmp/port9.s2\");"
		" n = IO.open(\"/tmp/port9.s2\") { |f| f.each_line.to_a.size };"
		" File.delete(\"/tmp/port9.s2\"); [r, n]",
		"[[\"a\\n\", \"b\\n\", \"c\\n\"], 3]");
	check(mrb, "io.seek",
		"File.write(\"/tmp/port9.s3\", \"abcdef\");"
		" r = IO.open(\"/tmp/port9.s3\") { |f|"
		"   f.seek(2); p1 = f.pos; s = f.read(2); p2 = f.pos;"
		"   f.rewind; p3 = f.pos; [p1, s, p2, p3, f.read] };"
		" File.delete(\"/tmp/port9.s3\"); r",
		"[2, \"cd\", 4, 0, \"abcdef\"]");
	check(mrb, "io.eof",
		"File.write(\"/tmp/port9.s4\", \"xy\");"
		" r = IO.open(\"/tmp/port9.s4\") { |f|"
		"   [f.eof?, f.read(2), f.eof?, f.read, f.eof?] };"
		" File.delete(\"/tmp/port9.s4\"); r",
		"[false, \"xy\", true, \"\", true]");
	check(mrb, "io.append",
		"File.write(\"/tmp/port9.s6\", \"one\");"
		" f = IO.open(\"/tmp/port9.s6\", \"a\"); f.write(\"two\"); f.close;"
		" r = File.read(\"/tmp/port9.s6\"); File.delete(\"/tmp/port9.s6\"); r",
		"\"onetwo\"");
	check(mrb, "io.each_byte",
		"File.write(\"/tmp/port9.s7\", \"abc\"); a = [];"
		" IO.open(\"/tmp/port9.s7\") { |f| f.each_byte { |b| a << b } };"
		" File.delete(\"/tmp/port9.s7\"); a",
		"[97, 98, 99]");
	/*
	 * File::Stat from Dir: size/mode/mtime/atime/qid.path/dev, and the honest
	 * gaps (no ctime, uid/gid are names, mode is Plan 9's).  DMDIR is
	 * 0x80000000.
	 */
	check(mrb, "io.stat",
		"File.write(\"/tmp/port9.s5\", \"12345\");"
		" st = File.stat(\"/tmp/port9.s5\"); dt = File.stat(\"/tmp\");"
		" r = [st.size, st.file?, st.directory?, st.ftype, st.zero?,"
		"      (dt.mode & 0x80000000) != 0, dt.directory?,"
		"      File.mtime(\"/tmp/port9.s5\").to_i > 1000000000,"
		"      st.uid.class.to_s];"
		" File.delete(\"/tmp/port9.s5\"); r",
		"[5, true, false, \"file\", false, true, true, true, \"String\"]");

	section("dir (dir9.c)");
	/*
	 * These exercise the port's Dir (dir9.c), written directly over 9front's
	 * open/dirread/dirstat/create/remove/getwd/chdir.
	 * Directory order is server-defined, so everything is sorted or counted,
	 * never compared positionally.
	 *
	 * "." and ".." are subtracted because 9front never reports them: they are
	 * path syntax resolved by the kernel's walk, not directory entries -- the
	 * file servers even refuse to create them (cmd/bzfs/oramfs.c: "create"
	 * returns Ename for "." and "..").  POSIX filesystems store them, so
	 * filtering keeps these cases portable and makes the difference explicit.
	 */
	check(mrb, "dir.entries",
		"d = \"/tmp/port9.d\";"
		" File.delete(d + \"/a\") if File.exist?(d + \"/a\");"
		" File.delete(d + \"/b\") if File.exist?(d + \"/b\");"
		" Dir.rmdir(d) if Dir.exist?(d);"
		" Dir.mkdir(d);"
		" File.write(d + \"/a\", \"\"); File.write(d + \"/b\", \"\");"
		" r = (Dir.entries(d) - [\".\", \"..\"]).sort;"
		" File.delete(d + \"/a\"); File.delete(d + \"/b\"); Dir.rmdir(d); r",
		"[\"a\", \"b\"]");
	check(mrb, "dir.foreach",
		"d = \"/tmp/port9.d2\";"
		" Dir.rmdir(d) if Dir.exist?(d); Dir.mkdir(d);"
		" File.write(d + \"/x\", \"\");"
		" a = []; Dir.foreach(d) { |n| a << n };"
		" File.delete(d + \"/x\"); Dir.rmdir(d);"
		" (a - [\".\", \"..\"]).sort",
		"[\"x\"]");
	check(mrb, "dir.read",
		"d = \"/tmp/port9.d3\";"
		" Dir.rmdir(d) if Dir.exist?(d); Dir.mkdir(d);"
		" File.write(d + \"/y\", \"\");"
		" o = Dir.open(d); a = []; while (e = o.read); a << e; end; o.close;"
		" File.delete(d + \"/y\"); Dir.rmdir(d); (a - [\".\", \"..\"]).size",
		"1");
	check(mrb, "dir.block",
		"d = \"/tmp/port9.d4\";"
		" Dir.rmdir(d) if Dir.exist?(d); Dir.mkdir(d);"
		" File.write(d + \"/z\", \"\");"
		" v = Dir.open(d) { |o| o.read };"
		" File.delete(d + \"/z\"); Dir.rmdir(d); v.class.to_s",
		"\"String\"");
	check(mrb, "dir.mkdir",
		"m = \"/tmp/port9.mk\";"
		" Dir.rmdir(m) if Dir.exist?(m);"
		" r1 = Dir.exist?(m); Dir.mkdir(m); r2 = Dir.exist?(m);"
		" Dir.rmdir(m); r3 = Dir.exist?(m); [r1, r2, r3]",
		"[false, true, false]");
	check(mrb, "dir.pwd",
		"old = Dir.pwd; Dir.chdir(\"/tmp\"); p = Dir.pwd;"
		" Dir.chdir(old); [p, old == Dir.pwd]",
		"[\"/tmp\", true]");
	check(mrb, "dir.notdir",
		"f = \"/tmp/port9.d5\"; File.write(f, \"\");"
		" r = Dir.exist?(f); File.delete(f); r",
		"false");

	section("time (port9/time9.c)");
	/*
	 * Measured in C because Ruby has no clock until mruby-time is linked.
	 * This is the one test that catches the 9front unit trap: sleep() takes
	 * milliseconds, Ruby's takes seconds, so sleep(0.05) must take about 50 ms
	 * and not 0.05 ms.
	 */
	check_sleep(mrb);

	section("time and strftime");
	check(mrb, "time.at",
		"t = Time.at(0).utc;"
		" [t.to_i, t.year, t.month, t.day, t.hour, t.min, t.sec]",
		"[0, 1970, 1, 1, 0, 0, 0]");
	check(mrb, "time.utc",
		"Time.utc(2024, 3, 9, 14, 5, 6).strftime(\"%Y-%m-%d %H:%M:%S\")",
		"\"2024-03-09 14:05:06\"");
	/*
	 * One case per format family, so a failure names the conversion.  2024-03-09
	 * is a Saturday, day 69 of a leap year, ISO week 10; %s exercises timegm.
	 */
	check(mrb, "time.strftime",
		"t = Time.utc(2024, 3, 9, 14, 5, 6);"
		" [t.strftime(\"%a %A\"), t.strftime(\"%b %B\"), t.strftime(\"%e\"),"
		"  t.strftime(\"%j %V %u %w\"), t.strftime(\"%I:%M %p\"),"
		"  t.strftime(\"%F %T\"), t.strftime(\"%D\"), t.strftime(\"%s\")]",
		"[\"Sat Saturday\", \"Mar March\", \" 9\", \"069 10 6 6\", \"02:05 PM\","
		" \"2024-03-09 14:05:06\", \"03/09/24\", \"1709993106\"]");
	check(mrb, "time.to_s",
		"t = Time.at(0); [t.to_s.size, t.utc.to_s, t.utc.zone]",
		"[25, \"1970-01-01 00:00:00 UTC\", \"UTC\"]");
	check(mrb, "time.arith",
		"a = Time.at(0).utc; b = Time.at(3600).utc;"
		" [(a + 60).to_i, (b - a).to_i, a < b, a == a]",
		"[60, 3600, true, true]");
	check(mrb, "time.now",
		"t = Time.now; [t.class.to_s, t.to_i > 1000000000]",
		"[\"Time\", true]");
	check(mrb, "time.file",
		"File.write(\"/tmp/port9.t1\", \"x\");"
		" m = File.mtime(\"/tmp/port9.t1\"); a = File.atime(\"/tmp/port9.t1\");"
		" File.delete(\"/tmp/port9.t1\");"
		" [m.class.to_s, m.to_i > 1000000000, a.class.to_s]",
		"[\"Time\", true, \"Time\"]");

	section("json (port9/json9.c)");
	check(mrb, "json.obj",	"JSON.parse('{\"a\":1}')['a']", "1");
	check(mrb, "json.arr",	"JSON.parse('[1,2.5,false]')[1]", "2.5");
	check(mrb, "json.bool",	"JSON.parse('{\"b\":true}')['b']", "true");
	check(mrb, "json.null",	"JSON.parse('null').inspect", "\"nil\"");
	check(mrb, "json.true",	"JSON.parse('true')", "true");
	check(mrb, "json.false",	"JSON.parse('false')", "false");
	check(mrb, "json.str",	"JSON.parse('\"x\"').length", "1");
	check(mrb, "json.size",	"JSON.parse('[1,2,3]').size", "3");
	check(mrb, "json.nested",
		"JSON.parse('{\"a\":[{\"b\":7}]}')['a'][0]['b']", "7");
	check(mrb, "json.bad",	"begin; JSON.parse('{'); rescue JSON::ParserError; 1; end", "1");
	check(mrb, "json.trailing",	"begin; JSON.parse('{}x'); rescue JSON::ParserError; 1; end", "1");

	section("gc");
	check(mrb, "gc.cycle",	"a = []; 100.times { a = [a, {k: a}] }; GC.start; a.size", "2");
	check(mrb, "gc.strings", "s = []; 3000.times { |i| s << \"s#{i}\" }; GC.start; s[-1]",
		"\"s2999\"");
	check(mrb, "gc",	"a = []; 20000.times { a << 'x' * 50 }; GC.start; a.size", "20000");

	section("parser (Bison alloca path, recursion)");
	build_big();
	check(mrb, "parser.big", bigprog, "2000");
	build_deep();
	check(mrb, "parser.deep", deepprog, "1");

	/*
	 * Informational: narrows down any negative-integer problem.  If
	 * diag.lit is wrong, the literal is mis-emitted at compile time; if it
	 * is right but diag.mod is wrong, the operator is at fault; if only
	 * large magnitudes fail, the fixnum range/encode path is.
	 */
	section("diagnostics (informational)");
	check(mrb, "diag.lit",	"[-7]",					0);
	check(mrb, "diag.arith", "[-7, 0 - 7, 7 * -1, -(7), 7 - 14]",	0);
	check(mrb, "diag.mag",	"[-1, -2, -7, -8, -100, -255, -256, -257]",	0);
	check(mrb, "diag.mod",	"[-7 % 3, -8 % 3, 7 % 3, -7 % 2, -7 / 2]",	0);
	check(mrb, "diag.fix",	"[2**40, (2**40) + 1, -(2**40), (1 << 40)]",	0);
	check(mrb, "diag.cmp",	"[-7 < 0, -7 == -7, (-7).abs, -7.to_s]",	0);
	/*
	 * Does the 4.13 bug affect *runtime* arithmetic, or only constants folded
	 * at compile time?  Every element here is computed from a variable, so a
	 * correct port prints [-7, -7, -7, -7].  This is what justifies the
	 * workaround recommended in RUBY.md.
	 */
	check(mrb, "diag.neg",	"a = 7; [0 - a, a * -1, -a, a - 14]",	0);
	check(mrb, "diag.float",	"[(1.0/3).to_s, (0.1 + 0.2).to_s, 1.0e20.to_s]",	0);
	/* shows the machine clock: a bogus date here explains any Time failure */
	check(mrb, "diag.time",	"[Time.now.to_i, Time.now.to_s]",	0);
	/*
	 * mruby-errno probe: shows whether the gem is linked and which numbers it
	 * baked in (they come from the generator host's errno.h, not from
	 * 9front).  Informational on purpose -- it prints "raised: ..." until the
	 * gem is added.
	 */
	check(mrb, "diag.errno",	"[Errno::ENOENT::Errno, Errno::EACCES::Errno, Errno::EIO::Errno]",	0);
	/* shows whether File.stat populated its ivars at all */
	check(mrb, "diag.stat",
		"st = File.stat(\"/tmp\");"
		" [st.class.to_s, st.instance_variables, st.size, st.mode]",	0);
	/* whether this file server reports "." and ".." as entries (9front: no) */
	check(mrb, "diag.dir",
		"d = \"/tmp/port9.dd\"; Dir.rmdir(d) if Dir.exist?(d); Dir.mkdir(d);"
		" e = Dir.entries(d); c = Dir.children(d); Dir.rmdir(d);"
		" [e.size, e.include?(\".\"), c.size]",	0);
	/*
	 * mruby's own string->float parser is off by one ulp for some inputs:
	 * "0.3" is computed as 3.0 * 1e-1 = 0.30000000000000004, which is also
	 * what 0.1 + 0.2 gives, so those two compare equal while the correctly
	 * rounded "0.3" would not.  Platform-independent; shown here so nobody
	 * blames the port.  A correct platform prints
	 *     [true, true, true, false, false]
	 * and the 4th/5th entries being false is the honest answer.
	 */
	check(mrb, "diag.fparse",
		"[\"0.1\".to_f == 0.1, \"0.2\".to_f == 0.2, \"0.3\".to_f == 0.3,"
		" 0.1 + 0.2 == 0.3, 0.1 + 0.2 == \"0.3\".to_f]",	0);

	mrb_close(mrb);
	print("\n%d cases, %d failed\n", ncase, nfail);
	return nfail != 0;
}

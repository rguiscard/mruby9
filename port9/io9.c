/*
 * port9/io9.c -- a small IO/File layer, written for 9front rather than
 * ported from mruby-io.
 *
 * Why not mruby-io: it needs a POSIX HAL (hal-posix-io) that native 9front
 * libc cannot satisfy -- no fcntl, select, ftruncate, fsync, symlink, umask,
 * rename, chmod, mkdir, lstat; open() takes no mode (create() does); errors
 * are strings, not errno.  See PORTING.md section 7.4 for the full table.
 * This file exposes the subset that maps cleanly onto open/create/read/write/
 * seek/dirstat/remove, and says so where it differs from Ruby.
 *
 * Step 1 (this file): Kernel#puts/print/p, $stdout/$stderr, IO on an fd,
 * IO.open, and File.read/write/exist?/size/file?/directory?/delete.
 * Still missing on purpose: IO#gets/each_line/seek/pos/eof?, File::Stat,
 * IO.select, read_nonblock -- see PORTING.md section 7.2.
 *
 * Deliberate differences from CRuby, all documented in PORTING.md:
 *   - writes are unbuffered (write(2)), so #flush and #sync are no-ops;
 *   - "a" mode is not atomic: 9front has no O_APPEND, so we seek to the end
 *     once at open time;
 *   - no select/poll, so nothing waits on more than one fd.
 */
#include <u.h>
#include <libc.h>
#include <stdio.h>	/* 9front declares SEEK_SET/CUR/END here, not in libc.h */
#include "mruby.h"
#include "port9.h"

static struct RClass *io_class;
static struct RClass *ioerror_class;

/* ---------------------------------------------------------------- helpers */

static mrb_sym
fd_sym(mrb_state *mrb)
{
	return mrb_intern_lit(mrb, "@fd");
}

/*
 * The fd lives in @fd as a Fixnum, -1 once closed.  A plain iv keeps GC and
 * finalisation out of it: 9front has no need for a data-type destructor when
 * the descriptor is just an integer.
 */
static mrb_int
io_fd(mrb_state *mrb, mrb_value self)
{
	mrb_value v;

	v = mrb_iv_get(mrb, self, fd_sym(mrb));
	if(!mrb_fixnum_p(v))
		return -1;
	return mrb_integer(v);
}

static void
sys_fail(mrb_state *mrb, const char *what)
{
	mrb9_seterrno();
	mrb_sys_fail(mrb, what);
}

static void
raise_closed(mrb_state *mrb)
{
	mrb_raise(mrb, ioerror_class, "closed stream");
}

static mrb_value
read_all(mrb_state *mrb, int fd, mrb_int limit)
{
	char buf[4096];
	mrb_value s;
	mrb_int total, want;
	long n;

	s = mrb_str_new(mrb, 0, 0);
	total = 0;
	for(;;){
		want = sizeof buf;
		if(limit >= 0 && limit - total < want)
			want = limit - total;
		if(want <= 0)
			break;
		n = read(fd, buf, want);
		if(n < 0){
			mrb9_seterrno();
			mrb_sys_fail(mrb, "read");
		}
		if(n == 0)
			break;
		mrb_str_cat(mrb, s, buf, n);
		total += n;
		if(limit >= 0 && total >= limit)
			break;
	}
	return s;
}

static mrb_int
write_all(mrb_state *mrb, int fd, mrb_value s)
{
	char *p;
	mrb_int len, off;
	long n;

	p = RSTRING_PTR(s);
	len = RSTRING_LEN(s);
	off = 0;
	while(off < len){
		n = write(fd, p + off, len - off);
		if(n <= 0){
			mrb9_seterrno();
			mrb_sys_fail(mrb, "write");
		}
		off += n;
	}
	return len;
}

/* --------------------------------------------------------------- IO class */

static mrb_value
io_initialize(mrb_state *mrb, mrb_value self)
{
	mrb_int fd;

	mrb_get_args(mrb, "i", &fd);
	mrb_iv_set(mrb, self, fd_sym(mrb), mrb_fixnum_value(fd));
	return self;
}

static mrb_value
io_fileno(mrb_state *mrb, mrb_value self)
{
	return mrb_fixnum_value(io_fd(mrb, self));
}

static mrb_value
io_closed_p(mrb_state *mrb, mrb_value self)
{
	return mrb_bool_value(io_fd(mrb, self) < 0);
}

static mrb_value
io_write(mrb_state *mrb, mrb_value self)
{
	mrb_value obj, s;
	mrb_int fd, n;

	mrb_get_args(mrb, "o", &obj);
	s = mrb_obj_as_string(mrb, obj);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	n = write_all(mrb, fd, s);
	return mrb_fixnum_value(n);
}

static mrb_value
io_read(mrb_state *mrb, mrb_value self)
{
	mrb_value len, s;
	mrb_int fd;

	len = mrb_nil_value();
	mrb_get_args(mrb, "|o", &len);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	if(mrb_nil_p(len))
		return read_all(mrb, fd, -1);
	s = read_all(mrb, fd, mrb_as_int(mrb, len));
	if(RSTRING_LEN(s) == 0)
		return mrb_nil_value();		/* EOF, like Ruby */
	return s;
}

static mrb_value
io_close(mrb_state *mrb, mrb_value self)
{
	mrb_int fd;

	fd = io_fd(mrb, self);
	if(fd >= 0){
		if(close(fd) < 0)
			sys_fail(mrb, "close");
		mrb_iv_set(mrb, self, fd_sym(mrb), mrb_fixnum_value(-1));
	}
	return mrb_nil_value();
}

/*
 * IO.__open(path, mode) -- the C half of IO.open.  The block form lives in
 * the Ruby sugar below so that it can use begin/ensure.
 */
static mrb_value
io_s_open(mrb_state *mrb, mrb_value cls)
{
	mrb_value path, mode, argv[1];
	char *p, *m;
	int fd, flags, createit, append;

	mode = mrb_nil_value();
	mrb_get_args(mrb, "S|o", &path, &mode);
	m = mrb_nil_p(mode) ? "r" : mrb_str_to_cstr(mrb, mode);

	flags = -1;
	createit = 0;
	append = 0;
	if(strcmp(m, "r") == 0)
		flags = OREAD;
	else if(strcmp(m, "r+") == 0)
		flags = ORDWR;
	else if(strcmp(m, "w") == 0){
		flags = OWRITE;
		createit = 1;
	}
	else if(strcmp(m, "w+") == 0){
		flags = ORDWR;
		createit = 1;
	}
	else if(strcmp(m, "a") == 0){
		flags = OWRITE;
		createit = 1;
		append = 1;
	}
	else if(strcmp(m, "a+") == 0){
		flags = ORDWR;
		createit = 1;
		append = 1;
	}
	if(flags < 0)
		mrb_raise(mrb, E_ARGUMENT_ERROR, "bad open mode");

	/* last mruby call before the syscall: p must not be invalidated */
	p = mrb_str_to_cstr(mrb, path);
	if(append){
		/* no O_APPEND on 9front: open, else create, then seek to end */
		fd = open(p, flags);
		if(fd < 0)
			fd = create(p, flags, 0666);
		if(fd >= 0)
			seek(fd, 0, SEEK_END);
	}
	else if(createit)
		fd = create(p, flags, 0666);
	else
		fd = open(p, flags);
	if(fd < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}

	argv[0] = mrb_fixnum_value(fd);
	return mrb_obj_new(mrb, io_class, 1, argv);
}

/* ------------------------------------------------------------- File class */

/* dirstat() allocates; returns NULL and leaves errstr set on failure */
static Dir*
stat_or_fail(mrb_state *mrb, char *p)
{
	Dir *d;

	d = dirstat(p);
	if(d == NULL){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}
	return d;
}

static mrb_value
file_s_read(mrb_state *mrb, mrb_value cls)
{
	mrb_value path, s;
	char *p;
	int fd;

	mrb_get_args(mrb, "S", &path);
	p = mrb_str_to_cstr(mrb, path);
	fd = open(p, OREAD);
	if(fd < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}
	s = read_all(mrb, fd, -1);
	close(fd);
	return s;
}

static mrb_value
file_s_write(mrb_state *mrb, mrb_value cls)
{
	mrb_value path, obj, s;
	char *p;
	int fd, n;

	mrb_get_args(mrb, "So", &path, &obj);
	s = mrb_obj_as_string(mrb, obj);
	p = mrb_str_to_cstr(mrb, path);
	fd = create(p, OWRITE, 0666);
	if(fd < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}
	n = write_all(mrb, fd, s);
	close(fd);
	return mrb_fixnum_value(n);
}

static mrb_value
file_s_exist_p(mrb_state *mrb, mrb_value cls)
{
	mrb_value path;
	Dir *d;

	mrb_get_args(mrb, "S", &path);
	d = dirstat(mrb_str_to_cstr(mrb, path));
	if(d == NULL)
		return mrb_false_value();
	free(d);
	return mrb_true_value();
}

static mrb_value
file_s_size(mrb_state *mrb, mrb_value cls)
{
	mrb_value path;
	Dir *d;
	mrb_int n;

	mrb_get_args(mrb, "S", &path);
	d = stat_or_fail(mrb, mrb_str_to_cstr(mrb, path));
	n = d->length;
	free(d);
	return mrb_fixnum_value(n);
}

static mrb_value
file_s_file_p(mrb_state *mrb, mrb_value cls)
{
	mrb_value path;
	Dir *d;
	int r;

	mrb_get_args(mrb, "S", &path);
	d = dirstat(mrb_str_to_cstr(mrb, path));
	if(d == NULL)
		return mrb_false_value();
	r = (d->mode & DMDIR) == 0;
	free(d);
	return mrb_bool_value(r);
}

static mrb_value
file_s_directory_p(mrb_state *mrb, mrb_value cls)
{
	mrb_value path;
	Dir *d;
	int r;

	mrb_get_args(mrb, "S", &path);
	d = dirstat(mrb_str_to_cstr(mrb, path));
	if(d == NULL)
		return mrb_false_value();
	r = (d->mode & DMDIR) != 0;
	free(d);
	return mrb_bool_value(r);
}

static mrb_value
file_s_delete(mrb_state *mrb, mrb_value cls)
{
	mrb_value path;
	char *p;

	mrb_get_args(mrb, "S", &path);
	p = mrb_str_to_cstr(mrb, path);
	if(remove(p) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}
	return mrb_nil_value();
}

/* ------------------------------------------------------------ Ruby sugar */

/*
 * Loaded once with mrb_load_string().  The compiler is already linked (hello
 * uses mrb_load_string), so this costs one small parse at startup and keeps
 * the argument handling where it belongs -- in Ruby.
 */
static const char io_sugar[] =
"class IO\n"
"  def print(*args)\n"
"    args.each { |a| write(a.to_s) }\n"
"    nil\n"
"  end\n"
"\n"
"  def puts(*args)\n"
"    if args.empty?\n"
"      write(\"\\n\")\n"
"      return nil\n"
"    end\n"
"    args.each do |a|\n"
"      if a.is_a?(Array)\n"
"        puts(*a)\n"
"      else\n"
"        s = a.nil? ? \"\" : a.to_s\n"
"        write(s)\n"
"        write(\"\\n\") unless s.end_with?(\"\\n\")\n"
"      end\n"
"    end\n"
"    nil\n"
"  end\n"
"\n"
"  def <<(s)\n"
"    write(s.to_s)\n"
"    self\n"
"  end\n"
"\n"
"  # 9front writes are unbuffered, so these are honest no-ops\n"
"  def sync; true; end\n"
"  def sync=(v); v; end\n"
"  def flush; self; end\n"
"\n"
"  def self.open(path, mode = \"r\", &blk)\n"
"    io = __open(path, mode)\n"
"    return io if blk.nil?\n"
"    begin\n"
"      blk.call(io)\n"
"    ensure\n"
"      io.close\n"
"    end\n"
"  end\n"
"end\n"
"\n"
"class File\n"
"  def self.open(path, mode = \"r\", &blk)\n"
"    IO.open(path, mode, &blk)\n"
"  end\n"
"end\n"
"\n"
"module Kernel\n"
"  def puts(*args)\n"
"    $stdout.puts(*args)\n"
"  end\n"
"\n"
"  def print(*args)\n"
"    $stdout.print(*args)\n"
"  end\n"
"\n"
"  def p(*args)\n"
"    args.each do |a|\n"
"      $stdout.write(a.inspect)\n"
"      $stdout.write(\"\\n\")\n"
"    end\n"
"    return nil if args.empty?\n"
"    args.size == 1 ? args[0] : args\n"
"  end\n"
"end\n";

void
mrb9_io_init(mrb_state *mrb)
{
	mrb_value argv[1];
	struct RClass *file_class;

	ioerror_class = mrb_define_class(mrb, "IOError", E_STANDARD_ERROR);
	mrb_define_class(mrb, "EOFError", ioerror_class);

	io_class = mrb_define_class(mrb, "IO", mrb->object_class);
	mrb_define_method(mrb, io_class, "initialize", io_initialize, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, io_class, "fileno", io_fileno, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "to_i", io_fileno, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "closed?", io_closed_p, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "write", io_write, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, io_class, "read", io_read, MRB_ARGS_OPT(1));
	mrb_define_method(mrb, io_class, "close", io_close, MRB_ARGS_NONE());
	mrb_define_class_method(mrb, io_class, "__open", io_s_open,
		MRB_ARGS_REQ(1) | MRB_ARGS_OPT(1));

	file_class = mrb_define_class(mrb, "File", io_class);
	mrb_define_class_method(mrb, file_class, "read", file_s_read, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "write", file_s_write, MRB_ARGS_REQ(2));
	mrb_define_class_method(mrb, file_class, "exist?", file_s_exist_p, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "exists?", file_s_exist_p, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "size", file_s_size, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "file?", file_s_file_p, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "directory?", file_s_directory_p, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "delete", file_s_delete, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, file_class, "unlink", file_s_delete, MRB_ARGS_REQ(1));

	/*
	 * The sugar must run before $stdout is needed.  If it fails to compile
	 * (only possible if this file is edited badly), say so and carry on with
	 * the C methods rather than aborting the VM.
	 */
	mrb_load_string(mrb, io_sugar);
	if(mrb->exc){
		mrb_print_error(mrb);
		mrb->exc = 0;
	}

	argv[0] = mrb_fixnum_value(1);
	mrb_gv_set(mrb, mrb_intern_lit(mrb, "$stdout"),
		mrb_obj_new(mrb, io_class, 1, argv));
	argv[0] = mrb_fixnum_value(2);
	mrb_gv_set(mrb, mrb_intern_lit(mrb, "$stderr"),
		mrb_obj_new(mrb, io_class, 1, argv));
}

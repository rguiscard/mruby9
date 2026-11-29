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
static struct RClass *file_class;
static struct RClass *stat_class;

/* ---------------------------------------------------------------- helpers */

static mrb_sym
fd_sym(mrb_state *mrb)
{
	return mrb_intern_lit(mrb, "@fd");
}

/*
 * @buf holds bytes read from the descriptor but not yet consumed by gets(),
 * eof?() or read().  Without it gets() would have to read one byte per
 * syscall, which on 9front means a round trip to the file server each time.
 */
static mrb_sym
buf_sym(mrb_state *mrb)
{
	return mrb_intern_lit(mrb, "@buf");
}

static mrb_value
io_buf(mrb_state *mrb, mrb_value self)
{
	mrb_value b;

	b = mrb_iv_get(mrb, self, buf_sym(mrb));
	if(!mrb_string_p(b)){
		b = mrb_str_new_lit(mrb, "");
		mrb_iv_set(mrb, self, buf_sym(mrb), b);
	}
	return b;
}

static void
buf_set(mrb_state *mrb, mrb_value self, mrb_value b)
{
	mrb_iv_set(mrb, self, buf_sym(mrb), b);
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
	buf_set(mrb, self, mrb_str_new_lit(mrb, ""));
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
	mrb_value len, buf, out;
	mrb_int fd, want, have, take;

	len = mrb_nil_value();
	mrb_get_args(mrb, "|o", &len);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	buf = io_buf(mrb, self);
	have = RSTRING_LEN(buf);

	if(mrb_nil_p(len)){
		out = mrb_str_new(mrb, RSTRING_PTR(buf), have);
		buf_set(mrb, self, mrb_str_new_lit(mrb, ""));
		mrb_str_cat_str(mrb, out, read_all(mrb, fd, -1));
		return out;
	}
	want = mrb_as_int(mrb, len);
	if(want < 0)
		mrb_raise(mrb, E_ARGUMENT_ERROR, "negative length");
	take = have < want ? have : want;
	out = mrb_str_new(mrb, RSTRING_PTR(buf), take);
	buf_set(mrb, self, mrb_str_substr(mrb, buf, take, have - take));
	if(take < want)
		mrb_str_cat_str(mrb, out, read_all(mrb, fd, want - take));
	if(RSTRING_LEN(out) == 0)
		return mrb_nil_value();		/* EOF, like Ruby */
	return out;
}

/*
 * Returns the index just past the separator, or -1.  An empty separator is
 * treated as "no separator", i.e. read to EOF; Ruby's paragraph mode
 * (gets("")) is not implemented.
 */
static mrb_int
find_sep(char *s, mrb_int n, char *sep, mrb_int slen)
{
	mrb_int i;

	if(slen <= 0)
		return -1;
	for(i = 0; i + slen <= n; i++)
		if(memcmp(s + i, sep, slen) == 0)
			return i + slen;
	return -1;
}

static mrb_value
io_gets(mrb_state *mrb, mrb_value self)
{
	mrb_value sep, buf, line, rest;
	mrb_int fd, n, idx, slen;
	char tmp[4096];
	long r;

	sep = mrb_nil_value();
	mrb_get_args(mrb, "|o", &sep);
	if(mrb_nil_p(sep))
		sep = mrb_str_new_lit(mrb, "\n");
	sep = mrb_obj_as_string(mrb, sep);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);

	for(;;){
		buf = io_buf(mrb, self);
		n = RSTRING_LEN(buf);
		slen = RSTRING_LEN(sep);
		idx = find_sep(RSTRING_PTR(buf), n, RSTRING_PTR(sep), slen);
		if(idx >= 0){
			/* line first: buf is still the ivar, so it cannot be collected */
			line = mrb_str_substr(mrb, buf, 0, idx);
			rest = mrb_str_substr(mrb, buf, idx, n - idx);
			buf_set(mrb, self, rest);
			return line;
		}
		r = read(fd, tmp, sizeof tmp);
		if(r < 0){
			mrb9_seterrno();
			mrb_sys_fail(mrb, "gets");
		}
		if(r == 0){
			if(n == 0)
				return mrb_nil_value();	/* EOF */
			line = buf;
			buf_set(mrb, self, mrb_str_new_lit(mrb, ""));
			return line;
		}
		mrb_str_cat(mrb, buf, tmp, r);
	}
}

static mrb_value
io_eof_p(mrb_state *mrb, mrb_value self)
{
	mrb_value buf;
	mrb_int fd;
	char c;
	long r;

	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	buf = io_buf(mrb, self);
	if(RSTRING_LEN(buf) > 0)
		return mrb_false_value();
	r = read(fd, &c, 1);
	if(r < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "eof?");
	}
	if(r == 0)
		return mrb_true_value();
	mrb_str_cat(mrb, buf, &c, 1);		/* keep it for gets()/read() */
	return mrb_false_value();
}

static mrb_value
io_seek(mrb_state *mrb, mrb_value self)
{
	mrb_value buf;
	mrb_int off, whence, fd;

	whence = SEEK_SET;
	mrb_get_args(mrb, "i|i", &off, &whence);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	buf = io_buf(mrb, self);
	if(whence == SEEK_CUR)
		off -= RSTRING_LEN(buf);	/* fd is ahead by the unread bytes */
	if(seek(fd, off, whence) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "seek");
	}
	buf_set(mrb, self, mrb_str_new_lit(mrb, ""));
	return mrb_fixnum_value(0);
}

static mrb_value
io_pos(mrb_state *mrb, mrb_value self)
{
	mrb_value buf;
	mrb_int fd;
	vlong cur;

	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	cur = seek(fd, 0, SEEK_CUR);
	if(cur < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "pos");
	}
	buf = io_buf(mrb, self);
	return mrb_fixnum_value(cur - RSTRING_LEN(buf));
}

static mrb_value
io_pos_set(mrb_state *mrb, mrb_value self)
{
	mrb_int n, fd;

	mrb_get_args(mrb, "i", &n);
	fd = io_fd(mrb, self);
	if(fd < 0)
		raise_closed(mrb);
	if(seek(fd, n, SEEK_SET) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "pos=");
	}
	buf_set(mrb, self, mrb_str_new_lit(mrb, ""));
	return mrb_fixnum_value(n);
}

static mrb_value
io_close(mrb_state *mrb, mrb_value self)
{
	mrb_int fd;

	fd = io_fd(mrb, self);
	if(fd >= 0){
		if(close(fd) < 0)
			mrb9_sys_fail(mrb, "close");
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

/*
 * File.stat -- what 9P actually provides.  Dir has no ctime, its uid/gid are
 * strings rather than numbers, and its mode is Plan 9's (DMDIR et al), not
 * POSIX st_mode.  The Ruby side turns these ivars into File::Stat methods;
 * see PORTING.md 7.5 for the field mapping and the honest gaps.
 */
static mrb_value
file_s_stat(mrb_state *mrb, mrb_value cls)
{
	mrb_value path, st;
	Dir *d;
	char *p;

	mrb_get_args(mrb, "S", &path);
	p = mrb_str_to_cstr(mrb, path);
	d = dirstat(p);
	if(d == NULL){
		mrb9_seterrno();
		mrb_sys_fail(mrb, p);
	}
	/*
	 * Allocate directly rather than mrb_obj_new(): File::Stat has no
	 * initialize, so calling it buys nothing and adds a way to fail.
	 */
	st = mrb_obj_value(mrb_obj_alloc(mrb, MRB_TT_OBJECT, stat_class));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@size"), mrb_fixnum_value(d->length));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@mode"), mrb_fixnum_value(d->mode));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@mtime"), mrb_fixnum_value(d->mtime));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@atime"), mrb_fixnum_value(d->atime));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@ino"), mrb_fixnum_value(d->qid.path));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@dev"), mrb_fixnum_value(d->dev));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@uid"), mrb_str_new_cstr(mrb, d->uid));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@gid"), mrb_str_new_cstr(mrb, d->gid));
	mrb_iv_set(mrb, st, mrb_intern_lit(mrb, "@ftype"),
		(d->mode & DMDIR) ? mrb_str_new_lit(mrb, "dir")
		                  : mrb_str_new_lit(mrb, "file"));
	free(d);
	return st;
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
"  def readline(*args)\n"
"    l = gets(*args)\n"
"    raise EOFError, \"end of file reached\" if l.nil?\n"
"    l\n"
"  end\n"
"\n"
"  def each_line(sep = \"\\n\")\n"
"    return to_enum(:each_line, sep) unless block_given?\n"
"    while (l = gets(sep))\n"
"      yield l\n"
"    end\n"
"    self\n"
"  end\n"
"  alias each each_line\n"
"\n"
"  def lines(*args)\n"
"    a = []\n"
"    each_line(*args) { |l| a << l }\n"
"    a\n"
"  end\n"
"  alias readlines lines\n"
"\n"
"  def each_byte\n"
"    return to_enum(:each_byte) unless block_given?\n"
"    while (s = read(4096))\n"
"      s.each_byte { |b| yield b }\n"
"    end\n"
"    self\n"
"  end\n"
"\n"
"  def rewind\n"
"    seek(0)\n"
"  end\n"
"  alias tell pos\n"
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
"\n"
"  def self.readlines(path, *args)\n"
"    IO.open(path, \"r\") { |f| f.readlines(*args) }\n"
"  end\n"
"\n"
"  def self.foreach(path, *args, &blk)\n"
"    IO.open(path, \"r\") { |f| f.each_line(*args, &blk) }\n"
"  end\n"
"\n"
"  def self.mtime(path); stat(path).mtime; end\n"
"  def self.atime(path); stat(path).atime; end\n"
"  def self.zero?(path); stat(path).size == 0; end\n"
"\n"
"  class Stat\n"
"    attr_reader :size, :mode, :ino, :dev, :uid, :gid\n"
"\n"
"    # Integer seconds from Dir; wrap in Time when mruby-time is linked.\n"
"    # Not defined?(Time): mruby's defined? is a stub (codegen_defined emits\n"
"    # OP_LOADNIL and nothing else), so it is always nil and callers would\n"
"    # silently get the raw Integer.\n"
"    def mtime; Object.const_defined?(:Time) ? Time.at(@mtime) : @mtime; end\n"
"    def atime; Object.const_defined?(:Time) ? Time.at(@atime) : @atime; end\n"
"\n"
"    # Plan 9 mode bits (DMDIR et al), not POSIX st_mode -- see PORTING.md 7.5\n"
"    def file?;      @ftype == \"file\"; end\n"
"    def directory?; @ftype == \"dir\";  end\n"
"    def symlink?;   false;             end\n"
"    def ftype;      @ftype;            end\n"
"    def nlink;      1;                 end\n"
"    def zero?;      @size == 0;        end\n"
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

	ioerror_class = mrb_define_class(mrb, "IOError", E_STANDARD_ERROR);
	mrb_define_class(mrb, "EOFError", ioerror_class);

	io_class = mrb_define_class(mrb, "IO", mrb->object_class);
	mrb_define_method(mrb, io_class, "initialize", io_initialize, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, io_class, "fileno", io_fileno, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "to_i", io_fileno, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "closed?", io_closed_p, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "write", io_write, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, io_class, "read", io_read, MRB_ARGS_OPT(1));
	mrb_define_method(mrb, io_class, "gets", io_gets, MRB_ARGS_OPT(1));
	mrb_define_method(mrb, io_class, "eof?", io_eof_p, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "seek", io_seek, MRB_ARGS_ARG(1,1));
	mrb_define_method(mrb, io_class, "pos", io_pos, MRB_ARGS_NONE());
	mrb_define_method(mrb, io_class, "pos=", io_pos_set, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, io_class, "close", io_close, MRB_ARGS_NONE());
	mrb_define_class_method(mrb, io_class, "__open", io_s_open,
		MRB_ARGS_REQ(1) | MRB_ARGS_OPT(1));

	/* same values as Plan 9's seek(2); exposed for Ruby code that names them */
	mrb_define_const(mrb, io_class, "SEEK_SET", mrb_fixnum_value(SEEK_SET));
	mrb_define_const(mrb, io_class, "SEEK_CUR", mrb_fixnum_value(SEEK_CUR));
	mrb_define_const(mrb, io_class, "SEEK_END", mrb_fixnum_value(SEEK_END));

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
	mrb_define_class_method(mrb, file_class, "stat", file_s_stat, MRB_ARGS_REQ(1));

	stat_class = mrb_define_class_under(mrb, file_class, "Stat", mrb->object_class);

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

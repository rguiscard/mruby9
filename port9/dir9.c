/*
 * port9/dir9.c -- Dir for 9front.
 *
 * mruby 4.1.1 dropped the mruby-dir gem from the default gems, so Dir is
 * supplied here the same way io9.c supplies IO/File: directly over 9front's
 * own calls, with no POSIX HAL in between.
 *
 *	open(2) + dirread(2)	entries, read, each, rewind, seek, tell
 *	dirstat(2)		exist?, the directory check in new/open
 *	create(2) / remove(2)	mkdir, rmdir/delete/unlink
 *	getwd(2) / chdir(2)	pwd/getwd, chdir (with or without a block)
 *
 * Differences from CRuby, all forced by 9P:
 *
 *   - 9front never reports "." and "..": they are path syntax, resolved by
 *     the kernel's walk, not directory entries (the file servers even refuse
 *     to create them).  So entries() and children() return the same list and
 *     empty?() simply asks whether the directory has any entry at all.
 *   - chroot() has no 9P equivalent (a namespace is built with bind/mount,
 *     not a process-wide root); it raises NotImplementedError.
 *   - Dir.foreach without a block raises LocalJumpError: mruby has no
 *     Enumerator unless mruby-enum is linked.
 *   - Dir#seek/Dir#tell use an entry count, not an opaque cookie.  9front
 *     directory offsets are byte positions in a packed Dir stream, so a
 *     POSIX-style cookie would not be portable anyway; rewind-and-skip is
 *     O(n), which is what these methods need, not a hot path.
 *
 * Call after mrb9_io_init(): a read on a closed directory then raises
 * IOError (as in the gem); without it, RuntimeError is used instead.
 */
#include <u.h>
#include <libc.h>
#include <stdio.h>		/* 9front declares SEEK_SET here, not in libc.h */
#include <errno.h>		/* ENOTDIR for the non-directory check */
#include "mruby.h"
#include "port9.h"

static struct RClass *dir_class;
static struct RClass *dir_ioerror;

typedef struct DirHandle DirHandle;
struct DirHandle {
	int	fd;
	int	closed;
	Dir	*batch;		/* current dirread() batch, freed before refill */
	long	n;		/* entries in batch */
	long	i;		/* next index to hand out */
	long	total;		/* entries handed out since open/rewind */
	char	*path;
};

static void
dir_free(mrb_state *mrb, void *p)
{
	DirHandle *h = p;

	(void)mrb;
	if(h == NULL)
		return;
	if(!h->closed && h->fd >= 0)
		close(h->fd);
	free(h->batch);
	free(h->path);
	free(h);
}

static const mrb_data_type dir_type = {
	"Dir", dir_free,
};

static DirHandle*
dir_handle(mrb_state *mrb, mrb_value self)
{
	return DATA_GET_PTR(mrb, self, &dir_type, DirHandle);
}

static int
dir_dotname(const char *n)
{
	return strcmp(n, ".") == 0 || strcmp(n, "..") == 0;
}

static DirHandle*
dir_open_handle(mrb_state *mrb, char *path)
{
	DirHandle *h;
	Dir *st;

	st = dirstat(path);
	if(st == NULL){
		mrb9_seterrno();
		mrb_sys_fail(mrb, path);
	}
	if((st->mode & DMDIR) == 0){
		free(st);
		errno = ENOTDIR;
		mrb_sys_fail(mrb, path);
	}
	free(st);

	h = malloc(sizeof *h);
	if(h == NULL)
		mrb_raise(mrb, E_RUNTIME_ERROR, "out of memory");
	memset(h, 0, sizeof *h);
	h->fd = open(path, OREAD);
	if(h->fd < 0){
		free(h);
		mrb9_seterrno();
		mrb_sys_fail(mrb, path);
	}
	h->path = strdup(path);
	if(h->path == NULL){
		close(h->fd);
		free(h);
		mrb_raise(mrb, E_RUNTIME_ERROR, "out of memory");
	}
	return h;
}

static void
dir_close_handle(DirHandle *h)
{
	if(h == NULL || h->closed)
		return;
	h->closed = 1;
	if(h->fd >= 0){
		close(h->fd);
		h->fd = -1;
	}
	free(h->batch);
	h->batch = NULL;
	h->n = 0;
	h->i = 0;
	h->total = 0;
}

/* 1 = name copied to buf, 0 = end of directory; raises on error */
static int
dir_next(mrb_state *mrb, DirHandle *h, char *buf, int nbuf)
{
	Dir *ent;

	if(h->closed)
		mrb_raise(mrb, dir_ioerror, "closed directory");
	if(h->i >= h->n){
		free(h->batch);
		h->batch = NULL;
		h->n = dirread(h->fd, &h->batch);
		h->i = 0;
		if(h->n < 0){
			h->n = 0;
			mrb9_seterrno();
			mrb_sys_fail(mrb, "dirread");
		}
		if(h->n == 0){
			free(h->batch);
			h->batch = NULL;
			return 0;
		}
	}
	ent = &h->batch[h->i++];
	h->total++;
	snprint(buf, nbuf, "%s", ent->name);
	return 1;
}

static void
dir_rewind_handle(mrb_state *mrb, DirHandle *h)
{
	if(h->closed)
		mrb_raise(mrb, dir_ioerror, "closed directory");
	seek(h->fd, 0, SEEK_SET);
	free(h->batch);
	h->batch = NULL;
	h->n = 0;
	h->i = 0;
	h->total = 0;
}

static mrb_value
dir_collect(mrb_state *mrb, DirHandle *h, int skipdots)
{
	mrb_value ary;
	char name[256];

	ary = mrb_ary_new(mrb);
	while(dir_next(mrb, h, name, sizeof name)){
		if(skipdots && dir_dotname(name))
			continue;
		mrb_ary_push(mrb, ary, mrb_str_new_cstr(mrb, name));
	}
	return ary;
}

/*
 * mrb_yield() must run in a protected context when something has to happen
 * afterwards (closing the handle, restoring the working directory), otherwise
 * an exception in the block skips the cleanup.
 */
typedef struct Yield Yield;
struct Yield {
	mrb_value blk;
	mrb_value arg;
};

static mrb_value
yield_body(mrb_state *mrb, void *p)
{
	Yield *y = p;

	return mrb_yield(mrb, y->blk, y->arg);
}

static mrb_value
yield_protected(mrb_state *mrb, mrb_value blk, mrb_value arg, mrb_bool *err)
{
	Yield y;

	y.blk = blk;
	y.arg = arg;
	return mrb_protect_error(mrb, yield_body, &y, err);
}

/* ------------------------------------------------------- class methods */

/*
 * The class methods work on a real Dir object rather than a bare handle, so
 * that an exception in the middle of a directory walk (dirread error, a
 * block raising in foreach) leaves the fd to the object's dfree instead of
 * leaking it: the mrb_value is a live C local, which mruby's conservative GC
 * scans.
 */
static mrb_value
dir_new_object(mrb_state *mrb, char *path)
{
	mrb_value p;

	p = mrb_str_new_cstr(mrb, path);
	return mrb_obj_new(mrb, dir_class, 1, &p);
}

static mrb_value
dir_s_open(mrb_state *mrb, mrb_value self)
{
	char *path;
	mrb_value blk, obj, r;
	mrb_bool err;

	(void)self;
	mrb_get_args(mrb, "z&", &path, &blk);
	obj = dir_new_object(mrb, path);
	if(mrb_nil_p(blk))
		return obj;
	r = yield_protected(mrb, blk, obj, &err);
	dir_close_handle(dir_handle(mrb, obj));
	if(err)
		mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
	return r;
}

static mrb_value
dir_s_entries(mrb_state *mrb, mrb_value self)
{
	mrb_value obj, ary;
	char *path;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	obj = dir_new_object(mrb, path);
	ary = dir_collect(mrb, dir_handle(mrb, obj), 0);
	dir_close_handle(dir_handle(mrb, obj));
	return ary;
}

static mrb_value
dir_s_children(mrb_state *mrb, mrb_value self)
{
	mrb_value obj, ary;
	char *path;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	obj = dir_new_object(mrb, path);
	ary = dir_collect(mrb, dir_handle(mrb, obj), 1);
	dir_close_handle(dir_handle(mrb, obj));
	return ary;
}

static mrb_value
dir_s_foreach(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	char *path;
	char name[256];
	mrb_value blk, obj;

	(void)self;
	mrb_get_args(mrb, "z&", &path, &blk);
	if(mrb_nil_p(blk))
		mrb_raise(mrb, E_LOCALJUMP_ERROR, "no block given");
	obj = dir_new_object(mrb, path);
	h = dir_handle(mrb, obj);
	while(dir_next(mrb, h, name, sizeof name))
		mrb_yield(mrb, blk, mrb_str_new_cstr(mrb, name));
	dir_close_handle(h);
	return mrb_nil_value();
}

static mrb_value
dir_s_empty_p(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	char *path;
	char name[256];
	mrb_value obj;
	mrb_bool r;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	obj = dir_new_object(mrb, path);
	h = dir_handle(mrb, obj);
	r = TRUE;
	while(dir_next(mrb, h, name, sizeof name))
		if(!dir_dotname(name)){
			r = FALSE;
			break;
		}
	dir_close_handle(h);
	return mrb_bool_value(r);
}

static mrb_value
dir_s_exist_p(mrb_state *mrb, mrb_value self)
{
	Dir *st;
	char *path;
	mrb_bool r;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	r = FALSE;
	st = dirstat(path);
	if(st != NULL){
		r = (st->mode & DMDIR) != 0;
		free(st);
	}
	return mrb_bool_value(r);
}

static mrb_value
dir_s_mkdir(mrb_state *mrb, mrb_value self)
{
	char *path;
	mrb_int mode = 0777;

	(void)self;
	mrb_get_args(mrb, "z|i", &path, &mode);
	if(create(path, OREAD, DMDIR | (mode & 0777)) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, path);
	}
	return mrb_fixnum_value(0);
}

static mrb_value
dir_s_rmdir(mrb_state *mrb, mrb_value self)
{
	char *path;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	if(remove(path) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, path);
	}
	return mrb_fixnum_value(0);
}

static mrb_value
dir_s_pwd(mrb_state *mrb, mrb_value self)
{
	char buf[512];

	(void)self;
	if(getwd(buf, sizeof buf) == NULL){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "getwd");
	}
	return mrb_str_new_cstr(mrb, buf);
}

static mrb_value
dir_s_chdir(mrb_state *mrb, mrb_value self)
{
	char *path = NULL;
	char old[512];
	mrb_value blk, r;
	mrb_bool err;

	(void)self;
	mrb_get_args(mrb, "|z&", &path, &blk);
	if(path == NULL){
		path = getenv("home");
		if(path == NULL)
			mrb_raise(mrb, E_ARGUMENT_ERROR, "HOME not set");
	}
	if(getwd(old, sizeof old) == NULL){
		mrb9_seterrno();
		mrb_sys_fail(mrb, "getwd");
	}
	if(chdir(path) < 0){
		mrb9_seterrno();
		mrb_sys_fail(mrb, path);
	}
	if(mrb_nil_p(blk))
		return mrb_fixnum_value(0);

	r = yield_protected(mrb, blk, mrb_nil_value(), &err);
	if(chdir(old) < 0 && !err){
		mrb9_seterrno();
		mrb_sys_fail(mrb, old);
	}
	if(err)
		mrb_exc_raise(mrb, mrb_obj_value(mrb->exc));
	return r;
}

static mrb_value
dir_s_chroot(mrb_state *mrb, mrb_value self)
{
	char *path;

	(void)self;
	mrb_get_args(mrb, "z", &path);
	(void)path;
	mrb_raise(mrb, E_NOTIMP_ERROR, "chroot is not supported on 9front");
	return mrb_nil_value();
}

/* ---------------------------------------------------- instance methods */

static mrb_value
dir_initialize(mrb_state *mrb, mrb_value self)
{
	char *path;
	DirHandle *h;

	mrb_get_args(mrb, "z", &path);
	h = dir_open_handle(mrb, path);
	mrb_data_init(self, h, &dir_type);
	return self;
}

static mrb_value
dir_read(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	char name[256];

	h = dir_handle(mrb, self);
	if(!dir_next(mrb, h, name, sizeof name))
		return mrb_nil_value();
	return mrb_str_new_cstr(mrb, name);
}

static mrb_value
dir_each(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	mrb_value blk;
	char name[256];

	mrb_get_args(mrb, "&", &blk);
	if(mrb_nil_p(blk))
		mrb_raise(mrb, E_LOCALJUMP_ERROR, "no block given");
	h = dir_handle(mrb, self);
	while(dir_next(mrb, h, name, sizeof name))
		mrb_yield(mrb, blk, mrb_str_new_cstr(mrb, name));
	return self;
}

static mrb_value
dir_each_child(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	mrb_value blk;
	char name[256];

	mrb_get_args(mrb, "&", &blk);
	if(mrb_nil_p(blk))
		mrb_raise(mrb, E_LOCALJUMP_ERROR, "no block given");
	h = dir_handle(mrb, self);
	while(dir_next(mrb, h, name, sizeof name))
		if(!dir_dotname(name))
			mrb_yield(mrb, blk, mrb_str_new_cstr(mrb, name));
	return self;
}

static mrb_value
dir_rewind(mrb_state *mrb, mrb_value self)
{
	dir_rewind_handle(mrb, dir_handle(mrb, self));
	return self;
}

static mrb_value
dir_seek(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	mrb_int pos;
	char name[256];

	mrb_get_args(mrb, "i", &pos);
	if(pos < 0)
		mrb_raise(mrb, E_ARGUMENT_ERROR, "negative position");
	h = dir_handle(mrb, self);
	dir_rewind_handle(mrb, h);
	while(h->total < (long)pos)
		if(!dir_next(mrb, h, name, sizeof name))
			break;
	return self;
}

static mrb_value
dir_tell(mrb_state *mrb, mrb_value self)
{
	return mrb_fixnum_value((mrb_int)dir_handle(mrb, self)->total);
}

static mrb_value
dir_path(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;

	h = dir_handle(mrb, self);
	if(h->path == NULL)
		return mrb_nil_value();
	return mrb_str_new_cstr(mrb, h->path);
}

static mrb_value
dir_close(mrb_state *mrb, mrb_value self)
{
	dir_close_handle(dir_handle(mrb, self));
	return mrb_nil_value();
}

static mrb_value
dir_inspect(mrb_state *mrb, mrb_value self)
{
	DirHandle *h;
	char buf[600];

	h = dir_handle(mrb, self);
	snprint(buf, sizeof buf, "#<Dir:%s>", h->path != NULL ? h->path : "");
	return mrb_str_new_cstr(mrb, buf);
}

/* ------------------------------------------------------------- init */

void
mrb9_dir_init(mrb_state *mrb)
{
	dir_class = mrb_define_class(mrb, "Dir", mrb->object_class);
	MRB_SET_INSTANCE_TT(dir_class, MRB_TT_DATA);

	dir_ioerror = mrb_class_defined(mrb, "IOError")
		? mrb_class_get(mrb, "IOError")
		: E_RUNTIME_ERROR;

	mrb_define_class_method(mrb, dir_class, "open",     dir_s_open,     MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "entries",  dir_s_entries,  MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "children", dir_s_children, MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "foreach",  dir_s_foreach,  MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "empty?",   dir_s_empty_p,  MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "exist?",   dir_s_exist_p,  MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "exists?",  dir_s_exist_p,  MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "mkdir",    dir_s_mkdir,    MRB_ARGS_ARG(1,1));
	mrb_define_class_method(mrb, dir_class, "rmdir",    dir_s_rmdir,    MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "delete",   dir_s_rmdir,    MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "unlink",   dir_s_rmdir,    MRB_ARGS_REQ(1));
	mrb_define_class_method(mrb, dir_class, "pwd",      dir_s_pwd,      MRB_ARGS_NONE());
	mrb_define_class_method(mrb, dir_class, "getwd",    dir_s_pwd,      MRB_ARGS_NONE());
	mrb_define_class_method(mrb, dir_class, "chdir",    dir_s_chdir,    MRB_ARGS_ARG(0,1));
	mrb_define_class_method(mrb, dir_class, "chroot",   dir_s_chroot,   MRB_ARGS_REQ(1));

	mrb_define_method(mrb, dir_class, "initialize", dir_initialize, MRB_ARGS_REQ(1));
	mrb_define_method(mrb, dir_class, "read",       dir_read,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "each",       dir_each,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "each_child", dir_each_child, MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "rewind",     dir_rewind,     MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "seek",       dir_seek,       MRB_ARGS_REQ(1));
	mrb_define_method(mrb, dir_class, "tell",       dir_tell,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "pos",        dir_tell,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "path",       dir_path,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "to_path",    dir_path,       MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "close",      dir_close,      MRB_ARGS_NONE());
	mrb_define_method(mrb, dir_class, "inspect",    dir_inspect,    MRB_ARGS_NONE());

	/*
	 * Like the gem (mruby-dir's mrblib): Dir includes Enumerable, so map,
	 * select, sort, ... work on top of #each.  Enumerable is part of
	 * mruby's core; the check keeps dir9.c usable without it.
	 */
	if(mrb_class_defined(mrb, "Enumerable"))
		mrb_include_module(mrb, dir_class, mrb_module_get(mrb, "Enumerable"));
}

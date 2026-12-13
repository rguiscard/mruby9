/*
 * port9/posix9.c -- POSIX directory calls that native 9front libc lacks,
 * implemented over 9front's own primitives.
 *
 * History: these were written so that mruby-dir's POSIX HAL (hal-posix-dir)
 * compiled unchanged.  4.1.1 dropped that gem and Dir is now implemented
 * natively in dir9.c, so the opendir/readdir/mkdir/... part below is no
 * longer used by the port.  It is kept because it is small and documents the
 * 9front equivalents (dirread returns a malloc'd batch, etc.); the stat
 * shims at the bottom are still used by io9.c's File.stat.
 *
 *	opendir/readdir/closedir/rewinddir   over open + dirread + seek
 *	mkdir/rmdir                          over create(DMDIR) / remove
 *	getcwd                               over getwd
 *
 * dirread() mallocs a fresh Dir array on every call and the caller frees it,
 * so DIR keeps one batch at a time and frees it before refilling -- the array
 * is invalid after the next dirread, which is exactly the trap a naive
 * wrapper falls into.
 */
#include <u.h>
#include <libc.h>
#include <dirent.h>
#include <stdio.h>	/* 9front declares SEEK_SET/CUR/END here */
#include <sys/stat.h>
#include <errno.h>
#include "mruby.h"
#include "port9.h"

struct DIR {
	int		fd;
	Dir		*batch;		/* current dirread() result */
	long		n;		/* entries in batch */
	long		i;		/* next index to return */
	long		total;		/* entries handed out since open/rewind */
	struct dirent	de;
};

DIR*
opendir(const char *name)
{
	DIR *d;
	int fd;

	fd = open((char*)name, OREAD);
	if(fd < 0){
		mrb9_seterrno();
		return NULL;
	}
	d = malloc(sizeof *d);
	if(d == NULL){
		close(fd);
		return NULL;
	}
	d->fd = fd;
	d->batch = NULL;
	d->n = 0;
	d->i = 0;
	d->total = 0;
	return d;
}

struct dirent*
readdir(DIR *d)
{
	Dir *ent;

	if(d == NULL)
		return NULL;
	if(d->i >= d->n){
		if(d->batch != NULL){
			free(d->batch);
			d->batch = NULL;
		}
		d->n = dirread(d->fd, &d->batch);
		if(d->n < 0)
			mrb9_seterrno();
		d->i = 0;
		if(d->n <= 0){
			if(d->batch != NULL){
				free(d->batch);
				d->batch = NULL;
			}
			d->n = 0;
			return NULL;
		}
	}
	ent = &d->batch[d->i++];
	d->total++;
	memset(&d->de, 0, sizeof d->de);
	d->de.d_ino = ent->qid.path;
	d->de.d_off = ent->qid.vers;
	d->de.d_type = (ent->mode & DMDIR) ? DT_DIR : DT_REG;
	d->de.d_reclen = sizeof d->de;
	snprint(d->de.d_name, sizeof d->de.d_name, "%s", ent->name);
	return &d->de;
}

void
rewinddir(DIR *d)
{
	if(d == NULL)
		return;
	if(d->batch != NULL){
		free(d->batch);
		d->batch = NULL;
	}
	d->n = 0;
	d->i = 0;
	d->total = 0;
	seek(d->fd, 0, SEEK_SET);
}

int
closedir(DIR *d)
{
	int r;

	if(d == NULL)
		return -1;
	if(d->batch != NULL)
		free(d->batch);
	r = close(d->fd);
	free(d);
	return r;
}

int
mkdir(const char *path, mode_t mode)
{
	if(create((char*)path, OREAD, DMDIR | (mode & 0777)) < 0){
		mrb9_seterrno();
		return -1;
	}
	return 0;
}

int
rmdir(const char *path)
{
	if(remove((char*)path) < 0){
		mrb9_seterrno();
		return -1;
	}
	return 0;
}

char*
getcwd(char *buf, size_t size)
{
	return getwd(buf, (int)size);
}

/*
 * seekdir/telldir: 9front directory offsets are byte positions in a packed
 * Dir stream, so a POSIX-style cookie is not available cheaply.  Instead the
 * cookie is the number of entries handed out since open/rewind, and seekdir
 * rewinds and skips.  Correct (assuming the directory is not changing), and
 * O(n) -- which is what mruby-dir's Dir#seek/Dir#tell need, not a hot path.
 */
void
seekdir(DIR *d, long pos)
{
	struct dirent *de;

	if(d == NULL || pos < 0)
		return;
	rewinddir(d);
	while(d->total < pos)
		if((de = readdir(d)) == NULL)
			break;
	(void)de;
}

long
telldir(DIR *d)
{
	if(d == NULL)
		return -1;
	return d->total;
}

/*
 * chroot: 9P has no equivalent (a namespace is built with bind/mount, not a
 * process-wide root), so report it as unsupported rather than pretending.
 */
int
chroot(const char *path)
{
	(void)path;
	errno = ENOSYS;
	return -1;
}

/* ---------------------------------------------------- struct stat over Dir */

static void
dir2stat(Dir *d, struct stat *sb)
{
	memset(sb, 0, sizeof *sb);
	sb->st_dev = d->dev;
	sb->st_ino = d->qid.path;
	sb->st_mode = (d->mode & DMDIR) ? (S_IFDIR | (d->mode & 0777))
	                                : (S_IFREG | (d->mode & 0777));
	sb->st_nlink = 1;		/* 9P has no link count */
	sb->st_size = d->length;
	sb->st_blksize = 512;
	sb->st_blocks = (d->length + 511) / 512;
	sb->st_atime = d->atime;
	sb->st_mtime = d->mtime;
	sb->st_ctime = d->mtime;	/* no ctime in 9P */
}

int
mrb9_stat(const char *path, struct stat *sb)
{
	Dir *d;

	d = dirstat((char*)path);
	if(d == NULL){
		mrb9_seterrno();
		return -1;
	}
	dir2stat(d, sb);
	free(d);
	return 0;
}

/* 9P has no symbolic links, so lstat is stat */
int
mrb9_lstat(const char *path, struct stat *sb)
{
	return mrb9_stat(path, sb);
}

int
mrb9_fstat(int fd, struct stat *sb)
{
	Dir *d;

	d = dirfstat(fd);
	if(d == NULL){
		mrb9_seterrno();
		return -1;
	}
	dir2stat(d, sb);
	free(d);
	return 0;
}

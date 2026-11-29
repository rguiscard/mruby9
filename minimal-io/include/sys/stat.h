/*
 * port9/include/sys/stat.h -- <sys/stat.h> for 9front/kencc.
 *
 * Native libc has no struct stat: metadata comes from dirstat()/dirfstat(),
 * which return a Dir*.  It does have `int stat(char*, uchar*, int)' and
 * `int fstat(int, uchar*, int)' -- the raw 9P stat buffer -- with signatures
 * that POSIX code cannot use, so the POSIX shape is provided here and the
 * three names are redirected with macros *after* libc.h's prototypes (the
 * same pattern as open/fstat in sys/stat.h users and localtime in time.h).
 *
 * S_IF* values are Linux's, since that is what POSIX-flavoured gem code
 * expects to see in st_mode.
 */
#ifndef _PORT9_SYS_STAT_H
#define _PORT9_SYS_STAT_H

#include <libc.h>
#include <sys/types.h>

#define S_IFMT		0170000
#define S_IFSOCK	0140000
#define S_IFLNK		0120000
#define S_IFREG		0100000
#define S_IFBLK		0060000
#define S_IFDIR		0040000
#define S_IFCHR		0020000
#define S_IFIFO		0010000

#define S_ISUID		0004000
#define S_ISGID		0002000
#define S_ISVTX		0001000
#define S_IRWXU		0000700
#define S_IRUSR		0000400
#define S_IWUSR		0000200
#define S_IXUSR		0000100
#define S_IRWXG		0000070
#define S_IRGRP		0000040
#define S_IWGRP		0000020
#define S_IXGRP		0000010
#define S_IRWXO		0000007
#define S_IROTH		0000004
#define S_IWOTH		0000002
#define S_IXOTH		0000001

#define S_ISDIR(m)	(((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m)	(((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m)	(((m) & S_IFMT) == S_IFLNK)
#define S_ISCHR(m)	(((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m)	(((m) & S_IFMT) == S_IFBLK)
#define S_ISFIFO(m)	(((m) & S_IFMT) == S_IFIFO)
#define S_ISSOCK(m)	(((m) & S_IFMT) == S_IFSOCK)

struct stat {
	dev_t	st_dev;
	ino_t	st_ino;		/* Dir.qid.path */
	mode_t	st_mode;	/* S_IFDIR/S_IFREG | permissions */
	nlink_t	st_nlink;	/* always 1: 9P has no link count */
	uid_t	st_uid;		/* always 0: Dir.uid is a string */
	gid_t	st_gid;		/* always 0: Dir.gid is a string */
	dev_t	st_rdev;
	off_t	st_size;	/* Dir.length */
	long	st_blksize;
	long	st_blocks;
	long	st_atime;	/* Dir.atime */
	long	st_mtime;	/* Dir.mtime */
	long	st_ctime;	/* no ctime in 9P; same as mtime */
};

int	mrb9_stat(const char*, struct stat*);
int	mrb9_lstat(const char*, struct stat*);
int	mrb9_fstat(int, struct stat*);

#define stat(p, s)	mrb9_stat((p), (s))
#define lstat(p, s)	mrb9_lstat((p), (s))
#define fstat(f, s)	mrb9_fstat((f), (s))

#endif

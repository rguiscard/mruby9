/*
 * port9/include/dirent.h -- POSIX <dirent.h> for 9front/kencc.
 *
 * Native libc has no opendir/readdir/closedir: a directory is a file you
 * open and read, and dirread(fd, Dir**) hands back a malloc'd array of Dir
 * structs.  port9/posix9.c wraps that in the POSIX shape so that mruby-dir's
 * hal-posix-dir compiles unchanged.
 *
 * struct dirent mirrors the Linux layout, because that is what HAL code
 * written against POSIX expects: d_ino, d_off, d_reclen, d_type, d_name.
 * Nothing here shadows anything -- <libc.h> has none of these names.
 */
#ifndef _PORT9_DIRENT_H
#define _PORT9_DIRENT_H

#include <libc.h>
#include <sys/types.h>

#define NAMEMAX	256

struct dirent {
	uvlong		d_ino;
	uvlong		d_off;
	unsigned short	d_reclen;
	unsigned char	d_type;
	char		d_name[NAMEMAX];
};

/* Linux d_type values; hal-posix-dir may compare against these */
#define DT_UNKNOWN	0
#define DT_FIFO		1
#define DT_CHR		2
#define DT_DIR		4
#define DT_BLK		6
#define DT_REG		8
#define DT_LNK		10
#define DT_SOCK		12

typedef struct DIR DIR;

DIR*		opendir(const char*);
struct dirent*	readdir(DIR*);
int		closedir(DIR*);
void		rewinddir(DIR*);
void		seekdir(DIR*, long);
long		telldir(DIR*);

/* also missing from libc, and wanted by directory code */
int		mkdir(const char*, mode_t);
int		rmdir(const char*);
char*		getcwd(char*, size_t);

#endif

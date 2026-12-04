/*
 * netfstest.c -- drive netfs.c without libux or a window.
 *
 *	netfstest [URL] [MOUNTPOINT]
 *
 * Starts the same https service weatherhost uses, writes "get URL" to
 * ctl, then prints status and body.  It is the 9P-side counterpart of
 * httpstest.c: no mruby, no drawing, no uitree.
 */
#include <u.h>
#include <libc.h>
#include <thread.h>
#include "netfs.h"

static char*
readfile(char *path, long *np)
{
	int fd;
	char *buf, *nb;
	long n, cap, len;

	fd = open(path, OREAD);
	if(fd < 0)
		return nil;
	cap = 8192;
	len = 0;
	buf = malloc(cap + 1);
	if(buf == nil){
		close(fd);
		return nil;
	}
	for(;;){
		if(len == cap){
			cap *= 2;
			nb = realloc(buf, cap + 1);
			if(nb == nil){
				free(buf);
				close(fd);
				return nil;
			}
			buf = nb;
		}
		n = read(fd, buf + len, cap - len);
		if(n < 0){
			free(buf);
			close(fd);
			return nil;
		}
		if(n == 0)
			break;
		len += n;
	}
	close(fd);
	buf[len] = 0;
	*np = len;
	return buf;
}

void
threadmain(int argc, char **argv)
{
	char *url, *mtpt, path[256], *status, *body;
	long nstatus, nbody;
	int fd;

	url = argc > 1 ? argv[1] : "https://1.1.1.1/cdn-cgi/trace";
	mtpt = argc > 2 ? argv[2] : Netmtpt;

	if(bind("#a", "/net", MBEFORE) < 0)
		fprint(2, "netfstest: bind #a /net: %r\n");

	fprint(2, "netfstest: mount %s\n", mtpt);
	netfsstart(mtpt);

	snprint(path, sizeof path, "%s/ctl", mtpt);
	fd = create(path, OWRITE|OTRUNC, 0666);
	if(fd < 0)
		sysfatal("open %s: %r", path);
	fprint(2, "netfstest: get %s\n", url);
	if(fprint(fd, "get %s\n", url) < 0)
		sysfatal("write %s: %r", path);
	close(fd);

	snprint(path, sizeof path, "%s/status", mtpt);
	status = readfile(path, &nstatus);
	if(status == nil)
		sysfatal("read %s: %r", path);
	fprint(2, "netfstest: status: %s (%ld bytes)\n", status, nstatus);

	snprint(path, sizeof path, "%s/body", mtpt);
	body = readfile(path, &nbody);
	if(body == nil)
		sysfatal("read %s: %r", path);
	fprint(2, "netfstest: body: %ld bytes\n", nbody);
	if(write(1, body, nbody) != nbody)
		fprint(2, "netfstest: short stdout write\n");

	unmount(nil, mtpt);
	if(strncmp(status, "http ", 5) != 0)
		threadexits("fail");
	threadexits(nil);
}

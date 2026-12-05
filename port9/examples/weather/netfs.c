/*
 * netfs.c -- the weather app's https service.
 *
 * The mruby script cannot call tlsClient(): it runs in a separate process.
 * This small 9P service gives it a file interface instead:
 *
 *	ctl	write "get URL\n"	run httpsDial/httpsGet/httpsRead
 *	body	read			the response body (headers stripped)
 *	status	read			"http CODE BYTES" or "error: ..."
 *
 * The fetch runs in the ctl write handler, so when File.write returns the
 * body and status are ready.  libux's UI thread is separate, so the window
 * keeps drawing while the handshake runs.
 *
 * Only one request is kept: a new get replaces the previous body.  That is
 * enough for the script, which is sequential.
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include "netfs.h"
#include "https.h"

enum {
	Qctl = 1,
	Qbody,
	Qstatus,
	Maxbody = 1024*1024,
	Maxctl = 8192,
};

static Srv netfs;
static QLock netlk;
static char *body;
static long nbody;
static char status[256];
static char *ctlbuf;
static long nctlbuf;
static int netdebug;

static void
seterr(char *msg)
{
	qlock(&netlk);
	snprint(status, sizeof status, "error: %s", msg);
	qunlock(&netlk);
}

/*
 * Read the whole response, strip the headers, and keep the body.  The
 * status line is parsed only for the status file; the body is what the
 * script wants.
 */
static void
fetch(char *url)
{
	Https *h;
	char buf[4096], err[ERRMAX];
	char *resp, *p, *bodyp, *nb;
	long n, cap, len, blen;
	int code;

	qlock(&netlk);
	free(body);
	body = nil;
	nbody = 0;
	snprint(status, sizeof status, "error: not fetched");
	qunlock(&netlk);

	if(netdebug)
		fprint(2, "netfs: calling httpsDial\n");
	if((h = httpsDial(url, nil, nil)) == nil){
		errstr(err, sizeof err);
		seterr(err);
		return;
	}
	if(netdebug)
		fprint(2, "netfs: dialed %s\n", url);
	if(httpsGet(h) < 0){
		errstr(err, sizeof err);
		httpsClose(h);
		seterr(err);
		return;
	}
	if(netdebug)
		fprint(2, "netfs: sent request\n");

	resp = nil;
	cap = 0;
	len = 0;
	for(;;){
		n = httpsRead(h, buf, sizeof buf);
		if(netdebug)
			fprint(2, "netfs: read %ld\n", n);
		if(n < 0){
			errstr(err, sizeof err);
			httpsClose(h);
			free(resp);
			seterr(err);
			return;
		}
		if(n == 0)
			break;
		if(len + n > Maxbody){
			httpsClose(h);
			free(resp);
			seterr("response too large");
			return;
		}
		if(len + n + 1 > cap){
			cap = cap == 0 ? 8192 : cap;
			while(cap < len + n + 1)
				cap *= 2;
			nb = realloc(resp, cap);
			if(nb == nil){
				httpsClose(h);
				free(resp);
				seterr("out of memory");
				return;
			}
			resp = nb;
		}
		memmove(resp + len, buf, n);
		len += n;
		resp[len] = 0;
	}
	httpsClose(h);

	if(len == 0){
		free(resp);
		seterr("empty response");
		return;
	}

	/* The header/body separator; tolerate bare LF. */
	bodyp = nil;
	for(p = resp; p + 3 < resp + len; p++)
		if(memcmp(p, "\r\n\r\n", 4) == 0){
			bodyp = p + 4;
			break;
		}
	if(bodyp == nil)
		for(p = resp; p + 1 < resp + len; p++)
			if(p[0] == '\n' && p[1] == '\n'){
				bodyp = p + 2;
				break;
			}
	if(bodyp == nil){
		free(resp);
		seterr("no header terminator in response");
		return;
	}

	/* "HTTP/1.x CODE ..." */
	if(strncmp(resp, "HTTP/", 5) != 0){
		free(resp);
		seterr("no HTTP status line");
		return;
	}
	p = strchr(resp, ' ');
	if(p == nil || p >= bodyp){
		free(resp);
		seterr("bad HTTP status line");
		return;
	}
	code = atoi(p + 1);
	if(code < 100 || code > 999){
		free(resp);
		seterr("bad HTTP status code");
		return;
	}

	blen = len - (bodyp - resp);
	nb = malloc(blen + 1);
	if(nb == nil){
		free(resp);
		seterr("out of memory");
		return;
	}
	memmove(nb, bodyp, blen);
	nb[blen] = 0;

	qlock(&netlk);
	free(body);
	body = nb;
	nbody = blen;
	snprint(status, sizeof status, "http %d %d", code, (int)blen);
	qunlock(&netlk);
	free(resp);
}

static void
netopen(Req *r)
{
	int q;

	q = (int)(uintptr)r->fid->file->aux;
	if(netdebug)
		fprint(2, "netfs: open q=%d mode=%ux\n", q, r->ifcall.mode);
	if(q == Qctl && (r->ifcall.mode & OTRUNC)){
		qlock(&netlk);
		free(ctlbuf);
		ctlbuf = nil;
		nctlbuf = 0;
		qunlock(&netlk);
	}
	respond(r, nil);
}

static void
netread(Req *r)
{
	int q;

	q = (int)(uintptr)r->fid->file->aux;
	qlock(&netlk);
	switch(q){
	case Qctl:
		readstr(r, "get URL\n");
		break;
	case Qbody:
		readbuf(r, body != nil ? body : "", nbody);
		break;
	case Qstatus:
		readstr(r, status);
		break;
	default:
		qunlock(&netlk);
		respond(r, "bug: read");
		return;
	}
	qunlock(&netlk);
	respond(r, nil);
}

static void
processctl(char *line)
{
	char *url, *e;

	if(netdebug)
		fprint(2, "netfs: ctl %s\n", line);

	/* trim trailing CR/spaces; the newline was consumed by the caller */
	e = line + strlen(line);
	while(e > line && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'))
		*--e = 0;

	if(strncmp(line, "get ", 4) != 0){
		seterr("usage: get URL");
		return;
	}
	url = line + 4;
	while(*url == ' ' || *url == '\t')
		url++;
	if(*url == 0){
		seterr("usage: get URL");
		return;
	}
	fetch(url);
}

static void
netwrite(Req *r)
{
	char *nb, *nl, *line;
	long consumed;
	int q;

	q = (int)(uintptr)r->fid->file->aux;
	if(q != Qctl){
		respond(r, "permission denied");
		return;
	}
	/*
	 * Rwrite must report the number of bytes accepted.  lib9p leaves
	 * ofcall.count at 0 when the handler does not set it, so the client
	 * sees a successful reply with 0 bytes and fprint/write fails with
	 * an empty errstr.  Set it once here: every respond(nil) below uses
	 * it, and the error replies ignore it.
	 */
	r->ofcall.count = r->ifcall.count;
	if(netdebug)
		fprint(2, "netfs: write q=%d count=%ld\n", q, r->ifcall.count);
	if(r->ifcall.count > Maxctl){
		seterr("ctl write too large");
		respond(r, nil);
		return;
	}

	/*
	 * A 9P write may be split at the client's iounit, so buffer until
	 * the newline: a partial "get https://..." would otherwise be
	 * dialled as a different host.
	 */
	qlock(&netlk);
	if(nctlbuf + r->ifcall.count > Maxctl){
		qunlock(&netlk);
		seterr("ctl line too long");
		respond(r, nil);
		return;
	}
	nb = realloc(ctlbuf, nctlbuf + r->ifcall.count + 1);
	if(nb == nil){
		qunlock(&netlk);
		seterr("out of memory");
		respond(r, nil);
		return;
	}
	ctlbuf = nb;
	memmove(ctlbuf + nctlbuf, r->ifcall.data, r->ifcall.count);
	nctlbuf += r->ifcall.count;
	ctlbuf[nctlbuf] = 0;

	for(;;){
		nl = memchr(ctlbuf, '\n', nctlbuf);
		if(nl == nil)
			break;
		*nl = 0;
		line = strdup(ctlbuf);
		consumed = nl - ctlbuf + 1;
		memmove(ctlbuf, ctlbuf + consumed, nctlbuf - consumed);
		nctlbuf -= consumed;
		ctlbuf[nctlbuf] = 0;
		qunlock(&netlk);

		if(line == nil)
			seterr("out of memory");
		else{
			processctl(line);
			free(line);
		}

		qlock(&netlk);
		if(nctlbuf == 0)
			break;
	}
	qunlock(&netlk);
	respond(r, nil);
}

void
netfsstart(char *mtpt)
{
	snprint(status, sizeof status, "error: not fetched");
	netdebug = getenv("netfsdebug") != nil;
	netfs.tree = alloctree(nil, nil, DMDIR|0777, nil);
	if(netfs.tree == nil)
		sysfatal("netfs: alloctree: %r");
	if(createfile(netfs.tree->root, "ctl", nil, 0666, (void*)(uintptr)Qctl) == nil
	|| createfile(netfs.tree->root, "body", nil, 0444, (void*)(uintptr)Qbody) == nil
	|| createfile(netfs.tree->root, "status", nil, 0444, (void*)(uintptr)Qstatus) == nil)
		sysfatal("netfs: createfile: %r");
	netfs.open = netopen;
	netfs.read = netread;
	netfs.write = netwrite;

	if(access(mtpt, AEXIST) < 0){
		int cfd;

		cfd = create(mtpt, OREAD, DMDIR|0777);
		if(cfd < 0)
			sysfatal("netfs: create %s: %r", mtpt);
		close(cfd);
	}

	/*
	 * amount(2) tries Tauth first.  A server with no .auth answers
	 * "authentication not required"; the mount still succeeds, but
	 * that string stays in errstr and would be reported later as the
	 * error for an unrelated failed write.  Clear it.
	 */
	threadpostmountsrv(&netfs, nil, mtpt, MREPL|MCREATE);
	werrstr("");
	if(netdebug)
		fprint(2, "netfs: mounted %s\n", mtpt);
	putenv("https", mtpt);
}

/*
 * host: the C half of weather, a uitree host with one client.
 *
 * A libux app serves its controls as a 9P node tree while drawing them.
 * This host starts that tree, mounts it where the client can reach it,
 * runs the client, and draws what the client builds. The client here is
 * the mruby runner with weather.rb: the window and the buttons come from the
 * script, and the click comes back to it as an event.
 *
 *	host RUNNER SCRIPT [WxH]	mount the tree at /mnt/weather, run
 *					RUNNER SCRIPT $ui, draw the tree
 *
 * The host also serves the app's https helper at /tmp/weather-net
 * (netfs.c): ctl takes "get URL", body holds the response body, and
 * status says "http CODE BYTES" or "error: ...".  tlsClient() runs here,
 * not in the mruby script; the script reaches it through those files.
 *
 * WxH asks rio for that window size first, through /dev/wctl, so the app
 * is a small window rather than the terminal it was started from.
 *
 * The tree is drawn by trender.c (the same path as uxkit -d), not by the
 * C API: a node the script writes becomes a control here, which is what
 * the C API's capisync does not do for nodes it did not make.
 */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include <tree.h>
#include <ux.h>
#include <libsec.h>
#include "netfs.h"

#define Appname	"weather"
#define Mtpt	"/mnt/weather"

static char *runner;
static char *script;
static char *mtpt = Mtpt;

int mainstacksize = 64*1024;

static void
setsize(char *s)
{
	char *x;
	int fd;

	if(s == nil || (x = strchr(s, 'x')) == nil)
		return;
	*x++ = 0;
	if((fd = open("/dev/wctl", OWRITE)) < 0)
		return;
	fprint(fd, "resize -r 0 0 %d %d", atoi(s), atoi(x));
	close(fd);
}

/*
 * The client runs in a copy of our namespace and environment, so it sees
 * the mount at mtpt, the https service at /tmp/weather-net, and $ui/$https.
 * fork, as uxkit does: everything it needs is made before the fork, since
 * the heap may be mid-change here.
 */
static void
client(void *v)
{
	char *argv[4];
	int pid;
	Waitmsg *w;

	USED(v);
	argv[0] = runner;
	argv[1] = script;
	argv[2] = mtpt;
	argv[3] = nil;
	switch(pid = fork()){
	case -1:
		sysfatal("fork: %r");
	case 0:
		exec(runner, argv);
		fprint(2, "weather: exec %s: %r\n", runner);
		_exits("exec");
	}
	while((w = wait()) != nil){
		if(w->pid == pid)
			threadexitsall(w->msg[0] != 0 ? w->msg : nil);
		free(w);
	}
	threadexitsall("no client");
}

static void
quithandler(Uxev *e, void *v)
{
	USED(v);
	if(e->type == UXaction)
		uxquit();
}

/*
 * A Locations item arrives as an action: either through _menuaction (bar),
 * or through _uitreeaction (uxd's invoke path).  In the second case libux
 * does not emit a tree event, and _actionhook may be nil in the linked
 * libux.  Emit a small app event ourselves instead, under a name that the
 * event hook does not mistake for another action (so this cannot recurse).
 * The script handles loc-berlin, loc-new-york, and so on.
 */
static void
locforward(Uxev *e, void *v)
{
	if(e->type != UXaction)
		return;
	fprint(2, "weather: location action %s\n", e->action != nil ? e->action : "-");
	lockmodel();
	emit("loc", (char*)v, "-", "via=menu", "main", nil, 0, 0);
	unlockmodel();
}

void
threadmain(int argc, char **argv)
{
	argv0 = argv[0];
	if(argc < 3 || argc > 4){
		fprint(2, "usage: %s RUNNER SCRIPT [WxH]\n", argv0);
		threadexitsall("usage");
	}
	runner = argv[1];
	script = argv[2];
	setsize(argc > 3 ? argv[3] : nil);

	initapp();

	/*
	 * Seed libsec's genrandom before libux starts.  genrandom's state
	 * and lock live in the shared data segment; initializing here keeps
	 * the netfs server proc from being the first user of /dev/random.
	 */
	{
		uchar seed[1];

		genrandom(seed, 1);
	}

	/*
	 * Bind #a and start netfs before libux creates its windows and
	 * worker procs.  The netfs server is then forked from a plain
	 * process, as in netfstest, instead of inheriting the state of a
	 * live libux session.
	 */
	if(bind("#a", "/net", MBEFORE) < 0)
		fprint(2, "weather: bind #a /net: %r\n");
	netfsstart(Netmtpt);

	drawing = 1;
	uistart(Appname, treepost);

	/* the File and Locations menus: weather.res -> weather.rsrc */
	if(uxres(nil) < 0)
		sysfatal("weather: resources: %r");
	if(uxresmenu(128) == nil)
		sysfatal("weather: File menu: %r");
	if(uxresmenu(129) == nil)
		sysfatal("weather: Locations menu: %r");
	uxaction("quit", quithandler, nil);
	uxaction("berlin", locforward, "loc-berlin");
	uxaction("new-york", locforward, "loc-new-york");
	uxaction("london", locforward, "loc-london");
	uxaction("tokyo", locforward, "loc-tokyo");

	treeserve(nil, mtpt);
	putenv("ui", mtpt);

	proccreate(client, nil, 64*1024);
	uirun();
	threadexitsall(nil);
}

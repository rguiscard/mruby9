/*
 * host: the C half of calc, a uitree host with one client.
 *
 * A libux app serves its controls as a 9P node tree while drawing them.
 * This host starts that tree, mounts it where the client can reach it,
 * runs the client, and draws what the client builds. The client here is
 * the mruby runner with calc.rb: the display and the keys come from the
 * script, and the clicks come back to it as events.
 *
 *	host RUNNER SCRIPT [WxH]	mount the tree at /mnt/calc, run
 *					RUNNER SCRIPT $ui, draw the tree
 *
 * WxH asks rio for that window size first, through /dev/wctl, so the app
 * is a calculator-sized window rather than the terminal it was started
 * from. 300 high leaves room for rio's 20px chrome and the key grid
 * (which ends at y=268).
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

#define Appname	"calc"
#define Mtpt	"/mnt/calc"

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
 * the mount at mtpt and $ui. fork, as uxkit does: everything it needs is
 * made before the fork, since the heap may be mid-change here.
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
		fprint(2, "calc: exec %s: %r\n", runner);
		_exits("exec");
	}
	while((w = wait()) != nil){
		if(w->pid == pid)
			threadexitsall(w->msg[0] != 0 ? w->msg : nil);
		free(w);
	}
	threadexitsall("no client");
}

void
threadmain(int argc, char **argv)
{
	if(argc < 3 || argc > 4){
		fprint(2, "usage: %s RUNNER SCRIPT [WxH]\n", argv0);
		threadexitsall("usage");
	}
	runner = argv[1];
	script = argv[2];
	setsize(argc > 3 ? argv[3] : nil);

	initapp();
	drawing = 1;
	uistart(Appname, treepost);
	treeserve(nil, mtpt);
	putenv("ui", mtpt);

	proccreate(client, nil, 64*1024);
	uirun();
	threadexitsall(nil);
}

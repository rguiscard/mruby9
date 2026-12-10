/*
 * host: the C half of open, a uitree host with one client.
 *
 * A libux app serves its controls as a 9P node tree while drawing them.
 * This host starts that tree, mounts it where the client can reach it,
 * runs the client, and draws what the client builds. The client here is
 * the mruby runner with open.rb: the window and the button come from the
 * script, and the click comes back to it as an event.
 *
 *	host RUNNER SCRIPT [WxH]	mount the tree at /mnt/open, run
 *					RUNNER SCRIPT $ui, draw the tree
 *
 * The menus are made here, in C, because the bar is a C API: File has
 * Input and Quit, Help has Help and About. Quit is handled here and ends
 * the app. Input opens the host's own window (input.c). Help's items are
 * forwarded to the script as app events: Help builds win/help, a plain
 * window that rio titles; About builds an alert-dialog in win/main/over,
 * an overlay with no title bar.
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

#define Appname	"open"
#define Mtpt	"/mnt/open"

static char *runner;
static char *script;
static char *mtpt = Mtpt;

int mainstacksize = 64*1024;

/*
 * Diagnostics: with openlog set, note what happens to stderr, which the
 * launcher sends to /tmp/9ux/open.err. Off by default.
 */
static int openlog;

static void
logf(char *fmt, ...)
{
	va_list arg;

	if(!openlog)
		return;
	va_start(arg, fmt);
	fprint(2, "openhost: ");
	vfprint(2, fmt, arg);
	fprint(2, "\n");
	va_end(arg);
}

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
 * File > Quit: end the app. The script is not told; it goes with the host.
 */
static void
quithandler(Uxev *e, void *v)
{
	USED(v);
	if(e->type == UXaction)
		uxquit();
}

/*
 * Help > About: the dialog is the script's. The bar's action is turned
 * into an app event here, the way weather forwards Locations: a C handler
 * emits "about" on the app's events, and open.rb builds the alert-dialog.
 * This does not rely on libux's own tree hook for menu actions, which the
 * linked libux may not have.
 */
static void
aboutforward(Uxev *e, void *v)
{
	USED(v);
	logf("aboutforward: type=%d action=%s", e->type, e->action != nil ? e->action : "-");
	if(e->type != UXaction)
		return;
	lockmodel();
	emit("about", "open", "-", "via=menu", "main", nil, 0, 0);
	unlockmodel();
}

/*
 * Help > Help: a plain window, not an overlay, so rio gives it a title
 * bar (trender makes every shown window with kind "window", and libux
 * asks rio for chrome for that kind). The script builds it, as it does
 * the About alert; this only forwards the menu action as an app event.
 */
static void
helpforward(Uxev *e, void *v)
{
	USED(v);
	logf("helpforward: type=%d action=%s", e->type, e->action != nil ? e->action : "-");
	if(e->type != UXaction)
		return;
	lockmodel();
	emit("help", "open", "-", "via=menu", "main", nil, 0, 0);
	unlockmodel();
}

/*
 * File > Input…: the window is the script's (like Help's), a plain tree
 * window with a field, OK and Cancel. A C-API window would be simpler, but
 * uxwindow's first call in a host takes the name "main" (winname, tapi.c),
 * colliding with the window the app already has; so it is built in the
 * tree instead. This only forwards the menu action as an app event.
 */
static void
inputhandler(Uxev *e, void *v)
{
	USED(v);
	logf("inputhandler: type=%d action=%s", e->type, e->action != nil ? e->action : "-");
	if(e->type != UXaction)
		return;
	lockmodel();
	emit("input", "open", "-", "via=menu", "main", nil, 0, 0);
	unlockmodel();
}

/*
 * File > Choose…: the window is the script's, a plain tree window with a
 * table of the current directory. Like Input and Help, this only forwards
 * the menu action as an app event.
 */
static void
choosehandler(Uxev *e, void *v)
{
	USED(v);
	logf("choosehandler: type=%d action=%s", e->type, e->action != nil ? e->action : "-");
	if(e->type != UXaction)
		return;
	lockmodel();
	emit("choose", "open", "-", "via=menu", "main", nil, 0, 0);
	unlockmodel();
}

/*
 * The File and Help menus. Made here, in C, because the bar is a C API.
 * Quit is ours; Input, Choose and Help's two items are the script's.
 */
static void
menus(void)
{
	Uxmenu *m;

	m = uxmenu("file", "File");
	uxitem(m, "input-open", "Input…", nil);
	uxitem(m, "choose-open", "Choose…", nil);
	uxitem(m, "quit", "Quit", "q");
	m = uxmenu("help", "Help");
	uxitem(m, "help-open", "Help", nil);
	uxitem(m, "about-open", "About", nil);
	uxaction("quit", quithandler, nil);
	uxaction("input-open", inputhandler, nil);
	uxaction("choose-open", choosehandler, nil);
	uxaction("help-open", helpforward, nil);
	uxaction("about-open", aboutforward, nil);
	logf("menus: file/input-open, file/choose-open, file/quit, help/help-open, help/about-open");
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
		fprint(2, "open: exec %s: %r\n", runner);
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
	openlog = getenv("openlog") != nil;
	logf("start: wsys=%q", getenv("wsys"));

	initapp();
	drawing = 1;
	uistart(Appname, treepost);
	logf("uistart done: uxheadless=%q", getenv("uxheadless"));
	menus();
	treeserve(nil, mtpt);
	putenv("ui", mtpt);

	proccreate(client, nil, 64*1024);
	uirun();
	threadexitsall(nil);
}

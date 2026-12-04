#ifndef _NETFS_H_
#define _NETFS_H_

#define Netmtpt	"/tmp/weather-net"

/*
 * Serve the app's https helper at mtpt:
 *
 *	ctl	write "get URL\n"; read usage
 *	body	the response body from the last get (headers stripped)
 *	status	"http CODE BYTES" or "error: ..."
 *
 * The fetch is synchronous: a write to ctl returns when body and status
 * are set.  tlsClient() runs in this process, not in the mruby script.
 */
void	netfsstart(char *mtpt);

#endif

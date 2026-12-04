#ifndef _MRUBY9_HTTPS_CLIENT_H_
#define _MRUBY9_HTTPS_CLIENT_H_

typedef struct Https Https;

/*
 * The handle is small enough to keep complete here.  With only the
 * forward declaration, https.c (where the struct was defined) and
 * netfs.c (where it stayed incomplete) gave 7c's -T type signature
 * two different hashes for every function taking or returning Https*.
 */
struct Https {
	int fd;
	char *host;
	char *path;
};

/*
 * Establish an HTTPS connection.
 *
 * url:       https://hostname[:port][/path]
 * pinfile:   optional 9front thumbprint file; nil disables pin checking
 * tag:       thumbprint tag; used when pinfile is not nil
 *
 * Returns nil on error (errstr is set).
 */
Https *httpsDial(char *url, char *pinfile, char *tag);

/* Return the encrypted connection descriptor. */
int httpsFD(Https *h);

/* Return the hostname and URL path (always begins with '/'). */
char *httpsHost(Https *h);
char *httpsPath(Https *h);

/* Send an HTTP/1.0 GET for the URL's path; returns 0 or -1. */
int httpsGet(Https *h);

/* Read response bytes. Returns 0 on end of stream (also on
 * "tls hungup"), -1 on real errors, >0 otherwise. */
long httpsRead(Https *h, void *buf, long n);

/* Close connection and release resources. */
void httpsClose(Https *h);

#endif

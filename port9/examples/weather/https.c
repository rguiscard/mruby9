#include <u.h>
#include <libc.h>
#include <libsec.h>

#include "https.h"

/*
 * Parse https://host[:port][/path][?query][#frag].
 * Returns malloc'd strings.  IPv6 literals and userinfo are rejected.
 */
static int
parseurl(char *url, char **host, char **port, char **path)
{
        char *p, *q, *r;
        char *h, *po, *pa;

        *host = *port = *path = nil;
        pa = nil;

        if(strncmp(url, "https://", 8) != 0){
                werrstr("URL must use https://");
                return -1;
        }
        p = url + 8;
        q = p;
        while(*q && *q != '/' && *q != '?' && *q != '#')
                q++;
        if(q == p){
                werrstr("empty hostname");
                return -1;
        }
        if(memchr(p, '@', q-p) != nil){
                werrstr("userinfo is not supported");
                return -1;
        }

        h = malloc(q-p+1);
        if(h == nil)
                return -1;
        memmove(h, p, q-p);
        h[q-p] = 0;

        po = strdup("https");
        if(po == nil)
                goto fail;

        /* Split host:port (no IPv6 support). */
        p = strchr(h, ':');
        if(p != nil){
                *p++ = 0;
                if(*p == 0 || strchr(p, ':') != nil){
                        werrstr("invalid port");
                        goto fail;
                }
                free(po);
                po = strdup(p);
                if(po == nil)
                        goto fail;
        }
        if(*h == 0){
                werrstr("empty hostname");
                goto fail;
        }

        /* Path: everything up to '#'; if empty or a query, prefix '/'. */
        if(*q == '/' || *q == '?'){
                r = strchr(q, '#');
                pa = malloc((r ? r-q : strlen(q)) + 2);
                if(pa == nil)
                        goto fail;
                memmove(pa, q, r ? r-q : strlen(q));
                pa[r ? r-q : strlen(q)] = 0;
                if(*pa == '?'){
                        memmove(pa+1, pa, strlen(pa)+1);
                        pa[0] = '/';
                }
        } else {
                pa = strdup("/");
                if(pa == nil)
                        goto fail;
        }

        *host = h;
        *port = po;
        *path = pa;
        return 0;

fail:
        free(h);
        free(po);
        free(pa);
        return -1;
}

static int
httpsdebugtrace(char *fmt, ...)
{
        va_list va;

        va_start(va, fmt);
        fprint(2, "tls: ");
        vfprint(2, fmt, va);
        fprint(2, "\n");
        va_end(va);
        return 0;
}

static void
tlsprobe(void)
{
        char buf[16], dname[64];
        int ctl, hand, data, n;
        void *p;

        fprint(2, "probe: open clone\n");
        ctl = open("/net/tls/clone", ORDWR|OCEXEC);
        fprint(2, "probe: clone %d %r\n", ctl);
        if(ctl < 0)
                return;
        n = read(ctl, buf, sizeof buf - 1);
        fprint(2, "probe: read %d %r\n", n);
        if(n <= 0)
                return;
        buf[n] = 0;
        snprint(dname, sizeof dname, "/net/tls/%s/hand", buf);
        fprint(2, "probe: open %s\n", dname);
        hand = open(dname, ORDWR|OCEXEC);
        fprint(2, "probe: hand %d %r\n", hand);
        snprint(dname, sizeof dname, "/net/tls/%s/data", buf);
        fprint(2, "probe: open %s\n", dname);
        data = open(dname, ORDWR);
        fprint(2, "probe: data %d %r\n", data);

        fprint(2, "probe: malloc\n");
        p = malloc(1);
        fprint(2, "probe: malloc %p\n", p);
        free(p);

        fprint(2, "probe: genrandom\n");
        genrandom((uchar*)buf, 1);
        fprint(2, "probe: genrandom ok\n");
}

Https*
httpsDial(char *url, char *pinfile, char *tag)
{
        Https *h;
        TLSconn tls;
        Thumbprint *pins;
        char *host, *port, *path, *addr;
        int netfd, tlsfd;

        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: start %s\n", url);

        host = port = path = nil;
        pins = nil;
        netfd = tlsfd = -1;
        memset(&tls, 0, sizeof tls);
        if(getenv("httpsdebug") != nil)
                tls.trace = httpsdebugtrace;

        if(parseurl(url, &host, &port, &path) < 0)
                goto error;
        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: parsed %s %s %s\n", host, port, path);

        /* Build "tcp!host!service" ourselves; netmkaddr uses a static buffer. */
        addr = smprint("tcp!%s!%s", host, port);
        if(addr == nil)
                goto error;
        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: dial %s\n", addr);
        netfd = dial(addr, nil, nil, nil);
        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: dial returned %d %r\n", netfd);
        free(addr);
        if(netfd < 0)
                goto error;

        /* SNI: most hosts behind a CDN need it. */
        tls.serverName = host;

        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: tlsClient\n");
        if(getenv("tlsprobe") != nil)
                tlsprobe();
        tlsfd = tlsClient(netfd, &tls);
        if(getenv("httpsdebug") != nil)
                fprint(2, "httpsDial: tlsClient returned %d %r\n", tlsfd);
        if(tlsfd < 0){
                netfd = -1;     /* tlsClient already closed netfd */
                goto error;
        }
        netfd = -1;

        if(pinfile != nil){
                if(tag == nil){
                        werrstr("thumbprint tag required");
                        goto error;
                }
                pins = initThumbprints(pinfile, nil, tag);
                if(pins == nil)
                        goto error;
                if(!okCertificate(tls.cert, tls.certlen, pins))
                        goto error;
        }

        free(tls.cert);
        free(tls.sessionID);
        if(pins != nil)
                freeThumbprints(pins);
        free(port);

        h = malloc(sizeof *h);
        if(h == nil){
                close(tlsfd);
                free(host);
                free(path);
                return nil;
        }
        h->fd = tlsfd;
        h->host = host;
        h->path = path;
        return h;

error:
        if(netfd >= 0)
                close(netfd);
        if(tlsfd >= 0)
                close(tlsfd);
        free(tls.cert);
        free(tls.sessionID);
        if(pins != nil)
                freeThumbprints(pins);
        free(host);
        free(port);
        free(path);
        return nil;
}

int
httpsFD(Https *h)
{
        return h == nil ? -1 : h->fd;
}

char*
httpsHost(Https *h)
{
        return h == nil ? nil : h->host;
}

char*
httpsPath(Https *h)
{
        return h == nil ? nil : h->path;
}

int
httpsGet(Https *h)
{
        char *req;
        long n, off, len;

        if(h == nil)
                return -1;
        /* HTTP/1.0 + Connection: close so the server closes the stream. */
        req = smprint("GET %s HTTP/1.0\r\n"
                "Host: %s\r\n"
                "User-Agent: mruby9-https\r\n"
                "Connection: close\r\n"
                "\r\n", h->path, h->host);
        if(req == nil)
                return -1;
        len = strlen(req);
        for(off = 0; off < len; off += n){
                n = write(h->fd, req + off, len - off);
                if(n <= 0){
                        free(req);
                        return -1;
                }
        }
        free(req);
        return 0;
}

long
httpsRead(Https *h, void *buf, long n)
{
        char err[ERRMAX];
        long r;

        if(h == nil)
                return -1;
        r = read(h->fd, buf, n);
        if(r >= 0)
                return r;

        /*
         * The TLS device reports a clean close_notify as an error,
         * "tls hungup" (devtls.c).  Treat it as end of stream.
         */
        errstr(err, sizeof err);
        if(strncmp(err, "tls hungup", 10) == 0){
                werrstr("");
                return 0;
        }
        return -1;
}

void
httpsClose(Https *h)
{
        if(h == nil)
                return;
        if(h->fd >= 0){
                /*
                 * Ask the record layer for a clean close_notify before
                 * dropping the data fd.
                 */
                close(h->fd);
        }
        free(h->host);
        free(h->path);
        free(h);
}

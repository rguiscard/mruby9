/*
 * If it complains 'no /net/tls', run "bind -a '#a' /net" first to create /net/tls.
 */
   #include <u.h>
   #include <libc.h>
   #include "https.h"

   void
   main(void)
   {
      Https *h;
      char buf[4096];
      long n;

      fprint(2, "dial...\n");
      h = httpsDial("https://1.1.1.1/cdn-cgi/trace", nil, nil);
      if(h == nil)
         sysfatal("dial: %r");

      fprint(2, "get...\n");
      if(httpsGet(h) < 0)
         sysfatal("get: %r");

      fprint(2, "read...\n");
      while((n = httpsRead(h, buf, sizeof buf)) > 0)
         if(write(1, buf, n) != n)
            break;
      fprint(2, "read returned %ld: %r\n", n);

      httpsClose(h);
      exits(nil);
   }

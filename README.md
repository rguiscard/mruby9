# mruby on 9front

This is porting mruby (currently 4.0.0) to 9front (hyper9), mostly by deepseek 4.1 as an experiment and prototype.
It can run command-line tools and graphic applications.

- [1] https://github.com/mruby/mruby
- [2] https://github.com/progrium/hyper9
- [3] https://github.com/progrium/9ux

![Calculator and Weather](screenshots/20261205.png)

## Prerequisite

You need to install and be able to run hyper9 (for command-line tool) and 9ux (for graphic application) first.
If it works, it means you have `h9` point to the `hyper9/zig-out/bin/h9`, `H9ROOT` environment variable to the root directory of 9front, and `H9` to the `hyper9/zig-out/bin/h9` (the same as h9, but used by 9ux).

I often run these commands to be sure it is set correctly

```
# Replace $HOME with yours

$ cd $HOME/hyper9
$ . scripts/env.sh
$ export H9ROOT=$HOME/.local/9front/root
$ export H9=$HOME/zig-out/bin/h9
$ h9 --check
```

Remember to build hyper9 with `zig build -Dgfx=x11` to get X11 support on Linux host.
`h9 --check` will show `gfx x11: ok, $DISPLAY opens`.
On Mac, graphic support will be built by default and it will show `gfx cocoa`.

## Build and Run

Ported mruby is currently under port9/ directory of this repository.

```
$ cd port9
$ h9 --rc 'mk'
$ h9 --rc 'hello'
```

It should print result of a simple mruby script.

```
$ h9 --rc 'mk selftest'
$ h9 --rc 'selftest'
```

It will run selftest

### mruby9

This will create a `mruby9` exectuable to run mruby script from command line or file.

```
$ h9 --rc 'mk mruby9'
$ h9 --rc "mruby9 -e 'puts 1+1'"
```

It will print `2`.

## Examples

There are several examples of mruby scripts.

### cal.rb

This print calendar as common Unix cal:

```
mruby9/port9$ h9 --rc 'mruby9 examples/cal.rb 12 2026'

   December 2026
Su Mo Tu We Th Fr Sa
       1  2  3  4  5
 6  7  8  9 10 11 12
13 14 15 16 17 18 19
20 21 22 23 24 25 26
27 28 29 30 31
```

### wttr.rb

Access plain http endpoint.

```
mruby9/port9$ h9 --rc 'mruby9 examples/wttr.rb'

Weather report: City, Country

     \  /       Partly Cloudy
   _ /"".-.     +14(17) °C
     \_(   ).   ↓ 2 km/h
     /(___(__)  9 km
                0.0 mm
```

### rbsh and rbedit.rb

An prototype shell-like mruby script with autocompletion and history support.
`rbsh` is a rc script to run `rbedit.rb` for autocompletion and history.
After compile mruby executable, run `h9 --rc 'examples/rbsh'`. Use up/down arrow key for history.
\<TAB\> for completion. Ctrl+D to quit. Ctrl+C to disrupt. 
It does not function well, serves as a demo or prototype.

### https and https.rb

This pair (rc and mruby script) utilizes tlsclient to access https endpoint.

```
mruby9/port9$ h9 --rc 'examples/https 1.1.1.1 /cdn-cgi/trace body'

fl=1484f28
h=1.1.1.1
ip=...
ts=1796272748.000
visit_scheme=https
uag=curl
colo=...
sliver=none
http=http/1.0
loc=...
tls=TLSv1.2
sni=plaintext
warp=off
gateway=off
rbi=off
kex=X25519
```

### Quit

This is a very simple application to show mruby can write graphic user interface with libux of 9ux.
To run it, the whole `mruby9` directory need to be placed under `9ux/` so that relative path works.
Start the 9ux desktop with `./scripts/run.sh` and open the Shell application.

```
$ cd /9ux/mruby9/port9
$ mk mruby9 # create mruby9 executable if not exists
$ cd examples/quit
$ mk
$ ./quit
```

It will start a window with a single button 'Quit'. Click it to quit.

### Calc

This is calculator similar to the one in classic Mac. Run it similar to previous example:

```
$ cd /9ux/mruby9/port9
$ mk mruby9 # create mruby9 executable if not exists
$ cd examples/calc
$ mk
$ ./calc
```

### Weather

A simple application to retrieve https endpoint via tlsClient().
This allows mruby script to connect via https more freely than using `tlsclient`.
For some reasons, `webfs` does not work, but `tlsclient` works.
So this application also serves as a test for accessing https endpoint.

```
$ cd mruby9/port9/
$ mk mruby9
$ cd examples/weather
$ mk              # builds weatherhost, as before
$ ./weather

# for testing. If there is no `/net/tls`, run `bind -a '#a' /net` first.
$ mk httpstest    # builds httpstest from httpstest.c + https.c
$ ./httpstest     # test calling tlsClient(). It should work if above htts and https.rb using tlsclient tool works.
$ mk netfstest    # builds the netfs standalone test
$ mk nettest      # to run test on netfstest
```

## Graphic Application

9ux uses uitree for rendering.
For each application, there is a `host` (host.c) in C language to serve as a node in the uitree.
This host is invariant to the nature of application. It just allows mruby script to communicate with 9front.
mruby script will write to the node so that user interface will be rendered.
This is the 'everything is file' concept of Plan 9.

Using `calc` as an example, there are three files: `calc`, `host` (complied from host.c) and `calc.rb`.
`calc` is a rc script to ensure host and mruby script exist.
It runs `host` and `host` runs `mruby calc.rb` which is the actual application.
This design can probably be simplified in the future, but it is what works now.

In 'weather' example, the menu is created by host. 
Therefore, there is a mechanism to pass action of menu item in c to mruby script.

[1] https://github.com/progrium/9ux/blob/main/docs/protocols/uitree.md

## old mruby variants

There are two old variants, minimal-no-io and minimal-io. They are generated amalgam source code with corresponding build_option 'minimal.rb'. They include different mrbgems. For example, minimal-io has 'mruby-sprintf' while minimal-no-io doesn't. 

### minimal-no-io

This only includes mruby stdlib mrbgems and should be complied into a c program. An example hello.c and mkfile are provided.
In 'port9' directory, run `h9 --rc 'mk'` to compile and `h9 --rc 'hello'` to run.

### minimal-io

This includes many io fuctions, and an io extension for 9front. mruby-io is not included because it fits posix, not 9front.
Besides hello.c as an example, it also provide a mruby executable to run mruby script.
`h9 --rc 'mk mruby'` to compile mruby executable. `h9 --rc 'mruby examples/cal.rb'` to run examples cal.rb.

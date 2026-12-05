# Ruby on 9front: what you can write

This is the user-facing companion to `PORTING.md`. It says what Ruby actually
does in this build, so you can tell the difference between *"I made a mistake"*
and *"this port does not have that"*.

`PORTING.md` is for maintaining the port against a new mruby release. This file
is for writing programs with it.

---

## Running a script

```
mk mruby9                      # build the runner (once)

./mruby9 script.rb [args...]   # run a file
./mruby9 -e 'puts 1 + 1'       # run a string
./mruby9 - [args...]           # run standard input
./mruby9 -v script.rb          # print the version, then run
```

* `$0` is the script name (`-e` or `-` for the other forms), `ARGV` the rest.
* `exit(n)` is honoured; the status is reported as `exit n`.
* An uncaught exception prints a backtrace naming the real file and exits.
* There is no `require` — see §8 for the `eval(File.read(...))` substitute.
* Plan 9 has no shebang, so `#!/bin/mruby9` on line 1 does nothing — but it is a
  Ruby comment, so it is harmless if you write one.

Reading standard input from a script (there is no `$stdin`, but any descriptor
can be wrapped):

```ruby
io = IO.new(0)
line = io.gets        # one line, nil at EOF
all  = io.read        # everything
```

Note that `mruby9 -` already consumes stdin for the script itself, so pick one:
either run a file and read stdin, or pipe the script in and take parameters
from `ARGV`.

`examples/hello.rb` is a small example that prints `$0`, `ARGV`, `Dir.pwd` and a
directory listing. It lists `.` rather than `/tmp`, because some harnesses give
each command a fresh `/tmp`, which is then legitimately empty.

Three labels are used throughout:

| label | meaning |
|---|---|
| **same** | behaves as in CRuby / mruby |
| **differs** | present, but semantics differ — read the note |
| **absent** | no such method; a workaround is given where one exists |

---

## 0. Read this first: three things that will bite you

### Negative integer constants are wrong (kencc bug)

```ruby
-7          # => 4294967289      NOT -7
0 - 7       # => 4294967289      folded at compile time, also wrong
-(7)        # => 4294967289
7 - 14      # => 4294967289
```

Any negative integer **constant** — including one the compiler folds out of an
expression — becomes `2**32 - n`. It affects `-2` through `-255`; `-1`, and
`-256` and below, are fine (different opcodes).

**Values computed from variables are unaffected.** This is the workaround, and
it is verified on 9front/arm64 — `./hello` prints the comparison:

```
constant  -7         = 4294967289   (want -7)        <- known bug
runtime   0 - n      = -7           (want -7)
runtime   n * -1     = -7           (want -7)
runtime   -n         = -7           (want -7)
runtime   n - 14     = -7           (want -7)
runtime   (0-n)%3    = 2            (want 2)
runtime   divmod     = [-4, 1]      (want [-4, 1])
```

So `Integer` arithmetic, `%` and `divmod` are sound; only constants are
poisoned. `selftest`'s `int.negrt` asserts the runtime half, while
`int.divmod` keeps the broken case visible, and `diag.arith` / `diag.mag` /
`diag.neg` show the constant path. The cause is two kencc bugs, documented
in `PORTING.md` §4.13; it is not fixable from the port layer.

### `defined?` does not work

`defined?(X)` is a keyword in mruby, and its code generator is a stub that
always evaluates to false — for *everything*. No gem can supply it, because it
never dispatches to a method. Use a real test:

```ruby
Object.const_defined?(:Time)     # => true
respond_to?(:foo)                # => false
```

### Floating point string conversion is approximate

```ruby
(1.0/3).to_s          # => "0.333333333333333"   (15 digits, not 17)
(1.0/3).to_s.to_f == 1.0/3      # => false
"0.3".to_f            # => 0.30000000000000004  (one ulp above 0.3)
0.1 + 0.2 == "0.3".to_f         # => true   (!)
```

Both directions are mruby's own code, so this is the same on every platform.
If you need exact decimal output, use `sprintf("%.17g", x)`.

---

## 1. Kernel

| method | status | notes |
|---|---|---|
| `puts`, `print`, `p` | **differs** | provided by `port9/io9.c`, unbuffered, write to `$stdout`; `p` returns its argument |
| `sprintf`, `format`, `String#%` | **same** | `mruby-sprintf`; `%d %i %u %o %x %X %b %e %E %f %g %G %a %c %s %p %%`, flags `- + 0 space #`, `*` width, `%.3s`, `%{name}` |
| `sleep` | **differs** | seconds, but implemented here (9front's `sleep()` counts milliseconds). `sleep(0.05)` sleeps 50 ms. Returns whole seconds. Negative raises `ArgumentError` |
| `exit`, `exit!` | **same** | `mruby-exit`; raises `SystemExit` so `ensure` runs |
| `eval`, `binding` | **same** | `mruby-eval` / `mruby-binding` |
| `rand`, `srand` | **same** | `mruby-random` |
| `Integer()`, `Float()`, `String()`, `Array()` | **same** | `mruby-kernel-ext` |
| `__method__`, `caller` | **same** | `mruby-kernel-ext` |
| `catch`, `throw` | **same** | `mruby-catch` |
| `at_exit` | **absent** | `mruby-exit` does not provide it |
| `abort`, `printf` | **absent** | use `puts sprintf(...)`; for `abort`, `warn`+`exit(1)` — note `warn` is also absent, use `$stderr.puts` |
| `gets` (top level), `$stdin`, `STDIN` | **absent** | `IO.new(0)` gives you standard input: `io.gets`, `io.read`. (With `mruby9 -` stdin is the *script*, so read `ARGV` or a file instead.) |
| `require`, `load` | **absent** | mruby has no `require` at all. Use `eval(File.read(path))` for a config file |
| `system`, backticks, `exec` | **absent** | no process API in this build |

`$stdout` and `$stderr` exist and can be reassigned:

```ruby
old = $stdout
$stdout = IO.open("/tmp/log", "w")
puts "goes to the file"
$stdout = old
```

---

## 2. IO

`IO` is **not** `mruby-io`. It is `port9/io9.c`, written for 9front because
`mruby-io`'s HAL needs `fcntl`/`select`/`O_APPEND`, which native libc does not
have (`PORTING.md` §7.4). The subset below is modelled on Ruby's `IO`.

| method | status | notes |
|---|---|---|
| `IO.new(fd)` | **same** | wrap an existing descriptor |
| `IO.open(path[, mode])` | **same** | modes `"r"`, `"r+"`, `"w"`, `"w+"`, `"a"`, `"a+"`; with a block it closes on exit and returns the block's value |
| `read([len])` | **same** | `read` → whole rest, `read(n)` → up to n bytes, `nil` at EOF |
| `write(str)`, `<<` | **same** | unbuffered; returns the byte count |
| `puts`, `print` | **differs** | unbuffered; `puts` flattens arrays and adds a newline unless the string already ends with one |
| `gets([sep])` | **differs** | buffered (4096 at a time); `gets("")` reads to EOF instead of paragraph mode |
| `readline` | **same** | `gets` but raises `EOFError` at EOF |
| `each_line`, `each`, `lines`, `readlines` | **same** | return an `Enumerator` without a block |
| `each_byte` | **same** | |
| `seek(off[, whence])`, `pos`, `pos=`, `tell`, `rewind` | **same** | `SEEK_SET`/`SEEK_CUR`/`SEEK_END` are `IO::SEEK_*`; the read buffer is accounted for |
| `eof?` | **same** | |
| `close`, `closed?`, `fileno`, `to_i` | **same** | `fileno` is `-1` after close |
| `flush`, `sync`, `sync=` | **differs** | no-ops: 9front writes are unbuffered |
| `select`, `read_nonblock`, `readpartial`, `sysread`, `syswrite`, `write_nonblock`, `wait_readable` | **absent** | no `select` in native libc; a blocking fd is all you get |
| `pread`, `pwrite` | **absent** | libc has them; not exposed yet |
| `getc`, `ungetc`, `each_char` | **absent** | |
| `printf` | **absent** | `puts sprintf(...)` |
| `fcntl`, `flock`, `ioctl` | **absent** | no `fcntl` in native libc |
| `path`, `reopen`, `binmode`, `set_encoding`, `tty?`, `pid`, `timeout` | **absent** | no encodings, no terminal handling |

Modes are not identical to POSIX: `"a"` seeks to the end **once at open time**,
because 9front has no `O_APPEND` flag (append-only is a file property,
`DMAPPEND`, set when the file is created). Writes from two processes appending
to one file will therefore interleave by position, not by write.

---

## 2a. Fetching a URL

There are no sockets in this port: the network **is** a file tree. `examples/wttr.rb`
shows the whole thing in ~25 lines — a plain-HTTP GET with no C and no daemon:

```ruby
# 1. resolve the name: the ip device wants a numeric address, so ask /net/cs
cs = IO.open("/net/cs", "r+")
cs.write("tcp!wttr.in!http")   # no newline; service *name*, not the number
cs.seek(0)
addr = cs.gets.chomp.split(" ").last    # "/net/tcp/clone 5.9.243.187!80" -> "5.9.243.187!80"
cs.close

# 2. allocate a connection and point it at that address
ctl = IO.open("/net/tcp/clone", "r+")
n = ctl.gets.chomp
ctl.write("connect #{addr}")

# 3. the data file is the byte stream
f = IO.open("/net/tcp/#{n}/data", "r+")
f.write "GET / HTTP/1.0\r\nHost: wttr.in\r\nUser-Agent: curl\r\n\r\n"
puts f.read
```

That is `dial(2)` written out: it writes the dial string to `/net/cs`, reads
back the clone path and address, opens the clone, and writes `connect`. Things
that bite if you skip them:

* **The address must be numeric.** `connect wttr.in!80` fails; `connect
  5.9.243.187!80` works. Only `cs`/`dial` know about names.
* **Write the `cs` query with no trailing newline.** `cs` treats the whole
  write as the dial string, so `"tcp!host!http\n"` asks for a service named
  `http\n` and answers "no translation for port found" — the same trap that
  makes `echo tcp!host!http >/net/cs` fail. `ndb/csquery` writes it bare.
* **Ask `cs` with a service *name*, not a number.** `tcp!wttr.in!http` works
  everywhere; `tcp!wttr.in!80` works on 9front but hyper9's `cs` answers
  "no translation for port found" for numeric ports. The reply carries the
  number either way, which is what `connect` needs.
* **Keep `ctl` open** until you are done. A connection is torn down when the
  last file on it closes.
* **CRLF, not LF.** HTTP wants `\r\n`; `echo` in rc gives you `\n`.
* **`User-Agent: curl`** matters for wttr.in: it chooses both the output format
  and the scheme from it, and a browser-looking agent gets HTML and a redirect
  to https.
* HTTP/1.0 makes the server close after the body, so `read` terminates — no
  chunked encoding to decode.

### https

TLS is not a file you can open: the kernel's `#a` device is only the record
layer — its ctl takes `fd`, `version`, `secret`, `changecipher`, `opened`,
i.e. keys already derived — while the handshake and the certificate work are
libsec's `tlsClient()` in user space. So you cannot speak TLS from Ruby, and
binding `pushtls` would not help either (it wants a pre-shared secret).

Let `/bin/tlsclient` do the handshake and hand your script the plaintext
socket. `examples/https.rb` is the whole recipe; the shape is:

```rc
# in rc, once, before the first https fetch:
bind -a '#a' /net

tlsclient -n example.com 'tcp!example.com!443' mruby9 https.rb example.com /
```

`tlsclient` dups the connection to stdin and stdout and leaves stderr alone,
so inside the script:

```ruby
net = IO.new(1)          # the TLS connection, outbound
con = IO.new(0)          # the same connection, inbound
net.write("GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n")
head = ""
loop do
  c = con.read(1)
  break if c.nil?
  head += c
  break if head.end_with?("\r\n\r\n")
end
$stderr.write(head)      # fd 2 is the terminal; fd 1 is the network
```

Three things to get right:

* **`bind -a '#a' /net` first.** `/net/tls` exists only because the boot script
  makes it (`9/boot/bootrc`: `bind -qa '#a' /net`). Without it `tlsclient`
  fails with `file does not exist: '/net/tls'`, which is a namespace problem,
  not a missing driver. Verified on this image: the device is present.
* **`-n host` is not optional.** SNI is sent only when `conn->serverName` is
  set (`libsec/port/tlshand.c:502`), and most hosts behind a CDN serve nothing
  useful without it.
* **No certificate is verified** unless you add `-t /sys/lib/tls/<name>`. That
  proves TLS *works*, not that the peer is *trusted*.
* **A TLS stream has no end of file.** When the peer closes, the device reports
  `tls hungup` (EIO) rather than returning 0 — a clean `close_notify` takes the
  same path (`9/port/devtls.c:1079`). So `read` with no argument always raises
  on a TLS connection, and because our `read_all` buffers before raising, the
  bytes already read are lost with it. Read a known `Content-Length` exactly,
  or a byte at a time and treat the error as end of stream — that is what
  `examples/https.rb` does.

This 9front's TLS tops out at **1.2** (`libsec/port/tlshand.c`:
`ProtocolVersion = TLS12Version`), so a host that requires TLS 1.3 cannot be
reached at all. Verified against `example.com` (Cloudflare, 1.2 accepted).

`webfs` is the alternative, and it does TLS in user space so it needs no `#a`:

```
f = IO.open("/mnt/web/clone", "r+")
n = f.gets.chomp
f.write("url https://wttr.in/?T")
f.close
puts File.read("/mnt/web/#{n}/body")
```

but `webfs -A curl` must already be running with `/mnt/web` mounted — a script
cannot do the `bind` itself — which is why `tlsclient` is the recommended
route.

---

## 3. File

| method | status | notes |
|---|---|---|
| `File.read(path)` | **same** | whole file as a String |
| `File.write(path, str)` | **same** | creates or truncates; returns byte count |
| `File.open(path[, mode]) { \|f\| }` | **same** | delegates to `IO.open` |
| `File.exist?`, `exists?` | **same** | |
| `File.file?`, `File.directory?`, `File.zero?` | **same** | |
| `File.size(path)` | **same** | raises `Errno::ENOENT` if missing |
| `File.delete`, `File.unlink` | **same** | |
| `File.stat(path)` | **differs** | returns `File::Stat` — see §4 |
| `File.mtime`, `File.atime` | **same** | return `Time` |
| `File.readlines`, `File.foreach` | **same** | |
| `File.basename`, `dirname`, `extname`, `split` | **absent** | `path.split("/").last` / `path.split("/")[0..-2].join("/")` |
| `File.join` | **absent** | `[a, b].join("/")` (`Array#join` exists) |
| `File.expand_path`, `realpath`, `absolute_path` | **absent** | `Dir.pwd + "/" + rel` |
| `File.rename` | **absent** | 9P can rename only within a directory, via `dirwstat`; not exposed yet |
| `File.chmod`, `chown` | **absent** | also `dirwstat`; not exposed yet |
| `File.truncate`, `ftruncate` | **absent** | no `ftruncate` in native libc |
| `File.symlink`, `readlink`, `link`, `lstat` | **absent** | 9P has no symbolic links |
| `File.glob`, `fnmatch` | **absent** | use `Dir.entries` and filter |
| `File.umask`, `mkfifo` | **absent** | no umask; `Dir.mkdir` takes the mode |

Error messages use 9front's own wording, and the class comes from the errno
mapping (`PORTING.md` §7.3):

```ruby
File.read("/nope")
# => Errno::ENOENT: file does not exist - /nope
```

`Errno` classes exist for: `EPERM ENOENT ESRCH EINTR EIO ENXIO E2BIG ENOEXEC
EBADF ECHILD EAGAIN ENOMEM EACCES EFAULT EBUSY EEXIST EXDEV ENODEV ENOTDIR
EISDIR EINVAL ENFILE EMFILE ENOSPC ESPIPE EROFS EPIPE EDOM ERANGE ENOSYS
ENOTEMPTY ESHUTDOWN ETIMEDOUT ECONNREFUSED`. Anything else the file server
says maps to `Errno::EIO`.

---

## 4. File::Stat

| method | status | notes |
|---|---|---|
| `size` | **same** | `Dir.length` |
| `mtime`, `atime` | **same** | return `Time` |
| `file?`, `directory?`, `zero?` | **same** | |
| `ino` | **differs** | `qid.path` — a server-assigned identity, not an inode number |
| `dev` | **differs** | `Dir.dev` |
| `mode` | **differs** | **Plan 9 bits**, not POSIX: `DMDIR` is `0x80000000`, `DMAPPEND` `0x40000000`, `DMEXCL` `0x20000000`, permissions in the low 9 bits. `mode & 0o777` works; `S_ISDIR`-style tests do not |
| `uid`, `gid` | **differs** | return the owner/group **names** as Strings — 9P has no numeric ids |
| `nlink` | **differs** | always `1` |
| `ftype` | **differs** | `"file"` or `"dir"` only |
| `symlink?` | **differs** | always `false` |
| `ctime`, `birthtime`, `blksize`, `blocks`, `rdev` | **absent** | 9P has none of them |

```ruby
st = File.stat("/tmp")
st.directory?            # => true
(st.mode & 0x80000000) != 0   # => true   (DMDIR)
st.uid                   # => "glenda"    (a name, not a number)
```

---

## 5. Dir (from `mruby-dir`)

`Dir` is the upstream gem, with `port9/posix9.c` supplying the POSIX calls its
HAL needs. The API is Ruby's.

| method | status | notes |
|---|---|---|
| `Dir.entries(path)` | **differs** | **no `"."` and `".."`** — see below |
| `Dir.children(path)` | **differs** | identical to `entries` here, since there are no dots to strip |
| `Dir.foreach(path) { }`, `Dir.open(path) { }` | **same** | |
| `Dir#read`, `#each`, `#each_child`, `#rewind`, `#close`, `#path` | **same** | |
| `Dir#seek`, `#tell`, `#pos` | **differs** | the cookie is an entry count and `seek` rewinds and skips (O(n)) |
| `Dir.pwd`, `getwd`, `chdir` (+ block) | **same** | |
| `Dir.mkdir(path[, mode])`, `rmdir`, `delete`, `unlink` | **same** | `mkdir` maps to `create(path, OREAD, DMDIR\|mode)` |
| `Dir.exist?`, `exists?`, `empty?` | **same** | |
| `Dir.chroot` | **differs** | always raises: 9front builds namespaces with `bind`/`mount`, not a process root |
| `Dir.glob` | **absent** | `Dir.entries(d).select { \|f\| f.end_with?(".rb") }` |
| `Dir.home` | **absent** | read `ENV["HOME"]` — note `ENV` is absent too; use `File.read("/env/home")` |

### No `.` and `..`

In Plan 9 these are *path syntax*, resolved by the kernel's `walk`, not
directory entries — the file servers even refuse to create names like that
(`cmd/bzfs/oramfs.c`, `create`: `return Ename` for `"."` and `".."`). So:

```ruby
Dir.entries("/tmp")            # => ["a", "b"]        not [".", "..", "a", "b"]
Dir.children("/tmp")           # => ["a", "b"]        same as entries here
```

Code that filters dot entries is harmless but unnecessary. Recursive walkers
that skip `"."`/`".."` to avoid infinite loops are still correct — they just
never see them.

**Order is server-defined.** Sort when it matters:

```ruby
Dir.entries(d).sort
```

---

## 6. Time, strftime, sleep

| item | status | notes |
|---|---|---|
| `Time.now`, `Time.at`, `Time.local`, `Time.utc`/`gm` | **same** | `now` has sub-second resolution from `nsec()` |
| `Time#to_i`, `#to_f`, `#year`…`#sec`, `#wday`, `#yday`, `#zone`, `#utc?`, `#to_s`, `#inspect` | **same** | |
| `Time` arithmetic and comparison | **same** | `t2 - t1` returns a Float |
| `Time#strftime` | **same** | full POSIX set: `%a %A %b %B %c %C %d %D %e %F %g %G %h %H %I %j %m %M %n %p %r %R %s %S %t %T %u %U %V %w %W %x %X %y %Y %z %Z %%`, plus `-`/`_`/`0` flags |
| `Time#strptime`, `Time.parse` | **absent** | not in `mruby-time` |
| **range** | **differs** | `time_t` is 32-bit, like Plan 9's `time()`: **1970 … 2038 only** |
| DST | **differs** | 9front has no DST flag, so `tm_isdst` is always `0`; the zone comes from `/env/timezone` and `localtime`/`gmtime` give the right offset for the instant |

---

## 7. Numbers, strings, collections

Everything here is core mruby, a phase-1 gem, or one of the port layers below, and behaves as in Ruby:

* `Integer` — arbitrary precision (`mruby-bigint`), `divmod`, `%`, `**`, `digits`,
  `bit_length`, `gcd`, `to_s(base)`, `times`/`upto`/`downto`/`step` — with the
  §0 caveat: a negative **constant** poisons whatever it touches, so
  `-7.divmod(2)` is wrong while `n = 7; -n.divmod(2)` is right
* `Float` — IEEE double, `round`/`floor`/`ceil`/`truncate`, `nan?`, `infinite?`
* `Rational`, `Complex`, `Math` (`mruby-rational`, `-complex`, `-math`)
* `String` — bytes only: no encodings, no `String#encode`, `length` counts
  bytes. `chars`, `strip`, `start_with?`, `ljust`, `center`, `squeeze` come from
  `mruby-string-ext`; `bytes`, `sub`, `gsub`, `chomp`, `upcase`, `split` are core
* `Array`/`Hash` — core plus `mruby-array-ext`/`hash-ext` (`dig`, `fetch`,
  `values_at`, `compact`, `flatten`, `transform_values`, `invert`)
* `Enumerable` — `sum`, `tally`, `filter_map`, `each_with_index`, `each_slice`,
  `sort_by`, `zip`, `flat_map` (`mruby-enum-ext`), `lazy` (`mruby-enum-lazy`)
* `Set`, `Struct`, `pack`/`unpack`, `ObjectSpace`, `GC`, `Fiber`, `Enumerator`,
  `Method`, `Object#then`/`tap`/`itself`, `Comparable#clamp`
* `JSON` — `JSON.parse` and `JSON::ParserError`, ours (`json9.c`) on top of
  9front's libjson; numbers become `Integer` when integral and in range,
  otherwise `Float`

Absent: `JSON.generate`, `Marshal`, `String#encode`, `Data`, `require`, and
anything needing threads or sockets.

---

## 8. Cheat sheet: CRuby idiom → what to write here

| you would write | write instead |
|---|---|
| `-7` | `n = 7; -n` (negative constants are broken, §0) |
| `defined?(Foo)` | `Object.const_defined?(:Foo)` |
| `printf("%d\n", x)` | `puts sprintf("%d", x)` |
| `File.join(a, b)` | `[a, b].join("/")` |
| `File.basename(p)` | `p.split("/").last` |
| `File.expand_path(p)` | `p.start_with?("/") ? p : Dir.pwd + "/" + p` |
| `Dir.glob("*.rb")` | `Dir.entries(d).select { \|f\| f.end_with?(".rb") }` |
| `Dir.entries(d).reject { \|e\| e.start_with?(".") }` | `Dir.entries(d)` (no dots to strip) |
| `require "lib"` | `eval(File.read("lib.rb"))` |
| `system("ls")` | not available |
| `at_exit { }` | not available |
| `ENV["HOME"]` | `File.read("/env/home")` (the file holds the raw value) |
| `sleep 0.5` | `sleep 0.5` — works, and really is half a second |
| `$stdin.gets` / `gets` | `IO.new(0).gets` |
| `t.to_s` for exact floats | `sprintf("%.17g", t)` |
| `Net::HTTP.get(uri)` | §2a: `/net/tcp` by hand for http; `tlsclient` for https |

---

## 9. Where to look next

* `selftest.c` — 113 executable cases showing the above in use; run `./selftest`.
* `PORTING.md` §4 — every workaround and its cause, with `cmd/…` references.
* `PORTING.md` §7.8 — which method lives in which gem.
* `PORTING.md` §7.9 — why `Dir` is the upstream gem but `IO` is ours.

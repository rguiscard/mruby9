# mruby on 9front — port layer (prototype, arm64)

`mruby.c` and `mruby.h` are the **unmodified** amalgamation
(generated on macOS/arm64), copied into this directory.  This directory adds
everything needed to build them with the 9front toolchain (`7c`/`7l`).
Nothing here edits the generated files: all adaptation happens through `-D`
flags, shadowing headers on the `-I` path, and seven extra object files.
`hello.c` is ours (a 20-line smoke test, now printing through the port's IO
layer); `selftest.c` is the regression suite.

> **Writing Ruby:** read `RUBY.md` — what is available, what differs from
> CRuby (negative constants, `defined?`, `Dir` entries, 32-bit `Time`), and
> what is absent with the workaround.
>
> **Maintaining this against a new mruby release:** read `PORTING.md` and run
> `./check-port.sh mruby.c mruby.h` after regenerating the amalgamation.  The
> guide records why each workaround exists, how to tell whether it is still
> needed, and what adding a gem such as `mruby-io` will require.

## Build

```
cd /workspace/port9
mk            # or: mk all — builds ./hello
mk selftest   # builds ./selftest (124 cases)
mk mruby9     # builds ./mruby9, the script runner

./hello       # expected: Result: [2, 4, 6]
./mruby9 examples/hello.rb one two
./mruby9 examples/cal.rb 11 2026
./mruby9 examples/wttr.rb           # needs: h9 --net-allow 'tcp!wttr.in!80' rc
rc examples/https example.com       # https via /bin/tlsclient (TLS 1.2)
./mruby9 examples/rbedit_test.rb    # editor tests, no console needed
rc examples/rbsh                    # rc with editing, history, completion
```

`examples/rbsh` is an installed-shaped tool, not a demo: the header has the
three `cp` lines that put `mruby9` in `/$cputype/bin`, `rbedit.rb` in
`/rc/lib` and `rbsh` in `/rc/bin`, after which `rbsh` is just a command.  It
is a *front end* to rc -- the line is edited in Ruby and executed by rc with
`. -i` -- so nothing about rc's semantics changes.

Manual equivalent (what the mkfile does):

```
7c -p -Iinclude -I. -DMRB_64BIT -DMRB_BIGINT_POOL_SIZE=0 \
   -DMRB_USE_CUSTOM_RO_DATA_P -DMRB_USE_VM_SWITCH_DISPATCH -o mruby.7 mruby.c
7c -p -Iinclude -I. -DMRB_64BIT ... -o hello.7 hello.c
7c -p -Iinclude -I. ... -o rodata.7 rodata.c
7c -p -Iinclude -I. ... -o math9.7  math9.c
7c -p -Iinclude -I. ... -o compat.7 compat.c
7l -o hello hello.7 mruby.7 rodata.7 math9.7 compat.7 \
   /arm64/lib/libstdio.a /arm64/lib/libc.a
```

mk syntax gotcha (already handled in the mkfile): mk expands `${...}` in its
own context, but **recipe lines are executed by rc** (`cmd/mk/plan9.c`:
`rc -e -Ic <recipe>`), and rc has no `${...}` — that is rc's block syntax.
Recipes therefore use plain `$var`, which rc expands from the environment mk
exports.  Using `${TARG}` in a recipe gives `token '{': syntax error`.

## The flags that make kencc work

| Flag | Reason |
|---|---|
| `-p` | **Required.** kencc's built-in preprocessor (`cmd/cc/macbody`, `mactab[]`) understands only `#ifdef`, `#ifndef`, `#else`, `#endif`. There is no `#if <expr>` and no `#elif`. `mruby.h` is full of `#if`, so `/bin/cpp` must preprocess. |
| `-B` | `mrb_noreturn` expands to nothing under kencc (no `__STDC_VERSION__`, no `__GNUC__`), so functions ending in `mrb_raise()` look like they fall off the end. `-B` turns `no return at end of function` into a warning (`cmd/cc/pgen.c:79`) and suppresses `function not declared` (`cmd/cc/com.c:621`). |
| `-DMRB_LINK_TIME_RO_DATA_P` | mruby.h:1542 has `#ifndef MRB_LINK_TIME_RO_DATA_P` / `#define mrb_ro_data_p(p) FALSE` **outside** the `MRB_USE_CUSTOM_RO_DATA_P` branch, so without this our own definition is rewritten into `mrb_bool FALSE {`. |
| `-DMRB_USE_CUSTOM_RO_DATA_P` | Turns `mrb_ro_data_p()` into an external symbol we provide (`rodata.c`). |
| `-DMRB_USE_VM_SWITCH_DISPATCH` | Redundant: `mruby.c:28112` already selects switch dispatch when `__GNUC__`/`__clang__`/`__INTEL_COMPILER` are absent. Kept explicit. |
| `-DMRB_64BIT` | Skips `mruby.h:156`'s `#if UINT64_MAX == SIZE_MAX` probe. |
| `-DMRB_BIGINT_POOL_SIZE=0` | The pool path (default 512) needs a compound literal with designated initialisers in `MPZ_CTX_INIT`; kencc's `tcom()` has no `OELEM` case (`cmd/cc/com.c:81` → `unknown op in type complex: ELEM`). Setting 0 selects the plain `mrb_state*` path. |
| `-DMRB9_BIGINT_FWD` (mruby.c only) | Setting the pool size to 0 also drops the bigint forward declarations (`mruby.c:83280-83284`), because they sit inside the `#else` branch, so calls before the definitions become implicit `int` declarations (`external redeclaration of: mpz_mul`). `include/mruby9.h` re-declares the five affected functions K&R-style, for that one compile only. |

Deliberately **not** using the bigint pool path: it needs a compound literal
with designated initialisers, which kencc parses (`cc.y:675`, `cc.y:302-312`)
but cannot type-check (`tcom()` has no `OELEM` case).  See `mruby9.h`.

### Why the mkfile overrides `CFLAGS`

9front's `/$objtype/mkfile` sets `CFLAGS=-FTVw`. The mkfile sets `CFLAGS=-FV`:

* **`-T` dropped.** It makes `zname()` (`cmd/7c/swt.c:472`) emit a type
  signature for every symbol, which `7l` cross-checks between objects.
  `signat()` (`cmd/cc/dcl.c:1099`) hashes a struct's *members*, and
  `struct mrb_state` is incomplete at `mruby.h:1122` (the boxing declarations)
  but complete at `mruby.h:1915`. The same symbol therefore gets two hashes:

  ```
  incompatible type signatures ac47533(mruby.7) and 59c1f54b(hello.7) for mrb_open
  ```

  The ABI is unaffected (`mrb_state` is only ever passed as a pointer), so
  this is a declaration-order artifact and the check has to go.
* **`-w` dropped.** `warn()` is gated on `debug['w']` (`cmd/cc/sub.c:1267`),
  so this silences the ~400 warnings the amalgamation produces. Add `-w` back
  to `CFLAGS` when you want them.

Because `-p` routes the source through `cpp`, the `#pragma` lines still reach
kencc: `cmd/cpp/cpp.c` only consumes `#pragma once` and re-emits the rest of
the row verbatim, so the `#pragma lib "…"` autolib records in the Plan 9
headers keep working.  The mkfile names `libstdio.a`/`libc.a` explicitly
anyway; `7l`'s `addlib()` de-duplicates by path.

## Header shims (`include/`)

Plan 9's native libc has no ANSI headers.  `<u.h>` is **not** in
`/sys/include` on 9front: it lives in `/$objtype/include`
(`/arm64/include/u.h` here).  It has no include guard and defines the union
tag `FPdbleword`, so `include/u.h` shadows it with a guard that pulls in the
real file by arch path; `include/libc.h` is then the only shim that mentions
`<u.h>`:

* `u.h` — guarded shadow of `/$objtype/include/u.h`
* `libc.h` — guarded wrapper: `#include <u.h>` then `/sys/include/libc.h`
* `stdio.h`, `ctype.h` — wrappers plus the few missing declarations

(`libc.h` also has no include guard and needs the u.h types, which is why the
wrapper exists at all.)

The rest are the missing ISO headers: `stddef.h`, `stdint.h`, `inttypes.h`,
`limits.h`, `float.h`, `errno.h`, `assert.h`, `string.h`, `stdlib.h`,
`setjmp.h`, `stdarg.h`, `unistd.h`, `sys/types.h`, and a self-contained
`math.h` (9front ships no native one; only APE has `math.h`).

Design notes:

* **Plan 9 C is ILP32 with 64-bit pointers** (`cmd/7c/txt.c` `ewidth[]`:
  `SZ_INT=4`, `SZ_LONG=4`, `SZ_IND=8`, `SZ_VLONG=8`). `long` is 32-bit even on
  arm64, so `size_t` is `usize`, `uintptr_t` is `uintptr`, and
  `ptrdiff_t`/`intptr_t`/`ssize_t` are `vlong` — never `unsigned long`.
  Getting this wrong shows up as `stupid shift: 32` and
  `conversion of pointer to shorter integer` in mruby.h's boxing macros.
* `int64_t` is `vlong` (what kencc maps `long long` to) so that `"lld"`,
  `"llu"`, `"llx"` match Plan 9's `fmt` varargck types.
* `inttypes.h` uses `"lld"`-style verbs for 64-bit and plain `"d"`/`"u"`/
  `"x"` for 8/16-bit (those are promoted to `int`).
* The shims include `<libc.h>` (which pulls in `<u.h>` once) and rely on
  kencc not comparing
  `const` in type compatibility (`cc/dcl.c` `rsametype()` checks only
  `etype` and `GNORET`), so mruby passing `const char *` to Plan 9's
  `char *` prototypes is accepted.
* `math.h` maps `isnan`/`isinf`/`INFINITY`/`NAN`/`HUGE_VAL` onto
  `isNaN()`/`isInf()`/`Inf()`/`NaN()` from `libc/port/nan.c`, and defines
  `signbit` as a `static inline` function (no compound literals).
* Two Plan 9/mruby name clashes are neutralised in `libc.h`:
  * `#undef nil` — `<u.h>` defines it as `((void*)0)`, but mruby uses `nil`
    as a plain identifier (`mrb_value nil = mrb_nil_value();`,
    `NEW_NODE(nil, NODE_NIL)`), which becomes a cast expression.
  * `mrb_static_assert` is defined as a no-op — kencc does not
    constant-fold the `(exp) ? 1 : -1` array size in mruby.h's portable
    static_assert. The layout invariants it would check are re-checked at
    runtime instead, once, in `rodata.c`'s `layout_check()`.

## Added C files

* `rodata.c` — `mrb_ro_data_p()`.  Default is conservative `FALSE` (literals
  are copied to the heap; correct, marginally slower).  Compile with
  `-DMRB9_ETEXT_RODATA` to use the linker's `etext`/`edata` bounds instead.
  It also runs a one-shot `layout_check()` the first time mruby calls it,
  because the compile-time asserts are disabled (see above): it reports a
  catch-handler size other than 13, `mrb_value` size mismatch, differing
  `RHash.iv`/`RObject.iv` offsets, or pointers that are not 8 bytes.
* `math9.c` — `acosh asinh atanh cbrt copysign erf erfc expm1 fmax fmin
  log1p log2 round trunc`, i.e. the C99 functions Plan 9's libc lacks (mruby
  also references `asinh`/`acosh`/`atanh`, but its fallbacks for those sit
  inside `#if _MSC_VER <= 1700`). `erf` uses Abramowitz & Stegun 7.1.26
  (|err| < 1.5e-7); `erfc` is `1-erf`. `isfinite` is a macro in `math.h`
  (`!isinf && !isnan`), since mruby.h only defines it for old MSVC.
* `compat.c` — `errno`, `exit(int)`, `isatty(int)`, `alloca()`, a
  `strndup` fallback, and `mrb_protect()`.  The last one is declared in
  `mruby.h:6382` but never defined by the amalgamation (only
  `mrb_protect_error()`, `mruby.c:27110`, is emitted), so it is built on top
  of that.  Remove it if a future amalgam starts emitting `mrb_protect()` —
  it would then be a duplicate symbol.

## Known behaviour differences

1. **`errno` is never set by libc.** `Integer()`/`Float()` overflow
   saturates or becomes infinity instead of raising `RangeError`.  Only
   affects the ERANGE checks in `readint.c`/`readfloat.c`.
2. **VM dispatch is the `switch` variant** — roughly 1.5–2× slower than the
   computed-goto build.
3. **`erfc` loses precision for large positive arguments**; `erf` is good to
   ~1.5e-7.
4. **Deep Ruby recursion** may hit a Plan 9 stack-overflow note instead of
   mruby's `SystemStackError`; Plan 9 grows stacks differently.
5. `mrb_p`/`mrb_show_version` call `isatty()`; on a terminal `/dev/cons`
   path it matches libstdio's own test, otherwise it returns 0 and the extra
   `fflush` is skipped.
6. **`alloca()` is `malloc()`.** Bison's skeleton hardcodes
   `#define YYSTACK_USE_ALLOCA 1` (mruby.c:46803) and its `#define
   YYSTACK_ALLOC alloca` cannot be overridden by `-D`, while `YYSTACK_FREE`
   is a no-op in that path. The initial parse stack is a local array, so this
   only triggers on inputs that grow it; those leak a few hundred bytes per
   parse. The clean fix is regenerating the amalgam with
   `YYSTACK_USE_ALLOCA 0`, which selects Bison's `YYMALLOC`/`YYFREE`.
7. **`.mrb` bytecode is not interoperable.** kencc rounds a struct's total
   size up to 8 bytes (`Asu2`, `cmd/7c/swt.c:595` → `w = SZ_VLONG`), so
   `sizeof(struct mrb_irep_catch_handler)` is 16 rather than the 13 the RITE
   format fixes. Every in-memory use of the table goes through that
   `sizeof` — codegen allocates/packs with it (`mruby.c:46625`, `:46639`),
   irep copy uses it (`:46428`), and the VM walks the table with struct
   pointer arithmetic (`:27914`, `:28748`) — so `rescue`/`ensure` are
   consistent and correct. Only `mrb_dump_irep`/`mrb_load_irep` disagree with
   other mruby builds. `rodata.c` prints one line about this on the first
   `mrb_ro_data_p()` call.
8. **Negative integer literals in `-2`…`-255` are wrong (open; not
   port-specific).** `-7` evaluates to `4294967289`. Two kencc bugs:
   `unsigned short` promotes to `unsigned int` instead of `int`
   (`cmd/cc/com.c:816`), so the VM's `SET_FIXNUM_VALUE(regs[a], -b)`
   (`b` is `uint16_t`, opcode `OP_LOADINEG`) negates in unsigned 32-bit; and
   `(vlong)` of a negative *constant* goes through `MOVZW`/`MOVNW`
   (`cmd/7c/txt.c:745`, `cmd/7l/asmout.c:487`) and zero-extends. `-1` and
   `-256`… are fine (different opcodes). See `PORTING.md` §4.13 for the repro
   and the two fixes; `selftest`'s `diag.mag` shows the pattern directly.
9. **The whole float↔string path is mruby's own code, and it is not exact.**
   `Float#to_s` uses `mrb_format_float(…, 'g', 15, …)` (`mruby.c:21918`), 15
   significant digits with no round-trip retry, so `(1.0/3).to_s.to_f !=
   1.0/3`. In the other direction `String#to_f` uses mruby's own
   `mrb_read_float` (`mruby.c:2523`) — the amalgamation makes **no** libc
   `strtod`/`strtoll` call at all. That parser accumulates digits as integers
   and then does `frac_part * mrb_pow10(-frac_digits)`, so `"0.3".to_f` is
   `3.0 * 1e-1` = `0.30000000000000004`, one ulp above the correctly rounded
   value. Consequences: `0.1 + 0.2 == "0.3".to_f` is `true` here while
   `0.1 + 0.2 == 0.3` is `false`. All of this is identical on every platform,
   so none of it is a port artifact — `diag.float`/`diag.fparse` show it.

## Regression test

```
mk selftest
./selftest        # 124 cases, 1 failed (the kencc bug in PORTING.md 4.13)
```

Self-checking: each case compares `result.inspect` against an expected string,
so `0 failed` is a real statement and a regression prints both values.
Coverage is aimed at the parts the port had to touch:

| Group | Cases | Why |
|---|---|---|
| exceptions | 9 | the catch-handler table (16-byte entries under kencc), `ensure` with `return`/`break`/raise, `retry`, `throw`/`catch`, several handlers in one irep |
| bigint | 4 | `-DMRB_BIGINT_POOL_SIZE=0` plus `include/mruby9.h`, including `2**63`/`2**64` boundaries |
| math | 14 | every `math9.c` fill-in, plus `Math.log2(8) == 3.0` and `round` half-away-from-zero |
| strings/collections | 7 | `mrb_ro_data_p() == FALSE` path (literals heap-copied), embedded NUL, `Array.new(3)`/sparse assignment (the `nil` identifier path) |
| gc | 3 | cycles, 3000 short strings, 20000 objects |
| parser | 1 | a 2000-statement program — the only thing that grows Bison's stack past `YYINITDEPTH` and so exercises `alloca()` |
| fiber/enumerator/blocks | 13 | VM stack switching, `Enumerator#next`, lazy enumerators, `define_method`, `method_missing`, `&:sym` |
| gems (phase 1) | 17 | `sprintf`/`format`/`String#%` (incl. `%*d`, `%.3s`, `%{name}`), `Struct` (members, `==`, `to_a`, `to_h`, subclass with a method), `pack`/`unpack` (`C*`, `N`/`V` endianness, `f`/`d`, `a5`, `U`), metaprog (`const_get`/`const_set`, `define_method`, `instance_variable_*`, `class_eval`) |
| io (`io9.c`) | 13 | `puts`/`print`/`p` with `$stdout` redirected to a real file, `puts` flattening arrays and handling `nil`, `File.write`/`read`/`size`/`exist?`/`file?`/`directory?`/`delete`, `File.open` with a block, the full `open`→`errstr`→`mrb9_seterrno`→`Errno::ENOENT` chain, `IOError` on a closed stream; then `gets` at EOF, `readlines`/`each_line` (including the Enumerator path), `seek`/`pos`/`rewind` with the read buffer, `eof?`, append mode, `each_byte`, and `File::Stat` (`size`, `ftype`, `DMDIR` on a directory, `mtime`) |
| dir (`mruby-dir`) | 7 | `Dir.entries`, `foreach`, `read` to exhaustion, `open` with a block, `mkdir`/`rmdir`/`exist?` round trip, `pwd`/`chdir` with restore, and `Dir.exist?` false for a regular file — all with `.`/`..` subtracted, because 9front never reports them |
| time (`time9.c`) | 8 | `sleep` timed in C against `nsec()` (the ms trap), `Time.at`/`Time.utc` field access, `strftime` across format families (`%a %A %b %B %e %j %V %u %w %I %p %F %T %D %s`), `Time#to_s`/`#zone`, `Time` arithmetic and comparison, `Time.now`, and `File.mtime`/`#atime` returning `Time` |
| json (`json9.c`) | 11 | objects, arrays, strings, integral vs float numbers, booleans, null, nesting, and malformed/trailing input raising `JSON::ParserError` |

Each snippet runs under `mrb_protect()`, because an unprotected `raise`
longjmps to `mrb->jmp == NULL` and `exc_throw()` calls `mrb_print_error()` +
`abort()` (`mruby.c:25552`) before the host can inspect the exception.

## Status

Working on 9front/arm64: `hello` prints `Result: [2, 4, 6]` (from Ruby, via the
port's `puts`) and `mk selftest` passes 123 of 124 — the single failure is the
kencc bug in `PORTING.md` §4.13, kept on purpose — covering
`rescue`/`ensure`/`retry`/`throw`, `Set`, `Rational`, `Complex`, mruby-bigint
boundaries, every `math9.c` fill-in, fibers, enumerators, three GC stress
loops, the phase-1 gems (`sprintf`, `Struct`, `pack`, `metaprog`), the
`io9.c` layer, `Time`/`strftime`, and `Dir` from `mruby-dir`.

The questions that shaped the port are all answered:

* `<u.h>` lives in `/$objtype/include`, not `/sys/include`, and does supply
  `va_list`/`va_start` (otherwise nothing in the system would compile).
* 9front has **no native `/sys/include/math.h`** — only APE has one — so
  `include/math.h` is self-contained.
* `/bin/cpp` exists; `7c -p` uses it.
* `mrb_ro_data_p()` still returns `FALSE`.  Trying
  `-DMRB9_ETEXT_RODATA` (see `rodata.c`) is a startup-time optimisation only:
  it lets literals and interned symbols point at static storage instead of
  being copied into the heap.  If the link fails on `etext`/`edata`, the
  default is already correct.

## Suggested next steps

Done: `mruby.7` compiles, `hello` links and prints `Result: [2, 4, 6]`, and
`mk selftest` passes 123 of 124 (the one failure is §4.13).

See `PORTING.md` §10 for the full list.  In short:

1. **amd64.** Change the one arch-specific line in `include/u.h`
   (`/arm64/include/u.h` → `/amd64/include/u.h`) and re-run.  `SZ_LONG` is 4
   and `SZ_IND` is 8 on both, so nothing else should move.
2. **More coverage than `selftest`.** The amalgamation ships no test suite, so
   `mrbtest` is not available here; either port mruby's `test/` tree against
   this build, or extend `selftest.c` (Fiber, `Enumerable`, `Struct`,
   `sprintf`-free formatting, larger GC pressure).
3. **`mrb_ro_data_p()` via `etext`/`edata`** (`-DMRB9_ETEXT_RODATA`), a
   startup-time win only.
4. **`errno` coverage.** `mrb9_seterrno()` maps the file-system error strings;
   `/net` and `/proc` phrase theirs differently, so add fragments when those
   get used. Separately, `Float("1e400")` returns `Infinity` with no
   `RangeError` — mruby's parser has its overflow check compiled out, so that
   is upstream behaviour.
5. **`alloca`.** Replace the `malloc` stand-in with a bump arena, or
   regenerate the amalgam with `YYSTACK_USE_ALLOCA 0`.
6. **`.mrb` interop.** Not fixable without touching mruby.h: it needs
   `sizeof(struct mrb_irep_catch_handler) == 13`, i.e. `#pragma pack`-style
   control that cannot be scoped to that one struct from outside.

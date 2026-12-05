# Porting mruby to 9front — maintainer's guide

How `port9/` adapts the generated `mruby.c`/`mruby.h` amalgamation to 9front,
what to re-check when the amalgamation is regenerated (new mruby release, new
gem set), and what to do when a new gem such as `mruby-io` arrives.

For what Ruby code can actually use, see `RUBY.md` — this file is about
keeping the port building.

Tested with: mruby amalgamation built on macOS/arm64 (36 gems, `MRB_INT64`,
word boxing), 9front arm64, kencc `7c`/`7l`.

| Document | Contents |
|---|---|
| §1 | ground rules |
| §2 | what the port layer is |
| §3 | the 9front facts everything else follows from |
| §4 | workaround catalogue (symptom → cause → neutralisation → re-check) |
| §5 | release upgrade procedure |
| §6 | `check-port.sh` |
| §7 | adding a gem: `mruby-io` worked example |
| §8 | debugging playbook (error message → cause) |
| §9 | invariants and their runtime checks |

---

## 1. Ground rules

1. **`mruby.c` and `mruby.h` are never edited.** They are generated; hand edits
   are lost on the next release and hide real incompatibilities. Everything
   lives in `port9/` and is applied through three mechanisms only:
   * `-D` flags on the `7c` command line (see the mkfile),
   * headers in `port9/include/` that shadow the system ones on the `-I` path,
   * our own `.c` files (`compat.c`, `math9.c`, `rodata.c`).
2. **Every workaround must be justified by a kencc/9front fact, not by
   taste.** §3 lists those facts with the source lines that establish them, so
   a future maintainer can tell "still true" from "stale".
3. **Re-check, don't assume.** `check-port.sh` (§6) mechanically verifies each
   assumption against the current amalgamation.
4. **Silence is not success.** The build runs with `-w` off and `-T` off
   (§4.9), so warnings and type-signature mismatches are not reported. The
   runtime layout check in `rodata.c` and `selftest` are the substitute.

---

## 2. What the port layer is

```
port9/
  mkfile                  build (7c/7l), all flags documented inline
  check-port.sh           verifies port9/'s assumptions against mruby.c/mruby.h
  PORTING.md              this file (maintainer guide)
  RUBY.md                 what Ruby you can write: available, differing, absent
  include/                missing ISO headers + guarded wrappers
    u.h                   guarded shadow of /$objtype/include/u.h
    libc.h                guarded wrapper: <u.h> then /sys/include/libc.h
    stdio.h ctype.h       wrappers + the few missing declarations
    stddef stdint inttypes limits float errno assert string stdlib
    setjmp stdarg unistd sys/types math mruby9 port9 time dirent
    sys/time sys/stat
  io9.c                   IO/File layer: Kernel#puts/print/p, $stdout/$stderr,
                          IO#gets/each_line/seek/pos/eof?, File::Stat
                          from Dir, File.read/write/exist?/size/delete
  time9.c                 POSIX time layer (Tm <-> struct tm) + Kernel#sleep
  json9.c                 JSON.parse and JSON::ParserError on 9front libjson
  posix9.c                POSIX dir/stat shims for hal-posix-dir (opendir,
                          readdir, seekdir/telldir, mkdir/rmdir/getcwd, stat)
  compat.c                errno (+ 9front errstr mapping), exit, isatty,
                          alloca, strndup, mrb_protect
  math9.c                 C99 libm functions Plan 9 lacks
  rodata.c                mrb_ro_data_p() + one-shot layout check
  mruby9.c                the script runner (`mruby9 file.rb`, `-e`, `-`, `-v`)
  selftest.c              124-case regression test (exceptions, gems, io, GC, math, parser)

Total ≈2,000 lines against 97k lines of generated code.

**What depends on what** (all of it one-way, so the order of the init calls in
`hello.c`/`selftest.c` is the only thing to get right):

| file | needs | notes |
|---|---|---|
| `compat.c` | `mruby` | the errno table is filled from `Errno.__errno_define` at startup, so it needs `mruby-errno` at *runtime* but not at link time |
| `io9.c` | `compat.c` (`mrb9_sys_fail`) | soft-needs `mruby-time`: `File::Stat#mtime` returns `Time` when the gem is linked and Integer seconds otherwise |
| `time9.c` | nothing from the port | plain POSIX shims over `Tm`/`nsec()` |
| `posix9.c` | `compat.c` (`mrb9_seterrno`) | serves `mruby-dir`'s HAL |
| `json9.c` | nothing from the port | `JSON.parse` over 9front libjson; numbers become Integer/Float |
| `math9.c`, `rodata.c` | nothing | independent |
| `hello.c`, `selftest.c`, `mruby9.c` | all of the above | call `mrb9_errno_init` → `mrb9_io_init` → `mrb9_time_init` → `mrb9_json_init`, in that order |

Nothing in `time9.c` or `mruby-time`/`mruby-strftime` refers to `IO`, `File`
or `Dir`: the amalgamation links without `mruby-io`, which is the proof. The
dependency runs the other way (IO's `File::Stat` wants `Time`), and it is a
soft one.

---

## 3. The 9front facts that drive the port

### 3.1 Plan 9 C is ILP32 with 64-bit pointers

`cmd/7c/txt.c:1411` (`ewidth[]`), arm64:

```
SZ_CHAR 1   SZ_SHORT 2   SZ_INT 4   SZ_LONG 4   SZ_IND 8   SZ_VLONG 8   SZ_DOUBLE 8
```

`long` is **32-bit**, `vlong` is the 64-bit type, pointers are 8 bytes, and
`u.h` provides the pointer-sized aliases `usize` and `uintptr`.

Consequences for the shims:

| ISO type | must be | never |
|---|---|---|
| `size_t` | `usize` | `unsigned long` |
| `uintptr_t` | `uintptr` | `ulong` |
| `ptrdiff_t`, `intptr_t`, `ssize_t`, `off_t` | `vlong` | `long` |
| `int64_t` / `uint64_t` | `vlong` / `uvlong` | — |
| `LONG_MAX` / `ULONG_MAX` | 2³¹−1 / 2³²−1 | LP64 values |

Getting this wrong shows up as `stupid shift: 32` and
`conversion of pointer to shorter integer` in mruby.h's boxing macros, and as
silent 32-bit truncation everywhere else. `SIZE_MAX`/`UINT64_MAX` stay 2⁶⁴−1
because `usize` is 8 bytes.

### 3.2 No ANSI headers; `u.h` is not in `/sys/include`

Native `/sys/include` has no `stdint.h`, `stddef.h`, `string.h`, `stdlib.h`,
`limits.h`, `float.h`, `setjmp.h`, `errno.h`, `inttypes.h`, `assert.h`,
`sys/types.h`, `unistd.h`, and **no `math.h`** (only APE has one).

`<u.h>` lives in `/$objtype/include` (`/arm64/include/u.h`); cpp searches
`/$objtype/include` before `/sys/include` (`cmd/cpp/nlist.c:83-96`).

`<u.h>` and `<libc.h>` have **no include guards**, and `<libc.h>` assumes
`<u.h>` was included first (it uses `usize`, `uintptr`, `Rune`, `Tm`,
`jmp_buf`, `va_list`). Hence the guarded wrappers, and hence `include/u.h`
pulling the real file in by arch path so `FPdbleword` cannot be declared
twice.

### 3.3 kencc's built-in preprocessor has no `#if`

`cmd/cc/macbody`, `mactab[]` implements only `ifdef`, `ifndef`, `else`,
`endif`, plus `line`, `define`, `include`, `undef`, `pragma`. There is no
`#if <expr>` and no `#elif`. `-p` (`cmd/cc/lex.c:5,270`) runs `/bin/cpp`, which
supports `#elif`, `#eval`, variadic macros (`cmd/cpp/macro.c:483`) and passes
`#pragma` lines through to kencc (only `#pragma once` is consumed), so the
`#pragma lib "…"` autolib records still work.

### 3.4 Structs are padded to a multiple of 8 bytes

`cmd/7c/swt.c:595` (`align()`, `Asu2`): `w = SZ_VLONG` at the end of a struct.
So `struct mrb_irep_catch_handler` (1 + 4 + 4 + 4 = 13 bytes) is **16** here.

Every in-memory use of the catch-handler table goes through that `sizeof`
(codegen `mruby.c:46625`, packing `:46639`, irep copy `:46508`, VM walk
`:27914`, `:28748`), so `rescue`/`ensure` are correct. Only the RITE binary
format — which fixes the entry stride at 13 — disagrees, so
`mrb_dump_irep`/`mrb_load_irep` do not interoperate with other mruby builds.
`read_irep`'s own `mrb_static_assert(sizeof(...) == 13)` is one of the asserts
disabled in §4.5.

### 3.5 Other kencc properties the port relies on

| Property | Evidence | Why it matters |
|---|---|---|
| `//` comments, `long long`→`vlong`, `LL`/`ULL` suffixes, `inline`, `restrict`, mixed declarations, `for (int i…)` | `cmd/cc/lex.c:624,869,956,1166`; `cmd/cc/sub.c:1229`; `cmd/cc/cc.y:379,424,1152` | mruby.c is C99-flavoured; none of this needs work |
| `inline` is a **no-op specifier** (`cc.y:1152`), so `static inline` == `static` | as above | `MRB_INLINE` functions are emitted per-TU; no inline semantics to emulate |
| bitfields on `char`/`uchar` are "int-like" | `cmd/cc/sub.c:1590` `typeiinit[]` includes `TCHAR`,`TUCHAR` | `mrb_bool x:1` compiles |
| `const` is ignored in type compatibility | `cmd/cc/dcl.c:996` `rsametype()` compares `etype`+`GNORET` only | mruby passing `const char*` to Plan 9's `char*` prototypes is accepted |
| compound literals `(T){…}` parse | `cmd/cc/cc.y:675` | but see the `OELEM` gap below |
| designated initialisers parse | `cmd/cc/cc.y:302-312` | ditto |
| designated init inside a compound literal does **not** type-check | `cmd/cc/com.c:81` — `tcom()` has no `OELEM` case → `unknown op in type complex: ELEM` | forces `-DMRB_BIGINT_POOL_SIZE=0` (§4.4) |
| `-T` emits per-symbol type signatures | `cmd/7c/swt.c:472` `zname()`; `7l` compares them in `cmd/7l/obj.c:768` | false positives here (§4.9) |
| `-B` downgrades "no return at end of function" | `cmd/cc/pgen.c:79` | §4.2 |
| `-w` gates all warnings | `cmd/cc/sub.c:1267` | quiet build |

### 3.6 Native libc coverage

Available: `open create read write pread pwrite seek dup pipe fstat`(3-arg 9P
stat)` dirstat dirfstat dirwstat access remove getpid time localtime gmtime
tm2sec errstr fd2path readn qsort`, all `mem*`/`str*` (incl. `strdup`,
`strtod`, `strtoll`), `setjmp/longjmp`, `atexit`, `abort`, `getenv`, ctype
macros, and the C89 math set plus `NaN/Inf/isNaN/isInf`.

`libstdio.a` adds `FILE`, `printf/fprintf/snprintf/vsnprintf`,
`fopen/fdopen/fileno/fread/fwrite/fseek/ftell/feof/ferror/setvbuf/ungetc/putc`
and a **static** `isatty`.

Missing (supplied by `port9/`): `errno`, `exit(int)`, `isatty`, `alloca`,
`strndup`, `mrb_protect`, `isfinite`, and the C99 libm functions
`acosh asinh atanh cbrt copysign erf erfc expm1 fmax fmin log1p log2 round
trunc`.

---

## 4. Workaround catalogue

Each entry: **symptom** (what you see if it is missing), **cause** (with the
source line), **neutralisation**, **re-check**.

### 4.1 `-p` — use the external ANSI preprocessor

* Symptom: `unknown #: if` / `unknown #: elif`, or nothing compiles at all.
* Cause: §3.3. mruby.h is full of `#if defined(...) && ...`.
* Neutralisation: `-p` in `XCFLAGS`.
* Re-check: `grep -c '^#if ' mruby.h`.

### 4.2 `-B` — lenient diagnostics

* Symptom: `no return at end of function: .ret` (an error) for functions that
  end in `mrb_raise()`, e.g. `mrb_str_bytesplice`.
* Cause: `mrb_noreturn` expands to nothing for kencc (mruby.h's chain needs
  `__STDC_VERSION__ >= 201112L`, `__GNUC__` or `_MSC_VER`), so kencc cannot
  know `mrb_raise` never returns and `cmd/cc/pgen.c:77` treats the function as
  reachable-fall-through.
* Neutralisation: `-B` (also suppresses "function not declared",
  `cmd/cc/com.c:621`).
* Re-check: `grep -n 'define mrb_noreturn' mruby.h` — if the non-GCC branch
  becomes `_Noreturn`, `-B` may be droppable (but is harmless).

### 4.3 `-DMRB_LINK_TIME_RO_DATA_P` — defeat a misplaced `#define`

* Symptom: `syntax error, last name: 0` in `rodata.c`, i.e. our
  `mrb_bool mrb_ro_data_p(const char *p)` rewritten into `mrb_bool FALSE {`.
* Cause: mruby.h:1542 puts
  `#ifndef MRB_LINK_TIME_RO_DATA_P` / `# define mrb_ro_data_p(p) FALSE`
  **outside** the `MRB_USE_CUSTOM_RO_DATA_P` branch, so defining only
  `MRB_USE_CUSTOM_RO_DATA_P` still macro-rewrites the name. It also means
  mruby.c's own calls never reach the function.
* Neutralisation: define both `-DMRB_USE_CUSTOM_RO_DATA_P` and
  `-DMRB_LINK_TIME_RO_DATA_P`.
* Re-check: `grep -n 'define mrb_ro_data_p' mruby.h`.

### 4.4 `-DMRB_BIGINT_POOL_SIZE=0` + `include/mruby9.h`

* Symptom A: `unknown op in type complex: ELEM`, `constructor list too long`,
  `incompatible types … for op "STRUCT"` — with the pool path (any non-zero
  value, 512 default).
* Cause A: `MPZ_CTX_INIT` uses a compound literal with designated
  initialisers; kencc parses it but `tcom()` has no `OELEM` case (§3.5).
* Symptom B: `external redeclaration of: mpz_mul` (and friends), with
  `GLOBL FUNC INT` vs `STATIC FUNC(...) VOID`.
* Cause B: the bigint forward declarations sit **inside** the
  `#if MRB_BIGINT_POOL_SIZE == 0 … #else` branch (mruby.c:83226-83298), so
  setting the size to 0 drops them; calls that precede the definitions then
  become implicit `int` declarations, and the later `static void` definition
  conflicts (`cmd/cc/dcl.c:1389`).
* Neutralisation: pool size 0 **plus** K&R-style re-declarations in
  `include/mruby9.h`, enabled only for the mruby.c compile
  (`-DMRB9_BIGINT_FWD`, `$MRB9CFLAGS` in the mkfile). An empty parameter list
  keeps `sametype()` happy (`rsametype()` returns 1 when one side has
  `down == T`) and the linkage stays `static`.
* Re-check: `check-port.sh` compares the names in `mruby9.h` against
  `mruby.c`; if the build reports `external redeclaration of: mpz_*`, add the
  new function to `mruby9.h`.

### 4.5 `mrb_static_assert` → no-op

* Symptom: `array size must be a positive constant`.
* Cause: mruby.h's portable fallback is
  `struct { char x[(exp) ? 1 : -1]; }`; kencc does not constant-fold `?:` in
  an array size.
* Neutralisation: `include/libc.h` defines `mrb_static_assert(...)` as
  `extern int _mrb_static_assert_noop` (valid at file scope and inside
  functions); mruby.h guards its own dispatcher with
  `#ifndef mrb_static_assert`, so ours wins.
* Consequence: the layout invariants are unchecked at compile time — hence the
  runtime check in `rodata.c` (§9).
* Re-check: `grep -n 'char x\[(exp) ? 1 : -1\]' mruby.h`.

### 4.6 `#undef nil`

* Symptom: `syntax error, last name: void`.
* Cause: `<u.h>` defines `nil` as `((void*)0)`, but mruby uses `nil` as a
  plain C identifier: `mrb_value nil = mrb_nil_value();` (mruby.c:12836,
  `ary_fill_with_nil`), `*ptr++ = nil`, `NEW_NODE(nil, NODE_NIL)`.
* Neutralisation: `#undef nil` at the end of `include/libc.h`. Nothing in
  `libc.h`/`stdio.h`/`ctype.h` uses the macro.
* **Consequence for the port layer:** `nil` is not available as a null
  pointer in any file that includes `include/libc.h` — write `NULL` (or `0`)
  in `port9/*.c`. Symptom when you forget: `name not declared: nil` at the
  `d == nil` test, with the reported line pointing at `#include <stdio.h>`
  rather than at the real line.
* Re-check: `check-port.sh`.

### 4.7 Guarded `u.h` shadow

* Symptom: `redeclare tag: FPdbleword`.
* Cause: `/arm64/include/u.h` has no include guard and is pulled in twice (our
  `libc.h` wrapper, plus `/sys/include/libc.h` itself on this build).
* Neutralisation: `include/u.h` guards it and includes
  `"/arm64/include/u.h"` by arch path. This is the **only** arch-specific line
  in the layer; for amd64 change it to `/amd64/include/u.h`.
* Re-check: `check-port.sh` (system headers section).

### 4.8 `size_t`/`uintptr_t` = 64-bit

* Symptom: `stupid shift: 32`, `conversion of pointer to shorter integer`,
  and silent truncation.
* Cause: §3.1 — `unsigned long` is 32-bit.
* Neutralisation: `include/stddef.h`, `include/stdint.h`,
  `include/sys/types.h`, `include/limits.h` use `usize`/`uintptr`/`vlong` and
  32-bit `LONG_MAX`.
* Re-check: `check-port.sh` (data model section) — it only verifies mruby
  still boxes in `uintptr_t`; the type choice itself is a 9front fact.

### 4.9 `CFLAGS=-FV` — drop `-T` and `-w`

* Symptom: `incompatible type signatures ac47533(mruby.7) and
  59c1f54b(hello.7) for mrb_open`.
* Cause: `-T` (in 9front's default `CFLAGS=-FTVw`) makes `zname()`
  (`cmd/7c/swt.c:472`) emit a signature per symbol, which `7l` compares
  (`cmd/7l/obj.c:768`). `signat()` (`cmd/cc/dcl.c:1099`) hashes a struct's
  **members**, and `struct mrb_state` is incomplete at mruby.h:1122 (the
  boxing declarations) but complete at mruby.h:1915 — so the definition in
  mruby.c and the header-inline uses get different hashes. The ABI is fine
  (`mrb_state` is only passed by pointer).
* Also: `-T` makes "function not declared" an error (`cmd/cc/com.c:623`), and
  `-w` turns on ~400 warnings (`cmd/cc/sub.c:1267`).
* Neutralisation: `CFLAGS=-FV` in the mkfile (overrides the platform default).
* Re-check: if a future mruby moves the `mrb_state` definition before the
  boxing declarations, `-T` could be re-enabled as an extra safety net.

### 4.10 `mrb_protect` in `compat.c`

* Symptom: `undefined: mrb_protect` when a host program (or `selftest.c`) uses
  the documented API.
* Cause: mruby.h:6382 declares it, but the amalgamation only emits
  `mrb_protect_error` (mruby.c:27110).
* Neutralisation: `compat.c` implements `mrb_protect` as a trampoline over
  `mrb_protect_error`. **Remove it** if a future amalgam starts emitting
  `mrb_protect()` — it would be a duplicate symbol.
* Re-check: `check-port.sh`.

### 4.11 `alloca` in `compat.c`

* Symptom: `undefined: alloca`.
* Cause: Bison's skeleton hardcodes `#define YYSTACK_USE_ALLOCA 1`
  (mruby.c:46803) and, with no `__GNUC__`, expands `YYSTACK_ALLOC` to plain
  `alloca()` (mruby.c:50348). `-DYYSTACK_USE_ALLOCA=0` cannot win (the
  `#define` is later) and `YYSTACK_ALLOC` is redefined unconditionally.
* Neutralisation: `compat.c` provides `alloca()` backed by `malloc()`,
  declared in `include/stdlib.h` (an implicit declaration would truncate the
  pointer to `int`). The initial parse stack is a local array, so this is only
  reached by inputs that grow the stack; those leak a few hundred bytes per
  large parse because `YYSTACK_FREE` is a no-op in that path.
* Proper fix, if you control regeneration: build the amalgam with
  `YYSTACK_USE_ALLOCA 0` to get Bison's `YYMALLOC`/`YYFREE`.
* Re-check: `grep -n 'define YYSTACK_USE_ALLOCA' mruby.c`.

### 4.12 `math9.c`, `float.h`, `isfinite`

* Symptom: `undefined: asinh`, `undefined: isfinite`, or
  `name not declared: DBL_MAX_10_EXP`.
* Cause: Plan 9's libc has the C89 set only; mruby.h defines `isfinite` only
  for old MSVC (mruby.h:642); mruby's own fallbacks for
  `asinh`/`acosh`/`atanh`/`cbrt`/`erf`/`erfc` are inside
  `#if defined _MSC_VER && _MSC_VER <= 1700`.
* Neutralisation: `include/math.h` (declarations, `isnan`/`isinf`/`isfinite`/
  `INFINITY`/`NAN`/`HUGE_VAL` mapped onto `isNaN`/`isInf`/`Inf`/`NaN`,
  `signbit` as a `static inline` function) and `math9.c` (implementations).
* Re-check: `check-port.sh` cross-checks every C99 math name mruby references
  against `include/math.h`.

### 4.13 Negative integer literals: two kencc miscompilations (open)

* Symptom: `-7` evaluates to `4294967289` (= `0x00000000FFFFFFF9`, i.e. -7
  zero-extended from 32 bits). `selftest`'s `int.divmod` asserts it and
  `diag.*` localises it.
* This is **two independent compiler bugs**; `diag.mag` separates them:

  | Ruby literal | opcode | result |
  |---|---|---|
  | `-1` | `OP_LOADI__1` | -1 ✓ |
  | `-2` … `-255` | `OP_LOADINEG` | 4294967294 … 4294967041 ✗ |
  | `-256`, `-257` | `OP_LOADI16` | -256, -257 ✓ |

#### (a) `unsigned short` promotes to `unsigned int`

```c
/* cmd/cc/com.c:809-819 -- kencc's integer promotion */
case TCHAR:  case TSHORT:   t = types[TINT];  break;
case TUCHAR: case TUSHORT:  t = types[TUINT]; break;   /* should be TINT */
```

C requires `unsigned short` to promote to `int` (which can represent every
`unsigned short` value); kencc promotes it to `unsigned int`. The VM's handler
is

```c
CASE(OP_LOADINEG, BB) { SET_FIXNUM_VALUE(regs[a], -b); NEXT; }   /* b is uint16_t */
```

so `-b` is an *unsigned* negation: `0xFFFFFFF9` instead of -7, and
`WORDBOX_SET_SHIFT_VALUE`'s `(uintptr_t)(v)` then zero-extends it. `OP_LOADI16`
survives because it carries an explicit `(mrb_int)(int16_t)b` cast.

#### (b) `(vlong)` of a negative constant zero-extends

`codegen_negate` (`mruby.c`, `int32_t value = int_node(tree)->value;`) passes an
`int` **constant** to `gen_int(..., mrb_int)`. kencc's `gmove` only sign-extends
register sources:

```c
/* cmd/7c/txt.c:745-748 */
case TVLONG: case TUVLONG: case TIND:
    if(typeu[ft]) a = AMOVWU;
    else          a = (f->op == OREGISTER) ? ASXTW : AMOVW;
```

and `7l` expands `MOVW $const, R` with the **32-bit** forms (`cmd/7l/asmout.c:487-511`,
`AMOVZW`/`AMOVNW`), which zero the upper 32 bits. Minimal repro, no mruby:

```c
#include <u.h>
#include <libc.h>
void f(vlong x) { print("%lld\n", x); }
void main(void) { f(-7); }        /* prints 4294967289 */
```

#### Options

1. **Fix kencc** (proper, worth reporting): promote `TUCHAR`/`TUSHORT` to
   `TINT` in `com.c`, and make `gmove` sign-extend non-register signed
   sources (e.g. `SXTW` through a temporary). Bug (a) alone explains the
   Ruby-level breakage.
2. **Generation-time transform** of the amalgamation, applied by a script at
   regeneration time (reviewable, not a hand edit). Both are needed:
   * VM: `SET_FIXNUM_VALUE(regs[a], -b);` → `SET_FIXNUM_VALUE(regs[a], -(mrb_int)b);`
   * codegen: `int32_t value = int_node(tree)->value;` → `mrb_int value = ...;`
3. **Do nothing.** Note that `-DMRB_INT32` and the codegen transform alone do
   **not** fix bug (a): `-b` stays unsigned and `(uintptr_t)` still
   zero-extends. This is why the port keeps the failure visible instead of
   papering over it.

`selftest` keeps `int.divmod` asserted (expected `[[-4, 1], 2]`) so this stays
visible until one of the above lands; `diag.lit`/`diag.mag` pinpoint which of
the two bugs is in play.

### 4.14 `strerror()` does not exist (mruby-errno)

* Symptom, at compile time:
  ```
  argument prototype mismatch "INT" for "IND CONST CHAR": mrb_str_new_cstr
  ```
  reported at a line inside the mruby-errno block.  The `#line` directives make
  kencc print a logical line from `mruby-compiler/core/keywords`, which is
  misleading -- search the block for `strerror` instead.
* Cause: native libc has no `strerror`; errors are strings from `errstr()`.
  `mrb_sce_init` does `mrb_str_new_cstr(mrb, strerror(n))`, and with no
  prototype kencc assumes the callee returns `int`.
* Fix: `compat.c` defines `strerror(int)`, `include/string.h` declares it.  It
  returns the live 9front string when `n == errno` (more useful than the POSIX
  approximation), else the POSIX text from the `errmap[]` table, else
  `"error N"`.
* Re-check: any new gem that formats system errors will want `strerror`.  If a
  future amalgam supplies its own, remove ours (duplicate symbol at link).

### 4.15 `strftime()` does not exist (mruby-strftime)

* Symptom, at link time:
  ```
  time_zonename: undefined: strftime
  ```
* Cause: native libc has no `strftime` at all, and `mruby-strftime` is **not**
  a portable implementation — it splits the format string on NULs and calls
  the platform's `strftime` for each piece.  `mruby-time` also needs it:
  `Time#to_s` is `strftime("%Y-%m-%d %H:%M:%S %z")` and `time_zonename()` is
  `strftime("%z")`.
* 9front's APE has one (`ape/lib/ap/gen/strftime.c`) but it lacks `%z`, `%e`,
  `%D`, `%F`, `%R`, `%T`, `%u`, `%V`, `%g`, `%G` and the `-`/`_`/`0` flags,
  and hardcodes `EST`/`EDT` for `%Z`.  `time9.c` therefore has its own:
  the full POSIX set plus the common GNU flags, `%z` from `tm_gmtoff` (which
  is `Tm.tzoff`), `%Z` from `tm_zone`, and ISO week numbers computed from
  `tm_yday`/`tm_wday` (no year-start arithmetic needed).
* Re-check: `%s` needs `timegm`, so keep that in `time9.c`; and if a future
  mruby ships a portable strftime, drop ours (duplicate symbol).

### 4.16 mruby's `defined?` is a stub — do not use it in the port layer

* Symptom: a Ruby-level shim that guards on `defined?(SomeConst)` silently
takes the *wrong* branch, and callers then see `nil` where they expected an
object (e.g. `nil.to_i` → `NoMethodError`).
* Cause: `codegen_defined` in the amalgam is a placeholder:
  ```c
  codegen_defined(codegen_scope *s, node *varnode, int val)
  {
    (void)varnode; // suppress unused warning
    if (val) {
      // For now, just return nil (defined? is complex to implement correctly)
      genop_1(s, OP_LOADNIL, cursp());
      push();
    }
  }
  ```
  So `defined?(X)` is **always `nil`**, whatever `X` is.
* Consequence for `io9.c`: `File::Stat#mtime` used
  `defined?(Time) ? Time.at(@mtime) : @mtime`, which therefore always
  returned the raw Integer — and worse, made the failure look like a raise in
  unrelated code.
* Fix: use a real runtime test. `Object.const_defined?(:Time)` works (from
  `mruby-metaprog`), or just call the constructor if the gem is mandatory.
* Re-check: this is upstream mruby behaviour, not a port artifact. If a future
  release implements `defined?` properly, the guards can be simplified.

---

## 5. Release upgrade procedure

1. **Regenerate** `mruby.c`/`mruby.h` on the machine that has the generator
   (macOS/arm64 here), with the same configuration: word boxing, `MRB_INT64`,
   and the gem set you want. Record the version in this file's "Tested with"
   line.
2. **`./check-port.sh mruby.c mruby.h`** — every `CHECK` line is a port9
   assumption that no longer holds. Fix `port9/`, not `mruby.c`.
3. **`mk clean && mk`** — compile errors will point at the shims; use §8.
   Note that `mk` cannot see flag changes, which is why `mkfile` and every
   header in `$HFILES` are prerequisites of the objects.
4. **`mk selftest && ./selftest`** — expect `124 cases, 1 failed`: the known
   kencc bug in §4.13. The most
   informative cases are `rescue.multi`/`ensure.break` (catch-handler
   table), `bigint`/`int.edge` (pool path) and `gc`/`gc.strings` (heap-copied
   literals).  `parser.big` is the only case that reaches `alloca()`.
5. **Watch stderr** for `port9:` lines from the layout check (§9). Only
   unexpected values are printed; the 16-byte catch handler is expected.
6. **Commit** the new amalgamation together with any `port9/` changes, and
   update the "Tested with" line.

If step 3 produces `undefined: X` at link time, the fix is one of:
`math9.c` (C99 libm), `compat.c` (libc gaps), or — for a new gem — a new
`posix9.c` (§7).

---

## 6. `check-port.sh`

```
./check-port.sh [mruby.c] [mruby.h]
```

Runs on any POSIX shell (run it on the machine where you regenerate). It
verifies, by pattern rather than by line number:

* preprocessor facts (`#if` present; `_Bool` behind the C99 guard; no
  unguarded `_Static_assert`/`_Alignas`/`_Generic`/`typeof`),
* the data-model assumption (mruby boxes in `uintptr_t`),
* that the names in `include/mruby9.h` still exist in `mruby.c`,
* that the `mrb_ro_data_p`, `mrb_static_assert` and `mrb_noreturn`
  workarounds are still needed,
* that `YYSTACK_USE_ALLOCA 1` and the missing `mrb_protect` are still there,
* that computed goto is still auto-disabled for non-GCC,
* that every C99 math function mruby references is declared in
  `include/math.h`,
* that `__int128` and SSE2 fast paths are still behind their guards,
* that no **new** system header appeared that 9front cannot reach (this is
  the check that catches most release-to-release surprises),
* the current gem list (so a new gem is visible).

Exit status 1 means "review the CHECK lines". It is not a build substitute —
`mk` plus `selftest` remain authoritative.

---

## 7. Adding a gem, and the road to `mruby-io`

### 7.1 What changes in the amalgamation

A new gem appears in `gem_funcs[]` (`mrb_mruby_io_gem_init`), `mruby.c` grows
by the gem's C and mrblib, and `mruby.h` may gain declarations. Run
`check-port.sh` afterwards: the gem list and the include set will tell you what
moved.

Two things are worth knowing before choosing *which* gem:

* **The compiler is already in.** The current build has `mruby-compiler`
  (`minimal.rb` asks for it explicitly) because `hello` uses
  `mrb_load_string`. So `mruby-eval`, `mruby-binding` and `mruby-proc-binding`
  cost almost nothing — they only expose what is already linked.
* **Cost is set by libc surface, not by gem size.** `mruby-pack` is 2000 lines
  of pure bit shuffling; `mruby-sleep` is 20 lines and one syscall.

### 7.2 Suggested order

Cheap gems first — not because `mruby-io` is hard (it is), but because adding
any gem changes the amalgamation, and the port layer's real job is to survive
that. Each cheap gem is a rehearsal of the regeneration workflow with a small
blast radius.

| phase | gems | libc surface | effort |
|---|---|---|---|
| 1 | `mruby-sprintf`, `mruby-struct`, `mruby-pack`, `mruby-metaprog` | none — done, see below | none |
| 3 | `mruby-errno` | done — see 7.3 | done |
| 4a | *(no gem)* `port9/io9.c`: `puts`, `$stdout`, `File.read/write/exist?/size` | `open`/`create`/`read`/`write`/`seek`/`dirstat`/`remove` — all present | done, see 7.2a |
| 4b | *(no gem)* `io9.c` step 2: `IO#gets`/`each_line`/`seek`/`pos`/`eof?`, `File::Stat` from `dirfstat` | `dirfstat`, `dirread` | done, see 7.2a |
| 4c | `mruby-dir` + `hal-posix-dir` | `opendir`/`readdir`/`closedir`/`rewinddir`/`seekdir`/`telldir`/`mkdir`/`rmdir`/`getcwd`/`stat` — none in native libc, shimmed in `posix9.c`; `chroot` stubbed to `ENOSYS` | done, see 7.9 |
| 2 | `mruby-time`, `mruby-strftime`, `mruby-random`, `mruby-exit`, plus the free `mruby-eval`/`mruby-binding`/`mruby-method` | `gettimeofday`, `clock_gettime`, `localtime_r`, `gmtime_r`, `mktime`, `timegm`, `difftime`, `tzset` — **all missing**, shimmed in `time9.c`; `srand`/`rand`/`nrand`/`truerand`, `time`/`tmtime`/`tmnorm`/`nsec`, `exits`/`atexit` — present | shims written; **`mruby-sleep` deliberately omitted** (9front's `sleep()` takes milliseconds; `Kernel#sleep` lives in `time9.c`); `time_t` stays 32-bit |
| — | `mruby-io`, `hal-posix-io` | see 7.4 | **not used**: native libc cannot satisfy the POSIX HAL (fcntl/select/O_APPEND/errno) — `io9.c` instead |
| — | `mruby-socket` | **no BSD sockets in native libc at all** | not a port: 9front networking is `/net` + `dial()`/`announce()`. Would be a new gem |
| — | `mruby-task`, `mruby-bin-debugger` | `libthread`, ptrace-ish | out of scope |

Phase 2 is where `mruby-time` pays off twice: `File::Stat#mtime` in phase 4
wants it, and `Tm` maps onto `struct tm` field for field (see 7.5), so
`mruby-strftime` needs no new formatting code.

**Phase 1 result (done).** Those four gems added ~5.4k lines to `mruby.c` as
one contiguous block, and cost the port layer *nothing*: no new system
headers, no new libc functions, no new shims. `check-port.sh` still exits 0
and `selftest` grew 17 cases (`sprintf.*`, `struct.*`, `pack.*`,
`metaprog.*`). What they did exercise, and what to know:

* **Compound literals** — `mruby-sprintf` returns `(fmt_spec_t){FMT_LITERAL,0,0}`
  from a `static inline` helper, and `mruby-pack` does the same with
  `(format_info_t){...}`: 90 occurrences. kencc supports the *positional*
  form end to end (`cc.y:675` parses it as `OSTRUCT`, `tcomx()` type-checks
  each field, `cmd/7c/cgen.c:952` emits the stores). Only *designated*
  initialisers (`.field =`) fail, because `tcom()` has no `OELEM` case — so
  the bigint pool remains the only offender, and `check-port.sh` now counts
  both kinds separately.
* **`snprintf`** — three call sites (`pack`'s integer-to-string helpers) are
  inside `#ifdef MRB_NO_STDIO`'s `#else`, so they are live in this build.
  libstdio provides `snprintf`/`vsnprintf`, and 9front's `fmt` handles `ll`
  (`FMT_VLONG`), so `%llu`/`%lld` work. Nothing to shim; `check-port.sh`
  asserts the declaration is reachable.
* **`mrb_p`/`mrb_print`** stay defined by core (no `HAVE_MRUBY_IO_GEM`), and
  they call `isatty(fileno(stdout))` — which is why `compat.c`'s `isatty`
  matters even though no io gem is linked.

### 7.2a `io9.c`: the IO layer we wrote instead of `mruby-io`

Step 1 and 2 are done.  Step 1 gave `Kernel#puts`/`print`/`p`,
`$stdout`/`$stderr`, `IO` on a file descriptor, `IO.open`/`File.open` (with
block form), and `File.read`/`write`/`exist?`/`size`/`file?`/`directory?`/
`delete`.  Step 2 added `IO#gets`/`readline`/`each_line`/`each_byte`/`lines`/
`seek`/`pos`/`rewind`/`eof?`, `File.readlines`/`foreach`/`mtime`/`atime`/
`zero?`, and `File::Stat` filled from `Dir`.  No gem, no regeneration, no new
libc surface: `open`, `create`, `read`, `write`, `seek`, `dirstat`, `remove`
are all in native libc.

Shape of the code, which is what to keep in mind when extending it:

* The descriptor lives in `@fd` as a Fixnum (`-1` once closed).  No
  `mrb_data_type`, no finaliser: nothing to get wrong at GC time.
* **`@buf` holds bytes read but not yet consumed.**  Without it `gets` would
  do one `read(2)` per byte, which on 9front is a round trip to the file
  server each time.  `gets` fills 4096 bytes at a time and splits on the
  separator; `read`/`eof?` consume from the buffer first; `seek` and `pos=`
  drop it.  **`seek(n, SEEK_CUR)` and `pos` must compensate** for the unread
  bytes, since the descriptor is ahead of the logical position by
  `@buf.size`.
* C provides the primitives; the *argument handling* (`puts` flattening
  arrays and `nil`, `print`, `p`, the block form of `open`, `each_line`
  returning an Enumerator, `File.readlines`/`foreach`) is a Ruby string
  loaded once with `mrb_load_string`.  The compiler is already linked, so
  that is one small parse at startup, and it keeps the fiddly semantics in
  Ruby.
* Every failure goes `mrb9_seterrno()` → `mrb_sys_fail(mrb, path)`, so
  `File.read("/nope")` raises `Errno::ENOENT` with the 9front wording
  ("file does not exist - /nope") rather than "Success".
* `Kernel#print`/`p` are **redefined** in the sugar so that all output goes
  through `write(2)` like `puts`.  Leaving core's versions in place would mix
  libstdio buffering with unbuffered `write`, and the two would interleave
  wrongly when stdout is redirected.
* `File::Stat` is a C-created object with ivars set from `Dir`; the accessors
  and predicates are `attr_reader`/`def` in the sugar, so adding a field means
  one `mrb_iv_set` in `file_s_stat` and one `attr_reader` in the sugar.

Deliberate differences from CRuby, all of which the guide should keep honest:

| difference | reason |
|---|---|
| writes are unbuffered; `#flush`/`#sync` are no-ops | 9front `write(2)` is the norm and is unbuffered |
| `"a"` mode seeks to the end once, not per write | no `O_APPEND`; append-only is a file property (`DMAPPEND`) set at create time |
| no `IO.select`, `read_nonblock`, `File.symlink`, `File.truncate` | no `select`/`fcntl`/symlinks/`ftruncate` in native libc |
| `gets("")` does not enter paragraph mode | treated as "no separator", i.e. read to EOF |
| `File::Stat#mtime`/`#atime` return `Time` when `mruby-time` is linked, Integer seconds otherwise | `io9.c`'s sugar wraps the raw `Dir` value with `Object.const_defined?(:Time) ? Time.at(@mtime) : @mtime`, so the IO layer has a *soft* dependency on `mruby-time` and degrades instead of breaking |
| `File::Stat#mode` is Plan 9's (`DMDIR` 0x80000000, `DMAPPEND`, …) | 9P has no POSIX `st_mode`; `directory?`/`file?` use `DMDIR` |
| `File::Stat#uid`/`#gid` return the owner/group **names** | `Dir.uid`/`Dir.gid` are strings; there are no numeric ids |
| no `#ctime`, `#nlink` is always 1, `#symlink?` is always false | 9P has none of these |

### 7.3 `errno`: 9front has none, but APE has the table

Native libc never writes `errno`; errors travel through `errstr(buf, n)`.
`mrb_sys_fail` (`mruby.c:25941`) does

```c
mrb_int no = (mrb_int)errno;
mrb_funcall_id(mrb, mrb_obj_value(sce), MRB_SYM(_sys_fail), 2,
               mrb_fixnum_value(no), mrb_str_new_cstr(mrb, mesg));
```

so `errno` must hold a number that matches an `Errno::E*` class, and the
message text comes from `mruby-errno`'s mrblib. **Do not invent a mapping** —
9front ships one, in `ape/lib/ap/plan9/_errno.c`: a `{num, "message fragment"}`
table matched with `strstr()` against `errstr()` output. Port it verbatim into
`compat.c` as

```c
void
mrb9_seterrno(void)          /* call only when the syscall returned -1 */
{
	char err[ERRMAX];
	int i;

	err[0] = 0;
	errstr(err, sizeof err);
	errno = EPLAN9;
	for(i = 0; i < nelem(errmap); i++)
		if(strstr(err, errmap[i].ename)){
			errno = errmap[i].num;
			break;
		}
}
```

Note the fragments are *substrings*: `"file does not exist"` matches
`"does not exist"` → `ENOENT`. Cover at least: `does not exist` (ENOENT),
`permission denied` (EACCES/EPERM), `file exists` (EEXIST), `file is a
directory` (EISDIR), `not a directory` (ENOTDIR), `fd out of range` (EBADF),
`no free file descriptors` (EMFILE), `seek on a stream` (ESPIPE), `directory
not empty` (ENOTEMPTY), `file system full` (ENOSPC), `file system read only`
(EROFS), `interrupted` (EINTR), `i/o on hungup channel` (ESHUTDOWN).

**Where the numbers come from — not the generator host.** I expected
`mruby-errno` to bake in macOS values, but its C source decides at *compile*
time on 9front:

```c
/* mruby.c:95266 */
#include <errno.h>		/* -> port9/include/errno.h */
static const struct { mrb_sym sym; int eno; } e2c[] = {
#define itsdefined(name, sym)   { sym, name },
#ifdef EPERM
  itsdefined(EPERM, MRB_SYM(EPERM))
...
```

and the classes are created lazily from that table
(`mrb_errno_define_exxx(mrb, name, e2c[i].eno)`), so
`port9/include/errno.h` decides **both** which `Errno::E*` classes exist and
what `Errno::E*::Errno` returns.  Adding a name there is what makes the class
appear; the values themselves are internal to the build (ours follow Linux, for
consistency with the entries that were already there — 9front's APE header
uses a different set entirely: `EPLAN9` 1002, `ENOENT` 20, …).

Two consequences worth knowing:

* `mrb9_errno_init()` must not look the constants up directly: at startup only
  `Errno::ENOMEM` exists.  It calls `Errno.__errno_define(name)` — the gem's
  own lazy accessor — and reads `Errno` from the class it returns.  For a name
  the platform lacks, that returns `Errno::NOERROR` (number 0), which the
  table treats as unmapped.
* The port needs **`strerror()`**, which native libc does not have.  `mrb_sce_init`
  builds the exception message with `mrb_str_new_cstr(mrb, strerror(n))`
  (`mruby.c:96991`); with no prototype kencc assumes `int` and the build dies
  with `argument prototype mismatch "INT" for "IND CONST CHAR"`.
  `compat.c` supplies it: the live 9front string when the number matches
  `errno` ("file does not exist" beats "No such file or directory" here),
  otherwise the POSIX text from the table.

**Nothing else uses `errno`.** The amalgamation parses numbers with its own
`mrb_read_int()`/`mrb_read_float()` and makes no libc `strtod`/`strtoll` call
at all, so the old "ERANGE is never detected" caveat applies to nothing; the
`ERANGE` check in `readfloat.c` is inside `#if 0`. `mrb_sys_fail()` is the only
reader, which is exactly what `mrb9_seterrno()` feeds.

**Status:** the table and the two functions are in `compat.c`
(`mrb9_errno_init`, `mrb9_seterrno`, `mrb9_errmsg`, declared in
`include/port9.h`); they are inert until a gem or shim calls them. Fragments
follow the kernel's strings, generated from `/sys/src/9/port/error.h` by
`9/port/mkerrstr` — note that the kernel says "file already exists", so APE's
"file exists" fragment never matches and `"already exists"` is used instead.

### 7.4 The POSIX surface `mruby-io` wants (verified against 9front source)

From `/sys/include/libc.h` and `libc/9syscall/sys.h` in the 9front tree:

| mruby-io wants | 9front native | action |
|---|---|---|
| `open(path, flags[, mode])` | `open(char*, int)` — **2 args, no mode** | shim: if `O_CREAT` → `create(path, p9flags, mode)`; else `open(path, p9flags)` |
| POSIX `O_*` | `OREAD` 0, `OWRITE` 1, `ORDWR` 2, `OEXEC` 3, `OTRUNC` 16, `OCEXEC` 32, `ORCLOSE` 64, `OEXCL` 0x1000 | translate in the shim; `O_APPEND` has **no** open flag (`DMAPPEND` is a file property set at create) — emulate by seeking to end before each write, or document |
| `close read write pread pwrite` | ✓ (all four, `pread`/`pwrite` take a `vlong` offset) | — |
| `lseek(fd, off, whence)` | `seek(fd, vlong, int)` | `#define lseek seek` (same `SEEK_*` values) |
| `dup`, `dup2` | `dup(int old, int new)` — 2 args | `#define dup2(a,b) dup(a,b)`; `dup(fd, -1)` is plain dup |
| `pipe` | `pipe(int*)` | — |
| `unlink` | `remove(char*)` | `#define unlink remove` |
| `mkdir` | ✗ | `create(path, OREAD, DMDIR|perm)` |
| `chmod` | ✗ | `dirwstat(path, &d)` with `d.mode` |
| `rename` | ✗ | `dirwstat(old, &d)` with `d.name = basename(new)` — **same directory only** |
| `umask` | ✗ (no per-process umask) | no-op; pass the mode explicitly |
| `stat`/`lstat` | `dirstat(path)` → `Dir*`; `dirfstat(fd)` → `Dir*` (both allocate) | shim to `struct stat` (7.5); `lstat` = `stat` (no symlinks) |
| `fstat(fd, &st)` | `fstat(int, uchar*, int)` is the raw 9P buffer — use `dirfstat` | shim |
| `ftruncate` | ✗ | none; `File.truncate` must raise |
| `fsync` | ✗ | `IO#fsync` no-op |
| `fcntl` (`F_SETFL` non-blocking, `FD_CLOEXEC`) | ✗ (`OCEXEC` at open time only) | stub or raise `NotImplementedError` |
| `select`/`poll` | ✗ | `IO.select` raises `NotImplementedError` (or implement over libthread's `alt()`, at the cost of `libthread.a`) |
| `symlink`/`readlink` | ✗ (no symlinks in 9P) | raise |
| `isatty` | ✗ (libstdio's is `static`) | already in `compat.c` |
| `getcwd` | `getwd(char*, int)` | `#define getcwd(b,n) getwd(b,n)` |
| `getpid getenv access remove` | ✓ | — |
| `time localtime gmtime tm2sec` | ✓ (`Tm`, not `struct tm`) | `mktime` = `tm2sec(&tm)`; `strftime` comes from `mruby-strftime` |
| `nsec()` | ✓ `vlong nsec(void)` — nanoseconds since epoch | `Time.now` needs no `gettimeofday` |

`mruby-io` also needs `mruby-time` for `File::Stat#mtime/atime/ctime`, so plan
for the `time.h` shim at the same time.

### 7.5 `Dir` → `struct stat`, and `File::Constants`

`Dir` (`libc.h:712`) is `{type, dev, qid{path,vers,type}, mode, atime, mtime,
length, name, uid, gid, muid}`. Mapping for `File::Stat`:

| `struct stat` | from `Dir` | note |
|---|---|---|
| `st_size` | `length` | `vlong` |
| `st_mode` | `mode` | `DMDIR` 0x80000000, `DMAPPEND` 0x40000000, `DMEXCL` 0x20000000, `DMTMP` 0x04000000; permission bits are the low 9 |
| `st_mtime`, `st_atime` | `mtime`, `atime` | seconds |
| `st_ctime` | `mtime` | no ctime in 9P; document |
| `st_ino` | `qid.path` | |
| `st_dev` | `dev` | |
| `st_uid`, `st_gid` | `uid`, `gid` | **strings**, but Ruby wants integers: return 0 (or a 9front extension returning the names) |
| `st_nlink` | 1 | |
| `st_blksize`, `st_blocks`, `st_rdev` | `512`, `(length+511)/512`, 0 | invented but consistent |

`S_ISDIR(m)` → `(m & DMDIR) != 0`; `S_ISREG` → `!S_ISDIR`; `S_ISLNK` → always
false. `mruby-io` only needs `S_ISREG`/`S_ISDIR`/`S_ISFIFO`/`S_ISSOCK`.

`File::Constants` must be redefined, not reused: `RDONLY`→`OREAD`,
`WRONLY`→`OWRITE`, `RDWR`→`ORDWR`, `CREAT`→`create()`, `TRUNC`→`OTRUNC`,
`EXCL`→`OEXCL`, `NONBLOCK`→unsupported (0).

### 7.6 Structure: `posix9.c` and the macro-after-include pattern

Put the shims in a new `port9/posix9.c` with headers
`include/sys/stat.h`, `include/fcntl.h`, `include/time.h`.

The tricky part is that Plan 9 already declares some of these names with
different signatures (`open` takes 2 args, `fstat` takes 3). The pattern that
works:

```c
/* include/sys/stat.h */
#ifndef _PORT9_SYS_STAT_H
#define _PORT9_SYS_STAT_H
#include <libc.h>              /* first: declares int fstat(int, uchar*, int) */

struct stat {
	vlong	st_size;
	ulong	st_mode;        /* translated from Dir.mode */
	vlong	st_mtime;
	vlong	st_ino;
	/* ... */
};
#define S_IFDIR	0x80000000UL
#define S_ISDIR(m) (((m) & S_IFDIR) != 0)

int mrb9_fstat(int, struct stat*);
int mrb9_stat(const char*, struct stat*);
/* the macro must come AFTER libc.h's own prototype, or that prototype gets
   rewritten too */
#define fstat(fd, st)	mrb9_fstat((fd), (st))
#define stat(p, st)	mrb9_stat((p), (st))
#endif
```

Same for `open`, using a variadic macro (kencc supports `__VA_ARGS__`):

```c
int mrb9_open(const char*, int, ...);
#define open(...)	mrb9_open(__VA_ARGS__)
```

Add the new headers to the mkfile's `HFILES`, the new `.c` to `CORE`, and if
you use `alt()` add `/$objtype/lib/libthread.a` to `LIBS`.

### 7.7 Testing the new gem

Extend `selftest.c` before believing anything: write/read a file under
`/tmp`, `File.size`, `File.exist?`, an `IO.pipe` round trip, `IO#gets`/`each_line`,
`File.open { … }` block form, `File.rename`, and one deliberate failure
(opening a missing file) to check that the `errno`/`strerror` path produces
`Errno::ENOENT` rather than "Success". Add the `Errno::E*` number assertions
from 7.3 at the same time.

### 7.8 What lives where: core vs gems

In mruby, "core" is the language plus the minimum object model.  Almost
everything that feels like part of the language is a gem, so "method X is
missing" usually means "gem Y is not in the build" rather than a port bug.
The gem list `check-port.sh` prints is the inventory of what Ruby can do here.

Attributed mechanically from the amalgamation's section markers (C method
tables plus the `gem_mrblib_*_syms_*` lists for Ruby-level methods):

| method / class | lives in |
|---|---|
| `defined?` | **nowhere**: it is a *keyword*, and `codegen_defined` is a stub that always yields false (4.16). No gem can supply it. |
| `const_defined?`, `method_defined?`, `instance_variable_defined?` | `mruby-metaprog` — these *are* methods, so they work |
| `p`, `print` | core, but only because no io gem defines them; `io9.c` redefines both |
| `puts`, `$stdout`, `$stderr`, `IO`, `File` | **ours** (`io9.c`), since `mruby-io` cannot be built here |
| `sprintf`, `format`, `String#%` | `mruby-sprintf` |
| `Struct` / `Data` | `mruby-struct` / *absent* |
| `Time` / `Time#strftime` | `mruby-time` / `mruby-strftime` |
| `Random`, `rand`, `srand` | `mruby-random` |
| `exit`, `exit!`, `SystemExit` | `mruby-exit` (no `at_exit`, no `abort`, no `printf`) |
| `sleep` | **ours** (`time9.c`), deliberately not `mruby-sleep` |
| `eval` / `binding` | `mruby-eval` / `mruby-binding` |
| `__method__`, `caller` | `mruby-kernel-ext` |
| `Integer()`, `Float()`, `String()`, `Array()` | `mruby-kernel-ext` |
| `then`, `tap`, `itself` | `mruby-object-ext` |
| `sum`, `tally`, `filter_map`, `each_with_index`, `each_slice`, `sort_by`, `zip`, `flat_map` | `mruby-enum-ext` |
| `lazy` | `mruby-enum-lazy` |
| `clamp`, `Comparable` | `mruby-compar-ext` |
| `transform_values`, `invert` | `mruby-hash-ext` |
| `dig`, `fetch`, `values_at`, `compact`, `flatten` | `mruby-array-ext` |
| `digits`, `bit_length`, `gcd` | `mruby-numeric-ext` |
| `curry`, `Proc#>>` | `mruby-proc-ext` |
| `catch`, `throw` | `mruby-catch` |
| `chars`, `strip`, `start_with?`, `end_with?`, `ljust`, `center`, `squeeze` | `mruby-string-ext` |
| `bytes`, `sub`, `gsub`, `chomp`, `upcase`, `split`, `Symbol#to_proc` | core |
| `pack`, `unpack`, `unpack1` | `mruby-pack` |
| `Set`, `Rational`, `Complex`, `Math`, `ObjectSpace` | their gems |
| `const_get`, `const_set`, `define_method`, `class_eval` | `mruby-metaprog` |
| `Method`, `Object#method` | `mruby-method` |
| `Errno`, `SystemCallError` | `mruby-errno` |
| `Dir` | `mruby-dir`, with `posix9.c` shimming its HAL |
| `JSON.parse` / `JSON::ParserError` | **ours** (`json9.c`, on 9front's libjson); no `JSON.generate` |
| `require`, `load`, `String#encode`, `Marshal` | **absent** from this build |

Two lessons that cost time during this port:

1. `defined?` is not a method, so "add the gem that provides it" is not an
   option — use `Object.const_defined?(:X)` or a `respond_to?` test.
2. Check the table before debugging: `sum` being missing is a gem decision, not
   a kencc problem.

### 7.9 `mruby-dir`: why the gem and not an extension

`Dir` went the *other* way from `IO`, and the distinction is worth keeping
straight because it decides how much code the port owns:

* **`mruby-io`'s HAL encodes a model 9front does not have**: `fcntl` flags,
  `select` over many fds, `O_APPEND`, per-call `errno`, symlinks, `ftruncate`.
  There is no way to map those onto 9P without inventing semantics, so `IO`
  and `File` are ours (`io9.c`).
* **`mruby-dir`'s HAL is path-and-name based**, which 9P provides directly:
  open a path, read names, `mkdir`/`rmdir`, `chdir`, `getcwd`. The differences
  live in *what a directory entry contains* (`Dir` with qid/mode/uid strings
  vs `d_ino`/`d_name`) and in *how metadata is written* (a `wstat`
  transaction, not `chmod`/`utimes`) -- and `readdir` exercises neither.

So `posix9.c` shims the ten calls the HAL makes, and the two places where it
cannot be exact are both harmless here:

| gap | shim | why it is safe |
|---|---|---|
| `seekdir`/`telldir` cookies | entry count + O(n) skip from `rewinddir` | only `Dir#seek`/`#tell` use it, and the POSIX cookie is opaque anyway |
| `struct stat` fields | `nlink`=1, `uid`/`gid`=0, `ctime`=`mtime`, `blocks` invented | `mruby-dir` reads only `st_mode & S_IFMT`, in `mrb_hal_dir_is_directory()` |
| `chroot` | `errno = ENOSYS`, return -1 | 9front builds namespaces with bind/mount, not a process-wide root |

The `struct stat` lies are documented in `include/sys/stat.h`; if a future gem
displays `uid`/`gid` they will be visible, so fix that shim rather than the
caller.

Dir is the gem, full stop: `dir9.c` (a port-layer `Dir` written before the
HAL shims existed) was removed once the gem path was verified green, so there
is exactly one implementation to keep in step with upstream. If a future HAL
grows a call that native libc lacks, add it to `posix9.c` -- not a new Dir.

**No `.` and `..` entries.** This is the one place where `Dir` is *not*
Ruby-compatible, and it is a platform fact rather than a shim defect: in Plan 9
`.` and `..` are path syntax resolved by the kernel's `walk`, not directory
entries, so `dirread` cannot return them -- the file servers even refuse to
create such names (`cmd/bzfs/oramfs.c`, `create`: `if(strcmp(name, ".")==0 ||
strcmp(name, "..")==0) return Ename;`).  Consequences for scripts:

* `Dir.entries(d)` returns only real entries, where POSIX returns `.` and `..`
  first;
* `Dir.children(d)` and `Dir.entries(d)` therefore return the same thing here;
* code that does `Dir.entries(d).reject { |e| e.start_with?('.') }` to skip the
  dot entries is unnecessary but harmless.

`selftest`'s dir cases subtract `[".", ".."]` so they hold on both, and
`diag.dir` prints what the file server actually reported.

## 8. Debugging playbook

Every message below was actually hit while bringing this port up. The first
two are mk/rc problems, not compiler problems.

| Message | Cause | Fix |
|---|---|---|
| `mk: mkfile:NN: syntax error; missing variable name <(TARG)>` | `$(VAR)` is GNU make | `${VAR}` (or `$VAR`) in mk context |
| `token '{': syntax error` from rc | `${VAR}` inside a **recipe** — recipes are run by rc, where `${…}` is a block | plain `$VAR` in recipes |
| `skipping missing include file: '/arm64/mkfile>'` | stray `>` after the mk include line | first line must be exactly `</$objtype/mkfile` |
| `don't know how to make 'mruby.hello.rodata…'` | that include failed, so `$O` is empty | fix the first line |
| `mk: 7l -o hello …` with no `7c` lines | stale objects: mk cannot see flag changes | `mkfile` and `$HFILES` are prerequisites now; `mk clean` |
| `Could not find include file "/sys/include/u.h"` | `u.h` is in `/$objtype/include` | guarded shadow in `include/u.h` |
| `redeclare tag: FPdbleword` | `u.h` included twice (no guard) | the shadow's guard |
| `Unterminated string or char const`, `not a function`, `syntax error, last name: str` | `*/` inside a block comment in a shim (e.g. `mem*/str*`) | reword the comment |
| `stupid shift: 32`, `conversion of pointer to shorter integer` | `size_t`/`uintptr_t` were `unsigned long` (32-bit) | `usize`/`uintptr`/`vlong` |
| `syntax error, last name: void` | `nil` macro from `u.h` expanded in `mrb_value nil = …` | `#undef nil` |
| `syntax error, last name: 0` | mruby.h's `#define mrb_ro_data_p(p) FALSE` | `-DMRB_LINK_TIME_RO_DATA_P` |
| `array size must be a positive constant` | `mrb_static_assert` `?:` fallback | no-op override |
| `external redeclaration of: mpz_*` | pool=0 dropped the bigint forward declarations | `include/mruby9.h` |
| `unknown op in type complex: ELEM`, `constructor list too long` | designated init in a compound literal (pool ≠ 0) | keep `-DMRB_BIGINT_POOL_SIZE=0` |
| `incompatible type signatures … for mrb_open` | `-T` + `struct mrb_state` incomplete at the declaration | drop `-T` (`CFLAGS=-FV`) |
| `no return at end of function: .ret` | `mrb_noreturn` empty for kencc | `-B` |
| `name not declared: DBL_MAX_10_EXP` | `include/float.h` gap | add the macro |
| `undefined: isfinite` | mruby.h defines it only for old MSVC | macro in `include/math.h` |
| `undefined: asinh` (etc.) | mruby's fallbacks are MSVC-only | `math9.c` |
| `undefined: alloca` | Bison's `YYSTACK_USE_ALLOCA 1` | `compat.c` |
| `undefined: mrb_protect` | amalgam never defines it | `compat.c` |
| `-7` evaluates to `4294967289` | two kencc bugs: `unsigned short` promotes to `unsigned int` (`OP_LOADINEG`), and `(vlong)` of a negative *constant* zero-extends (`MOVZW`/`MOVNW`) | PORTING.md §4.13 — fix kencc, or patch both the VM handler and `codegen_negate` |

---

## 9. Invariants and their runtime checks

Because `mrb_static_assert` is disabled (§4.5), `rodata.c`'s `layout_check()`
re-checks the important layout invariants once, the first time mruby calls
`mrb_ro_data_p()`:

| Check | Expected | If it fails |
|---|---|---|
| `sizeof(struct mrb_irep_catch_handler)` | 13 or 16 (16 is kencc's padding, §3.4) | unexpected size: revisit the `.mrb` note and the struct definition |
| `sizeof(mrb_value) == sizeof(union mrb_value_)` | equal | boxing layout broken; nothing else will work |
| `offsetof(struct RHash, iv) == offsetof(struct RObject, iv)` | equal | kencc's bitfield packing differs from mruby's assumption — the `uint32_t size` no longer fills the padding after `tt/gc_color/frozen/flags` |
| `sizeof(void*)` | 8 | wrong target/objtype |

`selftest.c` is the behavioural counterpart: `rescue`/`ensure` exercise the
catch table, `bigint` the pool workaround, `gc` the heap-copied literals.

---

## 10. Open items

1. **amd64** — one line in `include/u.h`; `SZ_LONG` is 4 and `SZ_IND` 8 there
   too, so nothing else should move.
2. **`mrb_ro_data_p()` via `etext`/`edata`** (`-DMRB9_ETEXT_RODATA`): lets
   literals and interned symbols point at static storage instead of being
   copied into the heap. Startup-time win only.
3. **`errno` coverage** — `mrb9_seterrno()` knows the file-system strings
   (from `9/port/error.h`). `/net` and `/proc` have their own phrasings, so add
   fragments when something starts using them. Note that
   `Float("1e400")` returns `Infinity` without a `RangeError`: mruby's own
   parser has its overflow check inside `#if 0`, so that is upstream
   behaviour, not something the port can restore.
4. **`alloca`** — bump arena instead of `malloc`, or regenerate with
   `YYSTACK_USE_ALLOCA 0`.
5. **`.mrb` interop** — needs `sizeof(struct mrb_irep_catch_handler) == 13`,
   i.e. `#pragma pack`-style control that cannot be scoped to one struct from
   outside the amalgamation. Regenerating with a packed-layout option, if one
   ever exists upstream, is the only clean route.
6. **Negative integer literals** — see §4.13. Two kencc bugs turn `-2`…`-255`
   into `4294967294`…`4294967041`. This is the one open correctness bug.
7. **More coverage** — the amalgamation ships no test suite, so either port
   mruby's `test/` tree against this build or keep extending `selftest.c`
   (Fiber, `Enumerable`, `Struct`, `sprintf`-free formatting, larger GC
   pressure).
8. **More gems** — see §7.2 for the order: phase 1 is free (pure C), phase 2
   is small shims (`Tm` ↔ `struct tm`), phase 3 is `mruby-errno`/`mruby-dir`,
   phase 4 is `mruby-io` + a `hal-9front-io`. `mruby-socket` is not a port
   (native libc has no sockets; 9front uses `/net` + `dial`/`announce`).

#!/bin/sh
#
# check-port.sh -- does port9/ still match this mruby amalgamation?
#
# Run this after regenerating mruby.c/mruby.h (new mruby release, different
# gem set, different config).  Each "CHECK" line names an assumption in
# port9/ that no longer holds, plus what to look at.  "ok" means the
# workaround is still required and still matches.
#
# Usage:  ./check-port.sh [mruby.c] [mruby.h]
# Exit:   0 = all assumptions hold, 1 = something needs review.
#
# Runs anywhere with a POSIX shell and grep; run it on the machine where you
# regenerate the amalgamation (macOS), not necessarily on 9front.

C=${1:-mruby.c}
H=${2:-mruby.h}
DIR=$(dirname "$0")
bad=0

if [ ! -f "$C" ] || [ ! -f "$H" ]; then
	echo "usage: $0 [mruby.c] [mruby.h]" >&2
	exit 2
fi

ok()   { echo "  ok     $*"; }
chk()  { echo "  CHECK  $*"; bad=1; }
info() { echo "  info   $*"; }

# ---------------------------------------------------------------- preprocessor
echo "preprocessor"
if grep -q '^#if ' "$H"; then
	ok "-p still required (mruby.h uses #if expressions; kencc's builtin cpp has no #if)"
else
	chk "-p: no '#if' found in mruby.h -- verify before dropping -p"
fi
if grep -q 'typedef _Bool mrb_bool' "$H"; then
	if grep -B4 'typedef _Bool mrb_bool' "$H" | grep -q '__STDC_VERSION__'; then
		ok "_Bool is behind the __STDC_VERSION__ >= 199901L guard (cpp defines neither it nor __GNUC__)"
	else
		chk "_Bool: 'typedef _Bool mrb_bool' is no longer guarded -- kencc has no _Bool"
	fi
else
	ok "no _Bool typedef"
fi
for pat in _Static_assert _Alignas _Alignof _Generic _Thread_local; do
	if grep -q "$pat" "$C" "$H"; then
		if grep -B6 "$pat" "$H" | grep -q '__STDC_VERSION__'; then
			ok "$pat only behind the C11 guard (cpp defines no __STDC_VERSION__)"
		else
			chk "$pat used -- check it is behind a guard kencc never enters"
		fi
	fi
done

# --------------------------------------------------------------- data model
echo "data model (Plan 9 is ILP32 with 64-bit pointers)"
if grep -q 'UINTPTR_MAX\|uintptr_t' "$H"; then
	ok "mruby boxes pointers in uintptr_t/size_t -- port9 must keep those 64-bit (usize/uintptr, not ulong)"
else
	info "no uintptr_t in mruby.h -- re-check the stdint.h/stddef.h shims"
fi
if grep -q 'MRB_WORD_BOXING' "$H"; then
	ok "word boxing (default on 64-bit); mrb_value is 8 bytes"
fi

# ------------------------------------------------------- bigint forward decls
echo "bigint (-DMRB_BIGINT_POOL_SIZE=0 + include/mruby9.h)"
if grep -q 'MRB_BIGINT_POOL_SIZE' "$C"; then
	for n in $(sed -n 's/^static void \([a-z0-9_]*\)();$/\1/p' "$DIR/include/mruby9.h"); do
		if grep -q "static void $n(" "$C"; then
			:
		else
			chk "mruby9.h: '$n' is no longer declared in mruby.c -- rename or drop it"
		fi
	done
	ok "mruby9.h names still exist in mruby.c"
	info "if the build reports 'external redeclaration of: mpz_*', add the new"
	info "function to include/mruby9.h (the forward-declaration block sits inside"
	info "the pool #else branch, which -DMRB_BIGINT_POOL_SIZE=0 skips)"
else
	info "no MRB_BIGINT_POOL_SIZE in mruby.c -- the pool workaround may be gone"
fi
if grep -q 'mrbgems/mruby-bigint\|mruby-bigint: core/bigint.c' "$C"; then
	info "mruby-bigint present (uses __int128 behind __SIZEOF_INT128__, which kencc lacks)"
fi

# ------------------------------------------------------------ rodata / assert
echo "mruby.h workarounds"
if grep -q 'define mrb_ro_data_p' "$H"; then
	ok "-DMRB_LINK_TIME_RO_DATA_P still needed (mruby.h still #defines mrb_ro_data_p -> FALSE)"
else
	chk "mruby.h no longer defines mrb_ro_data_p; -DMRB_LINK_TIME_RO_DATA_P may be droppable"
fi
if grep -q 'char x\[(exp) ? 1 : -1\]' "$H"; then
	ok "mrb_static_assert override still needed (kencc cannot fold '?:' in an array size)"
else
	chk "static_assert fallback changed -- kencc might accept it now; revisit the no-op in include/libc.h"
fi
if grep -q 'define mrb_noreturn[[:space:]]*$' "$H"; then
	ok "-B still needed (mrb_noreturn expands to nothing: no _Noreturn, no __attribute__)"
else
	chk "mrb_noreturn is no longer empty for non-GCC builds -- -B may be droppable"
fi
if grep -qE 'mrb_value nil[[:space:]]*=|\*ptr\+\+ = nil' "$C"; then
	ok "#undef nil still needed (mruby uses 'nil' as a plain C identifier)"
else
	info "no 'nil' identifier uses found; the #undef is harmless but may be unnecessary"
fi

# ------------------------------------------------------------------ alloca
echo "parser"
if grep -q 'define YYSTACK_USE_ALLOCA 1' "$C"; then
	ok "alloca() still needed (Bison skeleton hardcodes YYSTACK_USE_ALLOCA 1)"
else
	chk "YYSTACK_USE_ALLOCA changed -- the alloca() shim in compat.c may be droppable"
fi

# ------------------------------------------------------------ missing symbols
echo "missing-symbol shims"
if grep -qE '^mrb_protect\(mrb_state' "$C"; then
	chk "mruby.c now defines mrb_protect -- remove it from compat.c (duplicate symbol)"
else
	ok "mrb_protect still undefined; compat.c supplies it"
fi
# strerror() is not in native libc.  mruby-errno formats exception messages
# with it, and without a prototype kencc assumes `int' -> prototype mismatch.
if grep -qE '(^|[^A-Za-z0-9_])strerror\(' "$C"; then
	if grep -q 'strerror' "$DIR/include/string.h"; then
		ok "strerror() used and include/string.h declares it (compat.c defines it)"
	else
		chk "mruby calls strerror() but include/string.h does not declare it"
	fi
else
	info "strerror() not used by the current gem set"
fi
if grep -q 'goto \*optable' "$C"; then
	if grep -q '!defined __GNUC__ && !defined __clang__' "$C"; then
		ok "computed goto still auto-disabled for non-GCC (switch dispatch)"
	else
		chk "computed-goto guard changed -- check -DMRB_USE_VM_SWITCH_DISPATCH is still honoured"
	fi
else
	info "no computed goto in the VM any more"
fi
for f in isfinite asinh acosh atanh cbrt log1p expm1 erf erfc trunc round copysign fmax fmin log2; do
	if grep -qE "(^|[^A-Za-z0-9_])$f\\(" "$C"; then
		if grep -qE "(^|[^A-Za-z0-9_])$f[[:space:]]*\\(" "$DIR/include/math.h"; then
			:
		else
			chk "mruby references $f() but include/math.h does not provide it"
		fi
	fi
done
ok "C99 math surface checked against include/math.h"

# -------------------------------------------------------------- C99 constructs
echo "C99/C11 constructs kencc may reject"
n=$(grep -cE '\(\s*[A-Za-z_][A-Za-z0-9_]*\s*\)\s*\{\s*\.' "$C")
if [ "$n" -eq 0 ]; then
	ok "no '(type){.field = ...}' compound literals"
else
	info "$n compound literal(s) with designated initialisers (expected: the bigint"
	info "pool macro).  kencc's tcom() has no OELEM case, so these must stay behind"
	info "-DMRB_BIGINT_POOL_SIZE=0.  If the build reports 'unknown op in type complex:"
	info "ELEM', a new one has appeared outside that branch."
fi
# Positional compound literals ARE supported: cc.y:675 parses them as OSTRUCT,
# tcomx() type-checks each field, and cmd/7c/cgen.c:952 emits the stores.
# mruby-sprintf and mruby-pack rely on this, so it is not an error -- only a
# number worth knowing when a new gem brings more of them.
n=$(grep -cE '\(\s*[A-Za-z_][A-Za-z0-9_]*\s*\)\s*\{[^.]' "$C")
if [ "$n" -gt 0 ]; then
	info "$n positional compound literal(s), e.g. (T){a,b,c} -- supported"
	info "(OSTRUCT: cmd/cc/cc.y:675, tcomx(), cmd/7c/cgen.c:952)"
fi
# Bounded string writers only appear when MRB_NO_STDIO is off, which is how
# the 9front build is configured; they come from libstdio, not libc.
if grep -qE '^\s*snprintf\(' "$C"; then
	if grep -q 'snprintf' include/stdio.h 2>/dev/null; then
		ok "snprintf() used and include/stdio.h exposes it"
	else
		chk "mruby calls snprintf() but include/stdio.h does not expose it"
	fi
fi
if grep -q '__int128' "$C"; then
	if grep -q '__SIZEOF_INT128__' "$C"; then
		ok "__int128 is behind __SIZEOF_INT128__ (kencc does not define it)"
	else
		chk "unguarded __int128 -- kencc has no 128-bit type"
	fi
fi
if grep -q '_mm_movemask_epi8' "$C"; then
	if grep -q '__SSE2__' "$C"; then
		ok "SSE2 fast path is behind __SSE2__"
	else
		chk "unguarded _mm_* intrinsics"
	fi
fi
if grep -q 'long double' "$C" "$H"; then
	chk "'long double' used -- kencc treats it as double"
fi

# ---------------------------------------------------------------- includes
echo "system headers"
# Headers 9front has natively, or that port9/ shims.
known=" assert.h ctype.h errno.h float.h inttypes.h limits.h malloc.h math.h setjmp.h stdarg.h stddef.h stdint.h stdio.h stdlib.h string.h dirent.h sys/stat.h sys/time.h sys/types.h time.h unistd.h alloca.h "
# Headers that only exist behind a platform/feature guard 9front never enters
# (_WIN32, __MINGW32__, __SSE2__, YYENABLE_NLS, MRB_USE_MALLOC_TRIM, ...).
guarded=" windows.h BaseTsd.h osreldate.h mach-o/getsect.h crt_externs.h io.h _mingw.h emmintrin.h libintl.h sys/param.h "$
incs=$(grep -hE '^#[[:space:]]*include[[:space:]]*<' "$C" "$H" | sed 's/.*<//;s/>.*//' | sort -u)
for inc in $incs; do
	case "$known$guarded" in
	*" $inc "*) ;;
	*) chk "new include <$inc> -- if 9front can reach it, add a shim in include/ and list it in the mkfile's HFILES" ;;
	esac
done
ok "include set checked: $(echo $incs)"

# ---------------------------------------------------------------- catch handler
echo "ABI notes"
if grep -q 'uint8_t begin\[4\]' "$H"; then
	info "mrb_irep_catch_handler is 13 bytes in RITE but 16 under kencc (struct padding to 8);"
	info "in-memory use is consistent, .mrb dump/load is not -- see PORTING.md 3.4"
else
	chk "mrb_irep_catch_handler layout changed -- revisit the .mrb interoperability note"
fi

# ------------------------------------------------------------------- gem set
echo "gem set"
gems=$(sed -n '/gem_funcs\[\] = {/,/};/p' "$C" | grep -o 'mrb_mruby_[a-z0-9_]*_gem_init' | sed 's/mrb_mruby_//;s/_gem_init//' | sort -u | tr '\n' ' ')
if [ -n "$gems" ]; then
	info "gems: $gems"
	info "a new gem means new libc surface; see PORTING.md section 7"
else
	chk "could not find gem_funcs[] -- the gem table format changed"
fi

# ------------------------------------------------------- the port layer itself
echo "port9/ self-check"
# Only the port's own sources: mruby.c legitimately uses `nil' as a C
# identifier, which is exactly why libc.h #undefs it.
nilbad=0
for f in io9.c json9.c compat.c math9.c rodata.c selftest.c; do
	[ -f "$DIR/$f" ] || continue
	# neutralise escaped quotes, then strip string literals: the Ruby sugar
	# legitimately says "nil"
	if sed 's/\\"/QQ/g; s/"[^"]*"//g' "$DIR/$f" |
	   grep -qE '(^|[^A-Za-z0-9_])nil([^A-Za-z0-9_]|$)'; then
		chk "$f uses nil as a null pointer -- libc.h #undefs it, write NULL (4.6)"
		nilbad=1
	fi
done
[ "$nilbad" -eq 0 ] && ok "no nil used as a null pointer in the port's own sources"
for f in "$DIR"/*.c "$DIR"/include/*.h "$DIR"/include/sys/*.h; do
	[ -f "$f" ] || continue
	case "$f" in *mruby.c|*mruby.h) continue ;; esac
	if sed 's/"[^"]*"//g' "$f" | grep -qE 'mruby\.(c|h):[0-9]+'; then
		info "$(basename "$f") cites mruby.c/mruby.h line numbers -- re-sync after a regeneration"
	fi
done

echo
if [ "$bad" -eq 0 ]; then
	echo "port9/ assumptions all hold."
else
	echo "port9/ needs review: see CHECK lines above and PORTING.md."
fi
exit "$bad"

# port9/7c -- patched 9front C compiler for mruby9

This directory holds a copy of the 9front arm64 C compiler (`7c`) and its
shared frontend (`cc`), with one change: **compound literals accept
designated initializers, nested brace initializers, short lists and bitfield
members**.

It is self-contained so the mruby9 port can build by this patched version.

## Why

The prism-based `mruby-compiler` is written in the idiom

```c
*node = (pm_alias_node_t) {
    .base = { .type = PM_ALIAS_NODE, .flags = flags, .node_id = node_id, .location = location },
    .new_name = new_name,
    ...
};
```

Stock kencc cannot compile that:

* `tcomo()` (`cmd/cc/com.c`) has no `OELEM` case, so `.name = value` dies with
  `unknown op in type complex: ELEM`;
* it has no `OINIT` case either, so the nested `{ ... }` dies with
  `unknown op in type complex: INIT`;
* the OSTRUCT codegen loop (`cmd/7c/cgen.c`, `sugen()`) assumes one value per
  member, so a short list overruns the list and a missing member is never
  zeroed;
* a bitfield member is stored with a plain word store at the member's offset,
  so two bitfields in the same word clobber each other.

The patch fixes all four. Amalgam `mruby.c` is then compiled **verbatim** --
no source transform, no generated amalgamation, no review of 200+ rewritten
initializers on the next mruby release.

## Licence

`cc/` and `7c/` are copied from the 9front source tree. They are
Plan 9 derivative sources and carry their original licence (Lucent Public
License 1.02 / GPLv2 as applicable), **not** the MIT licence of the rest of
this repository.  Keep the notices intact if you redistribute.

`cc/mkfile`, `cc/mkfile.port` and `7c/mkfile` were removed; this directory's
`mkfile` replaces them so the compiler builds in place.

## What changed

`cc/com.c`

* `tcomx()` is now a thin wrapper around `xcomlist()`, which flattens a
  constructor list into one expression per member, in member order:
  * `OELEM` names a member; the following element is its value;
  * `OINIT` becomes a nested `OSTRUCT` (a compound literal), so nested braces
    recurse through the same path;
  * members the list does not mention get `xzeronode()`: a zero constant, or
    a nested compound literal of zeros for a structure or union;
  * duplicates, unknown members and over-long lists are errors.
* `TUNION` is accepted, not just `TSTRUCT` (zero-filling a union needs it).
* Array members cannot be initialized by an expression; they get a zero
  constant and codegen skips the store.  No literal in the mruby amalgamation
  initializes an array member.

`7c/cgen.c`

* `sugen()`'s `OSTRUCT` loop skips array members;
* a bitfield member's store is built as an `OBIT` node so that `cgen()` takes
  its `bitstore()` path (read-modify-write of the containing word).

No changes to the grammar (`cc.y`), the declaration/initializer code
(`dcl.c`), the linker (`7l`) or the object format.

## Build

Inside 9front (or hyper9), in this directory:

```
mk
```

That uses the **stock** `$CC` to bootstrap the patched compiler and leaves
`./7c9` here (`7c` would collide with the `7c/` source directory).
`mk clean` removes the objects, the archive and `./7c9`.

## Test

```
cd tests
mk
./literals
```

`tests/literals.c` exercises the baseline (positional), designated,
out-of-order, gap, short-list, nested-brace, zero-brace and bitfield cases.
It must print `all ok`.

Do not run the mruby build until this passes.

## Use from the port

`port9/mkfile` can point `CC` at this compiler:

```
CC=../7c/7c9
```

(relative to `port9/`, i.e. `port9/7c/7c9`).

## Known limitations

* A **designated union member** (`(U){ .b = 1 }`) is not handled correctly:
  codegen assigns every union member in order, so the zero-fill of the other
  members can overwrite the designated one.  A *zeroed* union (a skipped
  member) is fine because every member is zero.  prism never initializes a
  union member, so this does not affect mruby.
* Array members are not zeroed by a compound literal; they are skipped.  The
  only such member in prism is inside `pm_lex_mode_t`'s `as` union, which is
  only read after being set explicitly for the modes that use it.
* Only the arm64 backend (`7c`) is patched.  `6c`/`8c`/`kc`/`vc` need the
  same three-line change in their `sugen()` if the port is ever built there.

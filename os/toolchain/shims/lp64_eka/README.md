# lp64_eka -- the LP64 shims of the user-side kernel headers and euser sources

Whole-file copies of `kernel/eka` files (same relative paths: `include/`, `euser/`, `common/`, `ewsrv/`, and
`generated/` for the generated `exec_user.h`) with the changes the 64-bit (LP64) type model needs. Only the 64-bit builds
(`phe component build -arch arm64|x64`) use them: their include dir comes before the kernel's, and a source that has
a copy here is compiled from it. The 32-bit builds never see this directory.

- `include/e32def.h`: the type model. Under `__LP64__`, `TInt32`/`TUint32` are `int`/`unsigned int` (still 32 bits),
  `TIntPtr`/`TUintPtr` are `long`/`unsigned long` (pointer-sized, and `TLinAddr` follows), `TSizeT` is `size_t`, and
  static asserts pin the sizes. `LP64_UNPORTED_PTR_TO_INT` marks a pointer still packed into a 32-bit slot: a link
  error (or, in euser, a panic) instead of a silent truncation.
- The other files: pointer-sized fields and casts, `size_t` operator new, the AAPCS64 / SysV `va_list`, 64-bit
  trap state. Only the 64-bit builds compile these copies; most changes are also inside `#if
  defined(__SYMBIAN_LP64__)` (or an `__aarch64__` / `__x86_64__` test) with the original text in the `#else` branch.

Beside it, for the rest of the Symbian source (the same rule: only the 64-bit builds look there):

- `../lp64_inc/`: exported headers (flat, as in `epoc32/include`), searched before the components' system include dirs;
- `../lp64_src/`: other sources, by their path below the Symbian source root (`symbian-2010/<package>/...`);
- `../lp64_shims/`: 64-bit copies of core's own 32-bit shims (`../<name>/...`);
- `../../user64/lp64_helpers.h`: the helpers those copies use (`PHE_OFF`/`PHE_AT` heap-relative offsets,
  `PheArrayFind`, the window server handle pair `PHE_WSH`/`PHE_WSP`), force-included after `e32def.h`.

pdk's `docs/layering.md` ("The 64-bit architectures") says how a build reads them (one view per tree).

The kinds of change in those copies, each line marked `LP64`:

- overloads that collide once `TInt32` is `int` (`SetColL(TInt)` beside `SetColL(TInt32)` in `d32dbms.h`,
  `ApplyRatio(TInt32&)` in `openfont.h`): the `TInt`/`TUint` one goes, the 32-bit-typed one serves both;
- `RArray<TInt32>` / `RArray<TUint32>`, which become the `RArray<TInt>` / `RArray<TUint>` specializations:
  `Find(T, TIdentityRelation<T>)` becomes `PheArrayFind`;
- pointer differences, `_FOFF` arithmetic and handles kept in `TInt` become `TIntPtr` (or, for offsets inside one heap
  cell, `PHE_OFF`), `operator new(TUint)` becomes `operator new(TSizeT)`;
- `__ASSERT_COMPILE` sizes that count a pointer as 4 bytes get the LP64 size (`elements/nm_address.h`
  `KMaxInlineAddressSize` 20 -> 28: a node address holds a pointer; it is only copied between threads of one
  process, never stored).

Wire and on-disk formats stay 32-bit. Where a 2010 structure that crosses a process boundary or is stored holds a
pointer-sized member, the copy sends or stores it as 32-bit values: the central repository server sends its key lists
as `TUint32`s (its arrays hold 8-byte entries in memory), a store stream id stays `TStreamId(TUint32)`, DBMS and
CommsDat keep their 32-bit column values and element ids in the database (only `CMDBElement::iValue`'s in-memory
alignment follows the pointer size). The one text
format that grows is SQL's file-handle argument (`KFileHandleFmt`: the `RMessage2` address is 16 hex digits); it is
built and parsed by the SQL client and server of the same image, never stored.

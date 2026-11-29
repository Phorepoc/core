# lp64_eka -- the LP64 shims of the user-side kernel headers and euser sources

Whole-file copies of `kernel/eka` files (same relative paths: `include/`, `euser/`, `common/`, and `generated/`
for the generated `exec_user.h`) with the changes the 64-bit (LP64) type model needs. Only the 64-bit builds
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
- `../lp64_src/`: other sources, by their path below the Symbian source root (`symbian-2010/<package>/...`).

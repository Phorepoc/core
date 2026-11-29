# x64 -- the x86-64 (LP64) user runtime

The x86 family's user runtime is `../x32/x64user` (its LP64 differences are `#ifdef __LP64__`); this directory adds
what is x64's own, for `phe component build -arch x64`:

- `euser.tus`: euser's sources for this architecture (the x32 set, with the shared 64-bit atomics of `../user64`);
- `defs/<component>.add`: the frozen LP64 export additions of each DLL (the pdk's `lp64_def.py`; append-only).

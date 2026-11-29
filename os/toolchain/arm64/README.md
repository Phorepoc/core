# arm64 -- the AArch64 (LP64) user runtime

The arm64 counterpart of `../x32/x64user`, built by `phe component build -arch arm64`:

- `euser.tus`: euser's sources for this architecture (euser.mmh's arch-neutral set plus the files below);
- `user_arm64.cpp`, `exec_stubs.cpp`: euser's arch layer (TTrap / User::Leave, the executive call stubs);
- `dll_entry.cpp`, `exe_entry.cpp`: the entry points linked into every DLL and EXE (static constructors, the thread
  start, the user exception resume);
- `cpu.h`: the CPU features the EKA2 headers ask about (ARMv8.0-A), force-included;
- `xu_setjmp.cpp`, `libc_vfscanf_x32.c`: the AArch64 versions of the x86 runtime files of these names that the registry
  names for ESTLIB and libc (setjmp/longjmp; vfscanf.c with the AAPCS64 `va_list`), taken in their place by name;
- `defs/<component>.add`: the frozen LP64 export additions of each DLL (the pdk's `lp64_def.py`; append-only).

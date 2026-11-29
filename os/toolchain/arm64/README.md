# arm64 -- the AArch64 (LP64) user runtime

The arm64 counterpart of `../x32/x64user`, built by `phe component build -arch arm64`:

- `euser.tus`: euser's sources for this architecture (euser.mmh's arch-neutral set plus the files below);
- `user_arm64.cpp`, `exec_stubs.cpp`: euser's arch layer (TTrap / User::Leave, the executive call stubs);
- `dll_entry.cpp`, `exe_entry.cpp`: the entry points linked into every DLL and EXE (static constructors, the thread
  start, the user exception resume);
- `cpu.h`: the CPU features the EKA2 headers ask about (ARMv8.0-A), force-included;
- `defs/<component>.add`: the frozen LP64 export additions of each DLL (the pdk's `lp64_def.py`; append-only).

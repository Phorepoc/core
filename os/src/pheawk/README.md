# pheawk -- awk

The One True AWK (the original by Aho, Weinberger and Kernighan, maintained at
https://github.com/onetrueawk/awk), commit `72e9b56caddb4a6f8d1405315a5183c26b8650a4`, in `awk/` unmodified under its Lucent
licence (`awk/LICENSE`); `SHA256SUMS` pins every file (`<path> <sha256>`).

Generated once (not at build time): `bison -d -o awkgram.tab.c awkgram.y` and
`./maketab awkgram.tab.h > proctab.c` (maketab built with the host gcc). Bison's output carries
its parser-skeleton exception, so it is not bound by the GPL.

`start.c` is the real `main()` (awk's is built as `phe_tool_main`): the parent's environment and
the shell's directory, as every pheproc tool.

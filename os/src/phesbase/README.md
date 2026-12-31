# phesbase -- sbase's Unix tools for zsh

The commands zsh runs as programs (`ls`, `cat`, `grep`, `sed`, `find`, `xargs` ...): sbase, the suckless project's
POSIX tools (<https://git.suckless.org/sbase>, upstream commit `c546c3a5724c81cee9a11d816a38ccdf17472129`), built on
the P.I.P.S. libc. One exe per tool (`ls.exe`, `cat.exe` ...): Symbian has no links, so a multi-call binary cannot
tell by its name which tool to be.

## Licence

`sbase/` is sbase's own code, unmodified: MIT (`sbase/LICENSE`). `sbase/SHA256SUMS` lists each file with the hash of
upstream's copy; the lint accepts upstream's headers for those files only while they still match. The port (`port/`,
the mmps, `gen_tools.sh`) is Phorepoc's, EPL-2.0 OR GPL-2.0-or-later. Nothing under the GPL is built.

## Layout

| Path | What |
|---|---|
| `sbase/` | the upstream files the build uses: each tool's `.c`, `libutil/`, `libutf/`, the headers, `LICENSE` |
| `port/phe_sbase.h` | force-included (`-include`, registry `flags`) into every file: what sbase expects of a POSIX 2008 libc that P.I.P.S. lacks |
| `port/phe_sbase.c` | those calls; `main()` (the parent's environment and directory) |
| `port/phe_fnmatch.c` | `fnmatch` (scp uses it as well) |
| `port/phe_regcomp.c` | `regcomp` with the escapes Linux has beyond POSIX: `\\|` `\+` `\?` in basic patterns, `\w` `\W` `\<` `\>` in both kinds; host test `tests/regcomp_test.c` |
| `port/phe_strftime.c` | `strftime` in the POSIX locale |
| `port/phe_tz.cpp` | is there a time zone server (else local time = UTC) |
| `port/head.c` | `head` with `-c` (sbase has only lines); `gen_tools.sh` takes a tool from `port/` when it is there |
| `port/od.c` | `od` whose types take a size (`-tx1`, an error in sbase), with `-c`, `-w`, the text column (`-tx1z`), `*` for repeated lines, and the columns of POSIX and GNU |
| `port/realpath.c`, `tac.c`, `truncate.c`, `tree.c`, `id.c`, `column.c` | tools sbase does not have |
| `port/zip.c` | zip on the platform's zlib: adds to an archive or takes members out, and replaces it only when the new one is complete |
| `port/timeout.c`, `watch.c` | a command with a time limit, a command again and again |
| `port/patch.c` | applies unified diffs (`-p`, `-R`, `-d`, `-i`, `--dry-run`), with an offset and up to two lines of fuzz |
| `port/fnmatch.h`, `libgen.h`, `search.h` | the headers P.I.P.S. has none of |
| `phesbase.mmp` | `phesbase.lib`: libutil + libutf + the port + zsh's `phe_spawn` |
| `tools/<tool>.mmp` | one exe per tool, written by `gen_tools.sh` (UID3 `0xE7017000` + the tool's index: append new tools at the end) |

The tool list is `TOOLS` in `gen_tools.sh` and `SBASE_TOOLS` in `registry/components.py` (same order).

## What the port supplies

- **The `*at()` calls** (`openat`, `fstatat`, `unlinkat` ...): a directory fd is a pseudo fd that remembers its path
  (`openat(O_DIRECTORY)`, `fdopendir`, `dirfd`, `close`); a call relative to one joins the path and the name.
- **`fork()` + `execvp()`** (`xargs`, `find -exec`, `env`): EKA2 has no fork. `fork()` is a `setjmp`; the "child"'s
  `execvp()` starts the program with zsh's `phe_spawn` (same fds, same tty) and `longjmp`s back, so `fork()` returns
  the new pid in the parent. `execvp()` without a pending fork = spawn, wait, exit with its status.
- **The start directory and the environment**: a P.I.P.S. process starts in its private folder (`Z:\Private\<uid>`),
  where `/` is the ROM drive. zsh passes its `getcwd()` as `PHE_CWD` (`phe_spawn`), each tool's `main()` starts there
  (else in `$PWD`) and copies `main()`'s `envp` into `environ`.
- **`st_ino` and `st_blocks`**: P.I.P.S. reports 0. `stat`/`lstat` give a missing inode the hash of the normalised full
  path (`rm` took every directory for `/`; `du` and `cp` compare inodes) and blocks from the size.
- **`localtime`/`mktime`**: P.I.P.S. converts through the time zone server and the client panics (`TzServer 1`) when
  there is none (the golden image): UTC then. **`strftime`**: the POSIX locale (P.I.P.S. printed garbage).
- `getline`/`getdelim`, `fnmatch`, `basename`/`dirname`, `utimensat`/`futimens`, `isblank`, `tsearch`, `unsetenv`
  returning `int`, `fmemopen` (read only, through a pipe), `PATH_MAX`/`NAME_MAX`, `st_atim` = `st_atimespec`.

`mknod` fails with `EPERM` (Symbian has no device nodes or fifos): the link audit has no stubs left.

## Elsewhere

- The libc backend (`toolchain/shims/backend_board/ftable.cpp`): a `posix_spawn` child now inherits the environment
  its parent passed (2010 read it for `popen3` children only).
- zsh (`../phezsh/port`): `phe_spawn` passes `PHE_CWD`; zsh starts in `PHE_CWD`, else on `C:\` (`/tmp` = `C:\tmp`), and
  imports `envp` the same way.

## Paths: one Unix tree

As WSL has it: `/` is `C:` (the system drive: `/tmp`, `/home`), and each drive is mounted at `/mnt/<letter>` (`/mnt/e` =
the memory card, `/mnt/z` = the ROM, `/mnt/c` = `/`). The libc backend resolves these names for every program
(`toolchain/shims/backend_board/utilityfuns.cpp`, `GetFullPath`); drive names (`E:/x`, `E:\x`) still work. zsh and the
tools also answer `getcwd()` this way (`../phezsh/port/phe_paths.c`), so `pwd` and `$PWD` say `/mnt/e/Music`; native
code keeps the drive form, which it may hand to the file server.

`/mnt` is `C:\mnt`: as on Unix, a mount point is an empty directory on the root file system. zsh keeps one per drive
that is present when it starts (`../phezsh/port/phe_main.c`), so `ls /mnt` lists the drives and `cd ..` from `/mnt/e`
lands in `/mnt`.

`/dev/null` and `/dev/zero` are devices of the libc backend (`toolchain/shims/backend_board/fdesc.cpp`, with Linux's
device numbers in `fstat`); zsh keeps an empty file of each name in `C:/dev` so that `ls /dev` lists them, and the
tools' `stat` reports them as character devices. A writer whose pipe has lost its reader ends as `SIGPIPE` ends it on
Unix (`yes | head`), also in a program that never set up signals (`upipedesc.cpp`).

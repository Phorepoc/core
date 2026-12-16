# phevim -- vim (and vi)

vim from https://github.com/vim/vim, commit `3db023a9e9228e86727348010959108cbf2dc9f7`, under the Vim licence (`vim/LICENSE`:
not the GPL; modified copies must carry it and describe the changes, which is this file).
`vim/src` holds the upstream sources the "tiny" build compiles (unmodified; `SHA256SUMS` pins
them, `<path> <sha256>`), `vim/runtime/defaults.vim` goes into the ROM as
`Z:\resource\vim\defaults.vim`.

Changes (all outside the upstream sources):
- `vim/src/auto/` = configure's output (`--with-features=tiny`, no GUI/X/NLS) made on Linux,
  then edited for P.I.P.S.: no termcap/terminfo (vim's built-in terminals), `:!` via system()
  (`USE_SYSTEM`), no stropts/sysinfo/sigaltstack/sysconf/flock/fchown/getrlimit/mkdtemp/sync,
  no st_mtim, `sig_atomic_t`; the runtime directory is `/mnt/z/resource/vim`.
- `uname()` is `phe_vim_uname` (start.c): the P.I.P.S. one asks the network stack for the host
  name (a connection prompt, and vim hung on it).
- `start.c`: the real `main()` (the shell's environment and directory), `term_set_winsize`.
- The terminal: raw keys and the window size come from ../phetermios.

`vi.exe` (`vi.cpp`) starts vim on the same terminal.

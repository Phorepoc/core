# phedropbear -- ssh for the shell

`ssh` in zsh is the dropbear SSH client (`dbclient`, <https://github.com/mkj/dropbear>, release `DROPBEAR_2026.95`),
built on the P.I.P.S. libc with dropbear's bundled LibTomCrypt and LibTomMath. One exe, `ssh.exe`; no server.

## Licence

`dropbear/` is upstream's code, unmodified: dropbear MIT (`dropbear/LICENSE`), LibTomCrypt (`dropbear/libtomcrypt/LICENSE`: public domain, or WTFPL v2
where that is not possible) and LibTomMath (`dropbear/libtommath/LICENSE`: the Unlicense). `dropbear/SHA256SUMS` lists every
file with the hash of upstream's copy. The port (`port/`, `gen_mmp.sh`, `ssh.mmp`) is Phorepoc's,
EPL-2.0 OR GPL-2.0-or-later. Nothing under the GPL is built.

## Use

`ssh [-p port] user@host [command]`. The first connection shows the server's key fingerprint and asks; the answer is kept in `C:\.ssh\known_hosts`.
Password login (nothing is shown while typing), remote shell and commands, Ctrl-C, window size and exit code work as on Linux; `-L` and `-R` forward ports.
`-i` takes a key in dropbear's own format. Not there: a proxy command, jump hosts, agent and X11 forwarding (they start other programs through `fork`).

The terminal's non-blocking mode that ssh asks for is in P.I.P.S. (`os/toolchain/shims/backend_board/uredirdesc.cpp`). P.I.P.S. has no
SIGWINCH and no SIGPIPE; `port/phe_dropbear.c` looks at the window size once a second instead.

## Layout

| Path | What |
|---|---|
| `dropbear/src` | dropbear's sources (only the client + common objects are built) |
| `dropbear/libtomcrypt/src`, `dropbear/libtommath` | the bundled crypto + bignum libraries |
| `port/config.h` | what configure would find on Phorepoc, written by hand (the build never runs configure) |
| `port/localoptions.h` | client only: no X11 / agent forwarding, no proxy command or jump hosts (both fork), no zlib |
| `port/phe_dropbear.c` | what dropbear expects of a POSIX libc that P.I.P.S. lacks |
| `gen_mmp.sh` | writes `ssh.mmp` from dropbear's Makefile object lists |

## Update

Replace `dropbear/` with the new release's `LICENSE`, `src/`, `libtomcrypt/{src,LICENSE}` and
`libtommath/{*.c,*.h,LICENSE}`, regenerate `SHA256SUMS` (`find . -type f ! -name SHA256SUMS | sort | xargs sha256sum`, then "path hash" per line, as os/src/phevim has it), then
`sh gen_mmp.sh` (check the object lists against the new `Makefile.in`).

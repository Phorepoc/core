# phedropbear -- ssh, scp and an SSH server

`ssh` in zsh is the dropbear SSH client (`dbclient`, <https://github.com/mkj/dropbear>, release `DROPBEAR_2026.95`),
built on the P.I.P.S. libc with dropbear's bundled LibTomCrypt and LibTomMath. Three programs: `ssh.exe`, `scp.exe`
(OpenSSH's scp as Dropbear ships it) and the server `sshd.exe`.

## Licence

`dropbear/` is upstream's code, unmodified: dropbear MIT (`dropbear/LICENSE`), LibTomCrypt (`dropbear/libtomcrypt/LICENSE`: public domain, or WTFPL v2
where that is not possible) and LibTomMath (`dropbear/libtommath/LICENSE`: the Unlicense). `dropbear/SHA256SUMS` lists every
file with the hash of upstream's copy. The port (`port/`, `gen_mmp.sh`, `ssh.mmp`, `scp.mmp`, `sshd.mmp`) is Phorepoc's,
EPL-2.0 OR GPL-2.0-or-later. Nothing under the GPL is built.

## Use

`ssh [-p port] user@host [command]`. The first connection shows the server's key fingerprint and asks; the answer is kept in `C:\.ssh\known_hosts`.
Password login (nothing is shown while typing), remote shell and commands, Ctrl-C, window size and exit code work as on Linux; `-L` and `-R` forward ports.
`-i` takes a key in dropbear's own format. Not there: a proxy command, jump hosts, agent and X11 forwarding (they start other programs through `fork`).

`scp [-r] [-p] [-P port] [-i key] from... to` copies files and folders to and from a server that has `scp` as well: `scp notes.txt user@host:`,
`scp -r user@host:pictures C:/Data/pictures`. With `-r` the folder that is copied to must not exist yet (Dropbear's rule). A single letter before
the colon is a drive, so a server whose name has one letter only needs its address or full name. scp starts ssh for the connection; `-S` names another one.

The terminal's non-blocking mode that ssh asks for is in P.I.P.S. (`os/toolchain/shims/backend_board/uredirdesc.cpp`). P.I.P.S. has no
SIGWINCH and no SIGPIPE; `port/phe_dropbear.c` looks at the window size once a second instead.

## The server

`sshd [-p PORT]` listens on port 22 and starts one process of its own for each connection, eight at most. A login needs a key; there are no password logins.
Any user name will do: the system has one user. A session with a terminal gets zsh in the folder `/data`, a session with a command runs the command.

| Command | What it does |
|---|---|
| `sshd add-key KEYTYPE KEY [COMMENT]` | adds a key: the line of an `id_*.pub` file; the caller needs the right to change the device's data |
| `sshd list-keys` | shows the type, the last characters and the comment of each key |
| `sshd remove-keys` | forgets all of them |

Keys and host key lie in the server's private folder `C:\private\e7017131`. An image can bring keys in `Z:\resource\ssh\authorized_keys`: the server takes them
when it has none of its own, so also at its next start after `remove-keys`. The host key is made at the first connection and stays as long as drive C: does.

`sftp`, and `scp` in its present form, need `sftp-server.exe` (`../phesftp`) beside the server; without it `scp -O` works. Port forwarding, agent and X11 forwarding are not built.

An image with the server also carries `zsh.exe`, the terminal server `phettyd.exe`, `stdioserver.exe` (`../phestdio`) and `SignalServer.exe` (`signalserver`). They are started by name when they are needed, so a build without them gives no error: sessions then have no terminal, programs on it no input and output, and Ctrl-C ends the shell.
Phone and PC images do not start the server.

## Layout

| Path | What |
|---|---|
| `dropbear/src` | dropbear's sources |
| `dropbear/libtomcrypt/src`, `dropbear/libtommath` | the bundled crypto + bignum libraries |
| `port/config.h` | what configure would find on Phorepoc, written by hand (the build never runs configure) |
| `port/localoptions.h` | the options: no X11 / agent forwarding, no proxy command or jump hosts (both fork), no zlib |
| `port/phe_dropbear.c` | what dropbear expects of a POSIX libc that P.I.P.S. lacks |
| `port/phe_scp.h`, `port/phe_scp.c` | scp without `fork`: the few calls between `vfork` and `exec` are collected and handed to `posix_spawn`; drives in file names |
| `port/phe_sshd.h`, `port/phe_sshd.c` | what the server expects of its system: a user, its key files, a process for each connection, started programs, the log |
| `port/phe_chansession.c` | the session part with the few changes a system without `fork` needs |
| `port/phe_sshpty.cpp` | a terminal of the terminal server in the place of a pseudo terminal |
| `gen_mmp.sh` | writes `ssh.mmp`, `scp.mmp` and `sshd.mmp` from dropbear's Makefile object lists |

## Update

Replace `dropbear/` with the new release's `LICENSE`, `src/`, `libtomcrypt/{src,LICENSE}` and
`libtommath/{*.c,*.h,LICENSE}`, regenerate `SHA256SUMS` (`find . -type f ! -name SHA256SUMS | sort | xargs sha256sum`, then "path hash" per line, as os/src/phevim has it), then
`sh gen_mmp.sh` (check the object lists against the new `Makefile.in`).

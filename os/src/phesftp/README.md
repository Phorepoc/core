# phesftp: the SFTP server

`sftp-server.exe` is OpenSSH's SFTP server (<https://www.openssh.com>, portable release 10.7p2). The SSH server (`../phedropbear`) starts it when a client asks for SFTP: `sftp`, `scp` in its present form, and file managers that open `sftp://` addresses. It speaks on standard input and output and has no network access of its own to set up.

## Names

The root is drive C:, drive E: is `/mnt/e`, as in the shell. Names with a drive work as well: `scp notes.txt user@device:e:/texts/`. A session starts in `/data`.

What the server may read and write is decided by its rights, which are those of the command line tools: no private folders of programs, no system folder. There are no owners and no second names of a file (hard links); `df` in `sftp` shows the space on a drive.

## Layout

| Path | What |
|---|---|
| `openssh/` | the files of OpenSSH that the server needs, unmodified; `openssh/SHA256SUMS` lists them |
| `port/phe_sftp.h` | included before every file: names with a drive, on top of the layer of the command line tools (`../phesbase/port/phe_sbase.h`) |
| `port/phe_sftp.c` | `main()`, `poll()`, and the few functions of OpenSSH's `misc.c` and `addr.c` that are used |
| `port/phe_realpath.c` | OpenSSH's realpath for names with a drive |
| `port/phe_sftpfs.cpp` | the space on a drive, the line for the system log |
| `port/config.h` | what configure would find on Phorepoc, written by hand |
| `port/syslog.h`, `port/util.h`, `port/netinet/` | headers the C library does not have |

## Licence

`openssh/LICENCE` has the terms of OpenSSH: ISC and BSD licences, file by file. `port/` and `sftp-server.mmp` are Phorepoc's, EPL-2.0 OR GPL-2.0-or-later.

## Update

Check the signature of the new release, copy the files that are in `openssh/` from it, and write the list again in that folder: `find . -type f ! -name SHA256SUMS | sort | xargs sha256sum`, then "path hash" on each line.

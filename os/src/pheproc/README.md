# pheproc -- ps, kill, uname, hostname, clear, printenv, df, free, uptime, settime, phedevkey, reboot, base64, hexdump, stat, more, gzip, unzip, pgrep, pkill, killall, diff, ping, ifconfig, nslookup, wget, nc, dmesg, nproc

`ps [word]` lists the running processes (PID = the kernel's process id, what P.I.P.S. `getpid()` returns; threads,
priority, full name). `kill [-SIGNAL | -s SIGNAL] pid|name...` ends processes by id or by a part of the name
(`kill sysap`). A program of the C library gets the signal and may handle or ignore it, `-KILL` and every other process is ended at once; the parent sees 128 + the signal, as in any shell. `kill -0` only checks a process exists.
zsh's `kill` builtin runs kill.exe for processes that are not P.I.P.S. children (zsh itself cannot hold
PowerMgmt: every DLL it loads would need it too). Killing needs PowerMgmt, which only kill.exe carries.
`pgrep [-lnx] word...` prints the ids of the processes with that word in their name, `pkill [-SIGNAL] [-nx] word...` ends them, and
`killall [-SIGNAL] name...` ends those with exactly that name (one source, ./pgrep.cpp).
`uname` and `hostname` give the host name from `$HOSTNAME` (else `localhost`), as zsh does: the P.I.P.S. `uname()` and
`gethostname()` start the default network connection and wait for it.
`df [-h] [drive|path...]` shows each mounted drive's size, used and free space (1K blocks, `-h` human sizes) with its
Unix mount point (C: = `/`, others `/mnt/<x>`). `free [-k|-m|-h]` gives the phone's RAM from the HAL (total, used,
free). `uptime [-p|-s]` is the time since boot from the nanokernel tick count.
`settime SECONDS` sets the clock (UTC since 1970; WriteDeviceData): without a network the phone has no time source,
so PhoneLab's `settime` op runs it with the host's time.
`phedevkey [KEY [VALUE]]` lists, reads or sets the developer menu's integer settings (4 = UI renderer, 8 = GPU acceleration of the
Alfred renderer, 9 = GPU composition; src/phedevmenu/phedevmenu.h): for a script that measures one image in several
configurations. Most are read at boot.
`reboot` restarts the phone as the power menu's Restart does (marked deliberate: a slot B trial image boots again);
the starter call is phessmreset.exe (SSM imports kept out of reboot.exe); without it (golden) the kernel's restart (Power::PowerDown, EPwRestart). Needs PowerMgmt.
`base64 [-d] [-w COLS]`, `hexdump [-C] [-n LEN] [-s SKIP]` (canonical layout), `stat [-c FORMAT]` and `more` (a screen
at a time; Enter = next, q = quit) cover what sbase has no tool for.
`gzip`/`gunzip`/`zcat` (one source, ./gzip.c, on the platform zlib) and `diff` (Myers; normal or `-u`/`-U N`, `-q`,
`-r`, `-N`).
`unzip [-l|-p|-t] [-nojq] [-d folder] archive [name...]` lists, prints, tests or unpacks a zip archive. It never writes outside the folder.
`nc [-uvz] [-w seconds] host port` passes standard input to a TCP or UDP port and its answer to standard output; `nc -l port` waits for one connection.
`ping [-4|-6] [-c count] [-i seconds] [-s bytes] [-W seconds] host` sends ICMP or ICMPv6 echo requests (4 without a count, `-c 0` =
until Ctrl-C) and reports time, loss and errors on the way. `ifconfig [-a] [interface]` shows the interfaces with address, network,
gateway and name servers; it changes nothing. A connection comes up with the first program that uses the network, so "no connection"
can be the right answer after a start. `nslookup name|address...` asks the system's resolver, as every program does.
`wget [-q] [-c] [-O file] [-T seconds] url...` downloads over http and https with the system's HTTP stack, TLS engine and certificate
authorities; a certificate that cannot be verified ends the download. `-O -` writes to standard output, `-c` goes on with an incomplete file.
`dmesg [-t] [-w]` shows the recent messages of the kernel and of programs with their time (`-t` = without it, `-w` = goes on until
Ctrl-C). The kernel keeps the last 128 KB (../pheklog). `nproc` = the number of processors.

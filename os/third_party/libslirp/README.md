# libslirp (vendored)

- Upstream: https://gitlab.freedesktop.org/slirp/libslirp, tag `v4.9.9` (commit `822342ad49160b59d73de802f2b93cb9d6ed0acc`). Licence BSD-3-Clause, parts MIT (`COPYRIGHT`, `LICENSE`, the head of each file).
- Used by `src/phevmm/net` (`phevmnet.dll`): the network of a virtual machine, translated to ordinary sockets.
- `src/` holds upstream's sources. One line is changed: in `slirp.c` the part that reads `/etc/resolv.conf` is left out for Symbian (`#elif !defined(__SYMBIAN32__)`); `phevmnet.cpp` asks the network interfaces for the name server instead.
- The GLib names it uses are in `src/phevmm/net/port/glib.h`; GLib itself is not needed.
- To update: copy the files of a newer tag, change that line again, and set the version in `src/phevmm/net/port/libslirp-version.h`.

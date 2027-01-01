#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
#
# run.sh ZSH-SOURCE [OUT] -- host test of the zsh without fork(), on Linux. ZSH-SOURCE = the unpacked upstream release that
# ../README.md names. Built twice: as it is, and with this folder's exec.c, init.c and jobs.c and the state of a subshell
# (../port/phe_state.c) on posix_spawn(). Both run subshell.zsh and have to say the same; with SUITE=1 zsh's own tests run in
# both, and the chapters that fail only without fork() are listed.
set -eu
SRC=$(cd "$1" && pwd); HERE=$(cd "$(dirname "$0")" && pwd); OUT=${2:-$(mktemp -d)}
J=${JOBS:-$(nproc)}

build() {	# NAME
	[ -x "$OUT/$1/Src/zsh" ] && [ -z "${FRESH:-}" ] && [ "$1" = fork ] && return 0
	if [ ! -f "$OUT/$1/Makefile" ]; then
		mkdir -p "$OUT/$1"; cp -Rp "$SRC/." "$OUT/$1/"
		(cd "$OUT/$1" && ./configure --disable-dynamic --disable-gdbm --disable-pcre --disable-cap --without-tcsetpgrp) > "$OUT/$1.conf" 2>&1 ||
			{ tail -n 5 "$OUT/$1.conf"; exit 1; }
	fi
	if [ "$1" = spawn ]; then
		for f in exec init jobs; do cp "$HERE/../zsh/Src/$f.c" "$OUT/$1/Src/$f.c"; done
		cp "$HERE/../port/phe_state.h" "$HERE/../port/phe_script.h" "$SRC/Src/main.c" "$OUT/$1/Src/"
		printf '#include "%s"\n' "$HERE/../port/phe_state.c" "$HERE/host_spawn.c" >> "$OUT/$1/Src/main.c"
		rm -f "$OUT/$1/Src/main.o"		# make does not know what it includes
		set -- "$1" "-g -O1 -Wall -DPHE_NO_FORK ${SAN:-}" "${SAN:-}"
	else
		set -- "$1" "-g -O1" ""
	fi
	make -C "$OUT/$1" -j"$J" CFLAGS="$2" LDFLAGS="$3" > "$OUT/$1.make" 2>&1 || { grep -n 'error' "$OUT/$1.make" | head -20; tail -n 5 "$OUT/$1.make"; exit 1; }
}
build fork
build spawn
grep -A3 'phe_state.c.*warning' "$OUT/spawn.make" | head -20 || true

for k in fork spawn; do (cd "$OUT" && timeout 120 "$OUT/$k/Src/zsh" -f "$HERE/subshell.zsh" > "$OUT/$k.txt" 2>&1 || echo "exit $?" >> "$OUT/$k.txt"); done
if diff "$OUT/fork.txt" "$OUT/spawn.txt"; then echo "subshell.zsh: $(wc -l < "$OUT/fork.txt") lines, the same with and without fork()"; else exit 1; fi

[ -n "${SUITE:-}" ] || exit 0
# two of zsh's own tests are left out: they ask for the number of a subshell's own job, and for the styles of zsh/zutil, a module the
# device's zsh does not have. A chapter ends at its first failure, so they would hide what comes after them
drop() {	# CHAPTER, a line of the test: its paragraph goes
	for k in fork spawn; do
		awk -v pat="$2" 'BEGIN { RS = ""; ORS = "\n\n" } index($0, pat) == 0' "$SRC/Test/$1.ztst" > "$OUT/$k/Test/$1.ztst"
	done
}
drop A05execution "exit status for unknown ID (POSIX mode)"
drop V05styles "zstyle -L escapes the key"
for k in fork spawn; do (cd "$OUT/$k" && timeout 900 make check > "$OUT/$k.check" 2>&1 < /dev/null) & done; wait
for k in fork spawn; do
	echo "zsh's own tests, $k: $(grep 'successful test script' "$OUT/$k.check")"
	grep '^Test .* failed' "$OUT/$k.check" | sort > "$OUT/$k.bad" || true
done
diff "$OUT/fork.bad" "$OUT/spawn.bad" | grep '^>' || true

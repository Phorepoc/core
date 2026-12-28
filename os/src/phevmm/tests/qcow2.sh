#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0
# qcow2.sh [out dir] -- the test of the disk format with qemu-img as the judge: disks made by either side are read, written and checked by the
# other one. Needs g++, zlib's headers and qemu-img (says so and ends well without them).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); O=${1:-$(mktemp -d)}; mkdir -p "$O"; cd "$O"
command -v qemu-img >/dev/null 2>&1 || { echo "qcow2: no qemu-img here, not tested"; exit 0; }
echo '#include <zlib.h>' | g++ -E -x c++ - >/dev/null 2>&1 || { echo "qcow2: no zlib headers here, not tested"; exit 0; }
F="-std=c++11 -g -O1 -Wall -Wextra"
g++ $F -fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all "$HERE/qcow2_test.cpp" -o t -lz 2>err || g++ $F "$HERE/qcow2_test.cpp" -o t -lz
ok() { qemu-img check -q "$1" || { echo "qcow2: qemu-img finds faults in $1"; qemu-img check "$1" | tail -5; exit 1; }; qemu-img compare -q -f qcow2 -F raw "$1" "$2" || { echo "qcow2: $1 differs from $2"; exit 1; }; }
# a raw disk with content that packs well, content that does not, and holes
head -c 3000000 /dev/urandom > raw; head -c 5000000 /dev/zero | tr '\0' 'x' >> raw; head -c 20000000 /dev/zero >> raw; head -c 1000448 /dev/urandom >> raw; truncate -s 41943040 raw
n=0
for o in "" "-c" "-o compat=0.10" "-o cluster_size=4096" "-c -o cluster_size=512" "-c -o cluster_size=2M" "-o cluster_size=1024"; do
	n=$((n + 1)); cp raw r$n
	# shellcheck disable=SC2086
	qemu-img convert -f raw -O qcow2 $o raw d$n
	./t check d$n r$n
	case $o in *=512|*=1024) continue ;; esac		# (tiny clusters: only read)
	./t write d$n r$n $n 1500
	# written over: the space of compressed clusters stays unused, which qemu-img calls leaks (exit code 3) and which harms nothing
	case $o in *-c*) qemu-img check -q d$n || [ $? = 3 ] || { echo "qcow2: faults in d$n"; exit 1; }; qemu-img compare -q -f qcow2 -F raw d$n r$n ;; *) ok d$n r$n ;; esac
done
echo "qcow2: $n kinds of disks from qemu-img read, written and checked"
rm -f e; ./t create e 3000000512; qemu-img check -q e; [ "$(qemu-img info e | sed -n 's/^virtual size.*(\([0-9]*\) bytes)/\1/p')" = 3000000512 ] || { echo "qcow2: size of a new disk"; exit 1; }
rm -f e; ./t create e 41943040; truncate -s 0 re; truncate -s 41943040 re; ok e re; ./t write e re 77 2500; ok e re
qemu-io -f qcow2 -c 'write -P 5 1M 3M' -c flush e >/dev/null 2>&1 && ./t check e re >/dev/null 2>&1 && { echo "qcow2: a change by qemu was not seen"; exit 1; }
echo "qcow2: new disks good for qemu-img"
# larger: a small disk, one from qemu-img with compressed clusters, one with small clusters whose first table is one cluster (4 KB: up to 1 GB)
for o in "" "-c" "-o cluster_size=4096" "-o compat=0.10"; do
	cp raw rg
	# shellcheck disable=SC2086
	qemu-img convert -f raw -O qcow2 $o raw g; ./t grow g 1000000512; truncate -s 1000000512 rg
	ok g rg; ./t grow g 1000; ok g rg; ./t write g rg 9 1500
	case $o in -c) qemu-img check -q g || [ $? = 3 ]; qemu-img compare -q -f qcow2 -F raw g rg ;; *) ok g rg ;; esac
done
qemu-img convert -f raw -O qcow2 -o cluster_size=4096 raw g; ./t grow g 9000000000 >/dev/null && { echo "qcow2: a table without room was enlarged"; exit 1; }; ok g raw
qemu-img create -q -f qcow2 g 40M; qemu-img bitmap --add g b; ./t grow g 90000384; qemu-img check -q g 2>/dev/null || [ $? = 3 ]; [ "$(qemu-img info g | sed -n 's/^virtual size.*(\([0-9]*\) bytes)/\1/p')" = 90000384 ] || { echo "qcow2: size of a disk with a bitmap"; exit 1; }
echo "qcow2: larger disks good for qemu-img"
rm -f c; ./t create c 1073741824; truncate -s 0 rc; truncate -s 1073741824 rc; ./t cut c rc 5
qemu-img check -q c || [ $? = 3 ] || { echo "qcow2: faults after a cut without a flush"; qemu-img check c | tail -4; exit 1; }
echo "qcow2: sound after a cut without a flush"
./t fuzz d1 1 1500; ./t fuzz d2 2 1500; ./t fuzz d4 3 1500
echo "QCOW2 TEST PASS"

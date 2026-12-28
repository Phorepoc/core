#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
# run.sh DIR -- host test of ../seed.h in a container with g++, openssl, mtools, dosfstools and blkid
set -eu
S=$(cd "$(dirname "$0")" && pwd); D=$1; mkdir -p "$D"
g++ -std=c++11 -Wall -Wextra -Wno-unused-function -g -fsanitize=address,undefined -o "$D/seed" "$S/seed_test.cpp"
"$D/seed" names
n=0
for p in a secret 0123456789012345678901234567890123456789012345678 0123456789012345678901234567890123456789012345678901234567 "a longer password with spaces" 0123456789012345678901234567890123456789012345678901234567890123 'p"$w\'; do
	for s in abcdefghijklmnop ./AZaz09./AZaz09; do
		[ "$("$D/seed" hash "$p" $s)" = "$(openssl passwd -6 -salt $s "$p")" ] || { echo "seed: another hash for '$p'"; exit 1; }
		n=$((n + 1))
	done
done
"$D/seed" disk "$D/seed.img" user secret abcdefghijklmnop
fsck.vfat -n "$D/seed.img" > "$D/fsck.txt" || { cat "$D/fsck.txt"; exit 1; }
[ "$(blkid -p -s LABEL -o value "$D/seed.img")" = CIDATA ] || { echo "seed: label"; exit 1; }
export MTOOLS_SKIP_CHECK=1
for f in user-data meta-data; do mcopy -o -n -i "$D/seed.img" "::/$f" "$D/$f"; done
[ "$(head -n 1 "$D/user-data")" = "#cloud-config" ]
grep -q '^local-hostname: alpine-tiny$' "$D/meta-data"
grep -q "$(openssl passwd -6 -salt abcdefghijklmnop secret)" "$D/user-data"
echo "seed: $n hashes, the disk is sound"

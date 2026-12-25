#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0
# run.sh [out dir] -- builds and runs phevmm's host test (g++ with the address and undefined-behaviour sanitizers where
# they exist); checks the device tree with dtc when it is installed.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); O=${1:-$(mktemp -d)}; mkdir -p "$O"
S="-fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all"
g++ -std=c++11 -g -O1 -Wall -Wextra -Wno-unused-parameter $S "$HERE/vmm_test.cpp" -o "$O/vmm_test" 2>"$O/err" \
	|| g++ -std=c++11 -g -O1 -Wall -Wextra -Wno-unused-parameter "$HERE/vmm_test.cpp" -o "$O/vmm_test"
timeout 120 "$O/vmm_test" "$O/guest.dtb"
if command -v dtc >/dev/null 2>&1; then dtc -I dtb -O dts "$O/guest.dtb" > "$O/guest.dts" && echo "dtc: ok, $(wc -l < "$O/guest.dts") lines"; else echo "dtc: not installed"; fi

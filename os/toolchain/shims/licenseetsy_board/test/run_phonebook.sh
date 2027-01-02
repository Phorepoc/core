#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-1.0
# run_phonebook.sh -- builds and runs phonebook_test.cpp: cuts struct TPhePbEntry and the phone book block (TPbState .. Num) out of the real
# ../pheltsy_at.h, so the test always runs the code the board builds.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
H="$D/../pheltsy_at.h"
O=${TMPDIR:-/tmp}/pheltsy-phonebook-test; mkdir -p "$O"
sed -n '/^struct TPhePbEntry/,/^	};/p' "$H" > "$O/pb_struct.inc"
sed -n '/^	enum TPbState/,/^	\/\/ +CREG: \[<n>/p' "$H" > "$O/pb_block.inc"
[ -s "$O/pb_struct.inc" ] && [ -s "$O/pb_block.inc" ] || { echo "could not cut the phone book out of $H"; exit 1; }
[ -z "${CUTONLY:-}" ] || { echo "$O"; exit 0; }
${CXX:-g++} -std=c++11 -Wall -I"$O" -I"$D" "$D/phonebook_test.cpp" -o "$O/phonebook_test" && "$O/phonebook_test"

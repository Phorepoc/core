#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-1.0
# run.sh -- builds and runs nitz_test.cpp: cuts struct TPheNitz and the parser block (ParseNitzTime .. IsDigits) out of
# the real ../pheltsy_at.h, so the test always runs the code the board builds.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
H="$D/../pheltsy_at.h"
O=${TMPDIR:-/tmp}/pheltsy-nitz-test; mkdir -p "$O"
sed -n '/^struct TPheNitz/,/^	};/p' "$H" > "$O/nitz_struct.inc"
sed -n '/static TBool ParseNitzTime/,/^	static TBool IsDigits/p' "$H" > "$O/nitz_parsers.inc"
sed -n '/^	static TBool IsDigits/,/^		}/p' "$H" | tail -n +2 >> "$O/nitz_parsers.inc"
[ -s "$O/nitz_struct.inc" ] && [ -s "$O/nitz_parsers.inc" ] || { echo "could not cut the parsers out of $H"; exit 1; }
${CXX:-g++} -std=c++11 -Wall -I"$O" "$D/nitz_test.cpp" -o "$O/nitz_test" && "$O/nitz_test"

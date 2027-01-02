#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-1.0
# run_settings.sh -- builds and runs settings_test.cpp over the call settings block (and the phone book block behind it, for Fields and Num) cut out of
# the real ../pheltsy_at.h.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
H="$D/../pheltsy_at.h"
O=${TMPDIR:-/tmp}/pheltsy-settings-test; mkdir -p "$O"
sed -n '/^struct TPhePbEntry/,/^	};/p' "$H" > "$O/pb_struct.inc"
sed -n '/^struct TPheSsLine/,/^	};/p' "$H" > "$O/ss_struct.inc"
sed -n '/^	\/\/ ---- call divert, call waiting/,/^	\/\/ +CREG: \[<n>/p' "$H" > "$O/ss_block.inc"
[ -s "$O/pb_struct.inc" ] && [ -s "$O/ss_struct.inc" ] && [ -s "$O/ss_block.inc" ] || { echo "could not cut the call settings out of $H"; exit 1; }
[ -z "${CUTONLY:-}" ] || { echo "$O"; exit 0; }
${CXX:-g++} -std=c++11 -Wall -I"$O" -I"$D" "$D/settings_test.cpp" -o "$O/settings_test" && "$O/settings_test"

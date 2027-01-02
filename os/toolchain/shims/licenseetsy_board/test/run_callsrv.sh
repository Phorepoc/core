#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-1.0
# run_callsrv.sh -- builds and runs calls_test.cpp (the table of calls), nets_test.cpp (the network search) and callsrv_test.cpp over the block "the calls" cut out of the real
# ../cmmmockmesshandler.cpp, for the simulated modem alone and with a real modem's slower answers.
set -eu
D=$(cd "$(dirname "$0")" && pwd)
O=${TMPDIR:-/tmp}/pheltsy-calls-test; mkdir -p "$O"
sed -n '/^    \/\/ ---- the calls\. iCalls/,/^    \/\/ ---- end of the calls/p' "$D/../cmmmockmesshandler.cpp" > "$O/calls_block.inc"
grep -q 'end of the calls' "$O/calls_block.inc" || { echo "could not cut the calls out of cmmmockmesshandler.cpp"; exit 1; }
[ -z "${CUTONLY:-}" ] || { echo "$O"; exit 0; }
${CXX:-g++} -std=c++11 -Wall "$D/calls_test.cpp" -o "$O/calls_test" && "$O/calls_test"
${CXX:-g++} -std=c++11 -Wall -I"$O" -I"$D" "$D/callsrv_test.cpp" -o "$O/callsrv_test" && "$O/callsrv_test"
${CXX:-g++} -std=c++11 -Wall -DPHE_LTSY -I"$O" -I"$D" "$D/callsrv_test.cpp" -o "$O/callsrv_ltsy_test" && "$O/callsrv_ltsy_test"
${CXX:-g++} -std=c++11 -Wall "$D/nets_test.cpp" -o "$O/nets_test" && "$O/nets_test"

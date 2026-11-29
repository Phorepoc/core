#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

# Rung L0: build the LP64 e32def.h overlay and prove the type model with aarch64 g++ (runs in toolchain-arm64).
# Also measures the e32cmn.h/e32std.h header-level census (errors under -Werror=narrowing etc.), bounded.
# Provenance: basis: our own script. derived: n/a. not-read: n/a.
# Usage (in the container): check_types.sh <kernel/eka/include dir> <out dir>
set -eu
INC=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT/ovl"
python3 "$HERE/mk_lp64_e32def.py" "$INC/e32def.h" "$OUT/ovl/e32def.h"
CXX=aarch64-linux-gnu-g++
DEFS="-D__GCC32__ -D__EPOC32__ -D__SYMBIAN32__ -D_UNICODE -D__CPU_ARM64 -D__NO_CLASS_CONSTS__ -include $HERE/../x32/port_prelude.h"
$CXX -std=gnu++17 -ffreestanding -fno-exceptions -fno-rtti $DEFS -I"$OUT/ovl" -I"$INC" \
    -c "$HERE/typecheck.cpp" -o "$OUT/typecheck.o"
echo "L0 TYPECHECK PASS: TInt32=4 TUint32=4 TIntPtr=8 TLinAddr=8 TInt64=8 (aarch64 LP64)"
# header census: e32cmn.h (the euser public surface) under LP64, errors only, capped
printf '#include <e32cmn.h>\n#include <e32std.h>\n' > "$OUT/hdr.cpp"
if $CXX -std=gnu++17 -ffreestanding -fno-exceptions -fno-rtti $DEFS -I"$OUT/ovl" -I"$INC" \
    -fsyntax-only "$OUT/hdr.cpp" > "$OUT/hdr.log" 2>&1; then
    echo "L0 HEADER CENSUS: e32cmn.h + e32std.h compile clean under LP64"
else
    echo "L0 HEADER CENSUS: $(grep -c 'error:' "$OUT/hdr.log") errors (first 15):"
    grep 'error:' "$OUT/hdr.log" | head -15
fi

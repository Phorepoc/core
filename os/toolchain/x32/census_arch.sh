# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

# census_arch.sh -- sourced by the *_census_x32.sh scripts after their CXX/DEFS/INCS lines: the architecture switch.
#   ARCH=x32 (default): unchanged.
#   ARCH=i686 (32-bit IA-32 PCs): -m32 -march=i686, __X86__ (the 2010 headers' IA-32 code: cpudefs.h __NAKED__, the
#   machine-coded mem functions), os/toolchain/i686 first (cpudefs.h: GCC naked functions; atomics.cia: ELF names), the
#   IA-32 atomics headers, and no amd64 exec-stub shadow (x64user's u32exec.h; the 2010 u32exec.h is IA-32's own).
# Sets LDM, the ld emulation of the relocatable census link.
ARCH="${ARCH:-x32}"
LDM="elf32_x86_64"
if [ "$ARCH" = i686 ]; then
  CXX="$(echo "$CXX" | sed 's/-mx32/-m32 -march=i686 -fno-use-cxa-atexit/')"
  DEFS="$DEFS -D__X86__"
  INCS="-I toolchain/i686/include -I baseline/kernelhwsrv/kernel/eka/common/x86 $(echo "$INCS" | sed "s# -I $PORT/x64user##")"
  # kernel/hal_int.h, f32plugin.h ...: the exported epoc32 tree (epoc32_export.py) as the last resort
  INCS="$INCS -idirafter ${PHOREPOC_BUILD:-/b}/epoc32/include"
  LDM="elf_i386"
fi

/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

/* libc_vfscanf_x32.c -- arm64: the P.I.P.S. libc vfscanf.c, UNMODIFIED (the registry names ../x32/x64user's wrapper
 * of this name; a 64-bit build takes this one from the architecture's runtime dir). Its positional-"%n$" code knows two
 * va_list layouts: the ARM EABI struct (ap.__ap) and a contiguous argument block (EMULATOR || __X86GCC__). The AAPCS64
 * va_list is a structure too, whose stack-argument pointer is __stack, so the EABI branch compiles with __ap named
 * __stack. A positional argument past the register save area is still read wrong: "%n$" stays unsupported, as on
 * x86-64. */
#define __ap __stack
#include <symbian-2010/oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/libc/src/stdio/vfscanf.c>

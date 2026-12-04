/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

/* stdarg_e.h -- i686 override of ESTLIB's epoc32/include/libc/stdarg_e.h, the IA-32 twin of x32/x64user/stdarg_e.h.
 *
 * The original makes va_start pointer arithmetic on the last named parameter (&pn + its size). IA-32 passes the
 * variadic arguments on the stack, but a modern GCC at -O2 may copy a parameter into a local before taking its address,
 * and then &pn + 4 is the next LOCAL, not the next argument: sqlite3_config(SQLITE_CONFIG_MALLOC, &methods) read its
 * pointer from its own frame and copied a format string into sqlite3Config.m; sqlsrv.exe then called xInit at
 * 0x30253d74 ("t=%0") and the system state manager failed Power Management (2026-12-04). toolchain/i686/include is
 * first on every i686 user include path, so <stdarg_e.h> (included by libc/stdarg.h) resolves here.
 */
#ifndef _STDARG_E_H
#define _STDARG_E_H

typedef __builtin_va_list __e32_va_list;

#define va_start(ap, pn) __builtin_va_start(ap, pn)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)
#define va_copy(d, s) __builtin_va_copy(d, s)
/* as x32: openenvcore's stdio.h otherwise defines va_copy as (dst = src) */
#define _VA_COPY_DEFINED

#endif

/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

// u32exec.h -- x86-64 LP64 (x64): the executive call stubs. The x64 runtime directory comes before the shared x86
// user runtime (os/toolchain/x32/x64user) on the include path, so this file shadows x64user/u32exec.h for x64.
// The gate is the same as x32's: int 0x20 fast / int 0x21 slow, call number in EAX, arguments in RCX, RDX, RBX,
// RSI, result in RAX. Under the SysV LP64 ABI the arguments arrive in RDI, RSI, RDX, RCX and pointers are 64-bit,
// so every move is a full 64-bit register move (the kernel's FastExec / SlowExec read the whole registers).
// The gate preserves every register except RAX; RBX is callee-saved for the caller, so 3/4-argument stubs save it.
#ifndef __U32EXEC_H__
#define __U32EXEC_H__
#include <u32std.h>
#include <cpudefs.h>

#ifdef __KERNEL_MODE__
#define	EXEC_INT64		Int64
#define	EXEC_TIME		TTimeK
#else
#define	EXEC_INT64		TInt64
#define	EXEC_TIME		TInt64
#endif

#define __EXECDECL__	__attribute__((naked))

#define X64_EXEC_NUM(n)	__asm__ __volatile__("mov eax, %0" : : "i"(n))

#define	FAST_EXEC0(n)	X64_EXEC_NUM(n); __asm__("int 0x20 \n ret")
#define	FAST_EXEC1(n)	X64_EXEC_NUM(n); __asm__("mov rcx, rdi \n int 0x20 \n ret")
#define	SLOW_EXEC0(n)	X64_EXEC_NUM(n); __asm__("int 0x21 \n ret")
#define	SLOW_EXEC1(n)	X64_EXEC_NUM(n); __asm__("mov rcx, rdi \n int 0x21 \n ret")
#define	SLOW_EXEC2(n)	X64_EXEC_NUM(n); __asm__("mov rcx, rdi \n mov rdx, rsi \n int 0x21 \n ret")
#define SLOW_EXEC3(n)	X64_EXEC_NUM(n); \
						__asm__("push rbx      \n" \
								"mov rbx, rdx  \n" \
								"mov rcx, rdi  \n" \
								"mov rdx, rsi  \n" \
								"int 0x21      \n" \
								"pop rbx       \n" \
								"ret")
#define SLOW_EXEC4(n)	X64_EXEC_NUM(n); \
						__asm__("push rbx      \n" \
								"mov rbx, rdx  \n" \
								"mov rdx, rsi  \n" \
								"mov rsi, rcx  \n" \
								"mov rcx, rdi  \n" \
								"int 0x21      \n" \
								"pop rbx       \n" \
								"ret")

#define	KFAST_EXEC0(n)	FAST_EXEC0(n)
#define	KFAST_EXEC1(n)	FAST_EXEC1(n)
#define	KSLOW_EXEC0(n)	SLOW_EXEC0(n)
#define	KSLOW_EXEC1(n)	SLOW_EXEC1(n)
#define	KSLOW_EXEC2(n)	SLOW_EXEC2(n)
#define KSLOW_EXEC3(n)	SLOW_EXEC3(n)
#define KSLOW_EXEC4(n)	SLOW_EXEC4(n)

#ifdef __LEAVE_EQUALS_THROW__
class TTrap;
#endif

#include <exec_enum.h>
#include <e32btrace.h>
#include <exec_user.h>

#endif

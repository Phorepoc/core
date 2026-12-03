// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_setjmp.cpp -- IA-32 (i686): setjmp/longjmp for ESTLIB, in place of the ARM naked-asm
// genericopenlibs/cstdlib/LSIGNAL/JMP_MARM.CIA; the IA-32 copy of toolchain/x32/x64user/xu_setjmp.cpp (the builder
// takes this one for --arch i686). jmp_buf (cstdlib setjmp.h) is 16 x unsigned long; the cdecl callee-saved state is
// ebx esi edi ebp, the caller's esp and the return eip. Arguments on the stack. longjmp returns aRetval, or 1 when
// aRetval == 0.
__asm__(
	".att_syntax\n"					// the user line compiles with -masm=intel
	".text\n"
	".globl setjmp\n"
	".type setjmp, @function\n"
	"setjmp:\n"
	"	mov 4(%esp), %eax\n"
	"	mov %ebx, 0(%eax)\n"
	"	mov %esi, 4(%eax)\n"
	"	mov %edi, 8(%eax)\n"
	"	mov %ebp, 12(%eax)\n"
	"	lea 4(%esp), %ecx\n"			// esp as it will be after our ret
	"	mov %ecx, 16(%eax)\n"
	"	mov (%esp), %ecx\n"				// the return address
	"	mov %ecx, 20(%eax)\n"
	"	xor %eax, %eax\n"
	"	ret\n"
	".size setjmp, .-setjmp\n"
	".globl longjmp\n"
	".type longjmp, @function\n"
	"longjmp:\n"
	"	mov 4(%esp), %edx\n"
	"	mov 8(%esp), %eax\n"
	"	test %eax, %eax\n"
	"	jnz 1f\n"
	"	mov $1, %eax\n"
	"1:\n"
	"	mov 0(%edx), %ebx\n"
	"	mov 4(%edx), %esi\n"
	"	mov 8(%edx), %edi\n"
	"	mov 12(%edx), %ebp\n"
	"	mov 16(%edx), %esp\n"
	"	jmp *20(%edx)\n"
	".size longjmp, .-longjmp\n"
	".intel_syntax noprefix\n"
	);

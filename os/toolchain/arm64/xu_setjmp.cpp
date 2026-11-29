// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_setjmp.cpp -- arm64: setjmp/longjmp for ESTLIB and Open C's libc, in place of the ARM naked-asm JMP_MARM.CIA /
// jmp_marm.cia. The registry names ../x32/x64user/xu_setjmp.cpp (x32_extra); a 64-bit build takes the file of the same
// name from the architecture's runtime dir (pdk tools/emitter/build_mmp_x32.py lp64_source).
//
// jmp_buf = _JBLEN x unsigned long, _JBLEN 22 under __aarch64__ (the LP64 copies of both setjmp.h): the AAPCS64
// callee-saved state -- x19..x28, x29 (fp), x30 (lr, the return address), sp, d8..d15 = 21 doublewords, one spare.
// longjmp returns aRetval, or 1 when aRetval == 0 (as the ARM version).
__asm__(
	".text\n"
	".globl setjmp\n"
	".type setjmp, %function\n"
	"setjmp:\n"
	"	stp x19, x20, [x0, #0]\n"
	"	stp x21, x22, [x0, #16]\n"
	"	stp x23, x24, [x0, #32]\n"
	"	stp x25, x26, [x0, #48]\n"
	"	stp x27, x28, [x0, #64]\n"
	"	stp x29, x30, [x0, #80]\n"
	"	mov x2, sp\n"
	"	str x2, [x0, #96]\n"
	"	stp d8, d9, [x0, #104]\n"
	"	stp d10, d11, [x0, #120]\n"
	"	stp d12, d13, [x0, #136]\n"
	"	stp d14, d15, [x0, #152]\n"
	"	mov w0, #0\n"
	"	ret\n"
	".size setjmp, .-setjmp\n"
	".globl longjmp\n"
	".type longjmp, %function\n"
	"longjmp:\n"
	"	ldp x19, x20, [x0, #0]\n"
	"	ldp x21, x22, [x0, #16]\n"
	"	ldp x23, x24, [x0, #32]\n"
	"	ldp x25, x26, [x0, #48]\n"
	"	ldp x27, x28, [x0, #64]\n"
	"	ldp x29, x30, [x0, #80]\n"
	"	ldr x2, [x0, #96]\n"
	"	mov sp, x2\n"
	"	ldp d8, d9, [x0, #104]\n"
	"	ldp d10, d11, [x0, #120]\n"
	"	ldp d12, d13, [x0, #136]\n"
	"	ldp d14, d15, [x0, #152]\n"
	"	cmp w1, #0\n"
	"	csinc w0, w1, wzr, ne\n"
	"	ret\n"
	".size longjmp, .-longjmp\n");

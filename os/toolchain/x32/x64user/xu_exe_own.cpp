// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_exe_own.cpp -- OURS: the start of a program on x86-64 (x32 and 64 bit), written from the interface between the kernel, the loader and the user
// library. A component with own_entry=True gets it in place of xu_exe.cpp: a ported program whose licence allows no EPL-only code in it (GPL-2.0-only)
// then has none of the platform's own start-up code.
//
// The interface:
//   - the loader keeps the identifier of the program's code in the word 12 bytes behind the entry point; the code goes on at byte 16;
//   - RBX says why the program is entered: KModuleEntryReasonProcessInit (its first thread), ...ThreadInit (another thread), ...Exception (a handler
//     that the thread has set is to run);
//   - RSP points to what belongs to it: the description of the new thread, or the record of the exception, 24 words of 64 bits: type, vector, error
//     code, address; RAX RCX RDX RBX RBP RSI RDI R8..R15; then the frame for IRETQ.
// Built with -fcf-protection=none: the entry point has to be the first byte.
#include <u32std.h>
#include <e32svr.h>

extern TInt E32Main();

typedef void (*TStaticConstructor)();
extern "C" TStaticConstructor const __init_array_start[];
extern "C" TStaticConstructor const __init_array_end[];

// The user library tells the libraries of the program that it ends (their detach) only when a program has named a function for its own static
// destructors. Those are not run here: the memory goes with the process.
static void NoDestructors()
	{
	}

static TInt FirstThread()
	{
	User::InitProcess();												// the static objects of the libraries
	for (const TStaticConstructor* c = __init_array_start; c != __init_array_end; ++c)
		(*c)();															// and those of the program
	return E32Main();
	}

// Returns for an exception only: the thread goes on where it was.
extern "C" __attribute__((used)) void PheProgramEntry(TInt aReason, TAny* aBlock)
	{
	if (aReason == KModuleEntryReasonException)
		{
		User::HandleException(aBlock);
		return;
		}
	if (aReason != KModuleEntryReasonProcessInit && aReason != KModuleEntryReasonThreadInit)
		User::Invariant();

	const TBool first = aReason == KModuleEntryReasonProcessInit;
	SStdEpocThreadCreateInfo* thread = static_cast<SStdEpocThreadCreateInfo*>(aBlock);
	TInt result = UserHeap::SetupThreadHeap(!first, *thread);
	if (result != KErrNone)
		User::Exit(result);
	result = UserSvr::DllSetTls(KGlobalDestructorTlsKey, KDllUid_Special, reinterpret_cast<TAny*>(&NoDestructors));
	if (result != KErrNone)
		User::Exit(result);
	User::Exit(first ? FirstThread() : thread->iFunction(thread->iPtr));
	}

extern "C" __attribute__((naked, section(".text.entry"))) TInt _E32Startup()
	{
	__asm__(
		"jmp short 1f                \n"
		".balign 16, 0               \n"								// with the loader's word at 12
		"1:                          \n"
		"mov edi, ebx                \n"
		"mov rsi, rsp                \n"								// (x32: the upper half of RSP is zero)
		"mov rbx, rsp                \n"								// kept by the call
		"and rsp, -16                \n"
		"call PheProgramEntry        \n"
		"lea rsp, [rbx + 19*8]       \n"								// the frame for IRETQ; below it the registers as they were
		"mov rax, [rbx +  4*8]       \n"
		"mov rcx, [rbx +  5*8]       \n"
		"mov rdx, [rbx +  6*8]       \n"
		"mov rbp, [rbx +  8*8]       \n"
		"mov rsi, [rbx +  9*8]       \n"
		"mov rdi, [rbx + 10*8]       \n"
		"mov r8,  [rbx + 11*8]       \n"
		"mov r9,  [rbx + 12*8]       \n"
		"mov r10, [rbx + 13*8]       \n"
		"mov r11, [rbx + 14*8]       \n"
		"mov r12, [rbx + 15*8]       \n"
		"mov r13, [rbx + 16*8]       \n"
		"mov r14, [rbx + 17*8]       \n"
		"mov r15, [rbx + 18*8]       \n"
		"mov rbx, [rbx +  7*8]       \n"
		"iretq                       \n");
	}

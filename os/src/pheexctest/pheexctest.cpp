// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheexctest.cpp -- OURS: the user-side exception delivery test. A software exception (User::RaiseException: the
// handler runs, user side only), then a hardware one: a write to an unmapped page under a TRAP. The kernel pushes the
// register record on the user stack and re-enters the process at _E32Startup with reason 4 (xu_exe.cpp);
// User::HandleException runs the handler, which leaves, and the TRAP catches it. On x86 a page fault is reported as
// EExcPageFault (kernel/x86/ckernel.cpp VectorToType). The thread then carries on normally.
// Then a handler that returns: it gives the missing page its memory, and the instruction runs again with every register as it was.
// Then the faults that must end one thread and nothing else (each in a thread of its own): a stack overflow, a kernel call with
// an address of the thread that is not mapped, and a message to a server with such a descriptor.
#include <e32std.h>
#include <e32debug.h>
#include <f32file.h>

static volatile TInt LastExc = -1;
static RChunk* TheLazy = NULL;							// memory that comes with the first access: the handler returns
static const TInt KPage = 0x1000;

static void ExcHandler(TExcType aType)
	{
	LastExc = aType;
	if (TheLazy && TheLazy->Commit(0, KPage) == KErrNone)
		{
		TheLazy = NULL;
		return;
		}
	if (aType == EExcPageFault || aType == EExcAccessViolation)
		User::Leave(KErrAbort);
	}

static TInt __attribute__((noinline)) Deeper(TInt aDepth)
	{
	volatile TInt use[64];
	use[aDepth & 63] = aDepth;
	return Deeper(aDepth + 1) + use[(aDepth + 1) & 63];
	}

static TInt Overflow(TAny*)
	{
	return Deeper(0);
	}

static TInt BadCall(TAny* aBad)
	{
	return RThread().StackInfo(*(TThreadStackInfo*)aBad);		// the kernel itself writes to the address
	}

static TInt BadMessage(TAny* aBad)
	{
	RFs fs;
	TInt r = fs.Connect();
	if (r == KErrNone)
		{
		r = fs.Volume(*(TVolumeInfo*)aBad, EDriveZ);
		fs.Close();
		}
	return r;
	}

// a write to memory that is not there yet, with a known value in every register: are they the same after the handler has returned?
static TBool RegistersKept(volatile TInt* aLazy)
	{
#ifdef __x86_64__
	TUint64 sum;
	__asm__ __volatile__(
		"push rbp                   \n"
		"mov rax, 0x100000001       \n" "mov rcx, 0x200000002       \n" "mov rdx, 0x400000004       \n" "mov rbx, 0x800000008       \n"
		"mov rbp, 0x1000000010      \n" "mov rsi, 0x2000000020      \n" "mov r8, 0x4000000040       \n" "mov r9, 0x8000000080       \n"
		"mov r10, 0x10000000100     \n" "mov r11, 0x20000000200     \n" "mov r12, 0x40000000400     \n" "mov r13, 0x80000000800     \n"
		"mov r14, 0x100000001000    \n" "mov r15, 0x200000002000    \n"
		"mov [rdi], eax             \n"							// the fault
		"add rax, rcx               \n" "add rax, rdx               \n" "add rax, rbx               \n" "add rax, rbp               \n"
		"add rax, rsi               \n" "add rax, r8                \n" "add rax, r9                \n" "add rax, r10               \n"
		"add rax, r11               \n" "add rax, r12               \n" "add rax, r13               \n" "add rax, r14               \n"
		"add rax, r15               \n"
		"pop rbp                    \n"
		: "=&a"(sum) : "D"(aLazy) : "rcx", "rdx", "rbx", "rsi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "memory", "cc");
	return sum == MAKE_TUINT64(0x3fff, 0x3fff) && *aLazy == 1;
#else
	*aLazy = 1;
	return *aLazy == 1;
#endif
	}

// one fault in a thread of its own: how the thread ended
static TBool Fault(const char* aWhat, TThreadFunction aFunction, TAny* aArg, TBool aPanic)
	{
	RThread t;
	TInt r = t.Create(KNullDesC, aFunction, 0x4000, NULL, aArg);
	if (r != KErrNone)
		return EFalse;
	TRequestStatus s;
	t.Logon(s);
	t.Resume();
	User::WaitForRequest(s);
	const TExitCategoryName cat = t.ExitCategory();
	const TInt type = t.ExitType(), reason = t.ExitReason();
	t.Close();
	TPtrC8 what((const TUint8*)aWhat);
	TBuf8<16> cat8;
	cat8.Copy(cat);
	RDebug::Printf("PHEEXCTEST   %S: exit type %d, %S %d", &what, type, &cat8, reason);
	if (aPanic)
		return type == EExitPanic && cat == _L("KERN-EXEC") && reason == 3;
	return type == EExitPanic || (type == EExitKill && reason != KErrNone);	// the server's choice: an error or a panic
	}

GLDEF_C TInt E32Main()
	{
	User::SetExceptionHandler(ExcHandler, 0xFFFFFFFFu);
	User::RaiseException(EExcUserInterrupt);			// software: the handler runs and returns here
	const TInt sw = LastExc;
	LastExc = -1;
	TRAPD(r, *(volatile TInt*)0x1000u = 1);				// hardware: page 1 is never mapped for user code
	const TInt hw = LastExc;
	TInt sum = 0;										// registers, stack and the TRAP chain are sound afterwards
	for (TInt i = 0; i < 100; ++i)
		sum += i * (hw + 1);
	RChunk lazy;
	TBool kept = EFalse;
	if (lazy.CreateDisconnectedLocal(0, 0, 0x10000) == KErrNone)
		{
		TheLazy = &lazy;
		TRAPD(l, kept = RegistersKept((volatile TInt*)lazy.Base()));
		kept = kept && l == KErrNone;
		TheLazy = NULL;
		lazy.Close();
		}
	User::SetExceptionHandler(NULL, 0);

	User::SetJustInTime(EFalse);
	RChunk chunk;										// an address of ours with no memory behind it
	TInt faults = 0;
	if (chunk.CreateDisconnectedLocal(0, 0, 0x100000) == KErrNone)
		{
		TAny* bad = chunk.Base() + 0x80000;
		faults += Fault("stack overflow", Overflow, NULL, ETrue);
		faults += Fault("bad address in a kernel call", BadCall, bad, ETrue);
		faults += Fault("bad address in a message", BadMessage, bad, EFalse);
		chunk.Close();
		}
	RFs fs;												// the file server is still there
	TVolumeInfo v;
	const TInt after = fs.Connect() == KErrNone ? fs.Volume(v, EDriveZ) : KErrDied;
	fs.Close();
	const TBool pass = sw == EExcUserInterrupt && hw == EExcPageFault && r == KErrAbort && sum == 4950 * (EExcPageFault + 1)
			&& kept && faults == 3 && after == KErrNone;
	if (pass)
		RDebug::Printf("PHEEXCTEST PASS: raised %d, fault %d, left %d, threads %d", sw, hw, r, faults);
	else
		RDebug::Printf("PHEEXCTEST FAIL: raised %d, fault %d, left %d, sum %d, went on %d, threads %d, after %d", sw, hw, r, sum, kept, faults, after);
	return pass ? KErrNone : KErrGeneral;		// also in the kernel's exit record
	}

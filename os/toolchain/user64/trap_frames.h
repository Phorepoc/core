// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// trap_frames.h -- the chain of trap frames of a thread (sexec.cpp, ExecHandler::PushTrapFrame / PopTrapFrame keep it in the
// DThread) in user memory, so TRAP and User::Leave do not enter the kernel. Only euser ever reads the chain. Its head is in the
// 8 bytes below the thread's TLocalThreadData, which the kernels of these architectures give out as zeros. Included once, after
// LocalThreadData(); the generated kernel calls get other names in the file that emits them (KernelPushTrapFrame ...).
static inline TTrap*& TrapFrames(TLocalThreadData* aData)
	{
	return *(TTrap**)((TUint8*)aData - 8);
	}
TTrapHandler* Exec::PushTrapFrame(TTrap* aFrame)
	{
	TLocalThreadData* const d = LocalThreadData();
	TTrap*& frames = TrapFrames(d);
	aFrame->iHandler = d->iTrapHandler;
	aFrame->iNext = frames;
	frames = aFrame;
	return d->iTrapHandler;
	}
TTrap* Exec::PopTrapFrame()
	{
	TTrap*& frames = TrapFrames(LocalThreadData());
	TTrap* const f = frames;
	if (f)
		frames = f->iNext;
	return f;
	}

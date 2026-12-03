// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phebench: five fixed workloads, timed with the fast counter; the same work on every arch, so the times compare
// 32-bit with 64-bit directly. Each workload runs 3 times; the best time is printed (the least disturbed run).
#include <e32base.h>
#include <e32debug.h>
#include <e32math.h>
#include <f32file.h>
#include <hal.h>

namespace
{
TInt gFreq;
volatile TUint32 gSink;			// keeps the results alive (no dead-code elimination)

TUint32 Ms(TUint32 aTicks) { return (TUint32)((TUint64)aTicks * 1000 / (gFreq ? gFreq : 1)); }

// integer: an LCG fills 64K words, a heap sort orders them (branches, loads/stores, multiplies), 8 rounds
void SiftDown(TUint32* a, TInt root, TInt last)
	{
	for (;;)
		{
		TInt c = 2 * root + 1;
		if (c > last) return;
		if (c < last && a[c] < a[c + 1]) ++c;
		if (a[root] >= a[c]) return;
		const TUint32 t = a[root]; a[root] = a[c]; a[c] = t;
		root = c;
		}
	}

void IntWork()
	{
	const TInt n = 65536;
	TUint32* a = new TUint32[n];
	if (!a) return;
	TUint32 x = 12345;
	for (TInt r = 0; r < 8; ++r)
		{
		for (TInt i = 0; i < n; ++i) { x = x * 1103515245u + 12345u; a[i] = x; }
		for (TInt s = n / 2 - 1; s >= 0; --s) SiftDown(a, s, n - 1);
		for (TInt e = n - 1; e > 0; --e) { const TUint32 t = a[0]; a[0] = a[e]; a[e] = t; SiftDown(a, 0, e - 1); }
		if (a[0] > a[n - 1]) RDebug::Printf("PH: [phebench] int: NOT SORTED");
		gSink += a[n / 2];
		}
	delete[] a;
	}

// memory: 4 MB copied 64 times
void MemWork()
	{
	const TInt n = 4 << 20;
	TUint8* s = new TUint8[n];
	TUint8* d = new TUint8[n];
	if (s && d)
		{
		Mem::Fill(s, n, 0x5a);
		for (TInt r = 0; r < 64; ++r) { s[r] = (TUint8)r; Mem::Copy(d, s, n); gSink += d[r]; }
		}
	delete[] s;
	delete[] d;
	}

// floating point: 128x128 double matrix multiply, 8 times
void FpuWork()
	{
	const TInt n = 128;
	TReal64* a = new TReal64[n * n];
	TReal64* b = new TReal64[n * n];
	TReal64* c = new TReal64[n * n];
	if (a && b && c)
		{
		for (TInt i = 0; i < n * n; ++i) { a[i] = (i % 17) * 0.25; b[i] = (i % 13) * 0.5; }
		for (TInt r = 0; r < 8; ++r)
			for (TInt i = 0; i < n; ++i)
				for (TInt j = 0; j < n; ++j)
					{
					TReal64 sum = r;
					for (TInt k = 0; k < n; ++k) sum += a[i * n + k] * b[k * n + j];
					c[i * n + j] = sum;
					}
		gSink += (TUint32)c[n + 1];
		}
	delete[] a;
	delete[] b;
	delete[] c;
	}

// heap: 200 000 allocations of 16..1039 bytes, freed in a rolling window of 256
void HeapWork()
	{
	TAny* slot[256];
	Mem::FillZ(slot, sizeof(slot));
	TUint32 x = 777;
	for (TInt i = 0; i < 200000; ++i)
		{
		x = x * 1664525u + 1013904223u;
		const TInt k = i & 255;
		User::Free(slot[k]);
		slot[k] = User::Alloc(16 + (x >> 22));
		}
	for (TInt k = 0; k < 256; ++k) User::Free(slot[k]);
	}

// file server IPC: 5000 RFs::Entry round trips on Z:\sys\bin\euser.dll (client/server message + kernel exec calls)
void IpcWork()
	{
	RFs fs;
	if (fs.Connect() != KErrNone) return;
	TEntry e;
	for (TInt i = 0; i < 5000; ++i)
		if (fs.Entry(_L("z:\sys\bin\euser.dll"), e) == KErrNone) gSink += e.iSize;
	fs.Close();
	}

// fexec: 400 000 fast executive calls (User::Heap = Exec::Heap); sexec: 400 000 slow ones (RThread::Priority =
// Exec::ThreadGetPriority): the cost of entering and leaving the kernel, which heap and ipc pay per call
void FastExecWork()
	{
	for (TInt i = 0; i < 400000; ++i) gSink += (TUint32)(TUintPtr)&User::Heap();
	}

void SlowExecWork()
	{
	RThread t;
	for (TInt i = 0; i < 400000; ++i) gSink += (TUint32)t.Priority();
	}

// process start-up, the part of every app launch that is the OS's: create this exe again with "noop" (it returns at
// once, see E32Main), resume it, wait for its exit -- the loader, the relocations, the DLLs' static data, thread setup
void LaunchWork()
	{
	const TFileName self = RProcess().FileName();
	for (TInt i = 0; i < 20; ++i)
		{
		RProcess p;
		if (p.Create(self, _L("noop")) != KErrNone) { RDebug::Printf("PH: [phebench] launch: create failed"); return; }
		TRequestStatus s;
		p.Logon(s);
		p.Resume();
		User::WaitForRequest(s);
		p.Close();
		}
	}

void Measure(const char* aName, void (*aFn)())
	{
	TUint32 best = 0xFFFFFFFFu;
	for (TInt r = 0; r < 3; ++r)
		{
		const TUint32 t0 = User::FastCounter();
		aFn();
		const TUint32 ms = Ms(User::FastCounter() - t0);
		if (ms < best) best = ms;
		}
	RDebug::Printf("PH: [phebench] %s %u ms", aName, best);
	}
}

TInt E32Main()
	{
	TBuf<8> arg;
	if (User::CommandLineLength() <= arg.MaxLength())
		{
		User::CommandLine(arg);
		if (arg == _L("noop"))
			return KErrNone;		// LaunchWork's child
		}
	CTrapCleanup* tc = CTrapCleanup::New();
	HAL::Get(HAL::EFastCounterFrequency, gFreq);
	User::After(20000000);		// 20 s: let the boot's own work settle first
	RDebug::Printf("PH: [phebench] start (%d-bit pointers, fast counter %d Hz)", (TInt)sizeof(TAny*) * 8, gFreq);
	// warm-up: 600 ms of busy work first, so a frequency governor that stepped down during the 20 s wait is back at
	// its top clock before anything is timed (an ondemand-like governor raises the clock only after a busy sample; the
	// first test otherwise ran at the lowest clock on some boots, int 160 -> 285 ms)
	{
	TUint32 c0 = User::FastCounter();
	while ((TUint32)(User::FastCounter() - c0) < (TUint32)(gFreq / 1000 * 600)) gSink += c0;
	}
	Measure("int", IntWork);
	Measure("mem", MemWork);
	Measure("fpu", FpuWork);
	Measure("heap", HeapWork);
	Measure("ipc", IpcWork);
	Measure("fexec", FastExecWork);
	Measure("sexec", SlowExecWork);
	Measure("launch", LaunchWork);	// 20 process starts
	RDebug::Printf("PH: [phebench] done (sink %u)", gSink);
	delete tc;
	return KErrNone;
	}

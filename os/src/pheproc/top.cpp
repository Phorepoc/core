// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// top.cpp -- top [-b] [-n N] [-d secs]: the processes by CPU use, refreshed every -d seconds (default 2). A
// process's CPU time is the sum of its threads' (RThread::GetCpuTime); %CPU = its share of one CPU over the last
// interval (so up to 100 x CPUs). The header: uptime, RAM total/free, the CPU total (work) and idle (the per-CPU null threads). q quits (the terminal is raw,
// ../phetermios); -b = plain text without screen control (for a pipe), -n = stop after N screens.
#include <e32std.h>
#include <hal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/select.h>
#include "../phetermios/termios.h"

struct TProc
	{
	TUint iPid;
	TInt64 iCpu;	// us
	TInt iThreads;
	TInt iPri;
	char iName[64];
	TInt iPct10;	// %CPU x 10
	};

static const int KMax = 256;
static TInt64 gIdleCpu;	// the per-CPU null threads (ekern.exe::Null*): idle, not kernel work
static int gNoCpu;	// the kernel keeps no thread CPU times (built without MONITOR_THREAD_CPU_TIME)

static void Narrow(const TDesC& aIn, char* aOut, int aMax)
	{
	int n = aIn.Length() < aMax - 1 ? aIn.Length() : aMax - 1;
	for (int i = 0; i < n; ++i)
		aOut[i] = (char)(aIn[i] < 0x80 ? aIn[i] : '?');
	aOut[n] = 0;
	}

static int Sample(TProc* aOut)
	{
	int n = 0;
	gIdleCpu = 0;
	TFindProcess fp(_L("*"));
	TFullName name;
	while (n < KMax && fp.Next(name) == KErrNone)
		{
		RProcess p;
		if (p.Open(fp) != KErrNone)
			continue;
		if (p.ExitType() == EExitPending)
			{
			TProc& r = aOut[n++];
			r.iPid = (TUint)p.Id();
			r.iPri = p.Priority();
			r.iCpu = 0;
			r.iThreads = 0;
			r.iPct10 = 0;
			TFullName tn;
			TBuf<KMaxFullName> pat(name);
			pat.Append(_L("::*"));
			TFindThread ft(pat);
			while (ft.Next(tn) == KErrNone)
				{
				++r.iThreads;
				RThread t;
				if (t.Open(ft) == KErrNone)
					{
					TTimeIntervalMicroSeconds us;
					const TInt e = t.GetCpuTime(us);
					// the per-CPU idle threads ("...::Null", "...::Null1"...) count as idle, not as ekern.exe's time
					const TInt sep = tn.Find(_L("::"));
					const TBool idle = sep >= 0 && tn.Mid(sep + 2).Left(4) == _L("Null");
					if (e == KErrNone && idle)
						gIdleCpu += us.Int64();
					else if (e == KErrNone)
						r.iCpu += us.Int64();
					else if (e == KErrNotSupported)
						gNoCpu = 1;
					t.Close();
					}
				}
			// the short name: "SysAp[100058f3]0001" -> "SysAp"
			TInt cut = name.Locate('[');
			Narrow(cut > 0 ? name.Left(cut) : TPtrC(name), r.iName, sizeof r.iName);
			}
		p.Close();
		}
	return n;
	}

static int ByCpu(const void* a, const void* b)
	{
	const TProc* x = (const TProc*)a;
	const TProc* y = (const TProc*)b;
	return y->iPct10 != x->iPct10 ? y->iPct10 - x->iPct10 : (int)x->iPid - (int)y->iPid;
	}

// wait up to aMs for a key; 1 = quit
static int WaitKey(int aMs, int aRaw)
	{
	if (!aRaw)
		{
		User::After(aMs * 1000);
		return 0;
		}
	fd_set rd;
	struct timeval tv = { aMs / 1000, (aMs % 1000) * 1000 };
	FD_ZERO(&rd);
	FD_SET(0, &rd);
	if (select(1, &rd, 0, 0, &tv) > 0)
		{
		unsigned char c;
		if (read(0, &c, 1) == 1 && (c == 'q' || c == 'Q' || c == 3))
			return 1;
		}
	return 0;
	}

int main(int argc, char** argv)
	{
	int batch = 0, iters = -1, delay = 2;
	for (int i = 1; i < argc; i++)
		{
		if (!strcmp(argv[i], "-b"))
			batch = 1;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc)
			iters = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-d") && i + 1 < argc)
			delay = atoi(argv[++i]) > 0 ? atoi(argv[i]) : 1;
		else
			{
			fprintf(stderr, "usage: top [-b] [-n N] [-d secs]\n");
			return 2;
			}
		}
	if (!isatty(1))
		batch = 1;
	int rows = 24, cols = 80;
	struct winsize w;
	if (!batch && ioctl(1, TIOCGWINSZ, &w) == 0 && w.ws_row > 4)
		{
		rows = w.ws_row;
		cols = w.ws_col;
		}
	struct termios old, raw;
	const int rawok = !batch && tcgetattr(0, &old) == 0;
	if (rawok)
		{
		raw = old;
		cfmakeraw(&raw);
		tcsetattr(0, TCSANOW, &raw);
		}
	TProc* prev = new TProc[KMax];
	TProc* cur = new TProc[KMax];
	int nprev = Sample(prev);
	TInt64 idlePrev = gIdleCpu;
	TUint32 t0 = User::NTickCount();
	TInt tick = 1000;
	HAL::Get(HALData::ENanoTickPeriod, tick);
	const char* nl = batch ? "\n" : "\r\n";
	for (int it = 0; iters < 0 || it < iters; it++)
		{
		if (WaitKey(it == 0 && !batch ? 500 : delay * 1000, rawok))
			break;
		int n = Sample(cur);
		TInt64 idle = gIdleCpu - idlePrev;
		idlePrev = gIdleCpu;
		if (idle < 0)
			idle = 0;
		TUint32 t1 = User::NTickCount();
		TInt64 wall = (TInt64)(TUint32)(t1 - t0) * tick;	// us
		t0 = t1;
		TInt64 total = 0;
		for (int i = 0; i < n; i++)
			{
			TInt64 before = 0;
			for (int j = 0; j < nprev; j++)
				if (prev[j].iPid == cur[i].iPid)
					{
					before = prev[j].iCpu;
					break;
					}
			TInt64 d = cur[i].iCpu - before;
			if (d < 0)
				d = 0;
			total += d;
			cur[i].iPct10 = wall > 0 ? (TInt)(d * 1000 / wall) : 0;
			}
		qsort(cur, n, sizeof *cur, ByCpu);
		TInt ram = 0, ramFree = 0, cpus = 1;
		HAL::Get(HALData::EMemoryRAM, ram);
		HAL::Get(HALData::EMemoryRAMFree, ramFree);
		TUint64 up = (TUint64)t1 * (TUint32)tick / 1000000u;
		if (!batch)
			fputs("\033[H\033[2J", stdout);
		if (gNoCpu)
			{
			printf("top - up %lu:%02lu:%02lu, %d processes (this kernel keeps no CPU times: %%CPU -)%s",
				(unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), (unsigned long)(up % 60), n, nl);
			}
		else
		printf("top - up %lu:%02lu:%02lu, %d processes, CPU %d.%d%%, idle %d.%d%%%s", (unsigned long)(up / 3600),
			(unsigned long)(up / 60 % 60), (unsigned long)(up % 60), n,
			wall > 0 ? (int)(total * 1000 / wall / 10) : 0, wall > 0 ? (int)(total * 1000 / wall % 10) : 0,
			wall > 0 ? (int)(idle * 1000 / wall / 10) : 0, wall > 0 ? (int)(idle * 1000 / wall % 10) : 0, nl);
		printf("Mem: %dM total, %dM free%s%s", ram >> 20, ramFree >> 20, nl, nl);
		printf("  PID THR PRI  %%CPU   TIME+ NAME%s", nl);
		int shown = batch ? n : rows - 5;
		(void)cpus;
		for (int i = 0; i < n && i < shown; i++)
			{
			const TProc& r = cur[i];
			unsigned long s = (unsigned long)(r.iCpu / 1000000);
			char line[160];
			if (gNoCpu)
				snprintf(line, sizeof line, "%5lu %3d %3d     -       - %s", (unsigned long)r.iPid, r.iThreads, r.iPri,
					r.iName);
			else
				snprintf(line, sizeof line, "%5lu %3d %3d %3d.%d %3lu:%02lu %s", (unsigned long)r.iPid, r.iThreads,
					r.iPri, r.iPct10 / 10, r.iPct10 % 10, s / 60, s % 60, r.iName);
			if (!batch && (int)strlen(line) > cols)
				line[cols] = 0;
			printf("%s%s", line, nl);
			}
		if (batch)
			fputs(nl, stdout);
		fflush(stdout);
		TProc* t = prev;
		prev = cur;
		cur = t;
		nprev = n;
		}
	if (rawok)
		tcsetattr(0, TCSANOW, &old);
	delete[] prev;
	delete[] cur;
	return 0;
	}

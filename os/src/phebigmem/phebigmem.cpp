// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phebigmem.cpp -- test of chunks above 2 GB (RChunk::CreateLarge), LP64 only.
//   phebigmem              the checks that need little memory
//   phebigmem fill MB      also fills MB megabytes, reads them back and reports the time; "hold" as a third word keeps them for 20 s,
//                          so that a second one can run beside it
//   phebigmem over         takes memory until the system says no, gives it back and checks that it is there again
//   phebigmem malloc MB    the C library: MB megabytes in blocks of many sizes (this program's heap ends at 1 MB), then in one
//                          block that grows; "two" as a third word: two threads at once
//   phebigmem map MB       the C library: mmap() without a file, MB megabytes, and a mapped file beside it; sysconf()

#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <e32svr.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

#ifdef __LP64__

// (the SDK's <sys/mman.h> and <unistd.h> name them; here stand Open C's own)
#ifndef MAP_ANON
#define MAP_ANON 0x20
#define MADV_DONTNEED 4
extern "C" IMPORT_C int madvise(void*, size_t, int);
#endif
#ifndef _SC_PHYS_PAGES
#define _SC_PHYS_PAGES 121
#endif

static TInt gBad = 0;

static void Check(const char* aWhat, TBool aOk, TInt64 aValue)
	{
	if (!aOk)
		++gBad;
	RDebug::Printf("PH: [bigmem] %s: %s (%Ld)", aWhat, aOk ? "ok" : "WRONG", aValue);
	}

static TInt FreeMb()
	{
	TMemoryInfoV2Buf info;
	UserHal::MemoryInfo(info);
	return TInt((info().iFreeRam ? info().iFreeRam : TInt64(info().iFreeRamInBytes)) >> 20);
	}

// every page gets its own number at the start and its complement at the end
static void Fill(TUint8* aBase, TInt64 aSize)
	{
	for (TInt64 o = 0; o < aSize; o += 4096)
		{
		*(TInt64*)(aBase + o) = o ^ 0x5A5A0000;
		*(TInt64*)(aBase + o + 4088) = ~o;
		}
	}

static TInt64 FirstWrong(const TUint8* aBase, TInt64 aSize)
	{
	for (TInt64 o = 0; o < aSize; o += 4096)
		if (*(const TInt64*)(aBase + o) != (o ^ 0x5A5A0000) || *(const TInt64*)(aBase + o + 4088) != ~o)
			return o;
	return -1;
	}

// memory another program had before must not be seen: every byte of a new page is the chunk's clear byte
static TInt64 FirstUncleared(const TUint8* aBase, TInt64 aSize)
	{
	for (TInt64 o = 0; o < aSize; o += 4096)
		for (TInt i = 0; i < 4096; i += 1360)	// the first and the last word of a page and two between them
			if (*(const TUint64*)(aBase + o + i) != 0x0303030303030303ull || *(const TUint64*)(aBase + o + 4088) != 0x0303030303030303ull)
				return o + i;
	return -1;
	}

// the processor's own counter, in millions: says whether the system's clock kept up
#ifdef __x86_64__
#define KCOUNTS "million counts"
#else
#define KCOUNTS "ms"
#endif
static TInt MCounts()
	{
#ifdef __x86_64__
	return TInt(__builtin_ia32_rdtsc() / 1000000);
#else
	return TInt(User::NTickCount());			// the processor's counter is closed to programs
#endif
	}

static const TInt64 KMB = 1 << 20;
static const TInt64 KGB = 1 << 30;

static void Small()
	{
	RChunk c;
	TInt r = c.CreateLarge(64 * KGB, EOwnerProcess, 0);
	Check("reserve 64 GB", r == KErrNone, r);
	if (r != KErrNone)
		return;
	TUint8* b = c.Base();
	Check("address above the 4 GB window", (TUint64)b >= (TUint64)0x200000000LL, (TInt64)b);
	Check("nothing committed", c.SizeLarge() == 0, c.SizeLarge());
	Check("MaxSize says at most 2 GB", c.MaxSize() == KMaxTInt, c.MaxSize());
	r = c.CommitLarge(0, 1);
	Check("commit the first byte", r == KErrNone, r);
	static const TInt64 KAt[] = { 2 * KGB - 8192, 4 * KGB - 8192, 5 * KGB + 12 * KMB, 64 * KGB - 16384 };
	TInt64 pages = c.SizeLarge();
	for (TUint i = 0; i < sizeof(KAt) / sizeof(KAt[0]); ++i)
		{
		r = c.CommitLarge(KAt[i], 16384);	// the first two cross a border
		Check("commit 16 KB at", r == KErrNone, KAt[i]);
		if (r != KErrNone)
			continue;
		pages += 16384;
		TInt dirty = 0;
		for (TInt j = 0; j < 16384; ++j)
			dirty |= b[KAt[i] + j];
		Check("new memory is clear", !dirty, dirty);
		Fill(b + KAt[i], 16384);
		}
	Check("size", c.SizeLarge() == pages, c.SizeLarge());
	for (TUint i = 0; i < sizeof(KAt) / sizeof(KAt[0]); ++i)
		{
		const TInt64 w = FirstWrong(b + KAt[i], 16384);
		Check("read back at", w < 0, KAt[i]);
		}
	r = c.CommitLarge(5 * KGB + 12 * KMB, 4096);
	Check("a second commit is refused", r == KErrAlreadyExists, r);
	r = c.CommitLarge(64 * KGB, 4096);
	Check("a commit behind the end is refused", r == KErrArgument, r);
	r = c.CommitLarge(-4096, 4096);
	Check("a negative offset is refused", r == KErrArgument, r);
	// the kernel writes and reads there too: a descriptor in the large region, filled by a call
	TPtr8 d(b + 4 * KGB - 64, 0, 128);
	RProcess me;
	TFullName* name = new (b + 5 * KGB + 12 * KMB) TFullName;
	*name = me.FullName();
	Check("a name written at 5 GB", name->Length() > 0, name->Length());
	TRequestStatus* st = new (b + 4 * KGB + 1024) TRequestStatus;
	RTimer t;
	t.CreateLocal();
	t.After(*st, 20000);
	User::WaitForRequest(*st);
	Check("a request completed at 4 GB", st->Int() == KErrNone, st->Int());
	t.Close();
	d.Copy(_L8("across"));
	Check("a descriptor at the 4 GB border", d.Length() == 6, d.Length());
	r = c.DecommitLarge(0, 64 * KGB);
	Check("decommit everything", r == KErrNone && c.SizeLarge() == 0, r);
	r = c.CommitLarge(5 * KGB + 12 * KMB, 4096);
	Check("commit there again", r == KErrNone, r);
	c.Close();
	r = c.CreateLarge((TInt64)1 << 50);
	Check("2^50 bytes are refused", r != KErrNone, r);
	if (r == KErrNone)
		c.Close();
	// addresses come back when a chunk goes
	TInt m = MCounts();
	for (TInt i = 0; i < 200 && r != 1; ++i)
		{
		RChunk e;
		const TInt q = e.CreateLarge(200 * KGB);
		if (q != KErrNone || e.CommitLarge(150 * KGB, 4096) != KErrNone)
			r = 1;
		if (q == KErrNone)
			e.Close();
		}
	Check("200 times 200 GB, one after the other", r != 1, r);
	RDebug::Printf("PH: [bigmem] that took %d " KCOUNTS, MCounts() - m);
	}

static void Big(TInt64 aSize, TBool aHold)
	{
	RChunk c;
	TInt r = c.CreateLarge(aSize + KGB);
	Check("reserve", r == KErrNone, r);
	if (r != KErrNone)
		return;
	TTime a, z;
	TInt m = MCounts();
	a.HomeTime();
	r = c.CommitLarge(KGB / 2, aSize);
	z.HomeTime();
	m = MCounts() - m;
	Check("commit, MB", r == KErrNone, aSize >> 20);
	RDebug::Printf("PH: [bigmem] commit %d ms (%d " KCOUNTS "), free now %d MB", (TInt)(z.MicroSecondsFrom(a).Int64() / 1000), m, FreeMb());
	if (r == KErrNone)
		{
		const TInt64 u = FirstUncleared(c.Base() + KGB / 2, aSize);
		Check("the new memory is cleared, first place that is not", u < 0, u);
		m = MCounts();
		a.HomeTime();
		Fill(c.Base() + KGB / 2, aSize);
		const TInt64 w = FirstWrong(c.Base() + KGB / 2, aSize);
		z.HomeTime();
		m = MCounts() - m;
		Check("fill and read back, first wrong place", w < 0, w);
		RDebug::Printf("PH: [bigmem] fill and read %d ms (%d " KCOUNTS ")", (TInt)(z.MicroSecondsFrom(a).Int64() / 1000), m);
		if (aHold)
			{
			User::After(20000000);
			Check("still right after 20 s", FirstWrong(c.Base() + KGB / 2, aSize) < 0, 0);
			}
		}
	c.Close();
	}

static void Over()
	{
	RChunk c;
	TInt r = c.CreateLarge(64 * KGB);
	Check("reserve 64 GB", r == KErrNone, r);
	if (r != KErrNone)
		return;
	TInt64 o = 0;
	while (o < 64 * KGB && (r = c.CommitLarge(o, 16 * KMB)) == KErrNone)
		o += 16 * KMB;
	c.DecommitLarge(0, o);	// at once: the others need memory too
	Check("the system said no memory, after MB", r == KErrNoMemory, o >> 20);
	Check("all of it given back", c.SizeLarge() == 0, c.SizeLarge());
	r = c.CommitLarge(0, o / 2);
	Check("half of it again", r == KErrNone, r);
	c.Close();
	}

// ---- malloc

struct TCell										// a block of the test: linked, and marked at both ends
	{
	TCell* iNext;
	TUint64 iSize, iMark;
	};

static TUint64& Last(TCell* c) { return *(TUint64*)((TUint8*)c + c->iSize - 8); }

static TUint Random(TUint& aSeed) { return aSeed = aSeed * 1103515245 + 12345; }

struct TBlocks
	{
	TInt64 iBytes;
	TInt iWrong, iCount, iHigh;
	TUint iSeed;
	};

static TInt Blocks(TAny* aPtr)
	{
	TBlocks& t = *(TBlocks*)aPtr;
	TCell* all = NULL;
	TInt64 had = 0;
	while (had < t.iBytes)
		{
		const TUint r = Random(t.iSeed) >> 8;
		const TInt kind = r % 64;
		const size_t n = (kind == 0 ? 1000000 + r % 30000000 : kind < 8 ? 5000 + r % 200000 : 32 + r % 2000) & ~(size_t)7;
		TCell* const c = (TCell*)malloc(n);
		if (!c)
			break;
		c->iNext = all;
		c->iSize = n;
		Last(c) = c->iMark = (TUint64)c ^ n;
		all = c;
		had += n;
		++t.iCount;
		if ((TUint64)c >= (TUint64)0x200000000LL)
			++t.iHigh;
		}
	t.iBytes = had;
	// every second one goes, every fourth gets another size, then all of them
	TCell** p = &all;
	for (TInt i = 0; *p; ++i)
		{
		TCell* c = *p;
		if (c->iMark != ((TUint64)c ^ c->iSize) || Last(c) != c->iMark)
			++t.iWrong;
		if (i & 1)
			{
			*p = c->iNext;
			free(c);
			continue;
			}
		if (!(i & 2))
			{
			const size_t n = i & 4 ? c->iSize * 2 : Max((size_t)(c->iSize / 2 & ~(size_t)7), (size_t)32);
			const TUint64 mark = c->iMark;
			TCell* const d = (TCell*)realloc(c, n);
			if (d)
				{
				if (d->iMark != mark)
					++t.iWrong;
				*p = c = d;
				d->iSize = n;
				Last(d) = d->iMark = (TUint64)d ^ n;
				}
			}
		p = &c->iNext;
		}
	for (TCell* c = all; c; )
		{
		TCell* const next = c->iNext;
		if (c->iMark != ((TUint64)c ^ c->iSize) || Last(c) != c->iMark)
			++t.iWrong;
		free(c);
		c = next;
		}
	return KErrNone;
	}

static void Malloc(TInt64 aBytes, TBool aTwo)
	{
	TTime a, z;
	a.HomeTime();
	TBlocks t[2] = { { aBytes / (aTwo ? 2 : 1), 0, 0, 0, 1 }, { aBytes / 2, 0, 0, 0, 77 } };
	RThread other;
	TRequestStatus done;
	if (aTwo)
		{
		const TInt r = other.Create(_L("second"), Blocks, 0x4000, NULL, &t[1]);	// the same heap
		Check("a second thread", r == KErrNone, r);
		if (r != KErrNone)
			return;
		other.Logon(done);
		other.Resume();
		}
	Blocks(&t[0]);
	if (aTwo)
		{
		User::WaitForRequest(done);
		other.Close();
		}
	z.HomeTime();
	for (TInt i = 0; i <= aTwo; ++i)
		{
		Check("blocks, MB", t[i].iBytes >= aBytes / (aTwo ? 2 : 1), t[i].iBytes >> 20);
		Check("blocks that changed", t[i].iWrong == 0, t[i].iWrong);
		Check("blocks above the 4 GB window", t[i].iHigh > 0, t[i].iHigh);
		RDebug::Printf("PH: [bigmem] %d blocks", t[i].iCount);
		}
	RDebug::Printf("PH: [bigmem] malloc, realloc, free %d ms", (TInt)(z.MicroSecondsFrom(a).Int64() / 1000));
	// one block that grows
	TUint8* b = NULL;
	TInt64 had = 0;
	TBool right = ETrue;
	for (TInt64 n = 20 * KMB; right; n = Min(n * 3, aBytes))
		{
		TUint8* const c = (TUint8*)realloc(b, n);
		if (!c)
			{
			right = EFalse;
			break;
			}
		b = c;
		right = !had || FirstWrong(b, had) < 0;
		if (had == aBytes)
			break;
		Fill(b, n);
		had = n;
		}
	Check("one block grown to, MB", right && had == aBytes, had >> 20);
	free(b);
	b = (TUint8*)calloc((size_t)(aBytes >> 12), 4096);
	TInt64 dirty = 0;
	for (TInt64 o = 0; b && o < aBytes; o += 4096)
		dirty += *(TInt64*)(b + o) != 0 || *(TInt64*)(b + o + 4088) != 0;
	Check("calloc of all of it is clear", b && !dirty, dirty);
	if (b)
		memset(b, 0x5A, aBytes);
	Check("memset to the last byte", b && b[aBytes - 1] == 0x5A && b[aBytes / 2] == 0x5A, aBytes);
	free(b);
	Check("2^42 bytes are refused", !malloc((size_t)1 << 42), 0);
	}

// ---- mmap

static void MapFile()
	{
	static const char KName[] = "c:\\phebigmem.tmp";
	const int f = open(KName, O_RDWR | O_CREAT | O_TRUNC, 0600);
	char text[5000];
	memset(text, 'm', sizeof(text));
	const TBool written = f >= 0 && write(f, text, sizeof(text)) == (int)sizeof(text);
	char* const m = written ? (char*)mmap(0, sizeof(text), PROT_READ, MAP_PRIVATE, f, 0) : (char*)MAP_FAILED;
	Check("a file is mapped as before", m != MAP_FAILED && !memcmp(m, text, sizeof(text)), errno);
	if (m != MAP_FAILED)
		Check("... and let go", munmap(m, sizeof(text)) == 0, errno);
	if (f >= 0)
		close(f);
	unlink(KName);
	}

static void Map(TInt64 aBytes)
	{
	const long page = sysconf(_SC_PAGESIZE), pages = sysconf(_SC_PHYS_PAGES), cpus = sysconf(_SC_NPROCESSORS_ONLN);
	TMemoryInfoV2Buf all;
	UserHal::MemoryInfo(all);
	Check("sysconf: RAM", (TInt64)page * pages == all().iTotalRam, pages);
	Check("sysconf: processors", cpus >= 1 && cpus <= 64, cpus);
	const TInt before = FreeMb();
	TUint8* const m = (TUint8*)mmap(0, aBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
	Check("mmap without a file", m != MAP_FAILED, m == MAP_FAILED ? errno : (TInt64)(TLinAddr)m);
	if (m == MAP_FAILED)
		return;
	TInt64 dirty = 0;
	for (TInt64 o = 0; o < aBytes; o += 4096)
		dirty += *(TInt64*)(m + o) != 0;
	Check("it is clear", !dirty, dirty);
	Fill(m, aBytes);
	TInt64 wrong = FirstWrong(m, aBytes);
	Check("every page keeps its contents", wrong < 0, wrong);
	MapFile();
	// give back the third quarter, the rest stays
	const TInt64 q = aBytes / 4 & ~(KMB - 1);
	Check("munmap in the middle", munmap(m + 2 * q, q) == 0, errno);
	User::After(1000000);
	Check("its RAM is free again", FreeMb() >= before - TInt((aBytes - q) >> 20) - 24, FreeMb());
	wrong = FirstWrong(m, 2 * q);
	Check("the part before it is whole", wrong < 0, wrong);
	Check("the part behind it is whole", *(TInt64*)(m + 3 * q) == (3 * q ^ 0x5A5A0000) && *(TInt64*)(m + aBytes - 8) == ~(aBytes - 4096), 3 * q);
	Check("madvise: the pages are clear", madvise(m, q, MADV_DONTNEED) == 0 && !*(TInt64*)m && !*(TInt64*)(m + q - 8) && *(TInt64*)(m + q) == (q ^ 0x5A5A0000), errno);
	TUint8* const again = (TUint8*)mmap(m + 2 * q, KMB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
	Check("mmap at a fixed place", again == m + 2 * q && !*(TInt64*)again, errno);
	Check("munmap of everything", munmap(m, aBytes) == 0, errno);
	// reserved only: no RAM until mprotect
	const TInt64 room = 64 * KGB;
	const TInt free1 = FreeMb();
	TUint8* const r = (TUint8*)mmap(0, room, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	Check("64 GB reserved", r != MAP_FAILED && free1 - FreeMb() < 32, r == MAP_FAILED ? errno : free1 - FreeMb());
	if (r != MAP_FAILED)
		{
		TUint8* const at = r + room - 2 * KMB;
		TBool ok = mprotect(at, KMB, PROT_READ | PROT_WRITE) == 0;
		if (ok)
			{
			Fill(at, KMB);
			ok = FirstWrong(at, KMB) < 0;
			}
		Check("a piece near its end is used", ok, errno);
		Check("munmap of the 64 GB", munmap(r, room) == 0, errno);
		}
	TInt bad = 0;
	void* small[64];
	for (TInt i = 0; i < 64; i++)
		{
		small[i] = mmap(0, 4096 * (i + 1), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
		if (small[i] == MAP_FAILED)
			bad++;
		else
			memset(small[i], i, 4096 * (i + 1));
		}
	for (TInt i = 0; i < 64; i++)
		if (small[i] != MAP_FAILED)
			bad += ((TUint8*)small[i])[4096 * (i + 1) - 1] != i || munmap(small[i], 4096 * (i + 1)) != 0;
	Check("64 small ones at once", !bad, bad);
	errno = 0;
	Check("2^42 bytes are refused", mmap(0, (size_t)1 << 42, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0) == MAP_FAILED && errno == ENOMEM, errno);
	}

TInt E32Main()
	{
	CTrapCleanup* const cleanup = CTrapCleanup::New();	// the C library's files need it, and a C program has it
	TBuf<64> line;
	User::CommandLine(line);
	const TInt before = FreeMb();
	RDebug::Printf("PH: [bigmem] start, free %d MB", before);
	TMemoryInfoV2Buf all;
	TMemoryInfoV1Buf old;
	UserHal::MemoryInfo(all);
	UserHal::MemoryInfo(old);
	RDebug::Printf("PH: [bigmem] RAM %d MB, at most free %d MB; the older record says %d MB", TInt(all().iTotalRam >> 20),
			TInt(all().iMaxFreeRam >> 20), old().iTotalRamInBytes >> 20);
	Check("both records agree up to 2 GB", all().iTotalRam > KMaxTInt ? old().iTotalRamInBytes == (KMaxTInt & ~0xFFF)
			: old().iTotalRamInBytes == all().iTotalRam, old().iTotalRamInBytes);
	TLex lex(line);
	const TPtrC word = lex.NextToken();
	if (word == _L("over"))
		Over();
	else if (word == _L("malloc"))
		{
		TInt mb = 0;
		TLex number(lex.NextToken());
		number.Val(mb);
		Malloc((TInt64)mb << 20, lex.NextToken() == _L("two"));
		}
	else if (word == _L("map"))
		{
		TInt mb = 0;
		TLex number(lex.NextToken());
		number.Val(mb);
		Map((TInt64)mb << 20);
		}
	else
		{
		Small();
		if (word == _L("fill"))
			{
			TInt mb = 0;
			TLex number(lex.NextToken());
			number.Val(mb);
			Big((TInt64)mb << 20, lex.NextToken() == _L("hold"));
			}
		}
	User::After(1000000);	// the kernel frees pages behind our back
	const TInt after = FreeMb();
	RDebug::Printf("PH: [bigmem] free before %d MB, after %d MB", before, after);
	RDebug::Printf("PH: [bigmem] end: %d wrong", gBad);
	delete cleanup;
	return gBad;
	}

#else

TInt E32Main()
	{
	RDebug::Printf("PH: [bigmem] nothing to test: addresses have 32 bits here");
	return KErrNotSupported;
	}

#endif

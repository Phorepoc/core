// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// vmm_test.cpp -- host test of phevmm's plain logic: the split queue, the virtio transport, disk and console, the PL011 and
// the start of an arm64 guest. It plays the guest's driver, a correct one and a hostile one. Run: run.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include "../virtio.h"
#include "../armboot.h"

static int Checks, Fails;
#define CHECK(x) do { ++Checks; if (!(x)) { ++Fails; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static const TVm64 KBase = 0x40000000;
static const int KSize = 0x40000;
alignas(4096) static TVm8 Mem[KSize + 64];		// 64 guard bytes
struct TLn : MVmLine { bool iOn = false; int iRises = 0; void Line(bool a) { if (a && !iOn) ++iRises; iOn = a; } };
struct TSink : MVmOut { std::string s; void Out(const TVm8* d, int n) { s.append((const char*)d, n); } };
struct TRam : MVmDisk
	{
	TVm8 d[8192]; int flushes = 0; bool fail = false;
	bool Read(TVm64 p, TVm8* t, TVm32 n) { if (fail || p + n > sizeof(d)) return false; memcpy(t, d + p, n); return true; }
	bool Write(TVm64 p, const TVm8* f, TVm32 n) { if (fail || p + n > sizeof(d)) return false; memcpy(d + p, f, n); return true; }
	bool Flush() { ++flushes; return !fail; }
	};

// the guest's side of one queue
struct TDrv
	{
	TVirtioMmio& d; int q; TVm64 desc, avail, used; TVm16 next = 0, seen = 0; int num;
	TDrv(TVirtioMmio& aD, int aQ, TVm64 aAt, int aNum) : d(aD), q(aQ), desc(aAt), avail(aAt + 0x1000), used(aAt + 0x2000), num(aNum) {}
	TVm8* P(TVm64 g) { return Mem + (g - KBase); }
	void W(TVm32 o, TVm32 v) { d.Write(o, 4, v); }
	void Setup()
		{
		memset(P(desc), 0, 0x3000);
		W(0x30, q); W(0x38, num);
		W(0x80, (TVm32)desc); W(0x84, desc >> 32); W(0x90, (TVm32)avail); W(0x94, avail >> 32); W(0xA0, (TVm32)used); W(0xA4, used >> 32);
		W(0x44, 1);
		}
	void Desc(int i, TVm64 a, TVm32 l, int f, int n)
		{ TVm8* p = P(desc) + 16 * i; memcpy(p, &a, 8); memcpy(p + 8, &l, 4); TVm16 x = f, y = n; memcpy(p + 12, &x, 2); memcpy(p + 14, &y, 2); }
	void Offer(int head) { TVm16 h = head; memcpy(P(avail) + 4 + 2 * (next % num), &h, 2); ++next; memcpy(P(avail) + 2, &next, 2); }
	void Go(int head) { Offer(head); W(0x50, q); }
	bool Got(TVm32& id, TVm32& len)
		{ TVm16 u; memcpy(&u, P(used) + 2, 2); if (u == seen) return false; memcpy(&id, P(used) + 4 + 8 * (seen % num), 4); memcpy(&len, P(used) + 8 + 8 * (seen % num), 4); ++seen; return true; }
	};
static void Start(TVirtioMmio& d, TVm32 lo)
	{
	d.Write(0x70, 4, 0); d.Write(0x70, 4, 1); d.Write(0x70, 4, 3);
	d.Write(0x24, 4, 0); d.Write(0x20, 4, lo); d.Write(0x24, 4, 1); d.Write(0x20, 4, 1);
	d.Write(0x70, 4, 11);
	}

static void Block()
	{
	TRam disk; TLn line; TVirtioBlk b;
	for (unsigned i = 0; i < sizeof(disk.d); ++i) disk.d[i] = (TVm8)(i * 7 + i / 512);
	TGuestMem g = { Mem, KBase, KSize };
	b.Set(g, &line); b.SetDisk(&disk, sizeof(disk.d) + 100, false);
	CHECK(b.Read(0, 4) == 0x74726976 && b.Read(4, 4) == 2 && b.Read(8, 4) == 2);
	CHECK(b.Read(0x100, 4) == 16 && b.Read(0x104, 4) == 0 && b.Read(0x100, 8) == 16 && b.Read(0x114, 4) == 512 && b.Read(0x10C, 4) == 126);
	b.Write(0x14, 4, 1); CHECK(b.Read(0x10, 4) == 1);
	b.Write(0x70, 4, 3); b.Write(0x70, 4, 11); CHECK(!(b.Read(0x70, 4) & 8));		// without VERSION_1
	Start(b, 1u << 31); CHECK(!(b.Read(0x70, 4) & 8));								// a feature that was not offered
	Start(b, 1u << 9); CHECK(b.Read(0x70, 4) == 11);
	TDrv q(b, 0, KBase, 8);
	q.Setup(); CHECK(b.Read(0x44, 4) == 1);
	b.Write(0x70, 4, 15);
	const TVm64 hdr = KBase + 0x10000, data = KBase + 0x11000, st = KBase + 0x10100;
	TVm32 id, len;
	auto req = [&](TVm32 type, TVm64 sector, TVm32 n, bool in)
		{
		memset(q.P(hdr), 0, 16); memcpy(q.P(hdr), &type, 4); memcpy(q.P(hdr) + 8, &sector, 8); *q.P(st) = 0xEE;
		q.Desc(3, hdr, 16, 1, n ? 5 : 1);
		if (n) q.Desc(5, data, n, 1 | (in ? 2 : 0), 1);
		q.Desc(1, st, 1, 2, 0);
		q.Go(3);
		id = len = 99;
		return q.Got(id, len) ? (int)*q.P(st) : -1;
		};
	for (int k = 0; k < 40; ++k)			// (the ring wraps)
		{
		memset(q.P(data), 0, 1024);
		CHECK(req(0, k % 15, 1024, true) == 0 && id == 3 && len == 1025 && !memcmp(q.P(data), disk.d + 512 * (k % 15), 1024));
		CHECK(line.iOn && b.Read(0x60, 4) == 1); b.Write(0x64, 4, 1); CHECK(!line.iOn);
		}
	memset(q.P(data), 0x5A, 512);
	CHECK(req(1, 15, 512, false) == 0 && len == 1 && disk.d[7680] == 0x5A && disk.d[8191] == 0x5A);
	CHECK(req(4, 0, 0, false) == 0 && disk.flushes == 1);
	CHECK(req(8, 0, 20, true) == 0 && !strcmp((char*)q.P(data), "phevmm"));
	CHECK(req(77, 0, 0, false) == 2);
	CHECK(req(0, 16, 512, true) == 1);				// past the end
	CHECK(req(0, ~0ull, 512, true) == 1);
	CHECK(req(0, 1ull << 55, 512, true) == 1);
	CHECK(req(0, 15, 1024, true) == 1);
	CHECK(req(0, 0, 100, true) == 1);				// not whole sectors
	CHECK(req(0, 0, 512, false) == 1);				// a read into a readable buffer
	disk.fail = true; CHECK(req(0, 0, 512, true) == 1); disk.fail = false;
	b.SetDisk(&disk, sizeof(disk.d), true);
	CHECK(req(1, 0, 512, false) == 1 && disk.d[1] != 0x5A);
	b.Write(0x64, 4, 3);
	TVm16 off = 1; memcpy(q.P(q.avail), &off, 2);	// no interrupts, please
	CHECK(req(0, 0, 512, true) == 0 && !line.iOn);
	off = 0; memcpy(q.P(q.avail), &off, 2);
	// a hostile driver: each of these must stop the device, and touch nothing outside
	for (int bad = 0; bad < 8; ++bad)
		{
		b.Write(0x64, 4, 3); q.next = q.seen = 0; Start(b, 0); q.Setup(); b.Write(0x70, 4, 15);
		q.Desc(3, hdr, 16, 1, 5); q.Desc(5, data, 512, 3, 1); q.Desc(1, st, 1, 2, 0);
		switch (bad)
			{
			case 0: q.Desc(5, KBase + KSize - 256, 512, 3, 1); break;	// over the end of the memory
			case 1: q.Desc(5, 0x1000, 512, 3, 1); break;				// below it
			case 2: q.Desc(5, ~0ull - 100, 512, 3, 1); break;			// around the address space
			case 3: q.Desc(5, data, 512, 3, 5); break;					// a loop
			case 4: q.Desc(5, data, 512, 3, 8); break;					// a descriptor that does not exist
			case 5: q.Desc(3, hdr, 16, 5, 5); break;					// indirect
			case 6: q.Desc(3, hdr, 15, 1, 5); break;					// a short header
			case 7: q.next = 500; break;								// more requests than the ring holds
			}
		q.Go(3);
		CHECK((b.Read(0x70, 4) & 64) && !q.Got(id, len) && line.iOn);
		b.Write(0x50, 4, 0);
		}
	for (int bad = 0; bad < 5; ++bad)				// rings in impossible places
		{
		Start(b, 0);
		TDrv w(b, 0, KBase, 8);
		b.Write(0x38, 4, bad == 0 ? 0 : bad == 1 ? 3 : bad == 2 ? 256 : 8);
		b.Write(0x80, 4, bad == 3 ? 0x10 : (TVm32)KBase); b.Write(0x90, 4, (TVm32)KBase + 0x1000); b.Write(0xA0, 4, bad == 4 ? (TVm32)KBase + KSize - 8 : (TVm32)KBase + 0x2000);
		b.Write(0x44, 4, 1);
		CHECK(!b.Read(0x44, 4) && (b.Read(0x70, 4) & 64));
		}
	}

static void Console()
	{
	TLn line; TSink out; TVirtioConsole c;
	TGuestMem g = { Mem, KBase, KSize };
	c.Set(g, &line); c.SetOut(&out);
	CHECK(c.Input((const TVm8*)"x", 1) == 0);
	Start(c, 0);
	TDrv rx(c, 0, KBase, 4), tx(c, 1, KBase + 0x4000, 4);
	rx.Setup(); tx.Setup(); c.Write(0x70, 4, 15);
	const TVm64 a = KBase + 0x10000;
	memcpy(tx.P(a), "hello world", 11);
	tx.Desc(0, a, 6, 1, 1); tx.Desc(1, a + 6, 5, 0, 0); tx.Go(0);
	TVm32 id, len;
	CHECK(out.s == "hello world" && tx.Got(id, len) && id == 0 && len == 0 && line.iOn);
	c.Write(0x64, 4, 1);
	CHECK(c.Input((const TVm8*)"abc", 3) == 0);
	rx.Desc(2, a, 2, 2, 0); rx.Go(2);
	CHECK(c.Input((const TVm8*)"abc", 3) == 2 && rx.Got(id, len) && id == 2 && len == 2 && !memcmp(rx.P(a), "ab", 2) && line.iOn);
	rx.Desc(1, a, 100, 2, 0); rx.Go(1);
	CHECK(c.Input((const TVm8*)"c", 1) == 1 && rx.Got(id, len) && len == 1);
	rx.Desc(0, a, 10, 0, 0); rx.Go(0);				// a buffer the device may not write
	c.Input((const TVm8*)"z", 1);
	CHECK(rx.P(a)[0] == 'c' && (c.Read(0x70, 4) & 64));
	}

struct TWire : MVmFrames { std::string last; int count = 0; void Send(const TVm8* d, int n) { last.assign((const char*)d, n); ++count; } };

static void Net()
	{
	TLn line; TWire wire; TVirtioNet c;
	TGuestMem g = { Mem, KBase, KSize };
	const TVm8 mac[6] = { 2, 'P', 'h', 7, 8, 9 };
	static TVm8 frame[1514];
	for (int i = 0; i < 1514; ++i) frame[i] = (TVm8)(i * 7);
	c.Set(g, &line); c.SetNet(&wire, mac);
	CHECK(c.Read(8, 4) == 1 && !c.Frame(frame, 60));
	c.Write(0x14, 4, 0);
	CHECK(c.Read(0x10, 4) == (1u << 3 | 1u << 5 | 1u << 16));
	for (int i = 0; i < 6; ++i) CHECK(c.Read(0x100 + i, 1) == mac[i]);
	CHECK(c.Read(0x106, 2) == 1 && c.Read(0x10A, 2) == 1500 && c.Read(0x1F0, 4) == 0);
	Start(c, 1u << 5 | 1u << 16);
	TDrv rx(c, 0, KBase, 4), tx(c, 1, KBase + 0x4000, 4);
	rx.Setup(); tx.Setup(); c.Write(0x70, 4, 15);
	const TVm64 a = KBase + 0x10000;
	TVm32 id, len;
	// from the guest: the header alone, then the frame in two parts; and header and frame in one piece
	memset(tx.P(a), 0xEE, 12); memcpy(tx.P(a + 0x100), frame, 1514);
	tx.Desc(0, a, 12, 1, 1); tx.Desc(1, a + 0x100, 1000, 1, 2); tx.Desc(2, a + 0x100 + 1000, 514, 0, 0); tx.Go(0);
	CHECK(wire.count == 1 && wire.last.size() == 1514 && !memcmp(wire.last.data(), frame, 1514) && tx.Got(id, len) && id == 0 && len == 0 && line.iOn);
	tx.Desc(3, a + 0x100 - 12, 72, 0, 0); tx.Go(3);
	CHECK(wire.count == 2 && wire.last.size() == 60 && !memcmp(wire.last.data(), frame, 60) && tx.Got(id, len) && id == 3);
	// one byte too long, only a header, a part the device may write: taken back, nothing sent
	tx.Desc(2, a + 0x100 + 1000, 515, 0, 0); tx.Go(0);
	CHECK(wire.count == 2 && tx.Got(id, len) && id == 0);
	tx.Desc(3, a, 12, 0, 0); tx.Go(3);
	CHECK(wire.count == 2 && tx.Got(id, len) && id == 3);
	tx.Desc(3, a, 72, 2, 0); tx.Go(3);
	CHECK(wire.count == 2 && tx.Got(id, len) && !(c.Read(0x70, 4) & 64));
	c.Write(0x64, 4, 1);
	// to the guest: no room, then one buffer, then one in three parts
	CHECK(!c.Frame(frame, 60) && c.Lost() == 1 && !line.iOn);
	rx.Desc(0, a, 1526, 2, 0); rx.Go(0);
	memset(rx.P(a), 0xEE, 1600);
	static const TVm8 head[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
	CHECK(c.Frame(frame, 1514) && rx.Got(id, len) && id == 0 && len == 1526 && !memcmp(rx.P(a), head, 12) && !memcmp(rx.P(a) + 12, frame, 1514) && line.iOn);
	CHECK(rx.P(a)[1526] == 0xEE);
	rx.Desc(1, a, 5, 3, 2); rx.Desc(2, a + 0x100, 10, 3, 3); rx.Desc(3, a + 0x200, 1600, 2, 0); rx.Go(1);
	CHECK(c.Frame(frame, 100) && rx.Got(id, len) && id == 1 && len == 112 && !memcmp(rx.P(a + 0x100) + 7, frame, 3) && !memcmp(rx.P(a + 0x200), frame + 3, 97));
	rx.Desc(0, a, 50, 2, 0); rx.Go(0);				// a buffer too small for the frame
	CHECK(!c.Frame(frame, 100) && (c.Read(0x70, 4) & 64) && !c.Frame(frame, 20));
	}

static void PowerKey()
	{
	TLn line; TVirtioPowerKey k;
	TGuestMem g = { Mem, KBase, KSize };
	k.Set(g, &line);
	CHECK(k.Read(8, 4) == 18 && !k.Press());
	Start(k, 0);
	auto ask = [&](int sel, int sub) { k.Write(0x100, 1, sel); k.Write(0x101, 1, sub); return (int)k.Read(0x102, 1); };
	CHECK(ask(1, 0) == 12);
	char name[13] = {};
	for (int i = 0; i < 12; ++i) name[i] = (char)k.Read(0x108 + i, 1);
	CHECK(!strcmp(name, "power button"));
	CHECK(ask(0x11, 1) == 15);						// keys: bit 116 alone
	for (int i = 0; i < 128; ++i) CHECK(k.Read(0x108 + i, 1) == (i == 14 ? 0x10u : 0u));
	CHECK(ask(0x11, 2) == 0 && ask(0x10, 0) == 0 && ask(2, 0) == 0 && ask(3, 0) == 0 && ask(0, 0) == 0);
	CHECK(k.Read(0x188, 4) == 0 && k.Read(0x1FC, 8) == 0);
	TDrv ev(k, 0, KBase, 8), st(k, 1, KBase + 0x4000, 8);
	ev.Setup(); st.Setup(); k.Write(0x70, 4, 15);
	const TVm64 a = KBase + 0x10000;
	memset(ev.P(a), 0xEE, 64);
	for (int i = 0; i < 8; ++i) { ev.Desc(i, a + 8 * i, 8, 2, 0); ev.Offer(i); }
	CHECK(k.Press() && line.iOn);
	static const TVm8 KWant[32] = { 1, 0, 116, 0, 1, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0,  1, 0, 116, 0, 0, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0 };
	TVm32 id, len;
	for (TVm32 i = 0; i < 4; ++i) CHECK(ev.Got(id, len) && id == i && len == 8);
	CHECK(!ev.Got(id, len) && !memcmp(ev.P(a), KWant, 32) && ev.P(a)[32] == 0xEE);
	st.Desc(0, a, 8, 0, 0); st.Go(0);
	CHECK(st.Got(id, len) && len == 0);
	CHECK(k.Press() && !k.Press());					// eight buffers: two presses
	ev.Desc(0, a, 4, 2, 0); ev.Go(0);				// too small for an event
	CHECK(!k.Press() && (k.Read(0x70, 4) & 64));
	}

static void Uart()
	{
	TLn line; TSink out; TPl011 u;
	u.Set(&out, &line);
	CHECK((u.Read(0xFE0, 4) | u.Read(0xFE4, 4) << 8 | u.Read(0xFE8, 4) << 16 | u.Read(0xFEC, 4) << 24) == 0x00341011);
	CHECK((u.Read(0xFF0, 4) | u.Read(0xFF4, 4) << 8 | u.Read(0xFF8, 4) << 16 | u.Read(0xFFC, 4) << 24) == 0xB105F00D);
	u.Write(0, 4, 'H'); u.Write(0, 4, 'i'); CHECK(out.s == "Hi" && !line.iOn);
	u.Write(0x38, 4, 1 << 5); CHECK(line.iOn && u.Read(0x40, 4) == 1 << 5);
	u.Write(0x44, 4, 1 << 5); CHECK(!line.iOn);
	u.Write(0x38, 4, (1 << 4) | (1 << 6));
	CHECK((u.Read(0x18, 4) & (1 << 4)) && u.Input((const TVm8*)"ab", 2) == 2 && line.iOn && !(u.Read(0x18, 4) & (1 << 4)));
	u.Write(0x44, 4, 0x7FF); CHECK(line.iOn);			// a level: the characters are still there
	CHECK(u.Read(0, 4) == 'a' && line.iOn && u.Read(0, 4) == 'b' && !line.iOn && u.Read(0, 4) == 0);
	TVm8 many[400]; memset(many, 'q', 400); CHECK(u.Input(many, 400) == 255);
	}

struct TClk : public MVmClock { TVm32 t; TVm32 Seconds() { return t; } };
static void Rtc()
	{
	TClk c; TPl031 r;
	c.t = 1798243200; r.Set(&c);
	CHECK((r.Read(0xFE0, 4) | r.Read(0xFE4, 4) << 8 | r.Read(0xFE8, 4) << 16 | r.Read(0xFEC, 4) << 24) == 0x00041031);
	CHECK(r.Read(0, 4) == 1798243200 && r.Read(0xC, 4) == 1);
	r.Write(8, 4, 1000); CHECK(r.Read(0, 4) == 1000);
	c.t += 5; CHECK(r.Read(0, 4) == 1005);
	}

static void Boot(const char* aDtb)
	{
	TVm8 h[64]; memset(h, 0, 64);
	TVm64 off, mem;
	CHECK(ArmImageCheck(h, 1000, off, mem) == EArmImageBad);
	h[0] = 0x1F; h[1] = 0x8B; CHECK(ArmImageCheck(h, 1000, off, mem) == EArmImageCompressed);
	memcpy(h, "MZ\0\0zimg", 8); CHECK(ArmImageCheck(h, 1000, off, mem) == EArmImageCompressed);
	memset(h, 0, 64); memcpy(h + 56, "ARM\x64", 4); TVm64 v = 0x2000000; memcpy(h + 16, &v, 8); v = 0xA; memcpy(h + 24, &v, 8);
	CHECK(ArmImageCheck(h, 0x1F00000, off, mem) == EArmImageOk && off == 0 && mem == 0x2000000);
	CHECK(ArmImageCheck(h, 0x2F00000, off, mem) == EArmImageBad);
	TArmLayout l;
	CHECK(ArmPlace(128 << 20, 0, 0x2000000, 0x900001, l) && l.iKernel == KVmRamBase && !(l.iInitrd & 0xFFF)
		&& l.iInitrd >= KVmRamBase + 0x2000000 && l.iInitrd + 0x900001 <= l.iDtb && l.iDtb + 0x200000 == KVmRamBase + (128 << 20));
	CHECK(!ArmPlace(34 << 20, 0, 0x2000001, 0, l) && ArmPlace(34 << 20, 0, 0x2000000, 0, l) && !ArmPlace(34 << 20, 0, 0x2000000, 1, l));
	CHECK(!ArmPlace(128 << 20, 0, 0x2000000, ~0ull, l));
	TArmBoot b; memset(&b, 0, sizeof(b));
	b.iRamSize = 256 << 20; b.iCpus = 2; b.iVirtio = 3; b.iInitrd = 0x4E000000; b.iInitrdSize = 0x900001; b.iCmdLine = "console=ttyAMA0";
	static TVm8 t[0x10000];
	const int n = ArmDeviceTree(t, sizeof(t), b);
	CHECK(n > 1000 && n < 4096 && t[0] == 0xD0 && t[3] == 0xED && (t[6] << 8 | t[7]) == n);
	static TVm8 small[600]; memset(small, 0xCC, sizeof(small));
	CHECK(ArmDeviceTree(small, 500, b) == -1 && small[500] == 0xCC);
	FILE* f = fopen(aDtb, "wb"); if (f) { fwrite(t, 1, n, f); fclose(f); }
	}

// random register writes and random queue contents: no crash, no byte outside the guest's memory
static void Compressed()
	{
	TVm8 h[64];
	TVm64 at = 0, len = 0, a, b;
	memset(h, 0, sizeof(h));
	h[0] = 0x1F; h[1] = 0x8B; h[2] = 8;
	CHECK(ArmImageCheck(h, 1000, a, b) == EArmImageCompressed);
	CHECK(ArmImageStream(h, 1000, at, len) && at == 0 && len == 1000);
	CHECK(!ArmImageStream(h, 17, at, len));
	memset(h, 0, sizeof(h));
	memcpy(h, "MZ\0\0zimg", 8);
	*(TVm32*)(h + 8) = 0xC860; *(TVm32*)(h + 12) = 5000;
	memcpy(h + 24, "gzip", 4);
	CHECK(ArmImageCheck(h, 0xC860 + 5000, a, b) == EArmImageCompressed);
	CHECK(ArmImageStream(h, 0xC860 + 5000, at, len) && at == 0xC860 && len == 5000);
	CHECK(!ArmImageStream(h, 0xC860 + 4999, at, len));		// cut off
	*(TVm32*)(h + 12) = 0xFFFFFFFF;
	CHECK(!ArmImageStream(h, 0xC860 + 5000, at, len));
	*(TVm32*)(h + 8) = 0xFFFFFFFF; *(TVm32*)(h + 12) = 5000;
	CHECK(!ArmImageStream(h, 0xC860 + 5000, at, len));
	*(TVm32*)(h + 8) = 0xC860;
	memcpy(h + 24, "zstd", 4);
	CHECK(!ArmImageStream(h, 0xC860 + 5000, at, len));
	}

static void Fuzz()
	{
	TRam disk; TLn line; TSink out;
	TGuestMem g = { Mem, KBase, KSize };
	srand(1);
	for (int round = 0; round < 3000; ++round)
		{
		TVirtioBlk b; TVirtioConsole c; TVirtioNet w; TWire wire;
		w.Set(g, &line); w.SetNet(&wire, (const TVm8*)"\2Ph123"); b.Set(g, &line); b.SetDisk(&disk, sizeof(disk.d), false); c.Set(g, &line); c.SetOut(&out);
		const int kind = round % 3;
		TVirtioMmio& d = kind == 1 ? (TVirtioMmio&)b : kind == 2 ? (TVirtioMmio&)w : (TVirtioMmio&)c;
		for (int i = 0; i < 0x3000; ++i) Mem[i] = (TVm8)(rand() >> 7);
		Start(d, 0);
		TDrv q(d, kind == 1 ? 0 : rand() & 1, KBase, 1 << (rand() % 8));
		q.Setup();
		for (int i = 0; i < q.num; ++i) q.Desc(i, KBase + (rand() % (KSize + 0x1000)) - 0x800, rand() % 3000, rand() % 5, rand() % (q.num + 1));
		d.Write(0x70, 4, 15);
		for (int i = 0; i < 20; ++i)
			{
			if (rand() & 1) q.Go(rand() % (q.num + 1)); else d.Write((rand() % 0x40) * 4, 4, rand());
			if (!(rand() % 4)) { c.Input((const TVm8*)"0123456789", 10); w.Frame(disk.d, 14 + rand() % 1501); }
			}
		out.s.clear();
		}
	for (int i = 0; i < 64; ++i) CHECK(Mem[KSize + i] == 0xA5);
	}

int main(int, char** argv)
	{
	memset(Mem + KSize, 0xA5, 64);
	Block(); Console(); Net(); PowerKey(); Uart(); Rtc(); Boot(argv[1]); Compressed(); Fuzz();
	printf("VMM TEST %s: %d checks, %d failures\n", Fails ? "FAIL" : "PASS", Checks, Fails);
	return Fails != 0;
	}

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// pc_test.cpp -- host test of the x86-64 guest's machine (pcboot.h): the serial port, the clock, switching off, the ACPI tables, the check of a
// kernel file and the first megabyte. The tables are written to files for iasl. Run: run.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>
#include <vector>
#include "../pcboot.h"

static int Checks, Fails;
#define CHECK(x) do { ++Checks; if (!(x)) { ++Fails; printf("line %d: %s\n", __LINE__, #x); } } while (0)

struct TLn : MVmLine { bool iOn = false; int iRises = 0; void Line(bool a) { if (a && !iOn) ++iRises; iOn = a; } };
struct TSink : MVmOut { std::string s; void Out(const TVm8* d, int n) { s.append((const char*)d, n); } };
struct TClk : MVmClock { TVm32 t = 0; TVm32 Seconds() { return t; } };

static void Uart()
	{
	TLn l; TSink o; T16550 u;
	u.Set(&o, &l);
	u.Write(3, 1, 0x80); u.Write(0, 1, 12); u.Write(1, 1, 3); CHECK(u.Read(0, 1) == 12 && u.Read(1, 1) == 3);
	u.Write(3, 1, 3); CHECK(u.Read(1, 1) == 0 && o.s.empty());
	u.Write(0, 1, 'a'); CHECK(o.s == "a" && !l.iOn && (u.Read(5, 1) & 0x60) == 0x60);
	u.Write(1, 1, 2); CHECK(l.iOn && (u.Read(2, 1) & 15) == 2 && !l.iOn && (u.Read(2, 1) & 15) == 1);		// reading the cause answers it
	u.Write(0, 1, 'b'); CHECK(l.iOn); u.Write(1, 1, 0); CHECK(!l.iOn);
	u.Write(1, 1, 1);
	CHECK(u.Input((const TVm8*)"xyz", 3) == 3 && l.iOn && (u.Read(2, 1) & 15) == 4 && (u.Read(5, 1) & 1));
	CHECK(u.Read(0, 1) == 'x' && u.Read(0, 1) == 'y' && l.iOn && u.Read(0, 1) == 'z' && !l.iOn && !(u.Read(5, 1) & 1) && u.Read(0, 1) == 0);
	std::string big(1000, 'q');
	const int n = u.Input((const TVm8*)big.data(), 1000); CHECK(n == 255);
	u.Write(2, 1, 3); CHECK(!l.iOn && !(u.Read(5, 1) & 1) && (u.Read(2, 1) & 0xC0) == 0xC0);
	u.Write(4, 1, 0x1F); CHECK(u.Read(6, 1) == 0xF0); u.Write(4, 1, 0x1A); CHECK(u.Read(6, 1) == 0x90);		// loop back, as drivers look for the port
	u.Write(0, 1, 'L'); CHECK(o.s == "ab" && u.Read(0, 1) == 'L');
	u.Write(7, 1, 0x5A); CHECK(u.Read(7, 1) == 0x5A);
	}

static int Get(TPcPorts& aP, int aReg) { aP.Write(KPcClock, 1, aReg); const int v = (int)aP.Read(KPcClock + 1, 1); return (v >> 4) * 10 + (v & 15); }

static void Ports()
	{
	TPcPorts p; TClk c; TSink o; TLn l;
	p.Set(&c); p.Uart().Set(&o, &l);
	srand(5);
	for (int i = 0; i < 20000; ++i)
		{
		c.t = (TVm32)rand() * 2u + (TVm32)(i & 1);
		if (i == 0) c.t = 951782400;		// 2000-02-29
		if (i == 1) c.t = 4107542400u;		// 2100-03-01, no leap year
		const time_t t = (time_t)c.t;
		struct tm g;
		gmtime_r(&t, &g);
		const bool ok = Get(p, 0) == g.tm_sec && Get(p, 2) == g.tm_min && Get(p, 4) == g.tm_hour && Get(p, 7) == g.tm_mday && Get(p, 8) == g.tm_mon + 1
			&& Get(p, 9) == g.tm_year % 100 && Get(p, 0x32) == 19 + g.tm_year / 100 && Get(p, 6) == g.tm_wday + 1;
		if (!ok || i < 2) CHECK(ok);
		}
	p.Write(KPcUart, 1, 'h'); CHECK(o.s == "h" && (p.Read(KPcUart + 5, 1) & 0x60) == 0x60);
	CHECK(p.Read(0x1234, 1) == 0xFF && p.Read(0x1234, 2) == 0xFFFF && p.Read(0xCF8, 4) == 0xFFFFFFFF);
	CHECK(p.Write(KPcSleep, 1, 5 << 2) == TPcPorts::ENothing && p.Write(KPcSleep, 1, 5 << 2 | 0x20) == TPcPorts::EOff);
	CHECK(p.Write(KPcReset, 1, 2) == TPcPorts::ENothing && p.Write(KPcReset, 1, 6) == TPcPorts::EReset && p.Write(KPcKeyboard, 1, 0xFE) == TPcPorts::EReset);
	}

static TVm32 R32(const TVm8* p) { TVm32 v; memcpy(&v, p, 4); return v; }
static TVm64 R64(const TVm8* p) { TVm64 v; memcpy(&v, p, 8); return v; }
static bool Sum(const TVm8* p, TVm32 n) { TVm8 s = 0; while (n--) s = (TVm8)(s + *p++); return !s; }

static void Acpi(const char* aDir)
	{
	std::vector<TVm8> b(KPcAcpiSize);
	for (int cpus = 1; cpus <= 8; ++cpus)
		for (int devices = 0; devices <= 16; ++devices)
			{
			const int n = PcAcpi(&b[0], KPcAcpiSize, KPcAcpi, cpus, devices);
			CHECK(n > 0 && n < KPcAcpiSize);
			if (n <= 0) return;
			CHECK(!memcmp(&b[0], "RSD PTR ", 8) && Sum(&b[0], 20) && Sum(&b[0], 36));
			const TVm8* x = &b[(size_t)(R64(&b[24]) - KPcAcpi)];
			CHECK(!memcmp(x, "XSDT", 4) && R32(x + 4) == 52 && Sum(x, 52));
			const TVm8* f = &b[(size_t)(R64(x + 36) - KPcAcpi)]; const TVm8* m = &b[(size_t)(R64(x + 44) - KPcAcpi)];
			CHECK(!memcmp(f, "FACP", 4) && Sum(f, R32(f + 4)) && R32(f + 4) == 276 && !memcmp(m, "APIC", 4) && Sum(m, R32(m + 4)) && R32(m + 4) == 44u + 8 * cpus + 12 + 6);
			const TVm8* d = &b[(size_t)(R64(f + 140) - KPcAcpi)];
			CHECK(!memcmp(d, "DSDT", 4) && Sum(d, R32(d + 4)) && R32(f + 40) == (TVm32)R64(f + 140) && !(((d - &b[0]) | (f - &b[0]) | (m - &b[0]) | (x - &b[0])) & 15));
			if (cpus == 4 && devices == 12)
				{
				const struct { const char* iName; const TVm8* iAt; } t[] = { { "dsdt", d }, { "facp", f }, { "apic", m }, { "xsdt", x } };
				for (const auto& i : t)
					{
					FILE* o = fopen((std::string(aDir) + "/" + i.iName + ".aml").c_str(), "wb");
					CHECK(o != NULL);
					if (o) { fwrite(i.iAt, 1, R32(i.iAt + 4), o); fclose(o); }
					}
				}
			}
	CHECK(PcAcpi(&b[0], 200, KPcAcpi, 4, 12) == -1);
	}

static void Image()
	{
	std::vector<TVm8> h(KPcHeadSize);
	auto w = [&](int a, TVm64 v, int n) { memcpy(&h[a], &v, n); };
	TPcImage i;
	CHECK(!PcImageCheck(&h[0], 0x800000, i));
	h[0x1F1] = 39; w(0x202, 0x53726448, 4); w(0x206, 0x20F, 2); w(0x236, 0x7F, 2); w(0x258, 0x1000000, 8); w(0x260, 0x3000000, 4); w(0x22C, 0x7FFFFFFF, 4); w(0x238, 2047, 4); h[0x201] = 0x6A;
	CHECK(PcImageCheck(&h[0], 0x800000, i) && i.iSetup == 20480 && i.iLoad == 0x1000000 && i.iMemSize == 0x3000000);
	CHECK(PcInitrdAt(256u << 20, i, 1000000) == ((256u << 20) - 1000000) / 4096 * 4096 && !PcInitrdAt(64u << 20, i, 1000000) && !PcInitrdAt(32u << 20, i, 0) && !PcInitrdAt(256u << 20, i, ~0ull));
	CHECK(PcInitrdAt(4095ull << 20, i, 4096) == 0x7FFFF000);
	CHECK(!PcImageCheck(&h[0], 0xF000, i) && !PcImageCheck(&h[0], 0x10000 - 1, i));
	h[0x1F1] = 200; CHECK(!PcImageCheck(&h[0], 0x11000, i)); h[0x1F1] = 0; CHECK(PcImageCheck(&h[0], 0x800000, i) && i.iSetup == 2560); h[0x1F1] = 39;
	w(0x258, 0x1000, 8); CHECK(!PcImageCheck(&h[0], 0x800000, i)); w(0x258, ~0xFFFull, 8); CHECK(!PcImageCheck(&h[0], 0x800000, i)); w(0x258, 0x1000000, 8);
	w(0x236, 0, 2); CHECK(!PcImageCheck(&h[0], 0x800000, i)); w(0x236, 1, 2);

	static TVm8 ram[1 << 20];
	TPcBoot b;
	b.iRamSize = 256u << 20; b.iCpus = 2; b.iVirtio = 3; b.iInitrd = 0xFF00000; b.iInitrdSize = 12345; b.iCmdLine = "console=ttyS0";
	for (int k = 0; k < 32; ++k) b.iSeed[k] = (TVm8)(k + 1);
	CHECK(PcPrepare(ram, &h[0], b));
	const TVm8* z = ram + KPcZeroPage;
	CHECK(!strcmp((const char*)ram + R32(z + 0x228), "console=ttyS0") && R32(z + 0x218) == 0xFF00000 && R32(z + 0x21C) == 12345 && R64(z + 0x70) == KPcAcpi && z[0x1E8] == 4 && R32(z + 0x202) == 0x53726448);
	const TVm8* s = ram + R64(z + 0x250);
	CHECK(R64(s) == 0 && R32(s + 8) == 9 && R32(s + 12) == 32 && s[16] == 1 && s[47] == 32);
	TVm64 at = 0;
	for (int k = 0; k < 4; ++k)
		{
		const TVm8* e = z + 0x2D0 + 20 * k;
		CHECK(R64(e) >= at); at = R64(e) + R64(e + 8);
		}
	CHECK(at == b.iRamSize);
	for (TVm64 a = 0; a < 4ull << 30; a += 0x1234567)		// the page tables, walked
		{
		TVm64 e = KPcTables;
		for (int k = 39; k > 21; k -= 9) { e = R64(ram + (e & ~0xFFFull) + 8 * (a >> k & 511)); if (!(e & 1)) { CHECK(e & 1); break; } }
		e = R64(ram + (e & ~0xFFFull) + 8 * (a >> 21 & 511));
		if ((e & 0x83) != 0x83 || (e & ~0x1FFFFFull) != (a & ~0x1FFFFFull)) CHECK(!"mapped one to one");
		}
	std::string longer(KPcCmdLineMax, 'c');
	b.iCmdLine = longer.c_str(); CHECK(!PcPrepare(ram, &h[0], b));
	b.iCmdLine = longer.c_str() + 1; CHECK(PcPrepare(ram, &h[0], b));
	}

int main(int, char** argv)
	{
	Uart(); Ports(); Acpi(argv[1]); Image();
	printf("PC TEST %s: %d checks, %d failures\n", Fails ? "FAIL" : "PASS", Checks, Fails);
	return Fails != 0;
	}

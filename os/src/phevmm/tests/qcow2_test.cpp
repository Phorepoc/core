// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// qcow2_test.cpp -- host test of ../qcow2.h, together with run.sh and qemu-img:
//   qcow2_test create FILE BYTES          a new empty disk
//   qcow2_test grow FILE BYTES            a larger disk
//   qcow2_test check FILE RAW             the disk reads as the raw file does
//   qcow2_test write FILE RAW SEED COUNT  COUNT random writes to both, reads between them, sometimes a flush and a new start
//   qcow2_test cut FILE RAW SEED          writes, flush (the raw file is brought to this state), more writes without one: the disk as it is then
//                                         must still be sound and hold what was flushed
//   qcow2_test fuzz FILE SEED COUNT       damaged copies of the start of the file: no crash, no access outside (the sanitizers watch)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <zlib.h>
#include "../qcow2.h"

struct TFile : MVmDisk
	{
	std::vector<TVm8> d;
	int iWrites = 0;
	bool Load(const char* n) { FILE* f = fopen(n, "rb"); if (!f) return false; fseek(f, 0, SEEK_END); d.resize(ftell(f)); rewind(f); const bool ok = fread(d.data(), 1, d.size(), f) == d.size(); fclose(f); return ok; }
	bool Save(const char* n) { FILE* f = fopen(n, "wb"); if (!f) return false; const bool ok = fwrite(d.data(), 1, d.size(), f) == d.size(); return !fclose(f) && ok; }
	bool Read(TVm64 p, TVm8* t, TVm32 n) { if (p > d.size() || n > d.size() - p) return false; memcpy(t, d.data() + p, n); return true; }
	bool Write(TVm64 p, const TVm8* f, TVm32 n) { if (p + n > 1ull << 31) return false; ++iWrites; if (p + n > d.size()) d.resize(p + n); memcpy(d.data() + p, f, n); return true; }
	bool Flush() { return true; }
	};

static bool Inflate(const TVm8* aIn, int aInLen, TVm8* aOut, int aOutLen)
	{
	z_stream z;
	memset(&z, 0, sizeof(z));
	if (inflateInit2(&z, -15) != Z_OK) return false;
	z.next_in = (Bytef*)aIn; z.avail_in = aInLen; z.next_out = aOut; z.avail_out = aOutLen;
	inflate(&z, Z_FINISH);
	const bool ok = z.avail_out == 0;
	inflateEnd(&z);
	return ok;
	}

static int Fail(const char* aWhat, unsigned long long aAt = 0) { printf("qcow2: %s at %llu\n", aWhat, aAt); return 1; }

static int Compare(TQcow2& q, const TFile& raw)
	{
	if (q.Size() != raw.d.size()) return Fail("size", q.Size());
	std::vector<TVm8> b(300000);
	for (TVm64 at = 0; at < q.Size(); at += b.size())
		{
		const TVm32 n = q.Size() - at < b.size() ? (TVm32)(q.Size() - at) : (TVm32)b.size();
		if (!q.Read(at, b.data(), n)) return Fail("read", at);
		if (memcmp(b.data(), raw.d.data() + at, n)) return Fail("content", at);
		}
	return 0;
	}

static TVm64 Random(unsigned long long& s) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }

static bool Change(TQcow2& q, TFile* raw, unsigned long long& s)
	{
	const TVm64 size = q.Size(), kind = Random(s) % 10;
	TVm32 n = kind < 6 ? 4096 : kind < 9 ? 512 * (1 + Random(s) % 300) : 512 * (1 + Random(s) % 2000);
	TVm64 at = (Random(s) % 4 ? Random(s) % size : Random(s) % (size / 16 + 1)) & ~511ull;
	if (n > size - at) n = (TVm32)(size - at);
	std::vector<TVm8> b(n);
	const TVm64 v = Random(s);
	for (TVm32 i = 0; i < n; ++i) b[i] = (TVm8)(v >> (i % 8 * 8)) + (TVm8)(i >> 9);
	if (!q.Write(at, b.data(), n)) return false;
	if (raw) memcpy(raw->d.data() + at, b.data(), n);
	return true;
	}

int main(int argc, char** argv)
	{
	if (argc < 4) return Fail("arguments");
	const std::string what = argv[1];
	TFile f, raw;
	if (what == "create")
		{
		if (!TQcow2::Create(f, strtoull(argv[3], 0, 0)) || !f.Save(argv[2])) return Fail("create");
		return 0;
		}
	if (!f.Load(argv[2])) return Fail("file");
	if (what == "fuzz")
		{
		unsigned long long s = strtoull(argv[3], 0, 0) * 2654435761u + 1;
		int opened = 0;
		const TFile good = f;
		for (int i = 0; i < atoi(argv[4]); ++i)
			{
			f.d = good.d;
			// the header's bytes, or an 8 byte word of a table (they start with a byte 0 or the marks)
			for (int k = 1 + (int)(Random(s) % 4); k; --k)
				{
				if (Random(s) % 2) f.d[Random(s) % 112] = (TVm8)Random(s);
				else { const size_t at = (Random(s) % f.d.size()) & ~(size_t)7; const TVm64 v = Random(s) >> (Random(s) % 64); memcpy(&f.d[at], &v, 8 <= f.d.size() - at ? 8 : 0); }
				}
			if (Random(s) % 8 == 0) f.d.resize(Random(s) % f.d.size());
			TQcow2 q;
			if (q.Open(f, f.d.size(), false, Inflate) != TQcow2::EOk) continue;
			++opened;
			std::vector<TVm8> b(200000);
			for (int k = 0; k < 6 && q.Size() > b.size(); ++k) { q.Read(Random(s) % (q.Size() - b.size()), b.data(), (TVm32)b.size()); if (q.Size() < 1u << 30) Change(q, 0, s); }
			q.Flush();
			}
		printf("qcow2: %s damaged files, %d opened\n", argv[4], opened);
		return 0;
		}
	if (what == "grow")
		{
		TQcow2 q;
		if (int r = q.Open(f, f.d.size(), false, Inflate)) return Fail("open", r);
		const TVm64 had = q.Size(), size = strtoull(argv[3], 0, 0);
		if (!q.Grow(size)) return Fail("grow", size);
		return q.Size() == (size > had ? size : had) && q.Flush() && f.Save(argv[2]) ? 0 : Fail("size", q.Size());
		}
	if (!raw.Load(argv[3])) return Fail("raw");
	TQcow2* q = new TQcow2;
	if (int r = q->Open(f, f.d.size(), false, Inflate)) return Fail("open", r);
	if (what == "check") { const int r = Compare(*q, raw); delete q; return r; }
	unsigned long long s = strtoull(argv[4], 0, 0) * 2654435761u + 1;
	if (what == "cut")
		{
		for (int i = 0; i < 200; ++i) if (!Change(*q, &raw, s)) return Fail("write", i);
		if (!q->Flush()) return Fail("flush");
		// from here the guest writes only where it never wrote: what was flushed has to stay. Tables may be written in between
		TQcow2 probe;
		TFile before = f;
		if (probe.Open(before, before.d.size(), true, Inflate) || Compare(probe, raw)) return Fail("after the flush");
		std::vector<TVm8> zero(65536), now(65536);
		for (int i = 0; i < 3000; ++i)
			{
			const TVm64 at = (Random(s) % (q->Size() >> 16)) << 16;
			if (!q->Read(at, now.data(), 65536)) return Fail("read", at);
			if (memcmp(now.data(), zero.data(), 65536)) continue;
			now[7] = 1;
			if (!q->Write(at, now.data(), 65536)) return Fail("write", at);
			}
		if (!f.Save(argv[2]) || !raw.Save(argv[3])) return Fail("save");		// (without Flush: the power is gone)
		delete q;
		return 0;
		}
	const int count = argc > 5 ? atoi(argv[5]) : 1000;
	std::vector<TVm8> b(70000);
	for (int i = 0; i < count; ++i)
		{
		if (!Change(*q, &raw, s)) return Fail("write", i);
		const TVm64 at = Random(s) % (q->Size() - b.size());
		if (!q->Read(at, b.data(), (TVm32)b.size()) || memcmp(b.data(), raw.d.data() + at, b.size())) return Fail("read back", at);
		if (Random(s) % 40 == 0 && !q->Flush()) return Fail("flush", i);
		if (Random(s) % 400 == 0)
			{
			if (!q->Flush()) return Fail("flush", i);
			delete q; q = new TQcow2;
			if (int r = q->Open(f, f.d.size(), false, Inflate)) return Fail("open again", r);
			}
		}
	if (!q->Flush()) return Fail("flush", count);
	const int r = Compare(*q, raw);
	delete q;
	if (r) return r;
	if (!f.Save(argv[2]) || !raw.Save(argv[3])) return Fail("save");
	return 0;
	}

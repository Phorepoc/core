// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// nitz_test.cpp -- host test of pheltsy's network-time parsers (pheltsy_at.h, unmodified: the block from ParseNitzTime
// to IsDigits is cut out of the header by test/run.sh and compiled inside a stand-in class over a small descriptor shim).
// Cases: AT+QLTS=1 answers (UTC + zone + DST), +CTZE URCs (AT+CTZR=2), negative zones, and answers that must be ignored
// (empty, no time yet, a made-up year, malformed fields).
//
//   sh test/run.sh      (g++; any host)
#include <cstdio>
#include <cstring>
#include <cstdarg>

typedef int TInt;
typedef int TBool;
enum { EFalse = 0, ETrue = 1 };

class TDesC8
	{
public:
	TDesC8(const char* p, TInt n) : iP(p), iN(n) {}
	TInt Length() const { return iN; }
	char operator[](TInt i) const { return iP[i]; }
	TInt Locate(char c) const { for (TInt i = 0; i < iN; ++i) if (iP[i] == c) return i; return -1; }
	TDesC8 Mid(TInt a) const { return TDesC8(iP + a, iN - a); }
	TDesC8 Mid(TInt a, TInt n) const { return TDesC8(iP + a, n); }
	TDesC8 Left(TInt n) const { return TDesC8(iP, n); }
	const char* Ptr() const { return iP; }
protected:
	const char* iP;
	TInt iN;
	};
class TPtrC8 : public TDesC8
	{
public:
	TPtrC8(const TDesC8& d) : TDesC8(d) {}
	void Set(const TDesC8& d) { iP = d.Ptr(); iN = d.Length(); }
	};
class TLex8
	{
public:
	TLex8(const TDesC8& d) : iD(d) {}
	TInt Val(TInt& v) const
		{
		TInt i = 0, s = 1, r = 0;
		if (i < iD.Length() && (iD[i] == '-' || iD[i] == '+')) { s = iD[i] == '-' ? -1 : 1; ++i; }
		if (i >= iD.Length() || iD[i] < '0' || iD[i] > '9') return -1;
		for (; i < iD.Length() && iD[i] >= '0' && iD[i] <= '9'; ++i) r = r * 10 + (iD[i] - '0');
		v = s * r;
		return 0;
		}
private:
	TDesC8 iD;
	};
struct RDebug { static void Printf(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); } };

#include "nitz_struct.inc"			// struct TPheNitz, cut from pheltsy_at.h

struct TObs { int iCalls = 0; void PheNitz() { ++iCalls; } };
class CNitzHost
	{
public:
	TPheNitz iNitz{};
	TBool iNitzSeen = EFalse;
	TObs iObs;
#include "nitz_parsers.inc"			// ParseNitzTime .. IsDigits, cut from pheltsy_at.h
	};

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)
static TDesC8 D(const char* s) { return TDesC8(s, (TInt)strlen(s)); }

int main()
	{
	{	// AT+QLTS=1: "yyyy/mm/dd,hh:mm:ss+zz,d" -- UK summer time: +04 quarters (= +1 h incl. DST), DST 1
	CNitzHost h;
	h.ParseQlts(D("\"2026/07/14,09:30:05+04,1\""));
	CHECK(h.iNitzSeen && h.iObs.iCalls == 1);
	CHECK(h.iNitz.iYear == 2026 && h.iNitz.iMonth == 7 && h.iNitz.iDay == 14);
	CHECK(h.iNitz.iHour == 9 && h.iNitz.iMinute == 30 && h.iNitz.iSecond == 5);
	CHECK(h.iNitz.iZoneQuarters == 4 && h.iNitz.iDst == 1);
	}
	{	// negative zone (-05:00 = -20 quarters), no DST field
	CNitzHost h;
	h.ParseQlts(D("\"2026/12/09,03:00:00-20\""));
	CHECK(h.iNitzSeen && h.iNitz.iZoneQuarters == -20 && h.iNitz.iDst == 0 && h.iNitz.iHour == 3);
	}
	{	// +CTZE: "+zz",d,"yyyy/mm/dd,hh:mm:ss"
	CNitzHost h;
	h.ParseCtze(D("\"+08\",0,\"2026/12/09,01:02:03\""));
	CHECK(h.iNitzSeen && h.iObs.iCalls == 1);
	CHECK(h.iNitz.iZoneQuarters == 8 && h.iNitz.iDst == 0);
	CHECK(h.iNitz.iYear == 2026 && h.iNitz.iMonth == 12 && h.iNitz.iDay == 9 && h.iNitz.iSecond == 3);
	}
	{	// ignored: no time yet (bare/empty), the modem's invented year, malformed separators, out-of-range fields
	const char* bad[] = { "", "\"\"", "\"1980/01/06,00:00:00+00,0\"", "\"2026-12-09,01:02:03+00,0\"",
	                      "\"2026/13/09,01:02:03+00,0\"", "\"2026/12/09,24:00:00+00,0\"", "\"2026/12/0x,01:02:03+00,0\"" };
	for (const char* b : bad)
		{
		CNitzHost h;
		h.ParseQlts(D(b));
		CHECK(!h.iNitzSeen && h.iObs.iCalls == 0);
		}
	CNitzHost h;
	h.ParseCtze(D("\"+04\""));
	h.ParseCtze(D("\"+04\",1"));
	h.ParseCtze(D("\"+04\",1,\"garbage\""));
	CHECK(!h.iNitzSeen && h.iObs.iCalls == 0);
	}
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

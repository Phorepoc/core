// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// settings_test.cpp -- host test of pheltsy's call settings (pheltsy_ussd.h, and pheltsy_at.h, unmodified: struct TPheSsLine and the block from "call divert" to Num are cut
// out of the header by test/run_settings.sh): the commands for call divert, call waiting, call barring and passwords, the lines the modem answers, and
// the texts of service codes.
#include "shim.h"
#include "../pheltsy_ussd.h"

#include "ss_struct.inc"
#include "pb_struct.inc"

class CHost
	{
public:
	enum TCmdKind { ECmdPoll, ECmdPb, ECmdSs };
	TCmdKind iKind;
	struct TObs
		{
		CHost* iHost;
		int iId = 0, iErr = 1, iLines = -1, iCalls = 0;
		void PheSsDone(TInt aId, TInt aErr) { iId = aId; iErr = aErr; iLines = iHost->iSsLines.Count(); ++iCalls; }
		void PheUssdSent(TInt aErr) { iErr = aErr; }
		} iObs;
	CHost() { iObs.iHost = this; }
	void Send(const TDesC8&) {}
#include "ss_block.inc"
public:
	TPbState iPbState = EPbNone, iPbSent = EPbNone;
	TBool iPbUcs2 = 0, iPbAgain = 0;
	TInt iPbFirst = 0, iPbLast = 0, iPbNext = 0, iPbTries = 0, iPbNumberLen = 0, iPbNameLen = 0;
	RArray<TPhePbEntry> iPbEntries;
	RArray<TPheSsLine> iSsLines;
	TInt iSsId = 0, iCme = -1;
	TBuf8<202> iUssdOut;
	void In(const char* s) { SsLine(TDesC8(s, (TInt)strlen(s))); }
	void End(TInt e) { SsEnd(e); }
	TBool Identity(const TDesC8& l) { return SsIdentityLine(l); }
	TBool NetMode(const TDesC8& l) { return SsNetModeLine(l); }
	};

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::string gCmd;
static TInt Keep(TInt r, const TDesC8& c) { gCmd = r == KErrNone ? std::string(c.Ptr(), c.Length()) : "-"; CHECK(gCmd.size() <= 48); return r; }
static const char* Divert(TInt aReason, TInt aMode, const TDesC& aNumber, TInt aTime, TInt aClass)
	{ TBuf8<64> c; Keep(CHost::SsDivert(aReason, aMode, aNumber, aTime, aClass, c), c); return gCmd.c_str(); }
static const char* Waiting(TInt aMode, TInt aClass) { TBuf8<64> c; Keep(CHost::SsWaiting(aMode, aClass, c), c); return gCmd.c_str(); }
static const char* Barring(const TDesC8& aWhat, TInt aMode, const TDesC& aPw, TInt aClass)
	{ TBuf8<64> c; Keep(CHost::SsBarring(aWhat, aMode, aPw, aClass, c), c); return gCmd.c_str(); }
static const char* Password(const TDesC8& aWhat, const TDesC& aOld, const TDesC& aNew)
	{ TBuf8<64> c; Keep(CHost::SsPassword(aWhat, aOld, aNew, c), c); return gCmd.c_str(); }
#define SAME(a, b) do { const std::string x(a); if (x != b) { printf("FAIL %d: %s, not %s\n", __LINE__, x.c_str(), b); fails++; } } while (0)

int main()
	{
	// the commands
	SAME(Divert(0, CHost::ESsQuery, _L(""), 0, 0), "AT+CCFC=0,2");
	SAME(Divert(0, CHost::ESsRegister, _L("+358401112233"), -1, 1), "AT+CCFC=0,3,\"+358401112233\",145,1");
	SAME(Divert(1, CHost::ESsRegister, _L("0401112233"), 20, 1), "AT+CCFC=1,3,\"0401112233\",129,1");			// a time only without an answer
	SAME(Divert(2, CHost::ESsRegister, _L("0401112233"), 20, 1), "AT+CCFC=2,3,\"0401112233\",129,1,,,20");
	SAME(Divert(2, CHost::ESsRegister, _L("0401112233"), 12, 0), "AT+CCFC=2,3,\"0401112233\",129,,,,15");
	SAME(Divert(2, CHost::ESsRegister, _L("0401112233"), 99, 1), "AT+CCFC=2,3,\"0401112233\",129,1,,,30");
	SAME(Divert(0, CHost::ESsRegister, _L("0401112233"), 0, 0), "AT+CCFC=0,3,\"0401112233\",129");
	SAME(Divert(4, CHost::ESsErase, _L(""), 0, 0), "AT+CCFC=4,4");
	SAME(Divert(1, CHost::ESsOff, _L(""), 0, 2), "AT+CCFC=1,0,,,2");
	SAME(Divert(5, CHost::ESsRegister, _L("+12345678901234567890"), 30, 4), "AT+CCFC=5,3,\"+12345678901234567890\",145,4,,,30");
	SAME(Waiting(CHost::ESsQuery, 0), "AT+CCWA=0,2");
	SAME(Waiting(CHost::ESsOn, 1), "AT+CCWA=0,1,1");
	SAME(Waiting(CHost::ESsOff, 0), "AT+CCWA=0,0");
	{
	TBuf8<64> c;
	const char* const k[] = { "AT+CLIP?", "AT+CLIR?", "AT+COLP?" };
	for (TInt i = 0; i < CHost::ESsIdentities; ++i)
		CHECK(CHost::SsIdentity(i, c) == KErrNone && std::string(c.Ptr(), c.Length()) == k[i]);
	CHECK(CHost::SsIdentity(-1, c) == KErrArgument && CHost::SsIdentity(3, c) == KErrArgument);
	CHost w;
	{
	#define CENTRE(num, intl, sim, want) do { TBuf8<64> h; CHost::SmsCentre(num, intl, sim, h); CHECK(std::string(h.Ptr(), h.Length()) == want); } while (0)
	CENTRE(_L("+358405202000"), 1, _L("+358405202000"), "00");
	CENTRE(_L("358405202000"), 1, _L("+358405202000"), "00");
	CENTRE(_L(""), 0, _L("+358405202000"), "00");
	CENTRE(_L("+"), 0, _L(""), "00");
	CENTRE(_L("+44 7785"), 1, _L(""), "00");
	CENTRE(_L("+447785016005"), 1, _L("+358405202000"), "0791447758100650");
	CENTRE(_L("+31653131313"), 1, _L(""), "07911356131313F3");
	CENTRE(_L("31653131313"), 0, _L(""), "07811356131313F3");
	CENTRE(_L("12345678901234567890"), 1, _L(""), "0B9121436587092143658709");
	CENTRE(_L("123456789012345678901"), 1, _L(""), "00");
	}
	{
	static const char* const m[] = { "AT+QCFG=\"nwscanmode\"", "AT+QCFG=\"nwscanmode\",0,1", "AT+QCFG=\"nwscanmode\",1,1", "AT+QCFG=\"nwscanmode\",2,1", "AT+QCFG=\"nwscanmode\",3,1" };
	for (int i = -1; i <= 3; ++i)
		CHECK(CHost::SsNetMode(i, c) == KErrNone && std::string(c.Ptr(), c.Length()) == m[i + 1] && c.Length() < 48);
	CHECK(CHost::SsNetMode(4, c) == KErrArgument && CHost::SsNetMode(-2, c) == KErrArgument);
	CHost n;
	CHECK(n.NetMode(_L8("+QCFG: \"nwscanmode\",2")) && n.iSsLines.Count() == 1 && n.iSsLines[0].iStatus == 2);
	CHECK(!n.NetMode(_L8("+QCFG: \"nwscanmode\",")) && !n.NetMode(_L8("+QCFG: \"nwscanseq\",020301,1")) && !n.NetMode(_L8("+QCFG: \"usbnet\",1")) && n.iSsLines.Count() == 1);
	}
	CHECK(w.Identity(_L8("+CLIR: 0,4")) && w.iSsLines.Count() == 1 && w.iSsLines[0].iStatus == 4);
	CHECK(w.Identity(_L8("+CLIP: 1,0")) && w.iSsLines.Count() == 2 && w.iSsLines[1].iStatus == 0);
	CHECK(!w.Identity(_L8("+CLIP: \"0401112233\",129")) && !w.Identity(_L8("+CLIR: 1")) && !w.Identity(_L8("+CLIR: ")) && !w.Identity(_L8("RING")));
	CHECK(w.iSsLines.Count() == 2);
	}
	SAME(Barring(_L8("AO"), CHost::ESsQuery, _L(""), 0), "AT+CLCK=\"AO\",2");
	SAME(Barring(_L8("OX"), CHost::ESsOn, _L("0000"), 1), "AT+CLCK=\"OX\",1,\"0000\",1");
	SAME(Barring(_L8("AB"), CHost::ESsOff, _L("1234"), 0), "AT+CLCK=\"AB\",0,\"1234\"");
	SAME(Barring(_L8("SC"), CHost::ESsOn, _L("12345678"), 0), "AT+CLCK=\"SC\",1,\"12345678\"");
	SAME(Barring(_L8("SC"), CHost::ESsQuery, _L(""), 0), "AT+CLCK=\"SC\",2");
	SAME(Barring(_L8("SC"), CHost::ESsOff, _L("123456789"), 0), "-");
	SAME(Barring(_L8("AO"), CHost::ESsOff, _L("12345"), 0), "-");
	SAME(Password(_L8("SC"), _L("12345678"), _L("87654321")), "AT+CPWD=\"SC\",\"12345678\",\"87654321\"");

	// what must not reach the modem: other characters, wrong lengths, unknown reasons
	SAME(Divert(0, CHost::ESsRegister, _L(""), 0, 1), "-");
	SAME(Divert(0, CHost::ESsRegister, _L("+"), 0, 1), "-");
	SAME(Divert(0, CHost::ESsRegister, _L("04\";+CFUN=0"), 0, 1), "-");
	SAME(Divert(0, CHost::ESsRegister, _L("123456789012345678901"), 0, 1), "-");
	SAME(Divert(-1, CHost::ESsQuery, _L(""), 0, 0), "-");
	SAME(Divert(4, CHost::ESsQuery, _L(""), 0, 0), "-");
	SAME(Divert(0, 5, _L(""), 0, 0), "-");
	SAME(Waiting(CHost::ESsRegister, 1), "-");
	SAME(Barring(_L8("AO"), CHost::ESsOn, _L("12\"4"), 1), "-");
	SAME(Barring(_L8("AO"), CHost::ESsOn, _L("123"), 1), "-");
	SAME(Barring(_L8("AO"), CHost::ESsErase, _L("1234"), 1), "-");
	SAME(Password(_L8("SC"), _L("123"), _L("1234")), "-");
	SAME(Password(_L8("SC"), _L("1234"), _L("123456789")), "-");

	{	// the answers
	CHost h;
	h.iSsId = 77;
	h.In("1,1,\"+358401112233\",145,,,20");
	h.In("0,2");
	h.In("1,4,\"358401112233\",145");
	h.In("1");
	h.In("0,0");
	CHECK(h.iSsLines.Count() == 5);
	CHECK(h.iSsLines[0].iStatus == 1 && h.iSsLines[0].iClass == 1 && h.iSsLines[0].iTime == 20 && std::u16string(h.iSsLines[0].iNumber.Ptr(), h.iSsLines[0].iNumber.Length()) == u"+358401112233");
	CHECK(h.iSsLines[1].iStatus == 0 && h.iSsLines[1].iClass == 2 && h.iSsLines[1].iTime == -1 && h.iSsLines[1].iNumber.Length() == 0);
	CHECK(h.iSsLines[2].iNumber[0] == '+' && h.iSsLines[2].iNumber.Length() == 13);
	CHECK(h.iSsLines[3].iStatus == 1 && h.iSsLines[3].iClass == 7);
	CHECK(h.iSsLines[4].iClass == 7);
	h.End(KErrNone);
	CHECK(h.iObs.iId == 77 && h.iObs.iErr == KErrNone && h.iObs.iLines == 5 && h.iSsId == 0 && h.iSsLines.Count() == 0);
	h.End(KErrNone);								// nothing is asked: nothing is answered
	CHECK(h.iObs.iCalls == 1);
	CHECK(gLog.find("3584") == std::string::npos);
	}
	{	// damaged lines and the notice of a waiting call
	CHost h;
	const char* bad[] = { "", ",", "\"0401112233\",129,1", "x,1" };
	for (const char* b : bad)
		h.In(b);
	CHECK(h.iSsLines.Count() == 0);
	h.In("1,1,\"1234567890123456789012345678901234567890\",145");
	CHECK(h.iSsLines.Count() == 1 && h.iSsLines[0].iNumber.Length() == 24);
	h.In("1,1,\"");
	h.In("1,,,,,,,,,");
	CHECK(h.iSsLines.Count() == 3 && h.iSsLines[2].iClass == 7);
	}
	{	// service codes: packed as the phone server packs them, and back
	TBuf8<200> o, t;
	for (int n = 0; n <= 182; ++n)
		{
		std::string s;
		for (int i = 0; i < n; ++i)
			s += (char)(0x20 + (i * 7 + n) % 95);
		TPheUssd::Pack(TDesC8(s.data(), n), o);
		CHECK(o.Length() == (n * 7 + 7) / 8 && o.Length() <= TPheUssd::KOctets);
		TPheUssd::Unpack(o, t);
		CHECK(std::string(t.Ptr(), t.Length()) == s);
		}
	TPheUssd::Pack(_L8("*100#"), o);
	CHECK(std::string(o.Ptr(), o.Length()) == "\xAA\x18\x0C\x36\x02");			// 23.038 6.1.2.3
	TBuf8<202> c;
	CHECK(TPheUssd::Command(_L8("*100#"), c) == KErrNone && std::string(c.Ptr(), c.Length()) == "AT+CUSD=1,\"*100#\",15");
	CHECK(TPheUssd::Command(_L8("a\"b"), c) == KErrArgument && TPheUssd::Command(_L8("a\rAT"), c) == KErrArgument && TPheUssd::Command(_L8(""), c) == KErrArgument);
	CHECK(TPheUssd::Command(TDesC8(std::string(182, 'x').data(), 182), c) == KErrNone);
	}
	{	// the network's lines
	TBuf8<160> o;
	TBuf8<200> t;
	TInt s = -1, d = -1;
	const std::string two = "+CUSD: 1,\"Credit: 5\r\n1, \"more\"\n2 end\",15";
	CHECK(TPheUssd::Parse(TDesC8(two.data(), (TInt)two.size()), s, o, d) && s == 1 && d == 15);
	TPheUssd::Unpack(o, t);
	CHECK(std::string(t.Ptr(), t.Length()) == "Credit: 5\r\n1, \"more\"\n2 end");
	CHECK(TPheUssd::Parse(_L8("+CUSD: 0,\"00410391\",72"), s, o, d) && d == 72 && o.Length() == 4 && o[1] == 0x41 && (o[2] & 0xFF) == 3);
	CHECK(TPheUssd::Parse(_L8("+CUSD: 0,\"0041039\",72"), s, o, d) && d == 15);
	CHECK(TPheUssd::Parse(_L8("+CUSD: 2"), s, o, d) && s == 2 && o.Length() == 0);
	CHECK(TPheUssd::Parse(_L8("+CUSD: 0,\""), s, o, d) && TPheUssd::Parse(_L8("+CUSD: 0,\"\",999999999999"), s, o, d) && d == 15);
	CHECK(!TPheUssd::Parse(_L8("+CUSD: 9"), s, o, d) && !TPheUssd::Parse(_L8("+CUSD: 12"), s, o, d) && !TPheUssd::Parse(_L8("+CUSD: "), s, o, d) && !TPheUssd::Parse(_L8("OK"), s, o, d));
	const std::string big = "+CUSD: 0,\"" + std::string(400, '4') + "\",72", big7 = "+CUSD: 0,\"" + std::string(400, '4') + "\",15";
	CHECK(TPheUssd::Parse(TDesC8(big.data(), (TInt)big.size()), s, o, d) && o.Length() == 160);
	CHECK(TPheUssd::Parse(TDesC8(big7.data(), (TInt)big7.size()), s, o, d) && o.Length() == 160);
	// where a line ends
	CHECK(TPheUssd::Open(_L8("+CUSD: 1,\"Credit: 5")) && TPheUssd::Open(_L8("+CUSD: 1,\"a \"b\" c")) && TPheUssd::Open(_L8("+CUSD: 1,\"a\",15 or")));
	CHECK(!TPheUssd::Open(_L8("+CUSD: 1,\"Credit\",15")) && !TPheUssd::Open(_L8("+CUSD: 2")) && !TPheUssd::Open(_L8("+CUSD: 1,\"a\"")) && !TPheUssd::Open(_L8("OK")) && !TPheUssd::Open(_L8("")));
	CHECK(TPheUssd::SevenBit(15) && TPheUssd::SevenBit(0) && TPheUssd::SevenBit(0x10) && TPheUssd::SevenBit(0x40) && !TPheUssd::SevenBit(0x48) && !TPheUssd::SevenBit(0x44) && !TPheUssd::SevenBit(0x11) && !TPheUssd::SevenBit(0xF4));
	}
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

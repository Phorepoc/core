// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// phonebook_test.cpp -- host test of pheltsy's SIM phone book (pheltsy_at.h, unmodified: struct TPhePbEntry and the block from TPbState to Num are cut out
// of the header by test/run.sh and compiled inside a stand-in class over a small descriptor shim). A simulated SIM answers the commands.
// Cases: names in UCS2 and in the GSM alphabet, numbers as digits and in UCS2, empty blocks (an error), a card without a phone book, a modem without UCS2,
// a card that changes in the middle, damaged lines.
//
//   sh test/run.sh      (g++; any host)
#include "shim.h"

#include "pb_struct.inc"			// struct TPhePbEntry, cut from pheltsy_at.h

class CHost
	{
public:
	enum TCmdKind { ECmdPoll, ECmdPb };
	TCmdKind iKind;
	std::string iSent;
	void Send(const TDesC8& c) { iSent.assign(c.Ptr(), c.Length()); }
#include "pb_block.inc"				// TPbState .. Num, cut from pheltsy_at.h
	TPbState iPbState = EPbNone, iPbSent = EPbNone;
	TBool iPbUcs2 = 0, iPbAgain = 0;
	TInt iPbFirst = 0, iPbLast = 0, iPbNext = 0, iPbTries = 0, iPbNumberLen = 0, iPbNameLen = 0;
	RArray<TPhePbEntry> iPbEntries;
	};

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct TSim
	{
	std::map<int, std::string> iUcs2, iGsm;		// the rest of the line behind "<place>,"
	std::string iRange;							// "" = no phone book
	bool iHasUcs2 = true, iIsUcs2 = false;
	int iCommands = 0;
	};

static void Line(CHost& h, const std::string& s) { h.PbLine(TDesC8(s.data(), (TInt)s.size())); }

// one command and its answer
static void Step(CHost& h, TSim& s)
	{
	h.PbSend();
	++s.iCommands;
	const std::string c = h.iSent;
	if (c == "AT+CPBS=\"SM\"")
		return h.PbDone(!s.iRange.empty());
	if (c == "AT+CPBR=?")
		{
		Line(h, s.iRange);
		return h.PbDone(ETrue);
		}
	if (c == "AT+CSCS=\"UCS2\"")
		{
		s.iIsUcs2 = s.iHasUcs2;
		return h.PbDone(s.iHasUcs2);
		}
	if (c == "AT+CSCS=\"GSM\"")
		{
		s.iIsUcs2 = false;
		return h.PbDone(ETrue);
		}
	int a = 0, b = 0, n = 0;
	CHECK(sscanf(c.c_str(), "AT+CPBR=%d,%d", &a, &b) == 2);
	for (const auto& e : s.iIsUcs2 ? s.iUcs2 : s.iGsm)
		if (e.first >= a && e.first <= b)
			{
			Line(h, std::to_string(e.first) + "," + e.second);
			++n;
			}
	h.PbDone(n > 0);								// (nothing there: +CME ERROR: 22)
	}
static void All(CHost& h, TSim& s)
	{
	h.iPbState = CHost::EPbSelect;
	for (int i = 0; i < 200 && h.PbBusy(); ++i)
		Step(h, s);
	CHECK(!h.PbBusy());
	CHECK(!s.iIsUcs2);								// the usual character set is back
	}
static bool Is(const TDesC& d, const std::u16string& s) { return std::u16string(d.Ptr(), d.Length()) == s; }

int main()
	{
	{	// names in UCS2 (Greek; an empty rest of 0xFFFF), numbers as digits and in UCS2, an international number without its "+"
	CHost h;
	TSim s;
	s.iRange = "(1-250),40,18";
	s.iUcs2[1] = "\"+358401112233\",145,\"0041006E006E0061\"";
	s.iUcs2[2] = "\"0401234567\",129,\"039103BD03BD03B1FFFFFFFF\"";
	s.iUcs2[45] = "\"002B0033\",145,\"0042\"";
	s.iUcs2[250] = "\"3021012345\",145,\"\"";
	All(h, s);
	CHECK(h.iPbState == CHost::EPbDone && h.iPbLast == 250 && h.iPbNumberLen == 40 && h.iPbNameLen == 18);
	CHECK(h.iPbEntries.Count() == 4);
	CHECK(h.iPbEntries[0].iPlace == 1 && Is(h.iPbEntries[0].iNumber, u"+358401112233") && Is(h.iPbEntries[0].iName, u"Anna"));
	CHECK(Is(h.iPbEntries[1].iNumber, u"0401234567") && Is(h.iPbEntries[1].iName, u"\u0391\u03BD\u03BD\u03B1"));
	CHECK(h.iPbEntries[2].iPlace == 45 && Is(h.iPbEntries[2].iNumber, u"+3"));
	CHECK(h.iPbEntries[3].iPlace == 250 && Is(h.iPbEntries[3].iNumber, u"+3021012345") && h.iPbEntries[3].iName.Length() == 0);
	CHECK(s.iCommands == 2 + 13 * 3);
	CHECK(gLog.find("4 of 250") != std::string::npos && gLog.find("Anna") == std::string::npos && gLog.find("0401") == std::string::npos);
	}
	{	// twelve digits that could be read as UCS2 stay digits
	CHost h;
	TSim s;
	s.iRange = "(1-10),40,18";
	s.iUcs2[1] = "\"003023101234\",129,\"0041\"";
	All(h, s);
	CHECK(h.iPbEntries.Count() == 1 && Is(h.iPbEntries[0].iNumber, u"003023101234"));
	}
	{	// a modem without UCS2: commas and quotes inside a name
	CHost h;
	TSim s;
	s.iHasUcs2 = false;
	s.iRange = "(1-10),40,18";
	s.iGsm[3] = "\"112\",129,\"Smith, \"Jo\"\"";
	All(h, s);
	CHECK(h.iPbEntries.Count() == 1 && Is(h.iPbEntries[0].iName, u"Smith, \"Jo\""));
	}
	{	// an empty phone book; none at all; a range that says nothing
	CHost h1, h2, h3;
	TSim s1, s2, s3;
	s1.iRange = "(1-100),40,18";
	s3.iRange = "()";
	All(h1, s1);
	All(h2, s2);
	All(h3, s3);
	CHECK(h1.iPbState == CHost::EPbDone && h1.iPbEntries.Count() == 0);
	CHECK(h2.iPbState == CHost::EPbFailed && h3.iPbState == CHost::EPbFailed);
	}
	{	// the card changes while a block is on its way (what SetSim does): the old answer is ignored, the character set goes back, nothing is kept
	CHost h;
	TSim s;
	s.iRange = "(1-100),40,18";
	s.iUcs2[1] = "\"1\",129,\"0041\"";
	h.iPbState = CHost::EPbSelect;
	while (h.iPbState != CHost::EPbEntries)
		Step(h, s);
	h.PbSend();
	h.iPbAgain = ETrue;
	h.iPbState = CHost::EPbBack;
	Line(h, "1,\"1\",129,\"0041\"");
	h.PbDone(ETrue);
	CHECK(h.iPbState == CHost::EPbBack);
	Step(h, s);
	CHECK(h.iSent == "AT+CSCS=\"GSM\"" && h.iPbState == CHost::EPbNone && h.iPbEntries.Count() == 0 && !h.iPbAgain && !s.iIsUcs2);
	}
	{	// damaged lines: no entry, and nothing that would stop the telephony server
	CHost h;
	h.iPbState = CHost::EPbEntries;
	h.iPbUcs2 = ETrue;
	const char* bad[] = { "", "(", "(1-", ")(", "(-)", "1", "1,", "1,\"", "1,\"\"", "1,\"\"\"\"", "1,\"\"\"", "1,\"5\",129", "1,\"5\",129,\"", ",\"5\",129,\"0041\"", "x,\"5\"\"\"" };
	for (const char* b : bad)
		Line(h, b);
	CHECK(h.iPbEntries.Count() == 0);
	Line(h, "7,\"5\"\"0041\"");						// no type
	CHECK(h.iPbEntries.Count() == 1 && h.iPbEntries[0].iPlace == 7 && Is(h.iPbEntries[0].iNumber, u"5"));
	Line(h, "8,\"" + std::string(80, '1') + "\",145,\"" + std::string(400, '0') + "\"");	// longer than a record can be
	CHECK(h.iPbEntries.Count() == 2 && h.iPbEntries[1].iNumber.Length() == 44 && h.iPbEntries[1].iName.Length() == 44);
	}
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

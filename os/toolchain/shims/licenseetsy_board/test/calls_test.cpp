// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// calls_test.cpp -- host test of the table of calls (../pheltsy_calls.h): the lists a modem gives, call by call, against the simulated modem, and lists
// written out by hand (data connections, reused numbers, damaged lines). At the end 200,000 random steps: the table must always say what the modem says.
//
//   g++ -std=c++11 -Wall calls_test.cpp && ./a.out      (any host)
#include "shim.h"
#include "../pheltsy_calls.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); if (++fails > 20) exit(1); } } while (0)

struct TLog : public MPheCallsObserver
	{
	std::string iLog;
	std::map<int, int> iState;						// what the telephony server would know
	void Add(const char* f, int a, int b, int c) { char t[64]; snprintf(t, sizeof t, f, a, b, c); iLog += t; }
	void PheCallNew(const TPheCall& c) { CHECK(!iState.count(c.iId)); iState[c.iId] = c.iState; Add("new%d:%d ", c.iId, c.iState, 0); }
	void PheCallChanged(const TPheCall& c, TInt aOld) { CHECK(iState.count(c.iId) && iState[c.iId] == aOld); iState[c.iId] = c.iState; Add("%d:%d>%d", c.iId, aOld, c.iState); iLog += c.iMpty ? "m " : " "; }
	void PheCallGone(const TPheCall& c) { CHECK(iState.count(c.iId)); iState.erase(c.iId); Add("gone%d ", c.iId, 0, 0); }
	std::string Take() { std::string s; s.swap(iLog); return s; }
	};
#define SAME(a, b) do { const std::string x(a); if (x != b) { printf("FAIL %d: \"%s\", not \"%s\"\n", __LINE__, x.c_str(), b); fails++; } } while (0)

static TPheCalls t;
static TPheCallsSim m;
static TLog o;
static std::string List() { m.List(t); t.End(o); return o.Take(); }
static std::string Lines(std::initializer_list<const char*> l)
	{
	t.Begin();
	for (const char* s : l)
		t.Line(TDesC8(s, (TInt)strlen(s)));
	t.End(o);
	return o.Take();
	}
static TInt Dial(const char* n)
	{
	const TDesC8 d(n, (TInt)strlen(n));
	if (m.Dial(d) != KErrNone)
		return 0;
	const TInt id = t.Dial(d);
	o.iState[id] = TPheCall::EDialling;
	return id;
	}
template <class F> static std::string Do(F f, bool aWanted = true)
	{
	TBuf8<TPheCalls::KCommand> c;
	const TInt r = f(c);
	if (r != KErrNone)
		return "-";
	CHECK(m.Command(c) == (aWanted ? ETrue : EFalse));
	return std::string(c.Ptr(), c.Length());
	}
#define ANSWER(id) Do([](TDes8& c) { return t.Answer(id, c); })
#define END(id) Do([](TDes8& c) { return t.End(id, c); })
#define SWAP() Do([](TDes8& c) { return t.Swap(c); })
#define JOIN() Do([](TDes8& c) { return t.Join(c); })
#define PRIVATE(id) Do([](TDes8& c) { return t.Private(id, c); })
static void Fresh() { t.Reset(); m.Reset(); o.iState.clear(); o.Take(); }

int main()
	{
	{
	struct { const char* iIn; const char* iOut; } m[] = { { "ATD0401112233I;", "ATDxxxxxxxx33I;" }, { "+CLIP: \"+358401112233\",145,,,,0", "+CLIP: \"+xxxxxxxxxx33\",145,,,,0" },
		{ "+CLCC: 1,1,4,0,0,\"12345\",129", "+CLCC: 1,1,4,0,0,\"xxx45\",129" }, { "ATD112;", "ATD112;" }, { "1234", "1234" }, { "", "" }, { "00000", "xxx00" } };
	for (auto& c : m)
		{
		TBuf8<120> b(TDesC8(c.iIn, (TInt)strlen(c.iIn)));
		PheMask(b);
		CHECK(std::string(b.Ptr(), b.Length()) == c.iOut);
		}
	}

	// one call out: rings there, is answered, held, taken back, ended
	CHECK(Dial("0401112233") == 1);
	SAME(List(), "");
	m.Alert();
	SAME(List(), "1:2>3 ");
	m.AllAnswer();
	SAME(List(), "1:3>0 ");
	SAME(SWAP(), "AT+CHLD=2");
	SAME(List(), "1:0>1 ");
	SAME(SWAP(), "AT+CHLD=2");
	SAME(List(), "1:1>0 ");
	SAME(END(1), "AT+CHUP");
	SAME(List(), "gone1 ");

	// one call in, answered; a second one waits: refused, then again: answered, the first is held; swapped; joined; one alone; the ends
	m.Ring(_L8("111"));
	SAME(List(), "new1:4 ");
	SAME(ANSWER(1), "ATA");
	SAME(List(), "1:4>0 ");
	m.Ring(_L8("222"));
	SAME(List(), "new2:5 ");
	SAME(SWAP(), "-");								// would answer the waiting call
	SAME(END(2), "AT+CHLD=0");
	SAME(List(), "gone2 ");
	m.Ring(_L8("333"));
	SAME(List(), "new2:5 ");
	SAME(ANSWER(2), "AT+CHLD=2");
	SAME(List(), "1:0>1 2:5>0 ");
	SAME(SWAP(), "AT+CHLD=2");
	SAME(List(), "1:1>0 2:0>1 ");
	SAME(PRIVATE(1), "-");
	SAME(JOIN(), "AT+CHLD=3");
	SAME(List(), "1:0>0m 2:1>0m ");
	SAME(PRIVATE(2), "AT+CHLD=22");
	SAME(List(), "1:0>1 2:0>0 ");
	SAME(END(2), "AT+CHLD=12");
	SAME(List(), "gone2 ");
	CHECK(t.Count(TPheCall::EHeld) == 1 && t.Count() == 1);
	SAME(END(1), "AT+CHUP");
	SAME(List(), "gone1 ");

	// a second call out holds the first; a third one in while two are up: the active one ends for it
	CHECK(Dial("1") == 1);
	m.AllAnswer();
	SAME(List(), "1:2>0 ");
	CHECK(Dial("2") == 2);
	SAME(List(), "1:0>1 ");
	m.AllAnswer();
	SAME(List(), "2:2>0 ");
	CHECK(Dial("3") == 0);
	m.Ring(_L8("4"));
	SAME(List(), "new3:5 ");
	SAME(ANSWER(3), "AT+CHLD=1");
	SAME(List(), "gone2 3:5>0 ");
	Fresh();

	// the first ends while the second waits: that one rings now
	m.Ring(_L8("1"));
	List();
	SAME(ANSWER(1), "ATA");
	List();
	m.Ring(_L8("2"));
	List();
	m.OtherSideEnds(1);
	SAME(List(), "gone1 2:5>4 ");
	SAME(ANSWER(2), "ATA");
	Fresh();

	// lists by hand: a data connection is no call; the modem reuses the number of an ended call; the dialled call appears late, or never
	SAME(Lines({ "1,0,0,1,0,\"\",128", "2,1,4,0,0,\"+358401112233\",145" }), "new1:4 ");
	CHECK(t.Find(1)->iIndex == 2 && t.Find(1)->iNumber.Length() == 13);
	SAME(Lines({ "2,1,4,0,0,\"0405556677\",129" }), "gone1 new1:4 ");
	SAME(Lines({ "2,1,0,0,0,\"0405556677\",129" }), "1:4>0 ");
	SAME(Lines({ "2,1,4,0,0,\"0405556677\",129" }), "gone1 new1:4 ");
	SAME(Lines({}), "gone1 ");
	CHECK(t.Dial(_L8("7")) == 1);
	o.iState[1] = TPheCall::EDialling;
	SAME(Lines({}), "");
	SAME(Lines({}), "");
	SAME(Lines({ "3,0,2,0,0,\"7\",129" }), "");
	SAME(Lines({ "3,0,3,0,0,\"7\",129" }), "1:2>3 ");
	SAME(Lines({}), "gone1 ");
	CHECK(t.Dial(_L8("8")) == 1);
	o.iState[1] = TPheCall::EDialling;
	for (int i = 0; i < 4; ++i)
		SAME(Lines({}), "");
	SAME(Lines({}), "gone1 ");
	CHECK(t.Dial(_L8("8")) == 1);
	t.Forget(1);
	CHECK(t.Count() == 0);
	SAME(Lines({}), "");

	// damaged lines: no call
	SAME(Lines({ "", ",", "1", "1,1", "1,1,4", "1,1,4,0", "1,1,4,0,", "x,1,4,0,0", "0,1,4,0,0", "1,1,9,0,0", "1,,4,0,0" }), "");
	SAME(Lines({ "1,1,4,0,0" }), "new1:4 ");		// (without a number: hidden)
	SAME(Lines({ "1,1,4,0,0,\"" }), "");
	SAME(Lines({ "1,1,4,0,0,\"12345678901234567890123456789012345678901234567890" }), "");
	CHECK(t.Find(1)->iNumber.Length() == 40);
	SAME(Lines({ "1,1,0,0,0", "2,1,5,0,0", "3,1,5,0,0", "4,1,5,0,0", "5,1,5,0,0", "6,1,5,0,0", "7,1,5,0,0", "8,1,5,0,0" }), "1:4>0 new2:5 new3:5 new4:5 new5:5 new6:5 new7:5 ");
	Fresh();

	// random steps
	unsigned seed = 1;
	auto rnd = [&seed](int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 16) % n); };
	int commands = 0;
	for (int step = 0; step < 200000; ++step)
		{
		TBuf8<TPheCalls::KCommand> c;
		const TInt id = 1 + rnd(4);
		char num[8];
		snprintf(num, sizeof num, "%d", rnd(9000));
		switch (rnd(9))
			{
			case 0: if (t.Count() < 3 && !t.Count(TPheCall::EDialling) && !t.Count(TPheCall::EAlerting) && !t.Count(TPheCall::EWaiting) && !t.Count(TPheCall::EIncoming)) Dial(num); break;
			case 1: if (!m.Count(TPheCall::EWaiting) && !m.Count(TPheCall::EIncoming) && m.Count(-1) < 4) m.Ring(TDesC8(num, (TInt)strlen(num))); break;
			case 2: m.AllAnswer(); break;
			case 3: m.OtherSideEnds(1 + rnd(4)); break;
			case 4: if (t.Answer(id, c) == KErrNone) { CHECK(m.Command(c)); ++commands; } break;
			case 5: if (t.End(id, c) == KErrNone) { CHECK(m.Command(c)); ++commands; } break;
			case 6: if (t.Swap(c) == KErrNone) { CHECK(m.Command(c)); ++commands; } break;
			case 7: if (t.Join(c) == KErrNone) { CHECK(m.Command(c)); ++commands; } break;
			case 8: if (t.Private(id, c) == KErrNone && !t.Count(TPheCall::EHeld)) { CHECK(m.Command(c)); ++commands; } break;
			}
		List();
		TInt n = 0;
		for (TInt s = 0; s < TPheCall::EStates; ++s)
			{
			CHECK(t.Count(s) == m.Count(s));
			n += t.Count(s);
			}
		CHECK(n == t.Count() && (TInt)o.iState.size() == n);
		for (const auto& e : o.iState)
			CHECK(t.Find(e.first) && t.Find(e.first)->iState == e.second);
		}
	printf("%d commands in 200000 random steps\n", commands);
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// nets_test.cpp -- host test of ../pheltsy_nets.h: the answer to a network search, and the commands that choose one
#include "shim.h"
#include "../pheltsy_nets.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::string S(const TDesC8& d) { return std::string(d.Ptr(), d.Length()); }
static RArray<TPheFoundNet> gNets;
static TInt P(const char* s) { return TPheNets::Parse(TDesC8(s, (TInt)strlen(s)), gNets); }

int main()
	{
	// three networks, the first one found with two technologies; then what the modem can do
	CHECK(P("(2,\"O2 - UK\",\"O2 - UK\",\"23410\",7),(1,\"O2 - UK\",\"O2 - UK\",\"23410\",0),(3,\"vodafone UK\",\"voda UK\",\"23415\",7),"
		"(1,\"EE, the (big) one\",\"EE\",\"310410\",2),,(0-4),(0-2)") == 3);
	CHECK(gNets[0].iStatus == TPheFoundNet::ECurrent && S(gNets[0].iLong) == "O2 - UK" && S(gNets[0].iCode) == "23410" && gNets[0].iAct == 7);
	CHECK(gNets[1].iStatus == TPheFoundNet::EForbidden && S(gNets[1].iShort) == "voda UK");
	CHECK(gNets[2].iStatus == TPheFoundNet::EAvailable && S(gNets[2].iLong) == "EE, the (big) one" && S(gNets[2].iCode) == "310410" && gNets[2].iAct == 2);
	// the current one wins whatever the order; the newest technology is kept, whatever its number
	CHECK(P("(3,\"A\",\"A\",\"00101\",3),(1,\"A\",\"A\",\"00101\",2),(2,\"A\",\"A\",\"00101\",0)") == 1 && gNets[0].iStatus == 2 && gNets[0].iAct == 2);
	// without technologies, without names, with an unknown state
	CHECK(P("(0,\"\",\"\",\"26201\")") == 1 && gNets[0].iStatus == 0 && gNets[0].iAct == -1 && gNets[0].iLong.Length() == 0);
	// nothing found, only what the modem can do, and lines that were cut or damaged
	CHECK(P("") == 0);
	CHECK(P(",,(0,1,2,3,4),(0,1,2)") == 0);
	CHECK(P("(0,1,2,3,4),(0,1,2)") == 0);
	CHECK(P("(2,\"O2\",\"O2\",\"23410\",7),(1,\"voda") == 1);
	CHECK(P("(2,\"O2\",\"O2\",\"234\",7)") == 0 && P("(2,\"O2\",\"O2\",\"2341x\",7)") == 0 && P("(") == 0 && P("()") == 0 && P("(,,,)") == 0);
	CHECK(P("(2,\"A name that is far too long for the space there is for it\",\"and a short one too\",\"234101234\",7)") == 1);
	CHECK(gNets[0].iLong.Length() == 32 && gNets[0].iShort.Length() == 16 && gNets[0].iCode.Length() == 6);
	{
	std::string many;
	for (int i = 0; i < 90; ++i)
		{
		char t[64];
		snprintf(t, sizeof t, "%s(1,\"N%d\",\"N\",\"%05d\",7)", i ? "," : "", i, 10000 + i);
		many += t;
		}
	CHECK(P(many.c_str()) == TPheNets::KMax);
	for (size_t n = 0; n < many.size() && n < 400; ++n)		// cut anywhere
		P(many.substr(0, n).c_str());
	}
	srand(7);
	for (int k = 0; k < 200000; ++k)						// anything at all: no access outside of the line
		{
		static const char KSet[] = "(),\"0127x ";
		char t[40];
		int n = rand() % 39;
		for (int i = 0; i < n; ++i) t[i] = KSet[rand() % 10];
		t[n] = 0;
		P(t);
		}
	TBuf8<48> c;
	CHECK(TPheNets::Command(EFalse, _L(""), _L(""), c) == KErrNone && S(c) == "AT+COPS=0");
	CHECK(TPheNets::Command(ETrue, _L("234"), _L("10"), c) == KErrNone && S(c) == "AT+COPS=1,2,\"23410\"");
	CHECK(TPheNets::Command(ETrue, _L("310"), _L("410"), c) == KErrNone && S(c) == "AT+COPS=1,2,\"310410\"");
	CHECK(TPheNets::Command(ETrue, _L("23"), _L("10"), c) == KErrArgument && TPheNets::Command(ETrue, _L("234"), _L("1"), c) == KErrArgument);
	CHECK(TPheNets::Command(ETrue, _L("2\"4"), _L("10"), c) == KErrArgument && TPheNets::Command(ETrue, _L(""), _L(""), c) == KErrArgument);
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

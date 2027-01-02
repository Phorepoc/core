// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pace_test.cpp -- host test of ../pheltsy_pace.h: the pauses between two rounds of questions to the modem
#include "shim.h"
#include "../pheltsy_pace.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main()
	{
	TPhePace p = TPhePace();
	// not registered yet: every five seconds, however often
	for (int i = 0; i < 20; i++)
		CHECK(p.Round(EFalse) == 50);
	// registered, the signal is not reported: up to twenty seconds
	CHECK(p.Round(ETrue) == 100);
	CHECK(p.Round(ETrue) == 200);
	CHECK(p.Round(ETrue) == 200);
	// it is reported: up to a minute
	p.iSignalTold = ETrue;
	CHECK(p.Round(ETrue) == 400);
	CHECK(p.Round(ETrue) == 600);
	CHECK(p.Round(ETrue) == 600);
	// news count once
	p.News();
	CHECK(p.Round(ETrue) == 50);
	CHECK(p.Round(ETrue) == 100);
	// the registration is lost
	CHECK(p.Round(EFalse) == 50);
	CHECK(p.Round(ETrue) == 100);
	// an hour without news: rounds
	int rounds = 0;
	for (int t = 0; t < 36000; t += p.Round(ETrue))
		rounds++;
	CHECK(rounds >= 60 && rounds <= 65);
	printf("pace_test: %s\n", fails ? "FAILED" : "PASS");
	return fails != 0;
	}

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// pheledlogic_test.cpp -- which event the status LED shows (pheledlogic.h), on the build host:
//   g++ -Wall -Wextra -o /tmp/t pheledlogic_test.cpp && /tmp/t
#include <stdio.h>
#include "../pheledlogic.h"

static int Failed;
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); ++Failed; } } while (0)
#define BIT(e) (1u << (e))

int main()
	{
	TPheLedSettings s;
	PheLedDefaults(s);
	const TPheLedShow none = { 0, 0, 0 };

	// nothing active, or switched off: dark
	CHECK(PheLedChoose(s, 0, none) == none);
	CHECK(PheLedChoose(s, BIT(EPheLedCharging) | BIT(EPheLedCharged), none) == none);
	s.iOn = false;
	CHECK(PheLedChoose(s, ~0u, none) == none);
	s.iOn = true;

	// the order: battery, calls, messages, programs
	const TPheLedShow battery = { KPheLedRed, 100, 4900 }, call = { KPheLedGreen, 200, 4800 },
		message = { KPheLedBlue, 200, 4800 }, program = { KPheLedWhite, 200, 4800 };
	CHECK(PheLedChoose(s, ~0u, none) == battery);
	CHECK(PheLedChoose(s, BIT(EPheLedCall) | BIT(EPheLedMessage) | BIT(EPheLedProgram), none) == call);
	CHECK(PheLedChoose(s, BIT(EPheLedMessage) | BIT(EPheLedProgram), none) == message);
	CHECK(PheLedChoose(s, BIT(EPheLedProgram) | BIT(EPheLedCharged), none) == program);

	// an event without a colour lets the next one through
	s.iColour[EPheLedCall] = 0;
	CHECK(PheLedChoose(s, BIT(EPheLedCall) | BIT(EPheLedMessage), none) == message);
	s.iColour[EPheLedMessage] = KPheLedYellow;
	CHECK(PheLedChoose(s, BIT(EPheLedMessage), none).iColour == KPheLedYellow);
	s.iColour[EPheLedCharged] = KPheLedGreen;
	const TPheLedShow steady = { KPheLedGreen, 0, 0 };
	CHECK(PheLedChoose(s, BIT(EPheLedCharged), none) == steady);

	// a program's colour and times
	const TPheLedShow on = { 0, 0, -1 }, own = { KPheLedViolet, 300, 700 }, fast = { KPheLedViolet, 1, 1 }, half = { 0, 500, 0 };
	const TPheLedShow whiteOn = { KPheLedWhite, 0, 0 }, slowed = { KPheLedViolet, KPheLedMinMs, KPheLedMinMs };
	CHECK(PheLedChoose(s, BIT(EPheLedProgram), on) == whiteOn);
	CHECK(PheLedChoose(s, BIT(EPheLedProgram), own) == own);
	CHECK(PheLedChoose(s, BIT(EPheLedProgram), fast) == slowed);
	CHECK(PheLedChoose(s, BIT(EPheLedProgram), half) == program);
	s.iColour[EPheLedProgram] = 0;
	CHECK(PheLedChoose(s, BIT(EPheLedProgram), own) == none);

	// the battery: low only without a charger, also when the charger's state is not known
	CHECK(PheLedBatteryEvents(0, 0) == 0);
	CHECK(PheLedBatteryEvents(-1, -1) == 0);
	CHECK(PheLedBatteryEvents(1, 0) == BIT(EPheLedBattery));
	CHECK(PheLedBatteryEvents(2, -1) == BIT(EPheLedBattery));
	CHECK(PheLedBatteryEvents(1, 1) == BIT(EPheLedCharging));
	CHECK(PheLedBatteryEvents(1, 2) == 0);
	CHECK(PheLedBatteryEvents(0, 3) == BIT(EPheLedCharging));
	CHECK(PheLedBatteryEvents(0, 4) == BIT(EPheLedCharged));

	// other LEDs
	CHECK(PheLedFit(KPheLedYellow, 0xFFFFFF) == KPheLedYellow);
	CHECK(PheLedFit(KPheLedYellow, KPheLedRed) == KPheLedRed);
	CHECK(PheLedFit(KPheLedBlue, KPheLedRed) == KPheLedRed);
	CHECK(PheLedFit(0, KPheLedRed) == 0);

	printf("%s\n", Failed ? "FAILED" : "passed");
	return Failed != 0;
	}

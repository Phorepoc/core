// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// pheledlogic.h -- what the status LED shows: the events in their order, their flashes, and the choice between them.
// Plain C++ without system calls (tests/pheledlogic_test.cpp runs it on the build host).
#ifndef PHELEDLOGIC_H
#define PHELEDLOGIC_H

// The first active event in this order is shown. The numbers are part of the settings' keys (pheled.h).
enum TPheLedEvent
	{
	EPheLedBattery = 0,			// low, and no charger connected
	EPheLedCall,				// missed calls
	EPheLedMessage,				// unread messages, new mail
	EPheLedProgram,				// a program's light
	EPheLedCharging,
	EPheLedCharged,
	EPheLedEvents
	};

const unsigned int KPheLedRed = 0xFF0000, KPheLedYellow = 0xFFFF00, KPheLedGreen = 0x00FF00, KPheLedBlue = 0x0000FF,
	KPheLedViolet = 0xFF00FF, KPheLedWhite = 0xFFFFFF;

const int KPheLedMinMs = 50;	// the shortest time of a program's flash

struct TPheLedShow				// iColour 0 = dark; iOffMs 0 = steady
	{
	unsigned int iColour;
	int iOnMs, iOffMs;
	bool operator==(const TPheLedShow& a) const { return iColour == a.iColour && iOnMs == a.iOnMs && iOffMs == a.iOffMs; }
	};

struct TPheLedSettings
	{
	bool iOn;
	unsigned int iColour[EPheLedEvents];		// 0 = not shown
	};

// The defaults (the repository's file has the same): charging is not shown
inline void PheLedDefaults(TPheLedSettings& s)
	{
	s.iOn = true;
	s.iColour[EPheLedBattery] = KPheLedRed;
	s.iColour[EPheLedCall] = KPheLedGreen;
	s.iColour[EPheLedMessage] = KPheLedBlue;
	s.iColour[EPheLedProgram] = KPheLedWhite;
	s.iColour[EPheLedCharging] = 0;
	s.iColour[EPheLedCharged] = 0;
	}

// The flash of each event: one short flash in five seconds = 0.4 wake-ups a second. A low battery flashes shortest.
// With a charger connected the light is steady, which wakes nothing.
inline TPheLedShow PheLedPattern(int aEvent)
	{
	TPheLedShow p = { 0, 0, 0 };
	switch (aEvent)
		{
	case EPheLedBattery:	p.iOnMs = 100; p.iOffMs = 4900; break;
	case EPheLedCharging:
	case EPheLedCharged:	break;
	default:				p.iOnMs = 200; p.iOffMs = 4800; break;
		}
	return p;
	}

// The battery's events from the power state's values: aStatus 1 = low, 2 = empty; aCharging 0 = not connected, 1 = charging,
// 2 = connected but not charging, 3 = almost full, 4 and 5 = full. Unknown is -1. Returns a mask of 1 << event.
inline unsigned int PheLedBatteryEvents(int aStatus, int aCharging)
	{
	if (aCharging == 1 || aCharging == 3)
		return 1u << EPheLedCharging;
	if (aCharging == 4 || aCharging == 5)
		return 1u << EPheLedCharged;
	if (aCharging != 2 && (aStatus == 1 || aStatus == 2))
		return 1u << EPheLedBattery;
	return 0;
	}

// A colour as this LED can show it (aChannels: its channels, 0x00RRGGBB). An LED of one colour shows that one for every
// colour: a light in another colour says more than none.
inline unsigned int PheLedFit(unsigned int aColour, unsigned int aChannels)
	{
	aColour &= 0xFFFFFF;
	return !aColour || (aColour & aChannels) ? (aColour & aChannels) : (aChannels & 0xFFFFFF);
	}

// What to show. aActive: a mask of 1 << event; aProgram: the light of a program (used when its event is active): iColour 0 =
// the colour of the settings, both times 0 = the usual flash, iOffMs < 0 = steady.
inline TPheLedShow PheLedChoose(const TPheLedSettings& aSettings, unsigned int aActive, const TPheLedShow& aProgram)
	{
	const TPheLedShow dark = { 0, 0, 0 };
	if (!aSettings.iOn)
		return dark;
	for (int e = 0; e < EPheLedEvents; ++e)
		{
		if (!(aActive & (1u << e)) || !aSettings.iColour[e])
			continue;
		TPheLedShow p = PheLedPattern(e);
		p.iColour = aSettings.iColour[e];
		if (e == EPheLedProgram)
			{
			if (aProgram.iColour)
				p.iColour = aProgram.iColour;
			if (aProgram.iOffMs < 0)
				p.iOnMs = p.iOffMs = 0;
			else if (aProgram.iOnMs > 0 && aProgram.iOffMs > 0)
				{
				p.iOnMs = aProgram.iOnMs < KPheLedMinMs ? KPheLedMinMs : aProgram.iOnMs;
				p.iOffMs = aProgram.iOffMs < KPheLedMinMs ? KPheLedMinMs : aProgram.iOffMs;
				}
			}
		return p;
		}
	return dark;
	}

#endif

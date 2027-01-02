// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_pace.h -- how long the engine waits before it asks the modem everything again. The modem reports a change of the registration, and of the signal where it can,
// by itself, and such a report brings the next round forward. So the rounds only confirm what is known: the longer nothing was new, the longer the pause
#ifndef PHELTSY_PACE_H
#define PHELTSY_PACE_H

struct TPhePace
	{
	enum { KTicksPerSecond = 10, KSteps = 5, KStepsUntold = 3 };
	TInt iStep;								// rounds in a row without news (all zero at the start, like the class it is in)
	TBool iNews;
	TBool iSignalTold;						// the modem reports the signal by itself; if not, the sign must not get older than the third step

	void News() { iNews = ETrue; }
	// a round is over: the ticks until the next one. aSettled: registered, and nothing is waited for that only a round finds out
	TInt Round(TBool aSettled)
		{
		static const TInt KPause[KSteps] = { 5, 10, 20, 40, 60 };
		const TInt last = (iSignalTold ? KSteps : KStepsUntold) - 1;
		if (iNews || !aSettled)
			iStep = 0;
		else if (iStep < last)
			++iStep;
		iNews = EFalse;
		return KPause[iStep] * KTicksPerSecond;
		}
	};

#endif // PHELTSY_PACE_H

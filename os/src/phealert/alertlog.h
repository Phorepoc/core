// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// alertlog.h -- the last warnings that were shown, to be read again: written by the service, read by its Control Panel page.
// They lie in the service's repository: KCount = how many there ever were, KFirst + place = kind, time and the beginning of the text, KRest + place = the rest of it.
#ifndef ALERTLOG_H
#define ALERTLOG_H

#include <e32std.h>
#include <centralrepository.h>
#include "cbalert.h"

struct TAlertLog
	{
	enum { KPlaces = 10, KCount = 0x20, KFirst = 0x100, KRest = 0x200, KPart = 1000 };

	static TPtrC Title(TInt aKind)
		{
		switch (aKind)
			{
			case TCbChannel::EEarthquake: return _L("Earthquake warning");
			case TCbChannel::ETsunami: return _L("Tsunami warning");
			case TCbChannel::EEarthquakeTsunami: return _L("Earthquake and tsunami");
			case TCbChannel::ENational: return _L("National alert");
			case TCbChannel::EExtreme: return _L("Emergency alert: extreme");
			case TCbChannel::ESevere: return _L("Emergency alert: severe");
			case TCbChannel::EMissingChild: return _L("Missing child alert");
			case TCbChannel::EPublicSafety: return _L("Public safety alert");
			case TCbChannel::ETest: return _L("Test alert");
			default: return _L("Emergency alert");
			}
		}

	static TInt Count(CRepository& aStore)
		{
		TInt n = 0;
		return aStore.Get(KCount, n) == KErrNone && n > 0 ? Min(n, (TInt)KPlaces) : 0;
		}

	static void AddL(CRepository& aStore, TInt aKind, const TDesC& aText)
		{
		TInt n = 0;
		if (aStore.Get(KCount, n) != KErrNone || n < 0)
			n = 0;
		TTime now;
		now.HomeTime();
		const TDateTime d = now.DateTime();
		HBufC* const first = HBufC::NewLC(KPart);
		TPtr p(first->Des());
		p.Format(_L("%c%04d-%02d-%02d %02d:%02d\n"), 'A' + aKind, d.Year(), d.Month() + 1, d.Day() + 1, d.Hour(), d.Minute());
		const TInt split = Min(aText.Length(), KPart - p.Length());
		p.Append(aText.Left(split));
		PutL(aStore, KFirst + n % KPlaces, p);
		PutL(aStore, KRest + n % KPlaces, aText.Mid(split).Left(KPart));
		CleanupStack::PopAndDestroy(first);
		n++;
		if (aStore.Set(KCount, n) == KErrNotFound)
			User::LeaveIfError(aStore.Create(KCount, n));
		}

	// all of them, the newest first, as one text; the caller owns it
	static HBufC* TextL(CRepository& aStore)
		{
		const TInt have = Count(aStore);
		TInt n = 0;
		aStore.Get(KCount, n);
		HBufC* const all = HBufC::NewLC(have * (2 * KPart + 40) + 1);
		TPtr out(all->Des());
		HBufC* const part = HBufC::NewLC(KPart);
		TPtr p(part->Des());
		for (TInt i = 1; i <= have; i++)
			{
			const TInt place = (n - i) % KPlaces;
			if (aStore.Get(KFirst + place, p) != KErrNone)
				continue;
			const TInt line = p.Locate('\n');
			if (line < 1)
				continue;
			if (out.Length())
				out.Append(_L("\n\n"));
			out.Append(Title(p[0] - 'A'));
			out.Append('\n');
			out.Append(p.Mid(1));
			if (aStore.Get(KRest + place, p) == KErrNone)
				out.Append(p);
			}
		CleanupStack::PopAndDestroy(part);
		CleanupStack::Pop(all);
		return all;
		}

private:
	static void PutL(CRepository& aStore, TUint32 aKey, const TDesC& aText)
		{
		TInt r = aStore.Set(aKey, aText);
		if (r == KErrNotFound)
			r = aStore.Create(aKey, aText);
		User::LeaveIfError(r);
		}
	};

#endif

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL AknLayoutConfig.cpp. It reads the screen modes from wsini.ini by itself, so it has to know the lines that count only
// when the display shows its own size ("NATIVE: S60_...", the window server's inifile_board.cpp): then those take effect, and the
// ordinary lines with the same keyword do not. The window server's property says which size was chosen at the start.
#include <e32std.h>
#include <e32property.h>
#include "../../../toolchain/shims/wserv_board/ph_renderer.h"

static void PheNativeLines(TPtr& aText)
	{
	TInt native = 0;
	if (RProperty::Get(TUid::Uid(PH_RENDERER_PS_CATEGORY), PH_RESOLUTION_PS_KEY, native) != KErrNone || native != 1)
		return;
	_LIT(KNative, "NATIVE: S60_");
	const TInt KPrefix = 8;						// "NATIVE: "
	for (TInt at = 0; at < aText.Length();)
		{
		const TInt found = aText.Mid(at).Find(KNative);
		if (found < 0)
			break;
		const TInt start = at + found, word = start + KPrefix;
		TInt end = word;
		while (end < aText.Length() && aText[end] > ' ')
			++end;
		// the ordinary line with this keyword: a space in front of it, and the parser finds no keyword there
		const TPtrC key = aText.Mid(word, end - word);
		for (TInt from = 0; from < aText.Length();)
			{
			const TInt hit = aText.Mid(from).Find(key);
			if (hit < 0)
				break;
			const TInt p = from + hit, after = p + key.Length();
			from = after;
			if (p > 0 && aText[p - 1] == '\n' && (after == aText.Length() || aText[after] <= ' '))
				aText[p] = ' ';
			}
		at = end;
		}
	// the prefix becomes line ends: the rest is an ordinary line. Afterwards, because the search above knows ordinary lines by the line end
	for (TInt at = 0; at < aText.Length();)
		{
		const TInt found = aText.Mid(at).Find(KNative);
		if (found < 0)
			break;
		for (TInt i = 0; i < KPrefix; ++i)
			aText[at + found + i] = '\n';
		at += found + KPrefix;
		}
	}

// the one place where the file's text gets its length
#define SetLength(aLength) SetLength(aLength); PheNativeLines(wsiniPtr)
#include <symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/src/AknLayoutConfig.cpp>
#undef SetLength

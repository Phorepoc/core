// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// inifile_board.cpp -- OURS: WSERV's REAL INIFILE.CPP (unmodified, #included) plus the UI renderer switch.
//
// One Wsini.ini carries both render-stage chains: a line starting "CLASSIC:" belongs to the Classic
// chain, "ALFRED:" to the Alfred (alf server + Hitchcock) chain, anything else to both. While the file is parsed, the lines of
// the other chain are blanked and the prefix of the chosen one is removed, so the rest of WSERV (PLUGINS, RENDERSTAGES, the
// plug-in sections) sees an ordinary Wsini.ini. The chain comes from the developer menu's CenRep key 4 (0xE7015A01), read here
// -- before any render stage exists, i.e. "at boot, before WSERV draws"; absent / unreadable = Classic. An ini file without any
// prefixed line (a UI_RENDERER=classic|alfred ROM) never reads the key. The answer is published for the alf clients
// (ph_renderer.h) so they can tell "no alf server because Classic" from "the server is not up yet".
// In the same way "NATIVE:" marks the lines (screen modes, LEGACY_APPMODE) for the display's own size and "SCALED:" those for the
// enlarged 360x640 screen; key 18 chooses, absent / unreadable / anything but 1 = SCALED. The display is told before anybody asks it for
// its size (display HAL function 0x7110, 0 / 1); a display that knows only one size refuses, and the choice is SCALED again.
// A start at the native size counts key 19 up; pheshellsel clears it when the system reaches its Normal state. Two starts that never
// got there, and key 18 goes back to SCALED: the menu that chose the size may be out of reach on such a system.
// Only ALFRED scales and places each window group by itself; with the Classic renderer the size is always SCALED.
#include <e32std.h>
#include <e32debug.h>
#include <e32property.h>
#include <centralrepository.h>
#include <e32svr.h>
#include <u32hal.h>
#include "ph_renderer.h"
#include "server.h"
#include "inifile.h"

static TInt PhIniRenderer()
	{
	static TInt mode = -1;
	if (mode >= 0)
		return mode;
	mode = 0;
	TInt key = -1, err = KErrNone;
	CRepository* repo = NULL;
	TRAP(err, repo = CRepository::NewL(TUid::Uid(PH_DEVMENU_REPO)));
	if (err == KErrNone)
		{
		err = repo->Get(PH_DEVMENU_KEY_RENDERER, key);
		delete repo;
		if (err == KErrNone && key == 1)
			mode = 1;
		}
	const TUid cat = TUid::Uid(PH_RENDERER_PS_CATEGORY);
	TInt r = RProperty::Define(cat, PH_RENDERER_PS_KEY, RProperty::EInt, TSecurityPolicy(TSecurityPolicy::EAlwaysPass), TSecurityPolicy(ECapabilityWriteDeviceData));
	if (r == KErrNone || r == KErrAlreadyExists)
		r = RProperty::Set(cat, PH_RENDERER_PS_KEY, mode);
	RDebug::Printf("PH: wserv: UI renderer key 4 = %d (err %d) -> %s render stages (property %d)", key, err, mode ? "ALFRED" : "CLASSIC", r);
	return mode;
	}

static TInt PhIniResolution()
	{
	static TInt native = -1;
	if (native >= 0)
		return native;
	native = 0;
	TInt key = -1;
	CRepository* repo = NULL;
	TRAPD(err, repo = CRepository::NewL(TUid::Uid(PH_DEVMENU_REPO)));
	if (err == KErrNone)
		{
		err = repo->Get(PH_DEVMENU_KEY_RESOLUTION, key);
		if (err == KErrNone && key == 1 && PhIniRenderer() == 1)
			{
			TInt tries = 0;
			const TBool have = repo->Get(PH_DEVMENU_KEY_RESOLUTION_TRIES, tries) == KErrNone;
			native = tries < 2;
			tries = native ? tries + 1 : 0;
			TInt w = have ? repo->Set(PH_DEVMENU_KEY_RESOLUTION_TRIES, tries) : repo->Create(PH_DEVMENU_KEY_RESOLUTION_TRIES, tries);
			if (!native)
				w = repo->Set(PH_DEVMENU_KEY_RESOLUTION, 0);
			RDebug::Printf("PH: wserv: native size: %s (%d)", native ? "start counted until the system is up" : "two starts never came up, given up", w);
			}
		delete repo;
		}
	const TInt KDisplayHalSize = 0x7110;
	const TInt hal = UserSvr::HalFunction(EHalGroupDisplay, KDisplayHalSize, (TAny*)(TIntPtr)native, NULL);
	if (hal != KErrNone)
		native = 0;
	const TUid cat = TUid::Uid(PH_RENDERER_PS_CATEGORY);
	TInt r = RProperty::Define(cat, PH_RESOLUTION_PS_KEY, RProperty::EInt, TSecurityPolicy(TSecurityPolicy::EAlwaysPass), TSecurityPolicy(ECapabilityWriteDeviceData));
	if (r == KErrNone || r == KErrAlreadyExists)
		r = RProperty::Set(cat, PH_RESOLUTION_PS_KEY, native);
	RDebug::Printf("PH: wserv: resolution key 18 = %d (err %d), display %d -> %s (property %d)", key, err, hal, native ? "NATIVE" : "SCALED", r);
	return native;
	}

static void PhIniFilter(TDes& aLine)
	{
	if (aLine.Left(7).CompareF(_L("NATIVE:")) == 0 || aLine.Left(7).CompareF(_L("SCALED:")) == 0)
		{
		const TBool native = aLine.Left(7).CompareF(_L("NATIVE:")) == 0;
		aLine.Delete(0, 7);
		aLine.TrimLeft();
		if (native != (PhIniResolution() == 1))
			aLine.Zero();
		}
	// (a renderer prefix may follow)
	TInt which = 0, len = 0;
	if (aLine.Left(8).CompareF(_L("CLASSIC:")) == 0)
		{ which = 1; len = 8; }
	else if (aLine.Left(7).CompareF(_L("ALFRED:")) == 0)
		{ which = 2; len = 7; }
	if (!which)
		return;
	aLine.Delete(0, len);
	aLine.TrimLeft();
	if (which != PhIniRenderer() + 1)
		aLine.Zero();
	}

#define TrimAll() TrimAll(); PhIniFilter(readLine)
#ifdef PH_WS_NGA
#include <symbian-2010/oss.FCL.sf.os.graphics/windowing/windowserver/nga/SERVER/INIFILE.CPP>
#else
#include <symbian-2010/oss.FCL.sf.os.graphics/windowing/windowserver/nonnga/SERVER/INIFILE.CPP>
#endif

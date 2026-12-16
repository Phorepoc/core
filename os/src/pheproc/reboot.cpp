// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// reboot.cpp -- restart the phone: reboot
// The same restart as the power menu's Restart: it is marked deliberate first (the board kernel's variant HAL function
// 0x50480001, as SysAp does), so a trial (slot B) image boots again; then phessmreset.exe asks the starter (System
// State Manager) to shut down in order. An image without it (golden: no SSM) gets the kernel's warm reset.
// Needs PowerMgmt.
#include <e32std.h>
#include <e32svr.h>
#include <stdio.h>

int main(int argc, char** argv)
	{
	if (argc > 1)
		{
		fprintf(stderr, "usage: reboot\n");
		return 2;
		}
	if (!RProcess().HasCapability(ECapabilityPowerMgmt))
		{
		fprintf(stderr, "reboot: needs PowerMgmt\n");
		return 1;
		}
	UserSvr::HalFunction(1 /* EHalGroupVariant, u32hal.h */, 0x50480001, NULL, NULL);	// a board without it: -5
	fflush(stdout);
	RProcess p;
	if (p.Create(_L("phessmreset.exe"), KNullDesC) == KErrNone)
		{
		TRequestStatus st;
		p.Logon(st);
		p.Resume();
		User::WaitForRequest(st);			// a started shutdown never returns
		fprintf(stderr, "reboot: the starter did not restart (%d): warm reset\n", st.Int());
		p.Close();
		}
	UserSvr::ResetMachine(EStartupWarmReset);
	return 1;
	}

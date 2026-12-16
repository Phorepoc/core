// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// reboot.cpp -- restart the phone: reboot
// The same restart as the power menu's Restart: it is marked deliberate first (the board kernel's variant HAL function
// 0x50480001, as SysAp does), so a trial (slot B) image boots again; then the starter (System State Manager) shuts
// down in order. An image without the starter (golden) gets the kernel's warm reset. Needs PowerMgmt.
#include <e32std.h>
#include <e32svr.h>
#include <starterclient.h>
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
	RStarterSession starter;
	if (starter.Connect() == KErrNone)
		{
		starter.Reset(RStarterSession::ELanguageSwitchReset);
		starter.Close();
		User::After(30000000);				// the shutdown ends this process
		fprintf(stderr, "reboot: the starter did not restart in 30 s: warm reset\n");
		}
	UserSvr::ResetMachine(EStartupWarmReset);
	return 1;
	}

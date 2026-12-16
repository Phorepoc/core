// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// settime.cpp -- set the phone's clock: settime SECONDS   (UTC, seconds since 1970-01-01, as `date +%s` prints)
// User::SetUTCTime, which also writes the board's RTC; needs WriteDeviceData. A phone without a network has no other
// time source (no NITZ, SNTP needs data): PhoneLab's settime op runs it with the host's clock.
#include <e32std.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char** argv)
	{
	char* end = 0;
	const long long secs = argc == 2 ? strtoll(argv[1], &end, 10) : -1;
	if (argc != 2 || !end || *end || secs < 0)
		{
		fprintf(stderr, "usage: settime SECONDS   (UTC since 1970, e.g. settime $(date +%%s) on another machine)\n");
		return 2;
		}
	const TTime epoch(TDateTime(1970, EJanuary, 0, 0, 0, 0, 0));
	const TTime t(epoch.Int64() + (TInt64)secs * 1000000);
	const TInt r = User::SetUTCTime(t);
	if (r != KErrNone)
		{
		fprintf(stderr, "settime: %d%s\n", r, r == KErrPermissionDenied ? " (needs WriteDeviceData)" : "");
		return 1;
		}
	return 0;
	}

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// uptime.cpp -- time since boot: uptime [-p | -s]
// The kernel's nanokernel tick count x its period (HAL ENanoTickPeriod). "HH:MM:SS up D days, HH:MM" as procps;
// -p = "up 1 hour, 5 minutes", -s = the seconds alone (scripts).
#include <e32std.h>
#include <hal.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv)
	{
	TInt period = 0;
	if (HAL::Get(HALData::ENanoTickPeriod, period) != KErrNone || period <= 0)
		period = 1000;					// the 1 ms tick every Phorepoc board runs
	const TInt64 secs = (TInt64)User::NTickCount() * period / 1000000;
	const int days = (int)(secs / 86400), hours = (int)(secs / 3600 % 24), mins = (int)(secs / 60 % 60);
	if (argc > 1 && strcmp(argv[1], "-s") == 0)
		{
		printf("%lld\n", secs);
		return 0;
		}
	if (argc > 1 && strcmp(argv[1], "-p") == 0)
		{
		printf("up");
		const char* sep = " ";
		if (days)
			{
			printf("%s%d day%s", sep, days, days == 1 ? "" : "s");
			sep = ", ";
			}
		if (hours)
			{
			printf("%s%d hour%s", sep, hours, hours == 1 ? "" : "s");
			sep = ", ";
			}
		printf("%s%d minute%s\n", sep, mins, mins == 1 ? "" : "s");
		return 0;
		}
	if (argc > 1)
		{
		fprintf(stderr, "usage: uptime [-p | -s]\n");
		return 2;
		}
	TTime now;
	now.HomeTime();
	const TDateTime dt = now.DateTime();
	printf("%02d:%02d:%02d up ", dt.Hour(), dt.Minute(), dt.Second());
	if (days)
		printf("%d day%s, ", days, days == 1 ? "" : "s");
	printf("%2d:%02d\n", hours, mins);
	return 0;
	}

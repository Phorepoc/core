// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phe_tz.cpp -- can the libc's localtime() be called? P.I.P.S. converts every local time through the time zone server
// (timefuncs.cpp: RTz), and RTz::Connect PANICS the caller (TzServer 1, EPanicServerNotFound) when the server cannot
// be started -- the golden image has none. Look for the running server, else start it the way RTz::StartServer does
// (tzserver.exe, rendezvous), but answer "no" instead of panicking: phe_localtime then gives UTC.
#include <e32std.h>

_LIT(KPheTzServerName, "!TzServer");		// timezoneserver.h KTimeZoneServerName
_LIT(KPheTzServerImage, "tzserver.exe");

extern "C" int phe_tz_available(void)
	{
	static int state = -1;
	if (state >= 0)
		return state;

	TFindServer find(KPheTzServerName);
	TFullName name;
	if (find.Next(name) == KErrNone)
		return state = 1;

	RProcess server;
	if (server.Create(KPheTzServerImage, KNullDesC) != KErrNone)
		return state = 0;
	TRequestStatus status;
	server.Rendezvous(status);
	if (status != KRequestPending)
		server.Kill(0);
	else
		server.Resume();
	User::WaitForRequest(status);
	TInt r = server.ExitType() == EExitPanic ? KErrGeneral : status.Int();
	server.Close();
	// a server started by someone else between the look and the start answers KErrAlreadyExists
	return state = (r == KErrNone || r == KErrAlreadyExists);
	}

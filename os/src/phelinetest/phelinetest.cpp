// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phelinetest.cpp -- OURS: what a program finds out about the telephone before it does anything with it: the telephony module, the phones, the lines and what
// they can do, with the plain ETel classes that third-party programs use (games look for a voice line to pause when somebody calls). Every step's answer goes to
// the log. It only asks: there is no call, no message and no connection in it, so it may run with a real SIM card.
#include <e32base.h>
#include <e32debug.h>
#include <etel.h>

static TInt Fails = 0;

static TInt Step(const char* aWhat, TInt aError)
	{
	RDebug::Printf("[phelinetest] %s: %d", aWhat, aError);
	if (aError != KErrNone)
		++Fails;
	return aError;
	}

static void Run()
	{
	RTelServer server;
	if (Step("RTelServer::Connect", server.Connect()) != KErrNone)
		return;
	Step("LoadPhoneModule phonetsy", server.LoadPhoneModule(_L("phonetsy")));
	TInt phones = 0;
	Step("EnumeratePhones", server.EnumeratePhones(phones));
	RDebug::Printf("[phelinetest] %d phone(s)", phones);
	for (TInt p = 0; p < phones; ++p)
		{
		RTelServer::TPhoneInfo info;
		if (Step("GetPhoneInfo", server.GetPhoneInfo(p, info)) != KErrNone)
			continue;
		RDebug::Print(_L("[phelinetest] phone %d '%S', %d line(s), network type %d"), p, &info.iName, info.iNumberOfLines, (TInt)info.iNetworkType);
		RPhone phone;
		if (Step("RPhone::Open", phone.Open(server, info.iName)) != KErrNone)
			continue;
		RPhone::TCaps caps;
		if (Step("RPhone::GetCaps", phone.GetCaps(caps)) == KErrNone)
			RDebug::Printf("[phelinetest] phone caps 0x%x", caps.iFlags);
		RPhone::TStatus status;
		if (Step("RPhone::GetStatus", phone.GetStatus(status)) == KErrNone)
			RDebug::Printf("[phelinetest] phone mode %d", (TInt)status.iMode);
		TInt lines = 0;
		Step("EnumerateLines", phone.EnumerateLines(lines));
		TInt voice = 0;
		for (TInt i = 0; i < lines; ++i)
			{
			RPhone::TLineInfo line;
			if (Step("GetLineInfo", phone.GetLineInfo(i, line)) != KErrNone)
				continue;
			RDebug::Print(_L("[phelinetest] line %d '%S' caps 0x%x status %d"), i, &line.iName, line.iLineCapsFlags, (TInt)line.iStatus);
			if (!(line.iLineCapsFlags & RLine::KCapsVoice))
				continue;
			++voice;
			RLine open;
			if (Step("RLine::Open", open.Open(phone, line.iName)) != KErrNone)
				continue;
			RCall::TStatus callStatus;
			if (Step("RLine::GetStatus", open.GetStatus(callStatus)) == KErrNone)
				RDebug::Printf("[phelinetest] line status %d", (TInt)callStatus);
			open.Close();
			}
		if (!voice)
			Step("a line for voice calls", KErrNotFound);
		phone.Close();
		}
	server.Close();
	}

TInt E32Main()
	{
	CTrapCleanup* const cleanup = CTrapCleanup::New();
	RProcess::Rendezvous(KErrNone);
	Run();
	RDebug::Printf("[phelinetest] DONE %s", Fails ? "FAIL" : "PASS");
	delete cleanup;
	return Fails;
	}

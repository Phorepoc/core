// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phenet.cpp -- the network connection of an image without a user interface, where no application asks for one:
//
//   phenet [up [ACCESS POINT]]   start the preferred (or the given) access point, say the addresses in the kernel's log, and hold the
//                                connection; when it ends, start it again. Says that it is ready as soon as the first try is over
//   phenet show                  the interfaces and their addresses
//
// Every line goes to the kernel's log, which is the serial line of such an image.
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <es_sock.h>
#include <in_sock.h>
#include <commdbconnpref.h>

const TInt KStartTime = 60 * 1000000;
const TInt KPauseMax = 60;			// seconds between two tries at most

static TInt Show(RSocketServ& aServ)
	{
	RSocket s;
	TInt r = s.Open(aServ, KAfInet, KSockDatagram, KProtocolInetUdp);
	if (r != KErrNone)
		return r;
	r = s.SetOpt(KSoInetEnumInterfaces, KSolInetIfCtrl);
	TInt n = 0;
	TPckgBuf<TSoInetInterfaceInfo> info;
	while (r == KErrNone && s.GetOpt(KSoInetNextInterface, KSolInetIfCtrl, info) == KErrNone)
		{
		TSoInetInterfaceInfo& i = info();
		if (i.iAddress.IsUnspecified() || i.iAddress.IsLoopback())
			continue;
		TBuf<64> address, gateway;
		i.iAddress.OutputWithScope(address);
		i.iDefGate.Output(gateway);
		RDebug::Print(_L("PH: [net] %S: %S gateway %S mtu %d state %d"), &i.iName, &address, &gateway, i.iMtu, (TInt)i.iState);
		++n;
		}
	s.Close();
	if (r == KErrNone && !n)
		RDebug::Printf("PH: [net] no interface has an address");
	return r;
	}

// one connection from its start to its end; ETrue = it was up
static TBool Hold(RSocketServ& aServ, TUint aIap, TBool& aFirst)
	{
	RConnection conn;
	TInt r = conn.Open(aServ);
	const TBool open = r == KErrNone;
	TBool up = EFalse;
	if (r == KErrNone)
		{
		RTimer timer;
		TRequestStatus st, late;
		TCommDbConnPref pref;
		if (aIap)
			{
			pref.SetIapId(aIap);
			pref.SetDialogPreference(ECommDbDialogPrefDoNotPrompt);
			conn.Start(pref, st);
			}
		else
			conn.Start(st);
		if (timer.CreateLocal() == KErrNone)
			{
			timer.After(late, KStartTime);
			User::WaitForRequest(st, late);
			if (st == KRequestPending)
				{
				conn.Stop();			// completes the start
				User::WaitForRequest(st);
				}
			else
				{
				timer.Cancel();
				User::WaitForRequest(late);
				}
			timer.Close();
			}
		else
			User::WaitForRequest(st);
		r = st.Int();
		up = r == KErrNone || r == KErrAlreadyExists;
		}
	if (up)
		Show(aServ);
	else
		{
		TNifProgress last;
		if (!open || conn.LastProgressError(last) != KErrNone)
			last.iStage = last.iError = 0;
		RDebug::Printf("PH: [net] no connection: %d (stage %d, error %d)", r, last.iStage, last.iError);
		}
	if (aFirst)
		{
		RProcess::Rendezvous(KErrNone);		// the next services can start; a server listens with or without a network
		aFirst = EFalse;
		}
	while (up)
		{
		TNifProgressBuf progress;
		TRequestStatus st;
		conn.ProgressNotification(progress, st);
		User::WaitForRequest(st);
		const TInt stage = progress().iStage, error = progress().iError;
		if (st == KErrNone && stage != 0 && stage != (TInt)KConnectionDown)
			continue;
		RDebug::Printf("PH: [net] the connection ended: %d (stage %d, error %d)", st.Int(), stage, error);
		break;
		}
	conn.Close();
	return up;
	}

GLDEF_C TInt E32Main()
	{
	TBuf<64> line;
	if (User::CommandLineLength() <= line.MaxLength())
		User::CommandLine(line);
	TLex lex(line);
	const TPtrC what = lex.NextToken();
	RSocketServ serv;
	TInt r = serv.Connect();
	if (r != KErrNone)
		{
		RDebug::Printf("PH: [net] no socket server: %d", r);
		return r;
		}
	if (what == _L("show"))
		{
		r = Show(serv);
		if (r != KErrNone)
			RDebug::Printf("PH: [net] no answer from TCP/IP: %d", r);
		serv.Close();
		return r;
		}
	if (what.Length() && what != _L("up"))
		{
		RDebug::Printf("PH: [net] use: phenet [up [ACCESS POINT]] | show");
		return KErrArgument;
		}
	TUint iap = 0;
	TLex(lex.NextToken()).Val(iap, EDecimal);
	TBool first = ETrue;
	TInt pause = 1;
	FOREVER
		{
		if (Hold(serv, iap, first))
			pause = 1;
		User::After(pause * 1000000);
		pause = Min(pause * 2, KPauseMax);
		}
	}

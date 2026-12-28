// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phenet.h -- what the shell's network tools share (ping, ifconfig, nslookup): sockets of the 2010 network stack, texts with printf
#ifndef PHENET_H
#define PHENET_H
#include <e32std.h>
#include <es_sock.h>
#include <in_sock.h>
#include <dnd_err.h>
#include <stdio.h>
#include <string.h>

static const char* NetError(TInt aError)
	{
	static char other[32];
	switch (aError)
		{
	case KErrPermissionDenied:	return "permission denied";
	case KErrTimedOut:			return "timed out";
	case KErrNotReady:
	case KErrNetUnreach:		return "the network cannot be reached";
	case KErrHostUnreach:		return "the host cannot be reached";
	case KErrNotFound:
	case KErrDndNameNotFound:
	case KErrDndAddrNotFound:	return "name not found";
	case KErrDndNoServers:
	case KErrDndNoRoute:		return "no answer from a name server";
	default:
		snprintf(other, sizeof other, "error %d", aError);
		return other;
		}
	}

static const char* AddrText(const TInetAddr& aAddr, char* aOut, TInt aMax)
	{
	TBuf<64> t;
	aAddr.Output(t);
	TPtr8 p((TUint8*)aOut, aMax - 1);
	p.Copy(t.Left(aMax - 1));
	aOut[p.Length()] = 0;
	return aOut;
	}

static TBool IsV4(const TInetAddr& aAddr)
	{
	return aAddr.Family() == KAfInet || aAddr.IsV4Mapped() || aAddr.IsV4Compat();
	}

static void WideName(const char* aText, TDes& aOut)
	{
	aOut.Copy(TPtrC8((const TUint8*)aText).Left(aOut.MaxLength()));
	}

// The interfaces of the stack, one call per address: each address of an interface comes as an entry of its own, those of one interface one after another.
class TInterfaces
	{
public:
	TInt Open(RSocketServ& aServ)
		{
		TInt r = iSocket.Open(aServ, KAfInet, KSockDatagram, KProtocolInetUdp);
		if (r == KErrNone && (r = iSocket.SetOpt(KSoInetEnumInterfaces, KSolInetIfCtrl)) != KErrNone)
			iSocket.Close();
		return r;
		}
	TBool Next(TPckgBuf<TSoInetInterfaceInfo>& aInfo)
		{
		return iSocket.GetOpt(KSoInetNextInterface, KSolInetIfCtrl, aInfo) == KErrNone;
		}
	void Close() { iSocket.Close(); }
private:
	RSocket iSocket;
	};
#endif

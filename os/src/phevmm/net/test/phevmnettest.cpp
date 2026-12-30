// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phevmnettest.cpp -- a guest without a guest: it loads phevmnet.dll as the monitor does and speaks Ethernet frames with it, so the
// network of virtual machines can be tested on any machine, also one without a hypervisor. The steps: the gateway's address (ARP),
// DHCP, an echo from the gateway, a name (DNS), then a page over TCP with its size and speed.
//   phevmnettest [host [port [path]]]      default: example.com 80 /      (a host may also be an address)
// An address is asked for the same page through an ordinary socket too, for the comparison of the speeds.
// A line "PH: [vmnettest] ..." for each step, at the end PASS or FAIL. The TCP here is just enough for one download without losses
// repeated: it answers every segment that comes in order and asks again (by the same answer) for one that does not.
#include <e32std.h>
#include <e32debug.h>
#include <e32math.h>
#include <es_sock.h>
#include <in_sock.h>
#include "../../phevmnet.h"

const TUint32 KNet = 0x0A4D0700, KGateway = KNet + 2, KNames = KNet + 3;
const TInt KSlots = 512;
static const TUint8 KMac[6] = { 2, 'P', 'h', 9, 9, 9 };

class TSink : public MVmNetSink
	{
public:
	TBool Frame(const TUint8* aData, TInt aLen)
		{
		const TInt next = (iHead + 1) % KSlots;
		if (next == iTail || aLen > KVmFrameMax) { ++iLost; return EFalse; }
		Mem::Copy(iData[iHead], aData, aLen);
		iLen[iHead] = aLen;
		__atomic_store_n(&iHead, next, __ATOMIC_RELEASE);
		iCome.Signal();
		return ETrue;
		}
	void Message(const TDesC8& aText) { RDebug::Printf("PH: [vmnettest] %S", &aText); }
	const TUint8* Next(TInt& aLen, TInt aMs)		// valid until the next call
		{
		if (iHeld) { iTail = (iTail + 1) % KSlots; iHeld = EFalse; }
		if (iCome.Wait(aMs * 1000) != KErrNone) return NULL;
		iHeld = ETrue;
		aLen = iLen[iTail];
		return iData[iTail];
		}
	RSemaphore iCome;
	TInt iHead, iTail, iLost;
	TBool iHeld;
	TInt iLen[KSlots];
	TUint8 iData[KSlots][KVmFrameMax];
	};

static TSink* Sink;
static MVmNet* Net;
static TUint8 Out[KVmFrameMax];
static TUint8 Gate[6];
static TUint32 Me;
static TUint16 Id;

static TUint Get16(const TUint8* p) { return p[0] << 8 | p[1]; }
static TUint32 Get32(const TUint8* p) { return (TUint32)Get16(p) << 16 | Get16(p + 2); }
static void Put16(TUint8* p, TUint v) { p[0] = (TUint8)(v >> 8); p[1] = (TUint8)v; }
static void Put32(TUint8* p, TUint32 v) { Put16(p, v >> 16); Put16(p + 2, v & 0xFFFF); }
static TUint Sum(const TUint8* p, TInt aLen, TUint32 s)
	{
	for (; aLen > 1; p += 2, aLen -= 2) s += Get16(p);
	if (aLen) s += p[0] << 8;
	while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
	return ~s & 0xFFFF;
	}

static void Ether(const TUint8* aTo, TUint aType) { Mem::Copy(Out, aTo, 6); Mem::Copy(Out + 6, KMac, 6); Put16(Out + 12, aType); }

// an IPv4 packet whose content (aLen bytes) is at Out + 34 already; the check sum of UDP and TCP covers the addresses too
static void SendIp(TUint aProto, TUint32 aTo, TInt aLen, TInt aSumAt)
	{
	static const TUint8 KAll[6] = { 255, 255, 255, 255, 255, 255 };
	Ether(aTo == 0xFFFFFFFF ? KAll : Gate, 0x0800);
	TUint8* p = Out + 14;
	Mem::FillZ(p, 20);
	p[0] = 0x45; Put16(p + 2, 20 + aLen); Put16(p + 4, ++Id); p[8] = 64; p[9] = (TUint8)aProto;
	Put32(p + 12, Me); Put32(p + 16, aTo);
	Put16(p + 10, Sum(p, 20, 0));
	Put16(p + 20 + aSumAt, 0);
	const TUint32 pseudo = aProto == 1 ? 0 : (Me >> 16) + (Me & 0xFFFF) + (aTo >> 16) + (aTo & 0xFFFF) + aProto + aLen;
	Put16(p + 20 + aSumAt, Sum(p + 20, aLen, pseudo));
	Net->Send(Out, Max(60, 34 + aLen));
	}

static void SendUdp(TUint aFrom, TUint32 aTo, TUint aPort, TInt aLen)		// the content is at Out + 42
	{
	TUint8* p = Out + 34;
	Put16(p, aFrom); Put16(p + 2, aPort); Put16(p + 4, 8 + aLen);
	SendIp(17, aTo, 8 + aLen, 6);
	}

// the next IPv4 packet of one protocol for a port (0: any): its content
static const TUint8* Ip(TUint aProto, TUint aPort, TInt& aLen, TInt aMs)
	{
	const TUint start = User::NTickCount();
	for (;;)
		{
		const TInt left = aMs - (TInt)(User::NTickCount() - start);
		TInt n;
		const TUint8* f = left > 0 ? Sink->Next(n, left) : NULL;
		if (!f) return NULL;
		if (n < 42) continue;
		if (Get16(f + 12) == 0x0806 && Get16(f + 20) == 1 && Get32(f + 38) == Me && Me)		// who has our address?
			{
			TUint8 to[6];
			Mem::Copy(to, f + 6, 6);
			const TUint32 asks = Get32(f + 28);
			Ether(to, 0x0806);
			Mem::Copy(Out + 14, f + 14, 6);
			Put16(Out + 20, 2);
			Mem::Copy(Out + 22, KMac, 6); Put32(Out + 28, Me); Mem::Copy(Out + 32, to, 6); Put32(Out + 38, asks);
			Net->Send(Out, 60);
			continue;
			}
		if (Get16(f + 12) != 0x0800 || f[23] != aProto) continue;
		const TInt head = (f[14] & 15) * 4, all = Get16(f + 16);
		if (14 + all > n || all < head || Sum(f + 14, head, 0)) { RDebug::Printf("PH: [vmnettest] a broken packet"); continue; }
		if (aPort && Get16(f + 14 + head + 2) != aPort) continue;
		aLen = all - head;
		return f + 14 + head;
		}
	}

static TBool Arp()
	{
	static const TUint8 KAll[6] = { 255, 255, 255, 255, 255, 255 }, KHead[8] = { 0, 1, 8, 0, 6, 4, 0, 1 };
	Ether(KAll, 0x0806);
	Mem::FillZ(Out + 14, 46);
	Mem::Copy(Out + 14, KHead, 8); Mem::Copy(Out + 22, KMac, 6); Put32(Out + 28, KNet + 15); Put32(Out + 38, KGateway);
	Net->Send(Out, 60);
	TInt n;
	const TUint8* f;
	while ((f = Sink->Next(n, 2000)) != NULL)
		if (n >= 42 && Get16(f + 12) == 0x0806 && Get16(f + 20) == 2 && Get32(f + 28) == KGateway) { Mem::Copy(Gate, f + 22, 6); return ETrue; }
	return EFalse;
	}

static TInt Dhcp(TUint aType, TUint32 aWanted, TUint32& aGot, TUint32& aNames)		// the answer's type
	{
	TUint8* p = Out + 42;
	Mem::FillZ(p, 300);
	p[0] = 1; p[1] = 1; p[2] = 6; Put32(p + 4, 0x50484F52);
	Mem::Copy(p + 28, KMac, 6);
	Put32(p + 236, 0x63825363);
	TInt o = 240;
	p[o++] = 53; p[o++] = 1; p[o++] = (TUint8)aType;
	if (aWanted) { p[o++] = 50; p[o++] = 4; Put32(p + o, aWanted); o += 4; }
	p[o++] = 255;
	SendUdp(68, 0xFFFFFFFF, 67, 300);
	TInt n;
	const TUint8* u = Ip(17, 68, n, 3000);
	if (!u || n < 8 + 241) return 0;
	u += 8; n -= 8;
	aGot = Get32(u + 16);
	TInt type = 0;
	for (TInt i = 240; i + 1 < n && u[i] != 255; i += u[i] ? 2 + u[i + 1] : 1)
		{
		if (u[i] == 53) type = u[i + 2];
		if (u[i] == 6) aNames = Get32(u + i + 2);
		}
	return type;
	}

static TBool Echo()
	{
	TUint8* p = Out + 34;
	Mem::Fill(p, 64, 'e');
	p[0] = 8; p[1] = 0; Put16(p + 4, 77); Put16(p + 6, 1);
	SendIp(1, KGateway, 64, 2);
	TInt n;
	const TUint8* r = Ip(1, 0, n, 2000);
	return r && n == 64 && r[0] == 0 && Get16(r + 4) == 77 && r[63] == 'e';
	}

static TUint32 Name(const TDesC8& aName)
	{
	TLex8 lex(aName);								// an address?
	TUint32 a = 0;
	TInt part = 0, i = 0;
	for (; i < 4 && lex.Val(part) == KErrNone && part >= 0 && part < 256; ++i) { a = a << 8 | part; if (i < 3 && lex.Get() != '.') break; }
	if (i == 4 && lex.Eos()) return a;
	for (TInt attempt = 0; attempt < 5; ++attempt)
		{
		TUint8* p = Out + 42;
		Mem::FillZ(p, 12);
		Put16(p, 0x4711 + attempt); p[2] = 1; p[5] = 1;
		TInt o = 12, at = o++;
		for (TInt k = 0; k < aName.Length(); ++k) if (aName[k] == '.') { p[at] = (TUint8)(o - at - 1); at = o++; } else p[o++] = aName[k];
		p[at] = (TUint8)(o - at - 1); p[o++] = 0;
		Put16(p + o, 1); Put16(p + o + 2, 1); o += 4;
		SendUdp(5353, KNames, 53, o);
		TInt n;
		const TUint8* u = Ip(17, 5353, n, 2000);
		if (!u) continue;
		u += 8; n -= 8;
		if (n < o || Get16(u) != (TUint)0x4711 + attempt) continue;
		TInt q = o;
		for (TInt answers = Get16(u + 6); answers > 0 && q + 12 <= n; --answers)
			{
			while (q < n && u[q] && u[q] < 0xC0) q += u[q] + 1;
			q += u[q] ? 2 : 1;
			const TUint type = Get16(u + q), len = Get16(u + q + 8);
			if (type == 1 && len == 4) return Get32(u + q + 10);
			q += 10 + len;
			}
		return 0;
		}
	return 0;
	}

static void SendTcp(TUint32 aTo, TUint aPort, TUint aMine, TUint32 aSeq, TUint32 aAck, TUint aFlags, TInt aLen)		// the content is at Out + 54
	{
	TUint8* p = Out + 34;
	Put16(p, aMine); Put16(p + 2, aPort); Put32(p + 4, aSeq); Put32(p + 8, aAck);
	p[12] = 5 << 4; p[13] = (TUint8)aFlags; Put16(p + 14, 0xFFFF); Put16(p + 18, 0);
	SendIp(6, aTo, 20 + aLen, 16);
	}

static TInt Page(TUint32 aTo, TUint aPort, const TDesC8& aHost, const TDesC8& aPath, TInt& aBytes, TInt& aMs)		// the HTTP status
	{
	enum { EFin = 1, ESyn = 2, ERst = 4, EPush = 8, EAck = 16 };
	const TUint mine = 40000 + Math::Random() % 20000;
	TUint32 seq = Math::Random(), ack = 0;
	TInt n, status = 0;
	aBytes = 0;
	const TUint8* t = NULL;
	for (TInt i = 0; i < 3 && !t; ++i) { SendTcp(aTo, aPort, mine, seq, 0, ESyn, 0); t = Ip(6, mine, n, 5000); }
	if (!t) return KErrTimedOut;
	if ((t[13] & (ESyn | EAck | ERst)) != (ESyn | EAck)) return KErrCouldNotConnect;
	++seq; ack = Get32(t + 4) + 1;
	SendTcp(aTo, aPort, mine, seq, ack, EAck, 0);
	TPtr8 ask(Out + 54, 1000);
	ask.Copy(_L8("GET ")); ask.Append(aPath); ask.Append(_L8(" HTTP/1.0\r\nHost: ")); ask.Append(aHost); ask.Append(_L8("\r\nConnection: close\r\n\r\n"));
	const TInt len = ask.Length();
	SendTcp(aTo, aPort, mine, seq, ack, EPush | EAck, len);
	seq += len;
	const TUint start = User::NTickCount();
	while ((t = Ip(6, mine, n, 15000)) != NULL)
		{
		const TInt head = (t[12] >> 4) * 4, data = n - head;
		const TUint8* d = t + head;
		if (t[13] & ERst) return KErrDisconnected;
		if (!data && !(t[13] & EFin)) continue;
		if (Get32(t + 4) == ack)
			{
			if (!aBytes && data > 12) { TLex8 s(TPtrC8(d + 9, 3)); s.Val(status); }
			aBytes += data;
			ack += data;
			if (t[13] & EFin) { ++ack; SendTcp(aTo, aPort, mine, seq, ack, EFin | EAck, 0); aMs = User::NTickCount() - start; return status; }
			}
		SendTcp(aTo, aPort, mine, seq, ack, EAck, 0);
		}
	return KErrTimedOut;
	}

static TInt Plain(TUint32 aTo, TUint aPort, const TDesC8& aHost, const TDesC8& aPath, TInt& aBytes, TInt& aMs)
	{
	RSocketServ ss;
	RSocket s;
	aBytes = 0; aMs = 1;
	TInt r = ss.Connect();
	if (r != KErrNone) return r;
	r = s.Open(ss, KAfInet, KSockStream, KProtocolInetTcp);
	TRequestStatus st;
	if (r == KErrNone) { TInetAddr a(aTo, aPort); s.Connect(a, st); User::WaitForRequest(st); r = st.Int(); }
	if (r == KErrNone)
		{
		TBuf8<400> ask;
		ask.Copy(_L8("GET ")); ask.Append(aPath); ask.Append(_L8(" HTTP/1.0\r\nHost: ")); ask.Append(aHost); ask.Append(_L8("\r\n\r\n"));
		s.Write(ask, st); User::WaitForRequest(st);
		const TUint start = User::NTickCount();
		TPtr8 p(Sink->iData[0], 0, sizeof(Sink->iData));
		while (st == KErrNone) { TSockXfrLength n; s.RecvOneOrMore(p, 0, st, n); User::WaitForRequest(st); if (st == KErrNone) aBytes += p.Length(); }
		aMs = User::NTickCount() - start;
		}
	s.Close(); ss.Close();
	return r;
	}

static TInt Run()
	{
	TBuf<256> line;
	if (User::CommandLineLength() <= line.MaxLength())
		User::CommandLine(line);
	TBuf8<256> line8;
	line8.Copy(line);
	TLex8 lex(line8);
	TPtrC8 host(lex.NextToken()), port(lex.NextToken()), path(lex.NextToken());
	TInt to = 80;
	if (port.Length()) { TLex8 l(port); l.Val(to); }
	if (!host.Length()) host.Set(_L8("example.com"));
	if (!path.Length()) path.Set(_L8("/"));
	Sink = new TSink;
	if (!Sink) return KErrNoMemory;
	Sink->iHead = Sink->iTail = Sink->iLost = 0;		// ("new" clears nothing here)
	Sink->iHeld = EFalse;
	if (Sink->iCome.CreateLocal(0) != KErrNone) return KErrNoMemory;
	RLibrary dll;
	TInt r = dll.Load(KPheVmNetDll);
	if (r != KErrNone) { RDebug::Printf("PH: [vmnettest] phevmnet.dll: %d", r); return r; }
	r = ((TNewVmNet)dll.Lookup(1))(Net, *Sink, NULL, 0);
	if (r != KErrNone) { RDebug::Printf("PH: [vmnettest] no network: %d", r); return r; }
	TInt bad = 0;
	const TBool arp = Arp();
	RDebug::Printf("PH: [vmnettest] gateway: %s", arp ? "ok" : "FAIL");
	TUint32 got = 0, names = 0;
	const TInt offer = Dhcp(1, 0, got, names), ok = Dhcp(3, got, got, names);
	RDebug::Printf("PH: [vmnettest] DHCP: %d %d, address %08x, names %08x: %s", offer, ok, got, names, offer == 2 && ok == 5 && got == KNet + 15 && names == KNames ? "ok" : "FAIL");
	Me = KNet + 15;
	const TBool echo = Echo();
	RDebug::Printf("PH: [vmnettest] echo: %s", echo ? "ok" : "FAIL");
	bad += !arp + !(offer == 2 && ok == 5) + !echo;
	const TUint32 a = Name(host);
	RDebug::Printf("PH: [vmnettest] name: %08x: %s", a, a ? "ok" : "FAIL");
	TInt bytes = 0, ms = 1;
	r = a ? Page(a, to, host, path, bytes, ms) : KErrNotFound;
	RDebug::Printf("PH: [vmnettest] page: status %d, %d bytes in %d ms (%d KB/s), %d frames lost here: %s", r, bytes, ms, (TInt)((TInt64)bytes * 1000 / 1024 / Max(1, ms)), Sink->iLost, r == 200 ? "ok" : "FAIL");
	bad += !a + (r != 200);
	Net->Stop();
	if (r == 200 && host[0] >= '0' && host[0] <= '9')
		{
		r = Plain(a, to, host, path, bytes, ms);
		RDebug::Printf("PH: [vmnettest] plain socket: %d, %d bytes in %d ms (%d KB/s)", r, bytes, ms, (TInt)((TInt64)bytes * 1000 / 1024 / Max(1, ms)));
		}
	dll.Close();
	RDebug::Printf("PH: [vmnettest] %s", bad ? "FAIL" : "PASS");
	return bad;
	}

TInt E32Main() { return Run(); }

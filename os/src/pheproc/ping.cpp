// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ping.cpp -- ping [-4|-6] [-c count] [-i seconds] [-s bytes] [-W seconds] host
// ICMP / ICMPv6 echo requests with their round trip times. 4 of them when no count is given; -c 0 = until Ctrl-C.
// The stack fills in the checksum (icmp_sap.cpp). Exit code: 0 = at least one answer, 1 = none, 2 = no request sent.
#include "phenet.h"
#include <hal.h>
#include <stdlib.h>

static const TInt KHeader = 8;				// type, code, checksum, id, sequence number
static const TInt KMaxData = 8192;

static TUint gRate;							// of User::FastCounter

static double Ms(TUint32 aTicks)
	{
	return aTicks * 1000.0 / gRate;
	}

static void Usage()
	{
	fprintf(stderr, "usage: ping [-4|-6] [-c count] [-i seconds] [-s bytes] [-W seconds] host\n");
	exit(2);
	}

// This device itself: no connection is needed for it
static TBool IsHere(const char* aHost)
	{
	TBuf<256> name;
	WideName(aHost, name);
	TInetAddr a;
	return name.CompareF(_L("localhost")) == 0 || (a.Input(name) == KErrNone && a.IsLoopback());
	}

// Resolves the name, or reads the address; the first address of the wanted kind
static TInt Resolve(RSocketServ& aServ, RConnection* aConnection, const char* aHost, TBool aOnly4, TBool aOnly6, TInetAddr& aAddr)
	{
	TBuf<256> name;
	WideName(aHost, name);
	RHostResolver res;
	TInt r = aConnection ? res.Open(aServ, KAfInet, KProtocolInetUdp, *aConnection) : res.Open(aServ, KAfInet, KProtocolInetUdp);
	if (r != KErrNone)
		return r;
	TNameEntry e;
	r = res.GetByName(name, e);
	while (r == KErrNone)
		{
		aAddr = TInetAddr(e().iAddr);
		const TBool v4 = IsV4(aAddr);
		if (!(aOnly4 && !v4) && !(aOnly6 && v4))
			break;
		r = res.Next(e);
		}
	res.Close();
	return r;
	}

// What arrived for us? An ICMP socket gets the ICMP packets of the whole device, each with its IP header in front.
enum TKind { EOther, EReply, EUnreachable, EExceeded };
static TKind Parse(const TDesC8& aPacket, TBool aV4, TUint aId, TUint& aSeq, TInt& aTtl, TInt& aBytes)
	{
	const TUint8* p = aPacket.Ptr();
	TInt n = aPacket.Length();
	const TInt ip = aV4 ? (n > 0 ? (p[0] & 15) * 4 : 0) : 40;
	if (n < ip + KHeader || ip < 20)
		return EOther;
	aTtl = aV4 ? p[8] : p[7];
	p += ip;
	n -= ip;
	aBytes = n;
	TKind kind = EOther;
	if (p[0] == (aV4 ? 0 : 129))
		kind = EReply;
	else if (p[0] == (aV4 ? 3 : 1))
		kind = EUnreachable;
	else if (p[0] == (aV4 ? 11 : 3))
		kind = EExceeded;
	else
		return EOther;
	if (kind != EReply)
		{
		// an error carries the beginning of the packet it is about
		p += KHeader;
		n -= KHeader;
		const TInt inner = aV4 ? (n > 0 ? (p[0] & 15) * 4 : 0) : 40;
		if (n < inner + KHeader || inner < 20 || p[inner] != (aV4 ? 8 : 128))
			return EOther;
		p += inner;
		}
	if ((TUint)(p[4] << 8 | p[5]) != aId)
		return EOther;
	aSeq = p[6] << 8 | p[7];
	return kind;
	}

int main(int argc, char** argv)
	{
	TInt count = 4, size = 56;
	double interval = 1.0, wait = 2.0;
	TBool only4 = EFalse, only6 = EFalse;
	const char* host = NULL;
	for (int i = 1; i < argc; ++i)
		{
		const char* a = argv[i];
		if (a[0] != '-')
			{
			if (host)
				Usage();
			host = a;
			continue;
			}
		if (!strcmp(a, "-4"))
			only4 = ETrue;
		else if (!strcmp(a, "-6"))
			only6 = ETrue;
		else if (a[1] && !a[2] && strchr("cisW", a[1]) && i + 1 < argc)
			{
			const double v = atof(argv[++i]);
			switch (a[1])
				{
			case 'c':	count = (TInt)v; break;
			case 'i':	interval = v; break;
			case 's':	size = (TInt)v; break;
			case 'W':	wait = v; break;
				}
			}
		else
			Usage();
		}
	if (!host || (only4 && only6) || count < 0 || count > 65535 || size < 0 || size > KMaxData || interval < 0.1 || interval > 1000 || wait < 0.1 || wait > 1000)
		Usage();
	TInt rate = 0;
	if (HAL::Get(HAL::EFastCounterFrequency, rate) != KErrNone || rate <= 0)
		return 2;
	gRate = rate;

	RSocketServ serv;
	TInt r = serv.Connect();
	// A name starts the default connection by being looked up. A plain address starts nothing: the stack then knows no way and refuses every request
	RConnection connection;
	const TBool here = IsHere(host);
	if (r == KErrNone && !here)
		{
		r = connection.Open(serv);
		if (r == KErrNone)
			r = connection.Start();
		if (r != KErrNone)
			{
			fprintf(stderr, "ping: no connection (error %d)\n", r);
			return 2;
			}
		}
	TInetAddr to;
	if (r == KErrNone)
		r = Resolve(serv, here ? NULL : &connection, host, only4, only6, to);
	if (r != KErrNone)
		{
		fprintf(stderr, "ping: %s: %s\n", host, NetError(r));
		return 2;
		}
	const TBool v4 = IsV4(to);
	RSocket s;
	const TUint protocol = v4 ? KProtocolInetIcmp : KProtocolInet6Icmp;
	r = here ? s.Open(serv, KAfInet, KSockDatagram, protocol) : s.Open(serv, KAfInet, KSockDatagram, protocol, connection);
	RTimer timer;
	if (r == KErrNone)
		r = timer.CreateLocal();
	TUint8* const memory = (TUint8*)malloc(2 * (KMaxData + 128));
	if (r != KErrNone || !memory)
		{
		fprintf(stderr, "ping: %s\n", NetError(r != KErrNone ? r : KErrNoMemory));
		return 2;
		}
	TPtr8 out(memory, KMaxData + 128);
	TPtr8 in(memory + KMaxData + 128, KMaxData + 128);
	to.SetPort(0);
	char text[72];
	printf("PING %s (%s): %d data bytes\n", host, AddrText(to, text, sizeof text), size);
	fflush(stdout);

	const TUint id = (TUint)RProcess().Id() & 0xffff;
	TInt sent = 0, received = 0;
	double least = 1e9, most = 0, sum = 0;
	TInetAddr from;
	TRequestStatus got, late;
	s.RecvFrom(in, from, KIpHeaderIncluded, got);
	for (TUint seq = 0; count == 0 || seq < (TUint)count; ++seq)
		{
		out.SetLength(KHeader + size);
		out[0] = v4 ? 8 : 128;
		out[1] = out[2] = out[3] = 0;
		out[4] = id >> 8;
		out[5] = id & 255;
		out[6] = (seq >> 8) & 255;
		out[7] = seq & 255;
		for (TInt i = 0; i < size; ++i)
			out[KHeader + i] = (TUint8)i;
		TRequestStatus written;
		const TUint32 start = User::FastCounter();
		s.SendTo(out, to, 0, written);
		// The stack takes the request only when it knows the way: for an address of the own network not before a device answers for it.
		timer.After(late, (TInt)(wait * 1e6));
		User::WaitForRequest(written, late);
		if (written == KRequestPending)
			{
			s.CancelSend();
			User::WaitForRequest(written);
			printf("icmp_seq=%u: nobody answers for this address\n", seq);
			fflush(stdout);
			++sent;
			continue;
			}
		timer.Cancel();
		User::WaitForRequest(late);
		TBool open = ETrue;			// this request has no answer yet
		if (written != KErrNone)
			{
			printf("%s: %s\n", text, NetError(written.Int()));
			open = EFalse;
			}
		else
			++sent;
		// Until the next request is due; the last one waits for its answer only. Late answers to earlier requests count as well.
		const TBool last = count != 0 && seq + 1 == (TUint)count;
		if (!(last && !open))
			{
			timer.After(late, (TInt)((last || (interval < wait && open && interval >= 1.0 && sent == 1) ? wait : interval) * 1e6));
			for (;;)
				{
				User::WaitForRequest(got, late);
				if (got == KRequestPending)
					break;
				const TUint32 end = User::FastCounter();
				if (got != KErrNone)
					{
					timer.Cancel();
					User::WaitForRequest(late);
					fprintf(stderr, "ping: %s\n", NetError(got.Int()));
					return received ? 0 : 1;
					}
				TUint which = 0;
				TInt ttl = 0, bytes = 0;
				const TKind kind = Parse(in, v4, id, which, ttl, bytes);
				if (kind != EOther)
					{
					char who[72];
					AddrText(from, who, sizeof who);
					const TBool ours = which == (seq & 0xffff);
					if (kind == EReply && ours && open)
						{
						const double ms = Ms(end - start);
						++received;
						sum += ms;
						least = Min(least, ms);
						most = Max(most, ms);
						printf("%d bytes from %s: icmp_seq=%u ttl=%d time=%.1f ms\n", bytes, who, which, ttl, ms);
						}
					else if (kind == EReply)
						printf("%d bytes from %s: icmp_seq=%u ttl=%d (%s)\n", bytes, who, which, ttl, ours ? "again" : "late");
					else
						printf("from %s: icmp_seq=%u %s\n", who, which, kind == EExceeded ? "too many hops" : "the destination cannot be reached");
					fflush(stdout);
					if (ours)
						open = EFalse;
					}
				s.RecvFrom(in, from, KIpHeaderIncluded, got);
				if (last && !open)
					{
					timer.Cancel();
					User::WaitForRequest(late);
					break;
					}
				}
			}
		if (open)
			printf("icmp_seq=%u: no answer\n", seq);
		fflush(stdout);
		}
	s.CancelRecv();
	User::WaitForRequest(got);
	printf("--- %s: %d sent, %d received, %d%% lost\n", host, sent, received, sent ? (sent - received) * 100 / sent : 100);
	if (received)
		printf("round trip min/avg/max = %.1f/%.1f/%.1f ms\n", least, sum / received, most);
	s.Close();
	timer.Close();
	serv.Close();
	free(memory);
	return received ? 0 : (sent ? 1 : 2);
	}

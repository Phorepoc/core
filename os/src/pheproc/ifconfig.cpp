// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ifconfig.cpp -- ifconfig [-a] [interface]: the network interfaces with their addresses, gateway and name servers. It only shows them; the
// connections themselves are set in the Control Panel. Without -a the loopback and interfaces without an address are left out.
#include "phenet.h"

static void Line(const char* aWhat, const TInetAddr& aAddr)
	{
	char t[72];
	if (!aAddr.IsUnspecified() && aAddr.Family() != KAFUnspec)
		printf("        %s %s\n", aWhat, AddrText(aAddr, t, sizeof t));
	}

// the number of one bits at the front of a mask
static TInt Prefix(const TInetAddr& aMask, TBool aV4)
	{
	TInt n = 0;
	if (aV4)
		{
		for (TUint32 m = aMask.Address(); m & 0x80000000u; m <<= 1)
			++n;
		return n;
		}
	const TIp6Addr& a = aMask.Ip6Address();
	while (n < 128 && (a.u.iAddr8[n / 8] & (0x80 >> (n % 8))))
		++n;
	return n;
	}

// The stack gives a complete address (from DHCP, or fixed) without a mask; the network it belongs to is the route that leads to it without a gateway.
static TInt PrefixFromRoutes(RSocketServ& aServ, const TInetAddr& aAddr, TBool aV4)
	{
	RSocket s;
	if (s.Open(aServ, KAfInet, KSockDatagram, KProtocolInetUdp) != KErrNone)
		return 0;
	TInt best = 0;
	if (s.SetOpt(KSoInetEnumRoutes, KSolInetRtCtrl) == KErrNone)
		{
		TInetAddr addr(aAddr);
		TPckgBuf<TSoInetRouteInfo> route;
		while (s.GetOpt(KSoInetNextRoute, KSolInetRtCtrl, route) == KErrNone)
			{
			const TSoInetRouteInfo& i = route();
			const TBool direct = i.iGateway.IsUnspecified() || i.iGateway.Family() == KAFUnspec;
			if (!direct || IsV4(i.iDstAddr) != aV4)
				continue;
			const TInt n = Prefix(i.iNetMask, aV4);
			if (n <= best || n >= (aV4 ? 32 : 128))
				continue;
			TBool in = ETrue;
			if (aV4)
				in = ((addr.Address() ^ i.iDstAddr.Address()) >> (32 - n)) == 0;
			else
				for (TInt b = 0; b < n && in; ++b)
					in = !((addr.Ip6Address().u.iAddr8[b / 8] ^ i.iDstAddr.Ip6Address().u.iAddr8[b / 8]) & (0x80 >> (b % 8)));
			if (in)
				best = n;
			}
		}
	s.Close();
	return best;
	}

int main(int argc, char** argv)
	{
	TBool all = EFalse;
	const char* only = NULL;
	for (int i = 1; i < argc; ++i)
		{
		if (!strcmp(argv[i], "-a"))
			all = ETrue;
		else if (argv[i][0] != '-' && !only)
			only = argv[i];
		else
			{
			fprintf(stderr, "usage: ifconfig [-a] [interface]\n");
			return 2;
			}
		}
	RSocketServ serv;
	TInterfaces list;
	TInt r = serv.Connect();
	if (r == KErrNone)
		r = list.Open(serv);
	if (r != KErrNone)
		{
		fprintf(stderr, "ifconfig: %s\n", NetError(r));
		return 1;
		}
	TPckgBuf<TSoInetInterfaceInfo>* const info = new TPckgBuf<TSoInetInterfaceInfo>;
	if (!info)
		return 1;
	TBuf<256> wanted;
	if (only)
		WideName(only, wanted);
	TName shown;
	TInt n = 0;
	while (list.Next(*info))
		{
		const TSoInetInterfaceInfo& i = (*info)();
		const TBool none = i.iAddress.IsUnspecified() || i.iAddress.Family() == KAFUnspec;
		if (i.iName.Length() == 0 || (only ? i.iName.CompareF(wanted) != 0 : !all && (none || i.iAddress.IsLoopback())))
			continue;
		if (n == 0 || i.iName != shown)
			{
			shown = i.iName;
			TBuf8<128> name;
			name.Copy(i.iName.Left(127));
			static const char* const KState[] = { "pending", "up", "busy", "down" };
			printf("%s%s: %s  mtu %d", n ? "\n" : "", (const char*)name.PtrZ(), (TUint)i.iState < 4 ? KState[i.iState] : "?", i.iMtu);
			if (i.iSpeedMetric > 0)
				printf("  speed %d kbit/s", i.iSpeedMetric);
			printf("\n");
			// SSockAddr (family, port), then the bytes of the hardware address
			const TInt at = sizeof(SSockAddr);
			if (i.iHwAddr.Length() >= at + 6)
				{
				TInt any = 0;
				for (TInt b = 0; b < 6; ++b)
					any |= i.iHwAddr[at + b];
				if (any)
					printf("        ether %02x:%02x:%02x:%02x:%02x:%02x\n", i.iHwAddr[at], i.iHwAddr[at + 1], i.iHwAddr[at + 2],
						i.iHwAddr[at + 3], i.iHwAddr[at + 4], i.iHwAddr[at + 5]);
				}
			}
		++n;
		if (none)
			continue;
		const TBool v4 = IsV4(i.iAddress);
		char a[72];
		TInt prefix = Prefix(i.iNetMask, v4);
		if (prefix == 0 || prefix == (v4 ? 32 : 128))
			prefix = PrefixFromRoutes(serv, i.iAddress, v4);
		printf("        %s %s", v4 ? "inet" : "inet6", AddrText(i.iAddress, a, sizeof a));
		if (prefix)
			printf("/%d", prefix);
		printf("\n");
		if (v4)
			Line("broadcast", i.iBrdAddr);
		Line("gateway", i.iDefGate);
		Line("name server", i.iNameSer1);
		Line("name server", i.iNameSer2);
		}
	list.Close();
	serv.Close();
	delete info;
	if (n == 0)
		{
		fprintf(stderr, only ? "ifconfig: %s: no such interface\n" : "ifconfig: no connection\n", only);
		return 1;
		}
	return 0;
	}

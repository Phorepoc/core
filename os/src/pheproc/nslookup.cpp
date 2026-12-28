// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// nslookup.cpp -- nslookup name|address...: the addresses of a name, or the name of an address, as every program of the device gets them
// (the system's resolver with its name servers).
#include "phenet.h"

static void Servers(RSocketServ& aServ)
	{
	TInterfaces list;
	TPckgBuf<TSoInetInterfaceInfo>* const info = new TPckgBuf<TSoInetInterfaceInfo>;
	if (info && list.Open(aServ) == KErrNone)
		{
		TInetAddr shown[8];
		TInt n = 0;
		while (list.Next(*info))
			{
			const TInetAddr* const both[2] = { &(*info)().iNameSer1, &(*info)().iNameSer2 };
			for (TInt k = 0; k < 2; ++k)
				{
				if (both[k]->IsUnspecified() || both[k]->Family() == KAFUnspec)
					continue;
				TInt i = 0;
				while (i < n && !shown[i].Match(*both[k]))
					++i;
				if (i < n || n == 8)
					continue;
				shown[n++] = *both[k];
				char t[72];
				printf("name server: %s\n", AddrText(*both[k], t, sizeof t));
				}
			}
		list.Close();
		}
	delete info;
	}

int main(int argc, char** argv)
	{
	if (argc < 2 || argv[1][0] == '-')
		{
		fprintf(stderr, "usage: nslookup name|address...\n");
		return 2;
		}
	RSocketServ serv;
	RHostResolver res;
	TInt r = serv.Connect();
	if (r == KErrNone)
		r = res.Open(serv, KAfInet, KProtocolInetUdp);
	if (r != KErrNone)
		{
		fprintf(stderr, "nslookup: %s\n", NetError(r));
		return 1;
		}
	int rc = 0;
	for (int i = 1; i < argc; ++i)
		{
		TBuf<256> name;
		WideName(argv[i], name);
		TNameEntry e;
		TInetAddr addr;
		const TBool number = addr.Input(name) == KErrNone;
		r = number ? res.GetByAddress(addr, e) : res.GetByName(name, e);
		if (i == 1)
			Servers(serv);			// (after the question: it is what brings the connection up)
		if (r != KErrNone)
			{
			fprintf(stderr, "%s: %s\n", argv[i], NetError(r));
			rc = 1;
			}
		while (r == KErrNone)
			{
			TBuf8<257> t;
			char a[72];
			t.Copy(e().iName.Left(256));
			if (number)
				printf("%s: %s\n", argv[i], (const char*)t.PtrZ());
			else
				printf("%s: %s\n", (const char*)t.PtrZ(), AddrText(TInetAddr(e().iAddr), a, sizeof a));
			r = res.Next(e);
			}
		fflush(stdout);
		}
	res.Close();
	serv.Close();
	return rc;
	}

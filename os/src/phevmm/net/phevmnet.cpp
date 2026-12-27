// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phevmnet.cpp -- the network of a virtual machine: libslirp (os/third_party/libslirp) translates between the guest's
// Ethernet frames and ordinary sockets of this system, so a guest reaches what a program here could reach and needs no
// address of its own. The guest sees 10.77.7.0/24: itself .15 (by DHCP), the way out .2, the name server .3 (not the usual 10.0.2.0/24:
// an emulated PC is often in that network itself).
// One thread owns libslirp. The monitor's threads only put frames into a ring and complete a request of that thread when it sleeps:
// eselect(), the C library's select() that waits for requests too. The guest does not reach servers on this machine's 127.0.0.1.
#include <e32std.h>
#include <e32math.h>
#include <e32debug.h>
#include <es_sock.h>
#include <in_sock.h>
#include <in_iface.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/aeselect.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../phevmnet.h"
#include "libslirp.h"

const TInt KNetStack = 0x10000;
const TInt KRingSize = 0x40000;				// frames from the guest, each behind its length (2 bytes)
const TInt KMaxPolls = 256;
const uint32_t KWaitForever = ~(uint32_t)0;	// libslirp's UINT32_MAX

static MVmNetSink* Messages;

// ---- what the C side (libslirp) asks for

extern "C" void phe_slirp_log(const char* aLevel, const char* aFormat, ...)
	{
	char b[200];
	va_list a;
	va_start(a, aFormat); vsnprintf(b, sizeof(b), aFormat, a); va_end(a);
	TBuf8<240> t;
	t.Format(_L8("network %s: %s"), aLevel, b);
	if (Messages) Messages->Message(t);
	}

extern "C" void phe_slirp_fatal(const char* aWhat, const char* aFile, int aLine)
	{
	phe_slirp_log("error", "%s (%s:%d)", aWhat, aFile, aLine);
	User::Panic(_L("phevmnet"), aLine);
	for (;;) {}
	}

extern "C" uint32_t phe_slirp_random(void) { return Math::Random(); }

// the name server of the first interface that is up and has one
static TUint32 NameServer()
	{
	RSocketServ ss;
	RSocket s;
	TUint32 found = 0;
	if (ss.Connect() != KErrNone) return 0;
	if (s.Open(ss, KAfInet, KSockDatagram, KProtocolInetUdp) == KErrNone)
		{
		TPckgBuf<TSoInetInterfaceInfo> info;
		if (s.SetOpt(KSoInetEnumInterfaces, KSolInetIfCtrl) == KErrNone)
			while (!found && s.GetOpt(KSoInetNextInterface, KSolInetIfCtrl, info) == KErrNone)
				{
				const TInetAddr* n[2] = { &info().iNameSer1, &info().iNameSer2 };
				for (TInt i = 0; i < 2 && !found && info().iState == EIfUp; ++i)
					{
					TInetAddr a(*n[i]);
					if (a.Family() == KAfInet6 && a.IsV4Mapped()) a.ConvertToV4();
					if (a.Family() == KAfInet && a.Address() != 0) found = a.Address();
					}
				}
		s.Close();
		}
	ss.Close();
	return found;
	}

// This device's connection to the network. A guest that asks for a name while nothing is connected starts the default connection, as a
// program of this system does (the system asks the user when no default is chosen); it is held until the machine ends. The guest repeats
// its question, so nothing waits here.
class TOnline
	{
public:
	TOnline(TRequestStatus& aStatus) : iStatus(aStatus), iOpen(EFalse), iWaits(EFalse), iTried(EFalse), iAt(0) {}
	TBool Waits() const { return iWaits; }
	void Check()
		{
		if (!iWaits || iStatus == KRequestPending) return;
		User::WaitForRequest(iStatus);
		iWaits = EFalse;
		phe_slirp_log("note", "connection of this device: %d", iStatus.Int());
		if (iStatus.Int() != KErrNone) Close();
		}
	void Want()
		{
		if (iWaits || (iTried && User::NTickCount() - iAt < 30000)) return;
		Close();									// (one that broke down since)
		iAt = User::NTickCount();
		iTried = ETrue;
		if (iServer.Connect() != KErrNone) return;
		if (iConnection.Open(iServer) != KErrNone) { iServer.Close(); return; }
		iOpen = ETrue;
		iConnection.Start(iStatus);
		iWaits = ETrue;
		}
	void Close()
		{
		if (!iOpen) return;
		if (iWaits) { iConnection.Stop(); User::WaitForRequest(iStatus); }		// (ends the start that still waits)
		iConnection.Close();
		iServer.Close();
		iWaits = iOpen = EFalse;
		}
private:
	RSocketServ iServer;
	RConnection iConnection;
	TRequestStatus& iStatus;
	TBool iOpen, iWaits, iTried;
	TUint iAt;
	};
static TOnline* Online;							// (made and used by the network thread)

extern "C" int get_dns_addr(struct in_addr* aAddr, uint16_t* aPort)
	{
	static TUint32 last;							// (one thread asks; a second old is young enough)
	static TUint at;
	const TUint now = User::NTickCount();
	if (!last || now - at > 1000) { last = NameServer(); at = now; }
	if (!last && Online) Online->Want();
	aAddr->s_addr = htonl(last);
	*aPort = htons(53);
	return last ? 0 : -1;
	}
extern "C" int get_dns6_addr(struct in6_addr*, uint16_t*, uint32_t*) { return -1; }		// the guest has IPv4 only

// ---- the thread

class CVmNet : public MVmNet
	{
public:
	CVmNet(MVmNetSink& aSink) : iSink(aSink) {}
	TInt Start(const TVmForward* aForwards, TInt aCount);
	void Send(const TUint8* aData, TInt aLen);
	void Stop();
private:
	static TInt Thread(TAny* aSelf) { ((CVmNet*)aSelf)->Run(); return KErrNone; }
	void Run();
	void Wake() { if (__atomic_exchange_n(&iAsleep, 0u, __ATOMIC_SEQ_CST)) { TRequestStatus* s = &iWait[0]; iThread.RequestComplete(s, KErrNone); } }
	void FromGuest();
	void Close();
	static slirp_ssize_t ToGuest(const void* aData, size_t aLen, void* aSelf)
		{ ((CVmNet*)aSelf)->iSink.Frame((const TUint8*)aData, (TInt)aLen); return (slirp_ssize_t)aLen; }		// (TCP repeats what was lost)
	static void GuestError(const char* aText, void*) { phe_slirp_log("guest", "%s", aText); }
	static int64_t ClockNs(void* aSelf) { return (int64_t)((CVmNet*)aSelf)->Ms() * 1000000; }
	static void* NewTimer(SlirpTimerId aId, void* aOpaque, void* aSelf);
	static void FreeTimer(void* aTimer, void*) { ((TTimer*)aTimer)->iUsed = EFalse; }
	static void SetTimer(void* aTimer, int64_t aAtMs, void*) { ((TTimer*)aTimer)->iAt = aAtMs; }
	static void Ignore(int, void*) {}
	static void Notify(void*) {}
	static int AddPoll(slirp_os_socket aFd, int aEvents, void* aSelf);
	static int Events(int aIndex, void* aSelf);
	TInt64 Ms()
		{
		const TUint32 t = User::NTickCount();
		iMs += (TUint32)(t - iTick);
		iTick = t;
		return iMs;
		}
private:
	struct TTimer { TBool iUsed; SlirpTimerId iId; void* iOpaque; int64_t iAt; };	// iAt < 0: not set
	MVmNetSink& iSink;
	RThread iThread;
	Slirp* iSlirp;
	TRequestStatus iWait[2];					// Wake(), the connection
	volatile TUint32 iAsleep;
	volatile TUint32 iStop;
	RFastLock iLock;							// the ring
	TBool iLockOpen;
	TUint8* iRing;
	TInt iHead, iTail;
	TInt iLost;
	TTimer iTimers[SLIRP_TIMER_NUM];
	TInt64 iMs;
	TUint32 iTick;
	int iFds[KMaxPolls];
	int iCount, iMax;
	fd_set iRead, iWrite, iExcept;
	TUint8 iFrame[KVmFrameMax + 4];
	};

void* CVmNet::NewTimer(SlirpTimerId aId, void* aOpaque, void* aSelf)
	{
	TTimer& t = ((CVmNet*)aSelf)->iTimers[aId];
	t.iUsed = ETrue; t.iId = aId; t.iOpaque = aOpaque; t.iAt = -1;
	return &t;
	}

int CVmNet::AddPoll(slirp_os_socket aFd, int aEvents, void* aSelf)
	{
	CVmNet* n = (CVmNet*)aSelf;
	if (n->iCount == KMaxPolls || aFd < 0 || aFd >= FD_SETSIZE) return -1;
	if (aEvents & SLIRP_POLL_IN) FD_SET(aFd, &n->iRead);
	if (aEvents & SLIRP_POLL_OUT) FD_SET(aFd, &n->iWrite);
	if (aEvents & SLIRP_POLL_PRI) FD_SET(aFd, &n->iExcept);
	if (aFd > n->iMax) n->iMax = aFd;
	n->iFds[n->iCount] = aFd;
	return n->iCount++;
	}

int CVmNet::Events(int aIndex, void* aSelf)
	{
	CVmNet* n = (CVmNet*)aSelf;
	if (aIndex < 0 || aIndex >= n->iCount) return 0;
	const int fd = n->iFds[aIndex];
	return (FD_ISSET(fd, &n->iRead) ? SLIRP_POLL_IN : 0) | (FD_ISSET(fd, &n->iWrite) ? SLIRP_POLL_OUT : 0) | (FD_ISSET(fd, &n->iExcept) ? SLIRP_POLL_PRI : 0);
	}

void CVmNet::Close()
	{
	if (iSlirp) slirp_cleanup(iSlirp);
	if (iLockOpen) iLock.Close();
	User::Free(iRing);
	delete this;
	}

TInt CVmNet::Start(const TVmForward* aForwards, TInt aCount)
	{
	iTick = User::NTickCount();
	iRing = (TUint8*)User::Alloc(KRingSize);
	TInt r = iRing ? iLock.CreateLocal() : KErrNoMemory;
	iLockOpen = r == KErrNone;
	if (r == KErrNone)
		{
		static SlirpCb cb;
		cb.send_packet = &ToGuest;
		cb.guest_error = &GuestError;
		cb.clock_get_ns = &ClockNs;
		cb.timer_new_opaque = &NewTimer;
		cb.timer_free = &FreeTimer;
		cb.timer_mod = &SetTimer;
		cb.notify = &Notify;
		cb.register_poll_socket = &Ignore;
		cb.unregister_poll_socket = &Ignore;
		SlirpConfig c;
		memset(&c, 0, sizeof(c));
		c.version = 6;
		c.in_enabled = true;
		c.vnetwork.s_addr = htonl(0x0A4D0700);
		c.vnetmask.s_addr = htonl(0xFFFFFF00);
		c.vhost.s_addr = htonl(0x0A4D0702);
		c.vdhcp_start.s_addr = htonl(0x0A4D070F);
		c.vnameserver.s_addr = htonl(0x0A4D0703);
		c.vhostname = "machine";
		c.disable_host_loopback = true;
		iSlirp = slirp_new(&c, &cb, this);
		if (!iSlirp) r = KErrGeneral;
		}
	for (TInt i = 0; i < aCount && r == KErrNone; ++i)
		{
		struct in_addr host, guest;
		host.s_addr = htonl(INADDR_LOOPBACK);
		guest.s_addr = htonl(0x0A4D070F);
		if (slirp_add_hostfwd(iSlirp, 0, host, aForwards[i].iHost, guest, aForwards[i].iGuest) < 0)
			phe_slirp_log("warning", "port %d is not free (%d)", aForwards[i].iHost, errno);
		}
	if (r == KErrNone) r = iThread.Create(_L("vmnet"), &Thread, KNetStack, NULL, this);
	if (r != KErrNone) { Close(); return r; }
	iThread.Resume();
	return KErrNone;
	}

void CVmNet::Stop()
	{
	TRequestStatus s;
	iThread.Logon(s);
	__atomic_store_n(&iStop, 1u, __ATOMIC_SEQ_CST);
	Wake();
	User::WaitForRequest(s);
	iThread.Close();
	if (iLost) phe_slirp_log("note", "%d frames of the guest were lost", iLost);
	Close();
	}

void CVmNet::Send(const TUint8* aData, TInt aLen)
	{
	if (aLen < 14 || aLen > KVmFrameMax) return;
	iLock.Wait();
	TInt used = iHead - iTail;
	if (used < 0) used += KRingSize;
	const TBool fits = used + aLen + 2 < KRingSize;
	if (fits)
		{
		const TUint8 len[2] = { (TUint8)aLen, (TUint8)(aLen >> 8) };
		TInt h = iHead;
		for (TInt part = 0; part < 2; ++part)
			{
			const TUint8* p = part ? aData : len;
			for (TInt n = part ? aLen : 2; n > 0; )
				{
				const TInt k = Min(n, KRingSize - h);
				memcpy(iRing + h, p, k);
				p += k; n -= k; h += k;
				if (h == KRingSize) h = 0;
				}
			}
		iHead = h;
		}
	else ++iLost;
	iLock.Signal();
	Wake();
	}

void CVmNet::FromGuest()
	{
	for (TInt i = 0; i < 256; ++i)				// (then the sockets have their turn)
		{
		TInt len = 0;
		iLock.Wait();
		if (iTail != iHead)
			{
			TInt t = iTail;
			len = iRing[t] | iRing[(t + 1) % KRingSize] << 8;
			t = (t + 2) % KRingSize;
			const TInt k = Min(len, KRingSize - t);
			memcpy(iFrame, iRing + t, k);
			memcpy(iFrame + k, iRing, len - k);
			iTail = (t + len) % KRingSize;
			}
		iLock.Signal();
		if (!len) return;
		slirp_input(iSlirp, iFrame, len);
		}
	}

void CVmNet::Run()
	{
	TOnline online(iWait[1]);
	Online = &online;
	while (!iStop)
		{
		FromGuest();
		FD_ZERO(&iRead); FD_ZERO(&iWrite); FD_ZERO(&iExcept);
		iCount = 0;
		iMax = -1;
		uint32_t wait = KWaitForever;
		slirp_pollfds_fill_socket(iSlirp, &wait, &AddPoll, this);
		for (TInt i = 0; i < SLIRP_TIMER_NUM; ++i)
			{
			const TTimer& t = iTimers[i];
			if (!t.iUsed || t.iAt < 0) continue;
			const int64_t left = t.iAt - Ms();
			if (left < (int64_t)wait) wait = left > 0 ? (uint32_t)left : 0;
			}
		// asleep first, then the last look at the ring: a frame that comes in between completes the request
		iWait[0] = KRequestPending;
		__atomic_store_n(&iAsleep, 1u, __ATOMIC_SEQ_CST);
		iLock.Wait();
		if (iHead != iTail) wait = 0;
		iLock.Signal();
		struct timeval tv;
		tv.tv_sec = wait / 1000; tv.tv_usec = (wait % 1000) * 1000;
		const int n = iStop ? 0 : eselect(iMax + 1, &iRead, &iWrite, &iExcept, wait == KWaitForever ? NULL : &tv, online.Waits() ? 2 : 1, iWait);
		// eselect() counts the signals of its own requests only: that of a completed one of ours is still to be taken
		if (!__atomic_exchange_n(&iAsleep, 0u, __ATOMIC_SEQ_CST)) User::WaitForRequest(iWait[0]);
		online.Check();
		if (n <= 0) { FD_ZERO(&iRead); FD_ZERO(&iWrite); FD_ZERO(&iExcept); }
		if (n < 0) User::After(10000);			// (a socket went away: not a loop without rest)
		slirp_pollfds_poll(iSlirp, n < 0, &Events, this);
		for (TInt i = 0; i < SLIRP_TIMER_NUM; ++i)
			{
			TTimer& t = iTimers[i];
			if (t.iUsed && t.iAt >= 0 && t.iAt <= Ms()) { t.iAt = -1; slirp_handle_timer(iSlirp, t.iId, t.iOpaque); }
			}
		}
	Online = NULL;
	online.Close();
	}

EXPORT_C TInt NewVmNet(MVmNet*& aNet, MVmNetSink& aSink, const TVmForward* aForwards, TInt aCount)
	{
	aNet = NULL;
	Messages = &aSink;
	void* p = User::AllocZ(sizeof(CVmNet));
	if (!p) return KErrNoMemory;
	CVmNet* n = new (p) CVmNet(aSink);
	const TInt r = n->Start(aForwards, aCount);
	if (r == KErrNone) aNet = n;
	return r;
	}

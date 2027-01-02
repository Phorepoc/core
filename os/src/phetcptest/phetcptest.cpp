// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phetcptest.cpp -- how fast TCP is, in each direction, and what it costs the processors.
//   phetcptest [CONNECTIONS [KB [PORT]]]	waits on port 5201 for that many connections (default 4), one after the other; KB = the
//											receive and send window of the TCP stack, 0 = as the stack sets them
//   phetcptest many SECONDS [PORT]			any number of connections at once; the other computer says per connection what happens (Serve())
//   phetcptest loop						a connection to this computer itself: its windows and its speed
//   phetcptest conn [stop]				the first access point that is up: every notification of RConnection is asked for and cancelled; stop = it
//											goes down at the end
//
// The other computer connects and sends one letter: 'S' = it goes on sending until it closes, 'R' = it receives for ten seconds, 'P' = every
// byte comes back at once (the round trip, seen by the other computer). Nothing is written to a disk. The load comes from the kernel's times
// of all threads; the idle threads (Null...) are what the processors did not do.
// SO_RCVBUF and SO_SNDBUF are kept by ESOCK and never reach TCP; the stack's own options do.

#include <e32std.h>
#include <e32debug.h>
#include <e32svr.h>
#include <hal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>
#include <es_enum.h>
#include <es_sock.h>
#include <pthread.h>
#include <in_sock.h>
#include <sys/socket.h>

static const int KThreads = 1024, KTop = 6, KBuffer = 64 * 1024;
struct TOne
	{
	TUint64 iId;
	TInt64 iUs;
	};
static TOne gBefore[KThreads], gAfter[KThreads];
static char gBuffer[KBuffer];

static int Times(TOne* aOut)
	{
	int n = 0;
	TFindThread f(_L("*"));
	TFullName name;
	while (n < KThreads && f.Next(name) == KErrNone)
		{
		RThread t;
		if (t.Open(f) != KErrNone)
			continue;
		TTimeIntervalMicroSeconds us;
		if (t.GetCpuTime(us) == KErrNone)
			{
			aOut[n].iId = t.Id().Id();
			aOut[n++].iUs = us.Int64();
			}
		t.Close();
		}
	return n;
	}

static void Report(const char* aWhat, TInt64 aBytes, TUint aMs, int aBefore, int aAfter)
	{
	TInt cpus = 1;
	HAL::Get(HALData::ENumCpus, cpus);
	TInt64 work = 0, idle = 0;
	for (int i = 0; i < aAfter; ++i)
		{
		for (int j = 0; j < aBefore; ++j)
			if (gBefore[j].iId == gAfter[i].iId)
				{
				gAfter[i].iUs -= gBefore[j].iUs;
				break;
				}
		RThread t;
		TBool null = EFalse;
		if (t.Open(TThreadId(gAfter[i].iId)) == KErrNone)
			{
			null = t.Name().Left(4) == _L("Null");
			t.Close();
			}
		if (null)
			{
			idle += gAfter[i].iUs;
			gAfter[i].iUs = 0;
			}
		else
			work += gAfter[i].iUs;
		}
	if (aMs == 0)
		aMs = 1;
	char line[200];
	snprintf(line, sizeof(line), "%s: %lld KB in %u ms = %lld kbit/s; %d processors, %lld ms of work, %lld ms idle", aWhat, (long long)(aBytes / 1024), aMs,
			 (long long)(aBytes * 8 / aMs), cpus, (long long)(work / 1000), (long long)(idle / 1000));
	RDebug::Printf("PH: [tcptest] %s", line);
	puts(line);
	for (int k = 0; k < KTop; ++k)
		{
		int best = 0;
		for (int i = 1; i < aAfter; ++i)
			if (gAfter[i].iUs > gAfter[best].iUs)
				best = i;
		if (gAfter[best].iUs < 10000)
			break;
		RThread t;
		TBuf8<80> name;
		if (t.Open(TThreadId(gAfter[best].iId)) == KErrNone)
			{
			name.Copy(t.FullName().Right(80));
			t.Close();
			}
		name.ZeroTerminate();
		snprintf(line, sizeof(line), "  %5lld ms  %s", (long long)(gAfter[best].iUs / 1000), (const char*)name.Ptr());
		RDebug::Printf("PH: [tcptest] %s", line);
		puts(line);
		gAfter[best].iUs = 0;
		}
	}

static void Windows(int aSocket, const char* aWhat)
	{
	int rcv = -1, snd = -1;
	socklen_t len = sizeof(rcv);
	getsockopt(aSocket, IPPROTO_TCP, KSoTcpRecvWinSize, &rcv, &len);
	len = sizeof(snd);
	getsockopt(aSocket, IPPROTO_TCP, KSoTcpSendWinSize, &snd, &len);
	RDebug::Printf("PH: [tcptest] %s: receive window %d, send window %d", aWhat, rcv, snd);
	}

static int Listen(int aPort, int aQueue)
	{
	int on = 1;
	struct sockaddr_in me;
	memset(&me, 0, sizeof(me));
	me.sin_family = AF_INET;
	me.sin_port = htons(aPort);
	const int s = socket(AF_INET, SOCK_STREAM, 0);
	if (s >= 0)
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	if (s >= 0 && bind(s, (struct sockaddr*)&me, sizeof(me)) == 0 && listen(s, aQueue) == 0)
		return s;
	RDebug::Printf("PH: [tcptest] port %d: error %d", aPort, errno);
	return -1;
	}

static int ReadAll(int aSocket, void* aTo, int aBytes)
	{
	int n = 0;
	for (ssize_t r; n < aBytes && (r = read(aSocket, (char*)aTo + n, aBytes - n)) > 0;)
		n += r;
	return n;
	}

// The contents of a transfer: the same sequence at both ends, four bytes at a time
struct TSequence
	{
	TUint32 iState;
	TSequence(TUint32 aSeed) : iState(aSeed * 2654435761u + 1) {}
	TUint32 Next()
		{
		iState ^= iState << 13;
		iState ^= iState >> 17;
		return iState ^= iState << 5;
		}
	};

static volatile int gOpen, gDone, gBad, gTotalKb;
static volatile bool gEnd;
static pthread_mutex_t gLock = PTHREAD_MUTEX_INITIALIZER;

static void Count(volatile int& aWhat, int aBy)
	{
	pthread_mutex_lock(&gLock);
	aWhat += aBy;
	pthread_mutex_unlock(&gLock);
	}

// One connection: a letter and two numbers from the other computer.
//   U seed bytes		it sends so many, they are compared here, the answer is a line of text
//   H seconds bytes	the same with seed 0, but nothing is read for so long
//   D seed bytes		so many are sent to it, it compares
//   R ms 0				for so long everything is sent that goes
static void* Serve(void* aSocket)
	{
	const int s = (int)(long)aSocket, KChunk = 32 * 1024;
	struct
		{
		TUint32 iWhat, iA, iB;
		} ask;
	TUint32* const buffer = (TUint32*)malloc(KChunk);
	Count(gOpen, 1);
	if (buffer && ReadAll(s, &ask, sizeof(ask)) == (int)sizeof(ask))
		{
		TUint32 done = 0, bad = ~0u;
		const TUint start = User::NTickCount();
		TSequence p(ask.iWhat == 'H' ? 0 : ask.iA);
		if (ask.iWhat == 'U' || ask.iWhat == 'H')
			{
			if (ask.iWhat == 'H')
				sleep(ask.iA);
			while (done < ask.iB)
				{
				const int want = Min((TUint32)KChunk, ask.iB - done), n = ReadAll(s, buffer, want);
				for (int i = 0; i < n / 4; ++i)
					if (buffer[i] != p.Next() && bad == ~0u)
						bad = done + i * 4;
				done += n;
				Count(gTotalKb, n / 1024);
				if (n != want)
					break;
				}
			char line[80];
			const int n = snprintf(line, sizeof(line), "%u bytes, %s %u\n", (unsigned)done, bad == ~0u && done == ask.iB ? "good" : "BAD at", bad == ~0u ? (unsigned)done : (unsigned)bad);
			if (write(s, line, n) != n || bad != ~0u || done != ask.iB)
				Count(gBad, 1);
			}
		else
			{
			while (ask.iWhat == 'R' ? User::NTickCount() - start < ask.iA : done < ask.iB)
				{
				const int n = ask.iWhat == 'R' ? KChunk : Min((TUint32)KChunk, ask.iB - done);
				if (ask.iWhat != 'R')
					for (int i = 0; i < n / 4; ++i)
						buffer[i] = p.Next();
				int out = 0;
				for (ssize_t w; out < n && (w = write(s, (char*)buffer + out, n - out)) > 0;)
					out += w;
				done += out;
				Count(gTotalKb, out / 1024);
				if (out != n)
					{
					RDebug::Printf("PH: [tcptest] sending ended after %u bytes, error %d", done, errno);
					Count(gBad, 1);
					break;
					}
				}
			shutdown(s, SHUT_WR);
			char c;
			while (read(s, &c, 1) > 0)				// until the other end has everything and closes
				;
			}
		RDebug::Printf("PH: [tcptest] %c: %u bytes in %u ms%s", ask.iWhat, done, User::NTickCount() - start, bad == ~0u ? "" : ", WRONG CONTENTS");
		}
	else
		{
		RDebug::Printf("PH: [tcptest] no request%s", buffer ? "" : ": no memory");
		Count(gBad, 1);
		}
	free(buffer);
	close(s);
	Count(gOpen, -1);
	Count(gDone, 1);
	return 0;
	}

static void* Accept(void* aListening)
	{
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	for (int errors = 0; !gEnd && errors < 50;)
		{
		const int c = accept((int)(long)aListening, 0, 0);
		pthread_t t;
		int r = 0;
		if (c < 0 || (r = pthread_create(&t, &a, Serve, (void*)(long)c)) != 0)
			{
			RDebug::Printf("PH: [tcptest] accept %d, thread %d, error %d", c, r, errno);
			if (c >= 0)
				close(c);
			++errors;
			usleep(200000);
			}
		}
	return 0;
	}

static int FreeKb()
	{
	TInt bytes = 0;
	HAL::Get(HAL::EMemoryRAMFree, bytes);
	return (TUint)bytes / 1024;
	}

static int Many(int aSeconds, int aPort)
	{
	const int s = Listen(aPort, 100);
	if (s < 0)
		return 1;
	pthread_t t;
	if (pthread_create(&t, 0, Accept, (void*)(long)s) != 0)
		return 1;
	Windows(s, "the listening socket");
	RDebug::Printf("PH: [tcptest] many: port %d, %d s, free %d KB", aPort, aSeconds, FreeKb());
	printf("many: port %d for %d s\n", aPort, aSeconds);
	fflush(stdout);
	for (int i = 0, last = -1; i < aSeconds; ++i)
		{
		sleep(1);
		const int now = gOpen * 1000 + gDone + gTotalKb;
		if (now != last || i % 10 == 9)				// nothing changed: every ten seconds is enough
			RDebug::Printf("PH: [tcptest] %d s: open %d, done %d, bad %d, %d KB, free %d KB", i + 1, gOpen, gDone, gBad, gTotalKb, FreeKb());
		last = now;
		}
	gEnd = true;
	RDebug::Printf("PH: [tcptest] many: end, done %d, bad %d, free %d KB", gDone, gBad, FreeKb());
	return 0;
	}

static void* LoopSend(void*)
	{
	struct sockaddr_in to;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(5299);
	to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	const int c = socket(AF_INET, SOCK_STREAM, 0);
	Windows(c, "a new socket");
	if (connect(c, (struct sockaddr*)&to, sizeof(to)) < 0)
		RDebug::Printf("PH: [tcptest] loop: connect, error %d", errno);
	Windows(c, "loop, the calling end");
	static char data[32 * 1024];
	for (const TUint start = User::NTickCount(); User::NTickCount() - start < 5000 && write(c, data, sizeof(data)) > 0;)
		;
	close(c);
	return 0;
	}

static int Loop()
	{
	const int s = Listen(5299, 1);
	pthread_t t;
	if (s < 0 || pthread_create(&t, 0, LoopSend, 0) != 0)
		return 1;
	const int c = accept(s, 0, 0);
	Windows(c, "loop, the called end");
	TInt64 bytes = 0;
	const TUint start = User::NTickCount();
	for (ssize_t n; (n = read(c, gBuffer, KBuffer)) > 0;)
		bytes += n;
	RDebug::Printf("PH: [tcptest] loop: %d KB in %u ms", (TInt)(bytes / 1024), User::NTickCount() - start);
	close(c);
	close(s);
	return 0;
	}

// a cancelled request must complete; the connection monitor waits for that without a limit (CActive::Cancel())
static int Cancelled(const char* aWhat, TRequestStatus& aStatus)
	{
	RTimer timer;
	TRequestStatus late;
	timer.CreateLocal();
	timer.After(late, 3000000);
	User::WaitForRequest(aStatus, late);
	const TInt r = aStatus.Int();
	if (r == KRequestPending)
		RDebug::Printf("PH: [tcptest] conn: %s: does not end", aWhat);
	else
		{
		RDebug::Printf("PH: [tcptest] conn: %s: cancelled, %d", aWhat, r);
		timer.Cancel();
		User::WaitForRequest(late);
		}
	timer.Close();
	return r == KErrCancel ? 0 : 1;
	}

static int Conn(TBool aStop)
	{
	RSocketServ server;
	RConnection c;
	TUint n = 0;
	TPckgBuf<TConnectionInfo> info;
	TInt r = server.Connect();
	if (r == KErrNone)
		r = c.Open(server);
	if (r == KErrNone)
		r = c.EnumerateConnections(n);
	if (r == KErrNone)
		r = n ? c.GetConnectionInfo(1, info) : KErrNotReady;
	if (r == KErrNone)
		r = c.Attach(info, RConnection::EAttachTypeMonitor);
	RDebug::Printf("PH: [tcptest] conn: %u access points are up, the first is %u (%d)", n, info().iIapId, r);
	if (r != KErrNone)
		return 1;
	TRequestStatus s;
	TUint up = 0, down = 0;
	TPckg<TUint> sent(up), received(down);
	TBool active = EFalse;
	TPckg<TBool> activity(active);
	TNifProgressBuf progress;
	c.DataReceivedNotificationRequest(TUint(1000000000), received, s);
	c.DataReceivedNotificationCancel();
	int bad = Cancelled("bytes received", s);
	c.DataSentNotificationRequest(TUint(1000000000), sent, s);
	c.DataSentNotificationCancel();
	bad += Cancelled("bytes sent", s);
	c.IsConnectionActiveRequest(10, activity, s);
	c.IsConnectionActiveCancel();
	bad += Cancelled("activity", s);
	c.ProgressNotification(progress, s);
	c.CancelProgressNotification();
	bad += Cancelled("progress", s);
	c.Close();
	if (aStop)
		{
		r = c.Open(server);
		if (r == KErrNone)
			r = c.Attach(info, RConnection::EAttachTypeNormal);
		if (r == KErrNone)
			r = c.Stop(RConnection::EStopAuthoritative);
		RDebug::Printf("PH: [tcptest] conn: stopped, %d", r);
		bad += r != KErrNone;
		c.Close();
		}
	server.Close();
	RDebug::Printf("PH: [tcptest] conn: %s", bad ? "FAIL" : "PASS");
	return bad;
	}

int main(int argc, char** argv)
	{
	if (argc > 1 && strcmp(argv[1], "conn") == 0)
		return Conn(argc > 2);
	if (argc > 2 && strcmp(argv[1], "many") == 0)
		return Many(atoi(argv[2]), argc > 3 ? atoi(argv[3]) : 5201);
	if (argc > 1 && strcmp(argv[1], "loop") == 0)
		return Loop();
	int left = argc > 1 ? atoi(argv[1]) : 4, on = 1;
	const int window = argc > 2 ? atoi(argv[2]) * 1024 : 0;
	struct sockaddr_in me;
	memset(&me, 0, sizeof(me));
	me.sin_family = AF_INET;
	me.sin_port = htons(argc > 3 ? atoi(argv[3]) : 5201);
	const int s = socket(AF_INET, SOCK_STREAM, 0);
	if (s >= 0)
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	if (s >= 0 && window)				// before listen(): the window scale is agreed on when the connection starts
		RDebug::Printf("PH: [tcptest] windows of %d bytes: receive %d, send %d", window, setsockopt(s, IPPROTO_TCP, KSoTcpRecvWinSize, &window, sizeof(window)),
					   setsockopt(s, IPPROTO_TCP, KSoTcpSendWinSize, &window, sizeof(window)));
	if (s < 0 || bind(s, (struct sockaddr*)&me, sizeof(me)) < 0 || listen(s, 2) < 0)
		{
		perror("phetcptest");
		return 1;
		}
	RDebug::Printf("PH: [tcptest] waiting on port %d", ntohs(me.sin_port));
	printf("waiting on port %d\n", ntohs(me.sin_port));
	fflush(stdout);
	for (; left > 0; --left)
		{
		const int c = accept(s, 0, 0);
		char what = 0;
		if (c < 0 || read(c, &what, 1) != 1)
			{
			if (c >= 0)
				close(c);
			continue;
			}
		Windows(c, "this connection");
		TInt64 bytes = 0;
		const int before = Times(gBefore);
		const TUint start = User::NTickCount();
		if (what == 'S')
			{
			for (ssize_t n; (n = read(c, gBuffer, KBuffer)) > 0;)
				bytes += n;
			}
		else if (what == 'P')
			{
			on = 1;
			setsockopt(c, IPPROTO_TCP, KSoTcpNoDelay, &on, sizeof(on));
			for (ssize_t n; (n = read(c, gBuffer, KBuffer)) > 0 && write(c, gBuffer, n) == n;)
				bytes += n;
			}
		else
			{
			for (ssize_t n; User::NTickCount() - start < 10000 && (n = write(c, gBuffer, KBuffer)) > 0;)
				bytes += n;
			}
		const TUint ms = User::NTickCount() - start;
		const int after = Times(gAfter);
		close(c);
		Report(what == 'S' ? "received" : what == 'P' ? "echoed" : "sent", bytes, ms, before, after);
		fflush(stdout);
		}
	close(s);
	return 0;
	}

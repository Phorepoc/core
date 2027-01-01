// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phelibctest.cpp -- a boot test of functions of the C library that ported programs rely on: clock_gettime(), pthread_once(), the stack a thread
// gets when it asks for nothing, IPv6 addresses from getaddrinfo(). Prints "PH: [libctest] ..." and at the end "PASS" or the number of faults.
#define SYMBIAN_OE_POSIX_SIGNALS 1					// <signal.h> hides the functions without it
#include <e32std.h>
#include <e32debug.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <limits.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/select.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

static int gFail;
#define SAY(ok, ...) do { const bool good = (ok); if (!good) gFail++; RDebug::Printf(good ? "PH: [libctest] ok" : "PH: [libctest] FAULT"); \
	RDebug::Printf("PH: [libctest]   " __VA_ARGS__); } while (0)

static long long Ns(const timespec& t)
	{
	return (long long)t.tv_sec * 1000000000 + t.tv_nsec;
	}

static void Clocks()
	{
	timespec a, b, m0, m1;
	timeval tv;
	const int r = clock_gettime(CLOCK_REALTIME, &a);
	gettimeofday(&tv, NULL);
	const long long apart = ((long long)tv.tv_sec * 1000000 + tv.tv_usec) - Ns(a) / 1000;
	SAY(r == 0 && a.tv_nsec >= 0 && a.tv_nsec < 1000000000 && apart > -20000 && apart < 20000, "realtime: %d, %d s %d ns, gettimeofday %d us later",
		r, (int)a.tv_sec, (int)a.tv_nsec, (int)apart);
	const int m = clock_gettime(CLOCK_MONOTONIC, &m0);
	usleep(300000);
	clock_gettime(CLOCK_MONOTONIC, &m1);
	clock_gettime(CLOCK_REALTIME, &b);
	const int ms = (int)((Ns(m1) - Ns(m0)) / 1000000), real = (int)((Ns(b) - Ns(a)) / 1000000);
	SAY(m == 0 && ms >= 295 && ms < 400 && real >= 295 && real < 420, "monotonic: %d, %d s after the start; 300 ms are %d ms, on the realtime clock %d ms",
		m, (int)m0.tv_sec, ms, real);
	bool back = false;
	for (int i = 0; i < 200000; ++i)
		{
		clock_gettime(CLOCK_MONOTONIC, &m1);
		if (Ns(m1) < Ns(m0))
			back = true;
		m0 = m1;
		}
	SAY(!back, "monotonic: never back in 200000 calls");
	timespec res = { 9, 9 };
	const int g = clock_getres(CLOCK_MONOTONIC, &res);
	SAY(g == 0 && res.tv_sec == 0 && res.tv_nsec == 1000000, "resolution %d ns", (int)res.tv_nsec);
	}

static pthread_once_t gOuter = PTHREAD_ONCE_INIT, gInner = PTHREAD_ONCE_INIT, gLeaves = PTHREAD_ONCE_INIT, gShared = PTHREAD_ONCE_INIT;
static int gInnerRuns, gLeaveRuns, gSharedRuns;

static void InnerRoutine()
	{
	gInnerRuns++;
	}

static void* InnerThread(void*)
	{
	pthread_once(&gInner, InnerRoutine);
	return NULL;
	}

static void OuterRoutine()										// what std::async(...).get() does
	{
	pthread_t t;
	if (pthread_create(&t, NULL, InnerThread, NULL) == 0)
		pthread_join(t, NULL);
	}

static void* OuterThread(void*)
	{
	pthread_once(&gOuter, OuterRoutine);
	return NULL;
	}

static void LeavingRoutine()
	{
	if (++gLeaveRuns == 1)
		User::Leave(KErrGeneral);
	}

static void SharedRoutine()
	{
	usleep(100000);
	gSharedRuns++;
	}

static void* SharedThread(void* aSeen)
	{
	pthread_once(&gShared, SharedRoutine);
	*(int*)aSeen = gSharedRuns;
	return NULL;
	}

static void Once()
	{
	pthread_t t[6];
	int seen[6] = { 0 };
	for (int i = 0; i < 6; ++i)
		pthread_create(&t[i], NULL, SharedThread, &seen[i]);
	bool all = true;
	for (int i = 0; i < 6; ++i)
		{
		pthread_join(t[i], NULL);
		all = all && seen[i] == 1;
		}
	SAY(all && gSharedRuns == 1, "once: 6 threads, %d run, nobody went on before its end", gSharedRuns);
	TRAPD(r, pthread_once(&gLeaves, LeavingRoutine));
	const int again = pthread_once(&gLeaves, LeavingRoutine);
	pthread_once(&gLeaves, LeavingRoutine);
	SAY(r == KErrGeneral && again == 0 && gLeaveRuns == 2, "once: a routine that leaves (%d) runs again, %d runs", r, gLeaveRuns);
	if (pthread_create(&t[0], NULL, OuterThread, NULL) != 0)
		{
		SAY(false, "once: no thread");
		return;
		}
	for (int i = 0; i < 30 && gOuter != 2; ++i)					// it hung for ever in the old one: do not wait for the thread itself
		usleep(100000);
	SAY(gInnerRuns == 1 && gOuter == 2, "once: a routine that waits for a thread which calls it too, state %d", (int)gOuter);
	}

static void* DeepThread(void*)
	{
	volatile char a[sizeof(void*) == 8 && sizeof(long) == 8 ? 100000 : 5000];
	for (unsigned i = 0; i < sizeof a; i += 512)
		a[sizeof a - 1 - i] = 1;
	return (void*)(sizeof a);
	}

static void Stack()
	{
	pthread_t t;
	void* got = NULL;
	RDebug::Printf("PH: [libctest] a thread's own stack (no line after this one: too small)");
	pthread_create(&t, NULL, DeepThread, NULL);
	pthread_join(t, &got);
	SAY(got != NULL, "stack: %d bytes used by a thread without attributes", (int)(TInt)got);
	}

static void Names(const char* aName, int aFamily, const char* aWant)
	{
	addrinfo hints;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = aFamily;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* list = NULL;
	const int r = getaddrinfo(aName, NULL, &hints, &list);
	bool found = false;
	char text[64] = "";
	int n = 0;
	for (addrinfo* a = list; a; a = a->ai_next, ++n)
		{
		if (a->ai_family != AF_INET6)
			continue;
		getnameinfo(a->ai_addr, a->ai_addrlen, text, sizeof text, NULL, 0, NI_NUMERICHOST);
		RDebug::Printf("PH: [libctest]   %s: %s, length %d", aName, text, (int)a->ai_addrlen);
		found = found || strcmp(text, aWant) == 0;
		}
	SAY(r == 0 && found, "getaddrinfo(%s): %d, %d addresses, %s expected", aName, r, n, aWant);
	if (list)
		freeaddrinfo(list);
	}

// a path longer than a file name of this system can be (256): an error, and the program goes on. Each call has a thread of its own, so that a
// panic is a line in the report and not the end of it.
static char gLong[400], gWork[1200];
static const char* const KCalls[] = { "open", "creat", "stat", "lstat", "access", "mkdir", "rmdir", "unlink", "rename (from)", "rename (to)", "chdir",
	"opendir", "fopen", "realpath", "readlink", "symlink", "chmod", "utimes", "mkfifo", "bind", "connect", "truncate" };

static TInt LongCall(TAny* aWhich)
	{
	struct stat st;
	int r = 0;
	errno = 0;
	switch ((TInt)(TIntPtr)aWhich)
		{
	case 0: r = open(gLong, O_RDONLY); break;
	case 1: r = creat(gLong, 0600); break;
	case 2: r = stat(gLong, &st); break;
	case 3: r = lstat(gLong, &st); break;
	case 4: r = access(gLong, R_OK); break;
	case 5: r = mkdir(gLong, 0700); break;
	case 6: r = rmdir(gLong); break;
	case 7: r = unlink(gLong); break;
	case 8: r = rename(gLong, "c:/data/x"); break;
	case 9: r = rename("c:/data/x", gLong); break;
	case 10: r = chdir(gLong); break;
	case 11: r = opendir(gLong) ? 0 : -1; break;
	case 12: r = fopen(gLong, "r") ? 0 : -1; break;
	case 13: r = realpath(gLong, gWork) ? 0 : -1; break;
	case 14: r = readlink(gLong, gWork, sizeof gWork); break;
	case 15: r = symlink("c:/data/x", gLong); break;
	case 16: r = chmod(gLong, 0600); break;
	case 17: r = utimes(gLong, NULL); break;
	case 18: r = mkfifo(gLong, 0600); break;
	case 19: case 20:
		{
		struct { sockaddr_un un; char more[400]; } a;
		memset(&a, 0, sizeof a);
		a.un.sun_family = AF_UNIX;
		strcpy(a.un.sun_path, gLong);
		const int f = socket(AF_UNIX, SOCK_STREAM, 0);
		r = (TInt)(TIntPtr)aWhich == 19 ? bind(f, (sockaddr*)&a, sizeof a) : connect(f, (sockaddr*)&a, sizeof a);
		break;
		}
	case 21: r = truncate(gLong, 0); break;
		}
	return r < 0 ? errno : -1;
	}

static void LongPaths()
	{
	strcpy(gLong, "c:/data/");
	memset(gLong + 8, 'n', 300);
	for (TUint i = 0; i < sizeof KCalls / sizeof KCalls[0]; ++i)
		{
		RThread t;
		TBuf<16> name;
		name.Format(_L("long%d"), i);
		if (t.Create(name, LongCall, 0x8000, NULL, (TAny*)(TIntPtr)i) != KErrNone)
			continue;
		TRequestStatus s;
		t.Logon(s);
		const TBool jit = User::JustInTime();
		User::SetJustInTime(EFalse);
		t.Resume();
		User::WaitForRequest(s);
		User::SetJustInTime(jit);
		const TInt reason = t.ExitReason();
		TBuf8<16> cat;
		cat.Copy(t.ExitCategory());
		SAY(t.ExitType() == EExitKill && reason > 0, "%s of 308 characters: %s %d", KCalls[i], t.ExitType() == EExitPanic ? (const char*)cat.PtrZ() : "errno", reason);
		t.Close();
		}
	}

// the flags of send() and recv(), between two sockets of the device itself
static int gStream;

static TInt SendSlowly(TAny*)
	{
	User::After(200000);
	send(gStream, "abc", 3, MSG_NOSIGNAL);
	User::After(300000);
	send(gStream, "defgh", 5, MSG_NOSIGNAL);
	return 0;
	}

// sendmsg() and recvmsg(): several pieces, an empty datagram, control data
static void Messages(int aIn, int aOut, const sockaddr* aAt, socklen_t aLength, const char* aWhat)
	{
	char one[4] = "one", two[8] = "and two", a[2], b[32], control[64];
	iovec out[2] = { { one, 3 }, { two, 7 } }, in[2] = { { a, sizeof a }, { b, sizeof b } };
	msghdr m;
	memset(&m, 0, sizeof m);
	m.msg_name = (void*)aAt;
	m.msg_namelen = aLength;
	m.msg_iov = out;
	m.msg_iovlen = 2;
	const int s = sendmsg(aOut, &m, 0);
	int e = errno;
	m.msg_iovlen = 0;
	errno = 0;
	const int empty = sendmsg(aOut, &m, 0);
	const int ee = errno;
	memset(control, 0x5a, sizeof control);
	memset(b, 0, sizeof b);
	msghdr r;
	memset(&r, 0, sizeof r);
	r.msg_iov = in;
	r.msg_iovlen = 2;
	r.msg_control = control;
	r.msg_controllen = sizeof control;
	r.msg_flags = 0x7f;
	const int n = recvmsg(aIn, &r, 0);
	SAY(s == 10 && n == 10 && !memcmp(a, "on", 2) && !memcmp(b, "eand two", 8), "%s: sendmsg: %d errno %d, recvmsg: %d", aWhat, s, e, n);
	SAY(r.msg_controllen == 0 && r.msg_flags == 0 && !CMSG_FIRSTHDR(&r), "%s: control data %d, flags %x", aWhat, (int)r.msg_controllen, r.msg_flags);
	fd_set set;
	FD_ZERO(&set);
	FD_SET(aIn, &set);
	timeval wait = { 2, 0 };
	const int ready = select(aIn + 1, &set, NULL, NULL, &wait);
	const int none = ready == 1 ? recvmsg(aIn, &r, 0) : -2;
	SAY(empty == 0 && none == 0, "%s: an empty datagram: %d errno %d, arrived %d", aWhat, empty, ee, none);
	// a descriptor cannot be passed: an error, not silence
	cmsghdr* c = (cmsghdr*)control;
	c->cmsg_len = CMSG_LEN(sizeof(int));
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	*(int*)CMSG_DATA(c) = aIn;
	m.msg_iovlen = 1;
	m.msg_control = control;
	m.msg_controllen = CMSG_SPACE(sizeof(int));
	errno = 0;
	const int passed = sendmsg(aOut, &m, 0);
	e = errno;
	SAY(passed == -1 && e == EOPNOTSUPP, "%s: a descriptor to pass: %d errno %d", aWhat, passed, e);
	}

static void Flags()
	{
	sockaddr_in at;
	memset(&at, 0, sizeof at);
	at.sin_family = AF_INET;
	at.sin_port = htons(18011);
	at.sin_addr.s_addr = htonl(0x7f000001);
	char text[32];

	const int in = socket(AF_INET, SOCK_DGRAM, 0), out = socket(AF_INET, SOCK_DGRAM, 0);
	const int b = bind(in, (const sockaddr*)&at, sizeof at);
	timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	errno = 0;
	int n = recv(in, text, sizeof text, MSG_DONTWAIT);
	int e = errno;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	SAY(b == 0 && n == -1 && e == EAGAIN && Ns(t1) - Ns(t0) < 100000000, "recv(MSG_DONTWAIT), nothing there: %d errno %d, %d ms", n, e, (int)((Ns(t1) - Ns(t0)) / 1000000));
	errno = 0;
	const int s1 = sendto(out, "datagram", 8, MSG_NOSIGNAL, (const sockaddr*)&at, sizeof at);
	e = errno;
	fd_set set;
	FD_ZERO(&set);
	FD_SET(in, &set);
	timeval wait = { 3, 0 };
	const int ready = select(in + 1, &set, NULL, NULL, &wait);
	memset(text, 0, sizeof text);
	const int p = ready == 1 ? recv(in, text, sizeof text, MSG_PEEK) : -1;
	n = ready == 1 ? recv(in, text, sizeof text, MSG_DONTWAIT) : -1;
	SAY(s1 == 8 && p == 8 && n == 8 && !memcmp(text, "datagram", 8), "sendto(MSG_NOSIGNAL): %d errno %d, arrived: peek %d, recv %d", s1, e, p, n);
	const int s2 = sendto(out, "two", 3, MSG_DONTWAIT | MSG_NOSIGNAL, (const sockaddr*)&at, sizeof at);
	n = s2 == 3 ? recv(in, text, sizeof text, 0) : -1;
	SAY(s2 == 3 && n == 3 && !memcmp(text, "two", 3), "sendto(MSG_DONTWAIT): %d, arrived %d", s2, n);
	Messages(in, out, (const sockaddr*)&at, sizeof at, "network");
	close(in);
	close(out);

	const int door = socket(AF_INET, SOCK_STREAM, 0);
	gStream = socket(AF_INET, SOCK_STREAM, 0);
	const int l = bind(door, (const sockaddr*)&at, sizeof at) || listen(door, 1) || connect(gStream, (const sockaddr*)&at, sizeof at);
	const int one = l == 0 ? accept(door, NULL, NULL) : -1;
	SAY(one >= 0, "a stream to ourselves: %d errno %d", one, one < 0 ? errno : 0);
	if (one >= 0)
		{
		RThread t;
		if (t.Create(_L("slow"), SendSlowly, 0x8000, NULL, NULL) == KErrNone)
			{
			TRequestStatus s;
			t.Logon(s);
			t.Resume();
			memset(text, 0, sizeof text);
			n = recv(one, text, 8, MSG_WAITALL);
			SAY(n == 8 && !memcmp(text, "abcdefgh", 8), "recv(MSG_WAITALL): %d bytes '%s'", n, text);
			User::WaitForRequest(s);
			t.Close();
			}
		// nobody reads: the calls take what there is room for and never wait
		static char block[20000];
		int all = 0, calls = 0, longest = 0;
		for (e = 0; e == 0 && calls < 2000; ++calls)
			{
			clock_gettime(CLOCK_MONOTONIC, &t0);
			errno = 0;
			n = send(gStream, block, sizeof block, MSG_DONTWAIT | MSG_NOSIGNAL);
			e = n < 0 ? errno : 0;
			clock_gettime(CLOCK_MONOTONIC, &t1);
			longest = Max(longest, (int)((Ns(t1) - Ns(t0)) / 1000000));
			all += n > 0 ? n : 0;
			}
		SAY(e == EAGAIN && all > 0 && longest < 400, "send(MSG_DONTWAIT) until it is full: %d bytes in %d calls, errno %d, longest %d ms", all, calls, e, longest);
		close(one);
		}
	close(gStream);
	close(door);
	}

// two ends of one stream; the port is free again when both are closed
static bool Pair(int aPort, int& aHere, int& aThere)
	{
	sockaddr_in at;
	memset(&at, 0, sizeof at);
	at.sin_family = AF_INET;
	at.sin_port = htons(aPort);
	at.sin_addr.s_addr = htonl(0x7f000001);
	const int door = socket(AF_INET, SOCK_STREAM, 0);
	aHere = socket(AF_INET, SOCK_STREAM, 0);
	const int l = bind(door, (const sockaddr*)&at, sizeof at) || listen(door, 1) || connect(aHere, (const sockaddr*)&at, sizeof at);
	aThere = l == 0 ? accept(door, NULL, NULL) : -1;
	close(door);
	return aThere >= 0;
	}

// How a stream ends: after shutdown(SHUT_WR) the other side reads all there was and then the end, and can still answer; a reset (the
// other side closes and has not read everything) is an error and no end
static void Ends()
	{
	static char block[16384];
	int here, there, n, e;
	if (!Pair(18012, here, there))
		{
		SAY(false, "a stream to ourselves: errno %d", errno);
		return;
		}
	int sent = 0, got = 0;
	for (int i = 0; i < 2; ++i)
		if ((n = send(here, block, sizeof block / 2, 0)) > 0)
			sent += n;
	const int half = shutdown(here, SHUT_WR);
	while ((n = recv(there, block, sizeof block, 0)) > 0)
		got += n;
	e = n < 0 ? errno : 0;
	const int answer = send(there, "answer", 6, 0);
	close(there);
	char text[8] = "";
	const int heard = recv(here, text, sizeof text, MSG_WAITALL);
	SAY(half == 0 && got == sent && sent == sizeof block && n == 0 && answer == 6 && heard == 6 && !memcmp(text, "answer", 6),
		"shutdown(SHUT_WR) %d: %d bytes sent, %d arrived, then %d errno %d; the answer: %d sent, %d arrived", half, sent, got, n, e, answer, heard);
	close(here);

	if (!Pair(18013, here, there))
		{
		SAY(false, "a second stream to ourselves: errno %d", errno);
		return;
		}
	n = send(here, "never read", 10, 0);
	usleep(300000);
	close(there);
	errno = 0;
	const int r = recv(here, text, sizeof text, 0);
	e = errno;
	SAY(n == 10 && r == -1 && e == ECONNRESET, "the other side closes without reading: recv() %d errno %d (want -1 and %d)", r, e, ECONNRESET);
	close(here);
	}

// fcntl(F_SETFL) on a file: the usual "flags | O_APPEND", and back
static void FileFlags()
	{
	const char* const name = "C:\\libctest.flg";
	const int f = open(name, O_CREAT | O_TRUNC | O_RDWR, 0600);
	const int g = open(name, O_RDWR);
	const int was = fcntl(f, F_GETFL, 0);
	const int r = fcntl(f, F_SETFL, was | O_APPEND);
	const int on = fcntl(f, F_GETFL, 0);
	write(f, "one", 3);
	fsync(f);
	lseek(g, 0, SEEK_END);
	write(g, "two", 3);
	fsync(g);
	write(f, "three", 5);
	fsync(f);
	char text[16];
	memset(text, 0, sizeof text);
	lseek(g, 0, SEEK_SET);
	const int n = read(g, text, sizeof text - 1);
	SAY(r == 0 && (on & O_APPEND) && (on & O_ACCMODE) == O_RDWR && n == 11 && !strcmp(text, "onetwothree"), "F_SETFL(flags | O_APPEND): %d, flags %x, %d bytes '%s'", r, on, n, text);
	fcntl(f, F_SETFL, was);
	const int off = fcntl(f, F_GETFL, 0);
	lseek(f, 0, SEEK_SET);
	write(f, "ONE", 3);
	fsync(f);
	lseek(g, 0, SEEK_SET);
	memset(text, 0, sizeof text);
	read(g, text, sizeof text - 1);
	SAY(!(off & O_APPEND) && !strcmp(text, "ONEtwothree"), "F_SETFL without O_APPEND: flags %x, '%s'", off, text);
	close(f);
	close(g);
	unlink(name);
	}

// select() on pipes: data, the end (the writer has closed: before the call and during it), a healthy and a broken way out
static int PipeReady(int aFd, bool aWrite, bool aExcept)
	{
	fd_set s, x;
	FD_ZERO(&s);
	FD_ZERO(&x);
	FD_SET(aFd, &s);
	FD_SET(aFd, &x);
	timeval t = { 2, 0 };
	const int r = select(aFd + 1, aWrite ? NULL : &s, aWrite ? &s : NULL, aExcept ? &x : NULL, &t);
	return r > 0 && FD_ISSET(aFd, &s) ? 1 : 0;
	}

static void* CloseLater(void* aFd)
	{
	usleep(300000);
	close(*(int*)aFd);
	return NULL;
	}

static void Pipes()
	{
	int p[2];
	char b[8];
	if (pipe(p) != 0)
		{
		SAY(false, "pipe: errno %d", errno);
		return;
		}
	SAY(PipeReady(p[1], true, false) == 1 && PipeReady(p[1], true, true) == 1, "select: an empty pipe can be written to");
	const int put = write(p[1], "abc", 3);
	SAY(PipeReady(p[0], false, false) == 1, "select: %d bytes in a pipe can be read", put);
	const int got = read(p[0], b, sizeof b);
	pthread_t closer;
	pthread_create(&closer, NULL, CloseLater, &p[1]);
	int ready = PipeReady(p[0], false, false);
	pthread_join(closer, NULL);
	int end = ready ? read(p[0], b, sizeof b) : -1;
	SAY(got == 3 && ready == 1 && end == 0, "select: the writer closes while we wait: %d, read %d", ready, end);
	ready = PipeReady(p[0], false, false);
	end = ready ? read(p[0], b, sizeof b) : -1;
	SAY(ready == 1 && end == 0, "select: the writer had closed before: %d, read %d", ready, end);
	close(p[0]);
	if (pipe(p) == 0)
		{
		close(p[0]);
		SAY(PipeReady(p[1], true, false) == 1, "select: a pipe without a reader");
		close(p[1]);
		}
	}

// a folder and its entries: the mode of stat() and fstat(), a file number that is not 0 (= deleted, for ported programs)
static void Folders()
	{
	mkdir("C:/phelibctest.d", 0700);
	close(open("C:/phelibctest.d/a b", O_CREAT | O_RDWR, 0600));
	struct stat st, fst;
	memset(&st, 0, sizeof st);
	memset(&fst, 0, sizeof fst);
	const int r = stat("C:/phelibctest.d", &st);
	const int f = open("C:/phelibctest.d", O_RDONLY);
	const int fr = f >= 0 ? fstat(f, &fst) : -1;
	if (f >= 0)
		close(f);
	SAY(r == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0700) == 0700, "stat: a folder has the mode %o", (int)st.st_mode);
	SAY(fr == 0 && S_ISDIR(fst.st_mode) && (fst.st_mode & 0700) == 0700, "fstat: a folder has the mode %o", (int)fst.st_mode);
	int seen = 0, bad = 0;
	DIR* d = opendir("C:/phelibctest.d");
	for (struct dirent* e = d ? readdir(d) : NULL; e; e = readdir(d))
		{
		if (e->d_fileno == 0)
			bad++;
		if (strcmp(e->d_name, "a b") == 0)
			seen++;
		}
	if (d)
		closedir(d);
	SAY(seen == 1 && bad == 0, "readdir: the file seen %d times, %d entries without a number", seen, bad);
	unlink("C:/phelibctest.d/a b");
	rmdir("C:/phelibctest.d");
	}

static void LocalFlags()
	{
	sockaddr_un at;
	memset(&at, 0, sizeof at);
	at.sun_family = AF_UNIX;
	strcpy(at.sun_path, "c:/data/libctest.sock");
	mkdir("c:/data", 0700);
	unlink(at.sun_path);
	char text[32] = "";
	const int in = socket(AF_UNIX, SOCK_DGRAM, 0), out = socket(AF_UNIX, SOCK_DGRAM, 0);
	errno = 0;
	const int b = bind(in, (const sockaddr*)&at, sizeof at);
	int e = errno;
	SAY(in >= 0 && out >= 0 && b == 0, "local sockets %d %d, bind: %d errno %d", in, out, b, e);
	errno = 0;
	int n = recv(in, text, sizeof text, MSG_DONTWAIT);
	e = errno;
	SAY(n == -1 && e == EAGAIN, "local socket: recv(MSG_DONTWAIT), nothing there: %d errno %d", n, e);
	errno = 0;
	const int s = sendto(out, "local", 5, MSG_NOSIGNAL, (const sockaddr*)&at, sizeof at);
	e = errno;
	fd_set set;
	FD_ZERO(&set);
	FD_SET(in, &set);
	timeval wait = { 3, 0 };
	n = select(in + 1, &set, NULL, NULL, &wait) == 1 ? recv(in, text, sizeof text, 0) : -1;
	SAY(s == 5 && n == 5 && !memcmp(text, "local", 5), "local socket: sendto(MSG_NOSIGNAL): %d errno %d, arrived %d", s, e, n);
	Messages(in, out, (const sockaddr*)&at, sizeof at, "local socket");
	close(in);
	close(out);
	unlink(at.sun_path);
	}

// message queues, semaphores and shared memory (libcipcserver)
static int gSem;

static TInt GiveLater(TAny*)
	{
	User::After(300000);
	struct sembuf up = { 1, 1, 0 };
	return semop(gSem, &up, 1);
	}

static void SystemV()
	{
	struct { long type; char text[600]; } out, in;
	errno = 0;
	const int q = msgget(IPC_PRIVATE, IPC_CREAT | 0600);
	SAY(q >= 0, "msgget: %d errno %d", q, q < 0 ? errno : 0);
	if (q >= 0)
		{
		for (TUint i = 0; i < sizeof out.text; ++i)
			out.text[i] = char(i * 7);
		out.type = 5;
		const int s1 = msgsnd(q, &out, sizeof out.text, 0);
		out.type = 9;
		const int s2 = msgsnd(q, &out, 3, 0);
		struct msqid_ds state;
		memset(&state, 0, sizeof state);
		const int st = msgctl(q, IPC_STAT, &state);
		SAY(s1 == 0 && s2 == 0 && st == 0 && state.msg_qnum == 2, "msgsnd: %d %d, msgctl %d: %d messages", s1, s2, st, (int)state.msg_qnum);
		memset(&in, 0, sizeof in);
		const int r1 = msgrcv(q, &in, sizeof in.text, 9, IPC_NOWAIT);
		const long t1 = in.type;
		const int r2 = msgrcv(q, &in, sizeof in.text, 0, IPC_NOWAIT);
		SAY(r1 == 3 && t1 == 9 && r2 == (int)sizeof in.text && in.type == 5 && !memcmp(in.text, out.text, sizeof in.text), "msgrcv: %d of type %d, %d of type %d", r1, (int)t1, r2, (int)in.type);
		errno = 0;
		const int r3 = msgrcv(q, &in, sizeof in.text, 0, IPC_NOWAIT);
		const int e = errno;
		SAY(r3 == -1 && e == ENOMSG && msgctl(q, IPC_RMID, NULL) == 0, "msgrcv, nothing there: %d errno %d", r3, e);
		}

	errno = 0;
	gSem = semget(IPC_PRIVATE, 2, IPC_CREAT | 0600);
	SAY(gSem >= 0, "semget: %d errno %d", gSem, gSem < 0 ? errno : 0);
	if (gSem >= 0)
		{
		union semun arg;
		arg.val = 1;
		const int a = semctl(gSem, 0, SETVAL, arg);
		arg.val = 0;
		const int b = semctl(gSem, 1, SETVAL, arg);
		struct sembuf down = { 0, -1, IPC_NOWAIT };
		const int o1 = semop(gSem, &down, 1);
		errno = 0;
		const int o2 = semop(gSem, &down, 1);
		SAY(a == 0 && b == 0 && o1 == 0 && o2 == -1 && errno == EAGAIN, "semop: %d, then %d errno %d", o1, o2, errno);
		RThread t;
		if (t.Create(_L("give"), GiveLater, 0x8000, NULL, NULL) == KErrNone)
			{
			TRequestStatus s;
			t.Logon(s);
			t.Resume();
			timespec t0, t1;
			clock_gettime(CLOCK_MONOTONIC, &t0);
			struct sembuf wait = { 1, -1, 0 };
			const int w = semop(gSem, &wait, 1);
			clock_gettime(CLOCK_MONOTONIC, &t1);
			const int ms = (int)((Ns(t1) - Ns(t0)) / 1000000);
			SAY(w == 0 && ms >= 250 && ms < 1500, "semop that waits for another thread: %d after %d ms", w, ms);
			User::WaitForRequest(s);
			t.Close();
			}
		semctl(gSem, 0, IPC_RMID, arg);
		}

	errno = 0;
	const int m = shmget(IPC_PRIVATE, 100000, IPC_CREAT | 0600);
	SAY(m >= 0, "shmget: %d errno %d", m, m < 0 ? errno : 0);
	if (m >= 0)
		{
		char* a = (char*)shmat(m, NULL, 0);
		const bool ok = a != (char*)-1 && a != NULL;
		bool same = ok;
		if (ok)
			{
			memset(a, 0x5a, 100000);
			char* b = (char*)shmat(m, NULL, 0);
			same = b != (char*)-1 && b != NULL && b[0] == 0x5a && b[99999] == 0x5a;
			if (same && b != a)
				shmdt(b);
			}
		SAY(same, "shmat: %d errno %d", ok, errno);
		const int d = ok ? shmdt(a) : -1;
		SAY(shmctl(m, IPC_RMID, NULL) == 0, "shmdt: %d", d);
		}
	}

// the names of network services (Z:/resource/pips/services); a numeric address, so nothing goes to a network
static void Services()
	{
	const servent* s = getservbyname("https", "tcp");
	SAY(s && ntohs((unsigned short)s->s_port) == 443, "getservbyname(https, tcp): %d", s ? ntohs((unsigned short)s->s_port) : -1);
	s = getservbyname("www", "tcp");								// an alias
	SAY(s && ntohs((unsigned short)s->s_port) == 80, "getservbyname(www, tcp): %d", s ? ntohs((unsigned short)s->s_port) : -1);
	s = getservbyname("https", "nothing");
	SAY(!s, "getservbyname(https, nothing): %d", s ? 1 : 0);
	s = getservbyport(htons(53), "udp");
	SAY(s && strcmp(s->s_name, "domain") == 0, "getservbyport(53, udp): %d", s ? 1 : 0);
	addrinfo hints;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* list = NULL;
	const int r = getaddrinfo("127.0.0.1", "ssh", &hints, &list);
	const int port = r == 0 && list ? ntohs(((const sockaddr_in*)list->ai_addr)->sin_port) : -1;
	SAY(port == 22, "getaddrinfo(127.0.0.1, ssh): %d, port %d", r, port);
	if (r == 0 && list)
		freeaddrinfo(list);
	}

// Signals: a program and itself, a handler and the mask, an alarm, a child that a signal ends
static volatile int gGot, gTimes;

// numbers of the type long: as wide as the type is, in the header and in the library
static void Longs()
	{
	char a[32], b[32];
	#define HEX(v, to) (snprintf(to, sizeof to, "%llx", (unsigned long long)(v)), to)		// (RDebug::Printf knows no long)
	const int bits = sizeof(long) * 8;
	const unsigned long all = ~0ul;
	SAY(LONG_MAX == (long)(all >> 1) && ULONG_MAX == all && LONG_MIN == -(long)(all >> 1) - 1, "LONG_MAX has %d bits of %d", 64 - __builtin_clzll(LONG_MAX), bits - 1);
	SAY((unsigned long long)SSIZE_MAX == all >> 1 && (unsigned long long)SIZE_T_MAX == all, "SSIZE_MAX and SIZE_T_MAX: %s, %s", HEX(SSIZE_MAX, a), HEX(SIZE_T_MAX, b));
	const long long five = 5000000000ll;
	const bool wide = bits == 64;
	errno = 0;
	long l = strtol("5000000000", NULL, 10);
	SAY(wide ? l == (long)five && !errno : l == LONG_MAX && errno == ERANGE, "strtol(5000000000): %s, errno %d", HEX(l, a), errno);
	errno = 0;
	l = strtol("-5000000000", NULL, 10);
	SAY(wide ? l == (long)-five && !errno : l == LONG_MIN && errno == ERANGE, "strtol(-5000000000): %s, errno %d", HEX(l, a), errno);
	errno = 0;
	const unsigned long u = strtoul("fedcba9876543210", NULL, 16);
	SAY(wide ? u == (unsigned long)0xfedcba9876543210ull && !errno : u == ULONG_MAX && errno == ERANGE, "strtoul(fedcba9876543210): %s, errno %d", HEX(u, a), errno);
	errno = 0;
	strtol("99999999999999999999", NULL, 10);
	SAY(errno == ERANGE, "strtol of too large a number: errno %d", errno);
	if (wide)
		{
		SAY(lround(5e9) == (long)five, "lround(5e9): %s", HEX(lround(5e9), a));
		wchar_t* end = NULL;
		SAY(wcstol(L"5000000000", &end, 10) == (long)five, "wcstol(5000000000): %s", HEX(wcstol(L"5000000000", &end, 10), a));
		}
	errno = 0;
	void* const none = calloc(all / 2 + 2, 2);		// the product does not fit into a size_t
	SAY(!none, "calloc of too many bytes is refused: %d, errno %d", none == NULL, errno);
	free(none);
	#undef HEX
	}

static void Got(int aSignal)
	{
	gGot = aSignal;
	gTimes++;
	}

static void GotAndBlocks(int aSignal)
	{
	sigset_t all;
	sigfillset(&all);
	sigprocmask(SIG_BLOCK, &all, NULL);						// ends with the handler
	Got(aSignal);
	}

static int Until(int aTimes, int aMs)
	{
	for (; gTimes < aTimes && aMs > 0; aMs -= 20)
		usleep(20000);
	return gTimes;
	}

static void Signals()
	{
	signal(SIGUSR1, Got);
	int r = raise(SIGUSR1);
	SAY(r == 0 && gGot == SIGUSR1 && gTimes == 1, "raise() returns after the handler: %d, signal %d, %d times", r, gGot, gTimes);
	r = kill(getpid(), SIGUSR1);
	SAY(r == 0 && Until(2, 2000) == 2, "kill(getpid()): %d, %d times", r, gTimes);

	sigset_t one, old, now;
	sigemptyset(&one);
	sigaddset(&one, SIGUSR1);
	sigprocmask(SIG_BLOCK, &one, &old);
	raise(SIGUSR1);
	const int kept = gTimes;
	sigemptyset(&now);
	sigpending(&now);
	const int pending = sigismember(&now, SIGUSR1);
	sigprocmask(SIG_SETMASK, &old, NULL);
	SAY(kept == 2 && pending == 1 && gTimes == 3, "a blocked signal is kept back (%d times, pending %d) and comes when it is free (%d times)",
		kept, pending, gTimes);

	signal(SIGUSR2, GotAndBlocks);
	raise(SIGUSR2);
	sigprocmask(SIG_BLOCK, NULL, &now);
	SAY(gGot == SIGUSR2 && now == old, "the mask after a handler that blocks everything: %x, before %x", (unsigned)now, (unsigned)old);
	raise(SIGUSR1);
	SAY(gGot == SIGUSR1 && gTimes == 5, "the next signal arrives: signal %d, %d times", gGot, gTimes);

	signal(SIGALRM, Got);
	timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	alarm(1);
	Until(6, 4000);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	const int ms = (int)((Ns(t1) - Ns(t0)) / 1000000);
	SAY(gGot == SIGALRM && ms > 900 && ms < 1500, "alarm(1): signal %d after %d ms", gGot, ms);

	struct sigaction once;
	memset(&once, 0, sizeof once);
	once.sa_handler = Got;
	once.sa_flags = SA_RESETHAND;
	sigaction(SIGUSR1, &once, NULL);
	raise(SIGUSR1);
	struct sigaction is;
	sigaction(SIGUSR1, NULL, &is);
	SAY(gTimes == 7 && is.sa_handler == SIG_DFL, "SA_RESETHAND: %d times, default again %d", gTimes, is.sa_handler == SIG_DFL);

	int fd[2];
	signal(SIGPIPE, SIG_IGN);
	pipe(fd);
	close(fd[0]);
	errno = 0;
	r = (int)write(fd[1], "x", 1);
	SAY(r == -1 && errno == EPIPE, "SIGPIPE ignored: write() to nobody: %d, errno %d", r, errno);
	close(fd[1]);
	signal(SIGPIPE, SIG_DFL);

	pid_t child = 0;
	char* const args[] = { (char*)"sleep.exe", (char*)"20", NULL };
	r = posix_spawn(&child, "sleep.exe", NULL, NULL, args, NULL);
	if (r != 0)
		{
		RDebug::Printf("PH: [libctest] sleep.exe does not start: %d (left out)", r);
		return;
		}
	usleep(300000);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	r = kill(child, SIGTERM);
	int status = -1;
	const pid_t w = waitpid(child, &status, 0);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	SAY(r == 0 && w == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM, "a child ended by TERM: kill %d, status %x", r, status);
	SAY(Ns(t1) - Ns(t0) < 900000000LL, "  at once: %d ms", (int)((Ns(t1) - Ns(t0)) / 1000000));
	SAY(kill(child, 0) == -1 && errno == ESRCH, "  and is gone: errno %d", errno);
	}

int main(int aCount, char** aArgs)
	{
	if (aCount > 1 && strcmp(aArgs[1], "longs") == 0)
		{
		Longs();
		RDebug::Printf(gFail ? "PH: [libctest] longs: %d FAULTS" : "PH: [libctest] longs: PASS", gFail);
		return gFail;
		}
	if (aCount > 1 && strcmp(aArgs[1], "signals") == 0)		// needs no network
		{
		Signals();
		printf(gFail ? "signals: %d FAULTS\n" : "signals: PASS\n", gFail);
		RDebug::Printf(gFail ? "PH: [libctest] signals: %d FAULTS" : "PH: [libctest] signals: PASS", gFail);
		return gFail;
		}
	Clocks();
	Longs();
	Once();
	Stack();
	LongPaths();
	Flags();
	Ends();
	FileFlags();
	Pipes();
	Folders();
	LocalFlags();
	SystemV();
	Services();
	Signals();
	Names("::1", AF_INET6, "::1");
	Names("localhost", AF_INET6, "::1");
	Names("localhost", AF_UNSPEC, "::1");
	// a name of more than 64 characters: an answer (there is none), and the program goes on
	addrinfo hints;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	addrinfo* list = NULL;
	const int r = getaddrinfo("a-name-that-is-rather-long.and-goes-on-for-more-than-sixty-four-characters.phorepoc.invalid", NULL, &hints, &list);
	SAY(r != 0 && !list, "getaddrinfo(long name): %d", r);
	const hostent* h = gethostbyname("localhost");
	SAY(h && h->h_length == 4 && *(const unsigned char*)h->h_addr_list[0] == 127, "gethostbyname(localhost): %d", h ? h->h_length : -1);
	if (gFail)
		RDebug::Printf("PH: [libctest] %d FAULTS", gFail);
	else
		RDebug::Printf("PH: [libctest] PASS");
	return gFail;
	}

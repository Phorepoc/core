// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phelibctest.cpp -- a boot test of functions of the C library that ported programs rely on: clock_gettime(), pthread_once(), the stack a thread
// gets when it asks for nothing, IPv6 addresses from getaddrinfo(). Prints "PH: [libctest] ..." and at the end "PASS" or the number of faults.
#include <e32std.h>
#include <e32debug.h>
#include <sys/types.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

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

int main()
	{
	Clocks();
	Once();
	Stack();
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

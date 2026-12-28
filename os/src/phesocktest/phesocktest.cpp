// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phesocktest.cpp -- a boot test of non-blocking Open C sockets that leave the device: phesocktest [tcp|udp|udp6] [SERVER]
// (default: all three on 10.0.2.2, port 18010). Which one comes first matters: the first socket of a process that is used for another
// device is opened again with the system's connection, and has to keep O_NONBLOCK then. The server takes 300000 bytes slowly, checks each one
// and answers "ok 300000"; a write() that reports less than it sent makes the caller send bytes twice, which the content shows.
#include <e32std.h>
#include <e32debug.h>
#include <sys/types.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static const int KBytes = 300000;
static char gOut[KBytes];
static int gFail;
#define SAY(ok, ...) do { if (!(ok)) gFail++; RDebug::Printf("PH: [socktest] " __VA_ARGS__); } while (0)

static int Ms()
	{
	timeval t;
	gettimeofday(&t, NULL);
	return int(t.tv_sec % 100000) * 1000 + int(t.tv_usec / 1000);
	}

static int Open(int aFamily, int aStyle)
	{
	const int s = socket(aFamily, aStyle, 0);
	if (s >= 0)
		fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
	return s;
	}

static void Tcp(const sockaddr_in& aServer)
	{
	const int s = Open(AF_INET, SOCK_STREAM);
	int t0 = Ms();
	const int c = connect(s, (const sockaddr*)&aServer, sizeof aServer);
	SAY(s >= 0, "tcp: connect %d errno %d, %d ms", c, errno, Ms() - t0);
	int sent = 0, longest = 0, writes = 0, waits = 0;
	const int begin = Ms();
	while (sent < KBytes && Ms() - begin < 20000)
		{
		fd_set w;
		FD_ZERO(&w);
		FD_SET(s, &w);
		timeval most = { 3, 0 };
		if (select(s + 1, NULL, &w, NULL, &most) <= 0)
			{ waits++; continue; }
		t0 = Ms();
		errno = 0;
		const int n = write(s, gOut + sent, KBytes - sent);
		longest = Max(longest, Ms() - t0);
		writes++;
		if (n > 0)
			sent += n;
		else if (errno != EAGAIN)
			{ SAY(0, "tcp: write %d errno %d after %d bytes", n, errno, sent); break; }
		else
			usleep(5000);
		}
	SAY(sent == KBytes, "tcp: %d bytes in %d writes, %d ms, longest write %d ms, %d waits", sent, writes, Ms() - begin, longest, waits);
	SAY(longest < 500, "tcp: a write does not wait");
	shutdown(s, SHUT_WR);
	char answer[64];
	int got = -1;
	for (int i = 0; i < 100 && got < 0; i++)
		{
		got = read(s, answer, sizeof answer - 1);
		if (got < 0)
			usleep(100000);
		}
	answer[Max(got, 0)] = 0;
	SAY(strncmp(answer, "ok 300000", 9) == 0, "tcp: the server says: %s", answer);
	close(s);
	}

static void Udp(const sockaddr_in& aServer, int aFamily)
	{
	const char* name = aFamily == AF_INET ? "udp" : "udp6";
	const int s = Open(aFamily, SOCK_DGRAM);
	SAY(s >= 0, "%s: socket %d errno %d", name, s, s < 0 ? errno : 0);
	if (s < 0)
		return;
	const int t0 = Ms();
	const int n = sendto(s, "abc", 3, 0, (const sockaddr*)&aServer, sizeof aServer);
	SAY(n == 3, "%s: first sendto %d errno %d, %d ms", name, n, n < 0 ? errno : 0, Ms() - t0);
	char answer[8];
	int got = -1;
	for (int i = 0; i < 30 && got < 0; i++)
		{
		got = recv(s, answer, sizeof answer, 0);
		if (got < 0)
			usleep(100000);
		}
	SAY(got == 3 && !memcmp(answer, "abc", 3), "%s: answer %d bytes", name, got);
	close(s);
	}

int main(int argc, char** argv)
	{
	const char* what = argc > 1 ? argv[1] : "all";
	const TBool all = !strcmp(what, "all");
	for (int i = 0; i < KBytes; i++)
		gOut[i] = char(i * 7 + i / 251);
	sockaddr_in server;
	memset(&server, 0, sizeof server);
	server.sin_family = AF_INET;
	server.sin_port = htons(18010);
	server.sin_addr.s_addr = inet_addr(argc > 2 ? argv[2] : "10.0.2.2");
	if (all || !strcmp(what, "tcp"))
		Tcp(server);
	if (all || !strcmp(what, "udp"))
		Udp(server, AF_INET);
	if (all || !strcmp(what, "udp6"))
		Udp(server, AF_INET6);
	RDebug::Printf("PH: [socktest] %s: %d faults", what, gFail);
	return gFail;
	}

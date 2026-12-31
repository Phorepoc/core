/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * nc.c -- nc [-uvz] [-w seconds] host port[-port]: standard input to a TCP or UDP port, its answer to standard output.
 * nc -l [-uv] [-w seconds] [-p] port: waits for one connection instead. -z only tries whether the ports answer, -w
 * ends when nothing has come or gone for that long (and limits the time a connection may take), -v tells what happens.
 * At the end of the input the sending side is closed and the rest of the answer awaited.
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include "phe_start.h"

static int udp, talk, patience;
static char buf[8192];

static int usage(void)
{
	fprintf(stderr, "usage: nc [-uvz] [-w seconds] host port[-port]\n       nc -l [-uv] [-w seconds] [-p] port\n");
	return 2;
}

static int port_of(const char *s, char **end)
{
	long n = strtol(s, end, 10);

	return *end == s || n < 1 || n > 65535 ? 0 : (int)n;
}

/* 1 ready, 0 the time is up, -1 an error */
static int wait_for(int fd, int writing, int seconds)
{
	fd_set set;
	struct timeval t;
	int r;

	do {
		FD_ZERO(&set);
		FD_SET(fd, &set);
		t.tv_sec = seconds;
		t.tv_usec = 0;
		r = select(fd + 1, writing ? 0 : &set, writing ? &set : 0, 0, seconds ? &t : 0);
	} while (r < 0 && errno == EINTR);
	return r;
}

/* a connection; with -w it may take that long. -1: errno says why not */
static int reach(struct sockaddr_in *to)
{
	int s = socket(AF_INET, udp ? SOCK_DGRAM : SOCK_STREAM, 0), old, r, e = 0;
	socklen_t len = sizeof e;

	if (s < 0)
		return -1;
	if (!patience || udp) {
		if (connect(s, (struct sockaddr *)to, sizeof *to) == 0)
			return s;
	} else {
		old = fcntl(s, F_GETFL, 0);
		fcntl(s, F_SETFL, old | O_NONBLOCK);
		r = connect(s, (struct sockaddr *)to, sizeof *to);
		if (r < 0 && errno == EINPROGRESS) {
			r = wait_for(s, 1, patience);
			if (r == 0)
				errno = ETIMEDOUT;
			else if (r > 0 && getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &len) == 0 && e)
				errno = e;
			r = r > 0 && !e ? 0 : -1;
		}
		if (r == 0) {
			fcntl(s, F_SETFL, old);
			return s;
		}
	}
	e = errno;
	close(s);
	errno = e;
	return -1;
}

static int all_out(int fd, const char *b, int n, int sock)
{
	while (n > 0) {
		int w = sock ? send(fd, b, n, 0) : write(fd, b, n);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			return -1;
		b += w;
		n -= w;
	}
	return 0;
}

static int pass(int s)
{
	int input = 1, theirs = 1, n, r;		/* what can still come: from here, from the other side */
	fd_set set;
	struct timeval t;

	while (input || theirs) {
		FD_ZERO(&set);
		if (theirs)
			FD_SET(s, &set);
		if (input)
			FD_SET(0, &set);
		t.tv_sec = patience;
		t.tv_usec = 0;
		r = select(s + 1, &set, 0, 0, patience ? &t : 0);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "nc: %s\n", strerror(errno));
			return 1;
		}
		if (r == 0)
			return 0;
		if (FD_ISSET(s, &set)) {
			n = recv(s, buf, sizeof buf, 0);
			if (n < 0 && errno != EINTR) {
				fprintf(stderr, "nc: %s\n", strerror(errno));
				return 1;
			}
			if (n == 0 && !udp) {		/* it has sent everything: a file from here still goes out, a user who types is not waited for */
				if (!input || isatty(0))
					return 0;
				theirs = 0;
			}
			if (n > 0 && all_out(1, buf, n, 0))
				return 1;
		}
		if (input && FD_ISSET(0, &set)) {
			n = read(0, buf, udp ? 1024 : sizeof buf);
			if (n < 0 && errno == EINTR)
				continue;
			if (n <= 0) {
				input = 0;
				if (!udp)
					shutdown(s, SHUT_WR);
				else if (!patience)
					patience = 1;		/* nobody can say when a UDP answer is complete */
			} else if (all_out(s, buf, n, 1)) {
				fprintf(stderr, "nc: %s\n", strerror(errno));
				return 1;
			}
		}
	}
	return 0;
}

static int wait_here(int port)
{
	struct sockaddr_in me, who;
	socklen_t len = sizeof who;
	int s = socket(AF_INET, udp ? SOCK_DGRAM : SOCK_STREAM, 0), c, on = 1, r;

	memset(&me, 0, sizeof me);
	memset(&who, 0, sizeof who);
	me.sin_family = AF_INET;
	me.sin_port = htons(port);
	me.sin_addr.s_addr = htonl(INADDR_ANY);
	if (s >= 0)
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	if (s < 0 || bind(s, (struct sockaddr *)&me, sizeof me) < 0 || (!udp && listen(s, 1) < 0)) {
		fprintf(stderr, "nc: port %d: %s\n", port, strerror(errno));
		return 1;
	}
	if (talk)
		fprintf(stderr, "Listening on port %d\n", port);
	r = wait_for(s, 0, patience);
	if (r == 0) {
		fprintf(stderr, "nc: nobody came\n");
		return 1;
	}
	if (udp) {			/* the first who sends is the partner */
		r = recvfrom(s, buf, sizeof buf, 0, (struct sockaddr *)&who, &len);
		if (r < 0 || connect(s, (struct sockaddr *)&who, sizeof who) < 0) {
			fprintf(stderr, "nc: %s\n", strerror(errno));
			return 1;
		}
		c = s;
	} else {
		c = accept(s, (struct sockaddr *)&who, &len);
		if (c < 0) {
			fprintf(stderr, "nc: %s\n", strerror(errno));
			return 1;
		}
		close(s);
	}
	if (talk)
		fprintf(stderr, "Connection from %s port %d\n", inet_ntoa(who.sin_addr), ntohs(who.sin_port));
	if (udp && r > 0 && all_out(1, buf, r, 0))
		return 1;
	r = pass(c);
	close(c);
	return r;
}

int main(int argc, char **argv)
{
	struct addrinfo hints, *ai = 0;
	struct sockaddr_in to;
	int i, s, first, last, listening = 0, probe = 0, any = 0;
	const char *own = 0;
	char *end;

	for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1]; i++)
		for (const char *o = argv[i] + 1; *o; o++) {
			if (*o == 'l')
				listening = 1;
			else if (*o == 'u')
				udp = 1;
			else if (*o == 'v')
				talk = 1;
			else if (*o == 'z')
				probe = 1;
			else if (*o == 'n')
				;			/* addresses only: a name is looked up when one is given */
			else if (*o == 'w' || *o == 'p') {
				const char *v = o[1] ? o + 1 : ++i < argc ? argv[i] : 0;
				if (!v)
					return usage();
				if (*o == 'p')
					own = v;
				else if ((patience = atoi(v)) < 1 || patience > 86400)
					return usage();
				break;
			} else
				return usage();
		}
	if (listening) {
		if (!own && i < argc)
			own = argv[i++];
		if (!own || i < argc || probe || !(first = port_of(own, &end)) || *end)
			return usage();
		return wait_here(first);
	}
	if (argc - i != 2 || own || (udp && probe) || !(first = port_of(argv[i + 1], &end)))
		return usage();
	last = first;
	if (*end == '-' && (!(last = port_of(end + 1, &end)) || last < first))
		return usage();
	if (*end || (last > first && !probe))
		return usage();

	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = udp ? SOCK_DGRAM : SOCK_STREAM;
	if (getaddrinfo(argv[i], 0, &hints, &ai) != 0 || !ai) {
		fprintf(stderr, "nc: %s: unknown host\n", argv[i]);
		return 1;
	}
	memcpy(&to, ai->ai_addr, sizeof to);
	freeaddrinfo(ai);
	for (; first <= last; first++) {
		to.sin_port = htons(first);
		s = reach(&to);
		if (s < 0) {
			if (talk || !probe)
				fprintf(stderr, "nc: %s port %d: %s\n", argv[i], first, strerror(errno));
			continue;
		}
		any = 1;
		if (talk)
			fprintf(stderr, udp ? "Sending to %s port %d\n" : "Connection to %s port %d succeeded\n", argv[i], first);
		if (!probe) {
			int r = pass(s);
			close(s);
			return r;
		}
		close(s);
	}
	return any ? 0 : 1;
}

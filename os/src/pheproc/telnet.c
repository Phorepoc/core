/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * telnet.c -- telnet host [port]: a TCP terminal session (RFC 854) on the P.I.P.S. sockets. The terminal is raw
 * (../phetermios): every key goes to the server as typed, the server echoes. Option negotiation: the client agrees
 * to the server's ECHO and SUPPRESS-GO-AHEAD and refuses everything else, except TERMINAL-TYPE ("xterm") and NAWS
 * (the window size). Ctrl-] then q (or the connection closing) ends the session. Port 23 when not given; a port
 * that is not telnet's (a mail or web server) works too: the bytes simply pass.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include "../phetermios/termios.h"
#include "phe_start.h"

enum { IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251, SB = 250, SE = 240 };
enum { O_ECHO = 1, O_SGA = 3, O_TTYPE = 24, O_NAWS = 31 };

static int sock;

static void put(const unsigned char *b, int n)
{
	while (n > 0) {
		int w = send(sock, b, n, 0);
		if (w <= 0)
			return;
		b += w;
		n -= w;
	}
}

static void naws(void)
{
	struct winsize w;
	unsigned char b[9] = { IAC, SB, O_NAWS, 0, 80, 0, 24, IAC, SE };
	if (ioctl(1, TIOCGWINSZ, &w) == 0) {
		b[3] = w.ws_col >> 8;
		b[4] = w.ws_col & 255;
		b[5] = w.ws_row >> 8;
		b[6] = w.ws_row & 255;
	}
	put(b, sizeof b);
}

/* the server's bytes: data to the screen, commands answered */
static void incoming(const unsigned char *b, int n)
{
	static int state, cmd, sbopt, sblen;
	unsigned char out[4096];
	int o = 0;

	for (int i = 0; i < n; i++) {
		unsigned char c = b[i];
		switch (state) {
		case 0:
			if (c == IAC)
				state = 1;
			else
				out[o++] = c;
			break;
		case 1:			/* after IAC */
			if (c == IAC) {
				out[o++] = c;
				state = 0;
			} else if (c >= WILL && c <= DONT) {
				cmd = c;
				state = 2;
			} else if (c == SB) {
				state = 3;
				sblen = 0;
			} else
				state = 0;
			break;
		case 2: {		/* the option of WILL/WONT/DO/DONT */
			unsigned char r[3] = { IAC, 0, c };
			if (cmd == WILL)
				r[1] = (c == O_ECHO || c == O_SGA) ? DO : DONT;
			else if (cmd == DO)
				r[1] = (c == O_SGA || c == O_TTYPE || c == O_NAWS) ? WILL : WONT;
			if (r[1])
				put(r, 3);
			if (cmd == DO && c == O_NAWS)
				naws();
			state = 0;
			break;
		}
		case 3:			/* subnegotiation: its option */
			sbopt = c;
			state = 4;
			break;
		case 4:			/* its data up to IAC SE */
			if (c == IAC)
				state = 5;
			else
				sblen++;
			break;
		case 5:
			if (c == SE) {
				if (sbopt == O_TTYPE) {		/* SEND -> IS xterm */
					static const unsigned char t[] = { IAC, SB, O_TTYPE, 0, 'x', 't', 'e', 'r', 'm', IAC, SE };
					put(t, sizeof t);
				}
				state = 0;
			} else
				state = 4;
			break;
		}
		if (o == (int)sizeof out) {
			write(1, out, o);
			o = 0;
		}
	}
	if (o)
		write(1, out, o);
}

int main(int argc, char **argv)
{
	struct addrinfo hints, *ai = 0, *p;
	const char *port = argc > 2 ? argv[2] : "23";
	struct termios old, raw;
	int rawok, escape = 0, rc = 0;

	if (argc < 2 || argc > 3) {
		fprintf(stderr, "usage: telnet host [port]\n");
		return 2;
	}
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(argv[1], port, &hints, &ai) != 0 || !ai) {
		fprintf(stderr, "telnet: %s: unknown host\n", argv[1]);
		return 1;
	}
	printf("Trying %s...\n", argv[1]);
	fflush(stdout);
	sock = -1;
	for (p = ai; p; p = p->ai_next) {
		sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (sock < 0)
			continue;
		if (connect(sock, p->ai_addr, p->ai_addrlen) == 0)
			break;
		close(sock);
		sock = -1;
	}
	freeaddrinfo(ai);
	if (sock < 0) {
		fprintf(stderr, "telnet: connect to %s port %s: %s\n", argv[1], port, strerror(errno));
		return 1;
	}
	printf("Connected to %s.\nEscape character is '^]'.\n", argv[1]);
	fflush(stdout);
	rawok = tcgetattr(0, &old) == 0;
	if (rawok) {
		raw = old;
		cfmakeraw(&raw);
		tcsetattr(0, TCSANOW, &raw);
	}
	for (;;) {
		fd_set rd;
		unsigned char b[2048];
		int n, m = sock > 0 ? sock : 0;
		FD_ZERO(&rd);
		FD_SET(0, &rd);
		FD_SET(sock, &rd);
		if (select(m + 1, &rd, 0, 0, 0) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (FD_ISSET(sock, &rd)) {
			n = recv(sock, b, sizeof b, 0);
			if (n <= 0)
				break;
			incoming(b, n);
		}
		if (FD_ISSET(0, &rd)) {
			n = read(0, b, sizeof b);
			if (n <= 0)
				break;
			for (int i = 0; i < n; i++) {
				if (escape) {
					escape = 0;
					if (b[i] == 'q' || b[i] == 'Q')
						goto done;
					continue;
				}
				if (b[i] == 0x1d) {		/* Ctrl-] */
					escape = 1;
					fputs("\r\ntelnet> q quits, any other key returns\r\n", stdout);
					fflush(stdout);
					continue;
				}
				if (b[i] == IAC) {
					unsigned char d[2] = { IAC, IAC };
					put(d, 2);
				} else if (b[i] == '\r') {
					unsigned char d[2] = { '\r', '\n' };
					put(d, 2);
				} else
					put(b + i, 1);
			}
		}
	}
done:
	if (rawok)
		tcsetattr(0, TCSANOW, &old);
	close(sock);
	printf("\r\nConnection closed.\r\n");
	return rc;
}

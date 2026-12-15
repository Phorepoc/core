/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_paths.c -- getcwd() in the Unix tree that zsh and its tools see, as WSL has it: drive X: is /mnt/x, and C:, the
 * system drive, is also the root (C:\tmp = /tmp, E:\Music = /mnt/e/Music). The libc backend resolves those names
 * (backend_board/utilityfuns.cpp, GetFullPath) for every program; it still answers getcwd() with the drive name,
 * since native code may pass that on to the file server, so the POSIX programs convert it here
 * (zsh: port/unistd.h, phesbase: port/phe_sbase.h rename getcwd).
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#undef getcwd

char *phe_getcwd(char *buf, size_t size)
{
	char sym[512], out[520];
	const char *rest;
	size_t n = 0, len;

	if (!getcwd(sym, sizeof sym))
		return NULL;
	rest = sym;
	if (sym[0] && sym[1] == ':') {
		char d = sym[0];
		if (d >= 'A' && d <= 'Z')
			d += 'a' - 'A';
		if (d != 'c') {				/* C: is the root itself */
			memcpy(out, "/mnt/", 5);
			out[5] = d;
			n = 6;
		}
		rest = sym + 2;
	}
	for (; *rest && n < sizeof out - 1; rest++)
		out[n++] = *rest == '\\' ? '/' : *rest;
	while (n > 1 && out[n - 1] == '/')	/* no trailing slash, except for / itself */
		n--;
	if (n == 0)
		out[n++] = '/';
	out[n] = 0;

	len = n + 1;
	if (!buf) {				/* the glibc/BSD extension: getcwd(NULL, size) allocates */
		if (size && size < len) {
			errno = ERANGE;
			return NULL;
		}
		buf = malloc(size ? size : len);
		if (!buf) {
			errno = ENOMEM;
			return NULL;
		}
	} else if (size < len) {
		errno = ERANGE;
		return NULL;
	}
	memcpy(buf, out, len);
	return buf;
}

#undef gethostname

/* the host name, or "localhost" when the system has none to give (no network connection) */
int phe_gethostname(char *name, size_t size)
{
	if (!name || !size) {
		errno = EFAULT;
		return -1;
	}
	if (gethostname(name, size) == 0 && name[0])
		return 0;
	strncpy(name, "localhost", size);
	name[size - 1] = 0;
	return 0;
}

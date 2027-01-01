// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sftp.c -- what OpenSSH's SFTP server expects of its system and of the rest of OpenSSH: names with a drive, the user, and the few
// functions of its misc.c and addr.c it uses. It speaks on standard input and output; the SSH server starts it (../../phedropbear).
#include "includes.h"
#include <ctype.h>
#include <signal.h>
#include <string.h>
#include "log.h"
#include "misc.h"
#include "sftp.h"
#include "xmalloc.h"
#include "addr.h"
#include "match.h"
#undef stat
#undef link

char *__progname = (char *)"sftp-server";

// The last part of the name that is a drive ("e:") begins it: no file name has a colon here
const char *phe_path(const char *name)
{
	static char made[2][PATH_MAX + 8];
	static int turn;
	const char *p, *drive = 0;
	char *out;

	if (!name || !strchr(name, ':'))
		return name;
	for (p = name; *p; p++)
		if ((p == name || p[-1] == '/' || p[-1] == '\\') && isalpha((unsigned char)p[0]) && p[1] == ':' &&
		    (!p[2] || p[2] == '/' || p[2] == '\\'))
			drive = p;
	if (!drive)
		return name;
	turn = !turn;
	out = made[turn];
	if (tolower((unsigned char)drive[0]) == 'c')
		snprintf(out, sizeof made[0], "%s", drive[2] ? drive + 2 : "/");
	else
		snprintf(out, sizeof made[0], "/mnt/%c%s", tolower((unsigned char)drive[0]), drive + 2);
	for (; *out; out++)
		if (*out == '\\')
			*out = '/';
	return made[turn];
}

int phe_link(const char *from, const char *to)
{
	(void)from;
	(void)to;
	errno = ENOSYS;		// the server renames then
	return -1;
}

int phe_fstatvfs(int fd, struct statvfs *st)
{
	(void)fd;
	(void)st;
	errno = ENOSYS;		// clients ask by name
	return -1;
}

// select() is what the C library has
int poll(struct pollfd *p, nfds_t n, int timeout)
{
	struct timeval t;
	fd_set r, w;
	int max = -1, got;
	nfds_t i;

	FD_ZERO(&r);
	FD_ZERO(&w);
	for (i = 0; i < n; i++) {
		p[i].revents = 0;
		if (p[i].fd < 0)
			continue;
		if (p[i].events & POLLIN)
			FD_SET(p[i].fd, &r);
		if (p[i].events & POLLOUT)
			FD_SET(p[i].fd, &w);
		if (p[i].fd > max)
			max = p[i].fd;
	}
	t.tv_sec = timeout / 1000;
	t.tv_usec = timeout % 1000 * 1000;
	got = select(max + 1, &r, &w, 0, timeout < 0 ? 0 : &t);
	if (got <= 0)
		return got;
	for (got = 0, i = 0; i < n; i++) {
		if (p[i].fd < 0)
			continue;
		if (FD_ISSET(p[i].fd, &r))
			p[i].revents |= POLLIN;
		if (FD_ISSET(p[i].fd, &w))
			p[i].revents |= POLLOUT;
		got += p[i].revents != 0;
	}
	return got;
}

// ---- OpenSSH's misc.c
uint64_t get_u64(const void *v)
{
	return (uint64_t)get_u32(v) << 32 | get_u32((const u_char *)v + 4);
}

uint32_t get_u32(const void *v)
{
	const u_char *p = (const u_char *)v;

	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

uint16_t get_u16(const void *v)
{
	const u_char *p = (const u_char *)v;

	return (uint16_t)(p[0] << 8 | p[1]);
}

void put_u64(void *v, uint64_t n)
{
	put_u32(v, (uint32_t)(n >> 32));
	put_u32((u_char *)v + 4, (uint32_t)n);
}

void put_u32(void *v, uint32_t n)
{
	u_char *p = (u_char *)v;

	p[0] = (u_char)(n >> 24);
	p[1] = (u_char)(n >> 16);
	p[2] = (u_char)(n >> 8);
	p[3] = (u_char)n;
}

void put_u16(void *v, uint16_t n)
{
	u_char *p = (u_char *)v;

	p[0] = (u_char)(n >> 8);
	p[1] = (u_char)n;
}

void lowercase(char *s)
{
	for (; *s; s++)
		*s = tolower((unsigned char)*s);
}

sshsig_t ssh_signal(int sig, sshsig_t handler)
{
	return signal(sig, handler);
}

char *ssh_get_progname(char *argv0)
{
	(void)argv0;
	return __progname;
}

struct passwd *pwcopy(struct passwd *pw)
{
	return pw;		// the one user, kept in main()
}

// only for the option -d FOLDER: no placeholders and no other users' folders
char *tilde_expand_filename(const char *name, uid_t uid)
{
	(void)uid;
	return xstrdup(name);
}

char *percent_expand(const char *s, ...)
{
	return xstrdup(s);
}

// ---- addresses in lists (match.c): the SFTP server has lists of requests only
int addr_pton(const char *p, struct xaddr *n)
{
	(void)p;
	(void)n;
	return -1;
}

int addr_match_list(const char *addr, const char *list)
{
	(void)addr;
	(void)list;
	return 0;
}

// ---- the system has one user and no second program to guard against
void platform_disable_tracing(int strict)
{
	(void)strict;
}

void platform_pledge_sftp_server(void)
{
}

int platform_fd_is_procfs(int fd)
{
	(void)fd;
	return 0;
}

char *user_from_uid(uid_t uid, int none)
{
	(void)uid;
	(void)none;
	return (char *)"user";
}

char *group_from_gid(gid_t gid, int none)
{
	(void)gid;
	(void)none;
	return (char *)"user";
}

void cleanup_exit(int n)
{
	sftp_server_cleanup_exit(n);
}

int main(int argc, char **argv)
{
	static struct passwd pw;

	pw.pw_name = (char *)"user";
	pw.pw_dir = (char *)"/data";
	pw.pw_uid = getuid();
	pw.pw_gid = getgid();
	return sftp_server_main(argc, argv, &pw);
}

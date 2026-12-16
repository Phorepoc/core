/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_sbase.c -- the POSIX 2008 calls sbase uses that the P.I.P.S. libc lacks (phe_sbase.h says how).
 */
#include "phe_sbase.h"
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <string.h>
#include <spawn.h>
#include <sys/times.h>	/* struct tms for phe_times (phe_sbase.h only declares it) */

/* the build force-includes phe_sbase.h before this file's first line, so its renames are live here too: undo them,
 * this file calls the libc's own functions (left in, closedir() in phe_closedir() called itself: ls and cat spun) */
#undef openat
#undef fstatat
#undef faccessat
#undef unlinkat
#undef fchownat
#undef fchmodat
#undef mkdirat
#undef renameat
#undef symlinkat
#undef linkat
#undef readlinkat
#undef utimensat
#undef futimens
#undef fdopendir
#undef dirfd
#undef closedir
#undef close
#undef getdelim
#undef getline
#undef fnmatch
#undef execvp
#undef fmemopen
#undef tsearch
#undef unsetenv
#undef basename
#undef dirname
#undef fork
#undef main
#undef mknod
#undef getcwd
#undef localtime
#undef mktime
#undef lstat

int phe_spawn(pid_t *pid, const char *path, char *const argv[], char *const envp[], void *fa, int in, int out);

/* ---- main: the parent's environment and directory ----
 * P.I.P.S. hands the environment a parent gave posix_spawn to main()'s envp only, never to environ, so getenv()
 * would not see it; and a process starts in its own private folder (Z:\Private\<uid>), not its parent's directory.
 * phe_sbase.h renames each tool's main() to phe_tool_main(): this main() puts envp into environ and starts in the
 * directory zsh gives as PHE_CWD (its getcwd(), with the drive; else $PWD), so relative names mean what they mean in
 * the shell. */
int phe_tool_main(int argc, char *argv[]);

int main(int argc, char *argv[], char *envp[])
{
	const char *cwd;
	int i;

	for (i = 0; envp && envp[i]; i++) {
		const char *eq = strchr(envp[i], '=');
		char *name;
		if (!eq || eq == envp[i] || !(name = malloc(eq - envp[i] + 1)))
			continue;
		memcpy(name, envp[i], eq - envp[i]);
		name[eq - envp[i]] = 0;
		setenv(name, eq + 1, 1);
		free(name);
	}
	cwd = getenv("PHE_CWD");
	if (!cwd || !*cwd)
		cwd = getenv("PWD");
	if (cwd && *cwd)
		chdir(cwd);
	/* argv[0] is the exe's full Symbian name (Z:\sys\bin\ls.exe): messages name the tool as Unix does ("ls: ...") */
	if (argc > 0 && argv[0]) {
		char *b = argv[0], *p, *dot;
		for (p = argv[0]; *p; p++)
			if (*p == '\\' || *p == '/' || *p == ':')
				b = p + 1;
		dot = strrchr(b, '.');
		if (dot && (!strcmp(dot, ".exe") || !strcmp(dot, ".EXE")))
			*dot = 0;
		argv[0] = b;
	}
	return phe_tool_main(argc, argv);
}

/* ---- pseudo directory fds ---- */
#define PHE_DIRFD_BASE	0x4000
#define PHE_DIRFDS	64
static struct { char *path; DIR *dir; } dirfds[PHE_DIRFDS];

static int is_dirfd(int fd)
{
	return fd >= PHE_DIRFD_BASE && fd < PHE_DIRFD_BASE + PHE_DIRFDS && dirfds[fd - PHE_DIRFD_BASE].path;
}

static int is_absolute(const char *p)
{
	return p[0] == '/' || p[0] == '\\' || (p[0] && p[1] == ':');
}

/* the path of name relative to dirfd: name itself (AT_FDCWD, absolute) or "<dir>/<name>"; malloc'd */
static char *at_path(int dirfd, const char *name)
{
	const char *dir;
	char *p;
	size_t n;

	if (dirfd == AT_FDCWD || is_absolute(name))
		return strdup(name);
	if (!is_dirfd(dirfd)) {
		errno = EBADF;
		return 0;
	}
	dir = dirfds[dirfd - PHE_DIRFD_BASE].path;
	n = strlen(dir);
	if (!(p = malloc(n + strlen(name) + 2)))
		return 0;
	memcpy(p, dir, n);
	if (n && dir[n - 1] != '/' && dir[n - 1] != '\\')
		p[n++] = '/';
	strcpy(p + n, name);
	return p;
}

int phe_openat(int dirfd, const char *name, int flags, ...)
{
	char *p = at_path(dirfd, name);
	int fd, i;
	mode_t mode = 0;
	va_list ap;

	if (!p)
		return -1;
	if (flags & O_DIRECTORY) {
		struct stat st;
		if (stat(p, &st) < 0) {
			free(p);
			return -1;
		}
		if (!S_ISDIR(st.st_mode)) {
			free(p);
			errno = ENOTDIR;
			return -1;
		}
		for (i = 0; i < PHE_DIRFDS; i++)
			if (!dirfds[i].path) {
				dirfds[i].path = p;
				dirfds[i].dir = 0;
				return PHE_DIRFD_BASE + i;
			}
		free(p);
		errno = EMFILE;
		return -1;
	}
	if (flags & O_CREAT) {
		va_start(ap, flags);
		mode = (mode_t)va_arg(ap, int);
		va_end(ap);
	}
	fd = open(p, flags, mode);
	free(p);
	return fd;
}

DIR *phe_fdopendir(int fd)
{
	int i = fd - PHE_DIRFD_BASE;
	DIR *d;

	if (!is_dirfd(fd)) {
		errno = EBADF;
		return 0;
	}
	if (!(d = opendir(dirfds[i].path)))
		return 0;
	dirfds[i].dir = d;
	return d;
}

int phe_dirfd(DIR *d)
{
	int i;

	for (i = 0; i < PHE_DIRFDS; i++)
		if (dirfds[i].path && dirfds[i].dir == d)
			return PHE_DIRFD_BASE + i;
	errno = EINVAL;
	return -1;
}

static void free_dirfd(int i)
{
	free(dirfds[i].path);
	dirfds[i].path = 0;
	dirfds[i].dir = 0;
}

int phe_closedir(DIR *d)
{
	int i;

	for (i = 0; i < PHE_DIRFDS; i++)
		if (dirfds[i].path && dirfds[i].dir == d)
			free_dirfd(i);		/* fdopendir handed the fd to the DIR: closedir closes both */
	return closedir(d);
}

int phe_close(int fd)
{
	if (is_dirfd(fd)) {
		int i = fd - PHE_DIRFD_BASE;
		if (dirfds[i].dir)
			closedir(dirfds[i].dir);
		free_dirfd(i);
		return 0;
	}
	return close(fd);
}

/* ---- st_ino ----
 * P.I.P.S. leaves st_ino (and st_blocks) 0: give such a file the FNV-1a hash of its full name, normalised (one drive letter, '/'
 * separators, no "." / ".." / empty components, case folded: Symbian names are case-insensitive). */
static unsigned int path_ino(const char *path)
{
	char full[PATH_MAX * 2], *c[64];
	unsigned int h = 2166136261u;
	int n = 0, i;
	char *p, *tok;

	/* the same drive the backend picks (backend_board/utilityfuns.cpp): /mnt/<x>/... = X:, any other /... = C: */
	if (path[0] && path[1] == ':') {
		snprintf(full, sizeof full, "%s", path);
	} else if (!strncmp(path, "/mnt/", 5) && isalpha((unsigned char)path[5]) && (!path[6] || path[6] == '/')) {
		snprintf(full, sizeof full, "%c:/%s", path[5], path + 6);
	} else if (path[0] == '/') {
		snprintf(full, sizeof full, "C:%s", path);
	} else if (path[0] == '\\') {
		char cwd[PATH_MAX];
		if (!getcwd(cwd, sizeof cwd) || cwd[1] != ':')	/* the libc's own: the drive form */
			strcpy(cwd, "C:");
		snprintf(full, sizeof full, "%c:%s", cwd[0], path);
	} else {
		char cwd[PATH_MAX];
		if (!getcwd(cwd, sizeof cwd))
			strcpy(cwd, "C:");
		snprintf(full, sizeof full, "%s/%s", cwd, path);
	}
	for (p = full; *p; p++)
		if (*p == '\\')
			*p = '/';
	for (tok = strtok(full + 2, "/"); tok; tok = strtok(0, "/")) {
		if (!strcmp(tok, "."))
			continue;
		if (!strcmp(tok, "..")) {
			if (n)
				n--;
			continue;
		}
		if (n < 64)
			c[n++] = tok;
	}
	h = (h ^ (unsigned char)tolower((unsigned char)full[0])) * 16777619u;
	for (i = 0; i < n; i++) {
		h = (h ^ '/') * 16777619u;
		for (p = c[i]; *p; p++)
			h = (h ^ (unsigned char)tolower((unsigned char)*p)) * 16777619u;
	}
	return h ? h : 1;
}

/* /dev/null, /dev/zero, /dev/random and /dev/urandom are the backend's devices (backend_board/fdesc.cpp) under any
 * name for them: the same normalised path, so the same hash. Linux's numbers, as the backend's fstat. */
static int is_device(const char *path)
{
	static const char *const name[5] = { "/dev/null", "/dev/zero", "/dev/random", "/dev/urandom", "/dev/tty" };
	static const int dev[5] = { (1 << 8) | 3, (1 << 8) | 5, (1 << 8) | 8, (1 << 8) | 9, (5 << 8) | 0 };
	static unsigned int hash[5];
	unsigned int h = path_ino(path);
	int i;

	for (i = 0; i < 5; i++) {
		if (!hash[i])
			hash[i] = path_ino(name[i]);
		if (h == hash[i])
			return dev[i];
	}
	return 0;
}

int phe_stat(const char *path, struct stat *st)
{
	int r = phe_libc_stat(path, st), dev;

	if (r == 0 && st->st_ino == 0)
		st->st_ino = path_ino(path);
	if (r == 0 && S_ISDIR(st->st_mode))
		st->st_size = 0;			/* undefined for a drive root (/mnt/e): a size means nothing for a folder here */
	if (r == 0 && !S_ISDIR(st->st_mode) && (dev = is_device(path)) != 0) {
		st->st_mode = S_IFCHR | 0666;		/* the backend's devices; C:/dev holds their names (zsh) */
		st->st_rdev = dev;
		st->st_size = 0;
	}
	if (r == 0 && st->st_blocks == 0 && st->st_size > 0)
		st->st_blocks = (st->st_size + 511) / 512;	/* 0 in P.I.P.S.: du counts 512-byte blocks */
	return r;
}

int phe_lstat(const char *path, struct stat *st)
{
	int r = lstat(path, st), dev;

	if (r == 0 && st->st_ino == 0)
		st->st_ino = path_ino(path);
	if (r == 0 && S_ISDIR(st->st_mode))
		st->st_size = 0;			/* undefined for a drive root (/mnt/e): a size means nothing for a folder here */
	if (r == 0 && !S_ISDIR(st->st_mode) && (dev = is_device(path)) != 0) {
		st->st_mode = S_IFCHR | 0666;		/* the backend's devices; C:/dev holds their names (zsh) */
		st->st_rdev = dev;
		st->st_size = 0;
	}
	if (r == 0 && st->st_blocks == 0 && st->st_size > 0)
		st->st_blocks = (st->st_size + 511) / 512;	/* 0 in P.I.P.S.: du counts 512-byte blocks */
	return r;
}

/* ---- local time: UTC without a time zone server (phe_tz.cpp) ---- */
struct tm *phe_localtime(const time_t *t)
{
	return phe_tz_available() ? localtime(t) : gmtime(t);
}

/* days since 1970-01-01 of a proleptic Gregorian date (month 1-12) */
static long days_from_civil(long y, long m, long d)
{
	long era, yoe, doy, doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

time_t phe_mktime(struct tm *tm)
{
	long y, mon, days;
	time_t t;

	if (phe_tz_available())
		return mktime(tm);
	y = tm->tm_year + 1900L + tm->tm_mon / 12;
	mon = tm->tm_mon % 12;
	if (mon < 0) {
		mon += 12;
		y--;
	}
	days = days_from_civil(y, mon + 1, 1) + tm->tm_mday - 1;
	t = (time_t)days * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec;
	*tm = *gmtime(&t);			/* normalised fields, tm_wday and tm_yday, as mktime gives them */
	return t;
}

/* ---- mknod: Symbian has no device nodes or fifos in the file system ---- */
int phe_mknod(const char *path, mode_t mode, dev_t dev)
{
	(void)path; (void)mode; (void)dev;
	errno = EPERM;
	return -1;
}

/* ---- the *at() calls ---- */
#define AT_CALL(expr) \
	char *p = at_path(dirfd, name); \
	int r; \
	if (!p) \
		return -1; \
	r = (expr); \
	free(p); \
	return r

int phe_fstatat(int dirfd, const char *name, struct stat *st, int flags)
{
	AT_CALL((flags & AT_SYMLINK_NOFOLLOW) ? phe_lstat(p, st) : phe_stat(p, st));
}

int phe_faccessat(int dirfd, const char *name, int mode, int flags)
{
	(void)flags;
	AT_CALL(access(p, mode));
}

int phe_unlinkat(int dirfd, const char *name, int flags)
{
	AT_CALL((flags & AT_REMOVEDIR) ? rmdir(p) : unlink(p));
}

int phe_fchownat(int dirfd, const char *name, uid_t uid, gid_t gid, int flags)
{
	/* Symbian files have no owners: accepted and ignored, as long as the file is there */
	struct stat st;
	(void)uid;
	(void)gid;
	(void)flags;
	AT_CALL(lstat(p, &st));
}

int phe_fchmodat(int dirfd, const char *name, mode_t mode, int flags)
{
	(void)flags;
	AT_CALL(chmod(p, mode));
}

int phe_mkdirat(int dirfd, const char *name, mode_t mode)
{
	AT_CALL(mkdir(p, mode));
}

ssize_t phe_readlinkat(int dirfd, const char *name, char *buf, size_t n)
{
	char *p = at_path(dirfd, name);
	ssize_t r;

	if (!p)
		return -1;
	r = readlink(p, buf, n);
	free(p);
	return r;
}

int phe_renameat(int ofd, const char *oname, int nfd, const char *nname)
{
	char *o = at_path(ofd, oname), *n = o ? at_path(nfd, nname) : 0;
	int r = -1;

	if (o && n)
		r = rename(o, n);
	free(o);
	free(n);
	return r;
}

int phe_symlinkat(const char *target, int dirfd, const char *name)
{
	AT_CALL(symlink(target, p));
}

int phe_linkat(int ofd, const char *oname, int nfd, const char *nname, int flags)
{
	char *o = at_path(ofd, oname), *n = o ? at_path(nfd, nname) : 0;
	int r = -1;

	(void)flags;
	if (o && n)
		r = link(o, n);
	free(o);
	free(n);
	return r;
}

/* utimes() takes microseconds and no UTIME_NOW/UTIME_OMIT: an omitted time keeps the file's own */
int phe_utimensat(int dirfd, const char *name, const struct timespec ts[2], int flags)
{
	struct timeval tv[2];
	struct stat st;
	char *p = at_path(dirfd, name);
	int i, r;

	(void)flags;
	if (!p)
		return -1;
	if (!ts || (ts[0].tv_nsec == UTIME_NOW && ts[1].tv_nsec == UTIME_NOW)) {
		r = utimes(p, 0);
	} else if ((r = stat(p, &st)) == 0) {
		for (i = 0; i < 2; i++) {
			if (ts[i].tv_nsec == UTIME_OMIT) {
				tv[i].tv_sec = i ? st.st_mtime : st.st_atime;
				tv[i].tv_usec = 0;
			} else if (ts[i].tv_nsec == UTIME_NOW) {
				tv[i].tv_sec = time(0);
				tv[i].tv_usec = 0;
			} else {
				tv[i].tv_sec = ts[i].tv_sec;
				tv[i].tv_usec = ts[i].tv_nsec / 1000;
			}
		}
		r = utimes(p, tv);
	}
	free(p);
	return r;
}

int phe_futimens(int fd, const struct timespec ts[2])
{
	/* no time setting by fd in P.I.P.S.; cp -p sets the times by name (utimensat) as well */
	(void)fd;
	(void)ts;
	return 0;
}

/* ---- getline / getdelim ---- */
ssize_t phe_getdelim(char **line, size_t *cap, int delim, FILE *f)
{
	size_t n = 0;
	int c;

	if (!line || !cap) {
		errno = EINVAL;
		return -1;
	}
	if (!*line || !*cap) {
		*cap = 128;
		if (!(*line = malloc(*cap)))
			return -1;
	}
	while ((c = getc(f)) != EOF) {
		if (n + 2 > *cap) {
			size_t nc = *cap * 2;
			char *nl = realloc(*line, nc);
			if (!nl)
				return -1;
			*line = nl;
			*cap = nc;
		}
		(*line)[n++] = (char)c;
		if (c == delim)
			break;
	}
	(*line)[n] = 0;
	return n ? (ssize_t)n : -1;
}

ssize_t phe_getline(char **line, size_t *cap, FILE *f)
{
	return phe_getdelim(line, cap, '\n', f);
}

/* ---- fnmatch (POSIX shell patterns: * ? [...] [!...], FNM_PATHNAME, FNM_PERIOD, FNM_NOESCAPE) ---- */
static int match_class(const char **pp, int c, int flags)
{
	const char *p = *pp;
	int neg = 0, ok = 0, first = 1;

	if (*p == '!' || *p == '^') {
		neg = 1;
		p++;
	}
	while (*p && (first || *p != ']')) {
		int lo, hi;
		first = 0;
		if (*p == '\\' && !(flags & FNM_NOESCAPE) && p[1])
			p++;
		lo = (unsigned char)*p++;
		hi = lo;
		if (*p == '-' && p[1] && p[1] != ']') {
			p++;
			if (*p == '\\' && !(flags & FNM_NOESCAPE) && p[1])
				p++;
			hi = (unsigned char)*p++;
		}
		if (c >= lo && c <= hi)
			ok = 1;
	}
	if (*p != ']')
		return -1;			/* no closing ]: the [ is literal */
	*pp = p + 1;
	return ok != neg;
}

static int fnm(const char *p, const char *s, int flags, int start)
{
	for (;;) {
		int c = (unsigned char)*s;
		switch (*p) {
		case 0:
			return c == 0 ? 0 : FNM_NOMATCH;
		case '?':
			if (!c || ((flags & FNM_PATHNAME) && c == '/') ||
			    ((flags & FNM_PERIOD) && c == '.' && start))
				return FNM_NOMATCH;
			p++;
			s++;
			break;
		case '*':
			while (*p == '*')
				p++;
			if ((flags & FNM_PERIOD) && c == '.' && start)
				return FNM_NOMATCH;
			for (;; s++) {
				if (!fnm(p, s, flags, 0))
					return 0;
				if (!*s || ((flags & FNM_PATHNAME) && *s == '/'))
					return FNM_NOMATCH;
			}
		case '[': {
			const char *q = p + 1;
			int r;
			if (!c || ((flags & FNM_PATHNAME) && c == '/') ||
			    ((flags & FNM_PERIOD) && c == '.' && start))
				return FNM_NOMATCH;
			r = match_class(&q, c, flags);
			if (r < 0) {
				if (c != '[')
					return FNM_NOMATCH;
				p++;
			} else if (!r) {
				return FNM_NOMATCH;
			} else {
				p = q;
			}
			s++;
			break;
		}
		case '\\':
			if (!(flags & FNM_NOESCAPE) && p[1])
				p++;
			/* fall through */
		default:
			if (*p != c)
				return FNM_NOMATCH;
			p++;
			s++;
			break;
		}
		start = (flags & FNM_PATHNAME) && s[-1] == '/';
	}
}

int phe_fnmatch(const char *pattern, const char *string, int flags)
{
	return fnm(pattern, string, flags, 1);
}

/* ---- basename / dirname (POSIX: may modify the argument; "/" stays "/", "" and no slash give ".") ---- */
static int is_sep(char c)
{
	return c == '/' || c == '\\';
}

char *phe_basename(char *p)
{
	char *e, *b;

	if (!p || !*p)
		return ".";
	e = p + strlen(p) - 1;
	while (e > p && is_sep(*e))
		*e-- = 0;
	if (is_sep(*e))
		return p;			/* only separators */
	for (b = e; b > p && !is_sep(b[-1]); b--)
		;
	return b;
}

char *phe_dirname(char *p)
{
	char *e;

	if (!p || !*p)
		return ".";
	e = p + strlen(p) - 1;
	while (e > p && is_sep(*e))
		e--;			/* trailing separators */
	while (e > p && !is_sep(*e))
		e--;			/* the last component */
	if (!is_sep(*e))
		return ".";
	while (e > p && is_sep(e[-1]))
		e--;			/* the separators before it */
	if (e == p)
		e++;			/* the root stays */
	*e = 0;
	return p;
}

/* read only: the bytes go through a pipe (the libc's fmemopen is a stub; a temporary file needs a writable folder):
 * written in full before the read end is handed out, so they must fit the pipe (64 KiB, ftable.cpp KDefaultPipeSz):
 * grep's and sed's patterns and scripts do */
FILE *phe_fmemopen(void *buf, size_t size, const char *mode)
{
	int fds[2];
	size_t done = 0;
	FILE *f;

	if (!mode || mode[0] != 'r' || strchr(mode, '+')) {
		errno = EINVAL;
		return 0;
	}
	if (pipe(fds) < 0)
		return 0;
	while (done < size) {
		ssize_t w = write(fds[1], (const char *)buf + done, size - done);
		if (w <= 0) {
			close(fds[0]);
			close(fds[1]);
			errno = EFBIG;
			return 0;
		}
		done += (size_t)w;
	}
	close(fds[1]);
	if (!(f = fdopen(fds[0], "r")))
		close(fds[0]);
	return f;
}

/* tsearch: an unbalanced binary tree is enough for du's set of (dev, ino); the node starts with the key pointer, as
 * POSIX promises the caller */
struct phe_tnode {
	const void *key;
	struct phe_tnode *left, *right;
};

void *phe_tsearch(const void *key, void **rootp, int (*cmp)(const void *, const void *))
{
	struct phe_tnode **n;

	if (!rootp)
		return 0;
	n = (struct phe_tnode **)rootp;
	while (*n) {
		int c = cmp(key, (*n)->key);
		if (!c)
			return *n;
		n = c < 0 ? &(*n)->left : &(*n)->right;
	}
	if (!(*n = malloc(sizeof **n)))
		return 0;
	(*n)->key = key;
	(*n)->left = (*n)->right = 0;
	return *n;
}

int phe_unsetenv(const char *name)
{
	unsetenv(name);
	return 0;
}

/* ---- fork() + execvp() ---- */
jmp_buf phe_fork_jb;
int phe_fork_pending;
pid_t phe_fork_pid;
extern char **environ;

int phe_execvp(const char *file, char *const argv[])
{
	pid_t pid;
	int r = phe_spawn(&pid, file, argv, environ, 0, 0, 0), st;

	if (phe_fork_pending) {
		phe_fork_pid = r ? -1 : pid;
		if (r)
			errno = r;
		longjmp(phe_fork_jb, 1);	/* back to fork(), in the parent */
	}
	if (r) {
		errno = r;
		return -1;
	}
	while (waitpid(pid, &st, 0) < 0)
		if (errno != EINTR)
			_exit(127);
	if (WIFEXITED(st))
		_exit(WEXITSTATUS(st));
	_exit(128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0));
	return -1;
}

int phe_execlp(const char *file, const char *arg, ...)
{
	const char *argv[64];
	int n = 0;
	va_list ap;

	argv[n++] = arg;
	va_start(ap, arg);
	while (arg && n < 63)
		arg = argv[n++] = va_arg(ap, const char *);
	va_end(ap);
	argv[n] = 0;
	return phe_execvp(file, (char *const *)argv);
}

static size_t xrun(const char *tmpl)
{
	size_t len = strlen(tmpl), x = len;

	while (x > 0 && tmpl[x - 1] == 'X')	/* every trailing X (mktemp's template has ten) */
		x--;
	return len - x;
}

static void xfill(char *tmpl, size_t n)
{
	static const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	static int seeded;
	size_t len = strlen(tmpl), i;

	if (!seeded) {
		srand((unsigned)time(0) ^ (unsigned)getpid() << 8);
		seeded = 1;
	}
	for (i = len - n; i < len; i++)
		tmpl[i] = chars[rand() % (sizeof chars - 1)];
}

char *phe_mkdtemp(char *tmpl)
{
	size_t n = xrun(tmpl);
	int tries;

	if (n < 6) {
		errno = EINVAL;
		return 0;
	}
	for (tries = 0; tries < 100; tries++) {
		xfill(tmpl, n);
		if (mkdir(tmpl, 0700) == 0)
			return tmpl;
		if (errno != EEXIST)
			return 0;
	}
	return 0;
}

int phe_mkstemp(char *tmpl)
{
	size_t n = xrun(tmpl);
	int tries, fd;

	if (n < 6) {
		errno = EINVAL;
		return -1;
	}
	for (tries = 0; tries < 100; tries++) {
		xfill(tmpl, n);
		if ((fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL, 0600)) >= 0)
			return fd;
		if (errno != EEXIST)
			return -1;
	}
	return -1;
}

char *phe_ttyname(int fd)
{
	static char name[] = "/dev/tty";

	if (!isatty(fd)) {
		errno = ENOTTY;
		return 0;
	}
	return name;
}

char *phe_getlogin(void)
{
	char *n = getenv("LOGNAME");

	return n && *n ? n : (char *)"user";
}

void phe_sync(void)
{
}

clock_t phe_times(struct tms *t)
{
	struct timeval tv;

	if (t)
		t->tms_utime = t->tms_stime = t->tms_cutime = t->tms_cstime = 0;
	gettimeofday(&tv, 0);
	return (clock_t)(tv.tv_sec * sysconf(_SC_CLK_TCK) + tv.tv_usec / (1000000 / sysconf(_SC_CLK_TCK)));
}

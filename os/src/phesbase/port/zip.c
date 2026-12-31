// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* zip.c -- zip [-rjq] [-0..-9] archive[.zip] file... [-x pattern...]: puts files into a zip archive on the platform's
 * zlib. An archive that is there is added to: a member of the same name is replaced, the others stay as they are.
 * zip -d archive pattern... takes members out. -r with everything in the folders, -j without the folders' names,
 * -q quiet, -0 stored to -9 smallest. The new archive is written beside the old one and takes its place when it is
 * complete. Archives below 2 GB, no encryption. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "util.h"

#define PIECE 32768
#define MOST 0x7fff0000UL

struct entry {
	char *name, *path;		/* in the archive, here */
	int dir;
	mode_t mode;
	time_t mtime;
};

static struct entry *all;
static size_t count, room;
static char **leave;			/* -x */
static int nleave, recurse, junk, quiet, level = 6, missing;
static char *archive_name;		/* as a member's name: an archive does not go into itself */
static char temp[PATH_MAX];
static FILE *out;
static unsigned long pos;
static unsigned char *dir;		/* the new central directory */
static size_t dirlen, dirroom;
static unsigned members;
static unsigned char inbuf[PIECE], outbuf[PIECE];

static void
usage(void)
{
	enprintf(16, "usage: %s [-rjq] [-0..-9] archive[.zip] file ... [-x pattern ...]\n"
	             "       %s -d archive[.zip] pattern ...\n", argv0, argv0);
}

static void
fail(int status, const char *what, const char *why)
{
	if (out) {
		fclose(out);
		unlink(temp);
	}
	enprintf(status, "%s: %s\n", what, why);
}

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long le32(const unsigned char *p) { return le16(p) | (unsigned long)le16(p + 2) << 16; }
static void set16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void set32(unsigned char *p, unsigned long v) { set16(p, v & 0xffff); set16(p + 2, v >> 16 & 0xffff); }

static void
put(const void *b, size_t n)
{
	if (fwrite(b, 1, n, out) != n)
		fail(14, temp, strerror(errno));
	pos += n;
	if (pos > MOST)
		fail(6, archive_name, "the archive would be larger than 2 GB");
}

static void
at(unsigned long where)
{
	if (fseek(out, (long)where, SEEK_SET))
		fail(14, temp, strerror(errno));
	pos = where;
}

/* the path as a member's name: no drive, no root, "." and ".." resolved as far as they can be */
static char *
member(const char *path)
{
	char *name = estrdup(path), *r, *w, *e;
	size_t n;

	for (r = name; *r; r++)
		if (*r == '\\')
			*r = '/';
	r = name;
	if (*r && r[1] == ':')
		r += 2;
	for (w = name; *r; r = e) {
		while (*r == '/')
			r++;
		if (!*r)
			break;
		for (e = r; *e && *e != '/'; e++)
			;
		n = e - r;
		if (n == 1 && *r == '.')
			continue;
		if (n == 2 && r[0] == '.' && r[1] == '.') {
			while (w > name && *--w != '/')
				;
			continue;
		}
		if (w > name)
			*w++ = '/';
		memmove(w, r, n);
		w += n;
	}
	*w = 0;
	return name;
}

static int
left_out(const char *name)
{
	int i;

	for (i = 0; i < nleave; i++)
		if (!fnmatch(leave[i], name, 0))
			return 1;
	return 0;
}

static int
order(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static void add(const char *path);

static void
inside(const char *path)
{
	char **names = NULL, full[PATH_MAX];
	size_t n = 0, i, len = strlen(path);
	struct dirent *d;
	DIR *dp;

	if (!(dp = opendir(path))) {
		weprintf("%s:", path);
		missing = 1;
		return;
	}
	while ((d = readdir(dp))) {
		if (!strcmp(d->d_name, ".") || !strcmp(d->d_name, ".."))
			continue;
		names = ereallocarray(names, n + 1, sizeof *names);
		names[n++] = estrdup(d->d_name);
	}
	closedir(dp);
	if (n)
		qsort(names, n, sizeof *names, order);
	for (i = 0; i < n; i++) {
		if ((size_t)snprintf(full, sizeof full, "%s%s%s", path, len && path[len - 1] == '/' ? "" : "/", names[i]) < sizeof full)
			add(full);
		else {
			weprintf("%s/%s: the name is too long\n", path, names[i]);
			missing = 1;
		}
		free(names[i]);
	}
	free(names);
}

static void
add(const char *path)
{
	struct stat st;
	struct entry *e;
	char *name, *base;
	size_t i, n;
	int isdir;

	if (stat(path, &st) < 0 || (!S_ISDIR(st.st_mode) && access(path, R_OK) < 0)) {
		weprintf("%s:", path);
		missing = 1;
		return;
	}
	isdir = S_ISDIR(st.st_mode);
	if (!isdir && !S_ISREG(st.st_mode)) {
		weprintf("%s: not a file or folder, left out\n", path);
		return;
	}
	name = member(path);
	if (junk && (base = strrchr(name, '/')))
		memmove(name, base + 1, strlen(base + 1) + 1);
	n = strlen(name);
	if (isdir && n && !junk) {
		name = erealloc(name, n + 2);
		strcpy(name + n, "/");
	}
	if (n && !(isdir && junk) && strcmp(name, archive_name) && !left_out(name)) {
		for (i = 0; i < count && strcmp(all[i].name, name); i++)
			;
		if (i == count) {
			if (count == room)
				all = ereallocarray(all, room = room ? 2 * room : 64, sizeof *all);
			e = &all[count++];
			e->name = name;
			e->path = estrdup(path);
			e->dir = isdir;
			e->mode = st.st_mode;
			e->mtime = st.st_mtime;
			name = NULL;
		} else if (strcmp(all[i].path, path) && !isdir) {
			weprintf("%s: %s has the same name in the archive, left out\n", path, all[i].path);
			missing = 1;
		}
	}
	free(name);
	if (isdir && recurse)
		inside(path);
}

/* room for n more bytes of the central directory */
static unsigned char *
more(size_t n)
{
	if (dirlen + n > dirroom)
		dir = erealloc(dir, dirroom = 2 * dirroom + n + 4096);
	dirlen += n;
	return dir + dirlen - n;
}

static void
store(const struct entry *e, FILE *in)
{
	unsigned char h[30], *c;
	size_t n, len = strlen(e->name);
	unsigned long start = pos, data, usize = 0, csize = 0;
	unsigned method = 0, flags = 0, date = 33, time = 0;	/* 1980-01-01 */
	uLong crc = crc32(0, 0, 0);
	struct tm *t = localtime(&e->mtime);
	const char *p;
	z_stream z;
	int r = Z_OK;

	if (t && t->tm_year >= 80 && t->tm_year < 208) {
		date = (t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday;
		time = t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2;
	}
	for (p = e->name; *p; p++)
		if (*p & 0x80)
			flags = 0x800;		/* UTF-8 */
	memset(h, 0, sizeof h);
	put(h, sizeof h);
	put(e->name, len);
	data = pos;
	if (in && level) {
		memset(&z, 0, sizeof z);
		if (deflateInit2(&z, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
			fail(4, e->path, "no memory");
		while (r != Z_STREAM_END) {
			if (!z.avail_in && !feof(in)) {
				n = fread(inbuf, 1, PIECE, in);
				if (ferror(in))
					fail(18, e->path, strerror(errno));
				crc = crc32(crc, inbuf, n);
				usize += n;
				z.next_in = inbuf;
				z.avail_in = n;
			}
			z.next_out = outbuf;
			z.avail_out = PIECE;
			r = deflate(&z, feof(in) ? Z_FINISH : Z_NO_FLUSH);
			if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR)
				fail(4, e->path, "cannot be compressed");
			put(outbuf, PIECE - z.avail_out);
		}
		deflateEnd(&z);
		csize = pos - data;
		method = 8;
		if (csize >= usize) {		/* not worth it */
			method = 0;
			at(data);
			rewind(in);
		}
	}
	if (in && !method) {
		crc = crc32(0, 0, 0);
		usize = 0;
		while ((n = fread(inbuf, 1, PIECE, in)) > 0) {
			crc = crc32(crc, inbuf, n);
			usize += n;
			put(inbuf, n);
		}
		if (ferror(in))
			fail(18, e->path, strerror(errno));
		csize = usize;
	}
	data = pos;
	set32(h, 0x04034b50);
	set16(h + 4, method ? 20 : 10);
	set16(h + 6, flags);
	set16(h + 8, method);
	set16(h + 10, time);
	set16(h + 12, date);
	set32(h + 14, crc);
	set32(h + 18, csize);
	set32(h + 22, usize);
	set16(h + 26, len);
	at(start);
	put(h, sizeof h);
	at(data);

	c = more(46 + len);
	memset(c, 0, 46);
	set32(c, 0x02014b50);
	set16(c + 4, 3 << 8 | 20);		/* the attributes are Unix modes */
	memcpy(c + 6, h + 4, 24);		/* from the version needed to the length of the name */
	set32(c + 38, (unsigned long)(e->mode & 0xffff) << 16 | (e->dir ? 0x10 : 0));
	set32(c + 42, start);
	memcpy(c + 46, e->name, len);
	members++;
	if (!quiet) {
		if (method)
			printf("  adding: %s (deflated %lu%%)\n", e->name, 100 - (unsigned long)(100.0 * csize / usize + 0.5));
		else
			printf("  adding: %s (stored 0%%)\n", e->name);
	}
}

static void
copy(FILE *in, unsigned long n, const char *archive)
{
	size_t k;

	for (; n; n -= k) {
		if (!(k = fread(inbuf, 1, n < PIECE ? n : PIECE, in)))
			fail(3, archive, "is damaged, nothing changed");
		put(inbuf, k);
	}
}

/* what stays of the archive that is there. ndrop patterns: the members to take out; none: those that come anew go */
static unsigned
keep(FILE *in, const char *archive, char **drop, int ndrop)
{
	unsigned char *tail, *old, *e, *c, h[30];
	unsigned long size, back, len, dirsize, off, csize, start;
	unsigned n, k, nlen, gone = 0;
	char *name;
	size_t i;
	int j, out_it;
	long end;

	if (fseek(in, 0, SEEK_END) || (end = ftell(in)) < 0 || (unsigned long)end > MOST)
		fail(3, archive, "is too large");
	size = end;
	back = size < 65557 ? size : 65557;
	if (back < 22)
		fail(3, archive, "is not a zip archive, nothing changed");
	tail = emalloc(back);
	if (fseek(in, (long)(size - back), SEEK_SET) || fread(tail, 1, back, in) != back)
		fail(3, archive, "cannot be read");
	for (e = tail + back - 22; e > tail && le32(e) != 0x06054b50; e--)
		;
	if (le32(e) != 0x06054b50)
		fail(3, archive, "is not a zip archive, nothing changed");
	n = le16(e + 10);
	len = le32(e + 12);
	off = le32(e + 16);
	if (n == 0xffff || off == 0xffffffffUL)
		fail(3, archive, "is a zip64 archive, which this zip does not change");
	if (len > size || off > size - len)
		fail(3, archive, "is damaged, nothing changed");
	free(tail);
	old = emalloc(len + 1);
	if (fseek(in, (long)off, SEEK_SET) || fread(old, 1, len, in) != len)
		fail(3, archive, "cannot be read");
	dirsize = len;
	for (e = old, k = 0; k < n; k++, e += len) {
		if (e + 46 > old + dirsize || le32(e) != 0x02014b50)
			fail(3, archive, "is damaged, nothing changed");
		nlen = le16(e + 28);
		len = 46UL + nlen + le16(e + 30) + le16(e + 32);
		if (len > (unsigned long)(old + dirsize - e))
			fail(3, archive, "is damaged, nothing changed");
		name = emalloc(nlen + 1);
		memcpy(name, e + 46, nlen);
		name[nlen] = 0;
		out_it = 0;
		for (j = 0; j < ndrop && !out_it; j++)
			out_it = !fnmatch(drop[j], name, 0);
		for (i = 0; !ndrop && i < count && !out_it; i++)
			out_it = !strcmp(all[i].name, name);
		if (out_it) {
			gone++;
			if (ndrop && !quiet)
				printf("deleting: %s\n", name);
			free(name);
			continue;
		}
		free(name);
		/* the member as it stands there: its own header, name, extra field, data */
		csize = le32(e + 20);
		if (fseek(in, (long)le32(e + 42), SEEK_SET) || fread(h, 1, 30, in) != 30 || le32(h) != 0x04034b50)
			fail(3, archive, "is damaged, nothing changed");
		start = pos;
		put(h, 30);
		copy(in, (unsigned long)le16(h + 26) + le16(h + 28), archive);
		copy(in, csize, archive);
		if (le16(h + 6) & 8) {		/* its sizes stand behind the data */
			set32(h, 0x08074b50);
			memcpy(h + 4, e + 16, 12);
			put(h, 16);
		}
		c = more(len);
		memcpy(c, e, len);
		set32(c + 42, start);
		members++;
	}
	free(old);
	return gone;
}

int
main(int argc, char *argv[])
{
	char **what, archive[PATH_MAX], *base, *o;
	unsigned char end[22];
	int i, n = 0, delete = 0, options = 1, skipping = 0;
	unsigned long start;
	unsigned gone = 0;
	struct stat st;
	mode_t mask;
	FILE *old, *in;
	size_t k;
	int fd;

	argv0 = argv[0];
	what = ereallocarray(NULL, argc + 1, sizeof *what);
	leave = ereallocarray(NULL, argc + 1, sizeof *leave);
	/* options may stand anywhere: "zip a.zip -r folder" is usual */
	for (i = 1; i < argc; i++) {
		if (!options || argv[i][0] != '-' || !argv[i][1]) {
			if (skipping)
				leave[nleave++] = argv[i];
			else
				what[n++] = argv[i];
			continue;
		}
		skipping = 0;
		if (!strcmp(argv[i], "--")) {
			options = 0;
			continue;
		}
		for (o = argv[i] + 1; *o; o++) {
			if (*o == 'r')
				recurse = 1;
			else if (*o == 'j')
				junk = 1;
			else if (*o == 'q')
				quiet = 1;
			else if (*o == 'd')
				delete = 1;
			else if (*o == 'x')
				skipping = 1;
			else if (*o >= '0' && *o <= '9')
				level = *o - '0';
			else
				usage();
		}
	}
	if (n < 2)
		usage();
	base = strrchr(what[0], '/') ? strrchr(what[0], '/') + 1 : what[0];
	if (!*base || (size_t)snprintf(archive, sizeof archive, "%s%s", what[0], strchr(base, '.') ? "" : ".zip") >= sizeof archive - 8)
		enprintf(16, "%s: not a name for an archive\n", what[0]);
	archive_name = member(archive);
	if (!delete) {
		for (i = 1; i < n; i++)
			add(what[i]);
		if (!count)
			enprintf(12, "nothing to do: %s\n", archive);
	}
	if (!(old = fopen(archive, "rb")) && (errno != ENOENT || delete))
		enprintf(delete && errno == ENOENT ? 13 : 15, "%s:", archive);
	if (old && (fstat(fileno(old), &st) < 0 || !S_ISREG(st.st_mode)))
		enprintf(15, "%s: not a file\n", archive);

	strcpy(temp, archive);
	base = strrchr(temp, '/') ? strrchr(temp, '/') + 1 : temp;
	if ((size_t)(base - temp) + 9 > sizeof temp)
		enprintf(16, "%s: the name is too long\n", archive);
	strcpy(base, "ziXXXXXX");
	if ((fd = mkstemp(temp)) < 0 || !(out = fdopen(fd, "w+b")))
		enprintf(15, "%s:", temp);

	if (old)
		gone = keep(old, archive, what + 1, delete ? n - 1 : 0);
	if (delete && !gone)
		fail(12, archive, "no member has such a name");
	for (k = 0; k < count; k++) {
		in = NULL;
		if (!all[k].dir && !(in = fopen(all[k].path, "rb")))
			fail(18, all[k].path, strerror(errno));
		store(&all[k], in);
		if (in)
			fclose(in);
		if (members >= 0xffff)
			fail(6, archive, "more than 65534 members");
	}

	start = pos;
	put(dir ? dir : end, dirlen);
	memset(end, 0, sizeof end);
	set32(end, 0x06054b50);
	set16(end + 8, members);
	set16(end + 10, members);
	set32(end + 12, dirlen);
	set32(end + 16, start);
	put(end, sizeof end);
	/* a member that did not become smaller was written over its first attempt: nothing of that may stand behind the end */
	if (fflush(out) || ftruncate(fileno(out), (off_t)pos) || fclose(out)) {
		out = NULL;
		unlink(temp);
		enprintf(14, "%s:", archive);
	}
	out = NULL;
	if (old) {
		fclose(old);
	} else {
		mask = umask(0);
		umask(mask);
		st.st_mode = 0666 & ~mask;
	}
	chmod(temp, st.st_mode & 0777);
	if (rename(temp, archive) < 0) {
		weprintf("%s cannot take the name %s:", temp, archive);
		return 15;
	}
	return fshut(stdout, "<stdout>") ? 14 : missing ? 18 : 0;
}

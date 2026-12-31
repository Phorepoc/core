/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * unzip.c -- unzip [-l | -p | -t] [-nojq] [-d folder] archive[.zip] [name...]: lists or unpacks a zip archive on the
 * platform's zlib (libz.dll). -l list, -p to standard output, -t test, -o write over files that are there, -n leave
 * them alone (as without -o), -j without folders, -q quiet. The names may hold * and ?. Stored and deflated members
 * below 4 GB; no encryption. A member whose name leads out of the folder is not unpacked.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include "phe_start.h"

#define PIECE 32768

static int overwrite, junk, quiet, mode;	/* mode: 0 unpack, 'l', 'p', 't' */
static const char *folder;
static unsigned char inbuf[PIECE], outbuf[PIECE];

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long le32(const unsigned char *p) { return le16(p) | (unsigned long)le16(p + 2) << 16; }

static int match(const char *pat, const char *s)
{
	for (; *pat; pat++, s++) {
		if (*pat == '*') {
			while (*pat == '*')
				pat++;
			if (!*pat)
				return 1;
			for (; *s; s++)
				if (match(pat, s))
					return 1;
			return 0;
		}
		if (!*s || (*pat != '?' && *pat != *s))
			return 0;
	}
	return !*s;
}

/* a name of the archive as a place below the folder: no drive, no root, no "..", nothing Windows style */
static int harmless(char *name)
{
	char *p, *e;

	for (p = name; *p; p++)
		if (*p == '\\')
			*p = '/';
	if (!*name || *name == '/' || strchr(name, ':'))
		return 0;
	for (p = name; p; p = e ? e + 1 : 0) {
		e = strchr(p, '/');
		if (!strncmp(p, "..", 2) && (p[2] == '/' || !p[2]))
			return 0;
	}
	return 1;
}

static void folders(char *path)
{
	char *p;

	for (p = path + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(path, 0777);
			*p = '/';
		}
}

/* one member, its data at the file position; 0 or what is wrong with it */
static const char *unpack(FILE *f, FILE *out, int method, unsigned long csize, unsigned long usize, unsigned long crc)
{
	uLong c = crc32(0, 0, 0);
	unsigned long done = 0;
	const char *bad = 0;
	z_stream z;
	size_t n;
	int r = Z_OK;

	if (method == 0) {
		while (csize && (n = fread(inbuf, 1, csize < PIECE ? csize : PIECE, f)) > 0) {
			c = crc32(c, inbuf, n);
			if (out && fwrite(inbuf, 1, n, out) != n)
				return "cannot be written";
			csize -= n;
			done += n;
		}
	} else {
		memset(&z, 0, sizeof z);
		if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
			return "no memory";
		while (r == Z_OK && !bad) {
			if (!z.avail_in) {
				n = csize ? fread(inbuf, 1, csize < PIECE ? csize : PIECE, f) : 0;
				csize -= n;
				z.next_in = inbuf;
				z.avail_in = n;
				if (!n)
					break;
			}
			z.next_out = outbuf;
			z.avail_out = PIECE;
			r = inflate(&z, Z_NO_FLUSH);
			n = PIECE - z.avail_out;
			c = crc32(c, outbuf, n);
			done += n;
			if (done > usize)
				bad = "is longer than it says";
			else if (out && n && fwrite(outbuf, 1, n, out) != n)
				bad = "cannot be written";
			if (r == Z_BUF_ERROR)
				r = Z_OK;
		}
		inflateEnd(&z);
		if (!bad && r != Z_STREAM_END)
			bad = "is damaged";
	}
	if (!bad && (done != usize || c != crc))
		bad = "is damaged";
	return bad;
}

int main(int argc, char **argv)
{
	unsigned char *tail, *dir = 0, *e, local[30];
	char path[512], name[400], *zip = 0;
	unsigned long dirsize, diroff, csize, usize, off, total = 0;
	unsigned count, k, nlen, flags, method, shown = 0;
	long size, back;
	int i, a, rc = 0;
	const char *bad, *base;
	struct stat st;
	FILE *f, *out;

	for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1]; i++)
		for (const char *o = argv[i] + 1; *o; o++) {
			if (*o == 'l' || *o == 'p' || *o == 't')
				mode = *o;
			else if (*o == 'o')
				overwrite = 1;
			else if (*o == 'n')
				overwrite = 0;
			else if (*o == 'j')
				junk = 1;
			else if (*o == 'q')
				quiet = 1;
			else if (*o == 'd' && !o[1] && i + 1 < argc) {
				folder = argv[++i];
				break;
			} else
				goto usage;
		}
	if (i >= argc)
		goto usage;
	snprintf(path, sizeof path, "%s", argv[i]);
	if (!(f = fopen(path, "rb"))) {
		snprintf(path, sizeof path, "%s.zip", argv[i]);
		f = fopen(path, "rb");
	}
	if (!f) {
		fprintf(stderr, "unzip: %s: %s\n", argv[i], strerror(errno));
		return 9;
	}
	zip = argv[i++];
	/* "-d folder" also stands behind the archive and the names, as people write it */
	if (i + 1 < argc && !strcmp(argv[argc - 2], "-d")) {
		folder = argv[argc - 1];
		argc -= 2;
	}

	/* the end record: in the last 64 KB, behind it only a comment */
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	back = size < 65557 ? size : 65557;
	if (back < 22 || !(tail = malloc(back)))
		goto notzip;
	fseek(f, size - back, SEEK_SET);
	if (fread(tail, 1, back, f) != (size_t)back)
		goto notzip;
	for (e = tail + back - 22; e >= tail && le32(e) != 0x06054b50; e--)
		;
	if (e < tail)
		goto notzip;
	count = le16(e + 10);
	dirsize = le32(e + 12);
	diroff = le32(e + 16);
	free(tail);
	if (diroff == 0xffffffffUL || count == 0xffff) {
		fprintf(stderr, "unzip: %s: a zip64 archive, which this unzip does not read\n", zip);
		return 3;
	}
	if (dirsize > (unsigned long)size || diroff > (unsigned long)size - dirsize || !(dir = malloc(dirsize + 1)))
		goto notzip;
	fseek(f, diroff, SEEK_SET);
	if (fread(dir, 1, dirsize, f) != dirsize)
		goto notzip;

	if (mode == 'l')
		printf("  Length      Date    Time    Name\n---------  ---------- -----   ----\n");
	for (e = dir, k = 0; k < count; k++) {
		if (e + 46 > dir + dirsize || le32(e) != 0x02014b50)
			goto notzip;
		flags = le16(e + 8);
		method = le16(e + 10);
		csize = le32(e + 20);
		usize = le32(e + 24);
		off = le32(e + 42);
		nlen = le16(e + 28);
		if (e + 46 + nlen > dir + dirsize)
			goto notzip;
		snprintf(name, sizeof name, "%.*s", (int)nlen, (char *)e + 46);
		const unsigned t = le16(e + 12), d = le16(e + 14);
		const unsigned long crc = le32(e + 16);
		e += 46 + nlen + le16(e + 30) + le16(e + 32);
		for (a = i; a < argc && !match(argv[a], name); a++)
			;
		if (a == argc && i < argc)
			continue;
		shown++;
		if (mode == 'l') {
			printf("%9lu  %04u-%02u-%02u %02u:%02u   %s\n", usize, 1980 + (d >> 9), d >> 5 & 15, d & 31, t >> 11, t >> 5 & 63, name);
			total += usize;
			continue;
		}
		if (nlen >= sizeof name || !harmless(name)) {
			fprintf(stderr, "unzip: %s: leads out of the folder, left out\n", name);
			rc = 1;
			continue;
		}
		if (name[strlen(name) - 1] == '/') {
			if (!mode && !junk) {
				snprintf(path, sizeof path, "%s%s%s", folder ? folder : "", folder ? "/" : "", name);
				folders(path);
			}
			continue;
		}
		if ((flags & 1) || (method != 0 && method != 8)) {
			fprintf(stderr, "unzip: %s: %s, left out\n", name, flags & 1 ? "is encrypted" : "uses a method this unzip does not know");
			rc = 1;
			continue;
		}
		if (fseek(f, off, SEEK_SET) || fread(local, 1, 30, f) != 30 || le32(local) != 0x04034b50
			|| fseek(f, off + 30 + le16(local + 26) + le16(local + 28), SEEK_SET)) {
			fprintf(stderr, "unzip: %s: is damaged\n", name);
			rc = 2;
			continue;
		}
		out = 0;
		if (mode == 'p')
			out = stdout;
		else if (!mode) {
			base = junk && strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
			if ((size_t)snprintf(path, sizeof path, "%s%s%s", folder ? folder : "", folder ? "/" : "", base) >= sizeof path) {
				fprintf(stderr, "unzip: %s: the name is too long\n", name);
				rc = 1;
				continue;
			}
			if (!overwrite && stat(path, &st) == 0) {
				fprintf(stderr, "unzip: %s is there already (-o writes over it)\n", path);
				rc = 1;
				continue;
			}
			folders(path);
			if (!(out = fopen(path, "wb"))) {
				fprintf(stderr, "unzip: %s: %s\n", path, strerror(errno));
				rc = 2;
				continue;
			}
		}
		bad = unpack(f, out, method, csize, usize, crc);
		if (!mode && fclose(out) && !bad)
			bad = "cannot be written";
		if (bad) {
			fprintf(stderr, "unzip: %s: %s\n", name, bad);
			if (!mode)
				unlink(path);
			rc = 2;
		} else if (!quiet && mode != 'p')
			printf("%s %s\n", mode == 't' ? "   testing: OK " : method ? "  inflating:" : " extracting:", mode ? name : path);
	}
	if (mode == 'l')
		printf("---------                      -------\n%9lu                      %u file%s\n", total, shown, shown == 1 ? "" : "s");
	else if (!shown && i < argc) {
		fprintf(stderr, "unzip: no member has such a name\n");
		rc = 11;
	}
	fflush(stdout);
	return rc;
notzip:
	fprintf(stderr, "unzip: %s: not a zip archive, or cut off\n", zip);
	return 9;
usage:
	fprintf(stderr, "usage: unzip [-l | -p | -t] [-nojq] [-d folder] archive[.zip] [name...]\n");
	return 10;
}

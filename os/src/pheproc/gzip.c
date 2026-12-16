/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * gzip.c -- gzip [-d] [-c] [-k] [-f] [-1..-9] [file...] on the platform's zlib (libz.dll). Built three times
 * (PHE_GZIP_MODE): gzip, gunzip (= gzip -d) and zcat (= gzip -dc). No file = stdin to stdout. A file is replaced by
 * file.gz (or the .gz removed) unless -c or -k.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <zlib.h>
#include "phe_start.h"

#ifndef O_BINARY
#define O_BINARY 0
#endif

#ifndef PHE_GZIP_MODE
#define PHE_GZIP_MODE 0		/* 0 gzip, 1 gunzip, 2 zcat */
#endif

static int level = 6, dec = PHE_GZIP_MODE >= 1, tostdout = PHE_GZIP_MODE == 2, keep, force;
static const char *prog = PHE_GZIP_MODE == 2 ? "zcat" : PHE_GZIP_MODE == 1 ? "gunzip" : "gzip";

static int compress_fd(int in, FILE *out)
{
	char buf[16384], mode[8];
	gzFile gz;
	int n;

	snprintf(mode, sizeof mode, "wb%d", level);
	if (!(gz = gzdopen(dup(fileno(out)), mode)))
		return -1;
	while ((n = read(in, buf, sizeof buf)) > 0)
		if (gzwrite(gz, buf, n) != n) {
			gzclose(gz);
			return -1;
		}
	return gzclose(gz) == Z_OK && n == 0 ? 0 : -1;
}

static int decompress_fd(int in, FILE *out)
{
	char buf[16384];
	gzFile gz;
	int n;

	if (!(gz = gzdopen(dup(in), "rb")))
		return -1;
	while ((n = gzread(gz, buf, sizeof buf)) > 0)
		if (fwrite(buf, 1, n, out) != (size_t)n) {
			gzclose(gz);
			return -1;
		}
	gzclose(gz);
	fflush(out);
	return n < 0 ? -1 : 0;
}

static int one(const char *name)
{
	char outname[512];
	FILE *out = stdout;
	int in, r;
	size_t len = strlen(name);

	if ((in = open(name, O_RDONLY | O_BINARY)) < 0) {
		fprintf(stderr, "%s: %s: ", prog, name);
		perror(0);
		return 1;
	}
	if (!tostdout) {
		if (dec) {
			if (len < 4 || strcmp(name + len - 3, ".gz")) {
				fprintf(stderr, "%s: %s: unknown suffix -- ignored\n", prog, name);
				close(in);
				return 1;
			}
			snprintf(outname, sizeof outname, "%.*s", (int)(len - 3), name);
		} else
			snprintf(outname, sizeof outname, "%s.gz", name);
		if (!force && access(outname, F_OK) == 0) {
			fprintf(stderr, "%s: %s already exists (-f overwrites)\n", prog, outname);
			close(in);
			return 1;
		}
		if (!(out = fopen(outname, "wb"))) {
			fprintf(stderr, "%s: %s: ", prog, outname);
			perror(0);
			close(in);
			return 1;
		}
	}
	r = dec ? decompress_fd(in, out) : compress_fd(in, out);
	close(in);
	if (out != stdout)
		fclose(out);
	if (r) {
		fprintf(stderr, "%s: %s: %s\n", prog, name, dec ? "not in gzip format or corrupt" : "write error");
		if (out != stdout)
			unlink(outname);
		return 1;
	}
	if (!tostdout && !keep)
		unlink(name);
	return 0;
}

int main(int argc, char **argv)
{
	int i, rc = 0, files = 0;

	for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		for (const char *o = argv[i] + 1; *o; o++) {
			if (*o == 'd')
				dec = 1;
			else if (*o == 'c')
				tostdout = 1;
			else if (*o == 'k')
				keep = 1;
			else if (*o == 'f')
				force = 1;
			else if (*o >= '1' && *o <= '9')
				level = *o - '0';
			else {
				fprintf(stderr, "usage: %s [-d] [-c] [-k] [-f] [-1..-9] [file...]\n", prog);
				return 2;
			}
		}
	}
	for (; i < argc; i++, files++)
		rc |= one(argv[i]);
	if (!files)
		rc = (dec ? decompress_fd(0, stdout) : compress_fd(0, stdout)) ? 1 : 0;
	fflush(stdout);
	return rc;
}

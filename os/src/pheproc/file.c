/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * file.c -- file [-b] file...: the type of each file from its first bytes (a small built-in magic table: Symbian
 * E32Image / SIS / ROM, ELF, archives, images, audio, documents, scripts) or else text / data.
 */
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include "phe_start.h"

static int brief;

static int at(const unsigned char *b, int n, int off, const char *m, int len)
{
	return n >= off + len && !memcmp(b + off, m, len);
}

static const char *magic(const unsigned char *b, int n, char *out, size_t max)
{
	if (n == 0)
		return "empty";
	if (at(b, n, 16, "EPOC", 4)) {
		unsigned uid1 = b[0] | b[1] << 8 | b[2] << 16 | (unsigned)b[3] << 24;
		return uid1 == 0x10000079 ? "Symbian E32Image, DLL" : uid1 == 0x1000007A ? "Symbian E32Image, executable"
			: "Symbian E32Image";
	}
	if (at(b, n, 0, "\x7a\x1a\x20\x10", 4) && at(b, n, 8, "\x19\x04\x00\x10", 4))
		return "Symbian installation file (SIS), 9.x";
	if (at(b, n, 0, "\x7f" "ELF", 4)) {
		snprintf(out, max, "ELF %s-bit %s, %s", b[4] == 2 ? "64" : "32", b[5] == 2 ? "MSB" : "LSB",
			 b[16] == 2 ? "executable" : b[16] == 3 ? "shared object" : b[16] == 1 ? "relocatable" : "file");
		return out;
	}
	if (at(b, n, 0, "\x1f\x8b", 2)) return "gzip compressed data";
	if (at(b, n, 0, "PK\x03\x04", 4)) return "Zip archive data";
	if (at(b, n, 257, "ustar", 5)) return "POSIX tar archive";
	if (at(b, n, 0, "BZh", 3)) return "bzip2 compressed data";
	if (at(b, n, 0, "\xfd" "7zXZ", 5)) return "XZ compressed data";
	if (at(b, n, 0, "7z\xbc\xaf\x27\x1c", 6)) return "7-zip archive data";
	if (at(b, n, 0, "\x89PNG", 4)) return "PNG image data";
	if (at(b, n, 0, "\xff\xd8\xff", 3)) return "JPEG image data";
	if (at(b, n, 0, "GIF8", 4)) return "GIF image data";
	if (at(b, n, 0, "BM", 2) && n > 14) return "PC bitmap";
	if (at(b, n, 0, "RIFF", 4) && at(b, n, 8, "WAVE", 4)) return "RIFF (little-endian) data, WAVE audio";
	if (at(b, n, 0, "RIFF", 4) && at(b, n, 8, "WEBP", 4)) return "RIFF (little-endian) data, Web/P image";
	if (at(b, n, 0, "ID3", 3) || (b[0] == 0xff && n > 1 && (b[1] & 0xe0) == 0xe0)) return "MPEG audio (MP3)";
	if (at(b, n, 0, "OggS", 4)) return "Ogg data";
	if (at(b, n, 0, "fLaC", 4)) return "FLAC audio";
	if (at(b, n, 4, "ftyp", 4)) return "ISO Media (MP4)";
	if (at(b, n, 0, "%PDF", 4)) return "PDF document";
	if (at(b, n, 0, "SQLite format 3", 15)) return "SQLite 3.x database";
	if (at(b, n, 0, "\xef\xbb\xbf", 3)) return "UTF-8 Unicode (with BOM) text";
	if (at(b, n, 0, "\xff\xfe", 2) || at(b, n, 0, "\xfe\xff", 2)) return "UTF-16 Unicode text";
	if (at(b, n, 0, "#!", 2)) {
		const unsigned char *e = memchr(b, '\n', n);
		snprintf(out, max, "%.*s script, ASCII text", (int)((e ? e - b : n) - 2 > 60 ? 60 : (e ? e - b : n) - 2),
			 b + 2);
		return out;
	}
	if (at(b, n, 0, "<?xml", 5)) return "XML document text";
	if (at(b, n, 0, "<!DOCTYPE html", 14) || at(b, n, 0, "<html", 5)) return "HTML document text";
	{
		int text = 1, utf8 = 0;
		for (int i = 0; i < n && text; i++) {
			unsigned c = b[i];
			if (c >= 0x80) {
				int k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : -1;
				if (k < 0) { text = 0; break; }
				for (int j = 1; j <= k && i + j < n; j++)
					if ((b[i + j] & 0xc0) != 0x80)
						text = 0;
				i += k;
				utf8 = 1;
			} else if (c < 32 && c != '\n' && c != '\r' && c != '\t' && c != '\f' && c != 27)
				text = 0;
		}
		if (text)
			return utf8 ? "UTF-8 Unicode text" : memchr(b, '\r', n) ? "ASCII text, with CRLF line terminators"
				: "ASCII text";
	}
	return "data";
}

int main(int argc, char **argv)
{
	int i = 1, rc = 0;

	if (i < argc && !strcmp(argv[i], "-b")) {
		brief = 1;
		i++;
	}
	if (i >= argc) {
		fprintf(stderr, "usage: file [-b] file...\n");
		return 1;
	}
	for (; i < argc; i++) {
		struct stat st;
		unsigned char b[4096];
		char out[128];
		const char *t;
		if (!brief)
			printf("%s: ", argv[i]);
		if (stat(argv[i], &st) < 0) {
			printf("cannot open '%s' (No such file or directory)\n", argv[i]);
			rc = 1;
			continue;
		}
		if (S_ISDIR(st.st_mode))
			t = "directory";
		else if (S_ISCHR(st.st_mode))
			t = "character special";
		else {
			FILE *f = fopen(argv[i], "rb");
			int n = f ? (int)fread(b, 1, sizeof b, f) : -1;
			if (f)
				fclose(f);
			t = n < 0 ? "cannot open (Permission denied)" : magic(b, n, out, sizeof out);
		}
		puts(t);
	}
	return rc;
}

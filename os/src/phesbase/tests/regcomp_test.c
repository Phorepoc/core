/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * regcomp_test.c -- host test of ../port/phe_regcomp.c: every pattern must find the same text as in glibc, whose own
 * regcomp() knows these escapes. (\< and \> are left out: the library behind phe_regcomp() on the device writes them
 * [[:<:]] and [[:>:]], which glibc does not.)
 * On Linux: cc -o regcomp_test regcomp_test.c ../port/phe_regcomp.c && ./regcomp_test
 */
#include <sys/types.h>
#include <regex.h>
#include <stdio.h>
#include <string.h>

int phe_regcomp(regex_t *preg, const char *pattern, int cflags);

static const char *const basic[] = {
	"sleep\\|zsh", "a\\|b\\|c", "\\(ab\\|cd\\)x", "\\(ab\\|cd\\)*x", "ab\\+", "ab\\?c", "[a|]\\|z", "[]|]\\+", "[^]b]\\+c", "[[:digit:]]\\+",
	"^a\\|b$", "x\\|^b", "a$\\|b", "a+\\|b", "(a)\\|b", "a{2}\\|zz", "a\\{2\\}\\|zz", "*a\\|b", "\\(*a\\|b\\)", "a|b\\|c", "\\w\\+", "\\W\\+", "a^b\\|z", "a$b\\|z",
	"\\.\\|x", "\\*\\|x", "\\[\\|x", "a.c\\|x", "\\(a\\)\\(b\\|c\\)", "^\\(a\\|b\\)\\+$", "\\\\\\|x", "a*\\|b", "\\?a\\|b", "plain", "a\\{1,2\\}", "\\(a\\)\\1", "\\(a\\|b\\)\\1",
};
static const char *const extended[] = { "a|b", "(ab|cd)+x", "\\w+", "\\W", "a\\|b", "\\w+\\.c", "[\\w]", "a{2}|\\w" };
static const char *const texts[] = {
	"", "a", "b", "c", "x", "z", "ab", "abc", "ac", "abbbc", "abx", "cdx", "ababcdx", "aa", "zz", "a|b", "]|]", "ccb", "aac", "a1234", "ba", "xb", "a+", "(a)", "a{2}", "*a",
	"a^b", "a$b", ".", "*", "[", "\\", "hello, world_1", "aabb", "abab", "?a", "plain", "main.c", "usr/bin/zsh", "sleep 25", "bb", "a\\|b", "w",
};
#define N(a)	(sizeof(a) / sizeof((a)[0]))

static int bad, seen;

static void check(const char *pattern, int flags)
{
	regex_t mine, theirs;
	size_t i, k;
	int a = phe_regcomp(&mine, pattern, flags), b = regcomp(&theirs, pattern, flags);

	if (a || b) {
		if (!a != !b) {
			printf("BAD %s: compiled %d, expected %d\n", pattern, a, b);
			bad++;
		}
		return;
	}
	for (i = 0; i < N(texts); i++) {
		regmatch_t m[3], t[3];
		int x, y;

		memset(m, 0, sizeof(m));
		memset(t, 0, sizeof(t));
		x = regexec(&mine, texts[i], 3, m, 0);
		y = regexec(&theirs, texts[i], 3, t, 0);
		seen++;
		if (x != y) {
			printf("BAD %s on \"%s\": %d, expected %d\n", pattern, texts[i], x, y);
			bad++;
			continue;
		}
		for (k = 0; !x && k < 3; k++)
			if (m[k].rm_so != t[k].rm_so || m[k].rm_eo != t[k].rm_eo) {
				printf("BAD %s on \"%s\": group %d is %d-%d, expected %d-%d\n", pattern, texts[i], (int)k, (int)m[k].rm_so, (int)m[k].rm_eo,
				       (int)t[k].rm_so, (int)t[k].rm_eo);
				bad++;
			}
	}
	regfree(&mine);
	regfree(&theirs);
}

int main(void)
{
	size_t i;

	for (i = 0; i < N(basic); i++) {
		check(basic[i], 0);
		check(basic[i], REG_ICASE);
	}
	for (i = 0; i < N(extended); i++)
		check(extended[i], REG_EXTENDED);
	printf("%d comparisons, %d bad\n", seen, bad);
	return bad != 0;
}

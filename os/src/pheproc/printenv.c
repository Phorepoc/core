// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// printenv.c -- printenv [NAME...]: the whole environment, or the value of each NAME (exit 1 if one is unset).
// Reads main's envp: P.I.P.S. hands a spawned program its parent's environment there only, never to environ.
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv, char **envp)
	{
	int i, rc = 0;
	if (argc < 2)
		{
		for (i = 0; envp && envp[i]; i++)
			puts(envp[i]);
		return 0;
		}
	for (i = 1; i < argc; i++)
		{
		size_t n = strlen(argv[i]);
		char **e;
		int found = 0;
		for (e = envp; e && *e; e++)
			if (strncmp(*e, argv[i], n) == 0 && (*e)[n] == '=')
				{
				puts(*e + n + 1);
				found = 1;
				break;
				}
		if (!found)
			rc = 1;
		}
	return rc;
	}

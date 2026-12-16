// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// hostname.c -- print the host name: $HOSTNAME, else "localhost" (as zsh's %m and $HOST). Never the libc
// gethostname(), which starts the default network connection and waits for it.
// hostname -E (debug) lists the environment as main() received it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// $HOSTNAME from main's envp: P.I.P.S. hands a spawned program its parent's environment there only, never to
// environ (so getenv() misses it)
static const char *EnvHostName(char **aEnvp)
	{
	for (; aEnvp && *aEnvp; ++aEnvp)
		if (strncmp(*aEnvp, "HOSTNAME=", 9) == 0)
			return *aEnvp + 9;
	return getenv("HOSTNAME");
	}

int main(int argc, char **argv, char **envp)
	{
	const char *h = EnvHostName(envp);
	if (argc > 1 && strcmp(argv[1], "-E") == 0)
		{
		int i;
		for (i = 0; envp && envp[i]; i++)
			printf("envp[%d] %s\n", i, envp[i]);
		printf("envp=%p n=%d\n", (void *)envp, i);
		}
	printf("%s\n", h && *h ? h : "localhost");
	return 0;
	}

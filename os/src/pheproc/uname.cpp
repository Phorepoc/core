// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// uname.cpp -- uname [-asnrvm]: the fields the P.I.P.S. uname() gives (sysname Symbian, version = the kernel's
// major:minor:build), with the node name from $HOSTNAME or "localhost" and the machine from the CPU: never the
// libc uname(), which starts the default network connection for the node name.
#include <e32std.h>
#include <e32hal.h>
#include <hal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// $HOSTNAME from main's envp: P.I.P.S. hands a spawned program its parent's environment there only, never to
// environ (so getenv() misses it)
static const char* EnvHostName(char** aEnvp)
	{
	for (; aEnvp && *aEnvp; ++aEnvp)
		if (strncmp(*aEnvp, "HOSTNAME=", 9) == 0)
			return *aEnvp + 9;
	return getenv("HOSTNAME");
	}

// the processor's usual name in scripts. The HAL knows ARM and X86 only, for the 64-bit ones too
static const char* Machine()
	{
#if defined(__aarch64__)
	return "aarch64";
#elif defined(__x86_64__)
	return "x86_64";
#else
	TInt cpu = 0;
	HAL::Get(HALData::ECPU, cpu);
	switch (cpu)
		{
		case HALData::ECPU_ARM: return "arm";
		case HALData::ECPU_X86: return "x86";
		default: return "unknown";
		}
#endif
	}

int main(int argc, char** argv, char** envp)
	{
	enum { S = 1, N = 2, R = 4, V = 8, M = 16 };
	int f = 0;
	for (int i = 1; i < argc; ++i)
		{
		if (argv[i][0] != '-' || !argv[i][1])
			{
			fprintf(stderr, "usage: uname [-asnrvm]\n");
			return 1;
			}
		for (const char* c = argv[i] + 1; *c; ++c)
			switch (*c)
				{
				case 'a': f |= S | N | R | V | M; break;
				case 's': f |= S; break;
				case 'n': f |= N; break;
				case 'r': f |= R; break;
				case 'v': f |= V; break;
				case 'm': f |= M; break;
				default: fprintf(stderr, "usage: uname [-asnrvm]\n"); return 1;
				}
		}
	if (!f)
		f = S;
	const char* host = EnvHostName(envp);
	TVersion v = User::Version();
	char ver[32];
	snprintf(ver, sizeof ver, "%d:%d:%d", v.iMajor, v.iMinor, v.iBuild);
	const char* field[5] = { "Symbian", host && *host ? host : "localhost", "Phorepoc", ver, Machine() };
	const char* sep = "";
	for (int k = 0; k < 5; ++k)
		if (f & (1 << k))
			{
			printf("%s%s", sep, field[k]);
			sep = " ";
			}
	printf("\n");
	return 0;
	}

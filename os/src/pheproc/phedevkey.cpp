// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phedevkey.cpp -- the developer menu's settings from the shell:
//   phedevkey              every integer setting, "key value" a line
//   phedevkey KEY          the value of one
//   phedevkey KEY VALUE    set it (most are read at boot: reboot afterwards)
// The settings are the integer keys of the developer-menu repository (src/phedevmenu/phedevmenu.h: 4 = UI renderer,
// 0 Classic / 1 Alfred; 8 = GPU acceleration of the Alfred renderer; 9 = GPU composition; ...). The menu application
// is the way for a person; this is for a script that measures one image in several configurations (the renderer
// benchmark needed an image built for each until now). The repository lets any process read and write it.
#include <e32std.h>
#include <centralrepository.h>
#include <stdio.h>
#include <stdlib.h>
#include "../phedevmenu/phedevmenu.h"

static int Fail(const char* aWhat, TInt aErr)
	{
	fprintf(stderr, "phedevkey: %s: %d%s\n", aWhat, aErr, aErr == KErrNotFound ? " (no such setting)" : "");
	return 1;
	}

static int MainL(int argc, char** argv)
	{
	CRepository* rep = CRepository::NewLC(KPheDevMenuRepoUid);
	int rc = 0;
	if (argc == 1)
		{
		RArray<TUint32> keys;
		CleanupClosePushL(keys);
		User::LeaveIfError(rep->FindL(0, 0, keys));		// a zero mask matches every key
		keys.SortUnsigned();
		for (TInt i = 0; i < keys.Count(); i++)
			{
			TInt v = 0;
			if (rep->Get(keys[i], v) == KErrNone)			// the integer ones (a string setting answers KErrArgument)
				printf("%u %d\n", (unsigned)keys[i], (int)v);
			}
		CleanupStack::PopAndDestroy(&keys);
		}
	else
		{
		char* end = 0;
		const unsigned long key = strtoul(argv[1], &end, 0);
		if (!end || *end)
			{
			fprintf(stderr, "usage: phedevkey [KEY [VALUE]]   (KEY as in phedevmenu.h: 4 renderer, 8 GPU, 9 GPU composition)\n");
			rc = 2;
			}
		else if (argc == 2)
			{
			TInt v = 0;
			const TInt r = rep->Get((TUint32)key, v);
			if (r == KErrNone)
				printf("%d\n", (int)v);
			else
				rc = Fail("read", r);
			}
		else
			{
			const long val = strtol(argv[2], &end, 0);
			TInt old = 0;
			if (!end || *end || argc != 3)
				{
				fprintf(stderr, "usage: phedevkey KEY VALUE\n");
				rc = 2;
				}
			else if (TInt r = rep->Get((TUint32)key, old))	// only an existing integer setting is changed, never created
				rc = Fail("read", r);
			else if (TInt w = rep->Set((TUint32)key, (TInt)val))
				rc = Fail("write", w);
			else
				printf("%lu: %d -> %ld\n", key, (int)old, val);
			}
		}
	CleanupStack::PopAndDestroy(rep);
	return rc;
	}

int main(int argc, char** argv)
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return 1;
	int rc = 1;
	TRAPD(err, rc = MainL(argc, argv));
	if (err != KErrNone)
		rc = Fail("the developer-menu repository", err);
	delete cleanup;
	return rc;
	}

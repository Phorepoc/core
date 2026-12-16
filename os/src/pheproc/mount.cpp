// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// mount.cpp -- mount: the mounted drives, one line each, as Linux prints them:
//   C: on / type fat (rw,internal)      Z: on /mnt/z type rofs (ro,rom)
// The mount point is the shell's Unix name (C: = /, any other drive = /mnt/<x>); the type is the file system the
// file server mounted there; the options: rw/ro, the media (internal, removable, rom, ram), and its state. Mounting
// itself is the file server's job (at boot, and when a card goes in), so mount takes no arguments.
#include <e32std.h>
#include <f32file.h>
#include <stdio.h>

static void Narrow(const TDesC& aIn, char* aOut, int aMax)
	{
	int n = aIn.Length() < aMax - 1 ? aIn.Length() : aMax - 1;
	for (int i = 0; i < n; ++i)
		aOut[i] = (char)(aIn[i] < 0x80 ? aIn[i] : '?');
	aOut[n] = 0;
	}

int main(int argc, char** argv)
	{
	(void)argv;
	if (argc > 1)
		{
		fprintf(stderr, "mount: the file server mounts drives itself; mount only lists them\n");
		return 1;
		}
	RFs fs;
	if (fs.Connect() != KErrNone)
		{
		fprintf(stderr, "mount: no file server\n");
		return 1;
		}
	TDriveList list;
	fs.DriveList(list);
	for (TInt d = EDriveA; d <= EDriveZ; d++)
		{
		if (!list[d])
			continue;
		TDriveInfo info;
		if (fs.Drive(info, d) != KErrNone || info.iType == EMediaNotPresent)
			continue;
		TFullName fsName;
		char type[32] = "unknown";
		if (fs.FileSystemName(fsName, d) == KErrNone && fsName.Length())
			{
			Narrow(fsName, type, sizeof type);
			for (char* p = type; *p; p++)
				if (*p >= 'A' && *p <= 'Z')
					*p += 'a' - 'A';
			}
		const char letter = (char)('A' + d);
		char point[16];
		if (letter == 'C')
			snprintf(point, sizeof point, "/");
		else
			snprintf(point, sizeof point, "/mnt/%c", letter + ('a' - 'A'));
		const TBool ro = (info.iMediaAtt & KMediaAttWriteProtected) || (info.iDriveAtt & KDriveAttRom);
		const char* media = (info.iDriveAtt & KDriveAttRom) ? "rom" : (info.iDriveAtt & KDriveAttRemovable) ? "removable"
			: info.iType == EMediaRam ? "ram" : (info.iDriveAtt & KDriveAttSubsted) ? "subst"
			: (info.iDriveAtt & KDriveAttRemote) ? "remote" : "internal";
		printf("%c: on %s type %s (%s,%s%s%s)\n", letter, point, type, ro ? "ro" : "rw", media,
			(info.iMediaAtt & KMediaAttLocked) ? ",locked" : "", (info.iDriveAtt & KDriveAttHidden) ? ",hidden" : "");
		}
	fs.Close();
	return 0;
	}

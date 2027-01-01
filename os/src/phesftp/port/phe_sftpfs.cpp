// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sftpfs.cpp -- how full a drive is, and the lines for the system log.
#include <e32std.h>
#include <e32debug.h>
#include <f32file.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/statvfs.h>

extern "C" {

int phe_statvfs(const char* path, struct statvfs* st)
	{
	char here[300];
	if (path[0] != '/')
		{
		if (!getcwd(here, sizeof here))
			return -1;
		path = here;			// C:\...
		}
	TInt drive = EDriveC;
	if (path[0] && path[1] == ':')
		drive = (path[0] & ~0x20) - 'A';
	else if (!strncmp(path, "/mnt/", 5) && path[5] && (!path[6] || path[6] == '/'))
		drive = (path[5] & ~0x20) - 'A';
	RFs fs;
	TInt r = fs.Connect();
	if (r == KErrNone)
		{
		TVolumeInfo v;
		r = drive < 0 || drive >= KMaxDrives ? KErrNotFound : fs.Volume(v, drive);
		if (r == KErrNone)
			{
			memset(st, 0, sizeof *st);
			st->f_bsize = st->f_frsize = 1024;
			st->f_blocks = (unsigned long)(v.iSize / 1024);
			st->f_bfree = st->f_bavail = (unsigned long)(v.iFree / 1024);
			st->f_fsid = drive;
			st->f_flag = v.iDrive.iMediaAtt & (KMediaAttWriteProtected | KMediaAttLocked) || v.iDrive.iDriveAtt & KDriveAttRom ? 1 : 0;	// ST_RDONLY
			st->f_namemax = KMaxFileName;
			}
		fs.Close();
		}
	if (r == KErrNone)
		return 0;
	errno = ENOENT;
	return -1;
	}

// openssh/log.c: the folder's own syslog.h
void openlog(const char*, int, int)
	{
	}

void closelog(void)
	{
	}

void syslog(int, const char*, const char* text)
	{
	RDebug::Printf("PH: [sftp] %s", text);
	}

}

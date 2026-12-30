// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL handlepms.cpp, whose getppid() was always 0 and whose umask() forgot what it was told. The parent's number and the mask come
// from the program that started this one (ftable.cpp). The mask is only kept and handed on: a file here has no rights for groups and others.
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sched.h>
#include "sysusrinclude.h"
#include "phe_parent.h"

#define _getppid Phe2010GetPpid
#define _umask Phe2010Umask
#include <symbian-2010/oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/backend/src/syscall/handlepms.cpp>
#undef _getppid
#undef _umask

extern "C" {

EXPORT_C pid_t _getppid(void)
	{
	return PheParentPid();
	}

EXPORT_C mode_t _umask(mode_t aMask)
	{
	return (mode_t)PheSetUmask(aMask & 0777);
	}

}

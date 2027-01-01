/*
* Copyright (c) 2005-2009 Nokia Corporation and/or its subsidiary(-ies).
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors - LP64: memory that belongs to no file (anon.cpp); madvise, mlock, munlock.
*
* Description:  Implementation of mmap/munmap/msync.
*
*/


// INCLUDE FILES

#include <sys/mman.h>
#include "mmap.h"
#ifdef __LP64__
#include "anon.h"
#define PHE_MAP_ANON 0x20	// <sys/mman.h> of the SDK
#endif

extern "C"
{

// -----------------------------------------------------------------------------
// Funcation name: mmap
// Description: Provides mmap functionality.
// Returns:  valid address : On success
//           -1    		   : On error
// In case of error, errno value set
//
// -----------------------------------------------------------------------------

EXPORT_C void* mmap(void *addr, size_t len, int prot, int flags, int fildes, off_t offset)
	{
#ifdef __LP64__
	if (flags & PHE_MAP_ANON)
		return phe_anon_mmap(addr, len, prot, flags);
#else
	(void)addr;
#endif
	//TODO;To validate addr for page boundry and sharedmemory
	return _mmap_r(_REENT, len, prot, flags, fildes, offset);
	}

// -----------------------------------------------------------------------------
// Funcation name: munmap
// Description: Provides munmap functionality.
// Returns:   0 : On success
//           -1 : On error
// In case of error, errno value set
// Remark: support for unmapping part of the mapped pages is not supported
//         Unmap will remove all mappings those were mapped starting from the offset
//         to offset + len (refer to mmap signature)
// -----------------------------------------------------------------------------

EXPORT_C int munmap(void *addr, size_t len)
	{
#ifdef __LP64__
	if (phe_anon_has(addr))
		return phe_anon_munmap(addr, len);
#endif
	//TODO;To validate addr for page boundry and sharedmemory
	return _munmap_r(_REENT, addr, len);
	}

// -----------------------------------------------------------------------------
// Funcation name: msync
// Description: Provides msync functionality.
// Returns:   0 : On success
//           -1 : On error
// In case of error, errno value set
//
// -----------------------------------------------------------------------------

EXPORT_C int msync(void *addr, size_t len, int flags)
	{
#ifdef __LP64__
	if (phe_anon_has(addr))
		return 0;		// nothing to write anywhere
#endif
	return _msync_r(_REENT, addr, len, flags);
	}

// -----------------------------------------------------------------------------
// Funcation name: mprotect
// Description: Provides msync functionality.
// Returns:   0 : On success
//           -1 : On error
// In case of error, errno value set
// Remark: mprotect is only build enabled and not functional
// -----------------------------------------------------------------------------

EXPORT_C int mprotect(const void *addr, size_t len, int prot)
	{
#ifdef __LP64__
	if (phe_anon_has(addr))
		return phe_anon_mprotect(addr, len, prot);
#endif
	return _mprotect_r(_REENT, addr, len, prot);
	}


#ifdef __LP64__
// advice is a hint: for other memory there is nothing to do
EXPORT_C int madvise(void *addr, size_t len, int advice)
	{
	return phe_anon_has(addr) ? phe_anon_madvise(addr, len, advice) : 0;
	}

// no page of a program is ever written out to a disk
EXPORT_C int mlock(const void *, size_t) { return 0; }
EXPORT_C int munlock(const void *, size_t) { return 0; }
#endif

} // extern "C"

//  End of File

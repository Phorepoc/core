// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// us_large.cpp -- chunks that can be larger than 2 GB (RChunk::CreateLarge), for LP64 programs. The requests of RChunk measure in bytes
// with a TInt; these measure in TInt64, and the kernel gets pages.

#include "us_std.h"

static TInt PageSize()
	{
	TInt size = 0;
	return UserHal::PageSizeInBytes(size) == KErrNone && size > 0 ? size : 0x1000;
	}

/**
Creates a local chunk that reserves addresses for aMaxSize bytes and has no memory yet. Memory comes with CommitLarge, in any place and any
order, and goes with DecommitLarge, as for CreateDisconnectedLocal. Its contents are never paged out. The requests of RChunk that take a
TInt work on the first 2 GB of such a chunk, except Allocate (KErrNotSupported); Size and MaxSize return KMaxTInt when the number is larger.

@param aMaxSize  The size to reserve in bytes; rounded up to the page size.
@param aType     The owner of the handle.
@param aClearByte  The value of every byte of memory newly committed; the default is that of all other chunks.
@return KErrNone; KErrArgument, if the size is not positive or cannot be reserved by any program; KErrNoMemory, if the addresses or the
        kernel's memory for managing them are not there.
*/
EXPORT_C TInt RChunk::CreateLarge(TInt64 aMaxSize, TOwnerType aType, TUint8 aClearByte)
	{
	const TInt64 page = PageSize();
	if (aMaxSize <= 0 || aMaxSize > KMaxTInt64 - page || (aMaxSize + page - 1) / page > KMaxTInt)
		return KErrArgument;
	TChunkCreate info;
	Mem::FillZ(&info, sizeof(info));
	info.iAtt = TChunkCreate::EDisconnected | TChunkCreate::EMaxSizeInPages | TChunkCreate::EUnpaged;
	info.iMaxSize = (TInt)((aMaxSize + page - 1) / page);
	info.iClearByte = aClearByte;
	return SetReturnedHandle(Exec::ChunkCreate(aType, NULL, info));
	}

static TInt AdjustPages(TInt aHandle, TInt aRequest, TInt64 aOffset, TInt64 aSize)
	{
	const TInt64 page = PageSize();
	if (aOffset < 0 || aSize < 0 || aSize > KMaxTInt64 - page - aOffset)
		return KErrArgument;
	const TInt64 first = aOffset / page;
	const TInt64 count = (aOffset + aSize + page - 1) / page - first;
	if (!aSize)
		return KErrNone;
	if (first > KMaxTInt || count > KMaxTInt)
		return KErrArgument;
	return Exec::ChunkAdjust(aHandle, aRequest, (TInt)first, (TInt)count);
	}

/**
Commits memory to a chunk made by CreateLarge or CreateDisconnectedLocal: all pages that the region touches.

@return KErrNone; KErrAlreadyExists, if a part of it has memory already; KErrNoMemory; KErrArgument, if the region is not in the chunk.
*/
EXPORT_C TInt RChunk::CommitLarge(TInt64 aOffset, TInt64 aSize) const
	{
	return AdjustPages(iHandle, EChunkCommitPages, aOffset, aSize);
	}

/** Gives the memory of a region back to the system: all pages that the region touches, those without memory are passed over. */
EXPORT_C TInt RChunk::DecommitLarge(TInt64 aOffset, TInt64 aSize) const
	{
	return AdjustPages(iHandle, EChunkDecommitPages, aOffset, aSize);
	}

/** The number of bytes that have memory. */
EXPORT_C TInt64 RChunk::SizeLarge() const
	{
	const TInt pages = Exec::ChunkAdjust(iHandle, EChunkPages, 0, 0);
	return pages < 0 ? (TInt64)Exec::ChunkSize(iHandle) : (TInt64)pages * PageSize();
	}

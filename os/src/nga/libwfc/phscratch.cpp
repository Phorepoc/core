// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phscratch.cpp -- OURS: the compositor's scratch buffers, memory on demand.
//
// The 2010 OpenWF-C context allocates SCRATCH_BUFFER_COUNT (5) buffers of MAX_SOURCE_WIDTH x MAX_SOURCE_HEIGHT x 4
// bytes when it starts and keeps them committed for its life (owfdisplaycontext.cpp COwfScratchBuffers: a local chunk
// per buffer, committed whole). Only the CPU pipeline writes them. Phorepoc composes on the GPU (phgpucompose.cpp), and
// the CPU pipeline is the fallback (masks, a source the GPU cannot import, a board without a GPU channel, the developer
// switch), so the buffers sat idle: 5 x 4.5 MB at the 768 x 1536 limit that a native 720 x 1440 screen needs.
//
// Here each buffer is a local chunk whose address range is reserved when the context starts (the images the pipeline
// builds over the buffers record only the address) and committed the first time the CPU pipeline runs
// (WFC_Context_PhScratchReady); after a long run of GPU-composed frames the memory is given back. So a screen the GPU
// composes costs address space only, whatever the size limit, and the limit can follow the largest screen a board has.

#include <e32base.h>
#include <e32debug.h>

namespace {
struct TScratch
	{
	RChunk iChunk;
	TUint8* iBase;
	TInt iSize;			// bytes the buffer needs
	TBool iCommitted;
	};
const TInt KMaxScratch = 32;	// 5 per context; a process has one context per screen
TScratch gScratch[KMaxScratch];

TScratch* Find(const void* aBase)
	{
	if (!aBase)
		return NULL;
	for (TInt i = 0; i < KMaxScratch; ++i)
		if (gScratch[i].iBase == aBase)
			return &gScratch[i];
	return NULL;
	}
}

extern "C" {

// the address range of one buffer, nothing committed; NULL if no range is free
void* PhScratch_Reserve(int aBytes)
	{
	for (TInt i = 0; i < KMaxScratch; ++i)
		{
		TScratch& s = gScratch[i];
		if (s.iBase)
			continue;
		const TInt size = (aBytes + 4095) & ~4095;
		if (s.iChunk.CreateLocal(0, size) != KErrNone)
			return NULL;
		s.iBase = s.iChunk.Base();
		s.iSize = size;
		s.iCommitted = EFalse;
		return s.iBase;
		}
	RDebug::Printf("PH: [wfc] scratch: no free slot");
	return NULL;
	}

// memory behind the buffer (idempotent); 0 = ready, else a Symbian error (the frame is skipped, tried again next time)
int PhScratch_Commit(void* aBase)
	{
	TScratch* s = Find(aBase);
	if (!s)
		return KErrNotFound;
	if (s->iCommitted)
		return KErrNone;
	const TInt r = s->iChunk.Adjust(s->iSize);
	if (r != KErrNone)
		{
		RDebug::Printf("PH: [wfc] scratch: commit %d KB failed %d", s->iSize >> 10, r);
		return r;
		}
	s->iCommitted = ETrue;
	return KErrNone;
	}

// give the memory back; the address range stays reserved
void PhScratch_Release(void* aBase)
	{
	TScratch* s = Find(aBase);
	if (s && s->iCommitted)
		{
		s->iChunk.Adjust(0);
		s->iCommitted = EFalse;
		}
	}

void PhScratch_Free(void* aBase)
	{
	TScratch* s = Find(aBase);
	if (!s)
		return;
	s->iChunk.Close();
	s->iBase = NULL;
	s->iSize = 0;
	s->iCommitted = EFalse;
	}

}

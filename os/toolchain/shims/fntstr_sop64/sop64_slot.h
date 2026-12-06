/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */
// sop64_slot.h -- OURS (SoP64, docs/phorepoc/sop64.md S8): the bin32 font/bitmap client libraries read the LP64
// FBSERV's shared heap in place, so the shared-heap classes they see must have the LP64 layout. A 32-bit build with
// __SOP64_LP64_SHARED__ puts each pointer member in an 8-byte slot (low word = the 32-bit value, little-endian);
// the slot's 8-byte alignment also moves the first member after a 4-byte vptr to offset 8, as the LP64 vptr does.
#ifndef SOP64_SLOT_H
#define SOP64_SLOT_H
#if defined(__SOP64_LP64_SHARED__)
#define SOP64_JOIN2(a, b) a##b
#define SOP64_JOIN(a, b) SOP64_JOIN2(a, b)
#define SOP64_SLOT(decl) union { decl; TUint64 SOP64_JOIN(iSop64Slot, __LINE__); }
#else
#define SOP64_SLOT(decl) decl
#endif
#ifndef PHE_OFF	// the LP64 headers' offset helper (toolchain/user64/lp64_helpers.h)
#define PHE_OFF(a, b)		((TInt)((const TUint8*)(a) - (const TUint8*)(b)))
#endif
#endif

// Copyright (c) 1994-2009 Nokia Corporation and/or its subsidiary(-ies).
// All rights reserved.
// This component and the accompanying materials are made available
// under the terms of the License "Eclipse Public License v1.0"
// which accompanies this distribution, and is available
// at the URL "http://www.eclipse.org/legal/epl-v10.html".
//
// Initial Contributors:
// Nokia Corporation - initial contribution.
//
// Contributors:
//
// Description:
// e32\common\mem.cpp
// 
//

#include "common.h"

//This is used in heap.cpp and it is defined here, as a requirement for patchdata
EXPORT_D extern const TInt KHeapMinCellSize = 0;
EXPORT_D extern const TInt KHeapShrinkHysRatio = RHeap::EShrinkRatioDflt;
//NOTE - if these values are changed then the WINS test case value must be updated

#ifndef __MEM_MACHINE_CODED__

extern "C" {

#if defined(__SYMBIAN_LP64__)
static inline TBool Ph64Aligned(const TAny* aA, const TAny* aB)
	{
	return (((TUintPtr)aA | (TUintPtr)aB) & 7) == 0;
	}
#endif

#ifndef __MEMMOVE_MACHINE_CODED__

#if defined(__SYMBIAN_LP64__)
// LP64 (Phorepoc): the 2010 C fallbacks move one 32-bit word per iteration; the 32-bit ARM euser has hand-written
// LDM/STM copies instead. On the arm64 phone that made the window server's CPU composer (4 MB per 720x1440 frame into
// the write-buffered screen memory) about 6x slower than on 32-bit. Both pointers 8-byte aligned: four 64-bit words per
// iteration in general registers (paired 16-byte loads/stores; no FP/SIMD -- the kernel builds this file too).
static void Ph64CopyFwd(TUint64* aD, const TUint64* aS, TSizeT aN)
	{
	for (; aN >= 4; aN -= 4, aD += 4, aS += 4)
		{
		const TUint64 w0 = aS[0], w1 = aS[1], w2 = aS[2], w3 = aS[3];
		aD[0] = w0; aD[1] = w1; aD[2] = w2; aD[3] = w3;
		}
	while (aN--)
		*aD++ = *aS++;
	}
static void Ph64CopyBwd(TUint64* aDEnd, const TUint64* aSEnd, TSizeT aN)
	{
	for (; aN >= 4; aN -= 4)
		{
		aDEnd -= 4; aSEnd -= 4;
		const TUint64 w0 = aSEnd[0], w1 = aSEnd[1], w2 = aSEnd[2], w3 = aSEnd[3];
		aDEnd[0] = w0; aDEnd[1] = w1; aDEnd[2] = w2; aDEnd[3] = w3;
		}
	while (aN--)
		*--aDEnd = *--aSEnd;
	}
#endif

// See header file e32cmn.h for the in-source documentation.
#if defined(__SYMBIAN_LP64__)
EXPORT_C TAny* memcpy(TAny* aTrg, const TAny* aSrc, TSizeT aLength)	// LP64
#else
EXPORT_C TAny* memcpy(TAny* aTrg, const TAny* aSrc, unsigned int aLength)
#endif
	{
	return memmove(aTrg, aSrc, aLength);
	}



// See header file e32cmn.h for the in-source documentation.
#if defined(__SYMBIAN_LP64__)
EXPORT_C TAny* memmove(TAny* aTrg, const TAny* aSrc, TSizeT aLength)	// LP64
#else
EXPORT_C TAny* memmove(TAny* aTrg, const TAny* aSrc, unsigned int aLength)
#endif
	{
	if (aLength==0)
		return((TUint8*)aTrg);
#if defined(__SYMBIAN_LP64__)
	if (aLength >= 32 && Ph64Aligned(aTrg, aSrc))	// LP64: the 64-bit word path (above)
		{
		TUint8* t = (TUint8*)aTrg;
		const TUint8* src = (const TUint8*)aSrc;
		const TSizeT n = aLength >> 3;
		if (t < src || t >= src + aLength)
			{
			Ph64CopyFwd((TUint64*)t, (const TUint64*)src, n);
			for (TSizeT i = n << 3; i < aLength; ++i)
				t[i] = src[i];
			}
		else if (t > src)
			{
			for (TSizeT i = aLength; i > (n << 3); )
				{
				--i;
				t[i] = src[i];
				}
			Ph64CopyBwd((TUint64*)t + n, (const TUint64*)src + n, n);
			}
		return aTrg;
		}
#endif
#if defined(__SYMBIAN_LP64__)
	TSizeT aLen32=0;	// LP64
#else
	TInt aLen32=0;
#endif
	TUint32* pT32=(TUint32*)aTrg;
	const TUint32* pS32=(TUint32 *)aSrc;
#if defined(__SYMBIAN_LP64__)
	if (((TIntPtr)pT32&3)==0 && ((TIntPtr)pS32&3)==0)
#else
	if (((TInt)pT32&3)==0 && ((TInt)pS32&3)==0)
#endif
		aLen32=aLength>>2;
	TInt aLen8=aLength-(aLen32<<2);
	TUint32* pE32=pT32+aLen32;
	TUint8* pT;
    TUint8* pE;
    TUint8* pS;
	if (aTrg<aSrc)
		{
		pS32=(TUint32*)aSrc;
		while (pT32<pE32)
			*pT32++=(*pS32++);
		pT=(TUint8*)pT32;
		pS=(TUint8*)pS32;
		pE=(TUint8*)aTrg+aLength;
		while (pT<pE)
			*pT++=(*pS++);
		}
	else if (aTrg>aSrc)
		{
		pT=(TUint8*)(pT32+aLen32);
		pE=pT+aLen8;
		pS=(TUint8*)aSrc+aLength;
		while (pE>pT)
			*--pE=(*--pS);
		pS32=(TUint32*)pS;
		while (pE32>pT32)
			*--pE32=(*--pS32);
		}
	return aTrg;
	}

#endif // ! __MEMMOVE_MACHINE_CODED__

// See header file e32cmn.h for the in-source documentation.
#if defined(__SYMBIAN_LP64__)
EXPORT_C TAny* memclr(TAny* aTrg, TSizeT aLength)	// LP64
#else
EXPORT_C TAny* memclr(TAny* aTrg, unsigned int aLength)
#endif
	{
	return memset(aTrg, 0, aLength);
	}



// See header file e32cmn.h for the in-source documentation.
#if defined(__SYMBIAN_LP64__)
EXPORT_C TAny* memset(TAny* aTrg, TInt aValue, TSizeT aLength)	// LP64
#else
EXPORT_C TAny* memset(TAny* aTrg, TInt aValue, unsigned int aLength)
#endif
	{
#if defined(__SYMBIAN_LP64__)
	if (aLength >= 32 && Ph64Aligned(aTrg, aTrg))	// LP64: the 64-bit word path (memmove's note)
		{
		TUint64 f = aValue & 0xff;
		f |= f << 8; f |= f << 16; f |= f << 32;
		TUint64* p = (TUint64*)aTrg;
		TSizeT n = aLength >> 3;
		for (; n >= 4; n -= 4, p += 4)
			{
			p[0] = f; p[1] = f; p[2] = f; p[3] = f;
			}
		while (n--)
			*p++ = f;
		for (TSizeT i = aLength & ~(TSizeT)7; i < aLength; ++i)
			((TUint8*)aTrg)[i] = TUint8(aValue);
		return aTrg;
		}
#endif
#if defined(__SYMBIAN_LP64__)
	TSizeT aLen32=0;	// LP64
#else
	TInt aLen32=0;
#endif
	TUint32 *pM32=(TUint32 *)aTrg;
#if defined(__SYMBIAN_LP64__)
	if (((TIntPtr)aTrg&3)==0)
#else
	if (((TInt)aTrg&3)==0)
#endif
		{
		aLen32=aLength>>2;
		TUint32 *pE32=pM32+aLen32;
		TUint c = aValue & 0xff;
		TUint32 fillChar=c+(c<<8)+(c<<16)+(c<<24);
		while (pM32<pE32)
			*pM32++=fillChar;
		}
	TInt aLen8=aLength-(aLen32<<2);
	TUint8 *pM=(TUint8 *)pM32;
	TUint8 *pE=pM+aLen8;
	while (pM<pE)
		*pM++=TUint8(aValue);
	return aTrg;
	}

} // extern "C"

extern "C" {



// See header file e32cmn.h for the in-source documentation.
#if defined(__SYMBIAN_LP64__)
EXPORT_C TAny* wordmove(TAny* aTrg, const TAny* aSrc, TSizeT aLength)	// LP64
#else
EXPORT_C TAny* wordmove(TAny* aTrg, const TAny* aSrc, unsigned int aLength)
#endif
	{
	__ASSERT_DEBUG((aLength&3)==0,Panic(EWordMoveLengthNotMultipleOf4));
	__ASSERT_DEBUG((((TUint)aSrc)&3)==0,Panic(EWordMoveSourceNotAligned));
	__ASSERT_DEBUG((((TUint)aTrg)&3)==0,Panic(EWordMoveTargetNotAligned));
	if (aLength==0)
		return((TUint8*)aTrg);
#if defined(__SYMBIAN_LP64__)
	if (aLength >= 32 && Ph64Aligned(aTrg, aSrc))	// LP64: the 64-bit word path (memmove)
		return memmove(aTrg, aSrc, aLength);
	TSizeT len=aLength>>2;	// LP64
#else
	TInt len=aLength>>2;
#endif
	TUint32* pT=(TUint32*)aTrg;
	const TUint32* pS=(const TUint32*)aSrc;
	const TUint32* pE=pS+len;
	if (pT<pS)
		{
		while (pS<pE)
			*pT++=(*pS++);
		}
	else if (pT>pS)
		{
        pT+=len;
		while (pE>pS)
			*--pT=(*--pE);
		}
	return aTrg;
	}




// See header file e32cmn.h for the in-source documentation.
EXPORT_C TInt memcompare(const TUint8* aLeft, TInt aLeftL, const TUint8* aRight, TInt aRightL)
	{

	__ASSERT_DEBUG(aLeftL>=0,Panic(EMemLeftNegative));
	__ASSERT_DEBUG(aRightL>=0,Panic(EMemRightNegative));
	const TUint8 *pE=aLeft+Min(aLeftL,aRightL);
    while (aLeft<pE)
		{
		TInt d=(*aLeft++)-(*aRight++);
		if (d!=0)
		    return(d);
		}
    return(aLeftL-aRightL);
	}

} // extern "C"




#if defined(__GCC32__) && !defined(__KERNEL_MODE__)
/**
Compares a block of data at one specified location with a block of data at 
another specified location.

The comparison proceeds on a byte for byte basis, the result of the comparison 
is based on the difference of the first bytes to disagree.

The data at the two locations are equal if they have the same length and content. 
Where the lengths are different and the shorter section of data is the same 
as the first part of the longer section of data, the shorter is considered 
to be less than the longer.

@param aLeft   A pointer to the first (or left) block of 8 bit data
               to be compared.
@param aLeftL  The length of the first (or left) block of data to be compared,  
               i.e. the number of bytes.
@param aRight  A pointer to the second (or right) block of 8 bit data to be 
               compared.
@param aRightL The length of the second (or right) block of data to be compared 
               i.e. the number of bytes.
               
@return Positive, if the first (or left) block of data is greater than the 
        second (or right) block of data.
        Negative, if the first (or left) block of data is less than the
        second (or right) block of data.
        Zero, if both the first (or left) and second (or right) blocks of data
        have the same length and the same content.
*/
EXPORT_C TInt Mem::Compare(const TUint8* aLeft, TInt aLeftL, const TUint8* aRight, TInt aRightL)
#if defined(__SYMBIAN_LP64__)
	{
	return memcompare(aLeft, aLeftL, aRight, aRightL);
	}
#else
	{
	memcompare(aLeft, aLeftL, aRight, aRightL);
	}
#endif
#endif

#else // __MEM_MACHINE_CODED__

#if defined(_DEBUG) && defined(__CPU_ARM)

GLDEF_C void PanicEWordMoveLengthNotMultipleOf4()
	{
	Panic(EWordMoveLengthNotMultipleOf4);
	}

GLDEF_C void PanicEWordMoveSourceNotAligned()
	{
	Panic(EWordMoveSourceNotAligned);
	}

GLDEF_C void PanicEWordMoveTargetNotAligned()
	{
	Panic(EWordMoveTargetNotAligned);
	}

#endif

#endif // __MEM_MACHINE_CODED__

#ifndef __KERNEL_MODE__
//
// Dummy class for Binary Compatibility purposes
//
class Mem1
	{
public:
	IMPORT_C static TUint8* Copy(TAny* aTrg,const TAny* aSrc,TInt aLength);
	IMPORT_C static TUint8* Move(TAny* aTrg,const TAny* aSrc,TInt aLength);
	IMPORT_C static void Fill(TAny* aTrg,TInt aLength,TChar aChar);
	};
EXPORT_C void Mem1::Fill(TAny* aTrg,TInt aLength,TChar aChar)
	{ Mem::Fill(aTrg,aLength,aChar); }
EXPORT_C TUint8* Mem1::Copy(TAny* aTrg, const TAny* aSrc, TInt aLength)
	{ return Mem::Copy(aTrg, aSrc, aLength); }
EXPORT_C TUint8* Mem1::Move(TAny* aTrg, const TAny* aSrc, TInt aLength)
	{ return Mem::Move(aTrg, aSrc, aLength); }
		
#endif // __KERNEL_MODE__

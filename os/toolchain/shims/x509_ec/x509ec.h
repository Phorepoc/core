/*
 * Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0
 */
// x509ec.h -- elliptic-curve keys in the platform's certificate classes. TAlgorithmId ends with ESHA512 (9); the value
// here extends it without another copy of the public header.

#ifndef PHOREPOC_X509EC_H
#define PHOREPOC_X509EC_H

#include <signed.h>

const TAlgorithmId KAlgorithmEC = static_cast<TAlgorithmId>(10);

_LIT(KECPublicKey, "1.2.840.10045.2.1");
_LIT(KECDSAWithSHA224, "1.2.840.10045.4.3.1");
_LIT(KECDSAWithSHA256, "1.2.840.10045.4.3.2");
_LIT(KECDSAWithSHA384, "1.2.840.10045.4.3.3");
_LIT(KECDSAWithSHA512, "1.2.840.10045.4.3.4");

// The size of the key in bits, from its uncompressed point (0x04, x, y). P-521 is the one whose size is no multiple of 8.
inline TInt EcKeyBits(const TDesC8& aPoint)
	{
	const TInt bits = (aPoint.Length() - 1) / 2 * 8;
	return bits == 528 ? 521 : Max(bits, 0);
	}

#endif

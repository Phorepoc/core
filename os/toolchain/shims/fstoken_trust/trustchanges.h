/*
 * Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0
 */
// trustchanges.h -- what the user changed about the certificate authorities of the image: the request to the certificate
// store (fstokenserver) and its answer. The TLS repository has the client (os/src/openssl/trust_symbian.cpp).
//
// Request KGetTrustChanges on a session of the file certificate store, slot 3 = the buffer for the answer. A buffer that is
// too small (its length counts, not its maximum): KErrOverflow, the needed size is in its first four bytes. The answer,
// little-endian:
//     u32 version (1)
//     u32 the value of the property when the answer was made
//     u32 n, n times 20 bytes: SHA-1 (of the DER) of an authority of the image that is switched off for the Internet
//     u32 m, m times u32 length + DER: an authority the user added and trusts for the Internet
// The property (category = the server's UID, key KTrustPropertyKey): bit 0 = there are changes, the bits above count them
// since the start of the system. It exists once the store was opened. A server without it does not know the request (and
// would panic the client): a client connects, looks for the property and asks only when bit 0 is set.

#ifndef PHOREPOC_TRUSTCHANGES_H
#define PHOREPOC_TRUSTCHANGES_H

#include <e32std.h>

const TInt KGetTrustChanges = 200;
const TUint32 KTrustChangesVersion = 1;
const TInt KTrustHashLen = 20;
typedef TBuf8<KTrustHashLen> TTrustHash;
const TUid KTrustPropertyCat = {0x101F72A6};
const TUint KTrustPropertyKey = 1;
const TUid KTrustInternet = {0x1000183D};		// "Internet" in Control Panel > Certificates, the use of a certificate for TLS

#endif

// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// trustchange.h -- may the user change what this certificate is trusted for? Yes for every certificate of the file
// certificate store, and for one that can be deleted anywhere else (a card's certificates stay as the card has them).
#ifndef PHOREPOC_TRUSTCHANGE_H
#define PHOREPOC_TRUSTCHANGE_H

#include <mctcertstore.h>
#include <cctcertinfo.h>

inline TBool TrustCanChange(const CCTCertInfo& aCert)
	{
	return aCert.IsDeletable() || aCert.Token().TokenType().Type().iUid == KTokenTypeFileCertstore;
	}

#endif

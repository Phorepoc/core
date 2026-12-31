// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// pkcs12_header.cpp -- the PKCS #12 recogniser looks at the first bytes of a file only. It asked the whole parser
// (crpkcs12.dll) for that, inside the server of the application list; this is the one question it has, answered here:
// SEQUENCE { INTEGER 3, SEQUENCE { OBJECT IDENTIFIER pkcs7-data or pkcs7-signedData ...
#include <mpkcs12.h>

NONSHARABLE_CLASS(CPkcs12Header) : public CBase, public MPKCS12
	{
public:
	void ParseL(const TDesC8&, const TDesC16&) { User::Leave(KErrNotSupported); }
	const CArrayPtr<CX509Certificate>& CACertificates() const { return None<CX509Certificate>(); }
	const CArrayPtr<CX509Certificate>& UserCertificates() const { return None<CX509Certificate>(); }
	const CArrayPtr<HBufC8>& PrivateKeys() const { return None<HBufC8>(); }
	TUint SafeBagsCount() const { return 0; }
	TUint IterCount() const { return 0; }
	void Release() { delete this; }
	TBool IsPKCS12Data(const TDesC8& aData);
private:
	// ParseL never succeeds, so nobody can ask for a list
	template <class T> static const CArrayPtr<T>& None() { User::Invariant(); return *(const CArrayPtr<T>*)NULL; }
	};

// One DER / BER header (tag and length) at aPos: moves aPos behind it
static TBool Header(const TDesC8& aData, TInt& aPos, TUint aTag)
	{
	if (aPos + 2 > aData.Length() || aData[aPos] != aTag)
		return EFalse;
	const TUint len = aData[aPos + 1];
	aPos += 2 + (len > 0x80 ? (len & 0x7F) : 0);
	return aPos <= aData.Length();
	}

TBool CPkcs12Header::IsPKCS12Data(const TDesC8& aData)
	{
	_LIT8(KVersion3, "\x02\x01\x03");
	_LIT8(KPkcs7, "\x06\x09\x2A\x86\x48\x86\xF7\x0D\x01\x07");
	TInt pos = 0;
	if (!Header(aData, pos, 0x30) || aData.Mid(pos).Left(KVersion3().Length()) != KVersion3)
		return EFalse;
	pos += KVersion3().Length();
	if (!Header(aData, pos, 0x30) || aData.Mid(pos).Left(KPkcs7().Length()) != KPkcs7)
		return EFalse;
	pos += KPkcs7().Length();
	return pos < aData.Length() && (aData[pos] == 1 || aData[pos] == 2);
	}

EXPORT_C MPKCS12* PKCS12Factory::CreateL()
	{
	return new (ELeave) CPkcs12Header;
	}

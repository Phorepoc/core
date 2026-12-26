/*
 * Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0
 */
// romroots.cpp -- the image's certificate authorities in the platform's certificate store, and the answer to "which of them
// did the user switch off, which did the user add".
//
// The authorities come with the image as \resource\ssl\ca-bundle.crt (PEM). TLS reads that file directly: 118 certificates
// by IPC for every program would be slow. The store holds the same certificates, so that Control Panel > Certificates lists
// them with their details and a switch for "Internet". TLS then asks for the difference only (TrustChangesL).
//
// The store is a file on C: and outlives an update of the image. The bundle is taken in again whenever it is another one:
// new authorities are added, those that left the bundle are removed, the user's switches and the user's own certificates
// stay. romroots.dat keeps which bundle was taken in (its SHA-1) and the handles of its entries.

#include "filecertstore.h"
#include "CCertStoreEntry.h"
#include "CCertStoreEntryList.h"
#include "fstokenutil.h"
#include "fsdatatypes.h"
#include "fstokencliserv.h"
#include "trustchanges.h"
#include <e32property.h>
#include <f32file.h>
#include <s32mem.h>
#include <hash.h>
#include <x509cert.h>
#include <x500dn.h>
#include <x520ava.h>

_LIT(KBundleName, "ca-bundle.crt");
_LIT(KBundleDir, "\\resource\\ssl\\");
_LIT(KRomRootsFile, "romroots.dat");
_LIT8(KBegin, "-----BEGIN CERTIFICATE-----");
_LIT8(KEnd, "-----END CERTIFICATE-----");

static TInt Base64Value(TUint8 aChar)
	{
	if (aChar >= 'A' && aChar <= 'Z') return aChar - 'A';
	if (aChar >= 'a' && aChar <= 'z') return aChar - 'a' + 26;
	if (aChar >= '0' && aChar <= '9') return aChar - '0' + 52;
	return aChar == '+' ? 62 : aChar == '/' ? 63 : -1;
	}

// The next certificate of a PEM text as DER, aRest moves behind it. NULL = no more.
static HBufC8* NextCertificateL(TPtrC8& aRest)
	{
	const TInt begin = aRest.Find(KBegin);
	if (begin < 0)
		return NULL;
	TPtrC8 body(aRest.Mid(begin + KBegin().Length()));
	const TInt end = body.Find(KEnd);
	if (end < 0)
		return NULL;
	aRest.Set(body.Mid(end + KEnd().Length()));
	body.Set(body.Left(end));
	HBufC8* der = HBufC8::NewL(body.Length() * 3 / 4 + 3);
	TPtr8 out(der->Des());
	TUint32 bits = 0;
	TInt n = 0;
	for (TInt i = 0; i < body.Length(); ++i)
		{
		const TInt v = Base64Value(body[i]);
		if (v < 0)
			continue;					// line ends, padding
		bits = (bits << 6) | v;
		if (++n == 4)
			{
			out.Append(TChar((bits >> 16) & 0xff));
			out.Append(TChar((bits >> 8) & 0xff));
			out.Append(TChar(bits & 0xff));
			bits = 0;
			n = 0;
			}
		}
	if (n == 3)
		{
		out.Append(TChar((bits >> 10) & 0xff));
		out.Append(TChar((bits >> 2) & 0xff));
		}
	else if (n == 2)
		out.Append(TChar((bits >> 4) & 0xff));
	return der;
	}

static void Sha1L(const TDesC8& aData, TTrustHash& aHash)
	{
	CSHA1* sha1 = CSHA1::NewL();
	aHash.Copy(sha1->Final(aData));
	delete sha1;
	}

// The name shown in the list: the authority's common name, else its unit, else its organisation
static void LabelL(const CX509Certificate& aCert, TDes& aLabel)
	{
	static const TDesC* const fields[] = { &KX520CommonName, &KX520OrganizationalUnitName, &KX520OrganizationName };
	aLabel.Zero();
	for (TUint i = 0; i < sizeof fields / sizeof fields[0] && !aLabel.Length(); ++i)
		{
		HBufC* text = aCert.SubjectName().ExtractFieldL(*fields[i]);
		if (text)
			aLabel.Copy(text->Left(aLabel.MaxLength() - 5));		// (room for " (99)")
		delete text;
		}
	if (!aLabel.Length())
		aLabel.Copy(_L("Certificate"));
	}

HBufC8* CFSCertStoreServer::CertDataLC(const CCertStoreEntry& aEntry) const
	{
	const TInt size = aEntry.CertInfo().Size();
	HBufC8* data = HBufC8::NewLC(size);
	TPtr8 ptr(data->Des());
	RStoreReadStream stream;
	stream.OpenLC(*iStore, aEntry.DataStreamId());
	stream.ReadL(ptr, size);
	CleanupStack::PopAndDestroy(&stream);
	return data;
	}

TBool CFSCertStoreServer::IsRomRoot(const CCertStoreEntry& aEntry) const
	{
	return iRomHandles.Find(aEntry.CertInfo().CertificateId()) >= 0;
	}

// romroots.dat: the SHA-1 of the bundle, then the handles
void CFSCertStoreServer::ReadRomRootsL(TDes8& aBundle)
	{
	aBundle.Zero();
	iRomHandles.Reset();
	TFileName name;
	FileUtils::MakePrivateFilenameL(iFs, KRomRootsFile, name);
	RFile file;
	if (file.Open(iFs, name, EFileRead) != KErrNone)
		return;
	CleanupClosePushL(file);
	TInt size = 0;
	User::LeaveIfError(file.Size(size));
	User::LeaveIfError(file.Read(aBundle, KTrustHashLen));
	for (size -= aBundle.Length(); size >= 4; size -= 4)
		{
		TPckgBuf<TInt32> handle;
		User::LeaveIfError(file.Read(handle));
		iRomHandles.AppendL(handle());
		}
	CleanupStack::PopAndDestroy(&file);
	}

void CFSCertStoreServer::WriteRomRootsL(const TDesC8& aBundle)
	{
	TFileName name;
	FileUtils::MakePrivateFilenameL(iFs, KRomRootsFile, name);
	RFile file;
	User::LeaveIfError(file.Replace(iFs, name, EFileWrite));
	CleanupClosePushL(file);
	User::LeaveIfError(file.Write(aBundle));
	for (TInt i = 0; i < iRomHandles.Count(); ++i)
		{
		TPckgBuf<TInt32> handle(iRomHandles[i]);
		User::LeaveIfError(file.Write(handle));
		}
	CleanupStack::PopAndDestroy(&file);
	}

void CFSCertStoreServer::AddRomRootL(const TDesC8& aDer)
	{
	CX509Certificate* cert = CX509Certificate::NewLC(aDer);
	TCertLabel label;
	LabelL(*cert, label);
	const TInt length = label.Length();
	for (TInt i = 2; iEntryList->LabelExists(label) && i < 100; ++i)
		{
		label.SetLength(length);
		label.AppendFormat(_L(" (%d)"), i);
		}
	const TKeyIdentifier subject = cert->SubjectKeyIdentifierL();
	const TKeyIdentifier issuer;
	const TInt handle = iEntryList->NextFreeHandle();
	CCertInfo* info = CCertInfo::NewLC(label, EX509Certificate, ECACertificate, aDer.Length(), &subject, &issuer, handle,
			EFalse /* it comes with the image: switched off, not deleted */);
	const TStreamId data = WriteCertDataStreamL(aDer);
	RArray<TUid> apps;
	CleanupClosePushL(apps);
	apps.AppendL(KTrustInternet);
	CCertStoreEntry* entry = CCertStoreEntry::NewL(*info, apps, ETrue, data);
	CleanupStack::PopAndDestroy(&apps);
	CleanupStack::PopAndDestroy(info);
	CleanupStack::PushL(entry);
	iEntryList->AppendL(entry);
	CleanupStack::Pop(entry);
	iRomHandles.AppendL(handle);
	CleanupStack::PopAndDestroy(cert);
	}

void CFSCertStoreServer::SyncRomRootsL()
	{
	TBuf8<KTrustHashLen> taken;
	ReadRomRootsL(taken);
	TFindFile find(iFs);
	if (find.FindByDir(KBundleName, KBundleDir) != KErrNone)
		return;							// an image without TLS
	RFile file;
	User::LeaveIfError(file.Open(iFs, find.File(), EFileRead | EFileShareReadersOnly));
	CleanupClosePushL(file);
	TInt size = 0;
	User::LeaveIfError(file.Size(size));
	HBufC8* pem = HBufC8::NewLC(size);
	TPtr8 ptr(pem->Des());
	User::LeaveIfError(file.Read(ptr));
	TTrustHash bundle;
	Sha1L(*pem, bundle);
	if (bundle != taken)
		{
		const TUint32 start = User::NTickCount();
		// what the store has: each entry's hash, and whether the new bundle has it too
		RArray<TTrustHash> hashes;
		CleanupClosePushL(hashes);
		TInt i;
		for (i = 0; i < iEntryList->Count(); ++i)
			{
			HBufC8* data = CertDataLC(iEntryList->GetByIndex(i));
			TTrustHash hash;
			Sha1L(*data, hash);
			CleanupStack::PopAndDestroy(data);
			hashes.AppendL(hash);
			}
		const TInt had = hashes.Count();
		RArray<TInt> old(8);
		CleanupClosePushL(old);
		for (i = 0; i < iRomHandles.Count(); ++i)
			old.AppendL(iRomHandles[i]);
		iRomHandles.Reset();
		TInt added = 0, skipped = 0;
		TPtrC8 rest(*pem);
		for (HBufC8* der = NextCertificateL(rest); der; der = NextCertificateL(rest))
			{
			CleanupStack::PushL(der);
			TTrustHash hash;
			Sha1L(*der, hash);
			TInt at = KErrNotFound;
			for (i = 0; i < had && at < 0; ++i)
				if (hashes[i] == hash)
					at = i;
			if (at >= 0)
				{
				const TInt handle = iEntryList->GetByIndex(at).CertInfo().CertificateId();
				if (iRomHandles.Find(handle) < 0)
					iRomHandles.AppendL(handle);
				}
			else
				{
				TRAPD(err, AddRomRootL(*der));		// one that cannot be read does not cost the others
				if (err == KErrNoMemory || err == KErrDiskFull)
					User::Leave(err);
				err == KErrNone ? ++added : ++skipped;
				}
			CleanupStack::PopAndDestroy(der);
			}
		// an authority that left the bundle is not trusted any more (the user's own stay: they can be deleted)
		TInt removed = 0;
		for (i = 0; i < old.Count(); ++i)
			{
			const TInt index = iRomHandles.Find(old[i]) < 0 ? iEntryList->IndexForHandle(old[i]) : KErrNotFound;
			if (index < 0 || iEntryList->GetByIndex(index).CertInfo().IsDeletable())
				continue;
			iStore->DeleteL(iEntryList->GetByIndex(index).DataStreamId());
			delete iEntryList->Remove(index);
			++removed;
			}
		CleanupStack::PopAndDestroy(2, &hashes);
		UpdateStoreL();
		CompactStoreL();
		WriteRomRootsL(bundle);
		RDebug::Printf("PH: [certstore] the image's authorities: %d, %d new, %d removed, %d not readable, %d ms", iRomHandles.Count(),
				added, removed, skipped, User::NTickCount() - start);
		}
	CleanupStack::PopAndDestroy(2, &file);
	}

// The property counts the changes since the start of the system: a program that holds a list compares it with each
// connection. Bit 0: there are changes to ask for; most devices have none, and their programs never need this server.
void CFSCertStoreServer::TrustChanged(TInt aStep)
	{
	_LIT_SECURITY_POLICY_PASS(KAnyone);
	_LIT_SECURITY_POLICY_S0(KThisServer, 0x101F72A6);
	RProperty::Define(KTrustPropertyCat, KTrustPropertyKey, RProperty::EInt, KAnyone, KThisServer);
	TInt value = 0;
	RProperty::Get(KTrustPropertyCat, KTrustPropertyKey, value);
	if (value != 0 && aStep == 0)
		return;
	TInt some = 0;
	for (TInt i = 0; i < iEntryList->Count() && !some; ++i)
		if (IsTrustChange(iEntryList->GetByIndex(i), EFalse) || IsTrustChange(iEntryList->GetByIndex(i), ETrue))
			some = 1;
	RProperty::Set(KTrustPropertyCat, KTrustPropertyKey, (((value >> 1) + 1) << 1) | some);
	}

// The answer to KGetTrustChanges (trustchanges.h)
HBufC8* CFSCertStoreServer::TrustChangesL() const
	{
	CBufFlat* buf = CBufFlat::NewL(1024);
	CleanupStack::PushL(buf);
	RBufWriteStream out(*buf);
	CleanupClosePushL(out);
	TInt value = 0;
	RProperty::Get(KTrustPropertyCat, KTrustPropertyKey, value);
	out.WriteUint32L(KTrustChangesVersion);
	out.WriteUint32L(value);
	for (TInt round = 0; round < 2; ++round)			// 0: switched off, 1: added
		{
		TInt count = 0;
		TInt i;
		for (i = 0; i < iEntryList->Count(); ++i)
			if (IsTrustChange(iEntryList->GetByIndex(i), round))
				++count;
		out.WriteUint32L(count);
		for (i = 0; i < iEntryList->Count(); ++i)
			{
			const CCertStoreEntry& entry = iEntryList->GetByIndex(i);
			if (!IsTrustChange(entry, round))
				continue;
			HBufC8* data = CertDataLC(entry);
			if (round == 0)
				{
				TTrustHash hash;
				Sha1L(*data, hash);
				out.WriteL(hash);
				}
			else
				{
				out.WriteUint32L(data->Length());
				out.WriteL(*data);
				}
			CleanupStack::PopAndDestroy(data);
			}
		}
	out.CommitL();
	CleanupStack::PopAndDestroy(&out);
	HBufC8* result = buf->Ptr(0).AllocL();
	CleanupStack::PopAndDestroy(buf);
	return result;
	}

TBool CFSCertStoreServer::IsTrustChange(const CCertStoreEntry& aEntry, TBool aAdded) const
	{
	if (aEntry.CertInfo().CertificateOwnerType() != ECACertificate || aEntry.CertInfo().CertificateFormat() != EX509Certificate)
		return EFalse;
	const TBool trusted = aEntry.Trusted() && aEntry.IsApplicable(KTrustInternet);
	return aAdded ? trusted && !IsRomRoot(aEntry) : !trusted && IsRomRoot(aEntry);
	}

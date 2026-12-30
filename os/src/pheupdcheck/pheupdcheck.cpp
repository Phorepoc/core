// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheupdcheck.cpp -- starts an OTA update through the 2010 FOTA stack, with no device-management server:
//  pheupdcheck <url> [version]
// fotaserver downloads <url> itself (the download manager) and then updates: update.req -> a firmware-update reset ->
// the board's update agent writes it into the inactive slot. fotaserver reads the network access point from a DM profile
// (CFotaDownload::SetIapToUseL -> CFotaServer::GetProfileDataL), so this creates one -- "Phorepoc updates", no server,
// one Internet connection with no fixed access point (-1: fotaserver then uses the active connection) -- once, and reuses it.
#include <e32base.h>
#include <e32debug.h>
#include <SyncMLClient.h>
#include <SyncMLClientDM.h>
#include <FotaEngine.h>
#include <es_sock.h>
#include <es_enum.h>

_LIT(KProfileName, "Phorepoc updates");
_LIT8(KServerId, "phorepoc-updates");
_LIT8(KIapProperty, "NSmlIapId");		// fotaconst.h KNSmlIAPId
const TInt KInternet = 0x101F99F0;		// KUidNSmlMediumTypeInternet
const TInt KPkgId = 1;

static void Log(TRefByValue<const TDesC> aFmt, ...)
	{
	TBuf<256> b;
	VA_LIST l;
	VA_START(l, aFmt);
	b.AppendFormatList(aFmt, l);
	TBuf8<256> b8;
	b8.Copy(b);
	RDebug::Printf("[pheupdcheck] %S", &b8);		// the 8-bit call: it reaches the board's debug log
	}

// the access point of the connection that is up (Wi-Fi or packet data), -1 when none: fotaserver takes the profile's
// access point, and without one (-1) only an access point a DM session itself uses -- else the download manager asks the
// user ("Always ask"), which a silent update must not (fotadownload.cpp SetIapToUseL / CreateDownloadL)
static TInt ActiveIapL()
	{
	RSocketServ ss;
	User::LeaveIfError(ss.Connect());
	CleanupClosePushL(ss);
	RConnection conn;
	User::LeaveIfError(conn.Open(ss));
	CleanupClosePushL(conn);
	TUint count = 0;
	TInt iap = KErrNotFound;
	if (conn.EnumerateConnections(count) == KErrNone && count > 0)
		{
		TConnectionInfoBuf info;
		if (conn.GetConnectionInfo(1, info) == KErrNone)
			iap = info().iIapId;
		}
	CleanupStack::PopAndDestroy(2, &ss);
	return iap;
	}

// the DM profile fotaserver reads its access point from: the existing one, else a new one -- its connection (re)written
// every time, so a profile an earlier, interrupted run left behind is completed
static TSmlProfileId ProfileL(RSyncMLSession& aSml)
	{
	RArray<TSmlProfileId> ids;
	CleanupClosePushL(ids);
	Log(_L("step: ListProfilesL"));
	aSml.ListProfilesL(ids, ESmlDevMan);
	TSmlProfileId found = KErrNotFound;
	for (TInt i = 0; i < ids.Count() && found == KErrNotFound; ++i)
		{
		RSyncMLDevManProfile p;
		p.OpenL(aSml, ids[i], ESmlOpenRead);
		if (p.DisplayName() == KProfileName)
			found = ids[i];
		p.Close();
		}
	CleanupStack::PopAndDestroy(&ids);
	RSyncMLDevManProfile p;
	if (found != KErrNotFound)
		{
		Log(_L("step: profile OpenL %d"), found);
		p.OpenL(aSml, found, ESmlOpenReadWrite);
		CleanupClosePushL(p);
		}
	else
		{
		Log(_L("step: profile CreateL"));
		p.CreateL(aSml);
		CleanupClosePushL(p);
		p.SetDisplayNameL(KProfileName);
		p.SetServerIdL(KServerId);
		p.UpdateL();
		}
	RSyncMLConnection c;
	Log(_L("step: connection OpenL"));
	c.OpenL(p, KInternet);		// (a saved profile has its connection; CreateL is for a profile not yet stored: KErrArgument)
	CleanupClosePushL(c);
	c.SetServerURIL(_L8("http://127.0.0.1/"));		// no DM server: the result report after the update fails, harmlessly
	TBuf8<16> iap;
	iap.AppendNum(ActiveIapL());
	Log(_L("step: access point %d"), ActiveIapL());
	c.SetPropertyL(KIapProperty, iap);
	c.UpdateL();
	CleanupStack::PopAndDestroy(&c);
	const TSmlProfileId id = p.Identifier();
	CleanupStack::PopAndDestroy(&p);
	Log(_L("DM profile %d ready"), id);
	return id;
	}

static TInt MainL()
	{
	TBuf<512> cmd;
	if (User::CommandLineLength() > cmd.MaxLength())
		return KErrTooBig;
	User::CommandLine(cmd);
	cmd.TrimAll();
	const TInt sp = cmd.Locate(' ');
	TBuf8<512> url;
	TBuf8<64> version;
	url.Copy(sp < 0 ? TPtrC(cmd) : cmd.Left(sp));
	if (sp >= 0)
		version.Copy(cmd.Mid(sp + 1).Left(64));
	if (url.Length() == 0)
		{
		Log(_L("usage: pheupdcheck <url> [version]"));
		return KErrArgument;
		}
	RSyncMLSession sml;
	Log(_L("step: RSyncMLSession::OpenL"));
	sml.OpenL();
	CleanupClosePushL(sml);
	const TSmlProfileId prof = ProfileL(sml);
	CleanupStack::PopAndDestroy(&sml);
	RFotaEngineSession fota;
	Log(_L("step: RFotaEngineSession::OpenL"));
	fota.OpenL();
	CleanupClosePushL(fota);
	const TInt r = fota.DownloadAndUpdate(KPkgId, url, prof, _L8("Phorepoc"), version);
	TBuf<512> u;
	u.Copy(url);
	Log(_L("DownloadAndUpdate(%S, profile %d) = %d"), &u, prof, r);
	// stay connected while the download runs: fotaserver suspends an active download when its last client closes
	// (CFotaServer::HandleAllClientsClosed -> StopDownload, result 409). After the download it resets into the update.
	RFotaEngineSession::TState last = RFotaEngineSession::EIdle;
	for (TInt i = 0; r == KErrNone && i < 3600; ++i)
		{
		const RFotaEngineSession::TState s = fota.GetState(KPkgId);
		if (s != last)
			Log(_L("state %d"), s);
		last = s;
		if (s == RFotaEngineSession::EDownloadFailed || s == RFotaEngineSession::EUpdateFailed
				|| s == RFotaEngineSession::EUpdateFailedNoData || s == RFotaEngineSession::EUpdateSuccessful)
			break;
		User::After(1000000);
		}
	CleanupStack::PopAndDestroy(&fota);
	return r == KErrNone && last == RFotaEngineSession::EDownloadFailed ? KErrGeneral : r;
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TInt r = KErrNoMemory;
	if (cleanup)
		{
		TRAPD(leave, r = MainL());
		if (leave != KErrNone)
			r = leave;
		delete cleanup;
		}
	Log(_L("exit %d"), r);
	return r;
	}

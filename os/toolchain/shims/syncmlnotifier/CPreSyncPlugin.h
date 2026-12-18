// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// CPreSyncPlugin.h -- stand-in for the pre-sync (roaming) ECOM plug-in interface syncmlnotifier includes
// (SyncMLAppLaunchNotifier.cpp, SyncMLPreSyncPluginInterface.cpp); the 2010 release does not carry the header. Only
// the members those sources use. The notifier calls it only to ask "may a data sync run while roaming?" on an
// Internet profile; no implementation of this interface exists in the image, so that lookup lists none.
#ifndef CPRESYNCPLUGIN_H
#define CPRESYNCPLUGIN_H
#include <e32base.h>
#include <ecom/ecom.h>
#include <SyncMLDef.h>

// the interface UID: not published with the release; a placeholder no plug-in in the image registers
const TUid KPreSyncPluginInterfaceUid = { 0x2000BB98 };
// the roaming setting the same data-sync check reads (KCRUidNSmlDSApp; also unpublished): a key the image's keyfile
// does not hold, so the read leaves and no roaming check runs -- the data-sync path only, never the firmware update
const TUint32 KNSmlDSRoamingFeature = 0x00010000;
enum { EAspRoamingSettingFeatureEnabled = 1 };

class CPreSyncPlugin : public CBase
	{
public:
	static CPreSyncPlugin* NewL(TUid aImplementationUid)
		{
		TAny* p = REComSession::CreateImplementationL(aImplementationUid, _FOFF(CPreSyncPlugin, iDtor_ID_Key));
		return reinterpret_cast<CPreSyncPlugin*>(p);
		}
	virtual ~CPreSyncPlugin() { REComSession::DestroyedImplementation(iDtor_ID_Key); }
	virtual void SetProfile(const TSmlProfileId& aProfileId) = 0;
	virtual TBool IsSupported() = 0;
	virtual TBool CanSyncL() = 0;
public:
	TUid iDtor_ID_Key;
	};
#endif

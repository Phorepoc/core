// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// The radio access technology the phone is registered on, as the modem reports it. The telephony interfaces of this system end at
// 3G (RMobilePhone::TMobilePhoneNetworkMode has no value for LTE, which programs see as WCDMA); this property carries the rest.
#ifndef PH_RADIO_ACCESS_H
#define PH_RADIO_ACCESS_H

#include <e32property.h>

// Category: the network information of the telephony services (KPSUidNetworkInfo). Value: <AcT> of 3GPP TS 27.007 +COPS / +CREG,
// KPheAccessNoService without a registration, KPheAccessUnknown while no modem has reported anything.
const TInt KPheRadioAccessCategory = 0x10202999;
const TUint KPheRadioAccessKey = 0x50484154;
const TInt KPheAccessUnknown = -1;
const TInt KPheAccessNoService = -2;

enum TPheAccessClass { EPheAccessNone, EPheAccessGsm, EPheAccessEdge, EPheAccessUmts, EPheAccessHspa, EPheAccessLte };

inline TPheAccessClass PheAccessClass(TInt aAct)
	{
	switch (aAct)
		{
		case 0: case 1: case 8: return EPheAccessGsm;
		case 3: return EPheAccessEdge;
		case 2: return EPheAccessUmts;
		case 4: case 5: case 6: return EPheAccessHspa;
		case 7: case 9: case 10: case 13: return EPheAccessLte;		// 13: LTE with a second 5G carrier
		default: return EPheAccessNone;
		}
	}

// Whoever comes first defines it (the telephony server or the system application, both with WriteDeviceData).
inline void PheDefineRadioAccess()
	{
	const TInt r = RProperty::Define(TUid::Uid(KPheRadioAccessCategory), KPheRadioAccessKey, RProperty::EInt,
		TSecurityPolicy(TSecurityPolicy::EAlwaysPass), TSecurityPolicy(ECapabilityWriteDeviceData));
	if (r == KErrNone)
		RProperty::Set(TUid::Uid(KPheRadioAccessCategory), KPheRadioAccessKey, KPheAccessUnknown);
	}

inline TInt PheRadioAccess()
	{
	TInt act = KPheAccessUnknown;
	return RProperty::Get(TUid::Uid(KPheRadioAccessCategory), KPheRadioAccessKey, act) == KErrNone ? act : KPheAccessUnknown;
	}

#endif

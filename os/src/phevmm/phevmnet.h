// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phevmnet.h -- what stands between the monitor's network card and the network behind it (phevmnet.dll, loaded only for a
// machine with net=yes): Ethernet frames in both directions.
#ifndef __PHEVMNET_H__
#define __PHEVMNET_H__
#include <e32std.h>

_LIT(KPheVmNetDll, "phevmnet.dll");
const TInt KVmFrameMax = 1514;				// an Ethernet frame without its check sum

class MVmNetSink								// the monitor's side
	{
public:
	virtual TBool Frame(const TUint8* aData, TInt aLen) = 0;		// a frame for the guest; EFalse: it has no room, the frame is lost
	virtual void Message(const TDesC8& aText) = 0;
	};

struct TVmForward { TUint16 iHost, iGuest; };	// a port of this machine's 127.0.0.1 that leads to one of the guest

class MVmNet									// the network's side
	{
public:
	virtual void Send(const TUint8* aData, TInt aLen) = 0;			// a frame from the guest; any thread; does not wait
	virtual void Stop() = 0;										// ends the thread and deletes the object
	};

typedef TInt (*TNewVmNet)(MVmNet*& aNet, MVmNetSink& aSink, const TVmForward* aForwards, TInt aCount);	// ordinal 1
#endif

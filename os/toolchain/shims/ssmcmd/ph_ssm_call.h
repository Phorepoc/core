// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS. The calls of the start-up list's commands to the system state manager, made without blocking.
//
// Both ends run in sysstatemgr.exe: the commands in the command list server's thread (!CleSrv), the state manager in its own
// (!SysStateMgr). The state manager calls the command list server synchronously -- connect, cancel, close, in
// CSsmSwpTransitionScheduler::RunL among others. The two commands on system-wide properties called back synchronously (RSsmStateManager::
// Connect, RegisterSwpMapping): when both happened at once, each thread waited for the other for ever, and the rest of the start-up list
// never ran. Seen in the memory of a stopped boot: !CleSrv in CCmdCreateSwp::Execute -> CreateSession, !SysStateMgr in
// ~CSsmSwpIndividualTransitionScheduler -> RCleSession::Close.
//
// CPhSsmCall owns the session and does connect + one request as an active object. A command that is cancelled or deleted lets go of it at
// once; it then ends by itself when the server has answered.
#ifndef PH_SSM_CALL_H
#define PH_SSM_CALL_H
#include <e32base.h>
#include <ssm/ssmstatemanager.h>
#include <ssm/ssmswp.h>
#include "ssmclisrv.h"

class RPhSsmSession : public RSsmStateManager
	{
public:
	TInt ConnectAsync(TRequestStatus& aStatus)
		{
		return CreateSession(KSsmServerName, TVersion(KSsmServMajorVersionNumber, KSsmServMinorVersionNumber, KSsmServBuildVersionNumber),
				-1, &aStatus);
		}
	void RegisterAsync(TUint aKey, const TDesC& aFile, TRequestStatus& aStatus)
		{ SendReceive(ERequestRegisterSwpMapping, TIpcArgs(aKey, &aFile), aStatus); }
	void CancelChangeAsync() { Send(ERequestSwpChangeCancel); }
	};

class CPhSsmCall : public CActive
	{
public:
	CPhSsmCall(TUint aKey, TInt aValue, TRequestStatus& aClient)
		: CActive(EPriorityStandard), iKey(aKey), iValue(aValue), iClient(&aClient)
		{ CActiveScheduler::Add(this); }
	~CPhSsmCall()
		{
		Cancel();				// (never active here: Release)
		iSession.Close();
		iFile.Close();
		}
	// aFile: register the property's policy file; NULL: request the change to aValue
	void Start(const TDesC* aFile)
		{
		iRegister = aFile != NULL;
		TInt r = aFile ? iFile.Create(*aFile) : KErrNone;
		if (r == KErrNone)
			{
			iStatus = KRequestPending;
			r = iSession.ConnectAsync(iStatus);
			}
		if (r == KErrNone)
			SetActive();
		else
			CompleteClient(r);
		}
	void Abandon()
		{
		if (iClient && IsActive() && iSent && !iRegister)
			iSession.CancelChangeAsync();
		CompleteClient(KErrCancel);
		}
	void Release()
		{
		Abandon();
		if (IsActive())
			iOrphan = ETrue;
		else
			delete this;
		}
private:
	void CompleteClient(TInt aError)
		{
		if (iClient)
			User::RequestComplete(iClient, aError);		// (sets iClient to NULL)
		}
	void RunL()
		{
		if (iStatus == KErrNone && !iSent && iClient)
			{
			iSent = ETrue;
			if (iRegister)
				iSession.RegisterAsync(iKey, iFile, iStatus);
			else
				iSession.RequestSwpChange(TSsmSwp(iKey, iValue), iStatus);
			SetActive();
			return;
			}
		CompleteClient(iStatus.Int());
		if (iOrphan)
			delete this;
		}
	void DoCancel() {}
private:
	RPhSsmSession iSession;
	RBuf iFile;
	TUint iKey;
	TInt iValue;
	TRequestStatus* iClient;
	TBool iRegister, iSent, iOrphan;
	};

// what the commands hold in place of RSsmStateManager
class RPhSsm
	{
public:
	RPhSsm() : iCall(NULL) {}
	TInt Connect() { return KErrNone; }										// part of each call below
	TInt RegisterSwpMapping(TUint, const TDesC&) { return KErrNone; }		// done before the command's RunL
	void StartRegister(TRequestStatus& aStatus, TUint aKey, const TDesC& aFile) { Start(aStatus, aKey, 0, &aFile); }
	void RequestSwpChange(const TSsmSwp& aSwp, TRequestStatus& aStatus) { Start(aStatus, aSwp.Key(), aSwp.Value(), NULL); }
	void RequestSwpChangeCancel() { Abandon(); }
	void Abandon() { if (iCall) iCall->Abandon(); }
	void Close()
		{
		if (iCall)
			iCall->Release();
		iCall = NULL;
		}
private:
	void Start(TRequestStatus& aStatus, TUint aKey, TInt aValue, const TDesC* aFile)
		{
		Close();
		aStatus = KRequestPending;
		iCall = new CPhSsmCall(aKey, aValue, aStatus);
		if (iCall)
			iCall->Start(aFile);
		else
			{
			TRequestStatus* s = &aStatus;
			User::RequestComplete(s, KErrNoMemory);
			}
		}
private:
	CPhSsmCall* iCall;
	};

#endif

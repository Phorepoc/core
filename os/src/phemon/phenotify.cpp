// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phenotify.cpp -- the notifier server of an image without a screen. Programs reach the user through the server "!Notifier"
// (RNotifier, User::InfoPrint). In an image with a user interface the window environment provides it; some system parts ask for
// it at their start and give up without it, a dial-up or Ethernet connection for instance. The messages and answers are those of
// the text window server's notifier (kernel/eka/ewsrv/ws_main.cpp):
//
//   a note (InfoPrint)                    a line in the kernel's log
//   a question with one or two buttons    a line in the log; the answer is what Escape gives (0), with one button that button (1)
//   a notifier plug-in, by its number     KErrNotFound: there are none here
#include <e32base.h>
#include <e32debug.h>
#include <e32notif.h>

const TInt KTextMax = 200;			// characters of a note or question that are logged

class CNoteSession : public CSession2
	{
private:
	void ServiceL(const RMessage2& aMessage);
	static void LogL(const RMessage2& aMessage, TInt aArg);
	};

class CNoteServer : public CServer2
	{
public:
	CNoteServer() : CServer2(EPriorityStandard) {}
private:
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2&) const
		{
		if (!User::QueryVersionSupported(TVersion(1, 0, 0), aVersion))
			User::Leave(KErrNotSupported);
		return new(ELeave) CNoteSession;
		}
	};

void CNoteSession::LogL(const RMessage2& aMessage, TInt aArg)
	{
	const TInt length = User::LeaveIfError(aMessage.GetDesLength(aArg));
	if (length > 0x1000)
		User::Leave(KErrArgument);
	HBufC* text = HBufC::NewLC(length);
	TPtr to(text->Des());
	aMessage.ReadL(aArg, to);
	const TPtrC shown(text->Left(KTextMax));
	RDebug::Print(_L("PH: [notify] %S"), &shown);
	CleanupStack::PopAndDestroy(text);
	}

void CNoteSession::ServiceL(const RMessage2& aMessage)
	{
	TInt answer = KErrNone;
	switch (aMessage.Function())
		{
	case ENotifierInfoPrint:
		LogL(aMessage, 0);
		break;
	case ENotifierNotify:
		{
		LogL(aMessage, 1);									// both lines and the names of the buttons, one behind the other
		const TInt second = aMessage.Int3() & KMaxTUint16;	// length of the second button's name
		aMessage.WriteL(0, TPckgC<TInt>(second ? 0 : 1));
		break;
		}
	case ENotifierNotifyCancel:								// every question is answered at once
	case ECancelNotifier:
		break;
	case EStartNotifier:
	case EStartNotifierAndGetResponse:
	case EUpdateNotifier:
	case EUpdateNotifierAndGetResponse:
		RDebug::Printf("PH: [notify] no notifier %08x here", aMessage.Int0());
		answer = KErrNotFound;
		break;
	default:
		answer = KErrNotSupported;
		}
	aMessage.Complete(answer);
	}

static void RunL()
	{
	CActiveScheduler* scheduler = new(ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	CNoteServer* server = new(ELeave) CNoteServer;
	CleanupStack::PushL(server);
	server->StartL(__NOTIFIER_NAME);
	RProcess::Rendezvous(KErrNone);
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2, scheduler);
	}

TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(r, RunL());
	delete cleanup;
	return r;
	}

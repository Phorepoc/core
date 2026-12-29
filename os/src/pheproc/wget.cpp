// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// wget.cpp -- wget [-q] [-c] [-O file] [-T seconds] url...: downloads over http and https with the system's HTTP stack, its TLS engine and
// its certificate authorities. The names of the files, the options and the exit codes are those of GNU wget; nothing of its code is in here.
// A certificate that cannot be verified ends the download: there is nobody to ask, and no option to go on.
#include <e32base.h>
#include <es_sock.h>
#include <http.h>
#include <uri8.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include "phenet.h"
#include "phe_start.h"

enum TExit { EExitOk = 0, EExitOther = 1, EExitUsage = 2, EExitFile = 3, EExitNetwork = 4, EExitTls = 5, EExitServer = 8 };

const TInt KTlsFirst = -7400, KTlsLast = -7600;		// sslerr.h: SSL_ERROR_BASE, alerts from -7500 on

static const char* WhyText(TInt aError)
	{
	switch (aError)
		{
	case KErrEof:
	case KErrDisconnected:	return "the server closed the connection";
	case KErrCouldNotConnect:	return "connection refused";
	case KErrNotFound:		return "the server's answer is not HTTP";		// the HTTP stack found no status line; an unknown name is KErrDndNameNotFound
	case -7404:
	case -7542:		return "the server's certificate is not valid for this address";
	case -7544:		return "the server's certificate was revoked";
	case -7545:		return "the server's certificate has expired or is not valid yet";
	case -7419:
	case -7546:
	case -7548:		return "the server's certificate is from an authority the system does not trust";
	case -7540:
	case -7570:		return "no common encryption with the server";
	default:		return NetError(aError);
		}
	}

static TBool IsTls(TInt aError)
	{
	return aError <= KTlsFirst && aError > KTlsLast;
	}

// Waits for one asynchronous request with the active scheduler running.
class CWait : public CActive
	{
public:
	CWait() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }
	~CWait() { Cancel(); }
	TInt Start(RConnection& aConnection)
		{
		iConnection = &aConnection;
		aConnection.Start(iStatus);
		SetActive();
		iLoop.Start();
		return iStatus.Int();
		}
private:
	void RunL() { iLoop.AsyncStop(); }
	void DoCancel() { iConnection->Close(); }
	RConnection* iConnection;
	CActiveSchedulerWait iLoop;
	};

class CGet : public CBase, public MHTTPTransactionCallback
	{
public:
	~CGet();
	TInt ConnectL();
	int GetL(const char* aUrl, const char* aFile, TBool aResume);
	TBool iQuiet;
	TInt iTimeoutS;
private:
	void MHFRunL(RHTTPTransaction aTransaction, const THTTPEvent& aEvent);
	TInt MHFRunError(TInt aError, RHTTPTransaction aTransaction, const THTTPEvent& aEvent);
	void HeadersL(RHTTPTransaction& aTransaction);
	void Body(const TDesC8& aPart);
	void Progress(TBool aLast);
	void Stop();
	static TInt Tick(TAny* aSelf);
private:
	RSocketServ iServ;
	RConnection iConnection;
	RHTTPSession iSession;
	TBool iOpen;
	RHTTPTransaction iTransaction;
	CActiveSchedulerWait iLoop;
	const char* iFile;		// "-" = standard output
	int iOut;
	int iFileError;
	TInt iStatus, iError;
	off_t iHave;			// bytes of an earlier try that the server need not send again
	off_t iDone, iTotal;	// iTotal < 0: the server did not say
	TUint32 iStarted, iLastEvent, iLastShown;
	TBool iTimedOut;
	};

CGet::~CGet()
	{
	if (iOpen)
		iSession.Close();
	iConnection.Close();
	iServ.Close();
	}

TInt CGet::ConnectL()
	{
	User::LeaveIfError(iServ.Connect());
	User::LeaveIfError(iConnection.Open(iServ));
	CWait* wait = new (ELeave) CWait;
	const TInt r = wait->Start(iConnection);
	delete wait;
	if (r != KErrNone)
		return r;
	iSession.OpenL();
	iOpen = ETrue;
	RStringPool pool = iSession.StringPool();
	const TStringTable& table = RHTTPSession::GetTable();
	RHTTPConnectionInfo info = iSession.ConnectionInfo();
	info.SetPropertyL(pool.StringF(HTTP::EHttpSocketServ, table), THTTPHdrVal(iServ.Handle()));
	// (the stack takes the address as a number of 32 bits, on 64 bit too: programs' memory lies in one window of 4 GB)
	info.SetPropertyL(pool.StringF(HTTP::EHttpSocketConnection, table), THTTPHdrVal((TInt)(TUint32)(unsigned long)&iConnection));
	info.SetPropertyL(pool.StringF(HTTP::ESecureDialog, table), THTTPHdrVal(pool.StringF(HTTP::EDialogNoPrompt, table)));
	return KErrNone;
	}

int CGet::GetL(const char* aUrl, const char* aFile, TBool aResume)
	{
	TPtrC8 url((const TUint8*)aUrl);
	TUriParser8 uri;
	if (uri.Parse(url) != KErrNone || !uri.IsPresent(EUriHost) || uri.Extract(EUriHost).Length() == 0)
		{
		fprintf(stderr, "wget: %s: not an address\n", aUrl);
		return EExitUsage;
		}
	const TPtrC8 scheme = uri.Extract(EUriScheme);
	if (scheme.CompareF(_L8("http")) != 0 && scheme.CompareF(_L8("https")) != 0)
		{
		fprintf(stderr, "wget: %s: only http and https\n", aUrl);
		return EExitUsage;
		}
	iFile = aFile;
	iOut = -1;
	iFileError = 0;
	iStatus = 0;
	iError = KErrNone;
	iDone = 0;
	iTotal = -1;
	iHave = 0;
	iTimedOut = EFalse;
	struct stat st;
	if (aResume && strcmp(aFile, "-") != 0 && stat(aFile, &st) == 0)
		iHave = st.st_size;

	RStringPool pool = iSession.StringPool();
	const TStringTable& table = RHTTPSession::GetTable();
	iTransaction = iSession.OpenTransactionL(uri, *this, pool.StringF(HTTP::EGET, table));
	CleanupClosePushL(iTransaction);
	RHTTPHeaders headers = iTransaction.Request().GetHeaderCollection();
	RStringF agent = pool.OpenFStringL(_L8("Wget (Phorepoc)"));
	CleanupClosePushL(agent);
	headers.SetFieldL(pool.StringF(HTTP::EUserAgent, table), THTTPHdrVal(agent));
	CleanupStack::PopAndDestroy(&agent);
	RStringF any = pool.OpenFStringL(_L8("*/*"));
	CleanupClosePushL(any);
	headers.SetFieldL(pool.StringF(HTTP::EAccept, table), THTTPHdrVal(any));
	CleanupStack::PopAndDestroy(&any);
	if (iHave > 0)
		{
		TBuf8<40> range;
		range.Format(_L8("bytes=%Ld-"), (TInt64)iHave);
		headers.SetRawFieldL(pool.StringF(HTTP::ERange, table), range, _L8(","));
		}
	CPeriodic* tick = CPeriodic::NewL(CActive::EPriorityStandard);
	CleanupStack::PushL(tick);
	iTransaction.SubmitL();
	iStarted = iLastEvent = iLastShown = User::NTickCount();
	tick->Start(1000000, 1000000, TCallBack(Tick, this));
	iLoop.Start();
	CleanupStack::PopAndDestroy(2);		// tick, iTransaction

	if (iOut >= 0 && iOut != 1 && close(iOut) != 0 && !iFileError)
		iFileError = errno;
	if (iFileError)
		{
		fprintf(stderr, "%swget: %s: %s\n", iQuiet ? "" : "\n", aFile, strerror(iFileError));
		return EExitFile;
		}
	if (iTimedOut)
		{
		fprintf(stderr, "%swget: %s: no data for %d s\n", iQuiet ? "" : "\n", aUrl, iTimeoutS);
		return EExitNetwork;
		}
	if (iStatus == 416 && iHave > 0)
		{
		if (!iQuiet)
			fprintf(stderr, "%s: complete already\n", aFile);
		return EExitOk;
		}
	if (iStatus >= 300)
		{
		fprintf(stderr, "wget: %s: the server answered %d\n", aUrl, iStatus);
		return EExitServer;
		}
	if (iError == KErrNone && iTotal >= 0 && iDone != iTotal)
		iError = KErrEof;
	if (iError != KErrNone)
		{
		if (iDone > 0 && !iQuiet)
			fprintf(stderr, "\n");
		fprintf(stderr, "wget: %s: %s (%d)\n", aUrl, WhyText(iError), iError);
		return IsTls(iError) ? EExitTls : EExitNetwork;
		}
	if (!iQuiet)
		Progress(ETrue);
	return EExitOk;
	}

void CGet::Stop()
	{
	if (iLoop.IsStarted())
		iLoop.AsyncStop();
	}

TInt CGet::Tick(TAny* aSelf)
	{
	CGet* self = static_cast<CGet*>(aSelf);
	if (!self->iTimedOut && self->iTimeoutS > 0 && User::NTickCount() - self->iLastEvent > (TUint32)self->iTimeoutS * 1000)
		{
		self->iTimedOut = ETrue;
		self->iTransaction.Cancel();
		self->Stop();
		}
	return 1;
	}

void CGet::HeadersL(RHTTPTransaction& aTransaction)
	{
	RHTTPResponse response = aTransaction.Response();
	iStatus = response.StatusCode();
	if (iStatus != 200 && iStatus != 206)
		return;
	THTTPHdrVal length;
	if (response.GetHeaderCollection().GetField(iSession.StringPool().StringF(HTTP::EContentLength, RHTTPSession::GetTable()), 0, length) == KErrNone
		&& length.Type() == THTTPHdrVal::KTIntVal)
		iTotal = length.Int();
	if (iStatus == 200)
		iHave = 0;			// the whole file comes, whatever was asked for
	if (strcmp(iFile, "-") == 0)
		iOut = 1;
	else if (iOut < 0)
		{
		iOut = open(iFile, O_WRONLY | O_CREAT | (iStatus == 206 ? O_APPEND : O_TRUNC), 0666);
		if (iOut < 0)
			iFileError = errno ? errno : EIO;
		}
	if (!iQuiet && !iFileError)
		{
		if (iTotal >= 0)
			fprintf(stderr, "%s: %ld bytes%s\n", iFile, (long)iTotal, iHave ? " more" : "");
		else
			fprintf(stderr, "%s: size not known\n", iFile);
		}
	}

void CGet::Body(const TDesC8& aPart)
	{
	const TUint8* p = aPart.Ptr();
	TInt left = aPart.Length();
	iDone += left;
	while (left > 0 && !iFileError)
		{
		const int n = write(iOut, p, left);
		if (n > 0)
			{
			p += n;
			left -= n;
			}
		else if (n == 0 || errno != EINTR)
			iFileError = n == 0 ? ENOSPC : errno;
		}
	if (!iQuiet && User::NTickCount() - iLastShown >= 1000)
		Progress(EFalse);
	}

// One line that is written over: on a terminal only. The last one always comes.
void CGet::Progress(TBool aLast)
	{
	const TUint32 now = User::NTickCount();
	iLastShown = now;
	const TBool terminal = isatty(2);
	if (!aLast && !terminal)
		return;
	const TUint32 ms = now - iStarted ? now - iStarted : 1;
	const long rate = (long)((TInt64)iDone * 1000 / ms / 1024);
	fprintf(stderr, terminal ? "\r" : "");
	if (iTotal > 0)
		fprintf(stderr, "%3d%%  ", (int)((TInt64)iDone * 100 / iTotal));
	fprintf(stderr, "%ld KB  %ld KB/s  %lu s ", (long)((iDone + 1023) / 1024), rate, (unsigned long)((ms + 500) / 1000));
	fprintf(stderr, aLast ? "\n" : "");
	fflush(stderr);
	}

void CGet::MHFRunL(RHTTPTransaction aTransaction, const THTTPEvent& aEvent)
	{
	if (iTimedOut)
		return;
	iLastEvent = User::NTickCount();
	switch (aEvent.iStatus)
		{
	case THTTPEvent::EGotResponseHeaders:
		HeadersL(aTransaction);
		break;
	case THTTPEvent::EGotResponseBodyData:
		{
		MHTTPDataSupplier* body = aTransaction.Response().Body();
		TPtrC8 part;
		body->GetNextDataPart(part);
		if (iOut >= 0 && !iFileError)
			Body(part);
		body->ReleaseData();
		break;
		}
	case THTTPEvent::ESucceeded:
		Stop();
		break;
	case THTTPEvent::EFailed:
		if (iError == KErrNone && iStatus < 300)
			iError = KErrDisconnected;
		Stop();
		break;
	default:
		if (aEvent.iStatus < 0 && iError == KErrNone)
			iError = aEvent.iStatus;		// EFailed follows
		break;
		}
	if (iFileError && iLoop.IsStarted())
		{
		iTransaction.Cancel();
		Stop();
		}
	}

TInt CGet::MHFRunError(TInt aError, RHTTPTransaction /*aTransaction*/, const THTTPEvent& /*aEvent*/)
	{
	if (iError == KErrNone)
		iError = aError;
	iTransaction.Cancel();
	Stop();
	return KErrNone;
	}

// The last part of the address, without what a file name cannot hold; a name that exists gets a number behind it, as with GNU wget.
static void NameFor(const char* aUrl, char* aOut, size_t aMax, TBool aResume)
	{
	const char* p = strstr(aUrl, "://");
	p = p ? p + 3 : aUrl;
	const char* end = p + strcspn(p, "?#");
	const char* slash = NULL;
	for (const char* q = p; q < end; ++q)
		if (*q == '/')
			slash = q;
	size_t n = 0;
	if (slash)
		for (const char* q = slash + 1; q < end && n < aMax - 8; ++q)
			aOut[n++] = strchr("\\:*\"<>|", *q) || (unsigned char)*q < 32 ? '_' : *q;
	aOut[n] = 0;
	if (n == 0 || strcmp(aOut, ".") == 0 || strcmp(aOut, "..") == 0)
		{
		strcpy(aOut, "index.html");
		n = 10;
		}
	struct stat st;
	for (int i = 1; !aResume && i < 1000 && stat(aOut, &st) == 0; ++i)
		snprintf(aOut + n, aMax - n, ".%d", i);
	}

static void RunL(int argc, char** argv, int aFirst, const char* aFile, TBool aQuiet, TBool aResume, TInt aTimeoutS, int& aExit)
	{
	CActiveScheduler* scheduler = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	CGet* get = new (ELeave) CGet;
	CleanupStack::PushL(get);
	get->iQuiet = aQuiet;
	get->iTimeoutS = aTimeoutS;
	const TInt r = get->ConnectL();
	if (r != KErrNone)
		{
		fprintf(stderr, "wget: no connection: %s\n", NetError(r));
		aExit = EExitNetwork;
		}
	else
		for (int i = aFirst; i < argc; ++i)
			{
			char url[2048], name[256];
			snprintf(url, sizeof url, "%s%s", strstr(argv[i], "://") ? "" : "http://", argv[i]);
			if (!aFile)
				NameFor(url, name, sizeof name, aResume);
			int rc = EExitOther;
			TRAPD(e, rc = get->GetL(url, aFile ? aFile : name, aResume));
			if (e != KErrNone)
				{
				fprintf(stderr, "wget: %s: %s (%d)\n", url, WhyText(e), e);
				rc = EExitNetwork;
				}
			if (rc != EExitOk && aExit == EExitOk)
				aExit = rc;
			}
	CleanupStack::PopAndDestroy(get);
	CActiveScheduler::Install(NULL);
	CleanupStack::PopAndDestroy(scheduler);
	}

static int Usage()
	{
	fprintf(stderr, "usage: wget [-q] [-c] [-O file] [-T seconds] url...\n"
					"  -O file     write there, - = standard output (one address)\n"
					"  -c          go on with a file that is not complete\n"
					"  -T seconds  give up after so long without data (60; 0 = never)\n"
					"  -q          say nothing but errors\n");
	return EExitUsage;
	}

int main(int argc, char** argv)
	{
	const char* file = NULL;
	TBool quiet = EFalse, resume = EFalse;
	int timeout = 60, c;
	while ((c = getopt(argc, argv, "qcO:T:")) != -1)
		switch (c)
			{
		case 'q': quiet = ETrue; break;
		case 'c': resume = ETrue; break;
		case 'O': file = optarg; break;
		case 'T': timeout = atoi(optarg); break;
		default: return Usage();
			}
	if (optind >= argc || timeout < 0 || timeout > 86400 || (file && argc - optind > 1))
		return Usage();
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return EExitOther;
	int rc = EExitOk;
	TRAPD(r, RunL(argc, argv, optind, file, quiet, resume, timeout, rc));
	delete cleanup;
	if (r != KErrNone)
		{
		fprintf(stderr, "wget: %s\n", NetError(r));
		return EExitNetwork;
		}
	return rc;
	}

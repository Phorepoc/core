// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// callsrv_test.cpp -- host test of what the telephony server is told about calls: the block "the calls" of ../cmmmockmesshandler.cpp, unmodified (cut out by
// run_callsrv.sh), with the simulated network, and once more as a real modem is driven (PHE_LTSY: the answers come later, list by list). The server's
// requests go in, its completions are written down.
#include "shim.h"
#include "../pheltsy_calls.h"
#include "../pheltsy_tones.h"

enum { KErrGeneral = -2, KErrNotSupported = -5, KErrServerBusy = -16, KErrGsmReleaseByUser = -4001, KErrGsmBusyUserRequest = -4002, KErrGsmCCUserBusy = -4017,
	KErrGsmCCUserAlertingNoAnswer = -4019, KErrEtelNoCarrier = -2003, KErrEtelCallNotActive = -2030 };
enum { EEtelCallDial = 1, EEtelCallAnswer, EEtelCallHangUp, EEtelLineNotifyIncomingCall, EMobileCallGetMobileCallInfo, EMobileCallNotifyMobileCallStatusChange, EMobileCallHold,
	EMobileCallResume, EMobileCallSwap, EMobileCallGoOneToOne, EMobileConferenceCallCreateConference, EMobileConferenceCallAddCall, EMobileConferenceCallSwap, EMobileConferenceCallHangUp,
	EMobilePhoneSendDTMFTones, EMobilePhoneSendDTMFTonesCancel, EMobilePhoneNotifyStopInDTMFString };
static const char* const KIpc[] = { "", "dial", "answer", "hangup", "incoming", "info", "status", "hold", "resume", "swap", "private", "create", "add", "confswap", "confend", "tones", "tonescancel", "tonesstop" };
struct TChar { TUint iC; operator TUint() const { return iC; } };

struct RMobilePhone
	{
	enum TMobileService { EVoiceService };
	enum TMobileTON { EUnknownNumber, EInternationalNumber };
	enum { EIsdnNumberPlan };
	struct TMobileAddress { TBuf<100> iTelNumber; int iTypeOfNumber, iNumberPlan; };
	};
struct RMobileCall
	{
	enum TMobileCallStatus { EStatusIdle, EStatusDialling, EStatusRinging, EStatusAnswering, EStatusConnecting, EStatusConnected, EStatusDisconnecting, EStatusHold };
	enum { KCallId = 1, KCallRemoteParty = 2, KCallDialledParty = 4 };
	enum { ERemoteIdentityAvailable, EMobileTerminated, EMobileOriginated };
	struct TMobileCallInfoV1
		{
		int iValid, iService, iStatus, iCallId, iEmergency;
		struct { int iRemoteIdStatus, iDirection; RMobilePhone::TMobileAddress iRemoteNumber; } iRemoteParty;
		RMobilePhone::TMobileAddress iDialledParty;
		};
	};
static const char KStatus[] = "IDRACUXH";		// Idle Dialling Ringing Answering Connecting Up X(disconnecting) Hold
struct TQuiet { static void Printf(const char*, ...) {} };		// (the block prints descriptors)
#define RDebug TQuiet
struct CMmDataPackage
	{
	TChar* iKey = 0;
	TDesC* iText = 0;
	void UnPackData(TChar** a) const { *a = iKey; }
	void UnPackData(TDesC** a) const { *a = iText; }
	void PackData(TBuf<256>* a) { iText = a; }
	};
struct CCallDataPackage : public CMmDataPackage
	{
	TInt iId = -1;
	int iStatus = -1;
	void SetCallIdAndMode(TInt aId, RMobilePhone::TMobileService) { iId = aId; }
	void GetCallIdAndMode(TInt& aId, RMobilePhone::TMobileService&) const { aId = iId; }
	void PackData(RMobileCall::TMobileCallStatus* a) { iStatus = *a; }
	void PackData(RMobileCall::TMobileCallInfoV1* a) { iStatus = a->iStatus; }
	};

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); if (++fails > 20) exit(1); } } while (0)

// a modem that answers later: the commands wait, each Turn runs one and gives a list
struct CPheAt
	{
	struct TCmd { TInt iKind; std::string iCmd; };
	std::vector<TCmd> iWait;
	TPheCallsSim iNet;
	TInt iCause = 0;
	TBool iRoute = 0, iDeaf = 0;
	std::string iKeys;
	TInt SendTone(TInt c) { iKeys += (char)c; return KErrNone; }
	TInt SendTones(const TDesC8& r) { iKeys += std::string(r.Ptr(), r.Length()) + "/"; ++iRuns; return KErrNone; }
	TInt iRuns = 0;
	TInt CallCommand(TInt aKind, const TDesC8& c) { iWait.push_back(TCmd{ aKind, std::string(c.Ptr(), c.Length()) }); return KErrNone; }
	TInt iOwn = -1;
	TInt Dial(const TDesC8& n, TInt aOwn) { iOwn = aOwn; iWait.push_back(TCmd{ TPheCalls::EDial, std::string(n.Ptr(), n.Length()) }); return KErrNone; }
	TInt TakeEndCause() { const TInt c = iCause; iCause = 0; return c; }
	void VoiceRoute(TBool a) { iRoute = a; }
	};

enum TFmEvent { EFmNone, EFmDial, EFmDialProgress, EFmHangUp, EFmAnswer, EFmCallRequest, EFmHoldWait, EFmTones, EFmComplete };

class CFakeModem : public MPheCallsObserver
	{
public:
	struct TQ { TFmEvent iEvent; TInt iTicks, iArg, iArg2; };
	std::vector<TQ> iQ;
	void Post(TFmEvent e, TInt t, TInt a = 0, TInt b = 0) { iQ.push_back(TQ{ e, t, a, b }); }
	std::string iLog;
	void Complete(TInt aIpc, TInt aErr = KErrNone) { char t[64]; snprintf(t, sizeof t, "%s=%d ", KIpc[aIpc], aErr); iLog += t; }
	void Complete(TInt aIpc, CCallDataPackage* p, TInt aErr = KErrNone)
		{
		char t[64];
		if (aIpc == EMobileCallNotifyMobileCallStatusChange)
			snprintf(t, sizeof t, aErr ? "%d%c(%d) " : "%d%c ", p->iId, KStatus[p->iStatus], aErr);
		else if (aIpc == EEtelLineNotifyIncomingCall || aIpc == EMobileCallGetMobileCallInfo)
			snprintf(t, sizeof t, "%s%d ", KIpc[aIpc], p->iId);
		else
			snprintf(t, sizeof t, "%s%d=%d ", KIpc[aIpc], p->iId, aErr);
		iLog += t;
		}
	void Complete(TInt aIpc, CMmDataPackage* p, TInt aErr = KErrNone)
		{
		Complete(aIpc, aErr);
		iLog += "[";
		for (TInt i = 0; i < p->iText->Length(); ++i) iLog += (char)(*p->iText)[i];
		iLog += "] ";
		}
#include "calls_block.inc"
	TPheCalls iCalls;
	TPheCallsSim iSimCalls;
	TServerCall iServer[TPheCalls::KMax + 1] = {};
	TInt iCallIpc = 0, iCallIpcId = 0, iCallIpcBefore = 0, iCallIpcLists = 0;
	TBool iCallSent = 0, iHoldWait = 0;
	TInt iHoldTurn = 0;
	TInt iSimCause = 0;
	TBuf<KTones> iTones;
	TInt iTonesAt = 0, iTonesTurn = 0;
	CPheAt* iAt = 0;

	void Tick()
		{
		for (size_t i = 0; i < iQ.size(); ++i)
			--iQ[i].iTicks;
		for (size_t i = 0; i < iQ.size();)
			{
			if (iQ[i].iTicks > 0) { ++i; continue; }
			const TQ q = iQ[i];
			iQ.erase(iQ.begin() + i);
			switch (q.iEvent)
				{
				case EFmDial: DoDial(q.iArg); break;
				case EFmDialProgress: DoDialProgress(q.iArg, q.iArg2); break;
				case EFmHangUp: DoHangUp(q.iArg, q.iArg2); break;
				case EFmAnswer: DoAnswer(q.iArg); break;
				case EFmCallRequest: DoCallRequest(); break;
				case EFmHoldWait: if (iHoldWait && q.iArg == iHoldTurn) HoldWaitOver(); break;
				case EFmTones: DoTones(q.iArg); break;
				case EFmComplete: Complete(q.iArg, q.iArg2); break;
				default: break;
				}
			i = 0;
			}
#ifdef PHE_LTSY
		if (iAt)
			Turn();
#endif
		}
	void Turn()
		{
		if (!iAt->iWait.empty())
			{
			const CPheAt::TCmd c = iAt->iWait.front();
			iAt->iWait.erase(iAt->iWait.begin());
			const TDesC8 d(c.iCmd.c_str(), (TInt)c.iCmd.size());
			TInt r;
			if (c.iKind == TPheCalls::EDial)
				r = iAt->iNet.Dial(d);
			else
				r = iAt->iDeaf || iAt->iNet.Command(d) ? KErrNone : KErrGeneral;
			PheCallCmdResult(c.iKind, r);
			}
		if (iAt->iRuns) { --iAt->iRuns; PheTonesSent(iAt->iDeaf ? KErrGeneral : KErrNone); }
		PheCallsBegin();
		iAt->iNet.List(iCalls);
		PheCallsListed();
		}
	std::string Run(int n = 30) { while (n--) Tick(); std::string s; s.swap(iLog); return s; }
	std::string Ask(TInt aIpc, TInt aId = -1, int aTicks = 30)
		{
		CCallDataPackage p;
		p.iId = aId;
		switch (aIpc)
			{
			case EEtelCallHangUp: StartHangUp(&p); break;
			case EEtelCallAnswer: StartAnswer(&p); break;
			default: { const TInt r = StartCallRequest(aIpc, aId < 0 ? NULL : &p); CHECK(r == KErrNone); break; }
			}
		return Run(aTicks);
		}
	void Ring(const char* n)
		{
		TBuf<40> t;
		for (const char* c = n; *c; ++c) t.Append(*c);
		if (iAt) iAt->iNet.Ring(TDesC8(n, (TInt)strlen(n))); else SimRing(t);
		}
	TInt Dial(const char* n)
		{
		TBuf<60> t;
		for (const char* c = n; *c; ++c) t.Append(*c);
		return StartDial(t);
		}
	TInt DialAs(const char* n, TInt aOwn)
		{
		TBuf<60> t;
		for (const char* c = n; *c; ++c) t.Append(*c);
		return StartDial(t, EFalse, aOwn);
		}
	std::string Keys(const char* n, int aTicks = 200)
		{
		TBuf<300> t;
		for (const char* c = n; *c; ++c) t.Append(*c);
		CMmDataPackage p;
		p.iText = &t;
		CHECK(StartTones(&p) == KErrNone);
		return Run(aTicks);
		}
	TInt Key(char c) { TChar k = { (TUint)c }; CMmDataPackage p; p.iKey = &k; return StartTone(&p); }
	void OtherEnds() { if (iAt) iAt->iNet.OtherSideEnds(iCalls.First(TPheCall::EActive)->iIndex); else SimOtherSideEnds(); }
	void WaitingEnds()
		{
		const TInt i = iCalls.First(TPheCall::EWaiting)->iIndex;
		if (iAt) iAt->iNet.OtherSideEnds(i); else { iSimCalls.OtherSideEnds(i); SimList(); }
		}
	void Answered() { if (iAt) iAt->iNet.AllAnswer(); }
	void Alerted() { if (iAt) { iAt->iNet.Alert(); Tick(); } }
	};
#define SAME(a, b) do { const std::string x(a); if (x != b) { printf("FAIL %d: \"%s\",\n     not \"%s\"\n", __LINE__, x.c_str(), b); fails++; } } while (0)

static void Test(CPheAt* aAt)
	{
	CFakeModem m;
	m.iAt = aAt;
	// out, answered, held, taken back, ended here
	CHECK(m.Dial("0401112233") == KErrNone);
	m.Tick();
	m.Alerted();
	m.Answered();
	SAME(m.Run(), "info1 1D 1C 1U dial1=0 ");
	if (aAt) CHECK(aAt->iRoute);
	SAME(m.Ask(EMobileCallHold, 1), "1H hold1=0 ");
	SAME(m.Ask(EMobileCallHold, 1), "hold1=-18 ");
	SAME(m.Ask(EMobileCallResume, 1), "1U resume1=0 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	if (aAt) CHECK(!aAt->iRoute);
	CHECK(m.Dial("01234567890123456789012345678901234567890") == KErrArgument);

	// in, refused; in, answered, a second one waits and is answered: the first is held; swap; joined; a third one in and into the conference; all ended
	m.Ring("111");
	SAME(m.Run(), "incoming1 1R ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4002) 1I(-4002) hangup1=0 ");
	m.Ring("111");
	SAME(m.Run(), "incoming1 1R ");
	SAME(m.Ask(EEtelCallAnswer, 1), "1A 1U answer1=0 ");
	m.Ring("222");
	SAME(m.Run(), "incoming2 2R ");
	SAME(m.Ask(EMobileCallSwap, 1), "swap1=-14 ");
	SAME(m.Ask(EMobileCallHold, 1, 5), "1H hold1=0 ");						// the phone's way to answer: hold first. The waiting call still waits
	CHECK(m.iCalls.Count(TPheCall::EWaiting) == 1 && m.iCalls.Count(TPheCall::EActive) == 1);
	SAME(m.Run(40), "1U ");													// no answer came: the call goes on
	SAME(m.Ask(EMobileCallHold, 1, 5), "1H hold1=0 ");
	SAME(m.Ask(EMobileCallResume, 1), "1U resume1=0 ");
	SAME(m.Ask(EMobileCallHold, 1, 5), "1H hold1=0 ");
	SAME(m.Ask(EEtelCallAnswer, 2), "2A 2U answer2=0 ");
	CHECK(m.iCalls.Count(TPheCall::EHeld) == 1 && m.iCalls.Count(TPheCall::EActive) == 1);
	SAME(m.Run(40), "");
	SAME(m.Ask(EMobileCallSwap, 1), "1U 2H swap1=0 ");
	SAME(m.Ask(EMobileConferenceCallCreateConference), "1U 2U create=0 ");			// the server counts two
	SAME(m.Ask(EMobileCallGoOneToOne, 2), "1H private2=0 ");
	SAME(m.Ask(EMobileConferenceCallCreateConference), "1U 2U create=0 ");
	SAME(m.Ask(EMobileConferenceCallSwap), "1H 2H confswap=0 ");
	SAME(m.Ask(EMobileConferenceCallSwap), "1U 2U confswap=0 ");
	m.Ring("333");
	SAME(m.Run(), "incoming3 3R ");
	SAME(m.Ask(EMobileConferenceCallSwap, -1, 5), "1H 2H confswap=0 ");		// the same with a conference
	SAME(m.Ask(EEtelCallAnswer, 3), "3A 3U answer3=0 ");
	SAME(m.Ask(EMobileConferenceCallAddCall, 3), "1U 2U 3U add=0 ");
	SAME(m.Ask(EMobileConferenceCallHangUp), "1X(-4001) 1I(-4001) 2X(-4001) 2I(-4001) 3X(-4001) 3I(-4001) confend=0 ");
	CHECK(m.iCalls.Count() == 0);

	// keys in a call: one by one, a string with a pause and a stop, given up, and without a call
	m.Ring("111");
	m.Run();
	CHECK(m.Key('5') == KErrEtelCallNotActive);
	m.Ask(EEtelCallAnswer, 1);
	CHECK(m.Key('5') == KErrNone && m.Key('#') == KErrNone && m.Key('x') == KErrArgument && m.Key('d') == KErrNone);
	if (aAt) { SAME(aAt->iKeys, "5#D"); aAt->iKeys.clear(); }
	SAME(m.Keys("1234", 8), "");
	SAME(m.Run(5), "tones=0 ");
	SAME(m.Keys("12p34w56-7"), "tonesstop=0 [56-7] ");
	CHECK(m.ContinueTones() == KErrNone);
	SAME(m.Run(), "tones=0 ");
	SAME(m.Keys("12p34", 20), "");							// (in the pause)
	m.CancelTones();
	SAME(m.Run(100), "tonescancel=0 ");
	SAME(m.Keys("123456789012345678"), "tones=0 ");
	if (aAt) { SAME(aAt->iKeys, "1234/12/34/567/12/1234567890123456/78/"); aAt->iKeys.clear(); }
	SAME(m.Keys(""), "tones=0 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	SAME(m.Keys("1"), "tones=-2030 ");

	// a second one out beside the first; the held one ended, then the other side ends the last
	CHECK(m.Dial("1") == KErrNone);
	m.Tick(); m.Alerted(); m.Answered();
	SAME(m.Run(), "info1 1D 1C 1U dial1=0 ");
	CHECK(m.Dial("2") == KErrNone);
	m.Tick(); m.Alerted(); m.Answered();
	SAME(m.Run(), "info2 2D 1H 2C 2U dial2=0 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	m.OtherEnds();
	SAME(m.Run(), "2X(-4001) 2I(-4001) ");

	// the waiting caller gives up between the hold and the answer; answered without a hold before it
	m.Ring("111");
	m.Run();
	m.Ask(EEtelCallAnswer, 1);
	m.Ring("222");
	SAME(m.Run(), "incoming2 2R ");
	SAME(m.Ask(EMobileCallHold, 1, 5), "1H hold1=0 ");
	m.WaitingEnds();
	SAME(m.Run(), "2X(-4001) 2I(-4001) 1U ");
	m.Ring("333");
	SAME(m.Run(), "incoming2 2R ");
	SAME(m.Ask(EEtelCallAnswer, 2), "2A 1H 2U answer2=0 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	SAME(m.Ask(EEtelCallHangUp, 2), "2X(-4001) 2I(-4001) hangup2=0 ");

	// requests about nothing
	SAME(m.Ask(EMobileCallSwap, 1), "swap1=-18 ");
	SAME(m.Ask(EMobileConferenceCallHangUp), "confend=-18 ");
	SAME(m.Ask(EMobileConferenceCallCreateConference), "create=-18 ");
	SAME(m.Ask(EEtelCallAnswer, 1), "answer1=-18 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	CHECK(m.iQ.empty() && !m.iCallIpc);

	TBuf8<48> c;
	TPheTones::Command(_L8("1"), c);
	CHECK(TPheTones::Add(c, '2') && c == _L8("AT+VTS=\"12\""));
	for (TInt i = 2; i < TPheTones::KRun; ++i)
		CHECK(TPheTones::Add(c, '3'));
	CHECK(!TPheTones::Add(c, '4') && c.Length() == 8 + TPheTones::KRun + 1);
	}

int main()
	{
	Test(NULL);
#ifdef PHE_LTSY
	{
	CPheAt at;						// "send my caller ID" goes with the dial command, and only with its own call
	CFakeModem m;
	m.iAt = &at;
	CHECK(m.DialAs("0401112233", TPheCalls::EHide) == KErrNone);
	m.Run(3);
	CHECK(at.iOwn == TPheCalls::EHide);
	m.Ask(EEtelCallHangUp, -1);
	m.Run();
	CHECK(m.DialAs("0401112233", TPheCalls::EShow) == KErrNone);
	m.Run(3);
	CHECK(at.iOwn == TPheCalls::EShow);
	m.Ask(EEtelCallHangUp, -1);
	m.Run();
	CHECK(m.Dial("0401112233") == KErrNone);
	m.Run(3);
	CHECK(at.iOwn == TPheCalls::EByNetwork);
	}
#endif
	{
	CFakeModem m;					// the two numbers that never answer, and a call given up while it rings there
	CHECK(m.Dial("0400000017") == KErrNone);
	SAME(m.Run(), "info1 1D 1C 1X(-4017) 1I(-4017) dial1=-4017 ");
	CHECK(m.Dial("0400000018") == KErrNone);
	SAME(m.Run(), "info1 1D 1C 1X(-4019) 1I(-4019) dial1=-4019 ");
	CHECK(m.Dial("5") == KErrNone);
	SAME(m.Run(10), "info1 1D 1C ");
	SAME(m.Ask(EEtelCallHangUp, -1), "1X(-4001) 1I(-4001) hangup1=0 ");
	SAME(m.Ask(EEtelCallHangUp, -1), "hangup-1=0 ");
	CHECK(m.Dial("5") == KErrNone);
	SAME(m.Run(2), "info1 1D ");
	SAME(m.Ask(EEtelCallHangUp, -1), "1X(-4001) 1I(-4001) hangup1=0 ");
	}
#ifdef PHE_LTSY
	CPheAt at;
	Test(&at);
	{
	CPheAt b;						// a modem that says OK and does nothing: the requests end with an error, the states stay true
	CFakeModem m;
	m.iAt = &b;
	m.Ring("1");
	SAME(m.Run(), "incoming1 1R ");
	SAME(m.Ask(EEtelCallAnswer, 1), "1A 1U answer1=0 ");
	b.iDeaf = ETrue;
	SAME(m.Ask(EMobileCallHold, 1), "hold1=-2 ");
	SAME(m.Ask(EEtelCallHangUp, 1), "hangup1=-2 ");
	b.iDeaf = EFalse;
	SAME(m.Ask(EEtelCallHangUp, 1), "1X(-4001) 1I(-4001) hangup1=0 ");
	b.iCause = KErrGsmCCUserBusy;
	CHECK(m.Dial("7") == KErrNone);
	m.Tick();
	b.iNet.Reset();					// refused by the network before it was answered
	SAME(m.Run(), "info1 1D 1X(-4017) 1I(-4017) dial1=-4017 ");
	}
#endif
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}

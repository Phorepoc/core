/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-1.0 */

// pheltsy_at.h -- OURS (2026-10-17, modem rungs M2/M3, 14-15): the AT engine
// of "pheltsy", the AT-based licensee TSY that grows out of the fake modem (classic MMessageRouter contract kept).
// Compiled only with PHELTSY=1 (-DPHE_LTSY on
// licenseetsy); the default build is the plain fake modem.
//
// CPheAt owns the modem's channels: RBusDevComm unit 3 (the modem UART's PDD: opening it powers the EG25-G and holds the power,
// STATUS and the call audio route) and the AT channel = the USB serial port of the EG25-G's interface 2 (a Comm unit, TryOpenAt);
// it runs a polled AT loop on the fake modem's 100 ms ticker:
//   init (after "RDY"): Zephyr's EG2x-G init (ATE0, AT+CMEE=1, AT+CREG/CGREG/CEREG=2, AT+CGSN) + the call/SMS set
//   every 5 s: AT+CPIN?, AT+CREG?, AT+COPS=3,2 + AT+COPS? (MCC/MNC), AT+COPS=3,0 + AT+COPS? (long name), AT+CSQ,
//              AT+QSPN (the SIM's service provider name), AT+CIMI (until the IMSI is known)
//   one-shot, ahead of the poll: AT+CPIN="<pin>" / AT+CPIN="<puk>","<new pin>" (EnterCode, from VerifySecurityCode),
//              AT+QPINC? (ReadTries, from GetSecurityCodeInfo: the tries left; reading them uses none)
// Results land in TPheNet / TPheSim; the observer (CFakeModem) turns changes into the CTSY completions.
// On destruction (TSY shutdown) AT+QPOWD=1 is sent and "POWERED DOWN" awaited (bounded) before the port closes; the
// kernel then cuts VBAT once STATUS drops (or forces it: a64uart.cpp A64ModemRelease).
#ifndef PHELTSY_AT_H
#define PHELTSY_AT_H

#include <e32base.h>
#include <e32debug.h>
#include <d32comm.h>
#include <etelmm.h>
#include "pheltsy_data.h"
#include "../../../src/phorepoc/inc/ph_radio_access.h"

struct TPheNet
	{
	RMobilePhone::TMobilePhoneRegistrationStatus iReg;
	RMobilePhone::TMobilePhoneNetworkMode iMode;
	RMobilePhone::TMobilePhoneNetworkAccess iAccess;
	TBuf<4> iMcc;
	TBuf<4> iMnc;
	TBuf<32> iName;
	TBuf<32> iSpn;							// AT+QSPN <spn> (e.g. "giffgaff" on O2-UK)
	TInt iAct;								// radio access technology, <AcT> of 27.007 or a KPheAccess... value (ph_radio_access.h)
	TInt iLac, iCellId;
	TInt iBars;								// 0..7 (the Avkon signal pane's scale, as the fake modem)
	TInt iRssiDbm;							// 0 = unknown
	};

// network time (NITZ) as the modem reports it: AT+QLTS=1 (the last NITZ the network sent, in UTC) and the +CTZE URC of
// AT+CTZR=2 (each time-zone report of the network: zone, DST, UTC time) -- Quectel EG25 AT manual, 3GPP TS 27.007 8.41
struct TPheNitz
	{
	TInt iYear, iMonth, iDay, iHour, iMinute, iSecond;	// UTC; iMonth 1..12
	TInt iZoneQuarters;						// local zone in +/- 15 minute steps from UTC (DST included, as 27.007 reports it)
	TInt iDst;								// DST adjustment in hours (0..2)
	};

_LIT8(KPheHidden, "AT+CPIN=..");		// never log a PIN

enum TPheSim { EPheSimUnknown, EPheSimAbsent, EPheSimPin, EPheSimPuk, EPheSimReady, EPheSimBlocked };

class MPheAtObserver
	{
public:
	virtual void PheRegChanged() = 0;		// iReg changed
	virtual void PheNetChanged() = 0;		// operator / mode / signal / SPN changed
	virtual void PheSimChanged() = 0;		// Sim() changed
	virtual void PheCodeResult(TInt aErr) = 0;	// the EnterCode command finished
	virtual void PheTriesRead() = 0;		// the ReadTries command finished: Tries()
	// M4 calls: the first voice call of AT+CLCC (27.007 <stat>: 0 active, 1 held, 2 dialing, 3 alerting, 4 incoming,
	// 5 waiting; -1 = no call any more), and the final result of ATD / ATA / AT+CHUP (kind = ECmdDial/Answer/HangUp)
	virtual void PheCall(TInt aStat, TBool aMt, const TDesC8& aNumber) = 0;
	virtual void PheCallCmdResult(TInt aKind, TInt aErr) = 0;
	// M4 SMS (PDU mode): AT+CMGS finished (TP-MR), a stored MT SMS read back (+CMTI -> AT+CMGR; TPDU without the SMSC)
	virtual void PheSmsSent(TInt aErr, TInt aRef) = 0;
	virtual void PheSmsReceived(const TDesC8& aTpdu, const TDesC& aSmsc) = 0;
	virtual void PheNitz() = 0;				// Nitz() is new: the network's time (first read, or a +CTZE report)
	};

class CPheAt : public CActive
	{
public:
	static CPheAt* NewL(MPheAtObserver& aObs)
		{
		CPheAt* self = new (ELeave) CPheAt(aObs);
		CleanupStack::PushL(self);
		self->ConstructL();
		CleanupStack::Pop(self);
		return self;
		}
	~CPheAt()
		{
		Cancel();
		if (iOpen)
			{
			PowerDown();
			iPort.Close();
			}
		if (iPowerOpen)
			iPower.Close();					// the kernel finishes: STATUS high -> VBAT off (forced after 30 s)
		}
	const TPheNet& Net() const { return iNet; }
	const TPheNitz& Nitz() const { return iNitz; }
	TPheSim Sim() const { return iSim; }
	const TDesC8& Imsi() const { return iImsi; }
	const TDesC8& Imei() const { return iImei; }
	TBool Ready() const { return iReady; }

	enum TCmdKind { ECmdPoll, ECmdCode, ECmdDial, ECmdAnswer, ECmdHangUp, ECmdClcc, ECmdCmgs, ECmdCmgr, ECmdCmgd, ECmdDiag, ECmdCeer, ECmdData, ECmdTries };

	// PIN1 (aPuk empty) or PUK1 + new PIN: queued ahead of the poll; the result comes back through PheCodeResult
	TInt EnterCode(const TDesC& aCode, const TDesC& aPuk)
		{
		if (!iOpen || aCode.Length() > 8 || aPuk.Length() > 8)
			return KErrNotReady;
		TBuf8<48> c(_L8("AT+CPIN=\""));
		if (aPuk.Length())
			{
			c.Append(aPuk);
			c.Append(_L8("\",\""));
			}
		c.Append(aCode);
		c.Append('"');
		return Queue(ECmdCode, c);
		}
	// the tries left before a code is blocked: queued ahead of the poll; the answer comes back through PheTriesRead
	enum TTries { ETriesPin1, ETriesPuk1, ETriesPin2, ETriesPuk2, ETriesCount };
	TInt ReadTries()
		{
		if (!iOpen)
			return KErrNotReady;
		return Queue(ECmdTries, _L8("AT+QPINC?"));
		}
	TInt Tries(TInt aCode) const { return iTries[aCode]; }	// -1 = the modem did not say
	// M4 calls: ATD<number>; / ATA / AT+CHUP; progress comes from AT+CLCC polling (1 s while a call exists) + RING/NO CARRIER
	TInt Dial(const TDesC& aNumber)
		{
		if (!iReady || aNumber.Length() == 0 || aNumber.Length() > 40)
			return KErrNotReady;
		TBuf8<48> c(_L8("ATD"));
		for (TInt i = 0; i < aNumber.Length(); ++i)		// dialable characters only
			{
			const TChar ch = aNumber[i];
			if (ch.IsDigit() || ch == '+' || ch == '*' || ch == '#')
				c.Append((TUint8)ch);
			}
		c.Append(';');
		iInCall = ETrue;
		iEndCause = KErrNone;
		RDebug::Printf("[pheltsy] dial %S", &c);
		return Queue(ECmdDial, c);
		}
	TInt Answer()	{ return Queue(ECmdAnswer, _L8("ATA")); }
	TInt HangUp()	{ return Queue(ECmdHangUp, _L8("AT+CHUP")); }
	// what the modem said when the call ended ("BUSY", "NO ANSWER"); KErrNone = nothing. Reading it clears it.
	TInt TakeEndCause()	{ const TInt cause = iEndCause; iEndCause = KErrNone; return cause; }
	// M4 SMS: AT+CMGS=<TPDU length>, "> " prompt, "00" (the SIM's SMSC) + the TPDU in hex + Ctrl-Z
	TInt SendSms(const TDesC8& aTpdu)
		{
		if (!iReady || aTpdu.Length() == 0 || aTpdu.Length() > 176 || iSmsHex.Length())
			return KErrNotReady;
		iSmsHex.Copy(_L8("00"));
		for (TInt i = 0; i < aTpdu.Length(); ++i)
			{
			TUint8 b = aTpdu[i];
#ifdef PHE_LTSY_SMS
			if (i == 0 && (b & 3) == 1)
				b |= 0x20;							// TP-SRR (23.040 9.2.3.5): ask the network for a delivery report; it comes back as "+CDS"
#endif
			iSmsHex.AppendNumFixedWidthUC(b, EHex, 2);
			}
		RDebug::Printf("[pheltsy] SMS send: %d byte TPDU", aTpdu.Length());
		TBuf8<48> c(_L8("AT+CMGS="));
		c.AppendNum(aTpdu.Length());
		return Queue(ECmdCmgs, c);
		}
	const TDesC& Smsc() const { return iSmsc; }
	TBool SmscKnown() const { return iSmsc.Length() > 0 || iDiag >= KDiag; }	// AT+CSCA? is the first diagnostic: answered or given up
	TBool AudioReady() const { return iAudioReady; }
	// M5: the call audio route (the board's sound driver routes the modem's PCM to the earpiece and microphone)
	void VoiceRoute(TBool aOn)
		{
		if (!iPowerOpen)
			return;
		// the route switch is the power unit's DTR (the board's UART PDD owns it), not the USB AT port's
		if (aOn) iPower.SetSignals(KSignalDTR, 0); else iPower.SetSignals(0, KSignalDTR);
		RDebug::Printf("[pheltsy] voice route %s", aOn ? "on" : "off");
		}

	// the board's power-path trace (its modem unit samples the PMIC for a few seconds when RTS is raised; harmless elsewhere)
	void TraceBurst()
		{
		if (iPowerOpen)
			iPower.SetSignals(KSignalRTS, 0);
		}

	// driven by the fake modem's 100 ms ticker
	void Tick()
		{
		if (!iOpen)
			{
			if (iPowerOpen)
				TryOpenAt();					// the modem enumerates on USB ~15-20 s after it is powered
			return;
			}
		++iTicks;
		if (iCmdActive)
			{
			const TInt limit = iKind == ECmdCmgs ? 600 : (iKind == ECmdDial || iCmd == _L8("AT+CFUN=1")) ? 300 : 50;	// CMGS 60 s, ATD / CFUN 30 s, else 5 s
			if (iTicks - iCmdStart > limit)
				{
				RDebug::Printf("[pheltsy] timeout: %S", iKind == ECmdCode ? &KPheHidden() : &iCmd);
				CommandDone(EFalse);
				}
			return;
			}
		if (!iReady)
			{
			if (iTicks > 600 && !iRdy)			// 60 s without RDY: probe anyway (modem already up)
				iRdy = ETrue;
			if (iRdy)
				SendNext();
			return;
			}
		if (iQn || iTicks >= iNextPoll || (iInCall && iTicks - iLastClcc >= 10))
			SendNext();
		}

private:
	#ifdef PHE_LTSY_SMS
	enum { KInitSms = 1 };					// + AT+CPMS (every message store = the modem's ME store)
#else
	enum { KInitSms = 0 };
#endif
	enum { KDiag = 6 };	// (AT+QMBNCFG List/AutoSel are not sent: the phone reset right at that command on two boots in a row)
	enum { KInit = 15 + KInitSms, KInitSimFirst = 10, KPoll = 14, KPollQlts = 9, KQ = 6, KPheUnitPower = 3, KPheUnitAt = 10 };
	TInt Queue(TCmdKind aKind, const TDesC8& aCmd)
		{
		if (!iOpen || iQn >= KQ)
			return KErrServerBusy;
		iQ[iQn].iKind = aKind;
		iQ[iQn].iCmd.Copy(aCmd.Left(48));
		++iQn;
		return KErrNone;
		}
	CPheAt(MPheAtObserver& aObs) : CActive(EPriorityStandard), iObs(aObs) {}
	void ConstructL()
		{
		iTries[ETriesPin1] = iTries[ETriesPuk1] = iTries[ETriesPin2] = iTries[ETriesPuk2] = -1;
		iNet.iReg = RMobilePhone::ERegistrationUnknown;
		iNet.iMode = RMobilePhone::ENetworkModeUnknown;
		iNet.iAccess = RMobilePhone::ENetworkAccessUnknown;
		iNet.iAct = KPheAccessUnknown;
		CActiveScheduler::Add(this);
		TInt r = User::LoadLogicalDevice(_L("ECOMM"));
		// unit 3 = the modem UART's PDD: opening it powers the EG25-G (and holds the power, the STATUS line and the call
		// audio route switch); the AT channel itself is the USB serial port (TryOpenAt), once the modem has enumerated
		r = iPower.Open(KPheUnitPower);
		RDebug::Printf("[pheltsy] RBusDevComm::Open(%d) (modem power) -> %d", KPheUnitPower, r);
		if (r != KErrNone)
			User::Leave(r);						// no MODEM=1 kernel (or the unit is in use): no engine, the scripted values stay
		iPowerOpen = ETrue;
		}
	// The AT channel: Comm.USB unit 8 + the EG25-G's USB interface 2 (u3g port 2; interfaces 0/1 are DIAG/NMEA, 3 the modem
	// port). The unit exists once the USB host has attached the device; until then Open fails, so it is
	// retried once a second.
	void TryOpenAt()
		{
		if (++iOpenTicks % 10 != 1)
			return;
		const TInt r = iPort.Open(KPheUnitAt);
		if (r != KErrNone)
			{
			if (iOpenTicks == 1 || iOpenTicks % 300 == 1)		// first try, then every 30 s
				RDebug::Printf("[pheltsy] AT port unit %d not there yet (%d)", KPheUnitAt, r);
			return;
			}
		RDebug::Printf("[pheltsy] AT port: RBusDevComm::Open(%d) (USB serial) -> 0 after %d s", KPheUnitAt, iOpenTicks / 10);
		iOpen = ETrue;
		TCommConfig cfg;
		iPort.Config(cfg);
		cfg().iRate = EBps115200;
		cfg().iDataBits = EData8;
		cfg().iStopBits = EStop1;
		cfg().iParity = EParityNone;
		cfg().iHandshake = 0;
		cfg().iTerminatorCount = 0;
		iPort.SetConfig(cfg);
		iRdy = ETrue;							// no "RDY" URC on the USB port: the modem is up once the device enumerated
		Read();
		}
	void Read()
		{
		iRx.Zero();
		iPort.ReadOneOrMore(iStatus, iRx);
		SetActive();
		}
	void DoCancel() { if (iOpen) iPort.ReadCancel(); }
	void RunL()
		{
		if (iStatus.Int() == KErrNone)
			{
			for (TInt i = 0; i < iRx.Length(); ++i)
				{
				const TUint8 c = iRx[i];
				if (c == '\r' || c == '\n')
					{
					if (iLine.Length())
						Line(iLine);
					iLine.Zero();
					}
				else if (iLine.Length() < iLine.MaxLength())
					iLine.Append(c);
				}
			if (iCmdActive && iKind == ECmdCmgs && !iPduSent && iLine.Length() && iLine[0] == '>')
				{
				iPduSent = ETrue;
				iLine.Zero();
				iSmsHex.Append(0x1A);				// Ctrl-Z ends the PDU
				TRequestStatus ws;
				iPort.Write(ws, iSmsHex);
				User::WaitForRequest(ws);
				RDebug::Printf("[pheltsy] CMGS: PDU written (%d hex chars) -> %d", iSmsHex.Length() - 1, ws.Int());
				}
			}
		else
			{
			User::After(10000);				// a line error (break while unpowered): don't spin
			if (iStatus.Int() != KErrCancel && ++iRxErrors >= 50)
				{
				RDebug::Printf("[pheltsy] AT port: %d read errors in a row (last %d): the modem left USB", iRxErrors, iStatus.Int());
				PortReset();
				return;
				}
			}
		if (iStatus.Int() == KErrNone)
			iRxErrors = 0;
		Read();
		}

	// AT+QPOWD=1 with a bounded synchronous wait for "POWERED DOWN" (3 tries x 5 s); the AO is already cancelled
	void PowerDown()
		{
		if (!iRdy)
			return;							// never answered: the kernel's PWRKEY off-pulse handles it
		_LIT8(KQpowd, "AT+QPOWD=1\r");
		TBuf8<256> acc;
		for (TInt attempt = 0; attempt < 3; ++attempt)
			{
			TRequestStatus ws;
			iPort.Write(ws, KQpowd);
			User::WaitForRequest(ws);
			acc.Zero();
			for (TInt n = 0; n < 25; ++n)		// 25 x 200 ms
				{
				TBuf8<64> buf;
				TRequestStatus rs, ts;
				RTimer t;
				if (t.CreateLocal() != KErrNone)
					break;
				iPort.ReadOneOrMore(rs, buf);
				t.After(ts, 200000);
				User::WaitForRequest(rs, ts);
				if (rs == KRequestPending) { iPort.ReadCancel(); User::WaitForRequest(rs); }
				else { t.Cancel(); User::WaitForRequest(ts); }
				t.Close();
				if (acc.Length() + buf.Length() > acc.MaxLength())
					acc.Delete(0, acc.Length() + buf.Length() - acc.MaxLength());
				acc.Append(buf);
				if (acc.Find(_L8("POWERED DOWN")) >= 0)
					{
					RDebug::Printf("[pheltsy] AT+QPOWD=1: POWERED DOWN (try %d)", attempt + 1);
					return;
					}
				if (acc.Find(_L8("ERROR")) >= 0)
					break;
				}
			RDebug::Printf("[pheltsy] AT+QPOWD=1 try %d: no POWERED DOWN", attempt + 1);
			}
		}

	void Send(const TDesC8& aCmd)
		{
		iCmd.Copy(aCmd.Left(iCmd.MaxLength()));
		TBuf8<64> out(aCmd.Left(63));
		out.Append('\r');
		TRequestStatus ws;
		iPort.Write(ws, out);
		User::WaitForRequest(ws);			// 115200 baud, < 64 bytes: ~6 ms
		iCmdActive = ETrue;
		iCmdStart = iTicks;
		}
	void SendNext()
		{
		iKind = ECmdPoll;
		if (!iReady)
			{
			// Registration + identity = Zephyr's EG2x-G init script (cellular_quectel_eg2x_g.c, Apache-2.0: ATE0, AT+CMEE=1,
			// AT+CREG/CGREG/CEREG, AT+CGSN), with <n>=2 instead of Zephyr's 1 so the URCs carry LAC/TAC + cell id
			// (3GPP TS 27.007 7.2 / 10.1.20 / 10.1.22); Zephyr's AT+CFUN=4 is left out (RF stays on, its power-on default).
			// Calls + SMS from the specs: +CLIP=1 caller id (27.007 7.6), +CRC=1 "+CRING: VOICE" (27.007 6.11), PDU mode
			// +CMGF=0 (27.005 3.2.3), new SMS stored + "+CMTI" (+CNMI=2,1,0,1,0, 27.005 3.4.1), the SMSC +CSCA? (27.005 3.3.1).
			// Packet service: left as the modem has it (it attaches by itself, as on any phone; an LTE registration IS an attach).
			// The engine never opens a data connection. Read-only diagnostics for a modem that does not register (the answers
			// are logged by the line echo): AT+CFUN? (1 = full function), the network mode, AT+CGATT? (attach state). A modem that
			// answers +CFUN: 4 (RF off, "airplane mode": it searches for nothing) is put to full function: AT+CFUN=1.
			// Messages: without PHE_LTSY_SMS the engine neither enables new-message indications (CNMI mode 0: none) nor reads
			// or deletes anything (see Line(): SMS lines are dropped unread); a board that wants SMS defines PHE_LTSY_SMS.
			static const char* const KInitCmds[KInit] = { "ATE0", "AT+CMEE=1", "AT+CFUN?", "AT+CFUN=1", "AT+QCFG=\"nwscanmode\"", "AT+CGATT?",
														  "AT+CREG=2", "AT+CGREG=2", "AT+CEREG=2", "AT+CGSN", "AT+CLIP=1", "AT+CRC=1", "AT+CMGF=0",
														  "AT+CTZR=2",	// network time-zone reports: +CTZE (27.007 8.41; EG25 extended form with the UTC time)
#ifdef PHE_LTSY_SMS
														  // 27.005 3.2.2 / 3.4.1 (EG25 AT manual): read / write / receive store = "ME" (one store for the
														  // +CMTI index and the AT+CMGR / AT+CMGD that follows), then CNMI <mode>2 <mt>1 stored + "+CMTI:
														  // <mem>,<index>", <bm>0, <ds>1 status reports as "+CDS: <length>" + PDU, <bfr>0
														  "AT+CPMS=\"ME\",\"ME\",\"ME\"", "AT+CNMI=2,1,0,1,0" };
#else
														  "AT+CNMI=0,0,0,0,0" };
#endif
			Send(TPtrC8((const TUint8*)KInitCmds[iStep]));
			return;
			}
		if (iQn)								// queued one-shots (code, call control, SMS) go first
			{
			iKind = iQ[0].iKind;
			TBuf8<48> c(iQ[0].iCmd);
			for (TInt i = 1; i < iQn; ++i)
				iQ[i - 1] = iQ[i];
			--iQn;
			if (iKind == ECmdCmgs)
				iPduSent = EFalse;
			if (iKind == ECmdCmgr)
				iPdu.Zero();
			Send(c);
			return;
			}
		if (iInCall && iTicks - iLastClcc >= 10)	// a call exists: AT+CLCC every second
			{
			iKind = ECmdClcc;
			iLastClcc = iTicks;
			iClccStat = -1;
			Send(_L8("AT+CLCC"));
			return;
			}
		// read-only radio diagnostics, once after the init (the answers are logged by the line echo): the IMS / VoLTE state, the
		// MBN profiles (the carrier configuration the modem selected), the voice domain, the network and the serving cell. The last
		// two are repeated, with AT+CEER (why the last call or registration failed), when the CS registration is denied.
		if (iReady && iDiag < KDiag)
			{
			static const char* const KDiagCmds[KDiag] = { "AT+CSCA?", "AT+QCFG=\"ims\"", "AT+QCFG=\"volte_disable\"", "AT+CVMOD?", "AT+QNWINFO", "AT+QENG=\"servingcell\"" };
			iKind = ECmdDiag;
			Send(TPtrC8((const TUint8*)KDiagCmds[iDiag]));
			return;
			}
		if (iReady && iSim == EPheSimReady && iImsi.Length() >= 5 && iData < KDataDone && DataStep())
			return;
		if (iWantCeer)
			{
			iWantCeer = EFalse;
			iKind = ECmdCeer;
			Send(_L8("AT+CEER"));
			return;
			}
		static const char* const KPollCmds[KPoll] = { "AT+CPIN?", "AT+CREG?", "AT+CGREG?", "AT+CEREG?", "AT+COPS=3,2", "AT+COPS?", "AT+COPS=3,0",
													  "AT+COPS?", "AT+CSQ", "AT+QLTS=1", "AT+QSPN", "AT+CIMI", "AT+QCCID", "AT+QDAI?" };
		// no usable SIM: skip AT+QSPN (it answers a bare ERROR), AT+CIMI and AT+QCCID; IMSI / ICCID known: skip theirs
		// the audio subsystem: AT+QDAI? errors until ~15-18 s after RDY (boot 983); polled until it answers, then never again
		// AT+QLTS=1 (the network time last sent, UTC): until one is read, and only while registered
		const TBool regd = iNet.iReg == RMobilePhone::ERegisteredOnHomeNetwork || iNet.iReg == RMobilePhone::ERegisteredRoaming;
		if ((iStep == KPollQlts && (iNitzSeen || !regd)) || (iStep == KPoll - 4 && iSim != EPheSimReady) || (iStep == KPoll - 3 && (iImsi.Length() || iSim != EPheSimReady)) ||
			(iStep == KPoll - 2 && (iIccid.Length() || iSim != EPheSimReady)) ||
			(iStep == KPoll - 1 && iAudioReady))
			{
			CommandDone(ETrue);
			return;
			}
		Send(TPtrC8((const TUint8*)KPollCmds[iStep]));
		}
	void CommandDone(TBool aOk)
		{
		iCmdActive = EFalse;
		const TCmdKind kind = iKind;
		iKind = ECmdPoll;
		switch (kind)
			{
			case ECmdCode:
				RDebug::Printf("[pheltsy] AT+CPIN=.. -> %s", aOk ? "OK" : "rejected");
				iObs.PheCodeResult(aOk ? KErrNone : KErrAccessDenied);
				iNextPoll = iTicks;					// re-read +CPIN? at once
				return;
			case ECmdDial:
			case ECmdAnswer:
			case ECmdHangUp:
				RDebug::Printf("[pheltsy] %S -> %s", &iCmd, aOk ? "OK" : "failed");
				iObs.PheCallCmdResult(kind, aOk ? KErrNone : KErrGeneral);
				iInCall = ETrue;					// let AT+CLCC say what is left
				iLastClcc = iTicks - 10;
				return;
			case ECmdClcc:
				if (aOk)
					{
					iObs.PheCall(iClccStat, iClccMt, iClccNumber);
					if (iClccStat < 0)
						iInCall = EFalse;
					}
				return;
			case ECmdCmgs:
				RDebug::Printf("[pheltsy] CMGS -> %s, ref %d", aOk ? "OK" : "failed", iMr);
				iSmsHex.Zero();
				iObs.PheSmsSent(aOk ? KErrNone : KErrGeneral, iMr);
				return;
			case ECmdCmgr:
				{
				TBuf8<180> tpdu;
				TBuf<24> smsc;
				if (aOk && DecodePdu(iPdu, tpdu, smsc))
					{
					RDebug::Printf("[pheltsy] SMS %d read (%d byte TPDU, first octet 0x%02x)", iCmgrIndex, tpdu.Length(), (TInt)tpdu[0]);
					iObs.PheSmsReceived(tpdu, smsc);
					}
				TBuf8<24> del(_L8("AT+CMGD="));
				del.AppendNum(iCmgrIndex);
				Queue(ECmdCmgd, del);				// the SIM/ME store is small: delete once handed over
				return;
				}
			case ECmdCmgd:
				return;
			case ECmdTries:
				if (!aOk)
					iTries[ETriesPin1] = iTries[ETriesPuk1] = iTries[ETriesPin2] = iTries[ETriesPuk2] = -1;
				iObs.PheTriesRead();
				return;
			case ECmdDiag:
				++iDiag;							// whatever the answer (a command this firmware lacks answers ERROR): next one
				return;
			case ECmdCeer:
				return;
			case ECmdData:
				++iData;
				return;
			default:
				break;
			}
		if (!iReady && !aOk && iStep >= KInitSimFirst)
			{
			// +CLIP/+CRC/+CMGF/+CNMI/+CSCA answer ERROR while no SIM is usable (empty slot, PIN not yet entered): remember it
			// and run them again once the SIM is ready, or the call/SMS settings would stay at the modem's defaults
			iInitFailed = ETrue;
			RDebug::Printf("[pheltsy] init %S failed (repeated when the SIM is ready)", &iCmd);
			}
		if (iReady && iInitRetry)
			{
			iInitRetry = EFalse;
			iReady = EFalse;
			iStep = KInitSimFirst;
			RDebug::Printf("[pheltsy] SIM ready: repeating the SIM-dependent init");
			return;
			}
		++iStep;
		if (!iReady && iStep >= KInit)
			{
			iReady = ETrue;
			iStep = 0;
			{
			const TPtrC8 tail(iImei.Right(4));					// the IMEI identifies the device: only its last four digits reach a log
			RDebug::Printf("[pheltsy] modem ready (init done), IMEI ...%S", &tail);
			}
			}
		else if (iReady && iStep >= KPoll)
			{
			iStep = 0;
			iNextPoll = iTicks + 50;			// next round in 5 s
			if (iNetDirty)
				{
				iNetDirty = EFalse;
				RDebug::Print(_L("[pheltsy] net: reg %d mode %d '%S' spn '%S' %S-%S bars %d (%d dBm)"), (TInt)iNet.iReg,
					(TInt)iNet.iMode, &iNet.iName, &iNet.iSpn, &iNet.iMcc, &iNet.iMnc, iNet.iBars, iNet.iRssiDbm);
				iObs.PheNetChanged();
				}
			}
		}
	// Mobile data (2026-11-21). The data path is the modem's USB Ethernet function (CDC ECM, AT+QCFG="usbnet",1: the modem
	// dials context 1 by itself when it starts) behind the board's Ethernet IAP; the APN of context 1 (AT+CGDCONT, stored in
	// the modem) is the one thing the phone must give it -- with an empty APN the network answers with a context that routes
	// nowhere (boots 2959-2968: APN "nodata", only the modem's own gateway answers). Once per SIM, after the diagnostics:
	//   1. the APN, from the S60 packet-data access point (pheltsy_data.h; provisioned from the operator table if missing);
	//   2. AT+QCFG="usbnet" and AT+CGDCONT? read;
	//   3. AT+CGDCONT=1,"IPV4V6","<apn>" only when the stored APN differs (the setting is permanent: never rewritten each boot);
	//   4. the modem restarted only when something changed: AT+QCFG="usbnet",1 when it is not in ECM mode (the switch
	//      restarts the modem, which also redials with the new APN), else AT+CFUN=1,1 after an APN change. AT+CGACT=0,1 /
	//      1,1 does not redial the ECM call (boot 2964: the context kept APN "nodata"), and this firmware has no
	//      AT+QNETDEVCTL (it answers ERROR), so a modem restart is the only way. The modem leaves USB and comes back: the AT
	//      port is closed and reopened (PortReset), and the steps run once more to confirm (nothing left to change).
	enum { KDataDone = 6 };
	TBool DataStep()
		{
		switch (iData)
			{
			case 0:
				{
				if (iDataRounds >= 2)
					{ iData = KDataDone; return EFalse; }
				++iDataRounds;
				iProv.iPlmn.Copy(iImsi.Left(5));
				iProv.iApn.Zero();
				iProv.iErr = KErrNone;
				const TInt r = iProvThread.Create(_L("PheApnProv"), PheApnThread, 0x4000, 0x1000, 0x40000, &iProv, EOwnerThread);
				if (r != KErrNone)
					{
					RDebug::Printf("[pheltsy] data: provisioning thread %d", r);
					iData = KDataDone;
					return EFalse;
					}
				iProvThread.Resume();				// polled (ExitType), never Logon: a completion on this thread would be a stray
													// signal to the TSY's active scheduler
				iData = 1;
				return EFalse;
				}
			case 1:
				if (iProvThread.ExitType() == EExitPending)
					return EFalse;					// next poll round
				if (iProvThread.ExitType() != EExitKill)
					iProv.iErr = KErrDied;
				iProvThread.Close();
				RDebug::Printf("[pheltsy] data: APN \"%S\" (%d)", &iProv.iApn, iProv.iErr);
				iData = 2;
				// fall through
			case 2:
				iKind = ECmdData;
				iUsbnetSeen = EFalse;
				Send(_L8("AT+QCFG=\"usbnet\""));
				return ETrue;
			case 3:
				iKind = ECmdData;
				iCtxSeen = EFalse;
				iCtxApn.Zero();
				Send(_L8("AT+CGDCONT?"));
				return ETrue;
			case 4:
				if (iProv.iApn.Length() && iCtxSeen && iCtxApn != iProv.iApn)
					{
					TBuf8<96> c(_L8("AT+CGDCONT=1,\"IPV4V6\",\""));
					c.Append(iProv.iApn);
					c.Append('"');
					RDebug::Printf("[pheltsy] data: context 1 APN \"%S\" -> \"%S\"", &iCtxApn, &iProv.iApn);
					iApnChanged = ETrue;
					iKind = ECmdData;
					Send(c);
					return ETrue;
					}
				iData = 5;
				// fall through
			case 5:
				{
				const TBool ecm = iUsbnetSeen && iUsbnet == 1;
				iData = KDataDone;
				if (ecm && !iApnChanged)
					{
					RDebug::Printf("[pheltsy] data: modem ready (ECM, APN \"%S\")", &iCtxApn);
					return EFalse;
					}
				if (!iUsbnetSeen)
					return EFalse;					// an older firmware without the setting: leave it alone
				iApnChanged = EFalse;
				RDebug::Printf("[pheltsy] data: restarting the modem (%s)", ecm ? "new APN" : "usbnet -> ECM");
				iKind = ECmdData;
				Send(ecm ? _L8("AT+CFUN=1,1") : _L8("AT+QCFG=\"usbnet\",1"));
				User::After(500000);				// the command reaches the modem; it leaves USB without (always) answering
				PortReset();
				iData = 0;							// once more after it is back: confirms (nothing to change)
				return ETrue;
				}
			default:
				return EFalse;
			}
		}
	// the modem left USB (a restart it was told to do, or a lost port): close the AT port and wait for it to come back
	void PortReset()
		{
		Cancel();
		iPort.Close();
		iOpen = EFalse;
		iOpenTicks = -50;						// TryOpenAt again from 5 s on
		iReady = EFalse;
		iRdy = EFalse;
		iStep = 0;
		iCmdActive = EFalse;
		iRxErrors = 0;
		RDebug::Printf("[pheltsy] AT port closed (modem restart): reopened when it is back");
		}
	void SetSim(TPheSim aSim)
		{
		if (aSim == iSim)
			return;
		iSim = aSim;
		if (aSim == EPheSimReady && iInitFailed)
			{
			iInitFailed = EFalse;
			iInitRetry = ETrue;
			}
		RDebug::Printf("[pheltsy] SIM -> %d (1 absent, 2 PIN, 3 PUK, 4 ready, 5 blocked)", (TInt)aSim);
		iObs.PheSimChanged();
		}

	// ---- the parser: final results end the current command; +CPIN/+CREG/+COPS/+CSQ/+QSPN update the state (solicited or URC)
	void Line(const TDesC8& aLine)
		{
#ifndef PHE_LTSY_SMS
		// a stored-message notice, a delivered message, a message read or listed, the service centre: dropped unread, never
		// logged (messages are the user's, and the engine must not read or delete any)
		if (aLine.Find(_L8("+CMT")) == 0 || aLine.Find(_L8("+CDS")) == 0 || aLine.Find(_L8("+CMGR")) == 0 ||
			aLine.Find(_L8("+CMGL")) == 0 || aLine.Find(_L8("+CSCA")) == 0)
			{
			RDebug::Printf("[pheltsy] << (a message line: not read, not logged)");
			return;
			}
#endif
		TBuf8<120> l(aLine.Left(120));
		// an IMEI / IMSI / ICCID (the bare answer of AT+CGSN / AT+CIMI, "+QCCID: <digits>", ...): a digit run of 12 or more
		// identifies the device or the subscriber and is never logged
		TInt run = 0, longest = 0;
		for (TInt i = 0; i < l.Length(); ++i)
			{
			run = (l[i] >= '0' && l[i] <= '9') ? run + 1 : 0;
			if (run > longest)
				longest = run;
			}
		const TBool callLine = aLine.Find(_L8("+CLIP")) == 0 || aLine.Find(_L8("+CLCC")) == 0 || aLine.Find(_L8("+CRING")) == 0;
		if (longest >= 12 && !callLine)
			RDebug::Printf("[pheltsy] << (a line with an identifier, %d characters: not logged)", l.Length());
		else
			RDebug::Printf("[pheltsy] << %S", &l);
#ifdef PHE_LTSY_SMS
		if (iCdsNext)								// the PDU line after "+CDS: <length>": a status report (TP-MTI 2)
			{
			iCdsNext = EFalse;
			TBuf8<180> tpdu;
			TBuf<24> smsc;
			if (DecodePdu(aLine, tpdu, smsc))
				{
				RDebug::Printf("[pheltsy] status report received (%d byte TPDU, TP-MR %d)", tpdu.Length(), tpdu.Length() > 2 ? (TInt)tpdu[1] : -1);
				iObs.PheSmsReceived(tpdu, smsc);
				}
			return;
			}
		if (aLine.Find(_L8("+CDS: ")) == 0)
			{ iCdsNext = ETrue; return; }
#endif
		if (aLine == _L8("RDY"))
			{ iRdy = ETrue; return; }
		if (aLine == _L8("OK"))
			{ if (iCmdActive) CommandDone(ETrue); return; }
		if (aLine.Find(_L8("+CME ERROR")) == 0)
			{
			// AT+CPIN? on an empty slot: "+CME ERROR: 10" / "SIM not inserted" (CMEE=2); "SIM failure" (13) alike
			if (iCmdActive && iCmd == _L8("AT+CPIN?") &&
				(aLine.Find(_L8(": 10")) > 0 || aLine.Find(_L8(": 13")) > 0 || aLine.FindF(_L8("not inserted")) > 0 ||
				 aLine.FindF(_L8("SIM failure")) > 0))
				SetSim(EPheSimAbsent);
			if (iCmdActive) CommandDone(EFalse);
			return;
			}
		if (aLine.Find(_L8("ERROR")) == 0 || aLine == _L8("NO CARRIER") || aLine == _L8("BUSY") ||
			aLine == _L8("NO ANSWER") || aLine == _L8("NO DIALTONE"))
			{
			if (aLine.Find(_L8("ERROR")) != 0)	// a call ended / failed: re-read the call list now
				{
				if (aLine == _L8("BUSY"))
					iEndCause = KErrGsmCCUserBusy;
				else if (aLine == _L8("NO ANSWER"))
					iEndCause = KErrGsmCCUserAlertingNoAnswer;
				iInCall = ETrue;
				iLastClcc = iTicks - 10;
				iWantCeer = ETrue;				// and ask why (AT+CEER: the release cause)
				iNextPoll = iTicks;
				}
			if (iCmdActive) CommandDone(EFalse);
			return;
			}
		if (aLine == _L8("RING") || aLine.Find(_L8("+CRING: ")) == 0)
			{
			TraceBurst();
			if (!iInCall) { iInCall = ETrue; iLastClcc = iTicks - 10; }
			return;
			}
		if (aLine.Find(_L8("+CLCC: ")) == 0)
			{ ParseClcc(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+CMGS: ")) == 0)
			{ iMr = Num(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+CMTI: ")) == 0)	// +CMTI: "SM",<index>
			{
			TPtrC8 f[2];
			if (Fields(aLine.Mid(7), f, 2) == 2)
				{
				TBuf8<24> c(_L8("AT+CMGR="));
				c.AppendNum(Num(f[1]));
				iCmgrPendingIndex = Num(f[1]);
				Queue(ECmdCmgr, c);
				}
			return;
			}
		if (aLine.Find(_L8("+CMGR: ")) == 0)
			{
			iPduNext = ETrue;
			iCmgrIndex = iCmd.Length() > 8 ? Num(iCmd.Mid(8)) : iCmgrPendingIndex;	// the index of the AT+CMGR=<n> in flight
			return;
			}
		if (aLine.Find(_L8("+CSCA: ")) == 0)	// +CSCA: "<sca>",<tosca>
			{
			TPtrC8 f[2];
			if (Fields(aLine.Mid(7), f, 2) >= 1)
				iSmsc.Copy(f[0].Left(iSmsc.MaxLength()));
			return;
			}
		if (iPduNext && iCmdActive && iKind == ECmdCmgr)
			{
			iPduNext = EFalse;
			iPdu.Copy(aLine.Left(iPdu.MaxLength()));
			return;
			}
		if (aLine.Find(_L8("+QDAI: ")) == 0)	// the audio subsystem answers (Quectel AT+QDAI, read-only)
			{
			iAudioReady = ETrue;
			RDebug::Printf("[pheltsy] audio ready, QDAI %S", &l);
			return;
			}
		if (iCmdActive && iKind == ECmdData && aLine.Find(_L8("+QCFG: \"usbnet\",")) == 0)
			{ TLex8 lx(aLine.Mid(16)); lx.Val(iUsbnet); iUsbnetSeen = ETrue; return; }
		if (iCmdActive && iKind == ECmdData && aLine.Find(_L8("+CGDCONT: 1,")) == 0)
			{
			// +CGDCONT: 1,"<PDP type>","<APN>",...: the APN is between the third and the fourth quote
			TPtrC8 r(aLine);
			for (TInt q = 0; q < 3; ++q)
				{
				const TInt at = r.Locate('"');
				if (at < 0) { r.Set(KNullDesC8); break; }
				r.Set(r.Mid(at + 1));
				}
			const TInt end = r.Locate('"');
			iCtxApn.Copy((end >= 0 ? r.Left(end) : r).Left(iCtxApn.MaxLength()));
			iCtxSeen = ETrue;
			return;
			}
		if (aLine.Find(_L8("+CPIN: ")) == 0)
			{ ParseCpin(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+QPINC: ")) == 0)
			{ ParseQpinc(aLine.Mid(8)); return; }
		if (aLine.Find(_L8("+CREG: ")) == 0)
			{ ParseReg(aLine.Mid(7), KDomCs); return; }
		if (aLine.Find(_L8("+CGREG: ")) == 0)
			{ ParseReg(aLine.Mid(8), KDomPs); return; }
		if (aLine.Find(_L8("+CEREG: ")) == 0)
			{ ParseReg(aLine.Mid(8), KDomEps); return; }
		if (aLine.Find(_L8("+COPS: ")) == 0)
			{ ParseCops(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+CSQ: ")) == 0)
			{ ParseCsq(aLine.Mid(6)); return; }
		if (aLine.Find(_L8("+QSPN: ")) == 0)
			{ ParseQspn(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+QLTS: ")) == 0)
			{ ParseQlts(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+CTZE: ")) == 0)
			{ ParseCtze(aLine.Mid(7)); return; }
		if (aLine.Find(_L8("+QCCID: ")) == 0)
			{
			// the SIM card serial (ICCID, up to 20 digits): a subscriber identifier, logged as its last four only
			iIccid.Copy(aLine.Mid(8).Left(iIccid.MaxLength()));
			{ const TPtrC8 tail(iIccid.Right(4)); RDebug::Printf("[pheltsy] ICCID read: ...%S (%d digits)", &tail, iIccid.Length()); }
			return;
			}
		// a bare number: the answer of AT+CGSN (IMEI) / AT+CIMI (IMSI)
		if (iCmdActive && aLine.Length() >= 6 && aLine.Length() <= 16 && IsDigits(aLine))
			{
			if (iCmd == _L8("AT+CGSN")) iImei.Copy(aLine);
			else if (iCmd == _L8("AT+CIMI")) { iImsi.Copy(aLine); const TPtrC8 tail(iImsi.Right(4)); RDebug::Printf("[pheltsy] IMSI read: ...%S (%d digits)", &tail, iImsi.Length()); }
			}
		}
	// "yyyy/mm/dd,hh:mm:ss" (the quotes already stripped) -> UTC fields; EFalse if it is not that shape (an empty answer
	// before the network sent a time, a year the modem invents before it has one)
	static TBool ParseNitzTime(const TDesC8& a, TPheNitz& n)
		{
		if (a.Length() < 19 || a[4] != '/' || a[7] != '/' || a[10] != ',' || a[13] != ':' || a[16] != ':')
			return EFalse;
		TInt v[6]; const TInt at[6] = { 0, 5, 8, 11, 14, 17 }, len[6] = { 4, 2, 2, 2, 2, 2 };
		for (TInt i = 0; i < 6; ++i)
			{
			const TPtrC8 f(a.Mid(at[i], len[i]));
			if (!IsDigits(f)) return EFalse;
			TLex8 lx(f); lx.Val(v[i]);
			}
		if (v[0] < 2020 || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31 || v[3] > 23 || v[4] > 59 || v[5] > 60)
			return EFalse;
		n.iYear = v[0]; n.iMonth = v[1]; n.iDay = v[2]; n.iHour = v[3]; n.iMinute = v[4]; n.iSecond = v[5];
		return ETrue;
		}
	// "+zz" / "-zz": quarter hours
	static TInt ParseZone(const TDesC8& a)
		{
		if (a.Length() < 2) return 0;
		TInt q = 0; TLex8 lx(a.Mid(1)); lx.Val(q);
		return a[0] == '-' ? -q : q;
		}
	static TPtrC8 Unquote(const TDesC8& a)
		{
		TPtrC8 r(a);
		if (r.Length() && r[0] == '"') r.Set(r.Mid(1));
		const TInt q = r.Locate('"');
		return q >= 0 ? r.Left(q) : r;
		}
	void NitzRead(const TPheNitz& aN, const char* aFrom)
		{
		iNitz = aN;
		iNitzSeen = ETrue;
		RDebug::Printf("[pheltsy] network time (%s): %04d-%02d-%02d %02d:%02d:%02d UTC, zone %d quarter hours, DST %d", aFrom,
			aN.iYear, aN.iMonth, aN.iDay, aN.iHour, aN.iMinute, aN.iSecond, aN.iZoneQuarters, aN.iDst);
		iObs.PheNitz();
		}
	// +QLTS: "yyyy/mm/dd,hh:mm:ss+zz,d" (mode 1 = UTC + zone + DST)
	void ParseQlts(const TDesC8& aArgs)
		{
		const TPtrC8 t(Unquote(aArgs));
		TPheNitz n;
		if (!ParseNitzTime(t, n) || t.Length() < 22)
			return;
		const TInt comma = t.Mid(19).Locate(',');
		n.iZoneQuarters = ParseZone(comma >= 0 ? t.Mid(19, comma) : t.Mid(19));
		n.iDst = 0;
		if (comma >= 0) { TLex8 lx(t.Mid(19 + comma + 1)); lx.Val(n.iDst); }
		NitzRead(n, "AT+QLTS");
		}
	// +CTZE: "+zz",d,"yyyy/mm/dd,hh:mm:ss" (the network's report; the time is UTC)
	void ParseCtze(const TDesC8& aArgs)
		{
		const TInt c1 = aArgs.Locate(',');
		if (c1 < 0) return;
		const TPtrC8 rest(aArgs.Mid(c1 + 1));
		const TInt c2 = rest.Locate(',');
		if (c2 < 0) return;
		TPheNitz n;
		if (!ParseNitzTime(Unquote(rest.Mid(c2 + 1)), n))
			return;
		n.iZoneQuarters = ParseZone(Unquote(aArgs.Left(c1)));
		n.iDst = 0; { TLex8 lx(rest.Left(c2)); lx.Val(n.iDst); }
		NitzRead(n, "+CTZE");
		}
	static TBool IsDigits(const TDesC8& a)
		{
		for (TInt i = 0; i < a.Length(); ++i)
			if (a[i] < '0' || a[i] > '9')
				return EFalse;
		return ETrue;
		}
	// +QPINC: "SC",<PIN1 tries>,<PUK1 tries>  and  "P2",<PIN2 tries>,<PUK2 tries>
	void ParseQpinc(const TDesC8& a)
		{
		const TInt first = a.Find(_L8("SC")) >= 0 ? ETriesPin1 : ETriesPin2;
		const TInt c = a.Locate(',');
		if (c < 0)
			return;
		TLex8 lex(a.Mid(c + 1));
		lex.SkipSpace();
		TInt pin = 0, puk = 0;
		if (lex.Val(pin) != KErrNone)
			return;
		lex.SkipSpace();
		if (lex.Get() != ',')
			return;
		lex.SkipSpace();
		if (lex.Val(puk) != KErrNone)
			return;
		iTries[first] = pin;
		iTries[first + 1] = puk;
		}
	// +CPIN: READY | SIM PIN | SIM PUK | NOT INSERTED | SIM PIN2 ... (URC "+CPIN: NOT INSERTED" / "READY" too)
	void ParseCpin(const TDesC8& aArg)
		{
		if (aArg.FindF(_L8("READY")) == 0) SetSim(EPheSimReady);
		else if (aArg.FindF(_L8("SIM PIN")) == 0 && aArg.Length() == 7) SetSim(EPheSimPin);
		else if (aArg.FindF(_L8("SIM PUK")) == 0 && aArg.Length() == 7) SetSim(EPheSimPuk);
		else if (aArg.FindF(_L8("NOT INSERTED")) == 0 || aArg.FindF(_L8("NOT READY")) == 0) SetSim(EPheSimAbsent);
		}
	// comma-separated fields; quotes stripped
	static TInt Fields(const TDesC8& aIn, TPtrC8* aOut, TInt aMax)
		{
		TInt n = 0;
		TPtrC8 rest(aIn);
		while (n < aMax)
			{
			const TInt c = rest.Locate(',');
			TPtrC8 f = c < 0 ? rest : rest.Left(c);
			if (f.Length() >= 2 && f[0] == '"' && f[f.Length() - 1] == '"')
				f.Set(f.Mid(1, f.Length() - 2));
			aOut[n++].Set(f);
			if (c < 0)
				break;
			rest.Set(rest.Mid(c + 1));
			}
		return n;
		}
	static TInt Num(const TDesC8& aF, TRadix aRadix = EDecimal)
		{
		TLex8 lex(aF);
		TUint v = 0;
		return lex.Val(v, aRadix) == KErrNone ? (TInt)v : -1;
		}
	// +CREG: [<n>,]<stat>[,<lac>,<ci>[,<AcT>]] -- the URC form has no <n>; a solicited answer has it
	// +CREG (circuit-switched), +CGREG (packet) and +CEREG (EPS / LTE) share one format: solicited "<n>,<stat>[,<lac|tac>,<ci>[,<AcT>]]",
	// unsolicited "<stat>[,<lac|tac>,<ci>[,<AcT>]]". An LTE-only registration shows in +CEREG while +CREG stays 0 (3GPP TS 27.007
	// 7.2 / 10.1.20 / 10.1.22), so the registration the TSY reports is the best of the three: registered in any domain
	// (home 1 / roaming 5; 6 / 7 = the same with SMS only), else searching in any, else denied in any, else the CS answer.
	enum { KDomCs, KDomPs, KDomEps, KDoms };
	void ParseReg(const TDesC8& aArgs, TInt aDomain)
		{
		TPtrC8 f[6];
		const TInt n = Fields(aArgs, f, 6);
		static const char* const KQuery[KDoms] = { "AT+CREG?", "AT+CGREG?", "AT+CEREG?" };
		const TBool solicited = iCmdActive && iCmd == TPtrC8((const TUint8*)KQuery[aDomain]);
		const TInt base = solicited ? 1 : 0;
		if (n <= base)
			return;
		const TInt stat = Num(f[base]);
		const TInt prevStat = iDomReg[aDomain];
		iDomReg[aDomain] = stat;
		if (prevStat != stat)
			TraceBurst();							// the board samples its power path for a few seconds around a registration change
		if (aDomain == KDomCs && (stat == 3 || stat == 0))
			{
			iWantCeer = ETrue;						// why: AT+CEER, and the network / serving cell again
			if (iDiag >= KDiag)
				iDiag = KDiag - 2;
			iNextPoll = iTicks;
			}
		if (n > base + 2 && (stat == 1 || stat == 5 || stat == 6 || stat == 7))
			{
			iNet.iLac = Num(f[base + 1], EHex);
			iNet.iCellId = Num(f[base + 2], EHex);
			}
		RDebug::Printf("[pheltsy] %s registration state %d", aDomain == KDomCs ? "CS" : aDomain == KDomPs ? "PS" : "EPS", stat);
		TInt best = -1;
		for (TInt d = 0; d < KDoms && best < 0; ++d)
			if (iDomReg[d] == 1 || iDomReg[d] == 5 || iDomReg[d] == 6 || iDomReg[d] == 7)
				best = iDomReg[d];
		for (TInt d = 0; d < KDoms && best < 0; ++d)
			if (iDomReg[d] == 2)
				best = 2;
		for (TInt d = 0; d < KDoms && best < 0; ++d)
			if (iDomReg[d] == 3)
				best = 3;
		if (best < 0)
			best = iDomReg[KDomCs];
		RMobilePhone::TMobilePhoneRegistrationStatus reg;
		switch (best)
			{
			case 0: reg = RMobilePhone::ENotRegisteredNoService; break;
			case 1: case 6: reg = RMobilePhone::ERegisteredOnHomeNetwork; break;
			case 2: reg = RMobilePhone::ENotRegisteredSearching; break;
			case 3: reg = RMobilePhone::ERegistrationDenied; break;
			case 5: case 7: reg = RMobilePhone::ERegisteredRoaming; break;
			default: reg = RMobilePhone::ERegistrationUnknown; break;
			}
		if (reg != iNet.iReg)
			{
			iNet.iReg = reg;
			RDebug::Printf("[pheltsy] registration -> %d", (TInt)reg);
			iNextPoll = iTicks;						// operator and technology again now, not at the next round
			iObs.PheRegChanged();
			}
		}
	// The radio access technology: published as it is (the network sign follows it), and as the nearest value for the telephony
	// interfaces, which end at 3G. +COPS alone decides: the three registration domains may name different ones during a call.
	void SetAct(TInt aAct)
		{
		if (aAct == iNet.iAct)
			return;
		iNet.iAct = aAct;
		RMobilePhone::TMobilePhoneNetworkMode mode = RMobilePhone::ENetworkModeUnknown;
		RMobilePhone::TMobilePhoneNetworkAccess acc = RMobilePhone::ENetworkAccessUnknown;
		switch (PheAccessClass(aAct))
			{
			case EPheAccessGsm: case EPheAccessEdge:
				mode = RMobilePhone::ENetworkModeGsm; acc = RMobilePhone::ENetworkAccessGsm; break;
			case EPheAccessUmts: case EPheAccessHspa: case EPheAccessLte:
				mode = RMobilePhone::ENetworkModeWcdma; acc = RMobilePhone::ENetworkAccessUtran; break;
			default: break;
			}
		if (mode != iNet.iMode) { iNet.iMode = mode; iNet.iAccess = acc; iNetDirty = ETrue; }
		PheDefineRadioAccess();
		const TInt r = RProperty::Set(TUid::Uid(KPheRadioAccessCategory), KPheRadioAccessKey, aAct);
		RDebug::Printf("[pheltsy] radio access technology %d: %d", aAct, r);
		}
	// +COPS: <mode>[,<format>,<oper>[,<AcT>]]
	void ParseCops(const TDesC8& aArgs)
		{
		TPtrC8 f[4];
		const TInt n = Fields(aArgs, f, 4);
		if (n < 3)
			{
			if (n >= 1 && (iNet.iName.Length() || iNet.iMcc.Length()))	// "+COPS: 0": no operator any more
				{
				iNet.iName.Zero(); iNet.iMcc.Zero(); iNet.iMnc.Zero();
				iNetDirty = ETrue;
				}
			if (n >= 1)
				SetAct(KPheAccessNoService);
			return;
			}
		const TInt fmt = Num(f[1]);
		if (fmt == 2 && f[2].Length() >= 5)
			{
			TBuf<4> mcc, mnc;
			mcc.Copy(f[2].Left(3));
			mnc.Copy(f[2].Mid(3).Left(3));
			if (mcc != iNet.iMcc || mnc != iNet.iMnc) { iNet.iMcc = mcc; iNet.iMnc = mnc; iNetDirty = ETrue; }
			}
		else if (fmt == 0)
			{
			TBuf<32> name;
			name.Copy(f[2].Left(32));
			if (name != iNet.iName) { iNet.iName = name; iNetDirty = ETrue; }
			}
		if (n >= 4)
			SetAct(Num(f[3]));
		}
	// +CSQ: <rssi>,<ber>  (rssi 0..31 = -113..-51 dBm, 99 = unknown)
	void ParseCsq(const TDesC8& aArgs)
		{
		TPtrC8 f[2];
		if (Fields(aArgs, f, 2) < 1)
			return;
		const TInt rssi = Num(f[0]);
		TInt bars = 0, dbm = 0;
		if (rssi >= 0 && rssi <= 31)
			{
			dbm = -113 + 2 * rssi;
			bars = rssi >= 28 ? 7 : rssi / 4;		// 0..7
			}
		if (bars != iNet.iBars || dbm != iNet.iRssiDbm) { iNet.iBars = bars; iNet.iRssiDbm = dbm; iNetDirty = ETrue; }
		}
	// +QSPN: <FNN>,<SNN>,<SPN>,<alphabet>,<RPLMN>  -- the SPN is what the SIM wants shown (giffgaff on O2-UK)
	void ParseQspn(const TDesC8& aArgs)
		{
		TPtrC8 f[5];
		if (Fields(aArgs, f, 5) < 3)
			return;
		TBuf<32> spn;
		spn.Copy(f[2].Left(32));
		if (spn != iNet.iSpn) { iNet.iSpn = spn; iNetDirty = ETrue; }
		}

	// +CLCC: <id>,<dir>,<stat>,<mode>,<mpty>[,<number>,<type>] -- the first voice call is reported
	void ParseClcc(const TDesC8& aArgs)
		{
		TPtrC8 f[7];
		const TInt n = Fields(aArgs, f, 7);
		if (n < 5 || Num(f[3]) != 0 || iClccStat >= 0)
			return;
		iClccStat = Num(f[2]);
		iClccMt = Num(f[1]) == 1;
		iClccNumber.Copy(n >= 6 ? f[5].Left(iClccNumber.MaxLength()) : TPtrC8());
		}
	static TInt HexNibble(TUint8 c)
		{
		if (c >= '0' && c <= '9') return c - '0';
		if (c >= 'A' && c <= 'F') return c - 'A' + 10;
		if (c >= 'a' && c <= 'f') return c - 'a' + 10;
		return -1;
		}
	// the AT+CMGR PDU: <SMSC len><SMSC TOA><SMSC BCD...><TPDU>; returns the TPDU and the SMSC as "+digits"
	static TBool DecodePdu(const TDesC8& aHex, TDes8& aTpdu, TDes& aSmsc)
		{
		TBuf8<200> bin;
		for (TInt i = 0; i + 1 < aHex.Length() && bin.Length() < bin.MaxLength(); i += 2)
			{
			const TInt hi = HexNibble(aHex[i]), lo = HexNibble(aHex[i + 1]);
			if (hi < 0 || lo < 0)
				return EFalse;
			bin.Append((TUint8)(hi * 16 + lo));
			}
		if (bin.Length() < 2 || bin[0] + 1 >= bin.Length())
			return EFalse;
		const TInt scLen = bin[0];
		aSmsc.Zero();
		if (scLen >= 2)
			{
			if ((bin[1] & 0x70) == 0x10)
				aSmsc.Append('+');
			for (TInt i = 2; i <= scLen; ++i)
				{
				const TInt d1 = bin[i] & 0xF, d2 = bin[i] >> 4;
				if (d1 < 10) aSmsc.AppendNum(d1);
				if (d2 < 10) aSmsc.AppendNum(d2);
				}
			}
		aTpdu.Copy(bin.Mid(scLen + 1).Left(aTpdu.MaxLength()));
		return aTpdu.Length() > 0;
		}

	struct TQueued { TCmdKind iKind; TBuf8<48> iCmd; };
	TQueued iQ[KQ];
	TInt iQn;
	TCmdKind iKind;
	TInt iEndCause;					// see TakeEndCause
	TBool iInCall, iClccMt, iPduSent, iPduNext, iAudioReady, iCdsNext, iWantCeer;
	TInt iDiag;
	TInt iData, iDataRounds, iUsbnet, iRxErrors;	// mobile data setup (DataStep)
	TBool iUsbnetSeen, iCtxSeen, iApnChanged;
	TBuf8<64> iCtxApn;
	TPheApnProv iProv;
	RThread iProvThread;
	TInt iLastClcc, iClccStat, iMr, iCmgrIndex, iCmgrPendingIndex;
	TBuf8<44> iClccNumber;
	TBuf8<360> iSmsHex;
	TBuf8<400> iPdu;
	TBuf<24> iSmsc;
	MPheAtObserver& iObs;
	RBusDevComm iPort;							// the AT channel (Comm.USB unit KPheUnitAt)
	RBusDevComm iPower;							// unit 3: the modem power, STATUS and the call audio route
	TBool iPowerOpen;
	TInt iOpenTicks;
	TBool iOpen, iRdy, iReady, iCmdActive, iNetDirty;
	TBool iInitFailed, iInitRetry;				// a SIM-dependent init command failed / run them again now (CBase: zero-filled)
	TInt iTicks, iCmdStart, iNextPoll, iStep;
	TBuf8<48> iCmd;
	TBuf8<256> iRx;
	TBuf8<420> iLine;					// a +CMGR / +CDS PDU line: SMSC + up to 176 TPDU bytes in hex
	TBuf8<16> iImsi, iImei;
	TBuf8<24> iIccid;
	TInt iDomReg[3];							// the last <stat> of +CREG / +CGREG / +CEREG
	TInt iTries[ETriesCount];				// AT+QPINC?
	TPheSim iSim;
	TPheNet iNet;
	TPheNitz iNitz;
	TBool iNitzSeen;						// a network time was read (AT+QLTS is then no longer polled; +CTZE keeps it current)
	};

#endif

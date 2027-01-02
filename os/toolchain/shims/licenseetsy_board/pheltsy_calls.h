// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_calls.h -- the voice calls of a modem. A modem has no events for calls that can be trusted: it answers AT+CLCC with the list of all of them
// (3GPP TS 27.007 7.18). TPheCalls compares each list with the one before and tells its observer what is new, what changed and what is gone; it also
// chooses the command for holding, joining and ending (27.007 7.13, AT+CHLD). TPheCallsSim is a modem and a network in a few lines: it takes the same
// commands and gives the same lists, so the simulated modem and the host test (test/calls_test.cpp) go the way of a real one.
#ifndef PHELTSY_CALLS_H
#define PHELTSY_CALLS_H

struct TPheCall
	{
	enum TState { EActive, EHeld, EDialling, EAlerting, EIncoming, EWaiting, EStates };	// <stat> of +CLCC
	enum { KNumber = 40 };
	TInt iId;								// the telephony server's number of the call, 1.., 0 = this place is free
	TInt iIndex;							// the modem's number of it, 0 = dialled, not in a list yet
	TInt iState;
	TBool iMt;								// the other side called
	TBool iMpty;							// part of a conference
	TBuf8<KNumber> iNumber;
	TInt iMissed;							// lists without it since it was dialled
	TBool iSeen;
	};

// for the log: of every run of five digits and more only the last two are left (the numbers are other people's, and logs are passed on)
inline void PheMask(TDes8& a)
	{
	TInt from = 0;
	for (TInt i = 0; i <= a.Length(); ++i)
		{
		if (i < a.Length() && a[i] >= '0' && a[i] <= '9')
			continue;
		if (i - from >= 5)
			for (TInt k = from; k < i - 2; ++k)
				a[k] = 'x';
		from = i + 1;
		}
	}

class MPheCallsObserver
	{
public:
	virtual void PheCallNew(const TPheCall& aCall) = 0;							// the other side calls
	virtual void PheCallChanged(const TPheCall& aCall, TInt aOldState) = 0;		// the state, or in a conference or not
	virtual void PheCallGone(const TPheCall& aCall) = 0;						// with the last state it had
	};

class TPheCalls
	{
public:
	enum { KMax = 7, KDialLists = 5, KCommand = 16 };
	enum TOwnNumber { EByNetwork, EShow, EHide };				// what the called side sees of the own number: as subscribed, for this call yes, no
	enum TCommand { EDial, EAnswer, EEnd, ESet };				// (the order of the driver's kinds)
	TPheCalls() { Reset(); }
	void Reset()
		{
		for (TInt i = 0; i < KMax; ++i)
			iCalls[i].iId = 0;
		iLines = 0;
		}
	// this phone calls: the call is in the table at once, with the number the server will use for it. 0 = no place
	TInt Dial(const TDesC8& aNumber)
		{
		TPheCall* c = New();
		if (!c)
			return 0;
		c->iIndex = 0;
		c->iState = TPheCall::EDialling;
		c->iMt = c->iMpty = EFalse;
		c->iNumber.Copy(aNumber.Left(TPheCall::KNumber));
		return c->iId;
		}
	void Forget(TInt aId) { TPheCall* c = At(aId); if (c) c->iId = 0; }		// (the dial command itself failed)
	const TPheCall* Find(TInt aId) const { return const_cast<TPheCalls*>(this)->At(aId); }
	TInt Count() const { return Count(-1); }
	TInt Count(TInt aState) const								// -1 = every state
		{
		TInt n = 0;
		for (TInt i = 0; i < KMax; ++i)
			n += iCalls[i].iId && (aState < 0 || iCalls[i].iState == aState);
		return n;
		}
	const TPheCall* First(TInt aState) const
		{
		for (TInt i = 0; i < KMax; ++i)
			if (iCalls[i].iId && iCalls[i].iState == aState)
				return &iCalls[i];
		return NULL;
		}
	const TPheCall* Place(TInt a) const { return a >= 0 && a < KMax && iCalls[a].iId ? &iCalls[a] : NULL; }

	// a list: Begin, Line for each "+CLCC: " (what follows it), End when the modem said OK. A list that ended in an error is not ended: nothing changes
	void Begin() { iLines = 0; }
	void Line(const TDesC8& aArgs)
		{
		if (iLines >= KMax)
			return;
		TPheCall& l = iList[iLines];
		TInt at = 0, mode = -1, mpty = 0;
		if (!Number(aArgs, at, l.iIndex) || !Comma(aArgs, at) || !Number(aArgs, at, l.iMt) || !Comma(aArgs, at) || !Number(aArgs, at, l.iState) ||
			!Comma(aArgs, at) || !Number(aArgs, at, mode) || !Comma(aArgs, at) || !Number(aArgs, at, mpty))
			return;
		if (mode != 0 || l.iIndex < 1 || l.iState >= TPheCall::EStates)			// (a data connection has a line of its own)
			return;
		l.iMpty = mpty == 1;
		l.iMt = l.iMt == 1;
		l.iNumber.Zero();
		if (Comma(aArgs, at) && at < aArgs.Length() && aArgs[at] == '"')
			for (++at; at < aArgs.Length() && aArgs[at] != '"' && l.iNumber.Length() < TPheCall::KNumber; ++at)
				l.iNumber.Append(aArgs[at]);
		++iLines;
		}
	void End(MPheCallsObserver& aObs)
		{
		TInt i, j;
		for (i = 0; i < KMax; ++i)
			iCalls[i].iSeen = EFalse;
		// first the ends, so that a new call may take the place and the modem's number of an old one
		TInt match[KMax];										// place in the table for each line, -1 = new
		for (j = 0; j < iLines; ++j)
			{
			match[j] = -1;
			for (i = 0; i < KMax; ++i)
				if (iCalls[i].iId && !iCalls[i].iSeen && iCalls[i].iIndex == iList[j].iIndex && Same(iCalls[i], iList[j]))
					{
					match[j] = i;
					iCalls[i].iSeen = ETrue;
					break;
					}
			}
		for (j = 0; j < iLines; ++j)							// a call this phone dialled gets the modem's number
			for (i = 0; match[j] < 0 && !iList[j].iMt && i < KMax; ++i)
				if (iCalls[i].iId && !iCalls[i].iSeen && !iCalls[i].iIndex)
					{
					match[j] = i;
					iCalls[i].iSeen = ETrue;
					iCalls[i].iIndex = iList[j].iIndex;
					}
		for (i = 0; i < KMax; ++i)
			if (iCalls[i].iId && !iCalls[i].iSeen && (iCalls[i].iIndex || ++iCalls[i].iMissed >= KDialLists))
				{
				const TPheCall gone(iCalls[i]);
				iCalls[i].iId = 0;
				aObs.PheCallGone(gone);
				}
		for (j = 0; j < iLines; ++j)
			if (match[j] >= 0 && iCalls[match[j]].iId)
				{
				TPheCall& c = iCalls[match[j]];
				const TInt old = c.iState;
				const TBool mpty = c.iMpty;
				c.iState = iList[j].iState;
				c.iMpty = iList[j].iMpty;
				if (!c.iNumber.Length())
					c.iNumber.Copy(iList[j].iNumber);
				if (old != c.iState || mpty != c.iMpty)
					{
					const TPheCall now(c);						// (the observer may dial or end: the table can change under it)
					aObs.PheCallChanged(now, old);
					}
				}
		for (j = 0; j < iLines; ++j)
			if (match[j] < 0)
				{
				TPheCall* c = New();
				if (!c)
					break;
				const TInt id = c->iId;
				*c = iList[j];
				c->iId = id;
				c->iMissed = 0;
				const TPheCall now(*c);
				aObs.PheCallNew(now);
				}
		iLines = 0;
		}

	// ---- the commands. KErrNotReady = there is nothing it could be done to
	TInt Answer(TInt aId, TDes8& aCmd) const
		{
		const TPheCall* c = Find(aId);
		if (!c || (c->iState != TPheCall::EIncoming && c->iState != TPheCall::EWaiting))
			return KErrNotReady;
		if (c->iState == TPheCall::EIncoming)
			aCmd.Copy(_L8("ATA"));
		else if (Count(TPheCall::EActive) && Count(TPheCall::EHeld))
			aCmd.Copy(_L8("AT+CHLD=1"));						// no room to hold two: the active one ends
		else
			aCmd.Copy(_L8("AT+CHLD=2"));
		return KErrNone;
		}
	TInt End(TInt aId, TDes8& aCmd) const
		{
		const TPheCall* c = Find(aId);
		if (!c)
			return KErrNotReady;
		if (Count() == 1)
			aCmd.Copy(_L8("AT+CHUP"));
		else if (c->iState == TPheCall::EWaiting || c->iState == TPheCall::EIncoming)
			aCmd.Copy(_L8("AT+CHLD=0"));						// "busy" to the caller, the others stay
		else if (!c->iIndex)
			return KErrNotReady;
		else if (c->iState == TPheCall::EHeld && Count(TPheCall::EHeld) == 1 && !Count(TPheCall::EWaiting))
			aCmd.Copy(_L8("AT+CHLD=0"));						// (1x is defined for an active call)
		else
			{
			aCmd.Copy(_L8("AT+CHLD=1"));
			aCmd.AppendNum(c->iIndex);
			}
		return KErrNone;
		}
	// hold the active calls and take the held ones, whichever there are
	TInt Swap(TDes8& aCmd) const
		{
		if (!Count(TPheCall::EActive) && !Count(TPheCall::EHeld))
			return KErrNotReady;
		if (Count(TPheCall::EWaiting))
			return KErrInUse;									// the command would answer the waiting call
		aCmd.Copy(_L8("AT+CHLD=2"));
		return KErrNone;
		}
	TInt Join(TDes8& aCmd) const
		{
		if (!Count(TPheCall::EActive) || !Count(TPheCall::EHeld))
			return KErrNotReady;
		aCmd.Copy(_L8("AT+CHLD=3"));
		return KErrNone;
		}
	TInt Private(TInt aId, TDes8& aCmd) const					// one call of the conference alone, the others held
		{
		const TPheCall* c = Find(aId);
		if (!c || !c->iMpty || c->iState != TPheCall::EActive || !c->iIndex)
			return KErrNotReady;
		aCmd.Copy(_L8("AT+CHLD=2"));
		aCmd.AppendNum(c->iIndex);
		return KErrNone;
		}
private:
	TPheCall* At(TInt aId)
		{
		for (TInt i = 0; i < KMax; ++i)
			if (aId > 0 && iCalls[i].iId == aId)
				return &iCalls[i];
		return NULL;
		}
	TPheCall* New()
		{
		TInt id = 1;
		while (At(id))
			++id;
		for (TInt i = 0; i < KMax; ++i)
			if (!iCalls[i].iId)
				{
				iCalls[i].iId = id;
				iCalls[i].iMissed = 0;
				iCalls[i].iSeen = EFalse;
				return &iCalls[i];
				}
		return NULL;
		}
	// the modem gives the number of an ended call to the next one: another direction, another number or a second ringing is another call
	static TBool Same(const TPheCall& aCall, const TPheCall& aLine)
		{
		if (!aCall.iMt != !aLine.iMt)
			return EFalse;
		if (aCall.iMt && aCall.iNumber.Length() && aLine.iNumber.Length() && aCall.iNumber.Compare(aLine.iNumber) != 0)
			return EFalse;
		const TBool rings = aLine.iState == TPheCall::EIncoming || aLine.iState == TPheCall::EWaiting;
		const TBool rang = aCall.iState == TPheCall::EIncoming || aCall.iState == TPheCall::EWaiting;
		const TBool starts = aLine.iState == TPheCall::EDialling, talked = aCall.iState == TPheCall::EActive || aCall.iState == TPheCall::EHeld;
		return !(rings && !rang) && !(starts && talked);
		}
	static TBool Number(const TDesC8& a, TInt& aAt, TInt& aValue)
		{
		const TInt from = aAt;
		aValue = 0;
		for (; aAt < a.Length() && a[aAt] >= '0' && a[aAt] <= '9' && aAt - from < 4; ++aAt)
			aValue = aValue * 10 + (a[aAt] - '0');
		return aAt > from;
		}
	static TBool Comma(const TDesC8& a, TInt& aAt)
		{
		if (aAt >= a.Length() || a[aAt] != ',')
			return EFalse;
		++aAt;
		return ETrue;
		}
	TPheCall iCalls[KMax];
	TPheCall iList[KMax];
	TInt iLines;
	};

// a modem with its network: Command as a modem takes it, List into a TPheCalls. The other sides answer when AllAnswer is called
class TPheCallsSim
	{
public:
	TPheCallsSim() { Reset(); }
	void Reset() { for (TInt i = 0; i < TPheCalls::KMax; ++i) iCalls[i].iIndex = 0; }
	TInt Dial(const TDesC8& aNumber)
		{
		if (Count(TPheCall::EActive) && Count(TPheCall::EHeld))
			return KErrInUse;
		Move(TPheCall::EActive, TPheCall::EHeld);				// the network holds the call that is active
		return Add(TPheCall::EDialling, EFalse, aNumber);
		}
	TInt Ring(const TDesC8& aNumber) { return Add(Count(-1) ? TPheCall::EWaiting : TPheCall::EIncoming, ETrue, aNumber); }
	void Alert() { Move(TPheCall::EDialling, TPheCall::EAlerting); }
	void AllAnswer() { Move(TPheCall::EDialling, TPheCall::EActive); Move(TPheCall::EAlerting, TPheCall::EActive); }
	void OtherSideEnds(TInt aIndex) { TPheCall* c = At(aIndex); if (c) c->iIndex = 0; Settle(); }
	TBool Command(const TDesC8& aCmd)							// EFalse = "ERROR"
		{
		if (aCmd.Compare(_L8("ATA")) == 0)
			{
			if (!Count(TPheCall::EIncoming))
				return EFalse;
			Move(TPheCall::EIncoming, TPheCall::EActive);
			return ETrue;
			}
		if (aCmd.Compare(_L8("AT+CHUP")) == 0)
			{
			Reset();
			return ETrue;
			}
		if (aCmd.Length() < 9 || aCmd.Length() > 10 || aCmd.Left(8).Compare(_L8("AT+CHLD=")) != 0)
			return EFalse;
		TPheCall* x = aCmd.Length() == 10 ? At(aCmd[9] - '0') : NULL;
		if (aCmd.Length() == 10 && !x)
			return EFalse;
		switch (aCmd[8])
			{
			case '0':											// refuse the waiting call, else end the held ones
				End(Count(TPheCall::EWaiting) ? TPheCall::EWaiting : TPheCall::EHeld);
				break;
			case '1':
				if (x)
					x->iIndex = 0;
				else
					{
					End(TPheCall::EActive);
					TakeNext();
					}
				break;
			case '2':
				if (x)											// the others of the conference go on hold
					{
					if (x->iState != TPheCall::EActive || Count(TPheCall::EHeld))
						return EFalse;
					Move(TPheCall::EActive, TPheCall::EHeld);
					x->iState = TPheCall::EActive;
					x->iMpty = EFalse;
					}
				else
					{
					const TBool active = Count(TPheCall::EActive) > 0, held = Count(TPheCall::EHeld) > 0, waiting = Count(TPheCall::EWaiting) > 0;
					if (!active && !held && !waiting)
						return EFalse;
					if (waiting && active && held)
						return EFalse;
					Mark();
					if (!waiting)
						MoveMarked(TPheCall::EHeld, TPheCall::EActive);
					MoveMarked(TPheCall::EActive, TPheCall::EHeld);
					if (waiting)
						Move(TPheCall::EWaiting, TPheCall::EActive);
					}
				break;
			case '3':
				if (!Count(TPheCall::EActive) || !Count(TPheCall::EHeld))
					return EFalse;
				Move(TPheCall::EHeld, TPheCall::EActive);
				for (TInt i = 0; i < TPheCalls::KMax; ++i)
					if (iCalls[i].iIndex && iCalls[i].iState == TPheCall::EActive)
						iCalls[i].iMpty = ETrue;
				break;
			default:
				return EFalse;
			}
		Settle();
		return ETrue;
		}
	void List(TPheCalls& aTo) const
		{
		aTo.Begin();
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			{
			const TPheCall& c = iCalls[i];
			if (!c.iIndex)
				continue;
			TBuf8<80> l;
			l.AppendNum(c.iIndex);
			l.Append(',');
			l.AppendNum(c.iMt ? 1 : 0);
			l.Append(',');
			l.AppendNum(c.iState);
			l.Append(_L8(",0,"));
			l.AppendNum(c.iMpty ? 1 : 0);
			l.Append(_L8(",\""));
			l.Append(c.iNumber);
			l.Append(_L8("\",129"));
			aTo.Line(l);
			}
		}
	TInt Count(TInt aState) const
		{
		TInt n = 0;
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			n += iCalls[i].iIndex && (aState < 0 || iCalls[i].iState == aState);
		return n;
		}
private:
	TPheCall* At(TInt aIndex)
		{
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			if (aIndex > 0 && iCalls[i].iIndex == aIndex)
				return &iCalls[i];
		return NULL;
		}
	TInt Add(TInt aState, TBool aMt, const TDesC8& aNumber)
		{
		TInt index = 1;
		while (At(index))
			++index;
		if (index > TPheCalls::KMax)
			return KErrInUse;
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			if (!iCalls[i].iIndex)
				{
				iCalls[i].iIndex = index;
				iCalls[i].iState = aState;
				iCalls[i].iMt = aMt;
				iCalls[i].iMpty = iCalls[i].iSeen = EFalse;
				iCalls[i].iNumber.Copy(aNumber.Left(TPheCall::KNumber));
				break;
				}
		return KErrNone;
		}
	void Move(TInt aFrom, TInt aTo)
		{
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			if (iCalls[i].iIndex && iCalls[i].iState == aFrom)
				iCalls[i].iState = aTo;
		}
	void Mark() { for (TInt i = 0; i < TPheCalls::KMax; ++i) iCalls[i].iSeen = EFalse; }
	void MoveMarked(TInt aFrom, TInt aTo)						// a call moves only once
		{
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			if (iCalls[i].iIndex && !iCalls[i].iSeen && iCalls[i].iState == aFrom)
				{
				iCalls[i].iState = aTo;
				iCalls[i].iSeen = ETrue;
				}
		}
	void End(TInt aState)
		{
		for (TInt i = 0; i < TPheCalls::KMax; ++i)
			if (iCalls[i].iIndex && iCalls[i].iState == aState)
				iCalls[i].iIndex = 0;
		}
	void TakeNext()
		{
		if (Count(TPheCall::EWaiting))
			Move(TPheCall::EWaiting, TPheCall::EActive);
		else
			Move(TPheCall::EHeld, TPheCall::EActive);
		}
	void Settle()												// a conference of one is a plain call; a waiting call alone rings
		{
		TInt n[2] = { 0, 0 }, i;
		for (i = 0; i < TPheCalls::KMax; ++i)
			if (iCalls[i].iIndex && iCalls[i].iMpty)
				++n[iCalls[i].iState == TPheCall::EHeld];
		for (i = 0; i < TPheCalls::KMax; ++i)
			if (iCalls[i].iIndex && iCalls[i].iMpty && n[iCalls[i].iState == TPheCall::EHeld] < 2)
				iCalls[i].iMpty = EFalse;
		if (Count(-1) == Count(TPheCall::EWaiting))
			Move(TPheCall::EWaiting, TPheCall::EIncoming);
		}
	TPheCall iCalls[TPheCalls::KMax];
	};

#endif

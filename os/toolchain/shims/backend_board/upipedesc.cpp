/* PHOREPOC COPY of the 2010 ossrv backend/src/corebackend/upipedesc.cpp (EPL-1.0, kept as is): two changes in CPipeWriteDesc::DoWrite
 * (a write to a pipe with no reader reports KErrDied, so errno is EPIPE; and SIGPIPE ends a program that never set up
 * signals, its default action). The mirror stays pristine.
 *
 * Copyright (c) 2005-2009 Nokia Corporation and/or its subsidiary(-ies).
 * All rights reserved.
 * This component and the accompanying materials are made available
 * under the terms of "Eclipse Public License v1.0"
 * which accompanies this distribution, and is available
 * at the URL "http://www.eclipse.org/legal/epl-v10.html".
 *
 * Initial Contributors:
 * Nokia Corporation - initial contribution.
 *
 * Contributors:
 * Description:
 * Name        : UPIPEDESC.CPP
 * Description : Contains the source for the pipe descriptor classes 
 * 
 */



#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <rpipe.h>
#include <signal.h>
#include "fdesc.h"

TInt CPipeDescBase::Fcntl(TUint anArg, TUint aCmd)
	{
	TInt ret = KErrNone;
    TUint  accessMode = iFcntlFlag & O_ACCMODE;
    TUint  statusFlag = O_NONBLOCK | O_APPEND| O_SYNC; //Looks like we only support O_NONBLOCK

	// F_DUPFD is handled before this method is reached
	switch (aCmd)
		{
	case F_SETFL:
	    iFcntlFlag = accessMode|(anArg & statusFlag); //preserve the access mode flags
		break;
	case F_GETFL:
		ret = iFcntlFlag;
		break;
	case F_SETFD:
		if(anArg & FD_CLOEXEC)
			iFdAttrib |= KCloseonExec;
		else
			iFdAttrib &= ~KCloseonExec;
		break;
	case F_GETFD:
		if (iFdAttrib & KCloseonExec)
			{
			ret = FD_CLOEXEC;
			}
		break;
		}

	return ret;
	}


TInt CPipeDescBase::FStat(struct stat *st)
	{
	// I am a fifo about which little is known
	st->st_mode = S_IFIFO;
	st->st_blksize = 0;
	return KErrNone;
	}

void CPipeDescBase::Ioctl(int /* aCmd */, void* /* aParam */, TRequestStatus& aStatus)
	{
	// return if it is an invalid fd - Do I need this?
	if (iFdAttrib & KInvalidFd)
		{
		Complete(aStatus, KErrBadHandle);
		return;
		}

	Complete(aStatus, KErrNotSupported);
	}

TInt CPipeDescBase::FinalClose()
	{
	iHandle.Close();
	return KErrNone;
	}


void CPipeReadDesc::Read(TDes8& aDesc, TRequestStatus& aStatus)
	{
	// return if it is an invalid fd - Do I need this?
	if (iFdAttrib & KInvalidFd)
		{
		Complete(aStatus, KErrBadHandle);
		return;
		}

	//Acquire the Lock before read and release it later
	Complete(aStatus, DoRead(aDesc));
	}

TInt CPipeReadDesc::DoRead(TDes8& aDesc)
	{
	TInt err = KErrNone;

	if (iFcntlFlag & O_NONBLOCK)
		{
		err = iHandle.Read(aDesc, aDesc.MaxLength());
		if (err == 0 || err == KErrUnderflow || err == KErrNotReady)
			{
			err = KErrWouldBlock;
			}
		}
	else
		{
		err = iHandle.ReadBlocking(aDesc, aDesc.MaxLength());
		if (err == KErrNotReady)
			{
			err = 0;
			}
		}

	return err;
	}

void CPipeReadDesc::Write(TDes8& /*aDesc*/, TRequestStatus& aStatus)
	{
	// Write on a RD_ONLY handle
	Complete(aStatus, KErrBadHandle);
	}

TInt CPipeReadDesc::Poll(TUint aEvents)
	{
	if (aEvents & EReadyForWriting && !(aEvents & EReadyForReading) &&  !(aEvents & EAnyException))
		{
		return KErrNotSupported;
		}
	if (iHandle.Size() > 0)
		return aEvents & EReadyForReading;
	// Phorepoc: an empty pipe that nobody writes to any more is at its end. POSIX: that is "readable", read() returns 0 at once. It was reported as
	// an exception only, so a program that waited for input alone never saw the end when the writer was done before the first select().
	TBuf8<1> dummy;
	if (iHandle.Read(dummy, 0) == KErrNotReady)
		return aEvents & (EReadyForReading | EAnyException);
	return 0;
	}

TInt CPipeReadDesc::NotifyActivity(TUint aEvents, TRequestStatus& aRequest, TTimeIntervalMicroSeconds32 /*timeout = 0*/)
	{
	if (aEvents & EReadyForWriting && !(aEvents & EReadyForReading) &&  !(aEvents & EAnyException))
		{
		return KErrNotSupported;
		}

	// Even if aEvents includes EAnyException, I will register for DataAvailable.
	// If aRequest.Int() is not KErrNone, I will mark this fd as set in exceptfds.
	// Else ignore.
	iHandle.NotifyDataAvailable(aRequest);
	return KErrNone;
	}

// -----------------------------------------------------------------------------
// CPipeDescBase::TweakReadyEvents
// Prepares the pipe specific output events
// -----------------------------------------------------------------------------
//
TInt CPipeReadDesc::TweakReadyEvents(TInt errval)
    {
    TInt returnEvents = 0;
    // This file descriptor is pipe-like 
    if( errval >= KErrNone )
        {
        returnEvents |= EReadyForReading;
        }
    else
        {
        returnEvents |= EReadyForReading | EAnyException;	// Phorepoc: the end of the pipe, see Poll()
        }
    return returnEvents;
    }
	
void CPipeReadDesc::CancelNotify()
	{
	iHandle.CancelDataAvailable();
	}

void CPipeWriteDesc::Write(TDes8& aDesc, TRequestStatus& aStatus)
	{
	// return if it is an invalid fd - Do I need this?
	if (iFdAttrib & KInvalidFd)
		{
		Complete(aStatus, KErrBadHandle);
		return;
		}

	// Acquire the Lock before write and release it later
	Complete(aStatus, DoWrite(aDesc));
	}

TInt CPipeWriteDesc::DoWrite(TDes8& aDesc)
	{
	TInt err = KErrNone;
	TInt sz = aDesc.Length();
	TInt size = 0;
	if (iFcntlFlag & O_NONBLOCK)
		{
		if (aDesc.Length() > iHandle.MaxSize())
			{
			sz = iHandle.MaxSize() - iHandle.Size();
			if (sz == 0)
				{
				// no space in pipe. Attempt to write 1 byte
				sz = 1;
				}
			}

		err = iHandle.Write(aDesc, sz);
		if (err == KErrOverflow)
			{
			err = KErrWouldBlock;
			}
		size = err;
		}
	else
		{
		TPtrC8 ptr(aDesc);
		TInt len;

		do
			{
			len = sz;
			if (len > iHandle.MaxSize())
				{
				len = iHandle.MaxSize();
				}

			err = iHandle.Write(ptr, len);
			if (err == KErrOverflow)
				{
				TRequestStatus req = KRequestPending;
				iHandle.NotifySpaceAvailable(len, req);
				User::WaitForRequest(req);
				err = iHandle.Write(ptr, len);
				}

			if (err < 0)
				{
				size = err;
				break;
				}

			/* err is the number of bytes actually written into the pipe */
			sz -= err;
			if (sz)
				{
				ptr.Set( ptr.Mid(err));
				}
			size +=err;
			} while (sz);
		}

	// Phorepoc: RPipe::Write returns KErrNotReady when the pipe has no reader (dpipe.cpp). The caller maps the result with
	// MapError, which has no translation for -18 and reports errno 142 ("unknown error"), so zsh saw "write error: unknown
	// error: 142" and never got EPIPE. KErrDied maps to EPIPE (utilityfuns.cpp EPOCtoERRNO). The SIGPIPE below stays as it was.
	if (err == KErrNotReady)
		size = KErrDied;
#ifdef SYMBIAN_OE_POSIX_SIGNALS
	if(err == KErrNotReady)
		{
		TInt lErrno = 0;
		// Phorepoc: P.I.P.S. starts its signal thread only when the program first calls a signal function
		// (InitSignalHandler, handlesms.cpp); until then raise() fails with ENOTSUP and SIGPIPE was lost, so a writer
		// whose reader had gone carried on forever (`yes | head`, `tr < /dev/zero | head`: sbase relies on SIGPIPE).
		// Such a program never installed a handler, so SIGPIPE has its default action, as CallDefaultHandler has it:
		// the process ends. The exit status is the shell's for a death by SIGPIPE.
		if (Backend()->raise(SIGPIPE,lErrno) < 0 && lErrno == ENOTSUP)
			Backend()->Exit(128 + SIGPIPE);
		}
#endif
	return size;
	}


void CPipeWriteDesc::Read(TDes8& /*aDesc*/, TRequestStatus& aStatus)
	{
	// Read on a WR_ONLY handle
	Complete(aStatus, KErrBadHandle);
	}

TInt CPipeWriteDesc::Poll(TUint aEvents)
	{
	if (aEvents & EReadyForReading && !(aEvents & EReadyForWriting) &&  !(aEvents & EAnyException))
		{
		return KErrNotSupported;
		}

	const TBool space = iHandle.MaxSize() > iHandle.Size();
	// Phorepoc: a pipe that nobody reads any more is "writable" as well (write() fails at once with EPIPE), and one with a reader and space is
	// writable also for a program that asks about exceptions in the same call
	if (!space || (aEvents & EAnyException))
		{
		TBuf8<1> dummy;
		if (iHandle.Write(dummy, 0) == KErrNotReady)
			return aEvents & (EReadyForWriting | EAnyException);
		}
	return space ? aEvents & EReadyForWriting : 0;
	}

TInt CPipeWriteDesc::NotifyActivity(TUint aEvents, TRequestStatus& aRequest, TTimeIntervalMicroSeconds32 /*timeout = 0*/)
	{
	if (aEvents & EReadyForReading && !(aEvents & EReadyForWriting) &&  !(aEvents & EAnyException))
		{
		return KErrNotSupported;
		}

	// Even if aEvents is EAnyException, I will register for SpaceAvailable.
	// If aRequest.Int() is not KErrNone, I will mark this fd as set in exceptfds.
	// Else ignore.

	/* I wait for the pipe to be empty. Am I bad? */
	iHandle.NotifySpaceAvailable(iHandle.MaxSize(), aRequest);
	return KErrNone;
	}

// -----------------------------------------------------------------------------
// CPipeWriteDesc::TweakReadyEvents
// Prepares the pipe specific output events
// -----------------------------------------------------------------------------
//
TInt CPipeWriteDesc::TweakReadyEvents(TInt errval)
    {
    TInt returnEvents = 0;
    // This file descriptor is pipe-like 
    if( errval >= KErrNone )
        {        
        returnEvents |= EReadyForWriting;
        }
    else
        {
        returnEvents |= EReadyForWriting | EAnyException;	// Phorepoc: no reader any more, see Poll()
        }
    return returnEvents;
    }
	
void CPipeWriteDesc::CancelNotify()
	{
	iHandle.CancelSpaceAvailable();
	}


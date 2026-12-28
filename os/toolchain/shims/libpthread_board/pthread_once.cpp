// Copyright (c) 2005-2009 Nokia Corporation and/or its subsidiary(-ies).
// All rights reserved.
// This component and the accompanying materials are made available
// under the terms of the Eclipse Public License v2.0, available at
// https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
// section 7 of the Eclipse Public License v1.0).
// This Source Code may also be made available under the following Secondary
// Licenses when the conditions for such availability set forth in the Eclipse
// Public License, v. 2.0 are satisfied: GNU General Public License, version 2
// or later.
//
// Initial Contributors:
// Nokia Corporation - initial contribution.
//
// Contributors:
// The Phorepoc Authors - one state per control word in place of one lock for the whole process.
//
// Description:
// Name        : pthread_once.cpp
// Part of     : pthread
// Interface   : POSIX, pthread
// POSIX implementation of mutexes on Symbian
// Version     :
//



#include "mutextypes.h"

#include <e32atomics.h>

// Each control word has its own state. The routine used to run under a lock that every control word of the process shared: one that waited for a
// thread which called pthread_once() itself never returned (std::async(...).get()), and one that ended with an exception left the lock taken.
namespace
{
class TOnce
    {
public:
    TOnce(pthread_once_t* aControl) : iControl((TUint32*)aControl), iTo(_ENotDone) {}
    ~TOnce() { __e32_atomic_store_rel32(iControl, iTo); }           // after an exception: not done, the next caller tries again
    void Done() { iTo = _EDone; }
private:
    TUint32* iControl;
    TUint32 iTo;
    };
}

EXPORT_C int pthread_once(pthread_once_t * once_control,
                          thread_init_routine init_routine)
{
    if(!once_control || !init_routine)
    {
        return EINVAL;
    }

    for(;;)
    {
        TUint32 state = __e32_atomic_load_acq32(once_control);
        if (state == _EDone)
        {
            return 0;
        }
        if (state == _ENotDone && __e32_atomic_cas_ord32(once_control, &state, _EDoing))
        {
            TOnce once(once_control);
#ifdef __LEAVE_EQUALS_THROW__
            init_routine();
#else
            TRAPD(err, init_routine());                             // a leave jumps over the destructor here
            if (err != KErrNone)
            {
                __e32_atomic_store_rel32(once_control, _ENotDone);
                User::Leave(err);
            }
#endif
            once.Done();
            return 0;
        }
        if (state == _EDoing)
        {
            User::AfterHighRes(500);                                // another thread runs it
        }
    }
}

// End of File

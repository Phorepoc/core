// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// Phorepoc: a wait dialog of the Music player that can be told that its owner is gone.
//
// A CAknWaitDialog stays on the screen for at least 1.5 s, also after ProcessFinishedL(), and at its end it writes NULL to the pointer of its
// owner. The player deletes such owners earlier: the first of three notes that follow each other, or an editor that closes after "Saving".
// The write went into freed memory, which by then could belong to the animation of a newer note: "Program closed: Music player".
#ifndef MPXOWNEDWAITDIALOG_H
#define MPXOWNEDWAITDIALOG_H

#include <AknWaitDialog.h>

NONSHARABLE_CLASS( CMPXOwnedWaitDialog ) : public CAknWaitDialog
    {
public:
    CMPXOwnedWaitDialog( CAknWaitDialog** aOwner, TBool aVisibilityDelayOff )
        : CAknWaitDialog( ( CEikDialog** )NULL, aVisibilityDelayOff ), iOwner( aOwner )
        {
        }

    ~CMPXOwnedWaitDialog()
        {
        if ( iOwner )
            {
            *iOwner = NULL;
            }
        }

    // aDialog must have been made as a CMPXOwnedWaitDialog
    static void Forget( CAknWaitDialog* aDialog )
        {
        static_cast<CMPXOwnedWaitDialog*>( aDialog )->iOwner = NULL;
        }

private:
    CAknWaitDialog** iOwner;
    };

#endif // MPXOWNEDWAITDIALOG_H

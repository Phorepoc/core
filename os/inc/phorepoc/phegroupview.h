// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phegroupview.h -- the live picture of another program's window group, drawn by ALFRED. For a task switcher or a desktop that shows running
// programs in windows of its own.
//
// ALFRED keeps the drawing commands of every window, also of covered ones, so it draws a group's picture without the program's help.
// NextPicture() is the receipt for the picture before it: ALFRED draws a group only while a request waits. A slow client costs no drawing, and a
// program that does nothing causes none.
#ifndef PHEGROUPVIEW_H
#define PHEGROUPVIEW_H

#include <e32std.h>

/// TPheGroupPicture::iFlags
enum TPheGroupFlags
	{
	EPheGroupGone = 1		///< the group no longer exists; the subscription has ended
	};

/// One picture of a window group
struct TPheGroupPicture
	{
	TInt iWindowGroupId;	///< RWindowGroup::Identifier()
	/// CFbsBitmap handle (EColor16MAP: 32 bits, premultiplied alpha), 0 = none. A group has two bitmaps that take turns: Duplicate() each once and keep both. The one named
	/// here is not written to until the next NextPicture().
	TInt iBitmap;
	TInt iSerial;			///< counts the pictures of this group from 1
	TSize iSize;			///< in pixels
	TRect iChanged;			///< what differs from the group's picture before this one
	TUint iFlags;			///< TPheGroupFlags
	};

/// A session with ALFRED. Needs ReadUserData and SwEvent: the client sees what other programs show. One thread only.
class RPheGroupView : public RSessionBase
	{
public:
	RPheGroupView() : iReply(NULL, 0) {}
	/// KErrNotSupported: ALFRED does not draw this display
	IMPORT_C TInt Connect();
	/// The group may appear later. KErrAlreadyExists: subscribed already
	IMPORT_C TInt Subscribe(TInt aWindowGroupId);
	IMPORT_C TInt Unsubscribe(TInt aWindowGroupId);
	/// Completes with the next subscribed group whose picture changed. One request at a time
	IMPORT_C void NextPicture(TPheGroupPicture& aPicture, TRequestStatus& aStatus);
	IMPORT_C void CancelNextPicture();
	/// Completes when the group is on the display (aOnScreen) or no longer on it, after the frame that shows it so. For a clean change between
	/// "this program draws the group's picture" and "ALFRED shows the group itself". At once if it is so already. One request at a time
	IMPORT_C void NotifyOnScreen(TInt aWindowGroupId, TBool aOnScreen, TRequestStatus& aStatus);
	IMPORT_C void CancelNotifyOnScreen();
private:
	TPtr8 iReply;			// the request in flight writes through it
	};

#endif

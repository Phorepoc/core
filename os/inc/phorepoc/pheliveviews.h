// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheliveviews.h -- the live pictures of several applications for the cards of a task switcher: an active object over phegroupview.h. Without ALFRED
// there are none, and the switcher shows what it showed before (a snapshot, the icon). Needs ReadUserData and SwEvent. Library: phegroupview.lib
#ifndef PHELIVEVIEWS_H
#define PHELIVEVIEWS_H

#include <e32base.h>
#include <phorepoc/phegroupview.h>

class CFbsBitmap;

class MPheLiveViewObserver
	{
public:
	/// Picture(aWgId) is new; aChanged: what differs from the picture before it
	virtual void LiveViewChanged( TInt aWgId, const TRect& aChanged ) = 0;
	};

NONSHARABLE_CLASS( CPheLiveViews ) : public CActive
	{
public:
	IMPORT_C static CPheLiveViews* NewL( MPheLiveViewObserver& aObserver );
	IMPORT_C ~CPheLiveViews();
	/// The applications on the cards. Those of the last call that are not in it any more are given back
	IMPORT_C void Show( const RArray<TInt>& aWgIds );
	/// The switcher left the display: ALFRED draws nothing for it any more
	IMPORT_C void Stop();
	/// The last picture of an application in the size of the display, NULL = none yet. Valid until the next event of this object
	IMPORT_C const CFbsBitmap* Picture( TInt aWgId ) const;
	/// Draws the changed part of a picture into its card (EColor16MU), each pixel the mean of those it stands for
	IMPORT_C static void Scale( CFbsBitmap& aCard, const CFbsBitmap& aPicture, const TRect& aChanged );

private:
	struct TView
		{
		TInt iWgId;
		CFbsBitmap* iBitmaps[2];	// they take turns
		TInt iLast;					// the one with the last picture, -1 = none yet
		TUint32 iTime;				// NTickCount of it
		};
	CPheLiveViews( MPheLiveViewObserver& aObserver );
	void ConstructL();
	void RunL();
	void DoCancel();
	TInt Find( TInt aWgId ) const;
	void Drop( TInt aIndex );
	TBool Take( TView& aView, TInt aHandle );
	void Next();

private:
	MPheLiveViewObserver& iObserver;
	RPheGroupView iSession;
	RTimer iTimer;
	RArray<TView> iViews;
	TPheGroupPicture iPicture;
	TBool iConnected;
	TBool iPause;					// the timer runs, not a request
	};

#endif

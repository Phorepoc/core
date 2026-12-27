// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheliveviews.cpp -- phorepoc/pheliveviews.h
#include <fbs.h>
#include <e32debug.h>
#include <phorepoc/pheliveviews.h>

// An application that draws as fast as it can does not get more than 30 pictures per second on its card
const TInt KMinMs = 33;

EXPORT_C CPheLiveViews* CPheLiveViews::NewL( MPheLiveViewObserver& aObserver )
	{
	CPheLiveViews* self = new (ELeave) CPheLiveViews( aObserver );
	CleanupStack::PushL( self );
	self->ConstructL();
	CleanupStack::Pop( self );
	return self;
	}

// (low priority: the finger and the switcher's own drawing come first)
CPheLiveViews::CPheLiveViews( MPheLiveViewObserver& aObserver ) : CActive( EPriorityLow ), iObserver( aObserver )
	{
	CActiveScheduler::Add( this );
	}

void CPheLiveViews::ConstructL()
	{
	User::LeaveIfError( iTimer.CreateLocal() );
	}

EXPORT_C CPheLiveViews::~CPheLiveViews()
	{
	Stop();
	iTimer.Close();
	iViews.Close();
	}

EXPORT_C void CPheLiveViews::Show( const RArray<TInt>& aWgIds )
	{
	if ( !iConnected )
		{
		if ( iSession.Connect() != KErrNone )
			return;				// no ALFRED on this display
		iConnected = ETrue;
		}
	for ( TInt i = iViews.Count() - 1; i >= 0; --i )
		if ( aWgIds.Find( iViews[i].iWgId ) == KErrNotFound )
			{
			iSession.Unsubscribe( iViews[i].iWgId );
			Drop( i );
			}
	for ( TInt i = 0; i < aWgIds.Count(); ++i )
		{
		if ( Find( aWgIds[i] ) != KErrNotFound )
			continue;
		TView view;
		view.iWgId = aWgIds[i];
		view.iBitmaps[0] = view.iBitmaps[1] = NULL;
		view.iLast = -1;
		view.iTime = 0;
		if ( iViews.Append( view ) != KErrNone )
			break;
		if ( iSession.Subscribe( view.iWgId ) != KErrNone )
			Drop( iViews.Count() - 1 );
		}
	if ( !IsActive() && iViews.Count() )
		Next();
	}

EXPORT_C void CPheLiveViews::Stop()
	{
	Cancel();
	while ( iViews.Count() )
		Drop( iViews.Count() - 1 );
	if ( iConnected )
		iSession.Close();
	iConnected = EFalse;
	}

EXPORT_C const CFbsBitmap* CPheLiveViews::Picture( TInt aWgId ) const
	{
	const TInt i = Find( aWgId );
	return i == KErrNotFound || iViews[i].iLast < 0 ? NULL : iViews[i].iBitmaps[iViews[i].iLast];
	}

void CPheLiveViews::Next()
	{
	iPause = EFalse;
	iSession.NextPicture( iPicture, iStatus );
	SetActive();
	}

void CPheLiveViews::RunL()
	{
	if ( iPause )
		{
		Next();
		return;
		}
	if ( iStatus.Int() != KErrNone )
		{
		RDebug::Printf( "PH: [liveviews] ended with %d", iStatus.Int() );
		Stop();					// the next Show() tries again
		return;
		}
	const TInt i = Find( iPicture.iWindowGroupId );
	TInt wait = 0;
	if ( i != KErrNotFound )
		{
		if ( iPicture.iFlags & EPheGroupGone )
			Drop( i );			// (its card goes with the notice of the task list)
		else if ( Take( iViews[i], iPicture.iBitmap ) )
			{
			const TUint32 now = User::NTickCount();
			const TUint32 since = now - iViews[i].iTime;
			if ( iViews[i].iTime && since < static_cast<TUint32>( KMinMs ) )
				wait = KMinMs - since;
			iViews[i].iTime = now + wait;
			iObserver.LiveViewChanged( iPicture.iWindowGroupId, iPicture.iChanged );
			}
		}
	if ( IsActive() || !iConnected || !iViews.Count() )
		return;
	if ( !wait )
		{
		Next();
		return;
		}
	iPause = ETrue;
	iTimer.After( iStatus, wait * 1000 );
	SetActive();
	}

EXPORT_C void CPheLiveViews::Scale( CFbsBitmap& aCard, const CFbsBitmap& aPicture, const TRect& aChanged )
	{
	const TSize to = aCard.SizeInPixels();
	const TSize from = aPicture.SizeInPixels();
	TRect part( aChanged );
	part.Intersection( TRect( from ) );
	if ( part.IsEmpty() || to.iWidth <= 0 || to.iHeight <= 0 )
		return;
	// the card's pixels that stand for a changed one
	const TInt left = part.iTl.iX * to.iWidth / from.iWidth;
	const TInt top = part.iTl.iY * to.iHeight / from.iHeight;
	const TInt right = Min( to.iWidth, ( part.iBr.iX * to.iWidth + from.iWidth - 1 ) / from.iWidth );
	const TInt bottom = Min( to.iHeight, ( part.iBr.iY * to.iHeight + from.iHeight - 1 ) / from.iHeight );
	const TInt KMaxBox = 16;		// (the sums of 256 pixels fit into 16 bits)
	aPicture.BeginDataAccess();
	aCard.BeginDataAccess();
	const TUint8* source = reinterpret_cast<const TUint8*>( aPicture.DataAddress() );
	TUint8* target = reinterpret_cast<TUint8*>( aCard.DataAddress() );
	const TInt sourceStride = aPicture.DataStride();
	const TInt targetStride = aCard.DataStride();
	for ( TInt y = top; y < bottom; ++y )
		{
		const TInt y0 = y * from.iHeight / to.iHeight;
		const TInt y1 = Min( y0 + KMaxBox, Max( y0 + 1, ( y + 1 ) * from.iHeight / to.iHeight ) );
		TUint32* out = reinterpret_cast<TUint32*>( target + y * targetStride );
		for ( TInt x = left; x < right; ++x )
			{
			const TInt x0 = x * from.iWidth / to.iWidth;
			const TInt x1 = Min( x0 + KMaxBox, Max( x0 + 1, ( x + 1 ) * from.iWidth / to.iWidth ) );
			TUint32 redBlue = 0;
			TUint32 green = 0;
			for ( TInt sy = y0; sy < y1; ++sy )
				{
				const TUint32* in = reinterpret_cast<const TUint32*>( source + sy * sourceStride );
				for ( TInt sx = x0; sx < x1; ++sx )
					{
					redBlue += in[sx] & 0xff00ff;
					green += ( in[sx] >> 8 ) & 0xff;
					}
				}
			const TUint32 n = ( y1 - y0 ) * ( x1 - x0 );
			out[x] = 0xff000000 | ( ( redBlue >> 16 ) / n ) << 16 | ( green / n ) << 8 | ( redBlue & 0xffff ) / n;
			}
		}
	aCard.EndDataAccess();
	aPicture.EndDataAccess( ETrue );
	}

void CPheLiveViews::DoCancel()
	{
	if ( iPause )
		iTimer.Cancel();
	else
		iSession.CancelNextPicture();
	}

TInt CPheLiveViews::Find( TInt aWgId ) const
	{
	for ( TInt i = 0; i < iViews.Count(); ++i )
		if ( iViews[i].iWgId == aWgId )
			return i;
	return KErrNotFound;
	}

void CPheLiveViews::Drop( TInt aIndex )
	{
	delete iViews[aIndex].iBitmaps[0];
	delete iViews[aIndex].iBitmaps[1];
	iViews.Remove( aIndex );
	}

// each of ALFRED's two bitmaps of a group is opened once
TBool CPheLiveViews::Take( TView& aView, TInt aHandle )
	{
	for ( TInt i = 0; i < 2; ++i )
		if ( aView.iBitmaps[i] && aView.iBitmaps[i]->Handle() == aHandle )
			{
			aView.iLast = i;
			return ETrue;
			}
	CFbsBitmap* bitmap = new CFbsBitmap;
	if ( !bitmap || bitmap->Duplicate( aHandle ) != KErrNone )
		{
		delete bitmap;
		return EFalse;
		}
	// a third handle: the display turned and ALFRED made new ones; the older one goes
	delete aView.iBitmaps[0];
	aView.iBitmaps[0] = aView.iBitmaps[1];
	aView.iBitmaps[1] = bitmap;
	aView.iLast = 1;
	return ETrue;
	}

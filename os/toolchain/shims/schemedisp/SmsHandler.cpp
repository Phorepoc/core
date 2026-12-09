// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// SmsHandler.cpp -- sms: URLs for the Scheme Dispatcher (see SmsHandler.h).

#include "SmsHandler.h"
#include <sendui.h>				// CSendUi
#include <SendUiConsts.h>		// KSenduiMtmSmsUid
#include <CMessageData.h>
#include <escapeutils.h>		// EscapeUtils
#include <utf.h>				// CnvUtfConverter
#include <txtrich.h>			// CRichText
#include <eikenv.h>				// CEikonEnv

_LIT( KSmsScheme, "sms:" );
_LIT( KBodyField, "body=" );

CSmsHandler* CSmsHandler::NewL( const TDesC& aUrl )
	{
	CSmsHandler* self = new( ELeave ) CSmsHandler();
	CleanupStack::PushL( self );
	self->ConstructL( aUrl );
	CleanupStack::Pop( self );
	return self;
	}

CSmsHandler::CSmsHandler() : CBaseHandler()
	{
	}

CSmsHandler::~CSmsHandler()
	{
	}

void CSmsHandler::ConstructL( const TDesC& aUrl )
	{
	BaseConstructL( aUrl );
	}

// standalone: the Scheme app takes the URL and hands it back to HandleUrlEmbeddedL (as for tel:)
void CSmsHandler::HandleUrlStandaloneL()
	{
	LaunchSchemeAppWithCommandLineL();
	}

void CSmsHandler::HandleUrlEmbeddedL()
	{
	TPtrC rest;
	TRAPD( err, rest.Set( RemoveSchemeFromUrlL( KSmsScheme ) ) );
	if ( err == KErrNone )
		{
		TRAP( err, SendL( rest ) );
		}
	NotifyClient();
	ErrorHandlerL( err );
	}

// "<number>[,<number>...][?body=<text>[&...]]" -> the SMS editor with the recipients and the body
void CSmsHandler::SendL( const TDesC& aRest )
	{
	const TInt query = aRest.Locate( '?' );
	// (both arms TPtrC: "? aRest : aRest.Left()" makes the conditional a sliced TDesC copy -- a header without its pointer)
	TPtrC numbers( query == KErrNotFound ? TPtrC( aRest ) : aRest.Left( query ) );
	TPtrC body( KNullDesC );
	if ( query != KErrNotFound )
		{
		TPtrC q( aRest.Mid( query + 1 ) );
		while ( q.Length() )
			{
			const TInt amp = q.Locate( '&' );
			TPtrC field( amp == KErrNotFound ? q : q.Left( amp ) );
			if ( field.Length() >= KBodyField().Length() && field.Left( KBodyField().Length() ).CompareF( KBodyField ) == 0 )
				{
				body.Set( field.Mid( KBodyField().Length() ) );
				}
			q.Set( amp == KErrNotFound ? TPtrC() : q.Mid( amp + 1 ) );
			}
		}

	CMessageData* data = CMessageData::NewLC();
	HBufC* decoded = DecodeLC( numbers, EFalse );	// a '+' in a number is the international prefix
	TPtrC list( *decoded );
	while ( list.Length() )
		{
		const TInt comma = list.Locate( ',' );
		TPtrC number( comma == KErrNotFound ? list : list.Left( comma ) );
		if ( number.Length() )
			{
			data->AppendToAddressL( number );
			}
		list.Set( comma == KErrNotFound ? TPtrC() : list.Mid( comma + 1 ) );
		}
	CleanupStack::PopAndDestroy( decoded );

	if ( body.Length() )
		{
		HBufC* text = DecodeLC( body, ETrue );
		CRichText* rich = CRichText::NewL( CEikonEnv::Static()->SystemParaFormatLayerL(),
		                                   CEikonEnv::Static()->SystemCharFormatLayerL() );
		CleanupStack::PushL( rich );
		rich->InsertL( 0, *text );
		data->SetBodyTextL( rich );
		CleanupStack::PopAndDestroy( 2, text );	// rich, text
		}

	CSendUi* sendUi = CSendUi::NewLC();
	sendUi->CreateAndSendMessageL( KSenduiMtmSmsUid, data, KNullUid, EFalse );
	CleanupStack::PopAndDestroy( 2, data );	// sendUi, data
	}

HBufC* CSmsHandler::DecodeLC( const TDesC& aText, TBool aPlusIsSpace )
	{
	HBufC8* utf8 = HBufC8::NewLC( aText.Length() );
	TPtr8 p( utf8->Des() );
	for ( TInt i = 0; i < aText.Length(); ++i )
		{
		p.Append( aPlusIsSpace && aText[i] == '+' ? TChar( ' ' ) : TChar( aText[i] & 0xff ) );
		}
	HBufC8* raw = EscapeUtils::EscapeDecodeL( *utf8 );
	CleanupStack::PopAndDestroy( utf8 );
	CleanupStack::PushL( raw );
	HBufC* text = CnvUtfConverter::ConvertToUnicodeFromUtf8L( *raw );
	CleanupStack::PopAndDestroy( raw );
	CleanupStack::PushL( text );
	return text;
	}

void CSmsHandler::NotifyClient()
	{
	if ( iSchemeDoc )
		{
		iSchemeDoc->HandleServerAppExit( KErrNone );
		}
	}

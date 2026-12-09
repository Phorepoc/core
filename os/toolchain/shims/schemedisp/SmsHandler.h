// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// SmsHandler.h -- the Scheme Dispatcher's handler for sms: URLs (RFC 5724: sms:<number>[,<number>...][?body=<text>]).
// The release's dispatcher (101f8531.rss) handles tel:, mailto:, mms: ... but no sms:, so a Qt app's
// Qt.openUrlExternally("sms:...") (QtGui's CSchemeHandler path) found no plug-in and failed with KErrNotFound.
// Like CTelHandler: standalone = the Scheme app (Services) with the URL; embedded = the SMS editor through SendUi with
// the recipients and the body filled in.

#ifndef SMS_HANDLER_H
#define SMS_HANDLER_H

#include "BaseHandler.h"

class CSmsHandler : public CBaseHandler
	{
public:
	static CSmsHandler* NewL( const TDesC& aUrl );
	virtual ~CSmsHandler();

private:	// from CBaseHandler
	void HandleUrlEmbeddedL();
	void HandleUrlStandaloneL();

private:
	CSmsHandler();
	void ConstructL( const TDesC& aUrl );
	void SendL( const TDesC& aRest );
	static HBufC* DecodeLC( const TDesC& aText, TBool aPlusIsSpace );	// %xx escapes (UTF-8) [and '+' = space: the body] -> the text
	void NotifyClient();
	};

#endif // SMS_HANDLER_H

/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef REVIEW_SERVER_H
#define REVIEW_SERVER_H


#include <Message.h>
#include <Messenger.h>
#include <String.h>


/*!	One call to R5's review server
	(github.com/r5-operating-system/appsolutely-reviews). \c request holds
	the fields of the JSON object: strings, int32s and bools; several
	strings under one name are an array.
*/
struct ReviewCall {
								ReviewCall(const char* path = "");

			BString				path;
				// after "/__api/v2/"
			BMessage			request;
			bool				signedIn;
				// send the session of this computer (ReviewAccount)
			BString				token;
				// or this one, while signing in
			BString				document;
				// the usage conditions with this code are fetched instead
			bool				wantBody;
				// the answer holds the text as it came, too
};


/*!	The connection to the review server. HaikuDepot's WebAppInterface is
	not used for it: that writes requests and headers, so also codes and
	sessions, to the trace log, and follows redirects. This one logs only
	the path and the outcome, never follows a redirect, and talks https
	only (http to this computer itself, for tests).

	The answer has "status" (B_OK when the server answered), "code" (0, or
	one of WebAppInterface's ERROR_CODE_ numbers), "field" and "why" of the
	first validation failure, "result", and "body" when asked for.
*/
class ReviewServer {
public:
			// Waits for the server; \a envelope is the JSON as it came.
	static	status_t			Call(const ReviewCall& call, BMessage& envelope,
									BString* body = NULL);

			// Does it on a thread of its own; a copy of \a answer with the
			// fields above goes to \a target.
	static	status_t			Start(const ReviewCall& call, const BMessenger& target,
									const BMessage& answer);

			// Lets the calls that still run end, at most this long, before
			// the program does.
	static	void				WaitForCalls(bigtime_t timeout);

private:
	static	status_t			_Send(const ReviewCall& call, const BString& token,
									BString& body);
	static	status_t			_Thread(void* data);
	static	void				_AddAnswer(BMessage& answer, status_t status,
									const BMessage& envelope);

	static	int32				sRunning;
};


#endif // REVIEW_SERVER_H

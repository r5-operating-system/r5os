/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef REVIEW_ACCOUNT_H
#define REVIEW_ACCOUNT_H


#include <Locker.h>
#include <String.h>


/*!	The person's session on the review server. It is kept in the key store,
	under the address of the server it is for, so it never goes to another
	one. There is no password: signing in is with a code by e-mail.
*/
class ReviewAccount {
public:
			// Reads the key store, once. It can ask the person for
			// permission, so not on the store window's thread.
	static	void				Load();

			// Empty when nobody is signed in or the session is too old.
	static	BString				Token();
	static	BString				Nickname();

			// Can wait for the key store, as Load().
	static	status_t			Set(const BString& token, uint64 expiresAt,
									const BString& nickname);
				// \a expiresAt in milliseconds since 1970
	static	void				Forget(const BString& token);
				// only while it is still the session of this computer

private:
	static	status_t			_Store(const BString& secret);

	static	BLocker				sLock;
	static	BLocker				sKeyStoreLock;
	static	bool				sLoaded;
	static	BString				sToken;
	static	BString				sNickname;
	static	uint64				sExpiresAt;
};


#endif // REVIEW_ACCOUNT_H

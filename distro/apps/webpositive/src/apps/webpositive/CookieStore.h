/*
 * Copyright 2027, R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef COOKIE_STORE_H
#define COOKIE_STORE_H


#include <NetworkCookieJar.h>
#include <Path.h>


// The cookies of WebKit, which keeps them in a SQLite database. WebKit has no
// call to list them or to remove one.
class CookieStore {
public:
	static	status_t			GetPath(BPath& path);

			status_t			GetCookies(
									BPrivate::Network::BNetworkCookieJar& jar);
			status_t			RemoveCookie(
									const BPrivate::Network::BNetworkCookie&
										cookie);
};


#endif // COOKIE_STORE_H

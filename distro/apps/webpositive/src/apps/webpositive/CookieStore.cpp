/*
 * Copyright 2027, R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CookieStore.h"

#include <FindDirectory.h>


// The SQLite package of the build has the library and no header. These calls are
// part of its stable interface (https://www.sqlite.org/c3ref/intro.html).
extern "C" {

struct sqlite3;
struct sqlite3_stmt;

int sqlite3_open_v2(const char* path, sqlite3** _database, int flags,
	const char* vfs);
int sqlite3_close_v2(sqlite3* database);
int sqlite3_busy_timeout(sqlite3* database, int milliseconds);
int sqlite3_prepare_v2(sqlite3* database, const char* sql, int length,
	sqlite3_stmt** _statement, const char** _tail);
int sqlite3_step(sqlite3_stmt* statement);
int sqlite3_finalize(sqlite3_stmt* statement);
int sqlite3_bind_text(sqlite3_stmt* statement, int index, const char* text,
	int length, void (*destroy)(void*));
const unsigned char* sqlite3_column_text(sqlite3_stmt* statement, int column);
int sqlite3_column_int(sqlite3_stmt* statement, int column);
int64_t sqlite3_column_int64(sqlite3_stmt* statement, int column);

}	// extern "C"

static const int kSQLiteRow = 100;
static const int kSQLiteDone = 101;
static const int kSQLiteOpenReadWrite = 2;

// How long to wait for WebKit, which can be writing a cookie.
static const int kBusyTimeout = 2000;


using BPrivate::Network::BNetworkCookie;
using BPrivate::Network::BNetworkCookieJar;


namespace {


class Statement {
public:
	Statement(const char* sql)
		:
		fDatabase(NULL),
		fStatement(NULL)
	{
		BPath path;
		if (CookieStore::GetPath(path) != B_OK)
			return;

		// This does not make the file when there is none yet.
		if (sqlite3_open_v2(path.Path(), &fDatabase, kSQLiteOpenReadWrite, NULL)
				!= 0) {
			return;
		}
		sqlite3_busy_timeout(fDatabase, kBusyTimeout);
		sqlite3_prepare_v2(fDatabase, sql, -1, &fStatement, NULL);
	}

	~Statement()
	{
		sqlite3_finalize(fStatement);
		sqlite3_close_v2(fDatabase);
	}

	bool IsValid() const
	{
		return fStatement != NULL;
	}

	// The text has to stay until the last Step().
	bool Bind(int index, const BString& text)
	{
		return sqlite3_bind_text(fStatement, index, text.String(),
			text.Length(), NULL) == 0;
	}

	int Step()
	{
		return sqlite3_step(fStatement);
	}

	const char* Text(int column)
	{
		return reinterpret_cast<const char*>(
			sqlite3_column_text(fStatement, column));
	}

	bool Bool(int column)
	{
		return sqlite3_column_int(fStatement, column) != 0;
	}

	int64 Int64(int column)
	{
		return sqlite3_column_int64(fStatement, column);
	}

private:
	sqlite3*		fDatabase;
	sqlite3_stmt*	fStatement;
};


}	// namespace


/*static*/ status_t
CookieStore::GetPath(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append("WebPositive/cookie.jar.db");
}


status_t
CookieStore::GetCookies(BNetworkCookieJar& jar)
{
	Statement statement("SELECT name, value, domain, path, expires, session, "
		"httponly, secure FROM Cookie;");
	if (!statement.IsValid())
		return B_ERROR;

	int result;
	while ((result = statement.Step()) == kSQLiteRow) {
		BNetworkCookie cookie;
		cookie.SetName(statement.Text(0));
		cookie.SetValue(statement.Text(1));
		if (cookie.SetDomain(statement.Text(2)) != B_OK)
			continue;
		cookie.SetPath(statement.Text(3));
		if (!statement.Bool(5)) {
			// in milliseconds
			cookie.SetExpirationDate((time_t)(statement.Int64(4) / 1000));
		}
		cookie.SetHttpOnly(statement.Bool(6));
		cookie.SetSecure(statement.Bool(7));
		jar.AddCookie(cookie);
	}
	return result == kSQLiteDone ? B_OK : B_ERROR;
}


status_t
CookieStore::RemoveCookie(const BNetworkCookie& cookie)
{
	// WebKit puts a dot in front of a domain that the page gave itself, and
	// BNetworkCookie takes it away.
	Statement statement("DELETE FROM Cookie WHERE name = ?1 AND path = ?2 "
		"AND (domain = ?3 OR domain = '.' || ?3);");
	if (!statement.IsValid() || !statement.Bind(1, cookie.Name())
		|| !statement.Bind(2, cookie.Path())
		|| !statement.Bind(3, cookie.Domain())) {
		return B_ERROR;
	}
	return statement.Step() == kSQLiteDone ? B_OK : B_ERROR;
}

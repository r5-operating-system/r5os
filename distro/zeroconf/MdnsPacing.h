/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * When this computer may say its names on the network again. RFC 6762
 * section 6: a record is not sent to everyone again within a second. A
 * question that comes sooner is remembered, and answered once that second is
 * over; one answer serves everyone who asked in the meantime.
 *
 * No system calls, so scripts/test-mdns-rules.cpp tests it on any computer.
 */
#ifndef R5_MDNS_PACING_H
#define R5_MDNS_PACING_H


#include <stdint.h>


class MdnsPacing {
public:
	static const int64_t kInterval = 1000000;

	MdnsPacing()
		:
		fLast(0),
		fSent(false),
		fAsked(false)
	{
	}

	void Ask()
	{
		fAsked = true;
	}

	// Nobody may find this computer any more: nothing is owed.
	void Forget()
	{
		fAsked = false;
	}

	bool IsAsked() const
	{
		return fAsked;
	}

	// True when an answer goes out now. It then counts as sent.
	bool Take(int64_t now)
	{
		if (!fAsked || (fSent && now - fLast < kInterval))
			return false;
		fAsked = false;
		fSent = true;
		fLast = now;
		return true;
	}

	// How long to wait at most, in milliseconds, with \a longest when
	// nothing is owed.
	int WaitTime(int64_t now, int longest) const
	{
		if (!fAsked)
			return longest;
		int64_t left = fSent ? fLast + kInterval - now : 0;
		if (left <= 0)
			return 0;
		int64_t wait = (left + 999) / 1000;
		return wait < longest ? (int)wait : longest;
	}

private:
	int64_t	fLast;
	bool	fSent;
	bool	fAsked;
};


#endif	// R5_MDNS_PACING_H

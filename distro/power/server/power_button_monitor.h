/*
 * Copyright 2005-2014, Haiku, Inc.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		Rene Gollent
 *		Nathan Whitehorn
 */
#ifndef _POWER_BUTTON_MONITOR_H
#define _POWER_BUTTON_MONITOR_H


#include "power_monitor.h"


class PowerPolicy;


class PowerButtonMonitor : public PowerMonitor {
public:
								PowerButtonMonitor(PowerPolicy* policy);
	virtual	 					~PowerButtonMonitor();

	virtual void				HandleEvent(int fd);

	virtual const std::set<int>&
								FDs() const { return fFDs; }
private:
			std::set<int>		fFDs;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			std::set<int>		fSleepFDs;
				// those of fFDs that are a sleep button
			// SPDX-SnippetEnd
			PowerPolicy*		fPolicy;
};


#endif // _POWER_BUTTON_MONITOR_H

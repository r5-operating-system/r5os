/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INSTALL_PLANNER_H
#define INSTALL_PLANNER_H


#include <Locker.h>
#include <Looper.h>
#include <String.h>

#include <deque>
#include <map>
#include <vector>

#include "PackageInfo.h"


/*!	What installing or updating one app does to the other packages, worked
	out before anybody asks for it.
*/
struct InstallPlan {
	enum package_change {
		PACKAGE_NEW		= 0,
		PACKAGE_UPDATED	= 1,
		PACKAGE_OLDER	= 2,
			// goes back to an older version
		PACKAGE_MOVED	= 3
			// the same version, from another source
	};

	struct Package {
		BString			name;
		BString			depot;
		package_change	change;
	};

								InstallPlan();

			bool				solved;
				// false: the solver sees a conflict; the install asks what
				// to do then (ProblemWindow)
			std::vector<Package>
								packages;
				// what is installed with the app, without the app itself
			std::vector<BString>
								removed;
				// what goes away for it
};

typedef std::map<BString, InstallPlan> InstallPlanMap;


class InstallPlannerListener {
public:
	virtual						~InstallPlannerListener();

			// On the planner's thread. \a urgentDone: every plan that was
			// asked for as urgent has been given, or could not be made.
	virtual	void				PlansReady(const InstallPlanMap& plans,
									bool urgentDone) = 0;
			// From InstallPlanner::Plan(): the plans given so far are of
			// before the change, and no more of those come.
	virtual	void				PlansOutdated() = 0;
};


/*!	Works out the plans on a thread of its own, at low priority, with the
	Package Kit's solver and the repository files that are on the disk. It
	downloads nothing and changes nothing. Reading the packages takes most
	of the time (about a third of a second in QEMU); a plan after that well
	under a millisecond, so every app gets one. The solver and its packages
	are freed when the work is done.
*/
class InstallPlanner : public BLooper {
public:
	struct Request {
		PackageInfoRef	package;
			// the version to install, of the source it comes from
		bool			urgent;
			// given as soon as the last urgent one is there
	};

								InstallPlanner(InstallPlannerListener* listener);

			// Starts over with \a requests, in their order: the packages
			// on the computer or the sources have changed.
			void				Plan(const std::vector<Request>& requests);
			// One more, before what waits.
			void				PlanNow(const PackageInfoRef& package);
			// Ends the work and the looper. It waits for the plan that is
			// being made.
			void				Stop();

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Work();
			void				_Deliver(InstallPlanMap& plans);
			bool				_Next(Request& _request, bool& _urgentLeft,
									bool& _startOver);

private:
			InstallPlannerListener*
								fListener;
			BLocker				fLock;
				// the three below
			std::deque<Request>	fRequests;
			bool				fStartOver;
			bool				fStopped;
};


#endif // INSTALL_PLANNER_H

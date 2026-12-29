/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallPlanner.h"

#include <AutoLocker.h>

#include <package/manager/Exceptions.h>
#include <package/solver/Solver.h>
#include <package/solver/SolverPackage.h>
#include <package/solver/SolverPackageSpecifierList.h>
#include <package/solver/SolverResult.h>

#include <algorithm>
#include <new>
#include <utility>

#include "Logger.h"
#include "PackageKitUtils.h"
#include "PackageManager.h"
#include "PackageUtils.h"


using BPackageKit::BSolver;
using BPackageKit::BSolverPackage;
using BPackageKit::BSolverPackageSpecifierList;
using BPackageKit::BSolverResult;
using BPackageKit::BSolverResultElement;
using BPackageKit::BManager::BPrivate::BException;


enum {
	kMsgWork = 'IPwk'
};


// The packages of a source by name: BSolver::FindPackages() goes through
// every package for each name.
typedef std::pair<BString, BString> SourceAndName;
typedef std::multimap<SourceAndName, BSolverPackage*> PackageIndex;


static void
index_packages(const PackageManager& manager, PackageIndex& index)
{
	const BPackageManager::RemoteRepositoryList& repositories = manager.OtherRepositories();
	for (int32 i = 0; i < repositories.CountItems(); i++) {
		BPackageManager::RemoteRepository* repository = repositories.ItemAt(i);
		BString source = repository->Name();
		for (int32 j = 0; j < repository->CountPackages(); j++) {
			BSolverPackage* package = repository->PackageAt(j);
			index.insert(std::make_pair(std::make_pair(source, package->Name()), package));
		}
	}
}


/*!	The solver's package of \a package: that version from its source, else
	the newest there, as PackageManager::RemoteSolverPackage().
*/
static BSolverPackage*
find_package(const PackageIndex& index, const PackageInfoRef& package)
{
	PackageVersionRef version = PackageUtils::Version(package);
	SourceAndName key(PackageUtils::DepotName(package), package->Name());

	BSolverPackage* newest = NULL;
	std::pair<PackageIndex::const_iterator, PackageIndex::const_iterator> range
		= index.equal_range(key);
	for (PackageIndex::const_iterator it = range.first; it != range.second; it++) {
		if (version.IsSet() && it->second->Version().Compare(*version.Get()) == 0)
			return it->second;
		if (newest == NULL || it->second->Version().Compare(newest->Version()) > 0)
			newest = it->second;
	}
	return newest;
}


static bool
name_before(const InstallPlan::Package& first, const InstallPlan::Package& second)
{
	return first.name.ICompare(second.name) < 0;
}


static InstallPlan
make_plan(BSolver* solver, BSolverPackage* package)
{
	InstallPlan plan;
	BSolverPackageSpecifierList specifiers;
	BSolverResult result;
	if (!specifiers.AppendSpecifier(package) || solver->Install(specifiers) != B_OK
		|| solver->HasProblems() || solver->GetResult(result) != B_OK) {
		return plan;
	}
	plan.solved = true;

	BPackageManager::PackageList installed;
	BPackageManager::PackageList uninstalled;
	for (int32 i = 0; const BSolverResultElement* element = result.ElementAt(i); i++) {
		if (element->Type() == BSolverResultElement::B_TYPE_INSTALL)
			installed.AddItem(element->Package());
		else
			uninstalled.AddItem(element->Package());
	}

	for (int32 i = 0; i < installed.CountItems(); i++) {
		BSolverPackage* other = installed.ItemAt(i);
		if (other->Name() == package->Name())
			continue;
		InstallPlan::Package entry;
		entry.name = other->Name();
		entry.depot = other->Repository()->Name();
		entry.change = InstallPlan::PACKAGE_NEW;
		for (int32 j = 0; j < uninstalled.CountItems(); j++) {
			BSolverPackage* old = uninstalled.ItemAt(j);
			if (old->Name() != entry.name)
				continue;
			int compared = other->Version().Compare(old->Version());
			entry.change = compared > 0 ? InstallPlan::PACKAGE_UPDATED
				: compared < 0 ? InstallPlan::PACKAGE_OLDER : InstallPlan::PACKAGE_MOVED;
			break;
		}
		plan.packages.push_back(entry);
	}
	std::sort(plan.packages.begin(), plan.packages.end(), name_before);

	PackageManager::CollectRemovedPackages(installed, uninstalled, package->Name(),
		plan.removed);
	return plan;
}


// #pragma mark - InstallPlan


InstallPlan::InstallPlan()
	:
	solved(false)
{
}


InstallPlannerListener::~InstallPlannerListener()
{
}


// #pragma mark - InstallPlanner


InstallPlanner::InstallPlanner(InstallPlannerListener* listener)
	:
	BLooper("install planner", B_LOW_PRIORITY),
	fListener(listener),
	fLock("install planner requests"),
	fStartOver(false),
	fStopped(false)
{
}


void
InstallPlanner::Plan(const std::vector<Request>& requests)
{
	{
		AutoLocker<BLocker> lock(&fLock);
		fRequests.assign(requests.begin(), requests.end());
		fStartOver = true;
		fListener->PlansOutdated();
	}
	PostMessage(kMsgWork);
}


void
InstallPlanner::PlanNow(const PackageInfoRef& package)
{
	{
		AutoLocker<BLocker> lock(&fLock);
		Request request;
		request.package = package;
		request.urgent = true;
		fRequests.push_front(request);
	}
	PostMessage(kMsgWork);
}


void
InstallPlanner::Stop()
{
	{
		AutoLocker<BLocker> lock(&fLock);
		fStopped = true;
		fRequests.clear();
	}
	// the looper is locked while it works
	if (Lock())
		Quit();
}


void
InstallPlanner::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgWork:
			_Work();
			break;
		default:
			BLooper::MessageReceived(message);
			break;
	}
}


/*!	The next request; false when there is none left. \a _urgentLeft is
	whether an urgent one still waits behind it, \a _startOver whether the
	packages have changed since the one before.
*/
bool
InstallPlanner::_Next(Request& _request, bool& _urgentLeft, bool& _startOver)
{
	AutoLocker<BLocker> lock(&fLock);
	if (fStopped || fRequests.empty())
		return false;

	_startOver = fStartOver;
	fStartOver = false;
	_request = fRequests.front();
	fRequests.pop_front();
	// the urgent ones are at the front
	_urgentLeft = !fRequests.empty() && fRequests.front().urgent;
	return true;
}


void
InstallPlanner::_Work()
{
	InstallPlanMap plans;
	PackageManager* manager = NULL;
	PackageIndex index;

	Request request;
	bool urgentLeft = false;
	bool startOver = false;
	while (_Next(request, urgentLeft, startOver)) {
		if (startOver) {
			plans.clear();
			index.clear();
			delete manager;
			manager = NULL;
		}

		// The Package Kit throws what it cannot read. Without a plan the
		// store shows no list; the install itself does not depend on it.
		try {
			if (manager == NULL) {
				manager = new PackageManager(PackageKitUtils::StoreInstallLocation());
				manager->SetCacheOnly(true);
				manager->Init(BPackageManager::B_ADD_INSTALLED_REPOSITORIES
					| BPackageManager::B_ADD_REMOTE_REPOSITORIES);
				index_packages(*manager, index);
			}
			BSolverPackage* package = find_package(index, request.package);
			if (package != NULL)
				plans[request.package->Name()] = make_plan(manager->Solver(), package);
		} catch (BException& exception) {
			HDERROR("unable to work out what [%s] requires: %s",
				request.package->Name().String(), exception.Message().String());
		} catch (std::bad_alloc&) {
			HDERROR("no memory to work out what [%s] requires",
				request.package->Name().String());
		}

		if (manager != NULL) {
			// the bulk load has told about a source that cannot be read
			manager->DiscardWarnings();
			if (manager->Solver() == NULL || index.empty()) {
				// nothing can be planned: say so for all of them
				AutoLocker<BLocker> lock(&fLock);
				if (!fStartOver)
					fRequests.clear();
				urgentLeft = false;
			}
		}

		if (request.urgent && !urgentLeft) {
			_Deliver(plans);
		}
	}

	delete manager;
	_Deliver(plans);
}


/*!	Gives \a plans to the listener and empties them. Not when the packages
	have changed since: Plan() has the lock while it says so, so no old
	plan comes after that.
*/
void
InstallPlanner::_Deliver(InstallPlanMap& plans)
{
	AutoLocker<BLocker> lock(&fLock);
	if (!fStopped && !fStartOver) {
		bool urgentLeft = !fRequests.empty() && fRequests.front().urgent;
		fListener->PlansReady(plans, !urgentLeft);
	}
	plans.clear();
}

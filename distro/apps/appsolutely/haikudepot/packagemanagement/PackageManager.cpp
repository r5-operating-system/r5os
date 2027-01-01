/*
 * Copyright 2013-2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 * 		Stephan Aßmus <superstippi@gmx.de>
 * 		Rene Gollent <rene@gollent.com>
 *		Julian Harnath <julian.harnath@rwth-aachen.de>
 *		Andrew Lindesay <apl@lindesay.co.nz>
 */


#include "PackageManager.h"

#include <Catalog.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Roster.h>

#include <package/DownloadFileRequest.h>
#include <package/manager/Exceptions.h>
#include <package/RefreshRepositoryRequest.h>
#include <package/hpkg/NoErrorOutput.h>
#include <package/hpkg/PackageContentHandler.h>
#include <package/hpkg/PackageEntry.h>
#include <package/hpkg/PackageEntryAttribute.h>
#include <package/hpkg/PackageInfoAttributeValue.h>
#include <package/hpkg/PackageReader.h>
#include <package/solver/SolverPackage.h>
#include <package/solver/SolverProblem.h>
#include <package/solver/SolverProblemSolution.h>

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <Alert.h>
#include <StringFormat.h>
#include <TextView.h>

#include "AppUtils.h"
#include "Model.h"
// SPDX-SnippetEnd
#include "AutoDeleter.h"
#include "AutoLocker.h"
#include "HaikuDepotConstants.h"
#include "Logger.h"
#include "OpenPackageProcess.h"
#include "PackageInfo.h"
#include "PackageUtils.h"
#include "ProblemWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PackageManager"


using namespace BPackageKit;
using namespace BPackageKit::BPrivate;
using namespace BPackageKit::BManager::BPrivate;

using BPackageKit::BRefreshRepositoryRequest;
using BPackageKit::DownloadFileRequest;
using BPackageKit::BSolver;
using BPackageKit::BSolverPackage;
using BPackageKit::BSolverRepository;
using BPackageKit::BHPKG::BNoErrorOutput;
using BPackageKit::BHPKG::BPackageContentHandler;
using BPackageKit::BHPKG::BPackageEntry;
using BPackageKit::BHPKG::BPackageEntryAttribute;
using BPackageKit::BHPKG::BPackageInfoAttributeValue;
using BPackageKit::BHPKG::BPackageReader;


// #pragma mark - PackageProgressListener


PackageProgressListener::~PackageProgressListener()
{
}


void
PackageProgressListener::DownloadProgressChanged(const char* packageName, float progress,
	off_t bytes, off_t totalBytes)
{
}


void
PackageProgressListener::DownloadProgressComplete(const char* packageName)
{
}


void
PackageProgressListener::ConfirmedChanges(
	BPackageManager::InstalledRepository& repository)
{
}


void
PackageProgressListener::StartApplyingChanges(
	BPackageManager::InstalledRepository& repository)
{
}


void
PackageProgressListener::ApplyingChangesDone(
	BPackageManager::InstalledRepository& repository)
{
}


// #pragma mark - PackageManager


PackageManager::PackageManager(BPackageInstallationLocation location)
	:
	BPackageManager(location, &fClientInstallationInterface, this),
	BPackageManager::UserInteractionHandler(),
	fDecisionProvider(),
	fClientInstallationInterface(),
	fProblemWindow(NULL),
	fCurrentInstallPackage(NULL),
	fCurrentUninstallPackage(NULL)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fModel = NULL;
	fQuestionKind = QUESTION_INSTALL;
	fCacheOnly = false;
// SPDX-SnippetEnd
}


PackageManager::~PackageManager()
{
	if (fProblemWindow != NULL)
		fProblemWindow->PostMessage(B_QUIT_REQUESTED);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (!fWarnings.IsEmpty()) {
		AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Package problem"), fWarnings,
			B_WARNING_ALERT));
	}
// SPDX-SnippetEnd
}


PackageState
PackageManager::GetPackageState(const PackageInfo& package)
{
	// TODO: Fetch information from the PackageKit
	return NONE;
}


void
PackageManager::CollectPackageActions(PackageInfoRef package,
		Collector<PackageActionRef>& actionList)
{
	if (!package.IsSet())
		return;

	PackageLocalInfoRef localInfo = package->LocalInfo();

	if (!localInfo.IsSet())
		return;

	if (localInfo->IsSystemPackage() || localInfo->IsSystemDependency())
		return;

	switch (PackageUtils::State(package)) {
		case ACTIVATED:
		case INSTALLED:
			_CollectPackageActionsForActivatedOrInstalled(package, actionList);
			break;
		case NONE:
		case UNINSTALLED:
		{
			BString packageTitle;
			PackageUtils::TitleOrName(package, packageTitle);
			actionList.Add(
				PackageActionRef(new InstallPackageAction(package->Name(), packageTitle), true));
			break;
		}
		case DOWNLOADING:
			HDDEBUG("no package actions for [%s] (downloading)", package->Name().String());
			break;
		case PENDING:
			HDDEBUG("no package actions for [%s] (pending)", package->Name().String());
			break;
		default:
			HDFATAL("unexpected status for package [%s]",
				package->Name().String());
			break;
	}
}


void
PackageManager::_CollectPackageActionsForActivatedOrInstalled(
		PackageInfoRef package,
		Collector<PackageActionRef>& actionList)
{
	BString packageTitle;
	PackageUtils::TitleOrName(package, packageTitle);

	actionList.Add(
		PackageActionRef(new UninstallPackageAction(package->Name(), packageTitle), true));

	// Add OpenPackageActions for each deskbar link found in the
	// package
	std::vector<DeskbarLink> foundLinks;
	if (OpenPackageProcess::FindAppToLaunch(package, foundLinks) && foundLinks.size() < 4) {
		std::vector<DeskbarLink>::const_iterator it;
		for (it = foundLinks.begin(); it != foundLinks.end(); it++) {
			const DeskbarLink& aLink = *it;
			if (aLink.IsValid()) {
				actionList.Add(
					PackageActionRef(new OpenPackageAction(package->Name(), aLink), true));
			} else {
				HDERROR("broken deskbar link for [%s]", package->Name().String());
			}
		}
	}
}


void
PackageManager::SetCurrentActionPackage(PackageInfoRef package, bool install)
{
	BSolverPackage* solverPackage = _GetSolverPackage(package);
	fCurrentInstallPackage = install ? solverPackage : NULL;
	fCurrentUninstallPackage = install ? NULL : solverPackage;
}


status_t
PackageManager::RefreshRepository(const BRepositoryConfig& repoConfig)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (fCacheOnly)
		return B_NOT_ALLOWED;
// SPDX-SnippetEnd
	status_t result;
	try {
		result = BPackageManager::RefreshRepository(repoConfig);
	} catch (BFatalErrorException& ex) {
		HDERROR("Fatal error occurred while refreshing repository: "
			"%s (%s)", ex.Message().String(), ex.Details().String());
		result = ex.Error();
	} catch (BException& ex) {
		HDERROR("Exception occurred while refreshing "
			"repository: %s\n", ex.Message().String());
		result = B_ERROR;
	}

	return result;
}


status_t
PackageManager::DownloadPackage(const BString& fileURL,
	const BEntry& targetEntry, const BString& checksum)
{
	status_t result;
	try {
		result = BPackageManager::DownloadPackage(fileURL, targetEntry,
			checksum);
	} catch (BFatalErrorException& ex) {
		HDERROR("Fatal error occurred while downloading package: "
			"%s: %s (%s)", fileURL.String(), ex.Message().String(),
			ex.Details().String());
		result = ex.Error();
	} catch (BException& ex) {
		HDERROR("Exception occurred while downloading package "
			"%s: %s", fileURL.String(), ex.Message().String());
		result = B_ERROR;
	}

	return result;
}


void
PackageManager::AddProgressListener(PackageProgressListener* listener)
{
	fPackageProgressListeners.AddItem(listener);
}


void
PackageManager::RemoveProgressListener(PackageProgressListener* listener)
{
	fPackageProgressListeners.RemoveItem(listener);
}


void
PackageManager::HandleProblems()
{
	if (fProblemWindow == NULL)
		fProblemWindow = new ProblemWindow;

	ProblemWindow::SolverPackageSet installPackages;
	ProblemWindow::SolverPackageSet uninstallPackages;
	if (fCurrentInstallPackage != NULL)
		installPackages.insert(fCurrentInstallPackage);

	if (fCurrentUninstallPackage != NULL)
		uninstallPackages.insert(fCurrentUninstallPackage);

	if (!fProblemWindow->Go(fSolver,installPackages, uninstallPackages))
		throw BAbortedByUserException();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	What comes with the app is on its page, so it is installed without a
	question, as is a newer version of what is there. Only when a package
	goes away that nobody asked to remove is there a question
	(docs/design/APPSOLUTELY.md, "What an app requires").
*/
void
PackageManager::ConfirmChanges(bool fromMostSpecific)
{
	PackageList activate;
	PackageList deactivate;
	for (int32 i = 0; i < fInstalledRepositories.CountItems(); i++) {
		InstalledRepository* repository = fInstalledRepositories.ItemAt(i);
		activate.AddList(&repository->PackagesToActivate());
		deactivate.AddList(&repository->PackagesToDeactivate());
	}

	BString name;
	if (fQuestionPackage.IsSet())
		name = fQuestionPackage->Name();

	std::vector<BString> removed;
	CollectRemovedPackages(activate, deactivate, name, removed);
	std::vector<BString> unapproved;
	for (size_t i = 0; i < removed.size(); i++) {
		if (fApprovedRemovals.find(removed[i]) == fApprovedRemovals.end())
			unapproved.push_back(removed[i]);
	}

	if (!unapproved.empty() && !_ConfirmRemovals(unapproved))
		throw BAbortedByUserException();

	_NotifyChangesConfirmed();
}


void
PackageManager::SetQuestion(Model* model, const PackageInfoRef& package, question_kind kind)
{
	fModel = model;
	fQuestionPackage = package;
	fQuestionKind = kind;
}


void
PackageManager::SetApprovedRemovals(const std::set<BString>& names)
{
	fApprovedRemovals = names;
}


void
PackageManager::SetCacheOnly(bool cacheOnly)
{
	fCacheOnly = cacheOnly;
}


/*static*/ void
PackageManager::CollectRemovedPackages(const PackageList& activate,
	const PackageList& deactivate, const BString& exceptName, std::vector<BString>& _removed)
{
	std::set<BString> names;
	for (int32 i = 0; i < activate.CountItems(); i++)
		names.insert(activate.ItemAt(i)->Name());
	names.insert(exceptName);

	for (int32 i = 0; i < deactivate.CountItems(); i++) {
		// each name once
		BString name = deactivate.ItemAt(i)->Name();
		if (names.insert(name).second)
			_removed.push_back(name);
	}
}


/*!	Asks whether \a removed may go, and returns the answer. On the thread of
	the job, which waits for it.
*/
bool
PackageManager::_ConfirmRemovals(const std::vector<BString>& removed)
{
	BString title;
	BString button;
	BString question;
	int32 count = static_cast<int32>(removed.size());
	if (fQuestionKind == QUESTION_UNINSTALL) {
		title = B_TRANSLATE("Uninstall");
		button = B_TRANSLATE("Uninstall all");
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{Another package requires %app%.} "
			"other{# other packages require %app%.}}"));
		format.Format(question, count);
	} else if (fQuestionKind == QUESTION_UPDATE) {
		title = B_TRANSLATE("Update");
		button = B_TRANSLATE("Update and remove");
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{Updating %app% removes another package.} "
			"other{Updating %app% removes # other packages.}}"));
		format.Format(question, count);
	} else {
		title = B_TRANSLATE("Install");
		button = B_TRANSLATE("Install and remove");
		BStringFormat format(B_TRANSLATE("{0, plural, "
			"one{Installing %app% removes another package.} "
			"other{Installing %app% removes # other packages.}}"));
		format.Format(question, count);
	}
	BString app;
	if (fQuestionPackage.IsSet())
		PackageUtils::TitleOrName(fQuestionPackage, app);
	question.ReplaceAll("%app%", app);

	return RemovalAlert(fModel, title, question, removed, button)->Go() == 1;
}


/*!	The question before packages are removed: \a question in bold, the names
	of \a removed under it, Cancel and \a button (1).
*/
/*static*/ BAlert*
PackageManager::RemovalAlert(Model* model, const BString& title, const BString& question,
	const std::vector<BString>& removed, const BString& button)
{
	static const size_t kMostNames = 15;
	BString names;
	for (size_t i = 0; i < removed.size() && i < kMostNames; i++) {
		BString name(removed[i]);
		PackageInfoRef package;
		if (model != NULL)
			package = model->PackageForName(name);
		if (package.IsSet())
			PackageUtils::TitleOrName(package, name);
		if (!names.IsEmpty())
			names << ", ";
		names << name;
	}
	if (removed.size() > kMostNames) {
		BString more(B_TRANSLATE("and %count% more"));
		BString number;
		number << static_cast<int32>(removed.size() - kMostNames);
		more.ReplaceAll("%count%", number);
		names << " " << more;
	}

	BString text(question);
	text << "\n\n" << B_TRANSLATE("The following will be removed:") << " " << names;

	BAlert* alert = new BAlert(title, text, B_TRANSLATE("Cancel"), button, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	BTextView* view = alert->TextView();
	view->SetStylable(true);
	view->SetFontAndColor(0, question.Length(), be_bold_font);
	return alert;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
void
PackageManager::Warn(status_t error, const char* format, ...)
{
	BString text;
	va_list args;
	va_start(args, format);
	text.SetToFormatVarArgs(format, args);
	va_end(args);

	// only an error is spelled out: the Package Kit passes a positive
	// count now and then, which strerror() calls "No Error (1)"
	if (error < B_OK)
		text << ": " << strerror(error);

	HDERROR("package manager: %s", text.String());
	if (!fWarnings.IsEmpty())
		fWarnings << "\n";
	fWarnings << text;
}


/*!	Forgets the warnings so far: the caller has reported those problems
	itself, and the alert at the end would repeat them.
*/
void
PackageManager::DiscardWarnings()
{
	fWarnings = "";
}
// SPDX-SnippetEnd


void
PackageManager::ProgressPackageDownloadStarted(const char* packageName)
{
	ProgressPackageDownloadActive(packageName, 0.0f, 0, 0);
}


void
PackageManager::ProgressPackageDownloadActive(const char* packageName, float progress, off_t bytes,
	off_t totalBytes)
{
	for (int32 i = fPackageProgressListeners.CountItems() - 1; i >= 0; i--) {
		fPackageProgressListeners.ItemAt(i)->DownloadProgressChanged(packageName, progress, bytes,
			totalBytes);
	}
}


void
PackageManager::ProgressPackageDownloadComplete(const char* packageName)
{
	for (int32 i = fPackageProgressListeners.CountItems() - 1; i >= 0; i--)
		fPackageProgressListeners.ItemAt(i)->DownloadProgressComplete(packageName);
}


void
PackageManager::ProgressPackageChecksumStarted(const char* title)
{
	// TODO: implement
}


void
PackageManager::ProgressPackageChecksumComplete(const char* title)
{
	// TODO: implement
}


void
PackageManager::ProgressStartApplyingChanges(InstalledRepository& repository)
{
	for (int32 i = fPackageProgressListeners.CountItems() - 1; i >= 0; i--)
		fPackageProgressListeners.ItemAt(i)->StartApplyingChanges(repository);
}


void
PackageManager::ProgressTransactionCommitted(InstalledRepository& repository,
	const BCommitTransactionResult& result)
{
	// TODO: implement
}


void
PackageManager::ProgressApplyingChangesDone(InstalledRepository& repository)
{
	for (int32 i = 0; i < fPackageProgressListeners.CountItems(); i++)
		fPackageProgressListeners.ItemAt(i)->ApplyingChangesDone(repository);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (BPackageRoster().IsRebootNeeded()) {
		AppUtils::NotifySimpleInfo(SimpleAlert(B_TRANSLATE("Reboot required"),
			B_TRANSLATE("A reboot is necessary to complete the installation process."),
			B_INFO_ALERT));
	}
// SPDX-SnippetEnd
}


void
PackageManager::_NotifyChangesConfirmed()
{
	int32 count = fInstalledRepositories.CountItems();
	for (int32 i = 0; i < count; i++) {
		for (int32 j = 0; j < fPackageProgressListeners.CountItems(); j++) {
			fPackageProgressListeners.ItemAt(j)->ConfirmedChanges(
				*fInstalledRepositories.ItemAt(i));
		}
	}
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
BSolverPackage*
PackageManager::SolverPackage(PackageInfoRef package)
{
	return _GetSolverPackage(package);
}


BSolverPackage*
PackageManager::RemoteSolverPackage(PackageInfoRef package, const BString& depotName)
{
	PackageVersionRef version = PackageUtils::Version(package);

	BObjectList<BSolverPackage> packages;
	if (Solver()->FindPackages(package->Name(), BSolver::B_FIND_IN_NAME, packages) != B_OK)
		return NULL;

	// The version the model knows, else the newest of that source: the
	// install refreshes the repositories, so the solver may already have a
	// newer version than the model's cache.
	BSolverPackage* newest = NULL;
	for (int32 i = 0; i < packages.CountItems(); i++) {
		BSolverPackage* solverPackage = packages.ItemAt(i);
		if (solverPackage->Name() != package->Name())
			continue;
		if (dynamic_cast<BPackageManager::RemoteRepository*>(solverPackage->Repository())
				== NULL) {
			continue;
		}
		if (solverPackage->Repository()->Name() != depotName)
			continue;
		if (version.IsSet() && solverPackage->Version().Compare(*version.Get()) == 0)
			return solverPackage;
		if (newest == NULL || solverPackage->Version().Compare(newest->Version()) > 0)
			newest = solverPackage;
	}

	return newest;
}


bool
PackageManager::IsInstalled(BSolverPackage* package)
{
	BObjectList<BSolverPackage> packages;
	if (Solver()->FindPackages(package->Name(),
			BSolver::B_FIND_IN_NAME | BSolver::B_FIND_INSTALLED_ONLY, packages) != B_OK) {
		return false;
	}

	for (int32 i = 0; i < packages.CountItems(); i++) {
		BSolverPackage* installed = packages.ItemAt(i);
		if (installed->Name() == package->Name()
			&& installed->Info().CanonicalFileName() == package->Info().CanonicalFileName()) {
			return true;
		}
	}
	return false;
}


BSolverPackage*
PackageManager::_GetSolverPackage(PackageInfoRef package)
{
	int32 flags = BSolver::B_FIND_IN_NAME;
	PackageState state = PackageUtils::State(package);

	if (state == ACTIVATED || state == INSTALLED)
		flags |= BSolver::B_FIND_INSTALLED_ONLY;

	// A package that is not installed comes from its own source (S3): with
	// the same name in R5's source and HaikuPorts, each is a package of its
	// own.
	const BString depotName = PackageUtils::DepotName(package);
	bool fromOwnDepot = (state == NONE || state == UNINSTALLED) && !depotName.IsEmpty();

	BObjectList<BSolverPackage> packages;
	status_t result = Solver()->FindPackages(package->Name(), flags, packages);
	if (result == B_OK) {
		for (int32 i = 0; i < packages.CountItems(); i++) {
			BSolverPackage* solverPackage = packages.ItemAt(i);
			if (solverPackage->Name() != package->Name())
				continue;
			else if ((state == NONE || state == UNINSTALLED)
				&& dynamic_cast<BPackageManager::RemoteRepository*>(solverPackage->Repository())
					== NULL) {
				continue;
			} else if (fromOwnDepot && solverPackage->Repository()->Name() != depotName) {
				continue;
			}
			return solverPackage;
		}
	}

	return NULL;
}
// SPDX-SnippetEnd

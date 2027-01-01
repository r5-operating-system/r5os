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
 *
 * Note that this file has been re-factored from `PackageManager.cpp` and
 * authors have been carried across in 2021.
 */


#include "InstallPackageProcess.h"

#include <algorithm>

#include <AutoDeleter.h>
#include <AutoLocker.h>
#include <Catalog.h>
#include <StringForSize.h>

#include <package/hpkg/NoErrorOutput.h>
#include <package/hpkg/PackageContentHandler.h>
#include <package/hpkg/PackageEntry.h>
#include <package/hpkg/PackageEntryAttribute.h>
#include <package/hpkg/PackageReader.h>
#include <package/manager/Exceptions.h>
#include <package/solver/SolverPackage.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <package/solver/SolverPackageSpecifierList.h>
// SPDX-SnippetEnd

#include "AppUtils.h"
#include "HaikuDepotConstants.h"
#include "Logger.h"
#include "Model.h"
#include "PackageKitUtils.h"
#include "PackageManager.h"
#include "PackageUtils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallPackageProcess"

using namespace BPackageKit;
using namespace BPackageKit::BPrivate;
using namespace BPackageKit::BManager::BPrivate;

using BPackageKit::BSolver;
using BPackageKit::BSolverPackage;
using BPackageKit::BSolverRepository;
using BPackageKit::BHPKG::BNoErrorOutput;
using BPackageKit::BHPKG::BPackageContentHandler;
using BPackageKit::BHPKG::BPackageEntry;
using BPackageKit::BHPKG::BPackageEntryAttribute;
using BPackageKit::BHPKG::BPackageInfoAttributeValue;
using BPackageKit::BHPKG::BPackageReader;


InstallPackageProcess::InstallPackageProcess(const BString& packageName, Model* model)
	:
	AbstractPackageProcess(packageName, model),
	fInstallingPackageNames(),
	fInstallingPackageBytes()
{
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
InstallPackageProcess::InstallPackageProcess(const BString& packageName,
	const BString& depotName, Model* model)
	:
	AbstractPackageProcess(packageName, model),
	fDepotName(depotName),
	fInstallingPackageNames(),
	fInstallingPackageBytes()
{
}


void
InstallPackageProcess::SetApprovedRemovals(const BStringList& names)
{
	for (int32 i = 0; i < names.CountStrings(); i++)
		fApprovedRemovals.insert(names.StringAt(i));
}


void
InstallPackageProcess::SetPackageFile(const PackageInfoRef& package)
{
	fPackageFile = package;
}
// SPDX-SnippetEnd


InstallPackageProcess::~InstallPackageProcess()
{
}


const char*
InstallPackageProcess::Name() const
{
	return "InstallPackageProcess";
}


const BString
InstallPackageProcess::Description()
{
	return _DeriveDescription();
}


float
InstallPackageProcess::Progress()
{
	if (ProcessState() == PROCESS_RUNNING && !_InstallingPackagesIsEmpty()) {
		std::vector<PackageInfoRef> packages = _FindPackagesByNames(_InstallingPackageNames());
		off_t totalSize = _TotalSizeIfKnown(packages);

		// If all packages' sizes are present then do a weighted progress based on the sizes. If
		// not then return a non-weighted result.

		if (totalSize <= 0)
			return _DerivedAverageDownloadProgress(packages);

		return static_cast<float>(_DownloadedSize()) / static_cast<float>(totalSize);
	}
	return kProgressIndeterminate;
}


status_t
InstallPackageProcess::RunInternal()
{
	// TODO: allow configuring the installation location

	PackageManager* packageManager = new(std::nothrow)
		PackageManager(static_cast<BPackageInstallationLocation>(InstallLocation()));
	ObjectDeleter<PackageManager> packageManagerDeleter(packageManager);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	PackageInfoRef package;
	if (fPackageFile.IsSet())
		package = fPackageFile;
	else if (fDepotName.IsEmpty())
		package = FindPackageByName(fPackageName);
	else
		package = fModel->PackageForNameAndDepot(fPackageName, fDepotName);

	if (!package.IsSet()) {
		HDERROR("the package [%s] from [%s] is not known", fPackageName.String(),
			fDepotName.String());
		return B_BAD_VALUE;
	}

	DepotInfoRef depot = fModel->DepotForName(PackageUtils::DepotName(package));
	if (depot.IsSet() && depot->IsListedWithoutRepository()) {
		// Listed by a store server, but no repository serves it yet.
		BString message(B_TRANSLATE("%PackageName% is listed in %Source%, but that "
			"source cannot install apps yet."));
		message.ReplaceAll("%PackageName%", fPackageName);
		message.ReplaceAll("%Source%", depot->Name());
		AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Install failure"), message,
			B_STOP_ALERT));
		return B_NOT_SUPPORTED;
	}

	PackageState state = PackageUtils::State(package);

	// A version from a named source may take the place of the installed
	// one: an update, or the move to R5's version (P3, after a yes). The
	// solver puts the chosen package in place of the one of that name.
	bool replacesInstalled = !fDepotName.IsEmpty()
		&& (state == ACTIVATED || state == INSTALLED);
	if (state != NONE && state != UNINSTALLED && !replacesInstalled) {
		HDERROR("the package [%s] cannot be installed because it currently has state [%s]",
			fPackageName.String(), PackageUtils::StateToString(state));
		return B_BAD_VALUE;
	}

	// When it goes wrong, the packages of this name get the state back they
	// have now: another version of a package file can be installed.
	if (fPackageFile.IsSet())
		state = PackageUtils::State(FindPackageByName(fPackageName));
// SPDX-SnippetEnd

	SetPackageState(fPackageName, PENDING);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Init() throws when it cannot read the installed packages; nothing
	// above this thread's function catches it, and the store would stop.
	try {
		packageManager->Init(BPackageManager::B_ADD_INSTALLED_REPOSITORIES
			| BPackageManager::B_ADD_REMOTE_REPOSITORIES
			| BPackageManager::B_REFRESH_REPOSITORIES);
	} catch (BException& ex) {
		HDERROR("unable to prepare the installation of [%s]: %s", fPackageName.String(),
			ex.Message().String());
		AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Install failure"), ex.Message(),
			B_STOP_ALERT));
		SetPackageState(fPackageName, state);
		return B_ERROR;
	}
// SPDX-SnippetEnd

	packageManager->SetCurrentActionPackage(package, true);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	packageManager->SetQuestion(fModel, package, replacesInstalled
		? PackageManager::QUESTION_UPDATE : PackageManager::QUESTION_INSTALL);
	packageManager->SetApprovedRemovals(fApprovedRemovals);
// SPDX-SnippetEnd
	packageManager->AddProgressListener(this);

	BString packageName = fPackageName;
	PackageLocalInfoRef localInfo = package->LocalInfo();

	if (localInfo.IsSet() && localInfo->IsLocalFile())
		packageName = localInfo->LocalFilePath();

	const char* packageNameString = packageName.String();

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A package from a source installs that source's package (S3), not
	// whichever the solver would rank first.
	BSolverPackageSpecifierList specifiers;
	bool fromOwnSource = false;
	if (!fDepotName.IsEmpty() && !(localInfo.IsSet() && localInfo->IsLocalFile())) {
		// The installed package has the same name: an update or a move
		// to another source takes that source's package, not the
		// installed one, or the solver has nothing to do.
		BSolverPackage* solverPackage = replacesInstalled
			? packageManager->RemoteSolverPackage(package, fDepotName)
			: packageManager->SolverPackage(package);
		if (replacesInstalled && solverPackage != NULL
			&& packageManager->IsInstalled(solverPackage)) {
			// An update before this one in the queue brought it along.
			// packagefs refuses to activate a file that is active.
			HDINFO("the package [%s] is already up to date", fPackageName.String());
			SetPackageState(fPackageName, state);
			return B_OK;
		}
		if (solverPackage != NULL && specifiers.AppendSpecifier(solverPackage))
			fromOwnSource = true;
		else if (replacesInstalled) {
			// by name the solver keeps the installed package and does
			// nothing; say so instead of ending quietly
			HDERROR("the package [%s] is not served by [%s]", fPackageName.String(),
				fDepotName.String());
			BString message(B_TRANSLATE("%PackageName% could not be found in %Source%. "
				"Try again later."));
			message.ReplaceAll("%PackageName%", fPackageName);
			message.ReplaceAll("%Source%", fDepotName);
			AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Install failure"), message,
				B_STOP_ALERT));
			SetPackageState(fPackageName, state);
			return B_NAME_NOT_FOUND;
		} else {
			HDERROR("the package [%s] from [%s] was not found by the solver; installing "
				"by name", fPackageName.String(), fDepotName.String());
		}
	}
// SPDX-SnippetEnd
	try {
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (fromOwnSource)
			packageManager->Install(specifiers);
		else
			packageManager->Install(&packageNameString, 1);
// SPDX-SnippetEnd
	} catch (BFatalErrorException& ex) {
		BString logExStr = PackageKitUtils::ExceptionToLogString(&ex);
		HDERROR(logExStr.String());

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A stop the person asked for (L16) is no failure.
		if (!WasStopped()) {
			AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Install failure"),
				PackageKitUtils::ExceptionToAlertString(&ex), B_STOP_ALERT));
		}
// SPDX-SnippetEnd

		_SetInstallingPackagesState(NONE, true);
		SetPackageState(fPackageName, state);

		return ex.Error();
	} catch (BAbortedByUserException& ex) {
		HDINFO("Installation of package %s is aborted by user: %s", packageNameString,
			ex.Message().String());
		_SetInstallingPackagesState(NONE, true);
		SetPackageState(fPackageName, state);
		return B_OK;
	} catch (BNothingToDoException& ex) {
		HDINFO("Nothing to do while installing package %s: %s", packageNameString,
			ex.Message().String());
		_SetInstallingPackagesState(NONE, true);
		SetPackageState(fPackageName, state);
		return B_OK;
	} catch (BException& ex) {
		HDERROR("Exception occurred while installing package %s: %s", packageNameString,
			ex.Message().String());
		_SetInstallingPackagesState(NONE, true);
		SetPackageState(fPackageName, state);
		return B_ERROR;
	}

	packageManager->RemoveProgressListener(this);

	_SetInstallingPackagesState(ACTIVATED);

	return B_OK;
}


// #pragma mark - DownloadProgressListener


void
InstallPackageProcess::DownloadProgressChanged(const char* packageName, float progress, off_t bytes,
	off_t totalBytes)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Stop (L16): the Package Kit stops the download when its listener
	// throws (BPackageManager::JobProgress()).
	if (WasStopped())
		throw BAbortedByUserException();
// SPDX-SnippetEnd

	if (!_ShouldProcessProgress() && progress != 1.0)
		return;

	BString simplePackageName;

	if (_DeriveSimplePackageName(packageName, simplePackageName) != B_OK) {
		HDERROR("malformed canonical package name [%s]", packageName);
		return;
	}

	_SetPackageBytes(simplePackageName, bytes);

	PackageInfoRef package = FindPackageByName(simplePackageName);

	if (package.IsSet()) {
		PackageLocalInfoBuilder localInfoBuilder = PackageLocalInfoBuilder(package->LocalInfo())
													   .WithDownloadProgress(progress)
													   .WithState(DOWNLOADING);

		if (totalBytes > 0)
			localInfoBuilder.WithSize(totalBytes);

		PackageInfoRef updatedPackage
			= PackageInfoBuilder(package).WithLocalInfo(localInfoBuilder.BuildRef()).BuildRef();

		fModel->AddPackage(updatedPackage);

		HDTRACE("package [%s]; write progress %f", simplePackageName.String(), progress);

		_NotifyChanged();
	} else {
		HDERROR("unable to find package [%s]", packageName);
	}
}


void
InstallPackageProcess::DownloadProgressComplete(const char* packageName)
{
	BString simplePackageName;

	if (_DeriveSimplePackageName(packageName, simplePackageName) != B_OK) {
		HDERROR("malformed canonical package name [%s]", packageName);
		return;
	}

	PackageInfoRef package = FindPackageByName(simplePackageName);

	if (package.IsSet()) {
		PackageLocalInfoBuilder localInfoBuilder = PackageLocalInfoBuilder(package->LocalInfo())
													   .WithDownloadProgress(1.0f)
													   .WithState(DOWNLOADING);

		PackageInfoRef updatedPackage
			= PackageInfoBuilder(package).WithLocalInfo(localInfoBuilder.BuildRef()).BuildRef();

		fModel->AddPackage(updatedPackage);

		HDTRACE("package [%s]; write progress completed", simplePackageName.String());

		_NotifyChanged();
	} else {
		HDERROR("unable to find package [%s]", packageName);
	}
}


void
InstallPackageProcess::ConfirmedChanges(BPackageManager::InstalledRepository& repository)
{
	BPackageManager::InstalledRepository::PackageList& activationList
		= repository.PackagesToActivate();

	BSolverPackage* package = NULL;
	for (int32 i = 0; (package = activationList.ItemAt(i)); i++) {
		BString packageName = package->Info().Name();
		SetPackageState(packageName, PENDING);
		_AddInstallingPackageName(packageName);
			// this will also included the main package again in it.
	}

	_NotifyChanged();
}


/*!	Sets the state for all of the packages that are to be installed.
 *	\param ignoreMainPackage can be provided as true to skip setting the state of the main package.
 */
void
InstallPackageProcess::_SetInstallingPackagesState(PackageState state, bool ignoreMainPackage)
{
	std::set<BString> packageNames = _InstallingPackageNames();
	std::set<BString>::const_iterator it;
	for (it = packageNames.begin(); it != packageNames.end(); ++it) {
		BString packageName = *it;

		if (!ignoreMainPackage || packageName != fPackageName) {
			HDTRACE("will set state for installing package [%s] to [%s] state",
				packageName.String(), PackageUtils::StateToString(state));
			SetPackageState(packageName, state);
		} else {
			HDTRACE("ignoring main package [%s] when setting state [%s]", packageName.String(),
				PackageUtils::StateToString(state));
		}
	}
}


/*!	This method will extract the plain package name from the canonical
 */

// TODO (andponlin) should we be using PackageKit mechanisms for this?
/*static*/ status_t
InstallPackageProcess::_DeriveSimplePackageName(const BString& canonicalForm,
	BString& simplePackageName)
{
	int32 hypenIndex = canonicalForm.FindFirst('-');
	if (hypenIndex <= 0)
		return B_BAD_DATA;
	simplePackageName.SetTo(canonicalForm);
	simplePackageName.Truncate(hypenIndex);
	return B_OK;
}


/*static*/ float
InstallPackageProcess::_DerivedAverageDownloadProgress(const std::vector<PackageInfoRef>& packages)
{
	float sum = 0.0f;
	std::vector<PackageInfoRef>::const_iterator it;

	for (it = packages.begin(); it != packages.end(); ++it) {
		const PackageInfoRef package = *it;
		sum += _DerivedDownloadProgress(package);
	}

	return sum / static_cast<float>(packages.size());
}


/*static*/ float
InstallPackageProcess::_DerivedDownloadProgress(PackageInfoRef package)
{
	if (!package.IsSet())
		return 0.0f;

	PackageLocalInfoRef localInfo = package->LocalInfo();

	if (!localInfo.IsSet())
		return 0.0f;

	switch (localInfo->State()) {
		case DOWNLOADING:
			return localInfo->DownloadProgress();
		case INSTALLED:
		case ACTIVATED:
			return 1.0f;
		default:
			return 0.0f;
	}
}


void
InstallPackageProcess::_SetPackageBytes(const BString& packageName, off_t value)
{
	AutoLocker<BLocker> locker(fLock);
	fInstallingPackageBytes[packageName] = value;
}


bool
InstallPackageProcess::_InstallingPackagesIsEmpty()
{
	AutoLocker<BLocker> locker(fLock);
	return fInstallingPackageNames.empty();
}


void
InstallPackageProcess::_AddInstallingPackageName(const BString& packageName)
{
	AutoLocker<BLocker> locker(fLock);
	fInstallingPackageNames.insert(packageName);
}


std::set<BString>
InstallPackageProcess::_InstallingPackageNames()
{
	AutoLocker<BLocker> locker(fLock);
	return fInstallingPackageNames;
		// returns a copy.
}


std::vector<PackageInfoRef>
InstallPackageProcess::_FindPackagesByNames(const std::set<BString>& packageNames) const
{
	std::vector<PackageInfoRef> packages;
	std::set<BString>::const_iterator it;
	for (it = packageNames.begin(); it != packageNames.end(); ++it) {
		BString packageName = *it;
		packages.push_back(FindPackageByName(packageName));
	}
	return packages;
}


/*!	Returns the total size of all the packages. If any of the packages do not
 *	have a size then it will return 0.
 */
/*static*/ off_t
InstallPackageProcess::_TotalSizeIfKnown(const std::vector<PackageInfoRef>& packages)
{
	off_t result = 0;
	std::vector<PackageInfoRef>::const_iterator it;
	for (it = packages.begin(); it != packages.end(); ++it) {
		PackageInfoRef package = *it;
		off_t packageSize = PackageUtils::Size(package);
		if (packageSize <= 0)
			return 0;
		result += packageSize;
	}
	return result;
}


off_t
InstallPackageProcess::_DownloadedSize()
{
	AutoLocker<BLocker> locker(fLock);
	off_t result = 0;
	std::set<BString>::const_iterator it;
	for (it = fInstallingPackageNames.begin(); it != fInstallingPackageNames.end(); ++it) {
		BString packageName = *it;
		if (fInstallingPackageBytes.find(packageName) != fInstallingPackageBytes.end())
			result += fInstallingPackageBytes[packageName];
	}
	return result;
}


BString
InstallPackageProcess::_DeriveDescription()
{
	const std::set<BString> packageNames = _InstallingPackageNames();
	off_t downloadedSize = _DownloadedSize();
	BString result;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Shown under the app's install button (250 wide), where the app's name
	// is already in the heading: short, and the count for a job with
	// dependencies; the bar shows how far (lead, 21 Dec 2026).
	if (downloadedSize > 0 && packageNames.size() > 1) {
		result = B_TRANSLATE("Downloading %CountPackages% packages");
		result.ReplaceAll("%CountPackages%", BString() << packageNames.size());
	} else if (downloadedSize > 0) {
		char buffer[256];
		string_for_size(downloadedSize, buffer, sizeof(buffer));
		result = B_TRANSLATE("Downloading");
		result << " (" << buffer;
		off_t totalSize = _TotalSizeIfKnown(_FindPackagesByNames(packageNames));
		if (totalSize > 0) {
			string_for_size(totalSize, buffer, sizeof(buffer));
			result << " / " << buffer;
		}
		result << ")";
	} else
		result = B_TRANSLATE("Preparing the installation…");
// SPDX-SnippetEnd

	result.ReplaceAll("%MainPackageName%", fPackageName);

	return result;
}

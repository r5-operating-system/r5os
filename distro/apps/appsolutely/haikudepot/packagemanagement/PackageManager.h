/*
 * Copyright 2013, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2011, Ingo Weinhold, <ingo_weinhold@gmx.de>
 * Copyright 2013, Rene Gollent, <rene@gollent.com>
 * Copyright 2017, Julian Harnath <julian.harnath@rwth-aachen.de>.
 * Copyright 2021-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef PACKAGE_MANAGER_H
#define PACKAGE_MANAGER_H


#include <Locker.h>

#include <package/DaemonClient.h>
#include <package/manager/PackageManager.h>

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <set>
#include <vector>
// SPDX-SnippetEnd

#include "Collector.h"
#include "DecisionProvider.h"
#include "DeskbarLink.h"
#include "JobStateListener.h"
#include "PackageAction.h"
#include "PackageInfo.h"
#include "PackageProgressListener.h"


namespace BPackageKit {
	class BSolverPackage;
}

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
class BAlert;
class Model;
// SPDX-SnippetEnd
class PackageManager;
class ProblemWindow;


using BPackageKit::BCommitTransactionResult;
using BPackageKit::BContext;
using BPackageKit::BPackageInstallationLocation;
using BPackageKit::BRepositoryConfig;
using BPackageKit::BPrivate::BDaemonClient;
using BPackageKit::BManager::BPrivate::BPackageManager;


class PackageManager : public BPackageManager,
	private BPackageManager::UserInteractionHandler {
public:
								PackageManager(
									BPackageInstallationLocation location);
	virtual						~PackageManager();

	virtual	PackageState		GetPackageState(const PackageInfo& package);
	virtual	void				CollectPackageActions(PackageInfoRef package,
									Collector<PackageActionRef>& actionList);

			void				SetCurrentActionPackage(
									PackageInfoRef package,
									bool install);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The solver's package for the package of the model: for a
			// package that is not installed, the one of its own source.
			BPackageKit::BSolverPackage*
								SolverPackage(PackageInfoRef package);
			// The package of that name and version that a remote source
			// serves, also when a package of that name is installed: the
			// package that takes the installed one's place.
			BPackageKit::BSolverPackage*
								RemoteSolverPackage(PackageInfoRef package,
									const BString& depotName);

			enum question_kind {
				QUESTION_INSTALL	= 0,
				QUESTION_UPDATE		= 1,
				QUESTION_UNINSTALL	= 2
			};

			// What this job is about, for the question before another
			// package is removed. The titles come from \a model.
			void				SetQuestion(Model* model, const PackageInfoRef& package,
									question_kind kind);
			// Packages that may go without a question: the person has
			// agreed to it (Update all asks once for all).
			void				SetApprovedRemovals(const std::set<BString>& names);
			// Uses the repository files on the disk and never downloads
			// one, for working out what an install would do.
			void				SetCacheOnly(bool cacheOnly);

			// Whether the file of \a package is the one that is installed.
			bool				IsInstalled(BPackageKit::BSolverPackage* package);

			// The names of the packages that go away: in \a deactivate and
			// not in \a activate, so an update is no removal, without
			// \a exceptName, the one that was asked for.
	static	void				CollectRemovedPackages(const PackageList& activate,
									const PackageList& deactivate,
									const BString& exceptName,
									std::vector<BString>& _removed);
	static	BAlert*				RemovalAlert(Model* model, const BString& title,
									const BString& question,
									const std::vector<BString>& removed,
									const BString& button);
// SPDX-SnippetEnd

	virtual	status_t			RefreshRepository(
									const BRepositoryConfig& repoConfig);
	virtual	status_t			DownloadPackage(const BString& fileURL,
									const BEntry& targetEntry,
									const BString& checksum);

			void				AddProgressListener(
									PackageProgressListener* listener);
			void				RemoveProgressListener(
									PackageProgressListener* listener);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void				DiscardWarnings();
// SPDX-SnippetEnd

private:
	// UserInteractionHandler
	virtual	void				HandleProblems();
	virtual	void				ConfirmChanges(bool fromMostSpecific);

	virtual	void				Warn(status_t error, const char* format, ...);

	virtual	void				ProgressPackageDownloadStarted(
									const char* packageName);
	virtual	void				ProgressPackageDownloadActive(
									const char* packageName,
									float completionPercentage,
									off_t bytes, off_t totalBytes);

	virtual	void				ProgressPackageDownloadComplete(
									const char* packageName);
	virtual	void				ProgressPackageChecksumStarted(
									const char* title);
	virtual	void				ProgressPackageChecksumComplete(
									const char* title);

	virtual	void				ProgressStartApplyingChanges(
									InstalledRepository& repository);
	virtual	void				ProgressTransactionCommitted(
									InstalledRepository& repository,
									const BCommitTransactionResult& result);
	virtual	void				ProgressApplyingChangesDone(
									InstalledRepository& repository);

private:

			void				_CollectPackageActionsForActivatedOrInstalled(
									PackageInfoRef package,
									Collector<PackageActionRef>& actionList);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			bool				_ConfirmRemovals(const std::vector<BString>& removed);
// SPDX-SnippetEnd
			void				_NotifyChangesConfirmed();

			BPackageKit::BSolverPackage*
								_GetSolverPackage(PackageInfoRef package);

private:
			DecisionProvider	fDecisionProvider;
			BPackageManager::ClientInstallationInterface
								fClientInstallationInterface;

			ProblemWindow*		fProblemWindow;
			BPackageKit::BSolverPackage*
								fCurrentInstallPackage;
			BPackageKit::BSolverPackage*
								fCurrentUninstallPackage;

			PackageProgressListenerList
								fPackageProgressListeners;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Warnings of one job, shown in one alert when it ends,
			// not one alert per source that could not be refreshed.
			BString				fWarnings;
			Model*				fModel;
			PackageInfoRef		fQuestionPackage;
			question_kind		fQuestionKind;
			bool				fCacheOnly;
			std::set<BString>	fApprovedRemovals;
// SPDX-SnippetEnd
};

#endif // PACKAGE_MANAGER_H

/*
 * Copyright 2018-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "LocalRepositoryUpdateProcess.h"

#include <Catalog.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <AutoLocker.h>
#include <InterfaceDefs.h>
// SPDX-SnippetEnd
#include <Roster.h>
#include <String.h>
#include <StringList.h>

#include <package/Context.h>
#include <package/manager/Exceptions.h>
#include <package/PackageRoster.h>
#include <package/RefreshRepositoryRequest.h>

#include "AppUtils.h"
#include "DecisionProvider.h"
#include "JobStateListener.h"
#include "Logger.h"
#include "HaikuDepotConstants.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LocalRepositoryUpdateProcess"


using namespace BPackageKit;
using namespace BPackageKit::BManager::BPrivate;


LocalRepositoryUpdateProcess::LocalRepositoryUpdateProcess(
	Model *model, bool force)
	:
	AbstractProcess(),
	fModel(model),
	fForce(force)
{
}


LocalRepositoryUpdateProcess::~LocalRepositoryUpdateProcess()
{
}


const char*
LocalRepositoryUpdateProcess::Name() const
{
	return "LocalRepositoryUpdateProcess";
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
const BString
LocalRepositoryUpdateProcess::Description()
{
	AutoLocker<BLocker> locker(&fLock);
	if (fCurrentRepository.IsEmpty())
		return B_TRANSLATE("Fetching remote repository data");

	BString description(B_TRANSLATE("Refreshing %repository% (%index% of %count%)"
		B_UTF8_ELLIPSIS));
	description.ReplaceFirst("%repository%", fCurrentRepository);
	BString index;
	index << fCurrentIndex + 1;
	BString count;
	count << fRepositoryCount;
	description.ReplaceFirst("%index%", index);
	description.ReplaceFirst("%count%", count);
	return description;
}


float
LocalRepositoryUpdateProcess::Progress()
{
	AutoLocker<BLocker> locker(&fLock);
	if (fRepositoryCount <= 0)
		return kProgressIndeterminate;
	return static_cast<float>(fCurrentIndex) / static_cast<float>(fRepositoryCount);
}
// SPDX-SnippetEnd


status_t
LocalRepositoryUpdateProcess::RunInternal()
{
	BPackageRoster roster;
	BStringList repoNames;
	HDINFO("[%s] will update local repositories' caches", Name());

	status_t result = roster.GetRepositoryNames(repoNames);

	if (result == B_OK) {
		DecisionProvider decisionProvider;
		JobStateListener listener;
		BContext context(decisionProvider, listener);
		BRepositoryCache cache;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// Every repository is refreshed, also after one that fails, so one
		// source that cannot be reached does not leave the others without
		// their packages. The first error is the result.
		for (int32 i = 0; i < repoNames.CountStrings() && !WasStopped(); ++i) {
			{
				AutoLocker<BLocker> locker(&fLock);
				fCurrentRepository = repoNames.StringAt(i);
				fCurrentIndex = i;
				fRepositoryCount = repoNames.CountStrings();
			}
			_NotifyChanged();

			status_t repoResult = _RunForRepositoryName(repoNames.StringAt(i), context,
				roster, &cache);
			if (repoResult != B_OK) {
				HDERROR("[%s] failed to update local repo [%s] cache", Name(),
					repoNames.StringAt(i).String());
				if (result == B_OK)
					result = repoResult;
			}
		}

		// one alert for all sources that failed, each by name
		if (!fFailures.IsEmpty() && !WasStopped()) {
			BString alertText(B_TRANSLATE("These sources could not be refreshed:"));
			alertText << "\n\n" << fFailures;
			AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Repository update error"),
				alertText));
		}
		fFailures = "";
// SPDX-SnippetEnd
	} else {
		_NotifyError(strerror(result));
		result = B_ERROR;
	}

	if (result == B_OK) {
		HDINFO("[%s] did update %" B_PRIi32 " local repositories' caches",
			Name(), repoNames.CountStrings());
	}

	return result;
}


bool
LocalRepositoryUpdateProcess::_ShouldRunForRepositoryName(
	const BString& repoName, BPackageKit::BPackageRoster& roster,
	BPackageKit::BRepositoryCache* cache)
{
	if (fForce) {
		HDINFO("[%s] am refreshing cache for repo [%s] as it was forced",
			Name(), repoName.String());
		return true;
	}

	if (roster.GetRepositoryCache(repoName, cache) != B_OK) {
		HDINFO("[%s] am updating cache for repo [%s] as there was no cache",
			Name(), repoName.String());
		return true;
	}

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The first run of the program is a forced update: the face passes
	// force (ProcessCoordinatorFactory), so the engine needs no be_app.

// SPDX-SnippetEnd
	HDDEBUG("[%s] skipped update local repo [%s] cache", Name(),
		repoName.String());

	return false;
}


status_t
LocalRepositoryUpdateProcess::_RunForRepositoryName(const BString& repoName,
	BPackageKit::BContext& context, BPackageKit::BPackageRoster& roster,
	BPackageKit::BRepositoryCache* cache)
{
	HDINFO("[%s] will update local repo [%s] cache", Name(), repoName.String());

	status_t result = B_ERROR;
	BRepositoryConfig repoConfig;
	result = roster.GetRepositoryConfig(repoName, &repoConfig);
	if (result == B_OK) {
		if (_ShouldRunForRepositoryName(repoName, roster, cache)) {
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			try {
				BRefreshRepositoryRequest refreshRequest(context, repoConfig);
				result = refreshRequest.Process();
				// HaikuDepot said "did update" and went on with B_OK even when
				// a job failed, so a failed refresh was never shown.
				if (result == B_OK) {
					HDINFO("[%s] did update local repo [%s] cache", Name(), repoName.String());
				} else {
					BString details;
					_AppendJobFailure(context, details);
					_AddFailure(repoName, strerror(result), details);
				}
			} catch (BFatalErrorException& ex) {
				// a throw is a failure too, for the caller's result
				result = ex.Error() != B_OK ? ex.Error() : B_ERROR;
				BString details = ex.Details();
				_AppendJobFailure(context, details);
				_AddFailure(repoName, ex.Message(), details);
			} catch (BException& ex) {
				result = B_ERROR;
				BString details;
				_AppendJobFailure(context, details);
				_AddFailure(repoName, ex.Message(), details);
			}
// SPDX-SnippetEnd
		}
	} else {
		_NotifyError(strerror(result));
	}

	return result;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*static*/ void
LocalRepositoryUpdateProcess::_AppendJobFailure(BPackageKit::BContext& context,
	BString& details)
{
	const BString& failure
		= static_cast<JobStateListener&>(context.JobStateListener()).FailureText();
	if (failure.IsEmpty() || details.FindFirst(failure) >= 0)
		return;
	if (!details.IsEmpty())
		details << "; ";
	details << failure;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
void
LocalRepositoryUpdateProcess::_AddFailure(const BString& repoName, const BString& error,
	const BString& details)
{
	HDINFO("[%s] could not refresh [%s]: %s", Name(), repoName.String(), error.String());
	if (!fFailures.IsEmpty())
		fFailures << "\n";
	fFailures << repoName << ": " << error;
	if (!details.IsEmpty())
		fFailures << " (" << details << ")";
}
// SPDX-SnippetEnd


void
LocalRepositoryUpdateProcess::_NotifyError(const BString& error) const
{
	_NotifyError(error, "");
}


void
LocalRepositoryUpdateProcess::_NotifyError(const BString& error,
	const BString& details) const
{
	HDINFO("an error has arisen updating the local repositories : %s",
		error.String());

	BString alertText(B_TRANSLATE("An error occurred while refreshing the "
		"repository: %error%"));
	alertText.ReplaceFirst("%error%", error);

	if (!details.IsEmpty()) {
		alertText.Append(" (");
		alertText.Append(details);
		alertText.Append(")");
	}

	AppUtils::NotifySimpleError(SimpleAlert(B_TRANSLATE("Repository update error"), alertText));
}

/*
 * Copyright 2018-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#ifndef LOCAL_REPOSITORY_UPDATE_PROCESS__H
#define LOCAL_REPOSITORY_UPDATE_PROCESS__H


#include "AbstractProcess.h"

#include <String.h>

#include <package/Context.h>
#include <package/PackageRoster.h>
#include <package/RepositoryCache.h>

#include "Model.h"
#include "PackageInfo.h"


/*! This process is intended to, for each repository configured on the host,
    retrieve an updated set of data for the repository from the remote
    repository site.  This is typically HPKR data copied over to the local
    machine.  From there, a latter process will process this data by using the
    facilities of the Package Kit.
*/

class LocalRepositoryUpdateProcess : public AbstractProcess {
public:
								LocalRepositoryUpdateProcess(
									Model *model, bool force = false);
	virtual						~LocalRepositoryUpdateProcess();

			const char*			Name() const;
			const BString		Description();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	virtual	float				Progress();
// SPDX-SnippetEnd

protected:
	virtual status_t			RunInternal();

private:
			bool				_ShouldRunForRepositoryName(
									const BString& repoName,
									BPackageKit::BPackageRoster& roster,
									BPackageKit::BRepositoryCache* cache);

			status_t			_RunForRepositoryName(const BString& repoName,
									BPackageKit::BContext& context,
									BPackageKit::BPackageRoster& roster,
									BPackageKit::BRepositoryCache* cache);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	static	void				_AppendJobFailure(BPackageKit::BContext& context,
									BString& details);
			void				_AddFailure(const BString& repoName,
									const BString& error, const BString& details);
// SPDX-SnippetEnd
			void				_NotifyError(const BString& error) const;
			void				_NotifyError(const BString& error,
									const BString& details) const;

private:
			Model*				fModel;
			bool				fForce;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The repository being refreshed, for the status line; under
			// fLock (the coordinator reads it from its own thread).
			BString				fCurrentRepository;
			int32				fCurrentIndex = 0;
			int32				fRepositoryCount = 0;
			// What failed, one line per repository, shown in one alert
			// after all are done; only the process's own thread uses it.
			BString				fFailures;
// SPDX-SnippetEnd
};

#endif // LOCAL_REPOSITORY_UPDATE_PROCESS__H

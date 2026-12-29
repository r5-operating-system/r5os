/*
 * Copyright 2017-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef REPOSITORY_DATA_UPDATE_PROCESS_H
#define REPOSITORY_DATA_UPDATE_PROCESS_H


#include "AbstractSingleFileServerProcess.h"

#include <String.h>

#include "Model.h"
#include "PackageInfo.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ServerRepositoryDataUpdateProcess"


class ServerRepositoryDataUpdateProcess : public AbstractSingleFileServerProcess {
public:

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
								ServerRepositoryDataUpdateProcess(
									Model* model, const BString& dataServer,
									uint32 serverProcessOptions);
// SPDX-SnippetEnd
	virtual						~ServerRepositoryDataUpdateProcess();

			const char*			Name() const;
			const BString		Description();

protected:
			status_t			GetStandardMetaDataPath(BPath& path) const;
			void				GetStandardMetaDataJsonPath(
									BString& jsonPath) const;

			BString				UrlPathComponent();
			status_t			ProcessLocalData();
			status_t			GetLocalPath(BPath& path) const;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			BString				DataServer() const;
// SPDX-SnippetEnd

private:
			Model*				fModel;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			BString				fDataServer;
			BString				fName;
// SPDX-SnippetEnd

};

#endif // REPOSITORY_DATA_UPDATE_PROCESS_H

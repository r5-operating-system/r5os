/*
 * Copyright 2017-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef SERVER_ICON_EXPORT_UPDATE_PROCESS_H
#define SERVER_ICON_EXPORT_UPDATE_PROCESS_H


#include <String.h>

#include "AbstractSingleFileServerProcess.h"
#include "Model.h"


class ServerIconExportUpdateProcess : public AbstractSingleFileServerProcess {
public:

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
								ServerIconExportUpdateProcess(
									Model* model, const BString& dataServer,
									uint32 serverProcessOptions);
// SPDX-SnippetEnd
	virtual						~ServerIconExportUpdateProcess();

			const char*			Name() const;
			const BString		Description();

	virtual status_t			ProcessLocalData();

	virtual	status_t			GetLocalPath(BPath& path) const;
	virtual	status_t			IfModifiedSinceHeaderValue(
									BString& headerValue);


	virtual	status_t			GetStandardMetaDataPath(BPath& path) const;
	virtual	void				GetStandardMetaDataJsonPath(
									BString& jsonPath) const;

protected:
	virtual	BString				UrlPathComponent();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	virtual	BString				DataServer() const;
// SPDX-SnippetEnd

private:
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	static	status_t			_GunzipIfNeeded(const BPath& path);
// SPDX-SnippetEnd

			Model*				fModel;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			BString				fDataServer;
			BString				fName;
// SPDX-SnippetEnd

};

#endif // SERVER_ICON_EXPORT_UPDATE_PROCESS_H

/*
 * Copyright 2013-2014, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2016-2025, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef DEPOT_INFO_H
#define DEPOT_INFO_H


#include <vector>

#include <String.h>
#include <Referenceable.h>

#include "PackageInfo.h"


class DepotInfoBuilder;


/*!	Instances of this class should not be created directly; instead use the
	DepotInfoBuilder class as a builder-constructor.
*/
class DepotInfo : public BReferenceable {
friend class DepotInfoBuilder;

public:
								DepotInfo();
								DepotInfo(const BString& name);
								DepotInfo(const DepotInfo& other);

			bool				operator==(const DepotInfo& other) const;
			bool				operator!=(const DepotInfo& other) const;

			const BString&		Name() const;
			const BString&		Identifier() const;
			const BString&		WebAppRepositoryCode() const;
			const BString&		WebAppRepositorySourceCode() const;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The repository's priority as the solver uses it: a lower number
			// comes first (docs/design/APPSOLUTELY.md, P1 and S3).
			uint8				Priority() const;
			// The key of the data server (ServerSettings) that knows this
			// depot; empty when no server knows it.
			const BString&		DataServer() const;
			// The depot is only on a data server: no package repository of
			// the Package Kit carries it, so its apps cannot be installed.
			bool				IsListedWithoutRepository() const;
// SPDX-SnippetEnd

private:
			void				SetIdentifier(const BString& value);
			void				SetWebAppRepositoryCode(const BString& code);
			void				SetWebAppRepositorySourceCode(const BString& code);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void				SetPriority(uint8 value);
			void				SetDataServer(const BString& value);
			void				SetListedWithoutRepository(bool value);
// SPDX-SnippetEnd

private:
			BString				fName;
			BString				fIdentifier;
			BString				fWebAppRepositoryCode;
			BString				fWebAppRepositorySourceCode;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			uint8				fPriority = 0;
			BString				fDataServer;
			bool				fListedWithoutRepository = false;
// SPDX-SnippetEnd
};


typedef BReference<DepotInfo> DepotInfoRef;


class DepotInfoBuilder
{
public:
								DepotInfoBuilder();
								DepotInfoBuilder(const DepotInfoRef& value);
	virtual						~DepotInfoBuilder();

			DepotInfoRef		BuildRef() const;

			DepotInfoBuilder&	WithName(const BString& value);
			DepotInfoBuilder&	WithIdentifier(const BString& value);
			DepotInfoBuilder&	WithWebAppRepositoryCode(const BString& value);
			DepotInfoBuilder&	WithWebAppRepositorySourceCode(const BString& value);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			DepotInfoBuilder&	WithPriority(uint8 value);
			DepotInfoBuilder&	WithDataServer(const BString& value);
			DepotInfoBuilder&	WithListedWithoutRepository(bool value);
// SPDX-SnippetEnd

private:
			void				_InitFromSource();
			void				_Init(const DepotInfo* value);

private:
			DepotInfoRef		fSource;
			BString				fName;
			BString				fIdentifier;
			BString				fWebAppRepositoryCode;
			BString				fWebAppRepositorySourceCode;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			uint8				fPriority = 0;
			BString				fDataServer;
			bool				fListedWithoutRepository = false;
// SPDX-SnippetEnd
};


#endif // DEPOT_INFO_H

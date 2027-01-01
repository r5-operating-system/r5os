/*
 * Copyright 2017-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "ServerRepositoryDataUpdateProcess.h"

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <Architecture.h>
// SPDX-SnippetEnd
#include <AutoDeleter.h>
#include <Catalog.h>

#include "DumpExportRepositoryJsonListener.h"
#include "DumpExportRepositoryModel.h"
#include "Logger.h"
#include "PackageInfo.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "ServerSettings.h"
// SPDX-SnippetEnd
#include "StorageUtils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ServerRepositoryDataUpdateProcess"


/*! This repository listener (not at the JSON level) is feeding in the
	repositories as they are parsed and processing them.  Processing
	includes finding the matching depot record and coupling the data
	from the server with the data about the depot.
*/

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
class DepotMatchingRepositoryListener : public DumpExportRepositoryListener {
public:
								DepotMatchingRepositoryListener(Model* model,
									const BString& dataServer, Stoppable* stoppable);
	virtual						~DepotMatchingRepositoryListener();

	virtual	bool				Handle(DumpExportRepositoryRef item);
			void				Handle(DumpExportRepositoryRef repository,
									DumpExportRepositorySourceRef repositorySource);
			bool				Handle(const BString& identifier,
									DumpExportRepositoryRef repository,
									DumpExportRepositorySourceRef repositorySource);
	virtual	void				Complete();

private:
			void				_SetupRepositoryData(
									DepotInfoRef& depot,
									DumpExportRepositoryRef repository,
									DumpExportRepositorySourceRef repositorySource);
			void				_AddDepotWithoutRepository(
									DumpExportRepositoryRef repository,
									DumpExportRepositorySourceRef repositorySource);

private:
			Model*				fModel;
			BString				fDataServer;
			Stoppable*			fStoppable;
			std::vector<DepotInfoRef>
								fDepots;
};


DepotMatchingRepositoryListener::DepotMatchingRepositoryListener(Model* model,
	const BString& dataServer, Stoppable* stoppable)
	:
	fModel(model),
	fDataServer(dataServer),
	fStoppable(stoppable),
	fDepots()
{
}
// SPDX-SnippetEnd


DepotMatchingRepositoryListener::~DepotMatchingRepositoryListener()
{
}


void
DepotMatchingRepositoryListener::_SetupRepositoryData(DepotInfoRef& depot,
	DumpExportRepositoryRef repository, DumpExportRepositorySourceRef repositorySource)
{
	BString repositoryCode = repository->Code();
	BString repositorySourceCode = repositorySource->Code();

	DepotInfoBuilder depotBuilder(depot);

	depotBuilder.WithWebAppRepositoryCode(repositoryCode);
	depotBuilder.WithWebAppRepositorySourceCode(repositorySourceCode);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	depotBuilder.WithDataServer(fDataServer);
// SPDX-SnippetEnd

	DepotInfoRef depotInfo = depotBuilder.BuildRef();
	fDepots.push_back(depotInfo);

	if (Logger::IsDebugEnabled()) {
		HDDEBUG("[DepotMatchingRepositoryListener] associated depot [%s] (%s) "
				"with server repository source [%s] (%s)",
			depot->Name().String(), depot->Identifier().String(), repositorySourceCode.String(),
			repositorySource->Identifier().String());
	} else {
		HDINFO("[DepotMatchingRepositoryListener] associated depot [%s] with "
			   "server repository source [%s]",
			depot->Name().String(), repositorySourceCode.String());
	}
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Returns true when a depot of this computer has the identifier.
*/
bool
DepotMatchingRepositoryListener::Handle(const BString& identifier,
	DumpExportRepositoryRef repository, DumpExportRepositorySourceRef repositorySource)
{
	if (!identifier.IsEmpty()) {
		DepotInfoRef depotForIdentifier = fModel->DepotForIdentifier(identifier);

		if (depotForIdentifier.IsSet()) {
			_SetupRepositoryData(depotForIdentifier, repository, repositorySource);
			return true;
		}
	}

	return false;
}


void
DepotMatchingRepositoryListener::Handle(DumpExportRepositoryRef repository,
	DumpExportRepositorySourceRef repositorySource)
{
	bool matched = false;

	if (repositorySource->IsSetIdentifier())
		matched = Handle(repositorySource->Identifier(), repository, repositorySource) || matched;

	// there may be additional identifiers for the remote repository and
	// these should also be taken into consideration.

	for (int32 i = 0; i < repositorySource->CountExtraIdentifiers(); i++) {
		matched = Handle(repositorySource->ExtraIdentifiersItemAt(i), repository,
			repositorySource) || matched;
	}

	if (!matched && ServerSettings::DataServerListsWithoutRepository(fDataServer))
		_AddDepotWithoutRepository(repository, repositorySource);
}


/*!	A source that this data server lists and that no package repository of
	this computer carries (R5's own apps before R5's package source exists,
	#4576). It is shown, so the person sees R5's apps, but its apps cannot be
	installed. Only a source for this computer's architecture is taken.
*/
void
DepotMatchingRepositoryListener::_AddDepotWithoutRepository(DumpExportRepositoryRef repository,
	DumpExportRepositorySourceRef repositorySource)
{
	if (!repositorySource->IsSetIdentifier())
		return;

	if (repositorySource->IsSetArchitectureCode()
		&& repositorySource->ArchitectureCode() != get_architecture()) {
		return;
	}

	BString name = ServerSettings::DataServerListedSource(fDataServer);

	if (name.IsEmpty())
		return;

	if (fModel->DepotForName(name).IsSet()) {
		HDINFO("[DepotMatchingRepositoryListener] a depot [%s] exists already; the source [%s] "
			"is not added", name.String(), repositorySource->Identifier().String());
		return;
	}

	DepotInfoRef depot = DepotInfoBuilder()
		.WithName(name)
		.WithIdentifier(repositorySource->Identifier())
		.WithPriority(ServerSettings::DataServerPriority(fDataServer))
		.WithListedWithoutRepository(true)
		.BuildRef();

	_SetupRepositoryData(depot, repository, repositorySource);
}
// SPDX-SnippetEnd


bool
DepotMatchingRepositoryListener::Handle(DumpExportRepositoryRef repository)
{
	int32 i;
	for (i = 0; i < repository->CountRepositorySources(); i++)
		Handle(repository, repository->RepositorySourcesItemAt(i));
	return !fStoppable->WasStopped();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Each data server has its own process; a depot that one server does not
	know keeps what another server gave it.
*/
void
DepotMatchingRepositoryListener::Complete()
{
	fModel->MergeDepots(fDepots);
}


ServerRepositoryDataUpdateProcess::ServerRepositoryDataUpdateProcess(Model* model,
	const BString& dataServer, uint32 serverProcessOptions)
	:
	AbstractSingleFileServerProcess(serverProcessOptions),
	fModel(model),
	fDataServer(dataServer)
{
	fName.SetToFormat("ServerRepositoryDataUpdateProcess<%s>", dataServer.String());
}
// SPDX-SnippetEnd


ServerRepositoryDataUpdateProcess::~ServerRepositoryDataUpdateProcess()
{
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
const char*
ServerRepositoryDataUpdateProcess::Name() const
{
	return fName.String();
}
// SPDX-SnippetEnd


const BString
ServerRepositoryDataUpdateProcess::Description()
{
	return B_TRANSLATE("Synchronizing meta-data about repositories");
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
BString
ServerRepositoryDataUpdateProcess::UrlPathComponent()
{
	BString result;
	result.SetToFormat("/__repository/all-%s.json.gz",
		ServerSettings::DataServerLanguage(fDataServer, fModel->PreferredLanguage()->ID()));
	return result;
}


status_t
ServerRepositoryDataUpdateProcess::GetLocalPath(BPath& path) const
{
	return StorageUtils::DumpExportRepositoryDataPath(path, fDataServer,
		ServerSettings::DataServerLanguage(fDataServer, fModel->PreferredLanguage()->ID()));
}


BString
ServerRepositoryDataUpdateProcess::DataServer() const
{
	return fDataServer;
}
// SPDX-SnippetEnd


status_t
ServerRepositoryDataUpdateProcess::ProcessLocalData()
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	DepotMatchingRepositoryListener* itemListener
		= new DepotMatchingRepositoryListener(fModel, fDataServer, this);
	// SPDX-SnippetEnd
	ObjectDeleter<DepotMatchingRepositoryListener> itemListenerDeleter(itemListener);

	BulkContainerDumpExportRepositoryJsonListener* listener
		= new BulkContainerDumpExportRepositoryJsonListener(itemListener);
	ObjectDeleter<BulkContainerDumpExportRepositoryJsonListener> listenerDeleter(listener);

	BPath localPath;
	status_t result = GetLocalPath(localPath);

	if (result != B_OK)
		return result;

	result = ParseJsonFromFileWithListener(listener, localPath);

	if (result != B_OK)
		return result;

	return listener->ErrorStatus();
}


status_t
ServerRepositoryDataUpdateProcess::GetStandardMetaDataPath(BPath& path) const
{
	return GetLocalPath(path);
}


void
ServerRepositoryDataUpdateProcess::GetStandardMetaDataJsonPath(BString& jsonPath) const
{
	jsonPath.SetTo("$.info");
}

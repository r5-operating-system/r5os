/*
 * Copyright 2017-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "ServerPkgDataUpdateProcess.h"

#include <AutoDeleter.h>
#include <Catalog.h>
#include <StopWatch.h>

#include "DumpExportPkgJsonListener.h"
#include "DumpExportPkgModel.h"
#include "HaikuDepotConstants.h"
#include "Logger.h"
#include "PackageUtils.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "ServerSettings.h"
// SPDX-SnippetEnd
#include "StorageUtils.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ServerPkgDataUpdateProcess"


static std::size_t kPackageBatchSize = 100;

static uint32 kPackageChangeMask = PKG_CHANGED_RATINGS | PKG_CHANGED_SCREENSHOTS
	| PKG_CHANGED_CLASSIFICATION | PKG_CHANGED_LOCALIZED_TEXT | PKG_CHANGED_LOCAL_INFO
	| PKG_CHANGED_CORE_INFO;


/*!	This package listener (not at the JSON level) is feeding in the
	packages as they are parsed and processing them.
*/

class PackageFillingPkgListener : public DumpExportPkgListener {
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
public:
								PackageFillingPkgListener(Model* model,
									const DepotInfoRef& depot, Stoppable* stoppable);
	virtual						~PackageFillingPkgListener();
// SPDX-SnippetEnd

	virtual	bool				Handle(DumpExportPkgRef item);
	virtual	void				Complete();

			uint32				Count();

private:
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			ScreenshotInfoRef	_CreateScreenshot(DumpExportPkgScreenshot* screenshot);
			const PackageInfoRef
								_CreatePackage(const DumpExportPkg* pkg);
// SPDX-SnippetEnd

			void				_FlushUpdatedPackages();

			const PackageInfoRef
								_PackageForName(const BString& name) const;
			const PackageInfoRef
								_CreateUpdatePackage(const PackageInfoRef& package,
                                	const DumpExportPkg* pkg);

			void				_InitCategories();

private:
			Model*				fModel;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			DepotInfoRef		fDepot;
// SPDX-SnippetEnd
			std::map<BString, CategoryRef>
								fCategories;
			std::vector<PackageInfoRef>
								fUpdatedPackages;
			Stoppable*			fStoppable;
			uint32				fCount;
			bool				fDebugEnabled;
};


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
PackageFillingPkgListener::PackageFillingPkgListener(Model* model, const DepotInfoRef& depot,
	Stoppable* stoppable)
	:
	fModel(model),
	fDepot(depot),
	fStoppable(stoppable),
	fCount(0),
	fDebugEnabled(Logger::IsDebugEnabled())
{
	_InitCategories();
}
// SPDX-SnippetEnd


PackageFillingPkgListener::~PackageFillingPkgListener()
{
}


void
PackageFillingPkgListener::_InitCategories()
{
	std::vector<CategoryRef> categories = fModel->Categories();
	std::vector<CategoryRef>::const_iterator it;

	for (it = categories.begin(); it != categories.end(); it++) {
		const CategoryRef& category = *it;
		fCategories[category->Code()] = category;
	}

	if (fCategories.empty())
		HDERROR("there are no categories present");
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	The package of this depot only: another source with the same name keeps
	its own data (S3).
*/
const PackageInfoRef
PackageFillingPkgListener::_PackageForName(const BString& name) const
{
	return fModel->PackageForNameAndDepot(name, fDepot->Name());
}


/*!	A package that only the data server knows (a depot listed without a
	package repository): made from the server's data, so the person sees the
	app. It has no local file and cannot be installed.
*/
const PackageInfoRef
PackageFillingPkgListener::_CreatePackage(const DumpExportPkg* pkg)
{
	PackageCoreInfoBuilder coreInfoBuilder = PackageCoreInfoBuilder()
		.WithDepotName(fDepot->Name());

	if (pkg->CountPkgVersions() != 0) {
		DumpExportPkgVersion* pkgVersion = pkg->PkgVersionsItemAt(0);

		if (pkgVersion->IsSetMajor()) {
			BPackageKit::BPackageVersion version(pkgVersion->Major(),
				pkgVersion->IsSetMinor() ? pkgVersion->Minor() : BString(),
				pkgVersion->IsSetMicro() ? pkgVersion->Micro() : BString(),
				pkgVersion->IsSetPreRelease() ? pkgVersion->PreRelease() : BString(),
				pkgVersion->IsSetRevision() ? static_cast<uint32>(pkgVersion->Revision()) : 0);
			coreInfoBuilder.WithVersion(PackageVersionRef(new PackageVersion(version), true));
		}

		if (pkgVersion->IsSetArchitectureCode())
			coreInfoBuilder.WithArchitecture(pkgVersion->ArchitectureCode());
	}

	return PackageInfoBuilder(pkg->Name())
		.WithCoreInfo(coreInfoBuilder.BuildRef())
		.WithLocalizedText(PackageLocalizedTextBuilder().WithTitle(pkg->Name()).BuildRef())
		.WithLocalInfo(PackageLocalInfoBuilder().BuildRef())
		.BuildRef();
}
// SPDX-SnippetEnd


void
PackageFillingPkgListener::_FlushUpdatedPackages()
{
	fModel->AddPackagesWithChange(fUpdatedPackages, kPackageChangeMask);
	fUpdatedPackages.clear();
}


/*!	This method will produce a new package with the data provided by the
	server.
*/
const PackageInfoRef
PackageFillingPkgListener::_CreateUpdatePackage(const PackageInfoRef& package,
	const DumpExportPkg* pkg)
{
	int32 i;

	PackageClassificationInfoBuilder classificationInfoBuilder(
		package->PackageClassificationInfo());
	PackageLocalizedTextBuilder localizedTextBuilder(package->LocalizedText());
	PackageLocalInfoBuilder localInfoBuilder(package->LocalInfo());
	PackageCoreInfoBuilder coreInfoBuilder(package->CoreInfo());
	PackageScreenshotInfoBuilder screenshotInfoBuilder;
		// don't want to start with the existing data; just take what comes from the server.
	PackageUserRatingInfoBuilder userRatingBuilder;

	localizedTextBuilder.WithHasChangelog(pkg->HasChangelog());

	if (0 != pkg->CountPkgVersions()) {

		// this makes the assumption that the only version will be the
		// latest one.

		DumpExportPkgVersion* pkgVersion = pkg->PkgVersionsItemAt(0);

		if (pkgVersion->IsSetTitle())
			localizedTextBuilder.WithTitle(pkgVersion->Title());

		if (pkgVersion->IsSetSummary())
			localizedTextBuilder.WithSummary(pkgVersion->Summary());

		if (pkgVersion->IsSetDescription())
			localizedTextBuilder.WithDescription(pkgVersion->Description());

		if (pkgVersion->IsSetPayloadLength())
			localInfoBuilder.WithSize(static_cast<off_t>(pkgVersion->PayloadLength()));

		if (pkgVersion->IsSetCreateTimestamp()) {
			PackageVersionRef versionRef = PackageUtils::Version(package);

			if (versionRef.IsSet()) {
				PackageVersion* version = versionRef.Get();
				versionRef = PackageVersionRef(
					new PackageVersion(*version, pkgVersion->CreateTimestamp()), true);
			} else {
				versionRef
					= PackageVersionRef(new PackageVersion(pkgVersion->CreateTimestamp()), true);
			}

			coreInfoBuilder.WithVersion(versionRef);
		}
	}

	if (pkg->IsSetDerivedRating()) {
		// TODO; unify the naming here!
		userRatingBuilder.WithSummary(UserRatingSummaryBuilder()
				.WithAverageRating(pkg->DerivedRating())
				.WithRatingCount(pkg->DerivedRatingSampleSize())
				.BuildRef());
	}

	int32 countPkgCategories = pkg->CountPkgCategories();

	for (i = 0; i < countPkgCategories; i++) {
		BString categoryCode = pkg->PkgCategoriesItemAt(i)->Code();
		CategoryRef category = fCategories[categoryCode];

		if (!category.IsSet())
			HDERROR("unable to find the category for [%s]", categoryCode.String());
		else
			classificationInfoBuilder.AddCategory(category);
	}

	if (pkg->IsSetProminenceOrdering())
		classificationInfoBuilder.WithProminence(static_cast<uint32>(pkg->ProminenceOrdering()));

	if (pkg->IsSetIsDesktop())
		classificationInfoBuilder.WithIsDesktop(pkg->IsDesktop());

	if (pkg->IsSetIsNativeDesktop())
		classificationInfoBuilder.WithIsNativeDesktop(pkg->IsNativeDesktop());

	int32 countPkgScreenshots = pkg->CountPkgScreenshots();

	for (i = 0; i < countPkgScreenshots; i++) {
		DumpExportPkgScreenshot* screenshot = pkg->PkgScreenshotsItemAt(i);
		screenshotInfoBuilder.AddScreenshot(_CreateScreenshot(screenshot));
	}

	return PackageInfoBuilder(package)
		.WithScreenshotInfo(screenshotInfoBuilder.BuildRef())
		.WithUserRatingInfo(userRatingBuilder.BuildRef())
		.WithLocalizedText(localizedTextBuilder.BuildRef())
		.WithLocalInfo(localInfoBuilder.BuildRef())
		.WithCoreInfo(coreInfoBuilder.BuildRef())
		.WithPackageClassificationInfo(classificationInfoBuilder.BuildRef())
		.BuildRef();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
ScreenshotInfoRef
PackageFillingPkgListener::_CreateScreenshot(DumpExportPkgScreenshot* screenshot)
{
	ScreenshotInfo* info = new ScreenshotInfo(screenshot->Code(),
		static_cast<int32>(screenshot->Width()), static_cast<int32>(screenshot->Height()),
		static_cast<int32>(screenshot->Length()));
	info->SetDataServer(fDepot->DataServer());
	// Numbers from the network: only a piece that lies in the picture counts.
	// A field the server left out has no value to read.
	int64 left = screenshot->IsSetPartLeft() ? screenshot->PartLeft() : 0;
	int64 top = screenshot->IsSetPartTop() ? screenshot->PartTop() : 0;
	int64 width = screenshot->IsSetPartWidth() ? screenshot->PartWidth() : 0;
	int64 height = screenshot->IsSetPartHeight() ? screenshot->PartHeight() : 0;
	if (left >= 0 && top >= 0 && width > 0 && height > 0
		&& width <= info->Width() && left <= info->Width() - width
		&& height <= info->Height() && top <= info->Height() - height) {
		info->SetPart(BRect(left, top, left + width - 1, top + height - 1),
			screenshot->IsSetPartWhole() && screenshot->PartWhole());
	}
	return ScreenshotInfoRef(info, true);
}
// SPDX-SnippetEnd


uint32
PackageFillingPkgListener::Count()
{
	return fCount;
}


bool
PackageFillingPkgListener::Handle(DumpExportPkgRef pkg)
{
	const BString packageName = pkg->Name();
	PackageInfoRef package = _PackageForName(packageName);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

	if (!package.IsSet() && fDepot->IsListedWithoutRepository())
		package = _CreatePackage(pkg);
// SPDX-SnippetEnd

	if (package.IsSet()) {
		fUpdatedPackages.push_back(_CreateUpdatePackage(package, pkg));
		HDTRACE("did populate data for [%s]", packageName.String());
		fCount++;
	} else {
		HDINFO("[PackageFillingPkgListener] unable to find the pkg [%s]", packageName.String());
	}

	if (fUpdatedPackages.size() > kPackageBatchSize)
		_FlushUpdatedPackages();

	return !fStoppable->WasStopped();
}


void
PackageFillingPkgListener::Complete()
{
	_FlushUpdatedPackages();
}


ServerPkgDataUpdateProcess::ServerPkgDataUpdateProcess(BString depotName, Model* model,
	uint32 serverProcessOptions)
	:
	AbstractSingleFileServerProcess(serverProcessOptions),
	fModel(model),
	fDepotName(depotName)
{
	fName.SetToFormat("ServerPkgDataUpdateProcess<%s>", depotName.String());
	fDescription.SetTo(B_TRANSLATE("Synchronizing package data for repository '%REPO_NAME%'"));
	fDescription.ReplaceAll("%REPO_NAME%", depotName.String());
}


ServerPkgDataUpdateProcess::~ServerPkgDataUpdateProcess()
{
}


const char*
ServerPkgDataUpdateProcess::Name() const
{
	return fName.String();
}


const BString
ServerPkgDataUpdateProcess::Description()
{
	return fDescription.String();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
BString
ServerPkgDataUpdateProcess::UrlPathComponent()
{
	BString urlPath;
	urlPath.SetToFormat("/__pkg/all-%s-%s.json.gz", _DeriveWebAppRepositorySourceCode().String(),
		_LanguageId());
	return urlPath;
}


status_t
ServerPkgDataUpdateProcess::GetLocalPath(BPath& path) const
{
	BString webAppRepositorySourceCode = _DeriveWebAppRepositorySourceCode();

	if (!webAppRepositorySourceCode.IsEmpty())
		return StorageUtils::DumpExportPkgDataPath(path, webAppRepositorySourceCode, _LanguageId());

	return B_ERROR;
}


/*!	The data server of the depot (ServerSettings); empty is Haiku's.
*/
BString
ServerPkgDataUpdateProcess::DataServer() const
{
	const DepotInfoRef depot = fModel->DepotForName(fDepotName);

	if (!depot.IsSet())
		return BString();

	return depot->DataServer();
}


const char*
ServerPkgDataUpdateProcess::_LanguageId() const
{
	return ServerSettings::DataServerLanguage(DataServer(), fModel->PreferredLanguage()->ID());
}
// SPDX-SnippetEnd


status_t
ServerPkgDataUpdateProcess::ProcessLocalData()
{
	BStopWatch watch("ServerPkgDataUpdateProcess::ProcessLocalData", true);

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	const DepotInfoRef depot = fModel->DepotForName(fDepotName);

	if (!depot.IsSet())
		return B_ERROR;

	PackageFillingPkgListener* itemListener = new PackageFillingPkgListener(fModel, depot, this);
	// SPDX-SnippetEnd
	ObjectDeleter<PackageFillingPkgListener> itemListenerDeleter(itemListener);

	BulkContainerDumpExportPkgJsonListener* listener
		= new BulkContainerDumpExportPkgJsonListener(itemListener);
	ObjectDeleter<BulkContainerDumpExportPkgJsonListener> listenerDeleter(listener);

	BPath localPath;
	status_t result = GetLocalPath(localPath);

	if (result != B_OK)
		return result;

	result = ParseJsonFromFileWithListener(listener, localPath);

	if (B_OK != result)
		return result;

	if (Logger::IsInfoEnabled()) {
		double secs = watch.ElapsedTime() / 1000000.0;
		HDINFO("[%s] did process %" B_PRIi32 " packages' data in  (%6.3g secs)", Name(),
			itemListener->Count(), secs);
	}

	return listener->ErrorStatus();
}


status_t
ServerPkgDataUpdateProcess::GetStandardMetaDataPath(BPath& path) const
{
	return GetLocalPath(path);
}


void
ServerPkgDataUpdateProcess::GetStandardMetaDataJsonPath(BString& jsonPath) const
{
	jsonPath.SetTo("$.info");
}


BString
ServerPkgDataUpdateProcess::_DeriveWebAppRepositorySourceCode() const
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Keep the reference: another data server's process may replace the
	// depot in the model at the same time.
	const DepotInfoRef depot = fModel->DepotForName(fDepotName);

	if (!depot.IsSet())
		return BString();
// SPDX-SnippetEnd

	return depot->WebAppRepositorySourceCode();
}


status_t
ServerPkgDataUpdateProcess::RunInternal()
{
	if (_DeriveWebAppRepositorySourceCode().IsEmpty()) {
		HDINFO("[%s] am not updating data for depot [%s] as there is no web app repository source "
			   "code available",
			Name(), fDepotName.String());
		return B_OK;
	}

	return AbstractSingleFileServerProcess::RunInternal();
}

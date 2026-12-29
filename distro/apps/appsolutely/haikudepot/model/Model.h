/*
 * Copyright 2013-2014, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2016-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef MODEL_H
#define MODEL_H


#include <vector>
#include <map>

#include <Locker.h>

#include "DepotInfo.h"
#include "Language.h"
#include "PackageFilter.h"
#include "PackageFilterSpecification.h"
#include "PackageIconDefaultRepository.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "PackageIconServerRepositories.h"
// SPDX-SnippetEnd
#include "PackageInfo.h"
#include "PackageInfoListener.h"
#include "PackageScreenshotRepository.h"
#include "RatingStability.h"
#include "ScreenshotCoordinate.h"
#include "WebAppInterface.h"


class BFile;
class BMessage;
class BPath;


typedef enum package_list_view_mode {
	PROMINENT,
	ALL
} package_list_view_mode;


class ModelListener : public BReferenceable {
public:
	virtual						~ModelListener();

	virtual	void				SelectedPackageChanged() = 0;
	virtual	void				AuthorizationChanged() = 0;
	virtual	void				CategoryListChanged() = 0;
	virtual	void				ScreenshotCached(const ScreenshotCoordinate& coordinate) = 0;
	virtual	void				IconsChanged() = 0;
	virtual	void				PackageFilterChanged() = 0;
	virtual	void				PackageListViewModeChanged() = 0;
	virtual void				CanNicknamePasswordAuthenticateChanged() = 0;
};


typedef BReference<ModelListener> ModelListenerRef;


class PackageConsumer {
public:
	virtual	bool				ConsumePackage(
									const PackageInfoRef& packageInfoRef,
									void* context) = 0;
};


/*!	This class conveys summary information about all the packages that are
	stored in the model.
*/

class PackagesSummary {
public:
								PackagesSummary();
								PackagesSummary(
									bool anyProminentPackages,
									bool anyNativeDesktop,
									bool anyDesktop);
	virtual						~PackagesSummary();

			PackagesSummary&	operator=(const PackagesSummary& other);

			bool				HasAnyProminentPackages() const;
			bool				HasAnyNativeDesktop() const;
			bool				HasAnyDesktop() const;

private:
			bool				fAnyProminentPackages;
			bool				fAnyNativeDesktop;
			bool				fAnyDesktop;

};


class Model : public PackageScreenshotRepositoryListener {
public:
								Model();
	virtual						~Model();

			void				Clear();

			PackageInfoRef		SelectedPackage() const;
			void				SetSelectedPackage(const PackageInfoRef& package);
			void				ClearSelectedPackage();

			void				AddListener(const ModelListenerRef& listener);
			void				AddPackageListener(const PackageInfoListenerRef& packageListener);

			PackageScreenshotRepository*
								GetPackageScreenshotRepository();

			void				SetFilterSpecification(const PackageFilterSpecificationRef& value);
	const 	PackageFilterSpecificationRef
								FilterSpecification() const;
			PackageFilterRef	Filter() const;

			PackageIconRepositoryRef
								IconRepository();
			void				SetIconRepository(PackageIconRepositoryRef value);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void				SetIconRepository(const BString& dataServer,
									const PackageIconTarRepositoryRef& repository);
// SPDX-SnippetEnd

			const std::vector<PackageInfoRef>
								Packages() const;
			const std::vector<PackageInfoRef>
								FilteredPackages() const;
			void				AddPackage(const PackageInfoRef& package);
			void				AddPackageWithChange(const PackageInfoRef& package,
									uint32 changeMask);
			void				AddPackages(const std::vector<PackageInfoRef>& packages);
			void				AddPackagesWithChange(const std::vector<PackageInfoRef>& packages,
									uint32 changesMask);
			const PackageInfoRef
								PackageForName(const BString& name) const;
			bool				HasPackage(const BString& packageName) const;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Versions per source (docs/design/APPSOLUTELY.md, S3): every
			// source keeps its own package of a name. Packages(),
			// FilteredPackages() without a depot filter and
			// PackageForName() give the store's pick, the package of the
			// source with the best priority (R5 first, P1).
	const	std::vector<PackageInfoRef>
								AllPackages() const;
	const	std::vector<PackageInfoRef>
								PackagesForName(const BString& name) const;
	const	PackageInfoRef		PackageForNameAndDepot(const BString& name,
									const BString& depotName) const;
// SPDX-SnippetEnd
	const	PackagesSummary		GeneratePackagesSummary() const;

	const	LanguageRef			PreferredLanguage() const;
			void				SetPreferredLanguage(const LanguageRef& value);
	const	std::vector<LanguageRef>
								Languages() const;
			void				SetLanguagesAndPreferred(const std::vector<LanguageRef>& value,
									const LanguageRef& preferred);

			void				SetDepots(const DepotInfoRef& depot);
			void				SetDepots(const std::vector<DepotInfoRef>& depots);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void				MergeDepots(const std::vector<DepotInfoRef>& depots);
// SPDX-SnippetEnd
	const	std::vector<DepotInfoRef>
								Depots() const;
	const DepotInfoRef			DepotForName(const BString& name) const;
	const DepotInfoRef			DepotForIdentifier(const BString& identifier) const;

	const	std::vector<CategoryRef>
								Categories() const;
			void				SetCategories(const std::vector<CategoryRef> value);
			bool				HasCategories();

	const	std::vector<RatingStabilityRef>
								RatingStabilities() const;
			void				SetRatingStabilities(const std::vector<RatingStabilityRef> value);

			void				SetPackageListViewMode(
									package_list_view_mode mode);
			package_list_view_mode
								PackageListViewMode() const;

			void				SetCanShareAnonymousUsageData(bool value);
			bool				CanShareAnonymousUsageData() const;

			void				SetCanNicknamePasswordAuthenticate(bool value);
			bool				CanNicknamePasswordAuthenticate();

			bool				CanPopulatePackage(const PackageInfoRef& package);

			void				SetCredentials(const UserCredentials& credentials);
	const	BString&			Nickname();
			WebAppInterfaceRef	WebApp();

			// PackageScreenshotRepositoryListener
    virtual	void				ScreenshotCached(const ScreenshotCoordinate& coord);


private:
			uint32				_ChangeDiff(const PackageInfoRef& package);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void				_PutPackage(const PackageInfoRef& package);
			bool				_RanksBefore(const PackageInfoRef& a,
									const PackageInfoRef& b) const;
			void				_AddDepot(const DepotInfoRef& depot);
// SPDX-SnippetEnd

			void				_AddRatingStability(
									const RatingStabilityRef& value);

			void				_MaybeLogJsonRpcError(
									const BMessage &responsePayload,
									const char *sourceDescription) const;

			void				_NotifySelectedPackageChanged();
			void				_NotifyPackageFilterChanged();
			void				_NotifyIconsChanged();
			void				_NotifyAuthorizationChanged();
			void				_NotifyCategoryListChanged();
			void				_NotifyPackageChange(const PackageChangeEvent& event);
			void				_NotifyPackageChanges(const PackageChangeEvents& events);
			void				_NotifyPackageListViewModeChanged();
			void				_NotifyCanNicknamePasswordAuthenticateChanged();


private:
	mutable	BLocker				fLock;

			BString				fSelectedPackageName;

			LanguageRef			fPreferredLanguage;

			std::map<BString, DepotInfoRef>
								fDepots;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// By name; per name the packages of every source, the store's
			// pick first.
			std::map<BString, std::vector<PackageInfoRef> >
								fPackages;
// SPDX-SnippetEnd

			std::vector<CategoryRef>
								fCategories;
			std::vector<RatingStabilityRef>
								fRatingStabilities;

			package_list_view_mode
								fPackageListViewMode;

			bool				fCanShareAnonymousUsageData;

			bool				fCanNicknamePasswordAuthenticate;

			WebAppInterfaceRef	fWebApp;

			PackageFilterSpecificationRef
								fFilterSpecification;
			PackageFilterRef	fFilter;

			std::vector<LanguageRef>
								fLanguages;
			PackageIconRepositoryRef
								fIconRepository;
			PackageScreenshotRepository*
								fPackageScreenshotRepository;

			std::vector<ModelListenerRef>
								fListeners;

			std::vector<PackageInfoListenerRef>
								fPackageListeners;
};


#endif // MODEL_H

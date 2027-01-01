/*
 * Copyright 2022-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "PackageKitUtils.h"

#include <Catalog.h>

#include <package/CommitTransactionResult.h>

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "Logger.h"
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PackageKitUtils"


using namespace BPackageKit;
using namespace BPackageKit::BPrivate;
using namespace BPackageKit::BManager::BPrivate;


/*static*/ status_t
PackageKitUtils::DeriveLocalFilePath(const PackageInfoRef package, BPath& path)
{
	if (!package.IsSet())
		return B_ERROR;

	PackageLocalInfoRef localInfo = package->LocalInfo();

	if (localInfo.IsSet() && localInfo->IsLocalFile()) {
		path.SetTo(localInfo->LocalFilePath());
		return B_OK;
	}

	path.Unset();
	BPackageInstallationLocation installationLocation = DeriveInstallLocation(package);
	directory_which which;
	status_t result = _DeriveDirectoryWhich(installationLocation, &which);

	if (result == B_OK)
		result = find_directory(which, &path);

	if (result == B_OK)
		path.Append(localInfo->FileName());

	return result;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*static*/ status_t
PackageKitUtils::_DeriveDirectoryWhich(BPackageInstallationLocation location,
	directory_which* which)
{
	switch (location) {
		case B_PACKAGE_INSTALLATION_LOCATION_SYSTEM:
			*which = B_SYSTEM_PACKAGES_DIRECTORY;
			break;
		default:
			// R5 has no home packagefs; HaikuDepot stopped in the debugger.
			HDERROR("unsupported package installation location [%" B_PRId32 "]",
				static_cast<int32>(location));
			return B_BAD_VALUE;
	}
	return B_OK;
}


/*static*/ BPackageInstallationLocation
PackageKitUtils::DeriveInstallLocation(const PackageInfoRef package)
{
	// Already installed or not, a package is in the system location: R5 has
	// no other (StoreInstallLocation()).
	return StoreInstallLocation();
}


/*static*/ BPackageInstallationLocation
PackageKitUtils::StoreInstallLocation()
{
	return B_PACKAGE_INSTALLATION_LOCATION_SYSTEM;
}
// SPDX-SnippetEnd


/*static*/ PackageInfoRef
PackageKitUtils::CreatePackageInfo(const BPackageInfo& info)
{
	PackageCoreInfoBuilder coreInfoBuilder = PackageCoreInfoBuilder()
												 .WithArchitecture(info.ArchitectureName())
												 .WithVersion(new PackageVersion(info.Version()))
												 .WithPublisher(CreatePublisherInfo(info));
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	coreInfoBuilder.WithLicense(LicenseText(info));
// SPDX-SnippetEnd

	PackageLocalizedTextBuilder localizedTextBuilder = PackageLocalizedTextBuilder()
														   .WithTitle(info.Name())
														   .WithSummary(info.Summary())
														   .WithDescription(info.Description());

	// TODO: Retrieve local file size
	PackageLocalInfoBuilder localInfoBuilder
		= PackageLocalInfoBuilder().WithFlags(info.Flags()).WithFileName(info.FileName());

	return PackageInfoBuilder(info.Name())
		.WithCoreInfo(coreInfoBuilder.BuildRef())
		.WithLocalizedText(localizedTextBuilder.BuildRef())
		.WithLocalInfo(localInfoBuilder.BuildRef())
		.BuildRef();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*static*/ BString
PackageKitUtils::LicenseText(const BPackageInfo& info)
{
	BString text;
	const BStringList& licenses = info.LicenseList();
	for (int32 i = 0; i < licenses.CountStrings(); i++) {
		if (!text.IsEmpty())
			text << ", ";
		text << licenses.StringAt(i);
	}
	return text;
}
// SPDX-SnippetEnd


/*static*/ PackagePublisherInfoRef
PackageKitUtils::CreatePublisherInfo(const BPackageInfo& info)
{
	BString publisherURL;
	if (info.URLList().CountStrings() > 0)
		publisherURL = info.URLList().StringAt(0);

	BString publisherName = info.Vendor();
	const BStringList& copyrightList = info.CopyrightList();
	if (!copyrightList.IsEmpty()) {
		publisherName = "";

		for (int32 i = 0; i < copyrightList.CountStrings(); i++) {
			if (!publisherName.IsEmpty())
				publisherName << ", ";
			publisherName << copyrightList.StringAt(i);
		}
	}
	if (!publisherName.IsEmpty())
		publisherName.Prepend("© ");

	PackagePublisherInfoRef result(new PackagePublisherInfo(publisherName, publisherURL), true);
	return result;
}


/*!	This method will convert the exception into a string that is suitable for use in a human
 *	readable message included as part of a BAlert message.
 */
/*static*/ BString
PackageKitUtils::ExceptionToAlertString(const BFatalErrorException* fatalEx)
{
	BString result = "";

	result << fatalEx->Message();

	if (!fatalEx->Details().IsEmpty()) {
		if (!result.IsEmpty())
			result << '\n';
		BString detailsTemplate = B_TRANSLATE("Details: %Details%");
		detailsTemplate.ReplaceAll("%Details%", fatalEx->Details());
		result << detailsTemplate;
	}

	if (fatalEx->Error() != B_OK) {
		if (!result.IsEmpty())
			result << '\n';
		BString errnoStr;
		errnoStr.SetToFormat("%" B_PRId32, fatalEx->Error());
		BString errorTemplate = B_TRANSLATE("Error: %Errstr% (%Errno%)");
		errorTemplate.ReplaceAll("%Errno%", errnoStr);
		errorTemplate.ReplaceAll("%Errstr%", strerror(fatalEx->Error()));
		result << errorTemplate;
	}

	if (fatalEx->HasCommitTransactionFailed()) {
		if (!result.IsEmpty())
			result << '\n';
		BCommitTransactionResult txnResult = fatalEx->CommitTransactionResult();
		BString txnResultTemplate = B_TRANSLATE("Transaction Result: %TxnResultFullErrorMessage%");
		txnResultTemplate.ReplaceAll("%TxnResultFullErrorMessage%", txnResult.FullErrorMessage());
		result << txnResultTemplate;
	}

	if (result.IsEmpty())
		result << "???";

	return result;
}


/*!	This method will convert the exception into a string that is suitable for use in a human
 *	readable message included as part of a log message.
 */
/*static*/ BString
PackageKitUtils::ExceptionToLogString(const BFatalErrorException* fatalEx)
{
	BString result = "";

	result << fatalEx->Message();

	if (!fatalEx->Details().IsEmpty()) {
		if (!result.IsEmpty())
			result << ", ";
		result << "details: [" << fatalEx->Details() << "]";
	}

	if (fatalEx->Error() != B_OK) {
		if (!result.IsEmpty())
			result << ", ";
		result << "errno: " << fatalEx->Error() << ", errstr: " << strerror(fatalEx->Error());
	}

	if (fatalEx->HasCommitTransactionFailed()) {
		if (!result.IsEmpty())
			result << ", ";
		BCommitTransactionResult txnResult = fatalEx->CommitTransactionResult();
		result << "txn-result: " << txnResult.FullErrorMessage();
	}

	if (result.IsEmpty())
		result << "???";

	return result;
}

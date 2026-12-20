/*
 * Copyright 2013, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2013, Rene Gollent, <rene@gollent.com>
 * Copyright 2020-2026, Andrew Lindesay <apl@lindesay.co.nz>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "AbstractPackageProcess.h"

#include "Logger.h"
#include "Model.h"
#include "PackageKitUtils.h"


using namespace BPackageKit;


AbstractPackageProcess::AbstractPackageProcess(const BString& packageName, Model* model)
	:
	fPackageName(packageName),
	fModel(model)
{
}


AbstractPackageProcess::~AbstractPackageProcess()
{
}


int32
AbstractPackageProcess::InstallLocation() const
{
	PackageInfoRef package = FindPackageByName(fPackageName);
	if (package.IsSet())
		return PackageKitUtils::DeriveInstallLocation(package.Get());
	return B_PACKAGE_INSTALLATION_LOCATION_SYSTEM;
}


PackageInfoRef
AbstractPackageProcess::FindPackageByName(const BString& packageName) const
{
	return fModel->PackageForName(packageName);
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
void
AbstractPackageProcess::SetPackageState(const BString& packageName, PackageState state)
{
	// The Package Kit does not record which source an installed package
	// came from, so every source of this name shows the same state.
	std::vector<PackageInfoRef> packages = fModel->PackagesForName(packageName);

	if (!packages.empty()) {
		std::vector<PackageInfoRef>::const_iterator it;
		for (it = packages.begin(); it != packages.end(); it++) {
			PackageLocalInfoRef localInfo
				= PackageLocalInfoBuilder((*it)->LocalInfo()).WithState(state).BuildRef();
			fModel->AddPackage(PackageInfoBuilder(*it).WithLocalInfo(localInfo).BuildRef());
		}
	} else {
		HDERROR("setting state, but the package [%s] is not present", packageName.String());
	}
}
// SPDX-SnippetEnd


void
AbstractPackageProcess::ClearPackageInstallationLocations(const BString& packageName)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	std::vector<PackageInfoRef> packages = fModel->PackagesForName(packageName);

	if (!packages.empty()) {
		std::vector<PackageInfoRef>::const_iterator it;
		for (it = packages.begin(); it != packages.end(); it++) {
			PackageLocalInfoRef localInfo = PackageLocalInfoBuilder((*it)->LocalInfo())
				.ClearInstallationLocations().BuildRef();
			fModel->AddPackage(PackageInfoBuilder(*it).WithLocalInfo(localInfo).BuildRef());
		}
	} else {
		HDERROR("clearing installation locations, but the package [%s] is not present",
			packageName.String());
	}
// SPDX-SnippetEnd
}

/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "PackageIconServerRepositories.h"

#include "ServerSettings.h"


PackageIconServerRepositories::PackageIconServerRepositories()
{
}


PackageIconServerRepositories::PackageIconServerRepositories(
	const PackageIconServerRepositories& other)
	:
	fRepositories(other.fRepositories)
{
}


PackageIconServerRepositories::~PackageIconServerRepositories()
{
}


PackageIconServerRepositories*
PackageIconServerRepositories::WithRepository(const BString& dataServer,
	const PackageIconTarRepositoryRef& repository) const
{
	PackageIconServerRepositories* result = new PackageIconServerRepositories(*this);
	result->fRepositories[dataServer] = repository;
	return result;
}


status_t
PackageIconServerRepositories::GetIcon(const BString& pkgName, uint32 size,
	BitmapHolderRef& bitmapHolderRef)
{
	for (int32 i = 0; i < ServerSettings::CountDataServers(); i++) {
		std::map<BString, PackageIconTarRepositoryRef>::const_iterator it
			= fRepositories.find(ServerSettings::DataServerAt(i));

		if (it != fRepositories.end() && it->second->HasIcon(pkgName))
			return it->second->GetIcon(pkgName, size, bitmapHolderRef);
	}

	return fDefaultRepository.GetIcon(pkgName, size, bitmapHolderRef);
}

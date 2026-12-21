/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef PACKAGE_ICON_SERVER_REPOSITORIES_H
#define PACKAGE_ICON_SERVER_REPOSITORIES_H


#include <map>

#include <Referenceable.h>
#include <String.h>
#include <SupportDefs.h>

#include "BitmapHolder.h"
#include "PackageIconDefaultRepository.h"
#include "PackageIconRepository.h"
#include "PackageIconTarRepository.h"


typedef BReference<PackageIconTarRepository> PackageIconTarRepositoryRef;


/*!	The icons of every data server (ServerSettings) together. An icon is taken
	from the first server, in the servers' order (R5 first), that has one for
	the package; otherwise the default icon. An object is not changed after it
	is made: WithRepository() gives a new one, so a reader needs no lock.
*/
class PackageIconServerRepositories : public PackageIconRepository {
public:
								PackageIconServerRepositories();
								PackageIconServerRepositories(
									const PackageIconServerRepositories& other);
	virtual						~PackageIconServerRepositories();

			PackageIconServerRepositories*
								WithRepository(const BString& dataServer,
									const PackageIconTarRepositoryRef& repository) const;

	virtual	status_t			GetIcon(const BString& pkgName, uint32 size,
									BitmapHolderRef& bitmapHolderRef);

private:
			std::map<BString, PackageIconTarRepositoryRef>
								fRepositories;
			PackageIconDefaultRepository
								fDefaultRepository;
};


#endif // PACKAGE_ICON_SERVER_REPOSITORIES_H

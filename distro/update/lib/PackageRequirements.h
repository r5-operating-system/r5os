/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which packages an update has to bring along because another package of the
 * same update requires them. Private to libr5update and update_service.
 */
#ifndef PACKAGE_REQUIREMENTS_H
#define PACKAGE_REQUIREMENTS_H


#include <ObjectList.h>
#include <String.h>

#include <package/PackageResolvable.h>
#include <package/PackageResolvableExpression.h>


namespace BPackageKit {
	class BPackageInfo;
}


// What one package provides and requires.
struct PackageLinks {
								PackageLinks();

			status_t			SetTo(const BPackageKit::BPackageInfo& info);
				// a copy of the lists in the package's own info
			status_t			AddProvides(const char* text);
			status_t			AddRequires(const char* text);
				// one line of it, as BPackageResolvable::ToString() and
				// BPackageResolvableExpression::ToString() write it

			bool				Provides(const BPackageKit
									::BPackageResolvableExpression& needed)
									const;

			BString				name;
			bool				wanted;
			BObjectList<BPackageKit::BPackageResolvable, true> provides;
			BObjectList<BPackageKit::BPackageResolvableExpression, true>
								requires_;
};


typedef BObjectList<PackageLinks, true> PackageLinksList;


/*!	"present" are the packages that are active on the computer, "offered" those
	of the update. An offered package that is wanted is installed; it replaces
	the present one of the same name. This makes every other offered package
	wanted that a wanted one requires and that nothing on the computer provides
	after the update. An offered package that is present and not wanted is the
	same file: it does not lose anything it requires and has now.
	B_OK when all these requirements are met. Otherwise
	B_NAME_NOT_FOUND, with one of them in "missing" ("mesa needs ..."); the
	rest is still worked out.
*/
status_t	want_required_packages(const PackageLinksList& present,
				PackageLinksList& offered, BString& missing);


#endif	// PACKAGE_REQUIREMENTS_H

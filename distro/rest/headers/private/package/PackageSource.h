/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _PACKAGE__PRIVATE__PACKAGE_SOURCE_H_
#define _PACKAGE__PRIVATE__PACKAGE_SOURCE_H_


#include <map>

#include <String.h>


class BNode;


namespace BPackageKit {

namespace BPrivate {


/*!	The repository an installed package came from: its name, for a person,
	and its identifier, which does not change when the repository moves.

	BPackageManager writes both on the package file as attributes when it
	has downloaded it. The packages that came with the image have no
	attributes; the image has a list of them by file name (r5_late_image).
	A package installed from a file has no source.
*/
class PackageSource {
public:
								PackageSource();
									// reads the image's list

			status_t			Get(const char* packagePath, BString& _name,
									BString& _identifier) const;
									// B_NAME_NOT_FOUND when it is not known

	static	status_t			Set(BNode& packageFile, const BString& name,
									const BString& identifier);
	static	status_t			SetToR5(const char* packagePath);
									// a package of R5's own updates

private:
			struct Source {
				BString			name;
				BString			identifier;
			};
			typedef std::map<BString, Source> SourceMap;

private:
			SourceMap			fImagePackages;
};


}	// namespace BPrivate

}	// namespace BPackageKit


#endif	// _PACKAGE__PRIVATE__PACKAGE_SOURCE_H_

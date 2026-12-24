/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <package/PackageSource.h>

#include <File.h>
#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <StringList.h>


namespace BPackageKit {

namespace BPrivate {


static const char* const kNameAttribute = "SYS:PACKAGE_SOURCE";
static const char* const kIdentifierAttribute = "SYS:PACKAGE_SOURCE_ID";

// Written by distro/image/r5_late_image, which has the same R5 identifier:
// that of R5's own repository in the store's data.
static const char* const kImageList = "r5/package-sources";
static const char* const kR5Name = "R5";
static const char* const kR5Identifier
	= "tag:r5-operating-system.github.io,2026:repositories/appsolutely/x86_64";
static const off_t kMaxListSize = 1024 * 1024;


PackageSource::PackageSource()
{
	BPath path;
	if (find_directory(B_SYSTEM_NONPACKAGED_DATA_DIRECTORY, &path) != B_OK
		|| path.Append(kImageList) != B_OK) {
		return;
	}

	BFile file(path.Path(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
		|| size > kMaxListSize) {
		return;
	}
	BString text;
	char* buffer = text.LockBuffer(size);
	if (buffer == NULL)
		return;
	ssize_t bytesRead = file.Read(buffer, size);
	text.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);

	// one line each: file name, source name, source identifier
	BStringList lines;
	text.Split("\n", true, lines);
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		BStringList fields;
		lines.StringAt(i).Split("\t", false, fields);
		if (fields.CountStrings() != 3)
			continue;
		Source source;
		source.name = fields.StringAt(1);
		source.identifier = fields.StringAt(2);
		fImagePackages[fields.StringAt(0)] = source;
	}
}


status_t
PackageSource::Get(const char* packagePath, BString& _name, BString& _identifier) const
{
	BNode node(packagePath);
	if (node.InitCheck() == B_OK
		&& node.ReadAttrString(kIdentifierAttribute, &_identifier) == B_OK
		&& !_identifier.IsEmpty()) {
		if (node.ReadAttrString(kNameAttribute, &_name) != B_OK)
			_name = "";
		return B_OK;
	}

	SourceMap::const_iterator it = fImagePackages.find(BPath(packagePath).Leaf());
	if (it == fImagePackages.end())
		return B_NAME_NOT_FOUND;
	_name = it->second.name;
	_identifier = it->second.identifier;
	return B_OK;
}


/*static*/ status_t
PackageSource::Set(BNode& packageFile, const BString& name, const BString& identifier)
{
	if (identifier.IsEmpty())
		return B_BAD_VALUE;
	status_t error = packageFile.WriteAttrString(kNameAttribute, &name);
	if (error == B_OK)
		error = packageFile.WriteAttrString(kIdentifierAttribute, &identifier);
	return error;
}


/*static*/ status_t
PackageSource::SetToR5(const char* packagePath)
{
	BNode node(packagePath);
	status_t error = node.InitCheck();
	if (error != B_OK)
		return error;
	return Set(node, kR5Name, kR5Identifier);
}


}	// namespace BPrivate

}	// namespace BPackageKit

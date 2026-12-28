/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PackageRequirements.h"

#include <new>

#include <package/PackageInfo.h>


using namespace BPackageKit;


PackageLinks::PackageLinks()
	:
	wanted(false),
	provides(8),
	requires_(8)
{
}


status_t
PackageLinks::SetTo(const BPackageInfo& info)
{
	name = info.Name();
	provides.MakeEmpty();
	requires_.MakeEmpty();

	for (int32 i = 0; i < info.ProvidesList().CountItems(); i++) {
		BPackageResolvable* copy = new(std::nothrow) BPackageResolvable(
			*info.ProvidesList().ItemAt(i));
		if (copy == NULL || !provides.AddItem(copy)) {
			delete copy;
			return B_NO_MEMORY;
		}
	}
	for (int32 i = 0; i < info.RequiresList().CountItems(); i++) {
		BPackageResolvableExpression* copy
			= new(std::nothrow) BPackageResolvableExpression(
				*info.RequiresList().ItemAt(i));
		if (copy == NULL || !requires_.AddItem(copy)) {
			delete copy;
			return B_NO_MEMORY;
		}
	}
	return B_OK;
}


status_t
PackageLinks::AddProvides(const char* text)
{
	BPackageResolvable* resolvable = new(std::nothrow) BPackageResolvable;
	if (resolvable == NULL)
		return B_NO_MEMORY;
	status_t status = resolvable->SetToString(text);
	if (status == B_OK && !provides.AddItem(resolvable))
		status = B_NO_MEMORY;
	if (status != B_OK)
		delete resolvable;
	return status;
}


status_t
PackageLinks::AddRequires(const char* text)
{
	BPackageResolvableExpression* expression
		= new(std::nothrow) BPackageResolvableExpression;
	if (expression == NULL)
		return B_NO_MEMORY;
	status_t status = expression->SetTo(text);
	if (status == B_OK && !requires_.AddItem(expression))
		status = B_NO_MEMORY;
	if (status != B_OK)
		delete expression;
	return status;
}


static BPackageVersion
without_revision(const BPackageVersion& version)
{
	if (version.InitCheck() != B_OK)
		return version;
	return BPackageVersion(version.Major(), version.Minor(), version.Micro(),
		version.PreRelease(), 0);
}


/*!	Whether "provided" is enough for "needed", as the solver of pkgman sees it
	(libsolv). BPackageResolvableExpression::Matches() is stricter in two
	ways, and packages in use depend on both:
	- a provided version without a compatible one is enough when it is newer
	  ("noto = 20260201" for "noto>=2.7");
	- a revision counts only when both sides have one ("libarchive = 3.8.11"
	  for "libarchive==3.8.11-1").
*/
static bool
is_enough(const BPackageResolvable& provided,
	const BPackageResolvableExpression& needed)
{
	if (provided.Name() != needed.Name())
		return false;
	BPackageVersion wanted = needed.Version();
	if (wanted.InitCheck() != B_OK)
		return true;
	BPackageVersion version = provided.Version();
	if (version.InitCheck() != B_OK)
		return false;
	BPackageVersion compatible = provided.CompatibleVersion();
	if (version.Revision() == 0 || wanted.Revision() == 0) {
		version = without_revision(version);
		wanted = without_revision(wanted);
		compatible = without_revision(compatible);
	}
	if (compatible.InitCheck() != B_OK)
		compatible = wanted;
	return BPackageResolvableExpression(needed.Name(), needed.Operator(),
		wanted).Matches(version, compatible);
}


bool
PackageLinks::Provides(const BPackageResolvableExpression& needed) const
{
	for (int32 i = 0; i < provides.CountItems(); i++) {
		if (is_enough(*provides.ItemAt(i), needed))
			return true;
	}
	return false;
}


// #pragma mark - the update as a whole


/*!	Whether a package that is there after the update provides "needed": a
	wanted one, or a present one that no wanted one replaces.
*/
static bool
is_provided(const BPackageResolvableExpression& needed,
	const PackageLinksList& present, const PackageLinksList& offered)
{
	for (int32 i = 0; i < offered.CountItems(); i++) {
		const PackageLinks* package = offered.ItemAt(i);
		if (package->wanted && package->Provides(needed))
			return true;
	}
	for (int32 i = 0; i < present.CountItems(); i++) {
		const PackageLinks* package = present.ItemAt(i);
		if (!package->Provides(needed))
			continue;
		bool replaced = false;
		for (int32 j = 0; !replaced && j < offered.CountItems(); j++) {
			replaced = offered.ItemAt(j)->wanted
				&& offered.ItemAt(j)->name == package->name;
		}
		if (!replaced)
			return true;
	}
	return false;
}


static bool
is_provided_by(const BPackageResolvableExpression& needed,
	const PackageLinksList& packages)
{
	for (int32 i = 0; i < packages.CountItems(); i++) {
		if (packages.ItemAt(i)->Provides(needed))
			return true;
	}
	return false;
}


static bool
has_package(const PackageLinksList& packages, const BString& name)
{
	for (int32 i = 0; i < packages.CountItems(); i++) {
		if (packages.ItemAt(i)->name == name)
			return true;
	}
	return false;
}


status_t
want_required_packages(const PackageLinksList& present,
	PackageLinksList& offered, BString& missing)
{
	missing.Truncate(0);

	// A package that becomes wanted can require others and can replace one
	// that provided something, so everything is looked at again until
	// nothing changes. Each round adds a package or is the last.
	bool changed = true;
	while (changed) {
		changed = false;
		missing.Truncate(0);
		for (int32 i = 0; i < offered.CountItems(); i++) {
			const PackageLinks* package = offered.ItemAt(i);
			// One that is there and does not change keeps what it had.
			bool kept = !package->wanted
				&& has_package(present, package->name);
			if (!package->wanted && !kept)
				continue;
			for (int32 j = 0; j < package->requires_.CountItems(); j++) {
				const BPackageResolvableExpression& needed
					= *package->requires_.ItemAt(j);
				if (is_provided(needed, present, offered)
					|| (kept && !is_provided_by(needed, present))) {
					continue;
				}

				bool found = false;
				for (int32 k = 0; !found && k < offered.CountItems(); k++) {
					PackageLinks* other = offered.ItemAt(k);
					if (!other->wanted && other->Provides(needed)) {
						other->wanted = true;
						found = true;
						changed = true;
					}
				}
				if (!found && missing.IsEmpty()) {
					missing.SetToFormat("%s needs %s", package->name.String(),
						needed.ToString().String());
				}
			}
		}
	}
	return missing.IsEmpty() ? B_OK : B_NAME_NOT_FOUND;
}

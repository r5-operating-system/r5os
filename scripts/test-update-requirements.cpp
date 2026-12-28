/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * want_required_packages() (distro/update/lib/PackageRequirements.cpp) with
 * Haiku's own package classes. Run by scripts/test-update-requirements.sh.
 */


#include <stdio.h>
#include <string.h>

#include "PackageRequirements.h"


static int sFailed = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		sFailed++;
}


static PackageLinks*
add(PackageLinksList& list, const char* name, const char* provides,
	const char* requires1 = NULL, const char* requires2 = NULL)
{
	PackageLinks* links = new PackageLinks;
	links->name = name;
	list.AddItem(links);
	if (links->AddProvides(provides) != B_OK)
		check(false, provides);
	if (requires1 != NULL && links->AddRequires(requires1) != B_OK)
		check(false, requires1);
	if (requires2 != NULL && links->AddRequires(requires2) != B_OK)
		check(false, requires2);
	return links;
}


// Alpha 1's packages against those of a later build.
static void
test_new_library()
{
	PackageLinksList present(8);
	add(present, "haiku", "haiku = r1~beta6_r5_10102-1 compat >= r1~alpha4");
	add(present, "mesa", "mesa = 25.3.6", "lib:libllvm_21>=21");
	add(present, "llvm21_runtime", "lib:libllvm_21 = 21.1.8 compat >= 21");
	PackageLinksList offered(8);
	add(offered, "haiku", "haiku = r1~beta6_r5_10124-1 compat >= r1~alpha4")
		->wanted = true;
	add(offered, "mesa", "mesa = 26.3.2", "lib:libllvm_23>=23",
		"haiku>=r1~beta5_hrev57937_5-1")->wanted = true;
	PackageLinks* llvm = add(offered, "llvm23_runtime",
		"lib:libllvm_23 = 23.1.6 compat >= 23", "lib:libnew");
	PackageLinks* chain = add(offered, "newlib", "lib:libnew = 1.0");
	PackageLinks* removed = add(offered, "vulkanteapot", "vulkanteapot = 1");
	BString missing;
	check(want_required_packages(present, offered, missing) == B_OK,
		"every requirement is met");
	check(llvm->wanted, "the new library comes along");
	check(chain->wanted, "and what that one requires");
	check(!removed->wanted, "a package nobody requires stays away");
}


static void
test_versions()
{
	PackageLinksList present(8);
	add(present, "libfoo", "lib:libfoo = 1.2 compat >= 1");
	PackageLinksList offered(8);
	add(offered, "app", "app = 2", "lib:libfoo>=2")->wanted = true;
	PackageLinks* library = add(offered, "libfoo", "lib:libfoo = 2.1 compat >= 2");
	BString missing;
	check(want_required_packages(present, offered, missing) == B_OK
		&& library->wanted, "a library that is too old is replaced");

	PackageLinksList plain(8);
	add(plain, "haiku", "haiku = 1", "noto>=2.7", "libarchive==3.8.11-1")
		->wanted = true;
	add(plain, "noto", "noto = 20260201");
	add(plain, "libarchive", "libarchive = 3.8.11 compat >= 3.0");
	check(want_required_packages(present, plain, missing) == B_OK,
		"versions are compared as pkgman does");

	PackageLinksList tooOld(8);
	add(tooOld, "app", "app = 2", "lib:libfoo>=3")->wanted = true;
	add(tooOld, "libfoo", "lib:libfoo = 2.1 compat >= 2");
	check(want_required_packages(present, tooOld, missing) == B_NAME_NOT_FOUND
		&& missing == "app needs lib:libfoo>=3", "a missing one is named");
}


// The package that takes the place of another no longer provides something.
static void
test_replaced_provider()
{
	PackageLinksList present(8);
	add(present, "tools", "cmd:zip = 3");
	add(present, "app", "app = 1");
	PackageLinksList offered(8);
	add(offered, "app", "app = 2", "cmd:zip")->wanted = true;
	add(offered, "tools", "cmd:tar = 1")->wanted = true;
	PackageLinks* zip = add(offered, "zip", "cmd:zip = 3");
	BString missing;
	check(want_required_packages(present, offered, missing) == B_OK
		&& zip->wanted, "what a replaced package provided comes along");
}


// A package that does not change must not lose what it requires.
static void
test_kept_package()
{
	PackageLinksList present(8);
	add(present, "app", "app = 1", "lib:libfoo", "lib:gone");
	add(present, "tools", "lib:libfoo = 1");
	PackageLinksList offered(8);
	add(offered, "app", "app = 1", "lib:libfoo", "lib:gone");
	add(offered, "tools", "cmd:tar = 1")->wanted = true;
	PackageLinks* library = add(offered, "libfoo", "lib:libfoo = 2");
	BString missing;
	check(want_required_packages(present, offered, missing) == B_OK
		&& library->wanted, "a package that stays keeps its library");
	check(!offered.ItemAt(0)->wanted, "and is not installed again");
}


static void
check_list()
{
	PackageLinksList none(1);
	PackageLinksList offered(200);
	char line[1024];
	while (fgets(line, sizeof(line), stdin) != NULL) {
		line[strcspn(line, "\n")] = '\0';
		PackageLinks* last = offered.ItemAt(offered.CountItems() - 1);
		if (strncmp(line, "package ", 8) == 0) {
			last = new PackageLinks;
			last->name = line + 8;
			last->wanted = true;
			offered.AddItem(last);
		} else if (last == NULL
			|| (strncmp(line, "provides ", 9) == 0
				? last->AddProvides(line + 9)
				: last->AddRequires(line + 9)) != B_OK) {
			check(false, line);
		}
	}
	BString missing;
	bool complete = want_required_packages(none, offered, missing) == B_OK;
	printf("%d packages %s\n", (int)offered.CountItems(), missing.String());
	check(complete && offered.CountItems() > 0, "the list is complete");
}


int
main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "--list") == 0)
		check_list();
	test_new_library();
	test_kept_package();
	test_versions();
	test_replaced_provider();
	printf("%s\n", sFailed == 0 ? "ok update requirements" : "FAILED");
	return sFailed == 0 ? 0 : 1;
}

/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An account keeps only its own changes to a file type
 * (docs/design/MIME-OWN-CHANGES.md): what BMimeType gives back, and what is in
 * ~/config/settings/mime_db_changes, after each kind of change.
 *
 * Run as a signed-in account that is not uid 0, on a test disk: it removes
 * that account's own changes to application/pdf.
 * scripts/build-stability-tests.sh builds it;
 * scripts/mime-own-changes-guest.sh runs it in QEMU.
 *
 *	mime_own_changes_test			the rules
 *	mime_own_changes_test time FILE	200 times BMimeType::GuessMimeType()
 *	mime_own_changes_test raw ATTRIBUTE FILE
 *		the type code and the bytes of an attribute, as they are in the
 *		hashes of mime_db_base
 */


#include <Bitmap.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Mime.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
#include <String.h>

#include <fs_attr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


static const char* const kShipped = "application/pdf";
static const char* const kOwn = "application/x-vnd.r5-own-changes-test";

static int32 sFailed = 0;


static void
check(bool good, const char* what)
{
	printf("%s %s\n", good ? "PASS" : "FAIL", what);
	if (!good)
		sFailed++;
}


static BString
own_file(const char* type)
{
	BPath path;
	find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	BString name(path.Path());
	return name << "/mime_db_changes/" << type;
}


//!	The attributes of the account's own file, in one string; "-" without one.
static BString
own_attributes(const char* type)
{
	BNode node(own_file(type));
	if (node.InitCheck() != B_OK)
		return "-";
	// in a fixed order, whatever order the file system has
	static const char* const kNames[] = {
		"TYPE", "S:DESC", "L:DESC", "EXTENS", "ICON", "M:STD_ICON",
		"L:STD_ICON", "PREF_APP", "SNIFF_RULE", "ATTR_INFO"
	};
	BString found;
	int32 known = 0;
	for (size_t i = 0; i < B_COUNT_OF(kNames); i++) {
		attr_info info;
		if (node.GetAttrInfo(BString("META:") << kNames[i], &info) == B_OK) {
			found << kNames[i] << " ";
			known++;
		}
		if (node.GetAttrInfo(BString("GONE:") << kNames[i], &info) == B_OK) {
			found << "-" << kNames[i] << " ";
			known++;
		}
	}
	int32 all = 0;
	char name[B_ATTR_NAME_LENGTH];
	while (node.GetNextAttrName(name) == B_OK)
		all++;
	if (all != known)
		found << "+" << all - known << " others ";
	return found.Trim();
}


static void
check_own(const char* type, const char* wanted, const char* what)
{
	BString found = own_attributes(type);
	BString text(what);
	text << ": own file has \"" << found << "\", expected \"" << wanted << "\"";
	check(found == wanted, text);
}


static BString
short_description(const char* type)
{
	char text[B_MIME_TYPE_LENGTH];
	return BMimeType(type).GetShortDescription(text) == B_OK ? text : "(none)";
}


static bool
same_icon(const char* type, const uint8* data, size_t size)
{
	uint8* icon = NULL;
	size_t iconSize = 0;
	if (BMimeType(type).GetIcon(&icon, &iconSize) != B_OK)
		return false;
	bool same = iconSize == size && memcmp(icon, data, size) == 0;
	free(icon);
	return same;
}


static bool
has_bitmap_icon(const char* type, color_space space)
{
	BBitmap bitmap(BRect(0, 0, 31, 31), B_BITMAP_NO_SERVER_LINK, space);
	return BMimeType(type).GetIcon(&bitmap, B_LARGE_ICON) == B_OK;
}


static int32
extension_count(const char* type, const char* wanted = NULL)
{
	BMessage extensions;
	if (BMimeType(type).GetFileExtensions(&extensions) != B_OK)
		return -1;
	int32 count = 0;
	bool found = wanted == NULL;
	const char* text;
	while (extensions.FindString("extensions", count, &text) == B_OK) {
		if (wanted != NULL && strcmp(text, wanted) == 0)
			found = true;
		count++;
	}
	return found ? count : -1;
}


static void
test_shipped_type()
{
	BMimeType type(kShipped);
	type.Delete();
	check_own(kShipped, "-", "no changes");
	check(type.IsInstalled(), "a type of the system is installed");

	BString name = short_description(kShipped);
	uint8* icon = NULL;
	size_t iconSize = 0;
	if (type.GetIcon(&icon, &iconSize) != B_OK) {
		check(false, "the system has an icon for the type");
		return;
	}
	int32 extensions = extension_count(kShipped);

	check(type.Install() == B_OK, "Install() of a type of the system");
	check(type.SetShortDescription(name) == B_OK, "set the name it has");
	check(type.SetIcon(icon, iconSize) == B_OK, "set the icon it has");
	check_own(kShipped, "-", "nothing was changed");

	check(type.SetShortDescription("My PDF") == B_OK, "change the name");
	check(short_description(kShipped) == "My PDF", "the new name is read");
	check_own(kShipped, "TYPE S:DESC", "only the name");
	check(same_icon(kShipped, icon, iconSize), "the icon is the system's");
	check(extension_count(kShipped) == extensions,
		"the extensions are the system's");
	check(has_bitmap_icon(kShipped, B_RGBA32), "the icon as a 32 bit bitmap");
	check(has_bitmap_icon(kShipped, B_CMAP8), "the icon as an 8 bit bitmap");

	check(type.SetIcon((const uint8*)NULL, 0) == B_OK, "remove the icon");
	check_own(kShipped, "TYPE S:DESC -ICON", "the icon is removed");
	check(!same_icon(kShipped, icon, iconSize)
		&& !has_bitmap_icon(kShipped, B_RGBA32), "there is no icon");
	check(type.SetIcon(icon, iconSize) == B_OK, "set the system's icon");
	check_own(kShipped, "TYPE S:DESC", "the icon follows the system");
	check(same_icon(kShipped, icon, iconSize), "the icon is back");

	BMimeType(kShipped).SetIcon((const uint8*)NULL, 0);
	uint8* other = NULL;
	size_t otherSize = 0;
	if (BMimeType("text/plain").GetIcon(&other, &otherSize) == B_OK) {
		check(type.SetIcon(other, otherSize) == B_OK, "set another icon");
		check_own(kShipped, "TYPE S:DESC ICON", "the icon is the account's");
		check(same_icon(kShipped, other, otherSize), "the other icon is read");
		type.SetIcon(icon, iconSize);
		free(other);
	} else
		check(false, "text/plain has an icon");

	BMessage list;
	check(type.GetFileExtensions(&list) == B_OK, "get the extensions");
	check(type.SetFileExtensions(&list) == B_OK, "set the same extensions");
	check_own(kShipped, "TYPE S:DESC", "the same list is not kept");
	BMessage longer(list);
	longer.AddString("extensions", "r5pdf");
	check(type.SetFileExtensions(&longer) == B_OK, "add an extension");
	check_own(kShipped, "TYPE S:DESC EXTENS", "the list is the account's");
	check(extension_count(kShipped, "r5pdf") == extensions + 1,
		"the longer list is read");
	check(type.SetFileExtensions(&list) == B_OK, "the old list again");
	check_own(kShipped, "TYPE S:DESC", "the list follows the system");

	check(type.SetShortDescription(name) == B_OK, "the old name again");
	check_own(kShipped, "TYPE", "nothing is left but the name of the type");
	check(short_description(kShipped) == name, "the name is the system's");

	type.SetShortDescription("My PDF");
	type.SetFileExtensions(NULL);
	check_own(kShipped, "TYPE S:DESC -EXTENS", "changed and removed");
	check(type.Delete() == B_OK, "Delete()");
	check_own(kShipped, "-", "everything of the account is gone");
	check(short_description(kShipped) == name
		&& extension_count(kShipped) == extensions,
		"the type is the system's again");
	check(type.Delete() == B_ENTRY_NOT_FOUND, "nothing left to delete");
	free(icon);
}


static void
test_own_type()
{
	BMimeType type(kOwn);
	type.Delete();
	check(!type.IsInstalled(), "a new type is not there yet");
	check(type.Install() == B_OK, "Install() of a new type");
	check(type.Install() == B_FILE_EXISTS, "a second Install()");
	check(type.SetShortDescription("Test") == B_OK, "its name");
	check_own(kOwn, "TYPE S:DESC", "a type of the account");
	check(type.SetShortDescription(NULL) == B_OK, "remove its name");
	check_own(kOwn, "TYPE", "no mark: the system has nothing to hide");
	check(short_description(kOwn) == "(none)", "it has no name");
	check(type.Delete() == B_OK && !type.IsInstalled(), "it can be deleted");
}


//!	One of the two programs of test_two_programs().
static int
change_repeatedly(bool name)
{
	BMimeType type(kShipped);
	status_t status = B_OK;
	for (int32 i = 0; i < 200 && status == B_OK; i++) {
		// each ends with its own value set or removed
		if (name)
			status = type.SetShortDescription((i & 1) != 0 ? "My PDF" : "Other");
		else {
			status = type.SetPreferredApp((i & 1) != 0
				? NULL : "application/x-vnd.Be-STEE");
		}
	}
	return status == B_OK ? 0 : 1;
}


//!	Two programs change the same type at the same time.
static void
test_two_programs(const char* self)
{
	BMimeType(kShipped).Delete();
	BString command;
	command << "\"" << self << "\" name & \"" << self
		<< "\" app; app=$?; wait $! && exit $app";
	check(system(command) == 0, "two programs at the same time");
	check_own(kShipped, "TYPE S:DESC -PREF_APP", "both last changes are there");
	BMimeType(kShipped).Delete();
}


static int
print_raw(const char* attribute, const char* path)
{
	BNode node(path);
	attr_info info;
	if (node.InitCheck() != B_OK || node.GetAttrInfo(attribute, &info) != B_OK)
		return 1;
	char* buffer = (char*)malloc(info.size + 1);
	if (buffer == NULL || node.ReadAttr(attribute, info.type, 0, buffer,
			info.size) != info.size) {
		free(buffer);
		return 1;
	}
	fwrite(&info.type, sizeof(info.type), 1, stdout);
	fwrite(buffer, 1, info.size, stdout);
	free(buffer);
	return 0;
}


static int
measure(const char* path)
{
	entry_ref ref;
	if (get_ref_for_path(path, &ref) != B_OK)
		return 1;
	BMimeType type;
	bigtime_t start = system_time();
	for (int32 i = 0; i < 200; i++) {
		if (BMimeType::GuessMimeType(&ref, &type) != B_OK) {
			printf("FAIL GuessMimeType()\n");
			return 1;
		}
	}
	printf("TIME 200 GuessMimeType() %" B_PRId64 " us, %s\n",
		system_time() - start, type.Type());
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "time") == 0)
		return measure(argv[2]);
	if (argc == 4 && strcmp(argv[1], "raw") == 0)
		return print_raw(argv[2], argv[3]);
	if (argc == 2 && strcmp(argv[1], "name") == 0)
		return change_repeatedly(true);
	if (argc == 2 && strcmp(argv[1], "app") == 0)
		return change_repeatedly(false);
	if (geteuid() == 0) {
		printf("FAIL run this as an account that is not uid 0\n");
		return 1;
	}

	test_shipped_type();
	test_own_type();
	test_two_programs(argv[0]);
	printf("%s %" B_PRId32 " failed\n", sFailed == 0 ? "PASS" : "FAIL", sFailed);
	return sFailed == 0 ? 0 : 1;
}

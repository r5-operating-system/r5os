/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An account keeps only its own changes to a file type
 * (docs/design/MIME-OWN-CHANGES.md): what BMimeType gives back, and what is in
 * ~/config/settings/mime_db_changes, after each kind of change.
 *
 * Run as a signed-in account that is not uid 0, on a test disk: it removes
 * that account's own changes to application/pdf and image.
 * scripts/build-stability-tests.sh builds it;
 * scripts/mime-own-changes-guest.sh runs it in QEMU.
 *
 *	mime_own_changes_test			the rules
 *	mime_own_changes_test time FILE	200 times BMimeType::GuessMimeType()
 *	mime_own_changes_test raw ATTRIBUTE FILE
 *		the type code and the bytes of an attribute, as they are in the
 *		hashes of mime_db_base
 *	mime_own_changes_test dump FOLDER
 *		every file, attribute and value in it, to compare two moments
 *	mime_own_changes_test delete TYPE
 *		BMimeType::Delete(), as Defaults on the File types page
 */


#include <Application.h>
#include <Bitmap.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Looper.h>
#include <Message.h>
#include <Mime.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <fs_attr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>


static const char* const kShipped = "application/pdf";
static const char* const kOwn = "application/x-vnd.r5-own-changes-test";
// A type "of a package": in a folder below the account's own that the account
// can write itself.
static const char* const kPackaged = "application/x-vnd.r5-packaged-test";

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
		"L:STD_ICON", "PREF_APP", "SNIFF_RULE", "ATTR_INFO", "PPATH"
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
	while (node.GetNextAttrName(name) == B_OK) {
		// says that it is a file with changes; has_changes_mark()
		if (strcmp(name, "R5:changes") != 0)
			all++;
	}
	if (all != known)
		found << "+" << all - known << " others ";
	return found.Trim();
}


static bool
has_changes_mark(const char* type)
{
	attr_info info;
	return BNode(own_file(type)).GetAttrInfo("R5:changes", &info) == B_OK;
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
	check(has_changes_mark(kShipped), "the file is marked as changes");
	{
		// Login's mark of a value that a power cut can damage
		BNode own(own_file(kShipped));
		bool mark = true;
		attr_info info;
		check(own.WriteAttr("R5:new:S:DESC", B_BOOL_TYPE, 0, &mark,
				sizeof(mark)) == sizeof(mark)
			&& type.SetShortDescription("My PDF 2") == B_OK
			&& type.SetShortDescription("My PDF") == B_OK
			&& own.GetAttrInfo("R5:new:S:DESC", &info) != B_OK,
			"a change takes Login's mark away");
	}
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
	check(!has_changes_mark(kOwn), "a type of the account has no such mark");
	check(type.SetShortDescription(NULL) == B_OK, "remove its name");
	check_own(kOwn, "TYPE", "no mark: the system has nothing to hide");
	check(short_description(kOwn) == "(none)", "it has no name");
	check(type.Delete() == B_OK && !type.IsInstalled(), "it can be deleted");
}


//!	Sniffer rule, attribute info and app hint.
static void
test_other_values(const char* self)
{
	BMimeType type(kShipped);
	type.Delete();

	BString oldRule;
	bool hadRule = type.GetSnifferRule(&oldRule) == B_OK;
	const char* const kRule = "0.1 ('R5 own changes test')";
	BString rule;
	check(type.SetSnifferRule(kRule) == B_OK
		&& type.GetSnifferRule(&rule) == B_OK && rule == kRule,
		"set a sniffer rule");
	check_own(kShipped, "TYPE SNIFF_RULE", "only the rule");
	check(type.SetSnifferRule(NULL) == B_OK
		&& type.GetSnifferRule(&rule) != B_OK, "remove the rule");
	check_own(kShipped, hadRule ? "TYPE -SNIFF_RULE" : "TYPE",
		"the rule is removed");
	type.Delete();
	check((type.GetSnifferRule(&rule) == B_OK) == hadRule
		&& (!hadRule || rule == oldRule), "the rule is the system's again");

	BMessage info;
	info.AddString("attr:public_name", "Test");
	info.AddString("attr:name", "R5:test");
	info.AddInt32("attr:type", B_STRING_TYPE);
	info.AddBool("attr:viewable", true);
	info.AddBool("attr:editable", true);
	BMessage found;
	check(type.SetAttrInfo(&info) == B_OK && type.GetAttrInfo(&found) == B_OK
		&& strcmp(found.GetString("attr:name", ""), "R5:test") == 0,
		"set the attribute info");
	check_own(kShipped, "TYPE ATTR_INFO", "only the attribute info");
	type.Delete();

	entry_ref ref;
	entry_ref hint;
	check(get_ref_for_path(self, &ref) == B_OK
		&& type.SetAppHint(&ref) == B_OK && type.GetAppHint(&hint) == B_OK
		&& hint == ref, "set the app hint");
	check_own(kShipped, "TYPE PPATH", "only the hint");
	check(type.SetAppHint(NULL) == B_OK && type.GetAppHint(&hint) != B_OK,
		"remove the app hint");
	check_own(kShipped, "TYPE", "no mark for the hint");
	type.Delete();
}


static void
test_supertype()
{
	const char* const kSuper = "image";
	BMimeType type(kSuper);
	type.Delete();
	BString name = short_description(kSuper);
	BString subName = short_description("image/png");
	check(type.SetShortDescription("My images") == B_OK
		&& short_description(kSuper) == "My images", "name a supertype");
	check_own(kSuper, "TYPE S:DESC", "only the name of the supertype");
	check(short_description("image/png") == subName
		&& BMimeType("image/png").IsInstalled(),
		"a type in it is the system's");
	check(type.Delete() == B_OK && short_description(kSuper) == name,
		"the supertype is the system's again");
}


//!	Whether the registrar has the type in its list of the installed ones.
static bool
is_listed(const char* type)
{
	BMessage types;
	if (BMimeType::GetInstalledTypes("application", &types) != B_OK)
		return false;
	const char* name;
	for (int32 i = 0; types.FindString("types", i, &name) == B_OK; i++) {
		if (strcasecmp(name, type) == 0)
			return true;
	}
	return false;
}


static BString
packaged_file(const char* type)
{
	BPath path;
	find_directory(B_USER_NONPACKAGED_DATA_DIRECTORY, &path);
	path.Append("mime_db/application");
	create_directory(path.Path(), 0755);
	BPath file(path.Path(), strchr(type, '/') + 1);
	return file.Path();
}


static bool
write_packaged(const char* type, const char* attribute, type_code code,
	const void* data, size_t size)
{
	BNode node(packaged_file(type));
	return node.WriteAttr(attribute, code, 0, data, size) == (ssize_t)size;
}


//!	A type that comes with a package, and what is left when the package goes.
static void
test_package(const char* self)
{
	BMimeType type(kPackaged);
	type.Delete();
	BString path = packaged_file(kPackaged);
	uint8 bitmap[32 * 32];
	memset(bitmap, 0x2a, sizeof(bitmap));
	uint8* icon = NULL;
	size_t iconSize = 0;
	uint8* other = NULL;
	size_t otherSize = 0;
	BFile file(path, B_CREATE_FILE | B_READ_WRITE);
	bool ready = BMimeType(kShipped).GetIcon(&icon, &iconSize) == B_OK
		&& BMimeType("text/plain").GetIcon(&other, &otherSize) == B_OK
		&& write_packaged(kPackaged, "META:TYPE", B_STRING_TYPE, kPackaged,
			strlen(kPackaged) + 1)
		&& write_packaged(kPackaged, "META:S:DESC", 'MSDC', "Packaged", 9)
		&& write_packaged(kPackaged, "META:ICON", B_VECTOR_ICON_TYPE, icon,
			iconSize)
		&& write_packaged(kPackaged, "META:L:STD_ICON", 'ICON', bitmap,
			sizeof(bitmap));
	check(ready && type.IsInstalled(), "a type of a package");

	// Which icon comes back.
	BBitmap found(BRect(0, 0, 31, 31), B_BITMAP_NO_SERVER_LINK, B_CMAP8);
	check(type.GetIcon(&found, B_LARGE_ICON) == B_OK
		&& memcmp(found.Bits(), bitmap, sizeof(bitmap)) == 0,
		"an 8 bit icon is the package's bitmap");
	check(type.SetIcon(other, otherSize) == B_OK
		&& same_icon(kPackaged, other, otherSize), "set a vector icon");
	check(type.GetIcon(&found, B_LARGE_ICON) == B_OK
		&& memcmp(found.Bits(), bitmap, sizeof(bitmap)) != 0,
		"the 8 bit icon is not the package's old bitmap");
	type.Delete();

	// The first start of a program leaves its hint.
	entry_ref ref;
	get_ref_for_path(self, &ref);
	check(type.SetAppHint(&ref) == B_OK, "a program leaves its hint");
	check_own(kPackaged, "TYPE PPATH", "only the hint");
	check(type.IsInstalled(), "with the package it is installed");
	unlink(path);
	check(!type.IsInstalled(), "without the package it is not");
	BMimeType(kOwn).Install();
		// the registrar reads the account's types again after a change
	check(is_listed(kOwn), "the registrar lists a new type");
	check(is_listed(kShipped), "the registrar lists a type of the system");
	check(!is_listed(kPackaged), "the registrar does not list the hint");
	BMimeType(kOwn).Delete();
	check(!is_listed(kOwn), "the registrar drops a deleted type");

	check(type.Install() == B_OK, "Install() where a hint was left");
	check_own(kPackaged, "TYPE", "the hint is gone");
	check(type.IsInstalled() && !has_changes_mark(kPackaged)
		&& type.Install() == B_FILE_EXISTS, "it is a type of the account now");
	type.Delete();

	// A name the person gave stays, and so does the type.
	BFile(path, B_CREATE_FILE | B_READ_WRITE).InitCheck();
	write_packaged(kPackaged, "META:TYPE", B_STRING_TYPE, kPackaged,
		strlen(kPackaged) + 1);
	type.SetShortDescription("Mine");
	unlink(path);
	check(type.IsInstalled() && short_description(kPackaged) == "Mine",
		"a name of the person outlives the package");
	type.Delete();
	free(icon);
	free(other);
}


class Watcher : public BLooper {
public:
	Watcher() : BLooper("mime notices") {}

	virtual void MessageReceived(BMessage* message)
	{
		const char* type;
		int32 which;
		if (message->what != B_META_MIME_CHANGED
			|| message->FindString("be:type", &type) != B_OK
			|| message->FindInt32("be:which", &which) != B_OK) {
			BLooper::MessageReceived(message);
			return;
		}
		if (strcasecmp(type, kShipped) == 0)
			fSeen << which << " ";
	}

	//!	The notices for application/pdf since the last call.
	BString Take()
	{
		snooze(500000);
		Lock();
		BString seen(fSeen);
		fSeen = "";
		Unlock();
		return seen.Trim();
	}

private:
	BString	fSeen;
};


static void
check_notice(Watcher* watcher, int32 wanted, const char* what)
{
	BString found = watcher->Take();
	BString text(what);
	text << ": notices \"" << found << "\", expected \"" << wanted << "\"";
	check(found == (BString() << wanted), text);
}


static void
test_notices()
{
	BMimeType type(kShipped);
	type.Delete();
	Watcher* watcher = new Watcher;
	watcher->Run();
	check(BMimeType::StartWatching(BMessenger(watcher)) == B_OK,
		"watch the file types");
	watcher->Take();
	type.SetShortDescription("My PDF");
	check_notice(watcher, B_SHORT_DESCRIPTION_CHANGED,
		"the first change is a change, not a new type");
	type.SetPreferredApp(NULL);
	check_notice(watcher, B_PREFERRED_APP_CHANGED, "a removed value");
	type.Delete();
	check_notice(watcher, B_MIME_TYPE_DELETED, "Delete()");
	BMimeType::StopWatching(BMessenger(watcher));
	watcher->Lock();
	watcher->Quit();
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
	// The name is always one of the two that the first program writes. A
	// reader never sees the system's, or none.
	BMimeType(kShipped).SetShortDescription("Other");
	BString done;
	done.SetToFormat("/tmp/mime_own_changes_test-%" B_PRId32, getpid());
	BString command;
	command << "(\"" << self << "\" name & \"" << self
		<< "\" app; app=$?; wait $! && [ $app = 0 ] && echo good > " << done
		<< " || echo bad > " << done << ") &";
	system(command);
	int32 reads = 0;
	int32 wrong = 0;
	BString last;
	bigtime_t end = system_time() + 60000000;
	struct stat st;
	while ((stat(done, &st) != 0 || st.st_size < 4) && system_time() < end) {
		BString name = short_description(kShipped);
		reads++;
		if (name != "My PDF" && name != "Other") {
			wrong++;
			last = name;
		}
	}
	BString text;
	text << "a reader next to them: " << wrong << " of " << reads
		<< " looks were wrong";
	if (wrong > 0)
		text << ", the last one \"" << last << "\"";
	check(reads > 0 && wrong == 0, text);
	char answer[8] = "";
	BFile(done, B_READ_ONLY).Read(answer, sizeof(answer) - 1);
	check(strcmp(answer, "good\n") == 0, "two programs at the same time");
	unlink(done);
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


static void
dump(const char* path)
{
	printf("%s\n", path);
	BNode node(path);
	BStringList names;
	char name[B_ATTR_NAME_LENGTH];
	while (node.GetNextAttrName(name) == B_OK)
		names.Add(name);
	names.Sort();
	for (int32 i = 0; i < names.CountStrings(); i++) {
		printf("%s\n", names.StringAt(i).String());
		if (print_raw(names.StringAt(i), path) != 0)
			printf("cannot be read\n");
	}

	BDirectory directory(path);
	if (directory.InitCheck() != B_OK)
		return;
	names.MakeEmpty();
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK)
		names.Add(ref.name);
	names.Sort();
	for (int32 i = 0; i < names.CountStrings(); i++)
		dump(BString(path) << "/" << names.StringAt(i));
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
	if (argc == 3 && strcmp(argv[1], "dump") == 0) {
		dump(argv[2]);
		return 0;
	}
	if (argc == 3 && strcmp(argv[1], "delete") == 0)
		return BMimeType(argv[2]).Delete() == B_OK ? 0 : 1;
	if (geteuid() == 0) {
		printf("FAIL run this as an account that is not uid 0\n");
		return 1;
	}

	BApplication application("application/x-vnd.r5-mime-own-changes-test");
	test_shipped_type();
	test_other_values(argv[0]);
	test_supertype();
	test_own_type();
	test_package(argv[0]);
	test_notices();
	test_two_programs(argv[0]);
	printf("%s %" B_PRId32 " failed\n", sFailed == 0 ? "PASS" : "FAIL", sFailed);
	return sFailed == 0 ? 0 : 1;
}

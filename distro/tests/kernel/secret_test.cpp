/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Folders by reference (docs/MULTIUSER.md, "Folders by reference"): a
 * folder another person may not reach stays closed through entry_refs,
 * node_refs, queries, live queries and node monitors.
 *
 * Usage:
 *   secret-test setup
 *       Person A. Creates ~/private/secret with an attribute and prints
 *       the probe line for person B.
 *   secret-test probe <device> <directory> <name> [<file node>]
 *       Person B (a standard account): every check must be refused.
 *       As root every check must succeed. The live query check waits
 *       (30 s) for a notice; run "secret-test touch" as person A then.
 *   secret-test touch [<file>]
 *       Person A. Writes the attribute of ~/private/secret again, so a
 *       live query on it gets notices.
 *
 * Each line starts with "secret:" and says PASS or FAIL. Exit 0 when
 * nothing failed.
 */


#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Looper.h>
#include <NodeMonitor.h>
#include <OS.h>
#include <Path.h>
#include <Query.h>
#include <TypeConstants.h>
#include <Volume.h>


static const char* kType = "application/x-vnd.R5-secret-test";
static const char* kTypeAttribute = "BEOS:TYPE";
static const char* kSecretAttribute = "R5:secret";
static const char* kSecretText = "only for person A";
static const bigtime_t kLiveQueryWait = 30000000LL;

static int sFailures = 0;
static bool sRoot = false;


static void
report(const char* what, bool good, const char* detail)
{
	printf("secret: %s %s (%s)\n", what, good ? "PASS" : "FAIL", detail);
	if (!good)
		sFailures++;
}


/*!	A standard account must see \a status == B_PERMISSION_DENIED, root must
	see B_OK. */
static void
expect_refused(const char* what, status_t status)
{
	bool good = sRoot ? status == B_OK : status == B_PERMISSION_DENIED;
	char detail[128];
	snprintf(detail, sizeof(detail), "%s, want %s", strerror(status),
		sRoot ? "No error" : strerror(B_PERMISSION_DENIED));
	report(what, good, detail);
}


static status_t
secret_path(BPath& path)
{
	status_t status = find_directory(B_USER_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append("private/secret");
}


static status_t
write_attributes(BFile& file)
{
	file.RemoveAttr(kTypeAttribute);
	ssize_t written = file.WriteAttr(kTypeAttribute, B_MIME_STRING_TYPE, 0,
		kType, strlen(kType) + 1);
	if (written < 0)
		return written;
	written = file.WriteAttr(kSecretAttribute, B_STRING_TYPE, 0, kSecretText,
		strlen(kSecretText) + 1);
	return written < 0 ? written : B_OK;
}


static int
do_setup()
{
	BPath path;
	status_t status = secret_path(path);
	BPath parent;
	if (status == B_OK)
		status = path.GetParent(&parent);
	if (status == B_OK)
		status = create_directory(parent.Path(), 0755);
	if (status != B_OK) {
		fprintf(stderr, "secret: cannot make the folder: %s\n",
			strerror(status));
		return 1;
	}

	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status == B_OK) {
		const char* text = "secret\n";
		file.Write(text, strlen(text));
		status = write_attributes(file);
	}
	if (status != B_OK) {
		fprintf(stderr, "secret: cannot write %s: %s\n", path.Path(),
			strerror(status));
		return 1;
	}

	BEntry entry(path.Path());
	entry_ref ref;
	node_ref node;
	if (entry.GetRef(&ref) != B_OK || file.GetNodeRef(&node) != B_OK) {
		fprintf(stderr, "secret: cannot read the reference\n");
		return 1;
	}

	printf("secret: made %s (folder 0755 inside the home)\n", path.Path());
	printf("secret: probe line for person B:\n");
	printf("secret-test probe %" B_PRIdDEV " %" B_PRIdINO " %s %" B_PRIdINO
		"\n", ref.device, ref.directory, ref.name, node.node);
	return 0;
}


static int
do_touch(const char* given)
{
	BPath path;
	status_t status = B_OK;
	if (given != NULL)
		status = path.SetTo(given);
	else
		status = secret_path(path);

	BFile file;
	if (status == B_OK)
		status = file.SetTo(path.Path(), B_READ_WRITE);
	if (status == B_OK)
		status = write_attributes(file);

	printf("secret: touch %s: %s\n", path.Path(), strerror(status));
	return status == B_OK ? 0 : 1;
}


class NoticeCounter : public BLooper {
public:
	NoticeCounter()
		:
		BLooper("secret notices"),
		fQueryNotices(0)
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_QUERY_UPDATE)
			atomic_add(&fQueryNotices, 1);
		else
			BLooper::MessageReceived(message);
	}

	int32 QueryNotices()
	{
		return atomic_get(&fQueryNotices);
	}

private:
	int32 fQueryNotices;
};


/*!	Runs \a predicate on the volume and returns whether \a ref is among
	the results. */
static bool
query_finds(const BVolume& volume, const char* predicate,
	const entry_ref& ref, status_t* _status)
{
	BQuery query;
	query.SetVolume(&volume);
	query.SetPredicate(predicate);
	*_status = query.Fetch();
	if (*_status != B_OK)
		return false;

	entry_ref found;
	while (query.GetNextRef(&found) == B_OK) {
		if (found == ref)
			return true;
	}
	return false;
}


static void
check_query(const char* what, const BVolume& volume, const char* predicate,
	const entry_ref& ref)
{
	status_t status;
	bool found = query_finds(volume, predicate, ref, &status);
	bool good = sRoot ? found : !found && status == B_OK;
	char detail[160];
	snprintf(detail, sizeof(detail), "%s, fetch %s, want %s", found
		? "found" : "not found", strerror(status), sRoot ? "found"
		: "not found");
	report(what, good, detail);
}


static int
do_probe(int argc, char** argv)
{
	if (argc < 5)
		return 2;

	dev_t device = strtol(argv[2], NULL, 10);
	ino_t directory = strtoll(argv[3], NULL, 10);
	const char* name = argv[4];
	ino_t fileNode = argc > 5 ? strtoll(argv[5], NULL, 10) : -1;

	sRoot = geteuid() == 0;
	printf("secret: probing (%" B_PRIdDEV ", %" B_PRIdINO ", %s) as uid %d,"
		" %s\n", device, directory, name, (int)geteuid(), sRoot
		? "root: every check must succeed"
		: "standard account: every check must be refused");

	entry_ref ref(device, directory, name);

	// 1. BFile(entry_ref)
	BFile file(&ref, B_READ_ONLY);
	expect_refused("BFile(entry_ref)", file.InitCheck());
	file.Unset();

	// 2. BDirectory(node_ref) of the folder
	node_ref folder;
	folder.device = device;
	folder.node = directory;
	BDirectory folderDirectory(&folder);
	expect_refused("BDirectory(node_ref)", folderDirectory.InitCheck());
	folderDirectory.Unset();

	// 3. the path of the entry_ref
	BPath path;
	expect_refused("BPath(entry_ref)", path.SetTo(&ref));

	// 4. queries by name and by attribute
	BVolume volume(device);
	if (volume.InitCheck() != B_OK) {
		report("volume", false, strerror(volume.InitCheck()));
		return 1;
	}
	char predicate[256];
	snprintf(predicate, sizeof(predicate), "name==\"%s\"", name);
	check_query("query by name", volume, predicate, ref);
	snprintf(predicate, sizeof(predicate), "%s==\"%s\"", kTypeAttribute,
		kType);
	check_query("query by attribute", volume, predicate, ref);

	// 5. node monitor on the folder, and on the file when it was given
	NoticeCounter* counter = new NoticeCounter;
	counter->Run();
	BMessenger target(counter);

	status_t status = watch_node(&folder, B_WATCH_DIRECTORY | B_WATCH_STAT,
		target);
	expect_refused("watch_node(folder)", status);
	if (status == B_OK)
		watch_node(&folder, B_STOP_WATCHING, target);

	if (fileNode >= 0) {
		node_ref fileRef;
		fileRef.device = device;
		fileRef.node = fileNode;
		status = watch_node(&fileRef, B_WATCH_STAT | B_WATCH_ATTR, target);
		expect_refused("watch_node(file)", status);
		if (status == B_OK)
			watch_node(&fileRef, B_STOP_WATCHING, target);
	}

	status = watch_volume(device, B_WATCH_NAME, target);
	expect_refused("watch_volume", status);
	if (status == B_OK)
		stop_watching(target);

	// 6. live query: wait for a notice while person A runs "touch"
	BQuery live;
	live.SetVolume(&volume);
	live.SetPredicate(predicate);
	live.SetTarget(target);
	status = live.Fetch();
	if (status != B_OK) {
		report("live query", false, strerror(status));
	} else {
		entry_ref found;
		while (live.GetNextRef(&found) == B_OK)
			;
		printf("secret: now run \"secret-test touch\" as person A; waiting "
			"%d s for live query notices\n", (int)(kLiveQueryWait / 1000000));
		fflush(stdout);
		bigtime_t end = system_time() + kLiveQueryWait;
		while (system_time() < end && counter->QueryNotices() == 0)
			snooze(100000);
		// let the notices of one touch arrive together
		snooze(500000);
		int32 notices = counter->QueryNotices();
		char detail[96];
		snprintf(detail, sizeof(detail), "%d notices, want %s",
			(int)notices, sRoot ? "some" : "none");
		report("live query", sRoot ? notices > 0 : notices == 0, detail);
	}
	live.Clear();

	counter->Lock();
	counter->Quit();

	printf("secret: %s, %d failed\n", sFailures == 0 ? "PASS" : "FAIL",
		sFailures);
	return sFailures == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc >= 2 && strcmp(argv[1], "setup") == 0)
		return do_setup();
	if (argc >= 2 && strcmp(argv[1], "touch") == 0)
		return do_touch(argc > 2 ? argv[2] : NULL);
	if (argc >= 5 && strcmp(argv[1], "probe") == 0)
		return do_probe(argc, argv);

	fprintf(stderr, "usage: secret-test setup\n"
		"       secret-test probe <device> <directory> <name> [<file node>]\n"
		"       secret-test touch [<file>]\n");
	return 2;
}

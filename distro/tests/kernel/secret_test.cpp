/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Folders by reference (docs/MULTIUSER.md, "Folders by reference"): a
 * folder another person may not reach stays closed through entry_refs,
 * node_refs, queries, live queries and node monitors, while what that
 * person may reach still works.
 *
 * Usage:
 *   secret-test setup
 *       Person A. Makes ~/private (0755 inside the 0700 home) with the file
 *       "secret" and the folder "drop" (0777), and /boot/home/users/
 *       Shared/secret-test with "visible", "moving", "gone/doomed",
 *       "closing/before", the folder "watched" and "marker".
 *       Prints the probe line for person B.
 *   secret-test probe <device> <home> <private> <drop> <secret node>
 *       Person B (a standard account), or root. Runs the checks, then
 *       waits (up to 60 s) until person A has run "secret-test touch",
 *       and checks the notices that came in.
 *   secret-test touch
 *       Person A. Changes the secret file and the files in Shared, moves
 *       "moving" into ~/private/drop and back, removes the folder "gone"
 *       (and makes it again for the next run), closes the folder "closing"
 *       (0700), makes and removes "closing/after" in it and removes it
 *       (and makes it again), closes "watched" (0700) and a second later
 *       makes and removes "watched/late" (and opens it again), and counts
 *       up "marker".
 *
 * As person B every check about A's folder must be refused or quiet, and
 * every check about Shared must work. As root every check must succeed.
 * Each line starts with "secret:" and says PASS or FAIL. Exit 0 when
 * nothing failed.
 */


#include <errno.h>
#include <fs_query.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <List.h>
#include <Looper.h>
#include <NodeMonitor.h>
#include <OS.h>
#include <Path.h>
#include <Query.h>
#include <TypeConstants.h>
#include <Volume.h>


// private syscall, exported by libroot: create a folder by entry_ref
extern "C" status_t _kern_create_dir_entry_ref(dev_t device, ino_t inode,
	const char* name, int perms);


static const char* kType = "application/x-vnd.R5-secret-test";
// A query finds only an attribute with an index: BEOS:TYPE has none on an
// R5 volume (Haiku makes none either), META:nickname has one (People).
static const char* kTypeAttribute = "META:nickname";
static const char* kSecretAttribute = "R5:secret";
static const char* kSecretText = "only for person A";
static const char* kTouchAttribute = "R5:touch-count";
static const char* kSharedFolder = "/boot/home/users/Shared/secret-test";
static const bigtime_t kTouchWait = 60000000LL;
static const bigtime_t kNoticeWait = 3000000LL;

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


//! Everybody must see B_OK.
static void
expect_allowed(const char* what, status_t status)
{
	char detail[128];
	snprintf(detail, sizeof(detail), "%s, want No error", strerror(status));
	report(what, status == B_OK, detail);
}


static status_t
private_path(BPath& path, const char* leaf)
{
	status_t status = find_directory(B_USER_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append("private");
	if (status == B_OK && leaf != NULL)
		status = path.Append(leaf);
	return status;
}


static status_t
shared_path(BPath& path, const char* leaf)
{
	status_t status = path.SetTo(kSharedFolder);
	if (status == B_OK && leaf != NULL)
		status = path.Append(leaf);
	return status;
}


static status_t
write_attributes(const char* path, bool secret)
{
	BFile file(path, B_READ_WRITE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;

	// removed and written again, so that a live query sees it change
	file.RemoveAttr(kTypeAttribute);
	ssize_t written = file.WriteAttr(kTypeAttribute, B_STRING_TYPE, 0,
		kType, strlen(kType) + 1);
	if (written >= 0 && secret) {
		written = file.WriteAttr(kSecretAttribute, B_STRING_TYPE, 0,
			kSecretText, strlen(kSecretText) + 1);
	}
	return written < 0 ? (status_t)written : B_OK;
}


static status_t
make_typed_file(const char* path, bool secret)
{
	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	const char* text = "secret-test\n";
	file.Write(text, strlen(text));
	file.Unset();
	return write_attributes(path, secret);
}


static status_t
make_folder(const char* path, mode_t mode)
{
	status_t status = create_directory(path, mode);
	if (status == B_OK && chmod(path, mode) != 0)
		status = errno;
	return status;
}


static status_t
node_of(const char* path, ino_t* _node)
{
	struct stat st;
	if (stat(path, &st) != 0)
		return errno;
	*_node = st.st_ino;
	return B_OK;
}


static int32
read_touch_count()
{
	BPath path;
	if (shared_path(path, "marker") != B_OK)
		return -1;
	BFile file(path.Path(), B_READ_ONLY);
	int32 count = -1;
	if (file.InitCheck() != B_OK || file.ReadAttr(kTouchAttribute,
			B_INT32_TYPE, 0, &count, sizeof(count)) != sizeof(count)) {
		return -1;
	}
	return count;
}


static int
do_setup()
{
	BPath home, privateFolder, secret, drop;
	status_t status = find_directory(B_USER_DIRECTORY, &home);
	if (status == B_OK)
		status = private_path(privateFolder, NULL);
	if (status == B_OK)
		status = private_path(secret, "secret");
	if (status == B_OK)
		status = private_path(drop, "drop");
	if (status == B_OK)
		status = make_folder(privateFolder.Path(), 0755);
	if (status == B_OK)
		status = make_folder(drop.Path(), 0777);
	if (status == B_OK)
		status = make_typed_file(secret.Path(), true);
	if (status != B_OK) {
		fprintf(stderr, "secret: cannot make ~/private: %s\n",
			strerror(status));
		return 1;
	}

	BPath shared, visible, moving, gone, doomed, marker, closing, before;
	BPath watched;
	status = shared_path(shared, NULL);
	if (status == B_OK)
		status = shared_path(visible, "visible");
	if (status == B_OK)
		status = shared_path(moving, "moving");
	if (status == B_OK)
		status = shared_path(gone, "gone");
	if (status == B_OK)
		status = shared_path(doomed, "gone/doomed");
	if (status == B_OK)
		status = shared_path(marker, "marker");
	if (status == B_OK)
		status = shared_path(closing, "closing");
	if (status == B_OK)
		status = shared_path(before, "closing/before");
	if (status == B_OK)
		status = shared_path(watched, "watched");
	if (status == B_OK)
		status = make_folder(shared.Path(), 0755);
	if (status == B_OK)
		status = make_folder(gone.Path(), 0755);
	if (status == B_OK)
		status = make_folder(closing.Path(), 0755);
	if (status == B_OK)
		status = make_typed_file(before.Path(), false);
	if (status == B_OK)
		status = make_folder(watched.Path(), 0755);
	if (status == B_OK)
		status = make_typed_file(visible.Path(), false);
	if (status == B_OK) {
		// it may still be in ~/private/drop after a broken run
		BPath stray;
		if (private_path(stray, "drop/moving") == B_OK)
			rename(stray.Path(), moving.Path());
		status = make_typed_file(moving.Path(), false);
	}
	if (status == B_OK)
		status = make_typed_file(doomed.Path(), false);
	if (status == B_OK) {
		BFile file(marker.Path(), B_WRITE_ONLY | B_CREATE_FILE);
		status = file.InitCheck();
		int32 count = 0;
		if (status == B_OK && file.ReadAttr(kTouchAttribute, B_INT32_TYPE, 0,
				&count, sizeof(count)) != sizeof(count)) {
			count = 0;
			if (file.WriteAttr(kTouchAttribute, B_INT32_TYPE, 0, &count,
					sizeof(count)) != sizeof(count)) {
				status = B_IO_ERROR;
			}
		}
	}
	if (status != B_OK) {
		fprintf(stderr, "secret: cannot make %s: %s\n", kSharedFolder,
			strerror(status));
		return 1;
	}

	struct stat st;
	ino_t homeNode, privateNode, dropNode;
	if (stat(secret.Path(), &st) != 0
		|| node_of(home.Path(), &homeNode) != B_OK
		|| node_of(privateFolder.Path(), &privateNode) != B_OK
		|| node_of(drop.Path(), &dropNode) != B_OK) {
		fprintf(stderr, "secret: cannot read the nodes\n");
		return 1;
	}

	printf("secret: made %s, %s and %s\n", secret.Path(), drop.Path(),
		kSharedFolder);
	printf("secret: probe line for person B:\n");
	printf("secret-test probe %" B_PRIdDEV " %" B_PRIdINO " %" B_PRIdINO " %"
		B_PRIdINO " %" B_PRIdINO "\n", st.st_dev, homeNode, privateNode,
		dropNode, st.st_ino);
	return 0;
}


static int
do_touch()
{
	int failures = 0;
	BPath secret, created, visible, moving, dropped, gone, doomed, marker;
	BPath closing, before, after, watched, late;
	if (private_path(secret, "secret") != B_OK
		|| private_path(created, "drop/created") != B_OK
		|| private_path(dropped, "drop/moving") != B_OK
		|| shared_path(visible, "visible") != B_OK
		|| shared_path(moving, "moving") != B_OK
		|| shared_path(gone, "gone") != B_OK
		|| shared_path(doomed, "gone/doomed") != B_OK
		|| shared_path(marker, "marker") != B_OK
		|| shared_path(closing, "closing") != B_OK
		|| shared_path(before, "closing/before") != B_OK
		|| shared_path(after, "closing/after") != B_OK
		|| shared_path(watched, "watched") != B_OK
		|| shared_path(late, "watched/late") != B_OK) {
		fprintf(stderr, "secret: cannot make the paths\n");
		return 1;
	}

	// 1. A's own folder: nothing of this may reach person B
	status_t status = write_attributes(secret.Path(), true);
	printf("secret: touch %s: %s\n", secret.Path(), strerror(status));
	failures += status != B_OK;

	status = make_typed_file(created.Path(), true);
	if (status == B_OK && unlink(created.Path()) != 0)
		status = errno;
	printf("secret: create and remove %s: %s\n", created.Path(),
		strerror(status));
	failures += status != B_OK;

	// 2. Shared: person B must see this
	status = write_attributes(visible.Path(), false);
	printf("secret: touch %s: %s\n", visible.Path(), strerror(status));
	failures += status != B_OK;

	// 3. out of sight and back
	status = rename(moving.Path(), dropped.Path()) == 0 ? B_OK : errno;
	printf("secret: move %s to %s: %s\n", moving.Path(), dropped.Path(),
		strerror(status));
	failures += status != B_OK;
	snooze(500000);
	status = rename(dropped.Path(), moving.Path()) == 0 ? B_OK : errno;
	printf("secret: move it back: %s\n", strerror(status));
	failures += status != B_OK;

	// 4. a removal whose folder is gone right after
	status = unlink(doomed.Path()) == 0 && rmdir(gone.Path()) == 0
		? B_OK : errno;
	printf("secret: remove %s and its folder: %s\n", doomed.Path(),
		strerror(status));
	failures += status != B_OK;
	snooze(500000);
	status = make_folder(gone.Path(), 0755);
	if (status == B_OK)
		status = make_typed_file(doomed.Path(), false);
	printf("secret: make %s again for the next run: %s\n", doomed.Path(),
		strerror(status));
	failures += status != B_OK;

	// 5. a folder closed while B's live query runs (#5197): B saw "before"
	// in it, so the kernel knew B could reach it. Nothing that happens in
	// it after it closed may reach B, also not after it is gone.
	status = write_attributes(before.Path(), false);
	snooze(20000);
		// B's notice for "before" is checked first, and its answer is
		// still fresh when the folder closes
	if (status == B_OK && chmod(closing.Path(), 0700) != 0)
		status = errno;
	if (status == B_OK)
		status = make_typed_file(after.Path(), false);
	if (status == B_OK && (unlink(after.Path()) != 0
			|| unlink(before.Path()) != 0 || rmdir(closing.Path()) != 0)) {
		status = errno;
	}
	printf("secret: close %s, make and remove \"after\" in it, remove it: "
		"%s\n", closing.Path(), strerror(status));
	failures += status != B_OK;
	snooze(500000);
	status = make_folder(closing.Path(), 0755);
	if (status == B_OK)
		status = make_typed_file(before.Path(), false);
	printf("secret: make %s again for the next run: %s\n", before.Path(),
		strerror(status));
	failures += status != B_OK;

	// 6. a folder closed while B watches it (#5197): the watch stops
	// without a notice, so "late" may not reach B
	status = chmod(watched.Path(), 0700) == 0 ? B_OK : errno;
	snooze(1000000);
		// the kernel checks the watches again within a fraction of this
	if (status == B_OK)
		status = make_typed_file(late.Path(), false);
	if (status == B_OK && unlink(late.Path()) != 0)
		status = errno;
	if (status == B_OK && chmod(watched.Path(), 0755) != 0)
		status = errno;
	printf("secret: close %s, make and remove \"late\" in it, open it "
		"again: %s\n", watched.Path(), strerror(status));
	failures += status != B_OK;

	// 7. last: the marker tells the probe that all of this ran
	BFile file(marker.Path(), B_READ_WRITE);
	int32 count = 0;
	status = file.InitCheck();
	if (status == B_OK) {
		file.ReadAttr(kTouchAttribute, B_INT32_TYPE, 0, &count, sizeof(count));
		count++;
		if (file.WriteAttr(kTouchAttribute, B_INT32_TYPE, 0, &count,
				sizeof(count)) != sizeof(count)) {
			status = B_IO_ERROR;
		}
	}
	printf("secret: marker %s: %s, count %d\n", marker.Path(),
		strerror(status), (int)count);
	failures += status != B_OK;

	return failures == 0 ? 0 : 1;
}


class NoticeRecorder : public BLooper {
public:
	NoticeRecorder()
		:
		BLooper("secret notices")
	{
	}

	virtual ~NoticeRecorder()
	{
		for (int32 i = 0; BMessage* message
				= (BMessage*)fMessages.ItemAt(i); i++) {
			delete message;
		}
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_QUERY_UPDATE
			|| message->what == B_NODE_MONITOR) {
			fMessages.AddItem(new BMessage(*message));
		} else
			BLooper::MessageReceived(message);
	}

	//! The looper must be locked.
	const BList& Messages() const
	{
		return fMessages;
	}

private:
	BList fMessages;
};


struct probe_nodes {
	dev_t	device;
	ino_t	home;
	ino_t	privateFolder;
	ino_t	drop;
	ino_t	secret;
	ino_t	shared;
};


static bool
has_directory(const BMessage* message, const char* field, ino_t directory)
{
	int64 value;
	return message->FindInt64(field, &value) == B_OK && value == directory;
}


static bool
has_name(const BMessage* message, const char* field, const char* name)
{
	const char* value;
	return message->FindString(field, &value) == B_OK
		&& strcmp(value, name) == 0;
}


//! Whether \a message tells anything about A's private folder.
static bool
names_hidden(const BMessage* message, const probe_nodes& nodes)
{
	static const char* kDirectoryFields[]
		= { "directory", "from directory", "to directory" };
	for (size_t i = 0; i < B_COUNT_OF(kDirectoryFields); i++) {
		if (has_directory(message, kDirectoryFields[i], nodes.home)
			|| has_directory(message, kDirectoryFields[i],
				nodes.privateFolder)
			|| has_directory(message, kDirectoryFields[i], nodes.drop)) {
			return true;
		}
	}
	int64 node;
	if (message->FindInt64("node", &node) == B_OK && node == nodes.secret)
		return true;
	return has_name(message, "name", "secret")
		|| has_name(message, "name", "created")
		|| has_name(message, "name", "after")
		|| has_name(message, "name", "late")
		|| has_name(message, "from name", "secret");
}


/*!	Counts the messages with \a opcode (or any, -1) and \a name ("name"
	field, or NULL for any) in \a directory (the "directory" field, or -1
	for any). */
static int32
count_notices(const BList& messages, int32 opcode, const char* name,
	ino_t directory)
{
	int32 count = 0;
	for (int32 i = 0; i < messages.CountItems(); i++) {
		const BMessage* message = (const BMessage*)messages.ItemAt(i);
		int32 messageOpcode;
		if (message->FindInt32("opcode", &messageOpcode) != B_OK)
			continue;
		if (opcode >= 0 && messageOpcode != opcode)
			continue;
		if (name != NULL && !has_name(message, "name", name))
			continue;
		if (directory >= 0 && !has_directory(message, "directory", directory))
			continue;
		count++;
	}
	return count;
}


static int32
count_hidden(const BList& messages, const probe_nodes& nodes)
{
	int32 count = 0;
	for (int32 i = 0; i < messages.CountItems(); i++) {
		if (names_hidden((const BMessage*)messages.ItemAt(i), nodes))
			count++;
	}
	return count;
}


//! B must get no notice about A's folder, root must get some.
static void
expect_quiet(const char* what, const BList& messages,
	const probe_nodes& nodes)
{
	int32 hidden = count_hidden(messages, nodes);
	char detail[128];
	snprintf(detail, sizeof(detail), "%d of %d notices about A's folder, "
		"want %s", (int)hidden, (int)messages.CountItems(),
		sRoot ? "some" : "none");
	report(what, sRoot ? hidden > 0 : hidden == 0, detail);
}


//! Everybody must get at least one such notice.
static void
expect_notice(const char* what, const BList& messages, int32 opcode,
	const char* name, ino_t directory)
{
	int32 count = count_notices(messages, opcode, name, directory);
	char detail[96];
	snprintf(detail, sizeof(detail), "%d notices, want some", (int)count);
	report(what, count > 0, detail);
}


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


//! B must not find \a ref, root must.
static void
check_query_hidden(const char* what, const BVolume& volume,
	const char* predicate, const entry_ref& ref)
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


//! Everybody must find \a ref.
static void
check_query_found(const char* what, const BVolume& volume,
	const char* predicate, const entry_ref& ref)
{
	status_t status;
	bool found = query_finds(volume, predicate, ref, &status);
	char detail[160];
	snprintf(detail, sizeof(detail), "%s, fetch %s, want found", found
		? "found" : "not found", strerror(status));
	report(what, found, detail);
}


//! A uid 0 team other than the kernel, for example the registrar.
static team_id
find_root_team()
{
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid == 0 && info.team != B_SYSTEM_TEAM)
			return info.team;
	}
	return -1;
}


static void
read_raw_notices(port_id port, BList& messages)
{
	while (true) {
		ssize_t size = port_buffer_size_etc(port, B_RELATIVE_TIMEOUT, 0);
		if (size < 0)
			break;
		char* buffer = (char*)malloc(size > 0 ? size : 1);
		if (buffer == NULL)
			break;
		int32 code;
		ssize_t read = read_port_etc(port, &code, buffer, size,
			B_RELATIVE_TIMEOUT, 0);
		if (read >= 0) {
			BMessage* message = new BMessage;
			if (message->Unflatten(buffer, read) == B_OK)
				messages.AddItem(message);
			else
				delete message;
		}
		free(buffer);
		if (read < 0)
			break;
	}
}


static int
do_probe(int argc, char** argv)
{
	if (argc < 7)
		return 2;

	probe_nodes nodes;
	nodes.device = strtol(argv[2], NULL, 10);
	nodes.home = strtoll(argv[3], NULL, 10);
	nodes.privateFolder = strtoll(argv[4], NULL, 10);
	nodes.drop = strtoll(argv[5], NULL, 10);
	nodes.secret = strtoll(argv[6], NULL, 10);
	if (node_of(kSharedFolder, &nodes.shared) != B_OK) {
		report("Shared folder", false, "run secret-test setup as A first");
		return 1;
	}

	sRoot = geteuid() == 0;
	printf("secret: probing as uid %d, %s\n", (int)geteuid(), sRoot
		? "root: every check must succeed"
		: "standard account: A's folder must stay closed");

	const dev_t device = nodes.device;
	entry_ref secretRef(device, nodes.privateFolder, "secret");

	// 1. BFile(entry_ref)
	BFile file(&secretRef, B_READ_ONLY);
	expect_refused("BFile(entry_ref)", file.InitCheck());
	file.Unset();

	// 2. BDirectory(node_ref) of the folder
	node_ref folder;
	folder.device = device;
	folder.node = nodes.privateFolder;
	BDirectory folderDirectory(&folder);
	expect_refused("BDirectory(node_ref)", folderDirectory.InitCheck());
	folderDirectory.Unset();

	// 3. BDirectory(entry_ref) with a name: ~/private from A's home
	entry_ref privateRef(device, nodes.home, "private");
	BDirectory namedDirectory(&privateRef);
	expect_refused("BDirectory(entry_ref)", namedDirectory.InitCheck());
	namedDirectory.Unset();

	// 4. the path of the entry_ref
	BPath path;
	expect_refused("BPath(entry_ref)", path.SetTo(&secretRef));

	// 5. creating by entry_ref in ~/private/drop (0777: only the walk
	// above it keeps person B out)
	entry_ref newFileRef(device, nodes.drop, "b-was-here");
	BFile newFile(&newFileRef, B_WRITE_ONLY | B_CREATE_FILE);
	status_t status = newFile.InitCheck();
	expect_refused("BFile(entry_ref, B_CREATE_FILE)", status);
	newFile.Unset();
	if (status == B_OK)
		BEntry(&newFileRef).Remove();

	status = _kern_create_dir_entry_ref(device, nodes.drop, "b-folder", 0755);
	expect_refused("create folder by entry_ref", status);
	if (status == B_OK) {
		entry_ref newFolderRef(device, nodes.drop, "b-folder");
		BEntry(&newFolderRef).Remove();
	}

	// 6. queries by name and by attribute
	BVolume volume(device);
	if (volume.InitCheck() != B_OK) {
		report("volume", false, strerror(volume.InitCheck()));
		return 1;
	}
	char predicate[256];
	snprintf(predicate, sizeof(predicate), "name==\"secret\"");
	check_query_hidden("query by name", volume, predicate, secretRef);
	snprintf(predicate, sizeof(predicate), "%s==\"%s\"", kTypeAttribute,
		kType);
	check_query_hidden("query by attribute", volume, predicate, secretRef);
	entry_ref visibleRef(device, nodes.shared, "visible");
	check_query_found("query finds Shared (control)", volume, predicate,
		visibleRef);

	// 7. node monitors
	NoticeRecorder* recorder = new NoticeRecorder;
	NoticeRecorder* watchRecorder = new NoticeRecorder;
	recorder->Run();
	watchRecorder->Run();
	BMessenger target(recorder);
	BMessenger watchTarget(watchRecorder);

	status = watch_node(&folder, B_WATCH_DIRECTORY | B_WATCH_STAT, target);
	expect_refused("watch_node(folder)", status);
	if (status == B_OK)
		watch_node(&folder, B_STOP_WATCHING, target);

	node_ref secretNode;
	secretNode.device = device;
	secretNode.node = nodes.secret;
	status = watch_node(&secretNode, B_WATCH_STAT | B_WATCH_ATTR, target);
	expect_refused("watch_node(file)", status);
	if (status == B_OK)
		watch_node(&secretNode, B_STOP_WATCHING, target);

	status = watch_volume(device, B_WATCH_NAME, target);
	expect_refused("watch_volume", status);
	if (status == B_OK)
		stop_watching(target);

	node_ref sharedNode;
	sharedNode.device = device;
	sharedNode.node = nodes.shared;
	status = watch_node(&sharedNode, B_WATCH_DIRECTORY, watchTarget);
	expect_allowed("watch_node(Shared folder)", status);

	// a Shared folder that A closes while B watches it (#5197)
	BPath watchedPath;
	node_ref watchedNode;
	watchedNode.device = device;
	status = shared_path(watchedPath, "watched");
	if (status == B_OK)
		status = node_of(watchedPath.Path(), &watchedNode.node);
	if (status == B_OK)
		status = watch_node(&watchedNode, B_WATCH_DIRECTORY, watchTarget);
	expect_allowed("watch_node(Shared/watched, open)", status);

	// 8. live query
	BQuery live;
	live.SetVolume(&volume);
	live.SetPredicate(predicate);
	live.SetTarget(target);
	status = live.Fetch();
	expect_allowed("live query", status);
	if (status == B_OK) {
		entry_ref found;
		while (live.GetNextRef(&found) == B_OK)
			;
	}

	// 9. a live query on a port of a uid 0 team that B may not read
	team_id rootTeam = find_root_team();
	port_id foreignPort = -1;
	if (rootTeam >= 0) {
		int32 cookie = 0;
		port_info info;
		if (get_next_port_info(rootTeam, &cookie, &info) == B_OK)
			foreignPort = info.port;
	}
	if (foreignPort < 0) {
		report("live query on another team's port", false,
			"no port of a uid 0 team found");
	} else {
		DIR* query = fs_open_live_query(device, predicate, B_LIVE_QUERY,
			foreignPort, 0);
		status = query != NULL ? B_OK : errno;
		bool good = sRoot ? status == B_OK : status != B_OK;
		char detail[128];
		snprintf(detail, sizeof(detail), "%s, want %s", strerror(status),
			sRoot ? "No error" : "refused");
		report("live query on another team's port", good, detail);
		if (query != NULL)
			fs_close_query(query);
	}

	// 10. B's own port, given to a uid 0 team: the notices must still be
	// checked for B, who opened the query (B_QUERY_WATCH_ALL also sends
	// moves and attribute changes)
	port_id ownPort = create_port(200, "secret-test notices");
	DIR* rawQuery = NULL;
	if (ownPort < 0 || rootTeam < 0) {
		report("live query on a port given away", false,
			"no port or no uid 0 team");
	} else {
		status = set_port_owner(ownPort, rootTeam);
		if (status == B_OK) {
			rawQuery = fs_open_live_query(device, predicate,
				B_LIVE_QUERY | B_QUERY_WATCH_ALL, ownPort, 0);
			status = rawQuery != NULL ? B_OK : errno;
		}
		expect_allowed("live query on a port given away", status);
		if (rawQuery != NULL) {
			while (fs_read_query(rawQuery) != NULL)
				;
		}
	}

	// 11. wait for person A
	int32 touchCount = read_touch_count();
	printf("secret: now run \"secret-test touch\" as person A; waiting up to "
		"%d s\n", (int)(kTouchWait / 1000000));
	fflush(stdout);
	bigtime_t end = system_time() + kTouchWait;
	while (system_time() < end && read_touch_count() == touchCount)
		snooze(100000);
	bool touched = touchCount >= 0 && read_touch_count() != touchCount;
	report("touch ran (marker in Shared changed)", touched,
		touched ? "the notice checks below count" : "they do not count");
	// the notices are checked by a kernel thread; let them arrive
	snooze(kNoticeWait);

	BList rawMessages;
	if (rawQuery != NULL)
		read_raw_notices(ownPort, rawMessages);

	recorder->Lock();
	watchRecorder->Lock();
	const BList& queryMessages = recorder->Messages();
	const BList& watchMessages = watchRecorder->Messages();

	// live query (BQuery: no B_QUERY_WATCH_ALL, a move is a removal and a
	// creation)
	expect_notice("live query: own files (control)", queryMessages, -1,
		"visible", nodes.shared);
	expect_quiet("live query: nothing from A's folder", queryMessages, nodes);
	expect_notice("live query: moved out of sight is a removal",
		queryMessages, B_ENTRY_REMOVED, "moving", nodes.shared);
	expect_notice("live query: moved into sight is a creation",
		queryMessages, B_ENTRY_CREATED, "moving", nodes.shared);
	expect_notice("live query: removal from a folder that is gone",
		queryMessages, B_ENTRY_REMOVED, "doomed", -1);

	// node monitor on the Shared folder and on Shared/watched
	expect_quiet("watch: nothing from A's folder", watchMessages, nodes);
	{
		int32 late = count_notices(watchMessages, -1, "late", -1);
		char detail[96];
		snprintf(detail, sizeof(detail), "%d notices for \"late\", want %s",
			(int)late, sRoot ? "some" : "none");
		report("watch: a folder closed while watched stops quietly",
			sRoot ? late > 0 : late == 0, detail);
	}
	if (sRoot) {
		expect_notice("watch: moves stay moves", watchMessages,
			B_ENTRY_MOVED, "moving", -1);
	} else {
		expect_notice("watch: moved out of sight is a removal",
			watchMessages, B_ENTRY_REMOVED, "moving", nodes.shared);
		expect_notice("watch: moved into sight is a creation",
			watchMessages, B_ENTRY_CREATED, "moving", nodes.shared);
	}

	// live query on the port given away
	if (rawQuery != NULL) {
		expect_notice("given port: own files (control)", rawMessages, -1,
			"visible", nodes.shared);
		expect_quiet("given port: nothing from A's folder", rawMessages,
			nodes);
		if (!sRoot) {
			expect_notice("given port: moved out of sight is a removal",
				rawMessages, B_ENTRY_REMOVED, "moving", nodes.shared);
		}
	}

	watchRecorder->Unlock();
	recorder->Unlock();

	if (rawQuery != NULL)
		fs_close_query(rawQuery);
	if (ownPort >= 0)
		delete_port(ownPort);
	stop_watching(watchTarget);
	live.Clear();

	for (int32 i = 0; i < rawMessages.CountItems(); i++)
		delete (BMessage*)rawMessages.ItemAt(i);

	recorder->Lock();
	recorder->Quit();
	watchRecorder->Lock();
	watchRecorder->Quit();

	if (!touched) {
		printf("secret: FAIL, person A did not run touch in time\n");
		return 1;
	}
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
		return do_touch();
	if (argc >= 7 && strcmp(argv[1], "probe") == 0)
		return do_probe(argc, argv);

	fprintf(stderr, "usage: secret-test setup\n"
		"       secret-test probe <device> <home> <private> <drop> "
		"<secret node>\n"
		"       secret-test touch\n");
	return 2;
}

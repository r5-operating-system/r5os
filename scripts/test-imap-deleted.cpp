/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// Host test for IMAPFolder.cpp: which messages go to the server's Trash, and
// which are fetched again (#5878). It builds the real file against the
// stand-in kits in scripts/imap-host. The numbered cases are those of the
// issue. What the worker sends to the server is not tested here.
#include "ImapHostKit.h"

#include <StoredUIDs.h>

// In place of Commands.h and IMAPProtocol.h, which need the network kit.
#define COMMANDS_H
#define IMAP_PROTOCOL_H


namespace IMAP {

typedef std::vector<uint32> MessageUIDList;

enum {
	kSeen			= 0x01,
	kAnswered		= 0x02,
	kFlagged		= 0x04
};

enum {
	kFetchHeader	= 0x01,
	kFetchBody		= 0x02,
	kFetchAll		= kFetchHeader | kFetchBody,
	kFetchFlags		= 0x04
};

}	// namespace IMAP


class IMAPFolder;


struct HostSettings {
	bool DeleteRemoteWhenLocal() const { return deleteRemote; }

	bool	deleteRemote = true;
};


class IMAPProtocol {
public:
	IMAPProtocol(int32 account)
		:
		fAccount(account)
	{
	}

	const HostSettings* Settings() const { return &settings; }
	const BMailAccountSettings& AccountSettings() const { return fAccount; }

	BMailFilterAction MessageStored(IMAPFolder&, entry_ref& ref, BFile& file,
		uint32, BMessage&)
	{
		// What HaikuMailFormatFilter writes.
		int32 account = fAccount.AccountID();
		file.WriteAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &account,
			sizeof(account));
		if (ruleRemovesFile)
			gDisk.Remove(ref.directory, ref.name);
		return ruleAction;
	}
	status_t MarkMessageAsRead(const entry_ref&, read_flags)
		{ return B_OK; }

	HostSettings			settings;
	BMailFilterAction		ruleAction = B_NO_MAIL_ACTION;
	bool					ruleRemovesFile = false;

private:
	BMailAccountSettings	fAccount;
};


#include "IMAPFolder.cpp"


static const uint32 kValidity = 1;
static const int32 kAccount = 1001;
static const int32 kOtherAccount = 1002;

static int sFailures = 0;
static int sCases = 0;


static void
check(bool passed, const char* name)
{
	sCases++;
	if (!passed) {
		printf("FAIL %s\n", name);
		sFailures++;
	}
}


static entry_ref
make_directory(const char* name)
{
	gDisk.Add(gDisk.root, name, true);
	return entry_ref(kHostDevice, gDisk.root, name);
}


static ino_t
id_of(const entry_ref& ref)
{
	return gDisk.Find(ref.directory, ref.name);
}


static entry_ref
in(const entry_ref& directory, const char* name)
{
	return entry_ref(kHostDevice, id_of(directory), name);
}


static entry_ref
in_trash(const char* name)
{
	return entry_ref(kHostDevice, gDisk.trash, name);
}


static void
move(const entry_ref& from, const entry_ref& to)
{
	gDisk.Move(from.directory, from.name, to.directory, to.name);
}


static void
start_again()
{
	gDisk = HostDisk();
	gAccounts.clear();
	gAccounts.push_back(BMailAccountSettings(kAccount));
	gAccounts.push_back(BMailAccountSettings(kOtherAccount));
}


// mail_daemon with one folder of an account, from its start to its end.
struct Daemon {
	Daemon(const entry_ref& directory, const char* mailbox,
		int32 account = kAccount, bool deleteRemote = true)
		:
		protocol(account),
		folder(protocol, mailbox, directory),
		ref(directory)
	{
		protocol.settings.deleteRemote = deleteRemote;
		folder.Init();
		folder.SetUIDValidity(kValidity);
	}

	void Store(uint32 uid, const char* name)
	{
		entry_ref file = in(ref, name);
		gDisk.Add(file.directory, name, false);
		BFile stream(&file, B_READ_WRITE);
		folder.MessageStored(file, stream,
			IMAP::kFetchAll | IMAP::kFetchFlags, uid, 0);
		folder.WriteStoredUIDs();
	}

	// One check, with these messages on the server.
	void Check(const IMAP::MessageUIDList& onServer)
	{
		trash.clear();
		fetch.clear();
		folder.HasRestored();
		for (size_t i = 0; i < onServer.size(); i++)
			folder.SyncMessageFlags(onServer[i], 0);
		folder.MessageEntriesFetched();
		for (size_t i = 0; i < onServer.size(); i++) {
			if (folder.NeedsMessage(onServer[i]))
				fetch.push_back(onServer[i]);
		}

		// As CheckMailboxesCommand and MoveMessageCommand.
		IMAP::MessageUIDList uids;
		IMAPFolder::UIDFlagsList flags;
		folder.TakeServerChanges(uids, flags);
		for (size_t i = 0; i < uids.size(); i++) {
			if (folder.WantsTrash(uids[i]))
				trash.push_back(uids[i]);
		}
	}

	bool Trashes(uint32 uid) const
		{ return std::find(trash.begin(), trash.end(), uid) != trash.end(); }
	bool Fetches(uint32 uid) const
		{ return std::find(fetch.begin(), fetch.end(), uid) != fetch.end(); }
	bool Nothing() const { return trash.empty() && fetch.empty(); }

	// The node monitor says that a file was removed, as
	// IMAPProtocol::_HandleNodeMonitor() does it: whether its message goes to
	// the server's Trash.
	bool Removed(const entry_ref& file, ino_t node)
	{
		uint32 uid;
		if (folder.FindRemoved(file, node, uid) != B_OK)
			return false;
		return folder.DetachMessage(file, node, uid, true) == B_OK
			&& folder.WantsTrash(uid);
	}

	IMAPProtocol			protocol;
	IMAPFolder				folder;
	entry_ref				ref;
	IMAP::MessageUIDList	trash;
	IMAP::MessageUIDList	fetch;
};


// #pragma mark - case 1: moved while mail_daemon is off


static void
test_moved_while_off()
{
	const char* places[] = { "other folder of the account",
		"folder outside the account", "folder in the Trash" };
	for (int32 i = 0; i < 3; i++) {
		start_again();
		entry_ref inbox = make_directory("inbox");
		entry_ref archive = make_directory("archive");
		entry_ref documents = make_directory("documents");
		gDisk.Add(gDisk.trash, "old", true);
		{
			Daemon daemon(inbox, "INBOX");
			daemon.Store(1, "one");
			daemon.Store(2, "two");
			daemon.Check({1, 2});
			check(daemon.Nothing(), "1: nothing to do at first");
		}
		entry_ref target = i == 0 ? in(archive, "one")
			: i == 1 ? in(documents, "one") : in(in_trash("old"), "one");
		move(in(inbox, "one"), target);

		Daemon daemon(inbox, "INBOX");
		daemon.Check({1, 2});
		BString name("1: moved while off is fetched again, not deleted: ");
		name << places[i];
		check(daemon.trash.empty() && daemon.Fetches(1) && !daemon.Fetches(2),
			name.String());
		check(id_of(target) != 0, "1: the moved file stays");

		if (i == 0) {
			Daemon other(archive, "Archive");
			other.Check({1});
			check(other.trash.empty() && other.Fetches(1)
				&& id_of(target) != 0,
				"1: the other folder does not take it for its own message 1");
		}
	}
}


static void
test_renamed_while_off()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	move(in(inbox, "one"), in(inbox, "uno"));
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1});
	check(daemon.Nothing() && id_of(in(inbox, "uno")) != 0,
		"1: renamed while off stays the same message");
}


static void
test_trashed_while_off()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
		daemon.Store(2, "two");
		daemon.Store(3, "three");
	}
	move(in(inbox, "one"), in_trash("one"));
	gDisk.Remove(id_of(inbox), "two");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Check({2, 3});
		check(daemon.trash.empty(),
			"the server does not have the deleted message anymore");
		// The Trash is emptied before the server lists the message.
		gDisk.Remove(gDisk.trash, "one");
		daemon.Check({1, 2, 3});
		check(daemon.Trashes(1) && !daemon.Fetches(1),
			"in the Trash while off is deleted on the server");
		check(!daemon.Trashes(2) && daemon.Fetches(2),
			"removed without the Trash while off comes back");
		check(!daemon.Trashes(3) && !daemon.Fetches(3),
			"a message that is still there is left alone");
	}
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1, 2, 3});
	check(daemon.Trashes(1) && !daemon.Fetches(1),
		"a deleted message is still deleted after a restart");
}


static void
test_emptied_trash_while_off()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	move(in(inbox, "one"), in_trash("one"));
	gDisk.Remove(gDisk.trash, "one");
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1});
	check(daemon.trash.empty() && daemon.Fetches(1),
		"in a Trash that was emptied while off comes back");
}


static void
test_trashed_while_off_keep()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX", kAccount, false);
		daemon.Store(1, "one");
	}
	move(in(inbox, "one"), in_trash("one"));
	{
		Daemon daemon(inbox, "INBOX", kAccount, false);
		daemon.Check({1});
		check(daemon.Nothing(),
			"without \"delete on the server\" the server keeps it");
	}
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1});
	check(daemon.Nothing(),
		"turned on later, it is not for what was deleted before");
}


static void
test_unreadable_file()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
		daemon.Store(2, "two");
	}
	gDisk.nodes[id_of(in(inbox, "one"))].readError = B_IO_ERROR;
	move(in(inbox, "two"), in_trash("two"));
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1, 2});
	check(daemon.trash.empty(),
		"when a file cannot be read, nothing is deleted");

	start_again();
	inbox = make_directory("inbox");
	{
		Daemon before(inbox, "INBOX");
		before.Store(1, "one");
	}
	move(in(inbox, "one"), in_trash("one"));
	gDisk.nodes[id_of(in_trash("one"))].readError = B_IO_ERROR;
	Daemon after(inbox, "INBOX");
	after.Check({1});
	check(after.trash.empty() && after.Fetches(1),
		"a file in the Trash that cannot be read does not count");
}


// #pragma mark - case 2: the same UID and UIDVALIDITY elsewhere


static void
test_same_uids_in_trash()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	entry_ref archive = make_directory("archive");
	entry_ref otherInbox = make_directory("other inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	{
		Daemon daemon(archive, "Archive");
		daemon.Store(1, "one");
	}
	{
		Daemon daemon(otherInbox, "INBOX", kOtherAccount);
		daemon.Store(1, "one");
	}
	// Message 1 of all three is gone; only that of the archive and of the
	// other account is in the Trash.
	gDisk.Remove(id_of(inbox), "one");
	move(in(archive, "one"), in_trash("one"));
	move(in(otherInbox, "one"), in_trash("one 2"));
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Check({1});
		check(daemon.trash.empty() && daemon.Fetches(1),
			"2: the message of another folder or account in the Trash "
			"does not count");
	}
	{
		Daemon daemon(archive, "Archive");
		daemon.Check({1});
		check(daemon.Trashes(1), "2: it counts for its own folder");
	}
	Daemon daemon(otherInbox, "INBOX", kOtherAccount);
	daemon.Check({1});
	check(daemon.Trashes(1), "2: it counts for its own account");
}


static void
test_other_account_file()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	entry_ref otherInbox = make_directory("other inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	{
		Daemon daemon(otherInbox, "INBOX", kOtherAccount);
		daemon.Store(1, "from the other");
		daemon.Store(2, "two from the other");
	}
	// Both to the inbox of the first account, whose own message 1 is gone.
	move(in(inbox, "one"), in_trash("one"));
	move(in(otherInbox, "from the other"), in(inbox, "from the other"));
	move(in(otherInbox, "two from the other"),
		in(inbox, "two from the other"));

	Daemon daemon(inbox, "INBOX");
	daemon.Check({1, 2});
	check(daemon.Trashes(1),
		"2: a file of another account does not hide a deleted message");
	check(daemon.Fetches(2),
		"2: nor a new message with the same UID");
	daemon.Check({});
	check(id_of(in(inbox, "from the other")) != 0
		&& id_of(in(inbox, "two from the other")) != 0,
		"2: and it is not removed when the server has no such message");

	entry_ref file = in(inbox, "from the other");
	check(!daemon.folder.AddRestored(file)
		&& !daemon.folder.IsMessage(file, 1),
		"2: moved here while on, it is not taken for a restored message");
}


static void
test_account_made_again()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	gAccounts.erase(gAccounts.begin());
	gAccounts.push_back(BMailAccountSettings(1003));
	Daemon daemon(inbox, "INBOX", 1003);
	daemon.Check({1});
	check(daemon.Nothing(),
		"2: the files of an account that was removed and added again stay");
	int32 account = 0;
	entry_ref file = in(inbox, "one");
	BNode(&file).ReadAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &account,
		sizeof(account));
	check(account == 1003, "2: they get the number of the new account");
}


// #pragma mark - case 3: a removal while a rename is still to be told


static void
test_rename_pending()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.Store(1, "one");
	daemon.Store(2, "two");
	daemon.Check({1, 2});

	entry_ref one = in(inbox, "one");
	entry_ref two = in(inbox, "two");
	ino_t oneNode = id_of(one);
	ino_t twoNode = id_of(two);
	gDisk.Remove(id_of(inbox), "two");
	move(one, in(inbox, "uno"));

	check(daemon.Removed(two, twoNode), "3: the removed one is deleted");
	check(!daemon.folder.WantsTrash(1),
		"3: the one with a new name is not deleted with it");
	daemon.folder.MessageRenamed(one, in(inbox, "uno"), oneNode);
	daemon.Check({1});
	check(daemon.Nothing() && id_of(in(inbox, "uno")) != 0,
		"3: it stays the same message");
}


static void
test_name_used_again()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.Store(1, "one");
	daemon.Store(2, "two");
	daemon.Check({1, 2});

	// Message 2 gets the name of message 1, which that removes.
	entry_ref one = in(inbox, "one");
	entry_ref two = in(inbox, "two");
	ino_t oneNode = id_of(one);
	ino_t twoNode = id_of(two);
	move(two, one);
	check(daemon.Removed(one, oneNode),
		"3: a message that another one replaced is deleted");
	daemon.folder.MessageRenamed(two, one, twoNode);
	check(!daemon.Removed(one, oneNode) && !daemon.folder.WantsTrash(2),
		"3: a late removal does not touch the message with that name now");

	// Another program saves the message: a new file with the old name.
	ino_t saved = gDisk.Add(id_of(inbox), "new", false);
	gDisk.nodes[saved].attributes = gDisk.nodes[twoNode].attributes;
	move(in(inbox, "new"), one);
	check(!daemon.Removed(one, twoNode) && !daemon.folder.WantsTrash(2),
		"3: a message that is saved anew is not deleted");
	daemon.Check({2});
	check(daemon.Nothing(), "3: and it stays the same message");
	gDisk.Remove(id_of(inbox), "one");
	check(daemon.Removed(one, saved), "3: until it is removed itself");
}


static void
test_replaced_and_renamed()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.Store(1, "one");
	daemon.Store(2, "two");
	daemon.Check({1, 2});

	// Message 2 replaces message 1 and gets another name after that, which
	// is still to be told. For a moment both have the same name here.
	entry_ref one = in(inbox, "one");
	entry_ref two = in(inbox, "two");
	ino_t oneNode = id_of(one);
	ino_t twoNode = id_of(two);
	move(two, one);
	move(one, in(inbox, "dos"));
	daemon.folder.MessageRenamed(two, one, twoNode);
	check(daemon.Removed(one, oneNode) && daemon.folder.WantsTrash(1)
		&& !daemon.folder.WantsTrash(2),
		"3: of two with one name, only the removed one is deleted");
	daemon.folder.MessageRenamed(one, in(inbox, "dos"), twoNode);
	daemon.Check({2});
	check(daemon.Nothing() && id_of(in(inbox, "dos")) != 0,
		"3: the other one stays");
}


static void
test_saved_without_attributes()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.Store(1, "one");
	daemon.Check({1});
	entry_ref one = in(inbox, "one");
	ino_t oneNode = id_of(one);
	gDisk.Remove(id_of(inbox), "one");
	gDisk.Add(id_of(inbox), "one", false);
	check(!daemon.Removed(one, oneNode),
		"3: a file saved anew without its attributes is not deleted");
	daemon.Check({1});
	check(daemon.trash.empty() && daemon.Fetches(1) && id_of(one) != 0,
		"3: its message is fetched again");
}


// #pragma mark - case 4: put in the Trash and restored


static void
test_restored_while_off()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
		daemon.Check({1});
		uint32 uid;
		entry_ref one = in(inbox, "one");
		check(daemon.folder.DetachMessage(one, id_of(one), uid, true) == B_OK
			&& uid == 1 && daemon.folder.WantsTrash(1),
			"4: put in the Trash while on goes to the server's Trash");
		move(one, in_trash("one"));
		daemon.folder.MoveDone(1);
		daemon.folder.SetTrashUID(1, 9, 70);
	}
	move(in_trash("one"), in(inbox, "one"));

	Daemon daemon(inbox, "INBOX");
	daemon.Check({});
	IMAPFolder::RestoredMessage message;
	check(daemon.folder.TakeRestored(message) && message.uid == 1,
		"4: restored while off is to be put back on the server");
	uint32 validity;
	check(daemon.folder.TrashUID(1, validity) == 70 && validity == 9,
		"4: and it is known which one it is in the server's Trash");
	check(daemon.folder.TrashUID(2, validity) == 0,
		"4: of another message it is not known");
	check(daemon.Nothing() && id_of(in(inbox, "one")) != 0,
		"4: the restored file stays");

	daemon.folder.SetTrashUID(2, 10, 3);
	check(daemon.folder.TrashUID(1, validity) == 0
		&& daemon.folder.TrashUID(2, validity) == 3 && validity == 10,
		"4: a server's Trash that was made again has other UIDs");
}


static void
test_trashed_and_restored_while_off()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
	}
	// In one step: mail_daemon does not run in between.
	move(in(inbox, "one"), in_trash("one"));
	move(in_trash("one"), in(inbox, "one"));
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Check({1});
		check(daemon.Nothing() && !daemon.folder.HasRestored(),
			"4: in the Trash and back while off changes nothing");
	}

	// In two steps: it runs in between, but does not reach the server.
	move(in(inbox, "one"), in_trash("one"));
	{
		Daemon daemon(inbox, "INBOX");
		daemon.folder.HasFile(1);
		check(daemon.folder.WantsTrash(1), "4: it is known as deleted");
	}
	move(in_trash("one"), in(inbox, "one"));
	Daemon daemon(inbox, "INBOX");
	check(!daemon.folder.WantsTrash(1),
		"4: restored before it was sent, it does not go to the Trash");
	daemon.Check({1});
	check(daemon.Nothing() && daemon.folder.HasRestored(),
		"4: and it becomes a message of the folder again");
}


static void
test_restored_while_waiting()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.Store(1, "one");
	daemon.Check({1});
	entry_ref one = in(inbox, "one");
	uint32 uid;
	daemon.folder.DetachMessage(one, id_of(one), uid, true);
	move(one, in_trash("one"));
	daemon.folder.MoveFailed(1);
	move(in_trash("one"), one);
	check(daemon.folder.AddRestored(one) && !daemon.folder.WantsTrash(1),
		"4: restored while the move waits, it is called off");
	daemon.Check({1});
	check(daemon.Nothing(), "4: also when it had failed before");
	check(daemon.folder.AdoptMessage(one, kValidity, 1, true),
		"4: the folder takes it back");
	daemon.Check({1});
	check(daemon.Nothing() && id_of(one) != 0,
		"4: and it is one of its messages");
}


// #pragma mark - the rest


static void
test_refused_move()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	{
		Daemon daemon(inbox, "INBOX");
		daemon.Store(1, "one");
		daemon.Check({1});
		entry_ref one = in(inbox, "one");
		ino_t node = id_of(one);
		gDisk.Remove(id_of(inbox), "one");
		check(daemon.Removed(one, node), "removed while on is deleted");
		daemon.folder.MoveFailed(1);
		daemon.Check({1});
		check(daemon.Trashes(1) && !daemon.Fetches(1),
			"a move that failed is sent again by the next check");
		daemon.folder.MoveFailed(1);
	}
	Daemon daemon(inbox, "INBOX");
	daemon.Check({1});
	check(daemon.Trashes(1) && !daemon.Fetches(1), "and after a restart");
	daemon.folder.MoveDone(1);
	daemon.Check({1});
	check(daemon.Nothing(), "and not when it was done");
}


static void
test_rules()
{
	start_again();
	entry_ref inbox = make_directory("inbox");
	Daemon daemon(inbox, "INBOX");
	daemon.protocol.ruleRemovesFile = true;
	daemon.protocol.ruleAction = B_DELETE_MAIL_ACTION;
	daemon.Store(1, "one");
	daemon.protocol.ruleAction = B_MOVE_MAIL_ACTION;
	daemon.Store(2, "two");
	daemon.Check({1, 2});
	check(daemon.Trashes(1) && !daemon.Fetches(1),
		"a message that a rule deleted is deleted");
	check(!daemon.Trashes(2) && daemon.Fetches(2),
		"one that is gone without that is fetched again");
}


int
main()
{
	test_moved_while_off();
	test_renamed_while_off();
	test_trashed_while_off();
	test_emptied_trash_while_off();
	test_trashed_while_off_keep();
	test_unreadable_file();
	test_same_uids_in_trash();
	test_other_account_file();
	test_account_made_again();
	test_rename_pending();
	test_name_used_again();
	test_replaced_and_renamed();
	test_saved_without_attributes();
	test_restored_while_off();
	test_trashed_and_restored_while_off();
	test_restored_while_waiting();
	test_refused_move();
	test_rules();

	if (sFailures > 0) {
		printf("%d of %d checks failed\n", sFailures, sCases);
		return EXIT_FAILURE;
	}
	printf("all %d checks passed\n", sCases);
	return EXIT_SUCCESS;
}

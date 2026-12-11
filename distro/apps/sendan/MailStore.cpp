/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "MailStore.h"

#include "Sendan.h"

#include <Catalog.h>
#include <Directory.h>
#include <E-mail.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <fs_attr.h>

#include <new>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MailStore"


static const int32 kBatchSize = 200;
// Tracker's attributes of a saved query (src/kits/tracker/Attributes.h).
static const char* kAttrQueryString = "_trk/qrystr";
static const char* kAttrQueryInitialMode = "_trk/qryinitmode";
static const char* kAttrQueryInitialString = "_trk/qryinitstr";
static const uint32 kByFormulaItem = 'Fbyq';
static const uint32 kByNameItem = 'Fbyn';
// Both types: a whole message and one of which only the header is here.
static const char* kMailTypes = "(BEOS:TYPE==\"text/x-*email\")";


static bool
is_mail_type(const char* type)
{
	return strcmp(type, B_MAIL_TYPE) == 0
		|| strcmp(type, "text/x-partial-email") == 0;
}


/*!	A query searches the whole volume, so it also finds the mail of other
	people on this computer. Sendan shows and counts only the person's own:
	the file must open, and belong to the person Sendan runs as.
*/
static bool
is_own_mail(const BNode& node)
{
	struct stat stat;
	return node.InitCheck() == B_OK && node.GetStat(&stat) == B_OK
		&& stat.st_uid == geteuid();
}


// #pragma mark - MailRecord


MailRecord::MailRecord()
	:
	when(0),
	read(B_READ),
	account(-1),
	attachment(false),
	partial(false)
{
}


status_t
MailRecord::Load(const entry_ref& entryRef)
{
	BNode file(&entryRef);
	status_t result = file.InitCheck();
	if (result != B_OK)
		return result;
	if (!is_own_mail(file))
		return B_NOT_ALLOWED;
	ref = entryRef;
	file.GetNodeRef(&node);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo(&file).GetType(type);
	if (!is_mail_type(type))
		return B_BAD_TYPE;
	partial = strcmp(type, B_MAIL_TYPE) != 0;
	address = "";
	to = "";
	file.ReadAttrString(B_MAIL_ATTR_FROM, &address);
	file.ReadAttrString(B_MAIL_ATTR_TO, &to);
	file.ReadAttrString(B_MAIL_ATTR_NAME, &from);
	if (from.Length() == 0)
		from = address;
	file.ReadAttrString(B_MAIL_ATTR_SUBJECT, &subject);
	file.ReadAttrString(B_MAIL_ATTR_THREAD, &thread);
	file.ReadAttrString(B_MAIL_ATTR_STATUS, &status);
	// MAIL:when is a time_t, which is 32 or 64 bits; Haiku Mail reads it
	// as B_TIME_TYPE of sizeof(time_t).
	when = 0;
	file.ReadAttr(B_MAIL_ATTR_WHEN, B_TIME_TYPE, 0, &when, sizeof(when));
	read = B_READ;
	if (file.ReadAttr(B_MAIL_ATTR_READ, B_INT32_TYPE, 0, &read,
			sizeof(read)) != sizeof(read)) {
		// An older message has only MAIL:status.
		read = status == "New" ? B_UNREAD : B_READ;
	}
	account = -1;
	file.ReadAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &account,
		sizeof(account));
	attachment = MailLoader::HasAttachments(ref);
	return B_OK;
}


status_t
MailRecord::AddTo(BMessage* message) const
{
	status_t result = message->AddRef("ref", &ref);
	if (result == B_OK)
		result = message->AddInt32("device", node.device);
	if (result == B_OK)
		result = message->AddInt64("node", node.node);
	if (result == B_OK)
		result = message->AddString("from", from);
	if (result == B_OK)
		result = message->AddString("address", address);
	if (result == B_OK)
		result = message->AddString("to", to);
	if (result == B_OK)
		result = message->AddString("subject", subject);
	if (result == B_OK)
		result = message->AddString("thread", thread);
	if (result == B_OK)
		result = message->AddString("status", status);
	if (result == B_OK)
		result = message->AddInt64("when", when);
	if (result == B_OK)
		result = message->AddInt32("read", read);
	if (result == B_OK)
		result = message->AddInt32("account", account);
	if (result == B_OK)
		result = message->AddBool("attachment", attachment);
	if (result == B_OK)
		result = message->AddBool("partial", partial);
	return result;
}


status_t
MailRecord::ReadFrom(const BMessage* message, int32 index)
{
	status_t result = message->FindRef("ref", index, &ref);
	if (result != B_OK)
		return result;
	node.device = message->GetInt32("device", index, -1);
	node.node = message->GetInt64("node", index, -1);
	from = message->GetString("from", index, "");
	address = message->GetString("address", index, "");
	to = message->GetString("to", index, "");
	subject = message->GetString("subject", index, "");
	thread = message->GetString("thread", index, "");
	status = message->GetString("status", index, "");
	when = message->GetInt64("when", index, 0);
	read = message->GetInt32("read", index, B_READ);
	account = message->GetInt32("account", index, -1);
	attachment = message->GetBool("attachment", index, false);
	partial = message->GetBool("partial", index, false);
	return B_OK;
}


// #pragma mark - MailLoader


MailLoader::MailLoader(BMessenger target)
	:
	fTarget(target),
	fQuery(NULL),
	fThread(-1),
	fGeneration(0),
	fCancel(false)
{
}


MailLoader::~MailLoader()
{
	Stop();
}


void
MailLoader::Stop()
{
	fCancel = true;
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
	// Deleting the query ends its live updates.
	delete fQuery;
	fQuery = NULL;
	fCancel = false;
}


int32
MailLoader::Load(const MailSource& source)
{
	Stop();
	fSource = source;
	fGeneration++;
	if (source.kind == kSourceQuery) {
		fQuery = new(std::nothrow) BQuery;
		if (fQuery != NULL) {
			BVolume volume;
			BVolumeRoster().GetBootVolume(&volume);
			fQuery->SetVolume(&volume);
			BString predicate;
			predicate << "(" << source.predicate << ")&&" << kMailTypes;
			fQuery->SetPredicate(predicate.String());
			fQuery->SetTarget(fTarget);
			if (fQuery->Fetch() != B_OK) {
				delete fQuery;
				fQuery = NULL;
			}
		}
	}
	fThread = spawn_thread(_Run, "Sendan loader", B_LOW_PRIORITY, this);
	if (fThread >= 0)
		resume_thread(fThread);
	return fGeneration;
}


status_t
MailLoader::_Run(void* data)
{
	MailLoader* loader = static_cast<MailLoader*>(data);
	if (loader->fSource.kind == kSourceQuery)
		loader->_RunQuery();
	else
		loader->_RunFolder();
	return B_OK;
}


bool
MailLoader::_Send(BMessage* batch, bool done)
{
	if (fCancel)
		return false;
	batch->AddInt32("generation", fGeneration);
	if (done)
		batch->AddBool("done", true);
	// Not forever: the window may be waiting in Stop() for this thread
	// while its port is full (code review C4, Dec 2026).
	status_t status;
	do {
		status = fTarget.SendMessage(batch, (BHandler*)NULL, 500000);
	} while (status == B_TIMED_OUT && !fCancel);
	batch->MakeEmpty();
	return status == B_OK;
}


void
MailLoader::_RunFolder()
{
	BDirectory folder(&fSource.folder);
	BMessage batch(kMsgLoaded);
	entry_ref ref;
	int32 count = 0;
	while (!fCancel && folder.GetNextRef(&ref) == B_OK) {
		MailRecord record;
		if (record.Load(ref) != B_OK)
			continue;
		record.AddTo(&batch);
		if (++count == kBatchSize) {
			if (!_Send(&batch, false))
				return;
			batch.what = kMsgLoaded;
			count = 0;
		}
	}
	_Send(&batch, true);
}


void
MailLoader::_RunQuery()
{
	BMessage batch(kMsgLoaded);
	if (fQuery == NULL) {
		_Send(&batch, true);
		return;
	}
	entry_ref ref;
	int32 count = 0;
	while (!fCancel && fQuery->GetNextRef(&ref) == B_OK) {
		MailRecord record;
		if (record.Load(ref) != B_OK)
			continue;
		if (fSource.attachmentsOnly && !record.attachment)
			continue;
		record.AddTo(&batch);
		if (++count == kBatchSize) {
			if (!_Send(&batch, false))
				return;
			batch.what = kMsgLoaded;
			count = 0;
		}
	}
	_Send(&batch, true);
}


bool
MailLoader::HasAttachments(const entry_ref& ref)
{
	// MAIL: attributes say nothing about attachments. A message with one
	// is multipart/mixed (RFC 2046); look for that in the header only.
	BFile file(&ref, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return false;
	int32 headerLength = 0;
	if (file.ReadAttr(B_MAIL_ATTR_HEADER, B_INT32_TYPE, 0, &headerLength,
			sizeof(headerLength)) != sizeof(headerLength)
		|| headerLength <= 0 || headerLength > 65536)
		headerLength = 8192;
	char* header = new(std::nothrow) char[headerLength + 1];
	if (header == NULL)
		return false;
	ssize_t length = file.ReadAt(0, header, headerLength);
	bool attached = false;
	if (length > 0) {
		// Only the message's own Content-Type field, with its folded
		// lines; not the subject or another field that says the words, and
		// a NUL byte does not end the search (code review W13, Dec 2026).
		BString type;
		bool inType = false;
		ssize_t start = 0;
		while (start < length) {
			const char* line = header + start;
			const char* newline = (const char*)memchr(line, '\n',
				length - start);
			ssize_t lineLength = newline != NULL ? newline - line
				: length - start;
			start += lineLength + 1;
			if (lineLength > 0 && line[lineLength - 1] == '\r')
				lineLength--;
			if (lineLength == 0)
				break;
			if (line[0] == ' ' || line[0] == '\t') {
				if (inType)
					type.Append(line, lineLength);
				continue;
			}
			if (inType)
				break;
			if (lineLength >= 13
				&& strncasecmp(line, "Content-Type:", 13) == 0) {
				type.SetTo(line + 13, lineLength - 13);
				inType = true;
			}
		}
		type.Trim();
		// multipart/mixed holds attachments (RFC 2046); a message that is
		// one part that is not text is an attachment itself.
		attached = type.IStartsWith("multipart/mixed")
			|| (!type.IsEmpty() && !type.IStartsWith("text/")
				&& !type.IStartsWith("multipart/"));
	}
	delete[] header;
	return attached;
}


// #pragma mark - UnreadCounter


UnreadCounter::UnreadCounter(BMessenger target)
	:
	fQuery(NULL),
	fTarget(target)
{
}


UnreadCounter::~UnreadCounter()
{
	delete fQuery;
}


status_t
UnreadCounter::Start()
{
	delete fQuery;
	fCounts.clear();
	fMessages.clear();
	fFolderOf.clear();
	fQuery = new(std::nothrow) BQuery;
	if (fQuery == NULL)
		return B_NO_MEMORY;
	BVolume volume;
	BVolumeRoster().GetBootVolume(&volume);
	fQuery->SetVolume(&volume);
	BString predicate;
	predicate << "(" B_MAIL_ATTR_READ "==0)&&" << kMailTypes;
	fQuery->SetPredicate(predicate.String());
	fQuery->SetTarget(fTarget);
	status_t status = fQuery->Fetch();
	if (status != B_OK)
		return status;
	// The first count runs on the window's thread: an indexed query that
	// returns only unread messages is quick.
	entry_ref ref;
	while (fQuery->GetNextRef(&ref) == B_OK) {
		node_ref message;
		BNode node(&ref);
		if (!is_own_mail(node) || node.GetNodeRef(&message) != B_OK)
			continue;
		node_ref folder;
		folder.device = ref.device;
		folder.node = ref.directory;
		if (fMessages.insert(message).second) {
			fFolderOf[message] = folder;
			fCounts[folder]++;
		}
	}
	return B_OK;
}


bool
UnreadCounter::Update(const BMessage* message)
{
	int32 opcode;
	if (message->FindInt32("opcode", &opcode) != B_OK)
		return false;
	node_ref node;
	node.device = message->GetInt32("device", -1);
	node.node = message->GetInt64("node", -1);
	if (opcode == B_ENTRY_CREATED) {
		node_ref folder;
		folder.device = node.device;
		folder.node = message->GetInt64("directory", -1);
		// The same check as Start(): another person's new mail is not
		// counted.
		entry_ref ref(node.device, folder.node,
			message->GetString("name", ""));
		if (!is_own_mail(BNode(&ref)))
			return false;
		if (!fMessages.insert(node).second)
			return false;
		fFolderOf[node] = folder;
		fCounts[folder]++;
		return true;
	}
	if (opcode == B_ENTRY_REMOVED) {
		if (fMessages.erase(node) == 0)
			return false;
		std::map<node_ref, node_ref>::iterator found = fFolderOf.find(node);
		if (found != fFolderOf.end()) {
			if (--fCounts[found->second] <= 0)
				fCounts.erase(found->second);
			fFolderOf.erase(found);
		}
		return true;
	}
	return false;
}


int32
UnreadCounter::CountIn(const node_ref& folder) const
{
	std::map<node_ref, int32>::const_iterator found = fCounts.find(folder);
	return found != fCounts.end() ? found->second : 0;
}


int32
UnreadCounter::Total() const
{
	// Unread mail in Junk and Trash is not waiting to be read (code review
	// W3, Dec 2026).
	int32 total = 0;
	for (std::map<node_ref, int32>::const_iterator it = fCounts.begin();
			it != fCounts.end(); it++) {
		if (fLeftOut.find(it->first) == fLeftOut.end())
			total += it->second;
	}
	return total;
}


void
UnreadCounter::SetLeftOut(const std::set<node_ref>& folders)
{
	fLeftOut = folders;
}


bool
UnreadCounter::Moved(const node_ref& message, const node_ref& folder)
{
	std::map<node_ref, node_ref>::iterator found = fFolderOf.find(message);
	if (found == fFolderOf.end() || found->second == folder)
		return false;
	if (--fCounts[found->second] <= 0)
		fCounts.erase(found->second);
	found->second = folder;
	fCounts[folder]++;
	return true;
}


// #pragma mark - queries


status_t
sendan_queries_directory(BPath* path)
{
	// Haiku Mail's place (MailWindow.cpp, kQueriesDirectory).
	status_t status = find_directory(B_USER_DIRECTORY, path);
	if (status == B_OK)
		status = path->Append("mail/queries");
	return status;
}


status_t
sendan_query_predicate(const entry_ref& ref, BString& predicate)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	// Tracker keeps the whole predicate of a saved query here.
	if (node.ReadAttrString(kAttrQueryString, &predicate) == B_OK
		&& predicate.Length() > 0)
		return B_OK;
	// Haiku Mail's queries by formula and by name (_BuildQueryString()).
	int32 mode = kByNameItem;
	node.ReadAttr(kAttrQueryInitialMode, B_INT32_TYPE, 0, &mode, sizeof(mode));
	BString initial;
	if (node.ReadAttrString(kAttrQueryInitialString, &initial) != B_OK
		|| initial.Length() == 0)
		return B_ENTRY_NOT_FOUND;
	predicate = "";
	if ((uint32)mode == kByFormulaItem)
		predicate << initial;
	else
		predicate << "(name==\"*" << initial << "*\")";
	return B_OK;
}


void
sendan_saved_queries(BObjectList<MailSource, true>& sources)
{
	BPath path;
	if (sendan_queries_directory(&path) != B_OK)
		return;
	BDirectory folder(path.Path());
	entry_ref ref;
	while (folder.GetNextRef(&ref) == B_OK) {
		BString predicate;
		if (sendan_query_predicate(ref, predicate) != B_OK)
			continue;
		MailSource* source = new(std::nothrow) MailSource;
		if (source == NULL)
			return;
		source->kind = kSourceQuery;
		source->id << "query:" << ref.name;
		source->label = ref.name;
		source->predicate = predicate;
		source->attachmentsOnly = false;
		if (!sources.AddItem(source))
			delete source;
	}
}

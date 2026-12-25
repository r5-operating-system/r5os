/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The feeds and the articles, which are files.
 */


#include "Store.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Volume.h>
#include <fs_attr.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "FeedParser.h"
#include "Pogger.h"


const char* const kFeedType = "application/x-feed-source";
const char* const kArticleType = "application/x-feed-entry";
static const char* const kOldArticleType = "text/x-feed-entry";

static const char* const kName = "Feed:name";
static const char* const kDescription = "Feed:description";
static const char* const kSource = "Feed:source";
static const char* const kStatus = "Feed:status";
static const char* const kWhen = "Feed:when";
static const char* const kTag = "Feed:etag";
static const char* const kAddress = "META:url";
static const char* const kNew = "New";
static const char* const kRead = "Read";

static const char* const kOriginalPathAttribute = "_trk/original_path";
	// Tracker's, for Restore

static const size_t kKeyLength = 16;
static const off_t kLargestSeen = 1024 * 1024;
static const off_t kLargestArticle = 16 * 1024 * 1024;
static const int kMostNames = 1000;
static const size_t kLongestSummary = 1000;
static const size_t kLongestIndexed = 255;
	// bytes; an index of BFS does not take more


static BString
read_string(const BNode& node, const char* name)
{
	BString text;
	if (node.ReadAttrString(name, &text) != B_OK)
		return "";
	return text;
}


static status_t
write_string(BNode& node, const char* name, const BString& text)
{
	return node.WriteAttrString(name, &text);
}


static time_t
read_time(const BNode& node, const char* name)
{
	attr_info info;
	if (node.GetAttrInfo(name, &info) != B_OK)
		return 0;
	if (info.size == sizeof(int64)) {
		int64 when = 0;
		if (node.ReadAttr(name, info.type, 0, &when, sizeof(when))
				== (ssize_t)sizeof(when)) {
			return (time_t)when;
		}
	} else if (info.size == sizeof(int32)) {
		int32 when = 0;
		if (node.ReadAttr(name, info.type, 0, &when, sizeof(when))
				== (ssize_t)sizeof(when)) {
			return (time_t)when;
		}
	}
	return 0;
}


static status_t
write_time(BNode& node, const char* name, time_t when)
{
	const ssize_t size = node.WriteAttr(name, B_TIME_TYPE, 0, &when,
		sizeof(when));
	return size < 0 ? (status_t)size : B_OK;
}


// At most length bytes, and no half character at the end.
static std::string
shortened(const std::string& text, size_t length)
{
	if (text.size() <= length)
		return text;
	size_t end = length;
	while (end > 0 && ((unsigned char)text[end] & 0xc0) == 0x80)
		end--;
	return text.substr(0, end);
}


// "name", and then "name 2".
static BString
numbered(const BString& name, int number)
{
	BString result(name);
	if (number > 1)
		result << " " << number;
	return result;
}


// Makes a new file, never in the place of another.
static status_t
create_file(const char* folder, const BString& name, const char* type,
	BFile& file, entry_ref* ref)
{
	status_t status = B_FILE_EXISTS;
	for (int number = 1; status == B_FILE_EXISTS && number < kMostNames;
			number++) {
		BPath path(folder, numbered(name, number));
		status = path.InitCheck();
		if (status != B_OK)
			break;
		status = file.SetTo(path.Path(),
			B_READ_WRITE | B_CREATE_FILE | B_FAIL_IF_EXISTS);
		if (status == B_OK)
			status = get_ref_for_path(path.Path(), ref);
	}
	if (status == B_OK)
		status = BNodeInfo(&file).SetType(type);
	return status;
}


static status_t
write_all(BFile& file, const std::string& data)
{
	if (data.empty())
		return B_OK;
	return file.WriteExactly(data.data(), data.size());
}


static status_t
read_all(BFile& file, off_t largest, std::string* data)
{
	off_t size;
	status_t status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > largest)
		return B_FILE_TOO_LARGE;
	data->resize((size_t)size);
	return size == 0 ? B_OK : file.ReadExactly(&(*data)[0], data->size());
}


// #pragma mark - Subscription


Subscription::Subscription()
	:
	when(0),
	isNew(true)
{
}


status_t
Subscription::Load(const entry_ref& entry)
{
	BFile file(&entry, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ref = entry;
	address = read_string(file, kAddress);
	if (address.IsEmpty())
		return B_BAD_DATA;
	name = read_string(file, kName);
	if (name.IsEmpty())
		name = entry.name;
	tag = read_string(file, kTag);
	when = read_time(file, kWhen);
	std::string data;
	status = read_all(file, kLargestSeen, &data);
	if (status != B_OK)
		return status;
	seen.clear();
	for (size_t i = 0; i + kKeyLength <= data.size(); i += kKeyLength + 1)
		seen.insert(data.substr(i, kKeyLength));
	isNew = seen.empty() && when == 0;
	return B_OK;
}


status_t
Subscription::Create()
{
	BString folder;
	status_t status = subscriptions_folder(&folder);
	if (status != B_OK)
		return status;
	BFile file;
	status = create_file(folder,
		file_name_for(name.String()).c_str(), kFeedType, file, &ref);
	if (status == B_OK)
		status = write_string(file, kName, name);
	if (status == B_OK)
		status = write_string(file, kAddress, address);
	if (status != B_OK && file.InitCheck() == B_OK)
		BEntry(&ref).Remove();
	return status;
}


status_t
Subscription::SaveSeen() const
{
	BFile file(&ref, B_READ_WRITE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	std::string data;
	for (std::set<std::string>::const_iterator key = seen.begin();
			key != seen.end(); key++) {
		data += *key + "\n";
	}
	status = write_all(file, data);
	if (status == B_OK)
		status = file.SetSize(data.size());
	if (status == B_OK)
		status = write_string(file, kTag, tag);
	if (status == B_OK)
		status = write_time(file, kWhen, when);
	return status;
}


status_t
Subscription::Change(const char* newName, const char* newAddress)
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = write_string(node, kName, newName);
	if (status == B_OK && address != newAddress) {
		// another feed can have the same tag
		node.RemoveAttr(kTag);
		tag = "";
		status = write_string(node, kAddress, newAddress);
	}
	if (status == B_OK) {
		name = newName;
		address = newAddress;
	}
	return status;
}


status_t
subscriptions_folder(BString* path)
{
	status_t status = settings_folder(path);
	if (status != B_OK)
		return status;
	*path << "/Subscriptions";
	return create_directory(*path, 0755);
}


static bool
name_before(const Subscription& a, const Subscription& b)
{
	return a.name.ICompare(b.name) < 0;
}


status_t
load_subscriptions(std::vector<Subscription>& subscriptions)
{
	subscriptions.clear();
	BString path;
	status_t status = subscriptions_folder(&path);
	if (status != B_OK)
		return status;
	BDirectory folder(path);
	entry_ref ref;
	while (folder.GetNextRef(&ref) == B_OK) {
		Subscription subscription;
		if (subscription.Load(ref) == B_OK)
			subscriptions.push_back(subscription);
	}
	std::sort(subscriptions.begin(), subscriptions.end(), name_before);
	return folder.InitCheck();
}


// #pragma mark - articles


status_t
Article::Load(const entry_ref& entry)
{
	BNode file(&entry);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	char type[B_MIME_TYPE_LENGTH];
	if (!file.IsFile() || BNodeInfo(&file).GetType(type) != B_OK
		|| (strcmp(type, kArticleType) != 0
			&& strcmp(type, kOldArticleType) != 0)) {
		return B_BAD_TYPE;
	}
	node_ref nodeRef;
	status = file.GetNodeRef(&nodeRef);
	if (status != B_OK)
		return status;
	ref = entry;
	node = nodeRef.node;
	title = read_string(file, kName);
	if (title.IsEmpty())
		title = entry.name;
	source = read_string(file, kSource);
	address = read_string(file, kAddress);
	summary = read_string(file, kDescription);
	when = read_time(file, kWhen);
	if (when == 0)
		file.GetModificationTime(&when);
	unread = read_string(file, kStatus) != kRead;
	return B_OK;
}


bool
Article::Matches(const char* words) const
{
	return title.IFindFirst(words) >= 0 || source.IFindFirst(words) >= 0
		|| summary.IFindFirst(words) >= 0;
}


static bool
newer(const Article& a, const Article& b)
{
	if (a.when != b.when)
		return a.when > b.when;
	return a.node > b.node;
}


void
load_articles(const char* path, std::vector<Article>& articles)
{
	articles.clear();
	BDirectory folder(path);
	entry_ref ref;
	while (folder.GetNextRef(&ref) == B_OK) {
		Article article;
		if (article.Load(ref) == B_OK)
			articles.push_back(article);
	}
	std::sort(articles.begin(), articles.end(), newer);
}


status_t
save_article(const char* folder, const char* source,
	const FeedArticle& article)
{
	status_t status = create_directory(folder, 0755);
	if (status != B_OK)
		return status;
	BFile file;
	entry_ref ref;
	const std::string name = file_name_for(article.title);
	status = create_file(folder, name.c_str(), kArticleType, file, &ref);
	if (status == B_FILE_EXISTS) {
		// All numbers are taken. Without another name this article, and
		// every one after it in the feed, would never be saved.
		status = create_file(folder,
			(name + " " + article_key(article.id)).c_str(), kArticleType,
			file, &ref);
	}
	const std::string summary = plain_line(article.summary.empty()
		? article.content : article.summary);
	if (status == B_OK)
		status = write_all(file, article.content);
	if (status == B_OK) {
		status = write_string(file, kName,
			shortened(article.title, kLongestIndexed).c_str());
	}
	if (status == B_OK) {
		status = write_string(file, kDescription,
			shortened(summary, kLongestSummary).c_str());
	}
	if (status == B_OK) {
		status = write_string(file, kSource,
			shortened(source, kLongestIndexed).c_str());
	}
	if (status == B_OK)
		status = write_string(file, kAddress, article.link.c_str());
	if (status == B_OK)
		status = write_string(file, kStatus, kNew);
	if (status == B_OK)
		status = write_time(file, kWhen, article.when);
	if (status != B_OK && file.InitCheck() == B_OK)
		BEntry(&ref).Remove();
	return status;
}


status_t
read_article(const entry_ref& ref, BString* html)
{
	BFile file(&ref, B_READ_ONLY);
	status_t status = file.InitCheck();
	std::string data;
	if (status == B_OK)
		status = read_all(file, kLargestArticle, &data);
	if (status != B_OK)
		return status;
	html->SetTo(data.data(), data.size());
	if (html->IsEmpty())
		*html = read_string(file, kDescription);
	return B_OK;
}


status_t
set_unread(const entry_ref& ref, bool unread)
{
	BNode node(&ref);
	const status_t status = node.InitCheck();
	return status == B_OK
		? write_string(node, kStatus, unread ? kNew : kRead) : status;
}


status_t
set_source(const entry_ref& ref, const char* source)
{
	BNode node(&ref);
	const status_t status = node.InitCheck();
	return status == B_OK ? write_string(node, kSource, source) : status;
}


std::string
article_key(const std::string& id)
{
	// FNV-1a, 64 bits
	uint64_t hash = 14695981039346656037ULL;
	for (size_t i = 0; i < id.size(); i++)
		hash = (hash ^ (unsigned char)id[i]) * 1099511628211ULL;
	char text[kKeyLength + 1];
	snprintf(text, sizeof(text), "%016llx", (unsigned long long)hash);
	return text;
}


status_t
move_to_trash(const entry_ref& ref)
{
	BVolume volume(ref.device);
	BPath trash;
	status_t status = find_directory(B_TRASH_DIRECTORY, &trash, true, &volume);
	if (status != B_OK)
		return status;
	BEntry entry(&ref);
	BNode node(&entry);
	BPath path;
	if (entry.GetPath(&path) == B_OK && node.InitCheck() == B_OK)
		write_string(node, kOriginalPathAttribute, path.Path());
	BDirectory folder(trash.Path());
	status = B_FILE_EXISTS;
	for (int number = 1; status == B_FILE_EXISTS && number < kMostNames;
			number++) {
		status = entry.MoveTo(&folder, numbered(ref.name, number));
	}
	if (status == B_FILE_EXISTS) {
		// All numbers are taken, but no other file has this one.
		node_ref own;
		status = node.GetNodeRef(&own);
		if (status == B_OK) {
			BString name(ref.name);
			name << " " << own.node;
			status = entry.MoveTo(&folder, name);
		}
	}
	if (status != B_OK && node.InitCheck() == B_OK)
		node.RemoveAttr(kOriginalPathAttribute);
	return status;
}


// #pragma mark - file types


struct Column {
	const char*	name;
	const char*	label;
	type_code	type;
	int32		width;
};


static void
register_type(const char* name, const char* label, const char* description,
	const Column* columns, int32 count)
{
	BMimeType type(name);
	if (type.InitCheck() != B_OK || type.IsInstalled())
		return;
	type.Install();
	type.SetShortDescription(label);
	type.SetLongDescription(description);
	type.SetPreferredApp(kSignature);
	BMessage attributes;
	for (int32 i = 0; i < count; i++) {
		attributes.AddString("attr:name", columns[i].name);
		attributes.AddString("attr:public_name", columns[i].label);
		attributes.AddInt32("attr:type", columns[i].type);
		attributes.AddInt32("attr:width", columns[i].width);
		attributes.AddInt32("attr:alignment", B_ALIGN_LEFT);
		attributes.AddBool("attr:viewable", true);
		attributes.AddBool("attr:editable", true);
		attributes.AddBool("attr:extra", false);
	}
	type.SetAttrInfo(&attributes);
}


void
register_types()
{
	static const Column kFeedColumns[] = {
		{ kName, "Name", B_STRING_TYPE, 180 },
		{ kAddress, "Address", B_STRING_TYPE, 240 },
		{ kWhen, "Newest article", B_TIME_TYPE, 150 } };
	static const Column kArticleColumns[] = {
		{ kName, "Title", B_STRING_TYPE, 240 },
		{ kSource, "Feed", B_STRING_TYPE, 140 },
		{ kStatus, "Status", B_STRING_TYPE, 60 },
		{ kWhen, "When", B_TIME_TYPE, 150 },
		{ kDescription, "Summary", B_STRING_TYPE, 240 },
		{ kAddress, "Address", B_STRING_TYPE, 240 } };
	register_type(kFeedType, "Feed", "Feed of Pogger", kFeedColumns,
		B_COUNT_OF(kFeedColumns));
	register_type(kArticleType, "Feed article", "Article from a feed",
		kArticleColumns, B_COUNT_OF(kArticleColumns));
}

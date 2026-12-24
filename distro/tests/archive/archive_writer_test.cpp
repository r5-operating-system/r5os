/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Archive Kit's writer, round trip (#5005). Makes a folder tree, writes
 * it into every format the kit can write through BArchiveWriter, reads each
 * archive back through BArchive and compares names, types, permissions,
 * sizes, dates, link targets and contents. Also checks that the writer
 * refuses ".." and a bare root, keeps no '/' in front of a path, gathers
 * data of unknown size (in memory, and over 32 MB in a file), and that a
 * writer deleted without Finish() leaves no file behind, and that a
 * caller's stream (a BMallocIO on the stack) is left to the caller. With the
 * option "attributes", unzip puts the attributes back. The test sets no
 * locale, like most programs, and checks that the kit leaves it so (#5809).
 *
 *   archive_writer_test WORKDIR
 *
 * Prints one "PASS <format>" or "FAIL <format>: ..." line per format and per
 * check, then "RESULT pass" or "RESULT fail" (exit 0 or 1). Run by
 * scripts/archive-writer-guest.sh; build line there.
 */


#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include <DataIO.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Path.h>
#include <fs_attr.h>
#include <String.h>
#include <SymLink.h>

#include <R5Archive.h>


using namespace BArchiveKit;


struct Item {
	std::string	path;		// in the archive
	std::string	source;		// on disk, or "" for data from memory
	std::string	memory;		// the data when source is ""
	mode_t		mode;
	off_t		size;
	time_t		modified;
	std::string	link;
};


static int sFailures = 0;
static const off_t kBigSize = 40LL * 1024 * 1024;	// over the 32 MB in memory


static void
fail(const char* format, const char* what)
{
	printf("FAIL %s: %s\n", format, what);
	sFailures++;
}


// Deterministic data, so a reader that swaps two blocks is caught.
static status_t
write_big(const char* path, off_t size)
{
	BFile file(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	uint32 state = 0x5245;	// "R5"
	const size_t kChunk = 64 * 1024;
	uint32* buffer = (uint32*)malloc(kChunk);
	if (buffer == NULL)
		return B_NO_MEMORY;
	for (off_t done = 0; done < size; done += kChunk) {
		for (size_t i = 0; i < kChunk / 4; i++) {
			state ^= state << 13;
			state ^= state >> 17;
			state ^= state << 5;
			buffer[i] = state;
		}
		size_t length = size - done < (off_t)kChunk ? size - done : kChunk;
		if (file.Write(buffer, length) != (ssize_t)length) {
			free(buffer);
			return B_DEVICE_FULL;
		}
	}
	free(buffer);
	return B_OK;
}


static status_t
write_text(const BString& path, const char* text, mode_t mode)
{
	BFile file(path.String(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	if (file.Write(text, strlen(text)) != (ssize_t)strlen(text))
		return B_DEVICE_FULL;
	return chmod(path.String(), mode) == 0 ? B_OK : errno;
}


// The tree: files with three kinds of permissions, a symlink, an empty
// folder, a file over 32 MB and non-ASCII names.
static status_t
make_tree(const BString& src)
{
	BString cmd;
	cmd << "rm -rf '" << src << "'";
	system(cmd.String());
	const char* folders[] = { "", "/photos", "/empty",
		"/Fotos \xc3\xa9t\xc3\xa9" };
	for (size_t i = 0; i < sizeof(folders) / sizeof(folders[0]); i++) {
		BString path(src);
		path << folders[i];
		if (mkdir(path.String(), 0755) != 0)
			return errno;
	}
	BString path;
	status_t status;
	if ((status = write_text((path = src) << "/readme.txt",
			"R5 archive writer test\n", 0644)) != B_OK
		|| (status = write_text((path = src) << "/run.sh",
			"#!/bin/sh\necho hello\n", 0755)) != B_OK
		|| (status = write_text((path = src) << "/private.txt",
			"only me\n", 0600)) != B_OK
		|| (status = write_text((path = src) << "/photos/a.txt", "a\n",
			0644)) != B_OK
		|| (status = write_text((path = src)
			<< "/\xc3\x9cn\xc3\xaf" "c\xc3\xb6" "d\xc3\xa9 \xe2\x82\xac.txt",
			"non-ASCII name\n", 0644)) != B_OK
		|| (status = write_text((path = src)
			<< "/Fotos \xc3\xa9t\xc3\xa9/\xe6\x97\xa5\xe6\x9c\xac.txt",
			"Japanese name\n", 0644)) != B_OK
		|| (status = write_big(((path = src) << "/photos/big.bin").String(),
			kBigSize)) != B_OK)
		return status;
	if (symlink("readme.txt", ((path = src) << "/link-to-readme").String())
			!= 0)
		return errno;
	if (chmod(((path = src) << "/empty").String(), 0750) != 0)
		return errno;
	return B_OK;
}


// What the archive should hold, from the disk (lstat, as BArchiveWriter's
// AddEntry() reads it).
static status_t
collect(const BString& disk, const BString& path, std::vector<Item>& items)
{
	struct stat st;
	if (lstat(disk.String(), &st) != 0)
		return errno;
	Item item;
	item.path = path.String();
	item.source = disk.String();
	item.mode = st.st_mode;
	item.size = S_ISREG(st.st_mode) ? st.st_size : 0;
	item.modified = st.st_mtime;
	if (S_ISLNK(st.st_mode)) {
		char target[B_PATH_NAME_LENGTH];
		ssize_t length = readlink(disk.String(), target, sizeof(target) - 1);
		if (length < 0)
			return errno;
		target[length] = '\0';
		item.link = target;
	}
	items.push_back(item);
	if (!S_ISDIR(st.st_mode))
		return B_OK;
	BDirectory directory(disk.String());
	BEntry child;
	while (directory.GetNextEntry(&child) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		child.GetName(name);
		BString childDisk(disk), childPath(path);
		childDisk << "/" << name;
		childPath << "/" << name;
		status_t status = collect(childDisk, childPath, items);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


// Reads "data" to its end and compares it with the item's data.
static bool
same_data(BPositionIO* data, const Item& item, BString& why)
{
	BPositionIO* expected;
	BFile file;
	BMemoryIO memory(item.memory.data(), item.memory.size());
	if (item.source.empty()) {
		expected = &memory;
	} else {
		file.SetTo(item.source.c_str(), B_READ_ONLY);
		if (file.InitCheck() != B_OK) {
			why << "cannot read the source";
			return false;
		}
		expected = &file;
	}
	const size_t kChunk = 64 * 1024;
	char* a = (char*)malloc(kChunk);
	char* b = (char*)malloc(kChunk);
	off_t offset = 0;
	bool same = a != NULL && b != NULL;
	while (same) {
		ssize_t gotA = data->Read(a, kChunk);
		ssize_t gotB = expected->Read(b, kChunk);
		if (gotA < 0 || gotA != gotB || memcmp(a, b, gotA) != 0) {
			why << "contents differ near byte " << offset;
			same = false;
		} else if (gotA == 0) {
			break;
		}
		offset += gotA;
	}
	free(a);
	free(b);
	return same;
}


static void
compare(const char* format, const BString& archivePath,
	const std::vector<Item>& items)
{
	BArchive archive(archivePath.String());
	if (archive.InitCheck() != B_OK) {
		BString why("BArchive cannot open it: ");
		why << strerror(archive.InitCheck());
		fail(format, why.String());
		return;
	}
	if (strcmp(archive.FormatName(), format) != 0) {
		BString why("read back as ");
		why << archive.FormatName();
		fail(format, why.String());
	}

	std::map<std::string, const Item*> expected;
	for (size_t i = 0; i < items.size(); i++)
		expected[items[i].path] = &items[i];

	int32 seen = 0;
	int failuresBefore = sFailures;
	BArchiveEntry entry;
	while (archive.GetNextEntry(&entry) == B_OK) {
		const char* path = entry.Path();
		if (path[0] == '/' || strstr(path, "..") != NULL
			|| strstr(path, "evil") != NULL) {
			BString why("unsafe entry in the archive: ");
			fail(format, (why << path).String());
			continue;
		}
		std::map<std::string, const Item*>::iterator found
			= expected.find(path);
		if (found == expected.end()) {
			// a reader may add the folder of an entry the archive does not
			// list; anything else is extra
			if (entry.IsDirectory())
				continue;
			BString why("extra entry ");
			fail(format, (why << path).String());
			continue;
		}
		const Item& item = *found->second;
		expected.erase(found);
		seen++;
		BString why(path);
		why << ": ";
		if ((S_ISDIR(item.mode) && !entry.IsDirectory())
			|| (S_ISREG(item.mode) && !entry.IsFile())
			|| (S_ISLNK(item.mode) && !entry.IsSymLink())) {
			fail(format, (why << "wrong type").String());
			continue;
		}
		if ((entry.Permissions() & 07777) != (item.mode & 07777)) {
			char text[64];
			snprintf(text, sizeof(text), "mode %04o, want %04o",
				(unsigned)(entry.Permissions() & 07777),
				(unsigned)(item.mode & 07777));
			fail(format, (why << text).String());
		}
		time_t delta = entry.ModificationTime() - item.modified;
		if (delta < -2 || delta > 2) {
			// zip keeps DOS time, in steps of two seconds
			fail(format, (why << "date off by " << (int64)delta
				<< " s").String());
		}
		if (S_ISLNK(item.mode)) {
			char target[B_PATH_NAME_LENGTH];
			if (entry.ReadLink(target, sizeof(target)) != B_OK
				|| item.link != target)
				fail(format, (why << "link target").String());
			continue;
		}
		if (!S_ISREG(item.mode))
			continue;
		if (entry.Size() != item.size) {
			fail(format, (why << "size " << entry.Size() << ", want "
				<< item.size).String());
			continue;
		}
		BPositionIO* data;
		status_t status = entry.GetData(&data);
		if (status != B_OK) {
			fail(format, (why << "GetData: " << strerror(status)).String());
			continue;
		}
		BString difference;
		if (!same_data(data, item, difference))
			fail(format, (why << difference).String());
		delete data;
	}
	for (std::map<std::string, const Item*>::iterator i = expected.begin();
			i != expected.end(); i++) {
		BString why("missing ");
		fail(format, (why << i->first.c_str()).String());
	}
	if (sFailures == failuresBefore)
		printf("PASS %s (%d entries)\n", format, (int)seen);
}


// The paths the writer must refuse; it must keep working after each.
static void
check_refusals(const char* format, BArchiveWriter& writer,
	const BString& src)
{
	struct {
		const char*	path;
		int			kind;	// 0 AddData, 1 AddDirectory, 2 AddEntry
	} refused[] = {
		{ "../evil.txt", 0 },
		{ "a/../../evil.txt", 0 },
		{ "a/..", 0 },
		{ "..", 1 },
		{ "../evil-folder", 1 },
		{ "../evil-entry.txt", 2 },
		{ "/", 0 },
		{ "", 0 },
	};
	BString readme(src);
	readme << "/readme.txt";
	BEntry readmeEntry(readme.String());
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		BMemoryIO data("evil", 4);
		status_t status;
		switch (refused[i].kind) {
			case 0:
				status = writer.AddData(&data, refused[i].path, 4);
				break;
			case 1:
				status = writer.AddDirectory(refused[i].path);
				break;
			default:
				status = writer.AddEntry(readmeEntry, refused[i].path);
				break;
		}
		if (status == B_OK) {
			BString why("accepted the path \"");
			fail(format, (why << refused[i].path << "\"").String());
		}
	}
}


static void
test_format(const archive_format_info& info, const BString& work,
	const std::vector<Item>& tree)
{
	const char* format = info.name;
	BString src(work);
	src << "/src";
	BString extension(info.extensions);
	if (extension.FindFirst(' ') >= 0)
		extension.Truncate(extension.FindFirst(' '));
	BString archivePath(work);
	archivePath << "/out/t." << extension;
	unlink(archivePath.String());

	std::vector<Item> items(tree);
	BArchiveWriter writer(archivePath.String(), format);
	if (writer.InitCheck() != B_OK) {
		BString why("BArchiveWriter: ");
		fail(format, (why << strerror(writer.InitCheck())).String());
		return;
	}

	// The tree, one AddEntry() per item at the top (it walks folders).
	BDirectory directory(src.String());
	BEntry child;
	while (directory.GetNextEntry(&child) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		child.GetName(name);
		status_t status = writer.AddEntry(child);
		if (status != B_OK) {
			BString why("AddEntry ");
			fail(format, (why << name << ": " << strerror(status)).String());
		}
	}

	check_refusals(format, writer, src);

	// Data of unknown size: gathered in memory, and over 32 MB in a file.
	time_t now = time(NULL);
	{
		Item small;
		small.path = "stream/small.txt";
		small.memory = "streamed, size not known\n";
		small.mode = S_IFREG | 0640;
		small.size = small.memory.size();
		small.modified = now;
		BMemoryIO data(small.memory.data(), small.memory.size());
		status_t status = writer.AddData(&data, small.path.c_str(), -1,
			now, 0640);
		if (status != B_OK)
			fail(format, "AddData of unknown size (small)");
		else
			items.push_back(small);

		Item big;
		big.path = "stream/big.bin";
		big.source = BString(src).Append("/photos/big.bin").String();
		big.mode = S_IFREG | 0600;
		big.size = kBigSize;
		big.modified = now;
		BFile file(big.source.c_str(), B_READ_ONLY);
		// a BFile read as a BDataIO: the kit does not see its size
		status = writer.AddData(static_cast<BDataIO*>(&file),
			big.path.c_str(), -1, now, 0600);
		if (status != B_OK)
			fail(format, "AddData of unknown size over 32 MB");
		else
			items.push_back(big);
	}

	// A '/' in front is dropped: the archive never holds a root path.
	{
		Item rooted;
		rooted.path = "rooted/root.txt";
		rooted.memory = "had a slash in front\n";
		rooted.mode = S_IFREG | 0644;
		rooted.size = rooted.memory.size();
		rooted.modified = now;
		BMemoryIO data(rooted.memory.data(), rooted.memory.size());
		if (writer.AddData(&data, "/rooted/root.txt", rooted.size, now, 0644)
				== B_OK)
			items.push_back(rooted);
		else
			fail(format, "AddData(\"/rooted/root.txt\") refused");
	}

	status_t status = writer.Finish();
	if (status != B_OK) {
		BString why("Finish: ");
		fail(format, (why << strerror(status)).String());
		return;
	}
	compare(format, archivePath, items);
}


// A writer deleted before Finish() removes the file it made (ZipOMatic's
// Stop relies on it).
static void
test_unfinished(const archive_format_info& info, const BString& work)
{
	BString path(work);
	path << "/out/unfinished-" << info.name;
	unlink(path.String());
	{
		BArchiveWriter writer(path.String(), info.name);
		if (writer.InitCheck() != B_OK)
			return;
		BMemoryIO data("x", 1);
		writer.AddData(&data, "x.txt", 1);
	}
	struct stat st;
	if (lstat(path.String(), &st) == 0)
		fail(info.name, "an unfinished archive stays on disk");
	else
		printf("PASS %s unfinished archive removed\n", info.name);
}


// The caller keeps a stream it passes in: a BMallocIO on the stack must
// survive the writer and hold the archive afterwards.
static void
test_caller_stream(const archive_format_info& info)
{
	BMallocIO archive;
	{
		BArchiveWriter writer(&archive, info.name);
		if (writer.InitCheck() != B_OK) {
			BString why("BArchiveWriter(BPositionIO*): ");
			fail(info.name, (why << strerror(writer.InitCheck())).String());
			return;
		}
		BMemoryIO data("caller keeps the stream", 23);
		if (writer.AddData(&data, "x.txt", 23) != B_OK
			|| writer.Finish() != B_OK) {
			fail(info.name, "writing to a caller's BMallocIO");
			return;
		}
	}
	// Still ours: written to, and usable after the writer is gone.
	if (archive.BufferLength() == 0
		|| archive.Seek(0, SEEK_END) != (off_t)archive.BufferLength()) {
		fail(info.name, "the caller's BMallocIO after the writer");
		return;
	}
	printf("PASS %s writer leaves the caller's stream\n", info.name);
}


// Names in a small archive: an "e" with a separate accent, a sign outside
// the first 65536 of Unicode, and a link whose target has an accent. 7z
// stores the first as it is, but libarchive reads it back composed.
static void
test_names(const archive_format_info& info, const BString& work)
{
	const char* kSeparate = "e\xcc\x81.txt";
	const char* kComposed = "\xc3\xa9.txt";
	const char* kSmile = "\xf0\x9f\x98\x80.txt";
	const char* kLink = "link \xc3\xa9";
	BString path(work);
	path << "/out/names-" << info.name;
	BString linkPath(work);
	linkPath << "/out/link";
	unlink(linkPath.String());
	symlink(kSmile, linkPath.String());

	BString locale(setlocale(LC_ALL, NULL));
	{
		BArchiveWriter writer(path.String(), info.name);
		BMemoryIO first("1", 1);
		BMemoryIO second("2", 1);
		if (writer.AddData(&first, kSeparate, 1) != B_OK
			|| writer.AddData(&second, kSmile, 1) != B_OK
			|| writer.AddEntry(BEntry(linkPath.String()), kLink) != B_OK
			|| writer.Finish() != B_OK) {
			fail(info.name, "writing the special names");
			return;
		}
	}

	bool is7z = strcmp(info.name, "7z") == 0;
	int found = 0;
	BArchive archive(path.String());
	BArchiveEntry entry;
	while (archive.GetNextEntry(&entry) == B_OK) {
		char target[B_PATH_NAME_LENGTH];
		if (strcmp(entry.Path(), is7z ? kComposed : kSeparate) == 0
			|| strcmp(entry.Path(), kSmile) == 0) {
			found++;
		} else if (strcmp(entry.Path(), kLink) == 0
			&& entry.ReadLink(target, sizeof(target)) == B_OK
			&& strcmp(target, kSmile) == 0) {
			found++;
		} else {
			BString why("wrong name or link: ");
			fail(info.name, (why << entry.Path()).String());
		}
	}
	if (locale != setlocale(LC_ALL, NULL))
		fail(info.name, "the locale of the program changed");
	if (found != 3)
		fail(info.name, "the special names are not all there");
	else
		printf("PASS %s special names\n", info.name);
}


// The option "attributes": a small attribute, one that only fits
// compressed and one on a folder come back with unzip; one of random bytes
// that does not fit is left out and counted.
static void
test_attributes(const archive_format_info& info, const BString& work)
{
	BMessage options;
	options.AddBool(B_ARCHIVE_ATTRIBUTES_OPTION, true);
	BString path(work);
	path << "/out/attributes." << info.name;
	BArchiveWriter writer(path.String(), info.name, &options);
	if ((info.options & B_ARCHIVE_OPTION_ATTRIBUTES) == 0) {
		if (writer.InitCheck() != B_NOT_SUPPORTED)
			fail(info.name, "attributes were not refused");
		return;
	}

	BString folder(work);
	folder << "/out/attrs";
	BString file(folder);
	file << "/a:b?.txt";
	create_directory(folder.String(), 0755);
	std::string large(200000, 'x');
	std::string random;
	for (int32 i = 0; i < 250000; i++)
		random += (char)rand();
	{
		BFile data(file.String(), B_CREATE_FILE | B_READ_WRITE);
		data.Write("data", 4);
		data.WriteAttr("META:name", B_STRING_TYPE, 0, "Anna", 5);
		data.WriteAttr("large", B_RAW_TYPE, 0, large.data(), large.size());
		data.WriteAttr("random", B_RAW_TYPE, 0, random.data(), random.size());
		BNode node(folder.String());
		node.WriteAttr("folder", B_STRING_TYPE, 0, "yes", 4);
	}
	status_t status = writer.AddFolder(BEntry(folder.String()), "attrs");
	if (status == B_OK)
		status = writer.AddEntry(BEntry(file.String()), "attrs/a:b?.txt");
	if (status == B_OK)
		status = writer.Finish();
	if (status != B_OK) {
		fail(info.name, "writing with attributes");
		return;
	}
	if (writer.CountAttributesLeftOut() != 1)
		fail(info.name, "one attribute should be left out");

	BString command;
	command << "cd '" << work << "/out' && rm -rf attrs && unzip -q '"
		<< path << "'";
	if (system(command.String()) != 0) {
		fail(info.name, "unzip");
		return;
	}
	BNode node(file.String());
	BNode folderNode(folder.String());
	BString name;
	BString onFolder;
	attr_info largeInfo;
	std::string back(large.size(), 0);
	bool same = node.ReadAttrString("META:name", &name) == B_OK
		&& name == "Anna"
		&& node.GetAttrInfo("large", &largeInfo) == B_OK
		&& largeInfo.type == B_RAW_TYPE
		&& node.ReadAttr("large", B_RAW_TYPE, 0, &back[0], back.size())
			== (ssize_t)large.size()
		&& back == large;
	if (!same)
		fail(info.name, "the attributes of a file after unzip");
	else
		printf("PASS %s attributes of a file\n", info.name);
	if (folderNode.ReadAttrString("folder", &onFolder) != B_OK
		|| onFolder != "yes") {
		fail(info.name, "the attribute of a folder after unzip");
	} else
		printf("PASS %s attributes of a folder\n", info.name);
}


int
main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s WORKDIR\n", argv[0]);
		return 2;
	}
	BString work(argv[1]);
	BString src(work), out(work);
	src << "/src";
	out << "/out";
	mkdir(work.String(), 0755);
	BString cmd;
	cmd << "rm -rf '" << out << "'";
	system(cmd.String());
	mkdir(out.String(), 0755);

	status_t status = make_tree(src);
	if (status != B_OK) {
		printf("FAIL setup: %s\n", strerror(status));
		printf("RESULT fail\n");
		return 1;
	}
	std::vector<Item> tree;
	BDirectory directory(src.String());
	BEntry child;
	while (directory.GetNextEntry(&child) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		child.GetName(name);
		BString disk(src);
		disk << "/" << name;
		status = collect(disk, name, tree);
		if (status != B_OK) {
			printf("FAIL setup: %s\n", strerror(status));
			printf("RESULT fail\n");
			return 1;
		}
	}

	BArchiveRoster* roster = BArchiveRoster::Default();
	int32 writable = 0;
	for (int32 i = 0; roster != NULL && i < roster->CountFormats(); i++) {
		archive_format_info info;
		if (roster->GetFormatInfo(i, &info) != B_OK
			|| (info.abilities & B_ARCHIVE_CAN_WRITE) == 0)
			continue;
		writable++;
		printf("format %s (%s)\n", info.name, info.label);
		test_format(info, work, tree);
		test_unfinished(info, work);
		test_caller_stream(info);
		test_names(info, work);
		test_attributes(info, work);
	}
	if (writable == 0) {
		printf("FAIL setup: no format can be written\n");
		sFailures++;
	}
	printf("RESULT %s\n", sFailures == 0 ? "pass" : "fail");
	return sFailures == 0 ? 0 : 1;
}

/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "LogUpload.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <DataIO.h>
#include <Entry.h>
#include <OS.h>
#include <StringList.h>

#include <R5Admin.h>
#include <R5Archive.h>

#include "Channel.h"


using BArchiveKit::BArchiveWriter;


static const char* const kLogKeyFile = "/boot/system/settings/r5-update/log-key";
static const off_t kMaxLogFileSize = 16 * 1024 * 1024;
static const off_t kMaxArchiveSize = 48 * 1024 * 1024;

static const char kLogFiles[] =
#include "log-files.inc"
	;

static const char* const kCommands[][2] = {
	{ "/bin/listdev", "listdev.txt" },
	{ "/bin/ifconfig", "ifconfig.txt" },
	{ "/bin/uname -a", "uname.txt" },
	{ "/bin/sysinfo", "sysinfo.txt" },
};


// #pragma mark - log key


status_t
load_log_key(LogKey& key, bool create)
{
	int fd = open(kLogKeyFile, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd >= 0) {
		struct stat st;
		ssize_t bytesRead = -1;
		if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0
			&& (st.st_mode & 077) == 0
			&& st.st_size == R5_ED25519_SECRET_KEY_SIZE) {
			bytesRead = read(fd, key.secretKey, sizeof(key.secretKey));
		}
		close(fd);
		if (bytesRead != (ssize_t)sizeof(key.secretKey)) {
			wipe_log_key(key);
			return B_NOT_ALLOWED;
		}
		// The secret key is the seed followed by the public key.
		memcpy(key.publicKey, key.secretKey + 32, sizeof(key.publicKey));
		return B_OK;
	}
	if (errno != ENOENT || !create)
		return errno == ENOENT ? B_ENTRY_NOT_FOUND : B_NOT_ALLOWED;

	mkdir("/boot/system/settings/r5-update", 0755);
	status_t status = r5_security_ed25519_key_pair(key.secretKey,
		key.publicKey);
	if (status == B_OK) {
		status = r5_admin_replace_file(kLogKeyFile, key.secretKey,
			sizeof(key.secretKey), 0600, 0, 0);
	}
	if (status != B_OK)
		wipe_log_key(key);
	return status;
}


void
wipe_log_key(LogKey& key)
{
	BSecurityKit::BSecureBuffer::WipeMemory(key.secretKey,
		sizeof(key.secretKey));
}


// #pragma mark - collecting


static status_t
add_file(BArchiveWriter& writer, const char* source, const char* name)
{
	BString path("/boot/");
	path << source;

	struct stat st;
	if (lstat(path.String(), &st) != 0 || !S_ISREG(st.st_mode))
		return B_ENTRY_NOT_FOUND;
	if (st.st_size > kMaxLogFileSize)
		return B_FILE_TOO_LARGE;

	BEntry entry(path.String());
	return writer.AddEntry(entry, name);
}


static status_t
add_command(BArchiveWriter& writer, const char* command, const char* name)
{
	BMallocIO output;
	BString line(command);
	line << " 2>&1";
	FILE* pipe = popen(line.String(), "r");
	if (pipe == NULL) {
		BString failed;
		failed.SetToFormat("%s: %s\n", command, strerror(errno));
		output.Write(failed.String(), failed.Length());
	} else {
		char buffer[4096];
		size_t bytesRead;
		while ((bytesRead = fread(buffer, 1, sizeof(buffer), pipe)) > 0) {
			if (output.Position() + (off_t)bytesRead > kMaxLogFileSize)
				break;
			output.Write(buffer, bytesRead);
		}
		pclose(pipe);
	}
	output.Seek(0, SEEK_SET);
	return writer.AddData(&output, name, output.BufferLength(), time(NULL));
}


static const int32 kFileTries = 3;
static const bigtime_t kFileRetryDelay = 1000000;


/*!	Adds one file of the list, tried again when it is there but cannot be
	added. Returns B_ENTRY_NOT_FOUND when it is not there (most lines are
	places an older disk may use), else the last error.
*/
static status_t
add_listed_file(BArchiveWriter& writer, const char* source, const char* name)
{
	status_t status = B_ERROR;
	for (int32 i = 0; i < kFileTries; i++) {
		if (i > 0)
			snooze(kFileRetryDelay);
		status = add_file(writer, source, name);
		if (status == B_OK || status == B_ENTRY_NOT_FOUND
			|| status == B_FILE_TOO_LARGE) {
			break;
		}
	}
	return status;
}


static status_t
collect_logs(BMallocIO& archive, const BString& info)
{
	BArchiveWriter writer(&archive, "zip");
	status_t status = writer.InitCheck();
	if (status != B_OK)
		return status;

	// A file that is there and was not added is named in r5-update.txt,
	// which is added last for that (QEMU, 11 Dec 2026: the syslog of a
	// fall-back start was left out without a word).
	BString missing;

	BStringList names;
	BString list(kLogFiles);
	BStringList lines;
	list.Split("\n", true, lines);
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		BString line = lines.StringAt(i);
		if (line.IsEmpty() || line.ByteAt(0) == '#')
			continue;
		int32 tab = line.FindFirst('\t');
		if (tab <= 0)
			continue;
		BString source;
		line.CopyInto(source, 0, tab);
		BString name(line.String() + tab + 1);
		if (name.IsEmpty() || name.FindFirst('/') >= 0
			|| source.FindFirst("..") >= 0 || names.HasString(name)) {
			continue;
		}
		status_t added = add_listed_file(writer, source.String(),
			name.String());
		if (added == B_OK)
			names.Add(name);
		else if (added != B_ENTRY_NOT_FOUND) {
			missing << "not collected: " << name << " (/boot/" << source
				<< "): " << strerror(added) << "\n";
		}
	}
	if (!names.HasString("syslog"))
		missing << "not collected: syslog: no syslog was found\n";

	for (size_t i = 0; i < sizeof(kCommands) / sizeof(kCommands[0]); i++)
		add_command(writer, kCommands[i][0], kCommands[i][1]);

	BString text(info);
	text << missing;
	BMallocIO infoData;
	infoData.Write(text.String(), text.Length());
	infoData.Seek(0, SEEK_SET);
	status = writer.AddData(&infoData, "r5-update.txt", text.Length(),
		time(NULL));
	if (status != B_OK)
		return status;

	return writer.Finish();
}


// #pragma mark - sending


status_t
upload_logs(ChannelClient& client, const LogKey& key, const BString& info,
	BString& error)
{
	BMallocIO archive;
	status_t status = collect_logs(archive, info);
	if (status != B_OK) {
		error.SetToFormat("Cannot collect the logs: %s", strerror(status));
		return status;
	}
	if ((off_t)archive.BufferLength() > kMaxArchiveSize) {
		error = "The logs are larger than the server takes.";
		return B_FILE_TOO_LARGE;
	}

	uint8 signature[R5_ED25519_SIGNATURE_SIZE];
	status = r5_security_ed25519_sign(key.secretKey, archive.Buffer(),
		archive.BufferLength(), signature);
	if (status != B_OK) {
		error.SetToFormat("Cannot sign the logs: %s", strerror(status));
		return status;
	}

	BString keyHex = hex_string(key.publicKey, sizeof(key.publicKey));
	BString signatureHex = hex_string(signature, sizeof(signature));
	const char* headers[] = {
		"Content-Type", "application/zip",
		"X-R5-Key", keyHex.String(),
		"X-R5-Signature", signatureHex.String(),
	};
	return client.Post("/logs", archive.Buffer(), archive.BufferLength(),
		headers, 3, error);
}

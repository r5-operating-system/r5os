/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5PrinterStatus.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <new>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <StringList.h>
#include <Url.h>

#include <pr_server.h>
#include <R5PrintServer.h>

#include "IppContent.h"
#include "IppURLConnection.h"
#include "R5PrintNotify.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"


static const bigtime_t kPollInterval = 30000000;
static const bigtime_t kWatchTime = 60000000;
static const bigtime_t kConnectTimeout = 3000000;
static const char* kInkToldAttr = "r5:ink-told";

// Only plain values: a collection (media-col-database) would come out of
// IppContent as loose member names.
static const char* kRequested[] = {
	"printer-state",
	"printer-state-reasons",
	"printer-state-message",
	"printer-is-accepting-jobs",
	"printer-make-and-model",
	"printer-info",
	"printer-location",
	"printer-icons",
	"marker-names",
	"marker-colors",
	"marker-levels",
	"marker-low-levels",
	"marker-types",
	"document-format-supported",
	"media-supported",
	"media-default",
	"sides-supported",
	"sides-default",
	"print-color-mode-supported",
	"print-color-mode-default",
	"printer-resolution-supported",
	"pwg-raster-document-resolution-supported",
	"pwg-raster-document-type-supported",
	"pwg-raster-document-sheet-back",
	"urf-supported",
	"copies-supported"
};


/*!	A quick check that something listens on host:port, so an unplugged
	printer costs seconds, not a long TCP time-out.
*/
static bool
reachable(const BString& host, int port)
{
	char portText[16];
	snprintf(portText, sizeof(portText), "%d", port);

	struct addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_socktype = SOCK_STREAM;
	struct addrinfo* list = NULL;
	if (getaddrinfo(host.String(), portText, &hints, &list) != 0)
		return false;

	bool ok = false;
	for (struct addrinfo* info = list; info != NULL && !ok;
			info = info->ai_next) {
		int fd = socket(info->ai_family, SOCK_STREAM, 0);
		if (fd < 0)
			continue;
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
		int result = connect(fd, info->ai_addr, info->ai_addrlen);
		if (result == 0)
			ok = true;
		else if (errno == EINPROGRESS) {
			struct pollfd entry = { fd, POLLOUT, 0 };
			if (poll(&entry, 1, (int)(kConnectTimeout / 1000)) == 1) {
				int error = 0;
				socklen_t length = sizeof(error);
				getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length);
				ok = error == 0;
			}
		}
		close(fd);
	}
	freeaddrinfo(list);
	return ok;
}


/*!	"media-empty-error" and "media-empty" are the same reason. */
static BString
plain_reason(const char* reason)
{
	BString plain(reason);
	const char* suffixes[] = { "-error", "-warning", "-report" };
	for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
		if (plain.EndsWith(suffixes[i])) {
			plain.Truncate(plain.Length() - strlen(suffixes[i]));
			break;
		}
	}
	return plain;
}


static bool
has_reason(const BString& reasons, const char* reason)
{
	BStringList list;
	reasons.Split(",", true, list);
	return list.HasString(reason);
}


static BString
first_job(const BString& folder)
{
	BDirectory dir(folder.String());
	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		BString description;
		if (node.ReadAttrString(PSRV_SPOOL_ATTR_DESCRIPTION, &description)
				== B_OK && description.Length() > 0) {
			return description;
		}
	}
	return BString();
}


R5PrinterStatus::R5PrinterStatus()
	:
	fThread(-1),
	fWake(-1),
	fQuit(false),
	fWatchUntil(0)
{
}


R5PrinterStatus::~R5PrinterStatus()
{
	Stop();
}


status_t
R5PrinterStatus::Start()
{
	fWake = create_sem(0, "printer status wake");
	if (fWake < 0)
		return fWake;
	fThread = spawn_thread(&_Thread, "printer status", B_LOW_PRIORITY, this);
	if (fThread < 0)
		return fThread;
	return resume_thread(fThread);
}


void
R5PrinterStatus::Stop()
{
	if (fThread < 0)
		return;
	fQuit = true;
	release_sem(fWake);
	status_t result;
	wait_for_thread(fThread, &result);
	fThread = -1;
	delete_sem(fWake);
	fWake = -1;
}


void
R5PrinterStatus::Watch()
{
	bool start = system_time() >= fWatchUntil;
	fWatchUntil = system_time() + kWatchTime;
	if (start) {
		// A fresh look: the page wants the status now.
		fLastPoll.MakeEmpty();
		release_sem(fWake);
	}
}


/*static*/ status_t
R5PrinterStatus::_Thread(void* data)
{
	((R5PrinterStatus*)data)->_Loop();
	return B_OK;
}


void
R5PrinterStatus::_Loop()
{
	while (!fQuit) {
		acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT, 5000000);
		if (fQuit)
			break;

		BPath path;
		if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
			continue;

		bigtime_t now = system_time();
		bool watching = now < fWatchUntil;

		BDirectory printers(path.Path());
		BEntry entry;
		while (!fQuit && printers.GetNextEntry(&entry) == B_OK) {
			BNode node(&entry);
			BString transport, url;
			if (node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT, &transport)
					!= B_OK
				|| transport != "IPP"
				|| node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT_ADDR, &url)
					!= B_OK) {
				continue;
			}

			BPath folder;
			entry.GetPath(&folder);
			char name[B_FILE_NAME_LENGTH];
			entry.GetName(name);

			bool hasJobs = BDirectory(&entry).CountEntries() > 0;
			if (!watching && !hasJobs)
				continue;

			bigtime_t last = 0;
			fLastPoll.FindInt64(name, &last);
			if (last != 0 && now - last < kPollInterval)
				continue;

			_Poll(name, folder.Path(), url);
			fLastPoll.RemoveName(name);
			fLastPoll.AddInt64(name, system_time());
		}
	}
}


/*static*/ status_t
R5PrinterStatus::ReadAttributes(const char* url, BMessage& ipp)
{
	BUrl address(url, true);
	if (!address.IsValid() || !address.HasHost())
		return B_BAD_VALUE;
	int port = address.HasPort() ? address.Port() : 631;
	if (!reachable(address.Host(), port))
		return B_TIMED_OUT;

	IppContent* request = new IppContent;
	request->setOperationId(IPP_GET_PRINTER_ATTRIBUTES);
	request->setDelimiter(IPP_OPERATION_ATTRIBUTES_TAG);
	request->setCharset("attributes-charset", "utf-8");
	request->setNaturalLanguage("attributes-natural-language", "en-us");
	request->setURI("printer-uri", url);
	for (size_t i = 0; i < sizeof(kRequested) / sizeof(kRequested[0]); i++) {
		// The first value carries the name; the others continue it.
		request->setKeyword(i == 0 ? "requested-attributes" : "",
			kRequested[i]);
	}
	request->setDelimiter(IPP_END_OF_ATTRIBUTES_TAG);

	IppURLConnection connection(address);
	connection.setIppRequest(request);
	connection.setRequestProperty("Connection", "close");
	if (connection.getResponseCode() != HTTP_OK)
		return B_ERROR;
	const IppContent* response = connection.getIppResponse();
	if (response == NULL || !response->good())
		return B_ERROR;

	response->toMessage(&ipp);
	return B_OK;
}


void
R5PrinterStatus::_Poll(const BString& name, const BString& folder,
	const BString& url)
{
	BMessage ipp;
	bool reachable = ReadAttributes(url.String(), ipp) == B_OK;

	BNode node(folder.String());
	if (node.InitCheck() != B_OK)
		return;

	BString oldReasons;
	node.ReadAttrString(R5_PSRV_PRINTER_ATTR_REASONS, &oldReasons);

	BString state;
	BStringList reasons;
	if (reachable) {
		switch (ipp.GetInt32("printer-state", 3)) {
			case 4:
				state = "printing";
				break;
			case 5:
				state = "stopped";
				break;
			default:
				state = "ready";
				break;
		}
		const char* reason;
		for (int32 i = 0; ipp.FindString("printer-state-reasons", i, &reason)
				== B_OK; i++) {
			BString plain = plain_reason(reason);
			if (plain != "none" && !reasons.HasString(plain))
				reasons.Add(plain);
		}

		ssize_t size = ipp.FlattenedSize();
		char* buffer = new(std::nothrow) char[size];
		if (buffer != NULL && ipp.Flatten(buffer, size) == B_OK) {
			node.WriteAttr(R5_PSRV_PRINTER_ATTR_IPP, B_MESSAGE_TYPE, 0,
				buffer, size);
		}
		delete[] buffer;
	} else {
		state = "offline";
		reasons.Add("offline");
	}

	BString newReasons = reasons.Join(",");
	node.WriteAttrString(R5_PSRV_PRINTER_ATTR_STATE, &state);
	node.WriteAttrString(R5_PSRV_PRINTER_ATTR_REASONS, &newReasons);
	bigtime_t checked = real_time_clock_usecs();
	node.WriteAttr(R5_PSRV_PRINTER_ATTR_CHECKED, B_INT64_TYPE, 0, &checked,
		sizeof(checked));

	_Notify(name, folder, ipp, reachable, oldReasons, newReasons);
}


void
R5PrinterStatus::_Notify(const BString& name, const BString& folder,
	const BMessage& ipp, bool reachable, const BString& oldReasons,
	const BString& newReasons)
{
	BString job = first_job(folder);
	BString id;

	bool paperNow = has_reason(newReasons, "media-empty")
		|| has_reason(newReasons, "media-needed");
	bool paperBefore = has_reason(oldReasons, "media-empty")
		|| has_reason(oldReasons, "media-needed");
	if (paperNow && !paperBefore) {
		BString text(job.Length() > 0
			? B_TRANSLATE("%printer% needs paper. %job% waits.")
			: B_TRANSLATE("%printer% needs paper."));
		text.ReplaceAll("%printer%", name);
		text.ReplaceAll("%job%", job);
		id.SetToFormat("printer paper %s", name.String());
		r5_print_notify(B_IMPORTANT_NOTIFICATION, B_TRANSLATE("Out of paper"),
			text, id, name);
	}

	if (has_reason(newReasons, "media-jam")
		&& !has_reason(oldReasons, "media-jam")) {
		BString text(B_TRANSLATE(
			"%printer% has a paper jam. Clear it to go on."));
		text.ReplaceAll("%printer%", name);
		id.SetToFormat("printer jam %s", name.String());
		r5_print_notify(B_IMPORTANT_NOTIFICATION, B_TRANSLATE("Paper jam"),
			text, id, name);
	}

	// Offline only matters while a job waits for the printer.
	if (!reachable && job.Length() > 0
		&& !has_reason(oldReasons, "offline")) {
		BString text(B_TRANSLATE(
			"%printer% does not answer. %job% waits until it is back."));
		text.ReplaceAll("%printer%", name);
		text.ReplaceAll("%job%", job);
		id.SetToFormat("printer offline %s", name.String());
		r5_print_notify(B_IMPORTANT_NOTIFICATION,
			B_TRANSLATE("Printer offline"), text, id, name);
	}

	if (!reachable)
		return;

	// Ink or toner: once per colour, until the level is above the low mark
	// again (a new cartridge). The printer says what "low" is.
	BNode node(folder.String());
	BString told;
	node.ReadAttrString(kInkToldAttr, &told);
	BStringList toldList;
	told.Split(",", true, toldList);
	BStringList stillLow;

	const char* marker;
	for (int32 i = 0; ipp.FindString("marker-names", i, &marker) == B_OK;
			i++) {
		int32 level = -1;
		int32 lowLevel = -1;
		ipp.FindInt32("marker-levels", i, &level);
		if (ipp.FindInt32("marker-low-levels", i, &lowLevel) != B_OK)
			continue;
		if (level < 0 || level > lowLevel)
			continue;
		stillLow.Add(marker);
		if (toldList.HasString(marker))
			continue;
		BString text(B_TRANSLATE("%printer%: %color% is at %level% %."));
		text.ReplaceAll("%printer%", name);
		text.ReplaceAll("%color%", marker);
		BString levelText;
		levelText << level;
		text.ReplaceAll("%level%", levelText);
		id.SetToFormat("printer ink %s %s", name.String(), marker);
		r5_print_notify(B_INFORMATION_NOTIFICATION, B_TRANSLATE("Ink is low"),
			text, id, name);
	}

	BString newTold = stillLow.Join(",");
	if (newTold != told)
		node.WriteAttrString(kInkToldAttr, &newTold);
}

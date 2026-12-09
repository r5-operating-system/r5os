/*
 * Copyright 2010 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Pfeiffer
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#include "PrintAddOnServerApplication.h"

#include <PrinterDriverAddOn.h>

#include <String.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <Alert.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <InterfaceDefs.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>

#include <pr_server.h>

#include "ConfigWindow.h"
#include "Preview.h"
// SPDX-SnippetEnd

PrintAddOnServerApplication::PrintAddOnServerApplication(const char* signature)
	:
	BApplication(signature)
{

}


void
PrintAddOnServerApplication::MessageReceived(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (!R5RootRequestAllowed(message)) {
		syslog(LOG_WARNING, "print_addon_server: refused request 0x%08" B_PRIx32
			" as uid 0\n", message->what);
		SendReply(message, B_NOT_ALLOWED);
		return;
	}
// SPDX-SnippetEnd
	switch (message->what) {
		case kMessageAddPrinter:
			AddPrinter(message);
			break;

		case kMessageConfigPage:
			ConfigPage(message);
			break;

		case kMessageConfigJob:
			ConfigJob(message);
			break;

		case kMessageDefaultSettings:
			DefaultSettings(message);
			break;

		case kMessageTakeJob:
			TakeJob(message);
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMessageR5PageSetup:
		case kMessageR5PrintSetup:
			R5ShowSetup(message);
			break;

		case kMessageR5CommitJob:
			R5CommitJob(message);
			break;
// SPDX-SnippetEnd

		default:
			BApplication::MessageReceived(message);
	}
}


void
PrintAddOnServerApplication::AddPrinter(BMessage* message)
{
	BString driver;
	BString name;
	if (message->FindString(kPrinterDriverAttribute, &driver) != B_OK
			|| message->FindString(kPrinterNameAttribute, &name) != B_OK) {
		SendReply(message, B_BAD_VALUE);
		return;
	}

	status_t status = AddPrinter(driver.String(), name.String());
	SendReply(message, status);
}


status_t
PrintAddOnServerApplication::AddPrinter(const char* driver,
	const char* spoolFolderName)
{
	PrinterDriverAddOn addOn(driver);
	return addOn.AddPrinter(spoolFolderName);
}


void
PrintAddOnServerApplication::ConfigPage(BMessage* message)
{
	BString driver;
	BString folder;
	BMessage settings;
	if (message->FindString(kPrinterDriverAttribute, &driver) != B_OK
		|| message->FindString(kPrinterFolderAttribute, &folder) != B_OK
		|| message->FindMessage(kPrintSettingsAttribute, &settings) != B_OK) {
		SendReply(message, B_BAD_VALUE);
		return;
	}

	BDirectory spoolFolder(folder.String());
	status_t status = ConfigPage(driver.String(), &spoolFolder, &settings);

	if (status != B_OK)
		SendReply(message, status);
	else {
		BMessage reply(B_REPLY);
		reply.AddMessage(kPrintSettingsAttribute, &settings);
		SendReply(message, &reply);
	}
}


status_t
PrintAddOnServerApplication::ConfigPage(const char* driver,
	BDirectory* spoolFolder, BMessage* settings)
{
	PrinterDriverAddOn addOn(driver);
	return addOn.ConfigPage(spoolFolder, settings);
}


void
PrintAddOnServerApplication::ConfigJob(BMessage* message)
{
	BString driver;
	BString folder;
	BMessage settings;
	if (message->FindString(kPrinterDriverAttribute, &driver) != B_OK
		|| message->FindString(kPrinterFolderAttribute, &folder) != B_OK
		|| message->FindMessage(kPrintSettingsAttribute, &settings) != B_OK) {
		SendReply(message, B_BAD_VALUE);
		return;
	}

	BDirectory spoolFolder(folder.String());
	status_t status = ConfigJob(driver.String(), &spoolFolder, &settings);

	if (status != B_OK)
		SendReply(message, status);
	else {
		BMessage reply(B_REPLY);
		reply.AddMessage(kPrintSettingsAttribute, &settings);
		SendReply(message, &reply);
	}
}


status_t
PrintAddOnServerApplication::ConfigJob(const char* driver,
				BDirectory* spoolFolder,
				BMessage* settings)
{
	PrinterDriverAddOn addOn(driver);
	return addOn.ConfigJob(spoolFolder, settings);
}


void
PrintAddOnServerApplication::DefaultSettings(BMessage* message)
{
	BString driver;
	BString folder;
	if (message->FindString(kPrinterDriverAttribute, &driver) != B_OK
		|| message->FindString(kPrinterFolderAttribute, &folder) != B_OK) {
		SendReply(message, B_BAD_VALUE);
		return;
	}

	BMessage settings;
	BDirectory spoolFolder(folder.String());
	status_t status = DefaultSettings(driver.String(), &spoolFolder, &settings);

	if (status != B_OK)
		SendReply(message, status);
	else {
		BMessage reply(B_REPLY);
		reply.AddMessage(kPrintSettingsAttribute, &settings);
		SendReply(message, &reply);
	}
}


status_t
PrintAddOnServerApplication::DefaultSettings(const char* driver,
	BDirectory* spoolFolder, BMessage* settings)
{
	PrinterDriverAddOn addOn(driver);
	return addOn.DefaultSettings(spoolFolder, settings);
}


void
PrintAddOnServerApplication::TakeJob(BMessage* message)
{
	BString driver;
	BString folder;
	BString jobFile;
	if (message->FindString(kPrinterDriverAttribute, &driver) != B_OK
		|| message->FindString(kPrinterFolderAttribute, &folder) != B_OK
		|| message->FindString(kPrintJobFileAttribute, &jobFile) != B_OK) {
		SendReply(message, B_BAD_VALUE);
		return;
	}

	BDirectory spoolFolder(folder.String());
	status_t status = TakeJob(driver.String(), jobFile.String(),
		&spoolFolder);
	SendReply(message, status);
}


status_t
PrintAddOnServerApplication::TakeJob(const char* driver, const char* spoolFile,
				BDirectory* spoolFolder)
{
	PrinterDriverAddOn addOn(driver);
	return addOn.TakeJob(spoolFile, spoolFolder);
}


void
PrintAddOnServerApplication::SendReply(BMessage* message, status_t status)
{
	BMessage reply(B_REPLY);
	reply.AddInt32(kPrintAddOnServerStatusAttribute, status);
	message->SendReply(&reply);
}


void
PrintAddOnServerApplication::SendReply(BMessage* message, BMessage* reply)
{
	reply->AddInt32(kPrintAddOnServerStatusAttribute, B_OK);
	message->SendReply(reply);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5 (docs/PRINTERS.md, "Who runs what"). print_server starts this program
// as uid 0 for a printer's own work: adding it, its defaults, and sending a
// job to a device or a network printer. The person's own program
// (BPrintJob) starts it as the person for everything the person sees: the
// Page setup and Print setup windows with the driver's dialogs, the
// preview, and a "Print To File" printer's save panel and file.


/*!	A printer folder: directly in B_USER_PRINTERS_DIRECTORY (the same folder
	for every account), a real folder, not a link, with a driver name.
*/
status_t
PrintAddOnServerApplication::R5PrinterFolder(const char* name, BPath* folder,
	BString* driver, BString* transport) const
{
	if (name == NULL || name[0] == '\0' || strchr(name, '/') != NULL
		|| strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
		return B_BAD_VALUE;
	}
	BPath path;
	status_t status = find_directory(B_USER_PRINTERS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(name);
	if (status != B_OK)
		return status;

	struct stat st;
	if (lstat(path.Path(), &st) != 0)
		return errno;
	if (!S_ISDIR(st.st_mode))
		return B_NOT_A_DIRECTORY;

	BNode node(path.Path());
	BString driverName;
	if (node.ReadAttrString(PSRV_PRINTER_ATTR_DRV_NAME, &driverName) != B_OK
		|| driverName.Length() == 0) {
		return B_ENTRY_NOT_FOUND;
	}
	if (folder != NULL)
		*folder = path;
	if (driver != NULL)
		*driver = driverName;
	if (transport != NULL) {
		transport->Truncate(0);
		node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT, transport);
	}
	return B_OK;
}


/*!	As uid 0 (started by print_server), only a printer's own work is done,
	and only for a printer in the printer folder: any program can send this
	program a message, and its return address proves nothing. Nothing is
	shown that a person would answer as root: no setup window, no driver
	dialog of a job's setup, no preview, and never a job of a printer that
	writes into a file the person picks.
*/
bool
PrintAddOnServerApplication::R5RootRequestAllowed(BMessage* message) const
{
	if (geteuid() != 0)
		return true;

	switch (message->what) {
		case kMessageConfigPage:
		case kMessageConfigJob:
		case kMessageR5PageSetup:
		case kMessageR5PrintSetup:
		case kMessageR5CommitJob:
			return false;

		case kMessageAddPrinter:
		{
			// print_server made the folder just before (an administrator's
			// request on its admin port).
			BString name;
			BPath printers;
			struct stat st;
			if (message->FindString(kPrinterNameAttribute, &name) != B_OK
				|| name.Length() == 0 || name.FindFirst('/') >= 0
				|| name == "." || name == ".."
				|| find_directory(B_USER_PRINTERS_DIRECTORY, &printers)
					!= B_OK
				|| printers.Append(name) != B_OK
				|| lstat(printers.Path(), &st) != 0 || !S_ISDIR(st.st_mode)) {
				return false;
			}
			return true;
		}

		case kMessageDefaultSettings:
		case kMessageTakeJob:
		{
			// The folder: itself a printer folder (not a link to one).
			BString folder;
			if (message->FindString(kPrinterFolderAttribute, &folder) != B_OK)
				return false;
			BPath folderPath(folder.String());
			BPath printer;
			BString transport;
			struct stat folderStat;
			struct stat printerStat;
			if (folderPath.InitCheck() != B_OK
				|| lstat(folderPath.Path(), &folderStat) != 0
				|| !S_ISDIR(folderStat.st_mode)
				|| R5PrinterFolder(folderPath.Leaf(), &printer, NULL,
					&transport) != B_OK
				|| lstat(printer.Path(), &printerStat) != 0
				|| folderStat.st_dev != printerStat.st_dev
				|| folderStat.st_ino != printerStat.st_ino) {
				return false;
			}
			if (message->what == kMessageDefaultSettings)
				return true;

			if (transport == R5_PRINT_TO_FILE_TRANSPORT)
				return false;

			// The job: a plain file directly in that printer folder, where
			// print_server moved it (R5AdoptSpoolFile()).
			BString job;
			if (message->FindString(kPrintJobFileAttribute, &job) != B_OK)
				return false;
			BPath jobPath(job.String());
			BPath parent;
			struct stat jobStat;
			struct stat parentStat;
			if (jobPath.InitCheck() != B_OK
				|| lstat(jobPath.Path(), &jobStat) != 0
				|| !S_ISREG(jobStat.st_mode)
				|| jobPath.GetParent(&parent) != B_OK
				|| lstat(parent.Path(), &parentStat) != 0
				|| !S_ISDIR(parentStat.st_mode)
				|| parentStat.st_dev != printerStat.st_dev
				|| parentStat.st_ino != printerStat.st_ino) {
				return false;
			}
			return true;
		}
	}
	return true;
}


/*!	The job file of a person's own program: a plain file with one link, of
	this uid, directly in this person's own spool folder
	(B_USER_CACHE_DIRECTORY/print-spool), which is a real folder of this uid
	that nobody else may write. A link is refused at every step.
*/
bool
PrintAddOnServerApplication::R5OwnSpoolFile(const char* path) const
{
	BPath spool;
	if (path == NULL
		|| find_directory(B_USER_CACHE_DIRECTORY, &spool) != B_OK
		|| spool.Append("print-spool") != B_OK) {
		return false;
	}

	uid_t uid = geteuid();
	struct stat st;
	if (lstat(spool.Path(), &st) != 0 || !S_ISDIR(st.st_mode)
		|| st.st_uid != uid || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
		return false;
	}

	BPath job(path);
	BPath parent;
	if (job.InitCheck() != B_OK || job.GetParent(&parent) != B_OK
		|| strcmp(parent.Path(), spool.Path()) != 0
		|| strcmp(job.Path(), path) != 0) {
		return false;
	}
	if (lstat(job.Path(), &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_uid != uid || st.st_nlink != 1) {
		return false;
	}
	return true;
}


void
PrintAddOnServerApplication::R5ShowSetup(BMessage* message)
{
	BMessage* request = DetachCurrentMessage();
	if (request == NULL)
		return;

	BString printer;
	request->FindString(R5_PRINT_ADDON_PRINTER, &printer);
	if (printer.Length() > 0
		&& R5PrinterFolder(printer.String(), NULL, NULL, NULL) == B_OK) {
		ConfigWindow* window = new ConfigWindow(
			request->what == kMessageR5PageSetup ? kPageSetup : kJobSetup,
			printer.String(), request);
		window->Go();
			// the window answers the request and quits this program
		return;
	}

	// No printer: offer to set one up. This was print_server's question,
	// so Settings opened as uid 0 when the person had none running; here
	// it opens as the person.
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"
	int32 count = 0;
	BPath printers;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &printers) == B_OK) {
		BDirectory folder(printers.Path());
		BEntry entry;
		while (folder.GetNextEntry(&entry) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) == B_OK
				&& R5PrinterFolder(name, NULL, NULL, NULL) == B_OK) {
				count++;
			}
		}
	}
	BString alertText(B_TRANSLATE("There are no printers set up."));
	if (count > 0) {
		alertText.SetTo(B_TRANSLATE(
			"There is no default printer set up."));
	}
	alertText.Append(" ");
	alertText.Append(B_TRANSLATE("Would you like to set one up now?"));
	BAlert* alert = new BAlert("Info", alertText.String(),
		B_TRANSLATE("No"), B_TRANSLATE("Yes"));
	alert->SetShortcut(0, B_ESCAPE);
	if (alert->Go() == 1) {
		if (count == 0)
			run_add_printer_panel();
		else
			run_select_printer_panel();
	}
#undef B_TRANSLATION_CONTEXT

	BMessage reply(B_REPLY);
	reply.AddInt32(kPrintAddOnServerStatusAttribute, B_ENTRY_NOT_FOUND);
	request->SendReply(&reply);
	delete request;
	PostMessage(B_QUIT_REQUESTED);
}


void
PrintAddOnServerApplication::R5CommitJob(BMessage* message)
{
	BString job;
	BString printer;
	BString jobName;
	message->FindString(kPrintJobFileAttribute, &job);
	message->FindString(R5_PRINT_ADDON_PRINTER, &printer);
	message->FindString(R5_PRINT_ADDON_JOB_NAME, &jobName);
	bool preview = message->GetBool(R5_PRINT_ADDON_PREVIEW, false);

	BPath folder;
	BString driver;
	BString transport;
	if (!R5OwnSpoolFile(job.String())
		|| R5PrinterFolder(printer.String(), &folder, &driver, &transport)
			!= B_OK) {
		syslog(LOG_ERR, "print_addon_server: refused a job that is not the "
			"sender's own spool file or has no printer\n");
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	bool toFile = transport == R5_PRINT_TO_FILE_TRANSPORT;

	// The preview, as the person, before the job is sent. A printer that
	// prints here (Print To File) shows its driver's own preview in
	// TakeJob(), also as the person.
	if (preview && !toFile) {
		BFile file(job.String(), B_READ_ONLY);
		status_t status = file.InitCheck();
		if (status == B_OK) {
			PreviewWindow* window = new PreviewWindow(&file, true);
			status = window->Go();
		}
		if (status != B_OK) {
			unlink(job.String());
			PostMessage(B_QUIT_REQUESTED);
			return;
		}
	}

	if (toFile) {
		// The save panel and the file it writes are the person's.
		BDirectory printerFolder(folder.Path());
		status_t status = TakeJob(driver.String(), job.String(),
			&printerFolder);
		if (status != B_OK) {
			syslog(LOG_ERR, "print_addon_server: Print To File: %s\n",
				strerror(status));
		}
		unlink(job.String());
	} else {
		// Any other printer: print_server takes the job from the person's
		// spool folder (R5AdoptSpoolFile()) and sends it.
		BMessenger printServer(PSRV_SIGNATURE_TYPE);
		BMessage request(PSRV_PRINT_SPOOLED_JOB);
		request.AddString("JobName", jobName);
		request.AddString("Spool File", job);
		BMessage reply;
		if (!printServer.IsValid()
			|| printServer.SendMessage(&request, &reply) != B_OK) {
			syslog(LOG_ERR, "print_addon_server: print_server did not take "
				"the job\n");
		}
	}
	PostMessage(B_QUIT_REQUESTED);
}
// SPDX-SnippetEnd


int
main(int argc, char* argv[])
{
	PrintAddOnServerApplication application(
		kPrintAddOnServerApplicationSignature);
	application.Run();
}

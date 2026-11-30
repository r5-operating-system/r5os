/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's part of print_server (docs/PRINTERS.md):
 * - requests through the admin port, so the kernel names the sender:
 *   adding, removing, renaming a printer and changing its driver need an
 *   administrator; one's own default printer and one's own jobs do not;
 * - each account's own default printer, fixed or the one used last;
 * - spooled jobs that come from the person's own cache folder;
 * - "Printed" and "Could not print";
 * - the status of network printers (R5PrinterStatus) and USB printers that
 *   are plugged in (R5UsbPrinters).
 */


#include "PrintServerApp.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <Autolock.h>
#include <Catalog.h>
#include <Deskbar.h>
#include <Directory.h>
#include <File.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <R5Admin.h>
#include <Roster.h>
#include <StringList.h>

#include <pr_server.h>
#include <R5PrintServer.h>

#include "Printer.h"
#include "R5PrintNotify.h"
#include "R5PrinterStatus.h"
#include "R5UsbPrinters.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"


// The Save as PDF printer does not count as "the printer I used last".
static const char* kPdfDriver = "PDF Writer";


static uid_t
team_uid(team_id team)
{
	team_info info;
	if (team < 0 || get_team_info(team, &info) != B_OK)
		return (uid_t)-1;
	return info.uid;
}


/*!	Who sent a classic print_server message. Used only to choose that
	person's own default printer, never to allow a change: those go through
	the admin port.
*/
static uid_t
sender_uid(BMessage* message)
{
	return team_uid(message->ReturnAddress().Team());
}


static BString
printers_path()
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path, true) != B_OK)
		return BString();
	return BString(path.Path());
}


static bool
printer_exists(const char* name)
{
	return name != NULL && name[0] != '\0' && Printer::Find(name) != NULL;
}


static bool
is_pdf_printer(const char* name)
{
	BString path = printers_path();
	path << "/" << name;
	BNode node(path.String());
	BString driver;
	return node.ReadAttrString(PSRV_PRINTER_ATTR_DRV_NAME, &driver) == B_OK
		&& driver == kPdfDriver;
}


/*!	A printer name is a folder name: no "/", not "." or "..", not empty. */
static bool
valid_printer_name(const BString& name)
{
	return name.Length() > 0 && name.Length() < B_FILE_NAME_LENGTH
		&& name.FindFirst('/') < 0 && name != "." && name != "..";
}


/*!	The account's own default printer, as the Printers page in Settings
	writes it in the account's own settings and the account's own BPrintJob
	adds "last used": ~/config/settings/r5-settings/printers. print_server
	only reads it (R5Book guidelines, "Settings pages").
*/
static BMessage
account_choice(uid_t uid)
{
	BMessage choice;
	struct passwd* account = getpwuid(uid);
	if (account == NULL || account->pw_dir == NULL)
		return choice;
	BPath path(account->pw_dir);
	if (path.Append("config/settings/r5-settings/printers") != B_OK)
		return choice;
	// print_server runs as root: only a small plain file of that account
	// itself, never a link, a pipe or a device that would make it wait or
	// read something else.
	BEntry entry(path.Path(), false);
	struct stat st;
	if (entry.GetStat(&st) != B_OK || !S_ISREG(st.st_mode)
		|| st.st_uid != uid || st.st_size <= 0 || st.st_size > 64 * 1024) {
		return choice;
	}
	BFile file(&entry, B_READ_ONLY);
	struct stat opened;
	if (file.InitCheck() != B_OK || file.GetStat(&opened) != B_OK
		|| opened.st_dev != st.st_dev || opened.st_ino != st.st_ino) {
		return choice;
	}
	// From the file itself: a plain file ends, so a damaged one cannot make
	// Unflatten() read past it.
	choice.Unflatten(&file);
	return choice;
}


void
PrintServerApp::R5Start()
{
	// The admin port: the kernel names who sent a request
	// (libr5admin.so, docs/LIBR5.md "Admin requests").
	if (r5_admin_port_start("print admin", &_R5AdminRequest, this,
			&fR5AdminPort) != B_OK) {
		syslog(LOG_ERR, "print_server: no admin port\n");
		fR5AdminPort = -1;
	}

	fR5Status = new R5PrinterStatus;
	if (fR5Status->Start() != B_OK)
		syslog(LOG_ERR, "print_server: no printer status thread\n");

	fR5Usb = new R5UsbPrinters;
	fR5Usb->Start();

	_R5UpdateTray();

	_R5EnsureSaveAsPdf();
}


/*!	"Save as PDF" is always there (owner, 30 Nov 2026): when the PDF Writer
	driver is installed and no printer uses it, print_server makes the
	printer. The image ships it too, but a folder that already had printers
	before Login copied the image's ones would miss it.
*/
void
PrintServerApp::_R5EnsureSaveAsPdf()
{
	BPath driver;
	if (Printer::FindPathToDriver(kPdfDriver, &driver) != B_OK)
		return;

	BString folder = printers_path();
	BDirectory printers(folder.String());
	BEntry entry;
	while (printers.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		BString name;
		if (node.ReadAttrString(PSRV_PRINTER_ATTR_DRV_NAME, &name) == B_OK
			&& name == kPdfDriver) {
			return;
		}
	}

	const char* name = "Save as PDF";
	BString path = folder;
	path << "/" << name;
	if (access(path.String(), F_OK) == 0)
		return;
	if (CreatePrinter(name, kPdfDriver, "Local", "", "") == B_OK) {
		BDirectory dir(path.String());
		RegisterPrinter(&dir);
		if (fDefaultPrinter == NULL)
			SelectPrinter(name);
	}
}


void
PrintServerApp::R5Stop()
{
	if (fR5AdminPort >= 0) {
		r5_admin_port_stop(fR5AdminPort);
		fR5AdminPort = -1;
	}
	if (fR5Usb != NULL) {
		fR5Usb->Stop();
		delete fR5Usb;
		fR5Usb = NULL;
	}
	if (fR5Status != NULL) {
		fR5Status->Stop();
			// the looper deletes itself
		fR5Status = NULL;
	}
}


bool
PrintServerApp::R5MessageReceived(BMessage* message)
{
	if (r5_admin_port_reply(message, fR5AdminPort))
		return true;

	switch (message->what) {
		case R5_PSRV_WATCH_STATUS:
			// Only makes print_server ask the printers sooner.
			if (fR5Status != NULL)
				fR5Status->Watch();
			return true;

		case kMsgR5JobDone:
			_R5JobDone(message);
			return true;
	}
	return false;
}


/*!	The printer a print job of \a uid gets now: the account's own choice,
	else the default the administrator set for everyone.
*/
BString
PrintServerApp::R5EffectivePrinter(uid_t uid)
{
	BMessage choice = account_choice(uid);
	BString mode = choice.GetString("mode", "");
	if (mode == R5_PSRV_DEFAULT_LAST_USED) {
		BString last = choice.GetString("last used", "");
		if (printer_exists(last.String()))
			return last;
	}
	BString fixed = choice.GetString("printer", "");
	if (mode.Length() > 0 && printer_exists(fixed.String()))
		return fixed;
	if (fDefaultPrinter != NULL)
		return fDefaultPrinter->Name();
	return BString();
}


Printer*
PrintServerApp::R5PrinterFor(BMessage* message)
{
	// A request may name the printer (the Printers page's test page).
	const char* asked;
	if (message->FindString("printer", &asked) == B_OK
		&& Printer::Find(asked) != NULL) {
		return Printer::Find(asked);
	}

	BString name = R5EffectivePrinter(sender_uid(message));
	Printer* printer = name.Length() > 0 ? Printer::Find(name) : NULL;
	if (printer == NULL)
		printer = fDefaultPrinter;
	if (printer == NULL)
		printer = Printer::At(0);
			// no default chosen yet: the first printer (Save as PDF at
			// least), instead of "There is no default printer"
	return printer;
}


void
PrintServerApp::R5SetDefaultFor(BMessage* message, const char* printer)
{
	// A person's own default is written in their own settings, by the
	// Printers page; print_server does not write in a home.
	(void)message;
	syslog(LOG_INFO, "print_server: a program asked to make %s the default; "
		"that is chosen on the Printers page in Settings\n",
		printer != NULL ? printer : "");
}


/*!	BPrintJob writes the job in the person's own cache folder
	(~/config/cache/print-spool) and names it in PSRV_PRINT_SPOOLED_JOB.
	print_server moves it into the printer folder, where only an
	administrator may write. Only a plain file in that very folder of the
	account that owns it is taken, so a message cannot make print_server
	move anything else.
*/
void
PrintServerApp::R5AdoptSpoolFile(BMessage* message)
{
	const char* spoolFile;
	if (message->FindString("Spool File", &spoolFile) != B_OK)
		return;

	BString printersDir = printers_path();
	if (printersDir.Length() == 0)
		return;
	BString prefix = printersDir;
	prefix << "/";
	if (strncmp(spoolFile, prefix.String(), prefix.Length()) == 0)
		return;
			// written by an older BPrintJob straight into the printer folder

	// A plain file (not a link), with one name.
	BEntry spoolEntry(spoolFile, false);
	struct stat st;
	if (spoolEntry.InitCheck() != B_OK || spoolEntry.IsSymLink()
		|| spoolEntry.GetStat(&st) != B_OK || !S_ISREG(st.st_mode)
		|| st.st_nlink != 1) {
		return;
	}

	struct passwd* account = getpwuid(st.st_uid);
	if (account == NULL || account->pw_dir == NULL)
		return;
	BPath expected(account->pw_dir);
	expected.Append("config/cache/print-spool");

	// The folder it is in, with every link followed, is that account's own
	// spool folder.
	BEntry parentEntry;
	BPath parent;
	BEntry expectedEntry(expected.Path(), true);
	BPath realExpected;
	if (spoolEntry.GetParent(&parentEntry) != B_OK
		|| BEntry(BPath(&parentEntry).Path(), true).GetPath(&parent) != B_OK
		|| expectedEntry.GetPath(&realExpected) != B_OK
		|| parent != realExpected) {
		syslog(LOG_NOTICE, "print_server: job %s not in its owner's spool "
			"folder, ignored\n", spoolFile);
		return;
	}

	// The node now open is the one checked above: not swapped for a link
	// or another file in between.
	BNode node(&spoolEntry);
	struct stat opened;
	if (node.InitCheck() != B_OK || node.GetStat(&opened) != B_OK
		|| !S_ISREG(opened.st_mode) || opened.st_dev != st.st_dev
		|| opened.st_ino != st.st_ino) {
		return;
	}
	char type[B_MIME_TYPE_LENGTH];
	BString printer;
	if (BNodeInfo(&node).GetType(type) != B_OK
		|| strcmp(type, PSRV_SPOOL_FILETYPE) != 0
		|| node.ReadAttrString(PSRV_SPOOL_ATTR_PRINTER, &printer) != B_OK
		|| !valid_printer_name(printer)) {
		return;
	}

	{
		BAutolock lock(gLock);
		if (!lock.IsLocked() || Printer::Find(printer) == NULL)
			return;
	}

	int32 owner = (int32)st.st_uid;
	node.WriteAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
		sizeof(owner));
	node.Unset();

	BPath printerPath(printersDir.String(), printer.String());
	BDirectory printerDir(printerPath.Path());
	char leaf[B_FILE_NAME_LENGTH];
	spoolEntry.GetName(leaf);
	BString target(leaf);
	for (int32 i = 2; printerDir.Contains(target.String()) && i < 100; i++) {
		target = leaf;
		target << " " << i;
	}
	status_t status = spoolEntry.MoveTo(&printerDir, target.String());
	if (status != B_OK) {
		syslog(LOG_ERR, "print_server: could not move job %s: %s\n",
			spoolFile, strerror(status));
		return;
	}
	// What arrived in the printer folder must still be that file: the
	// owner could have put a link in its place before the move, and a
	// link would make the driver print another file as root.
	BEntry moved(&printerDir, target.String(), false);
	struct stat arrived;
	if (moved.GetStat(&arrived) != B_OK || !S_ISREG(arrived.st_mode)
		|| arrived.st_dev != st.st_dev || arrived.st_ino != st.st_ino) {
		syslog(LOG_NOTICE, "print_server: job %s changed while it was taken, "
			"removed\n", spoolFile);
		moved.Remove();
	}
	// "The printer I used last" is written by the person's own BPrintJob.
	_R5UpdateTray();
}


/*!	Posted by Printer::PrintThread() when a job is done or failed. */
void
PrintServerApp::_R5JobDone(BMessage* message)
{
	BString printer = message->GetString("printer", "");
	BString job = message->GetString("job", "");
	int32 pages = message->GetInt32("pages", 0);
	bool ok = message->GetBool("ok", false);

	BString id;
	id.SetToFormat("printer job %s %s", printer.String(), job.String());
	_R5UpdateTray();

	if (!ok) {
		BString text(B_TRANSLATE(
			"%job% could not be printed on %printer%."));
		text.ReplaceAll("%job%", job);
		text.ReplaceAll("%printer%", printer);
		r5_print_notify(B_ERROR_NOTIFICATION, B_TRANSLATE("Could not print"),
			text, id, printer);
		return;
	}

	// The PDF driver says where the file went itself.
	if (is_pdf_printer(printer.String()))
		return;

	BString text;
	if (pages == 1)
		text = B_TRANSLATE("%job%, 1 page, on %printer%.");
	else
		text = B_TRANSLATE("%job%, %pages% pages, on %printer%.");
	BString count;
	count << pages;
	text.ReplaceAll("%job%", job);
	text.ReplaceAll("%pages%", count);
	text.ReplaceAll("%printer%", printer);
	r5_print_notify(B_INFORMATION_NOTIFICATION, B_TRANSLATE("Printed"), text,
		id, printer);
}


/*static*/ void
PrintServerApp::_R5AdminRequest(BMessage* request,
	const r5_admin_sender& sender, BMessage* reply, void* cookie)
{
	PrintServerApp* self = (PrintServerApp*)cookie;
	status_t status = B_ERROR;
	if (self->Lock()) {
		status = self->_R5HandleAdmin(request, sender, reply);
		self->Unlock();
	}
	reply->AddInt32("status", status);
}


status_t
PrintServerApp::_R5HandleAdmin(BMessage* request,
	const r5_admin_sender& sender, BMessage* reply)
{
	bool admin = r5_admin_sender_allowed(sender);

	switch (request->what) {
		case R5_PSRV_LIST_USB:
			if (fR5Usb != NULL)
				fR5Usb->GetPrinters(*reply);
			return B_OK;

		case R5_PSRV_CANCEL_JOB:
		{
			status_t status = _R5CancelJob(request, sender, admin);
			_R5UpdateTray();
			return status;
		}

		case R5_PSRV_RESTART_JOB:
			return _R5RestartJob(request, sender, admin);

		case R5_PSRV_CANCEL_ALL:
		{
			status_t status = _R5CancelAll(request, sender, admin, reply);
			_R5UpdateTray();
			return status;
		}
	}

	// Everything below changes the printers of the whole computer.
	if (!admin) {
		syslog(LOG_NOTICE, "print_server: request '%.4s' by uid %d "
			"refused\n", (const char*)&request->what, (int)sender.uid);
		return B_PERMISSION_DENIED;
	}

	switch (request->what) {
		case R5_PSRV_ADD_PRINTER:
			return _R5AddPrinter(request);

		case R5_PSRV_REMOVE_PRINTER:
			return _R5RemovePrinter(request->GetString("name", ""));

		case R5_PSRV_RENAME_PRINTER:
			return _R5RenamePrinter(request->GetString("name", ""),
				request->GetString("new name", ""));

		case R5_PSRV_PAUSE_PRINTER:
			return _R5PausePrinter(request->GetString("name", ""),
				request->GetBool("paused", true));

		case R5_PSRV_SET_DRIVER:
		{
			BString name = request->GetString("name", "");
			BString driver = request->GetString("driver", "");
			if (!printer_exists(name.String()) || driver.Length() == 0)
				return B_BAD_VALUE;
			BPath ignored;
			if (Printer::FindPathToDriver(driver.String(), &ignored) != B_OK)
				return B_ENTRY_NOT_FOUND;
			BString path = printers_path();
			path << "/" << name;
			BNode node(path.String());
			status_t status = node.WriteAttrString(PSRV_PRINTER_ATTR_DRV_NAME,
				&driver);
			if (status < B_OK)
				return status;
			return Printer::ConfigurePrinter(driver.String(), name.String());
		}

		case R5_PSRV_SET_SYSTEM_DEFAULT:
		{
			BString name = request->GetString("name", "");
			if (!printer_exists(name.String()))
				return B_ENTRY_NOT_FOUND;
			return SelectPrinter(name.String());
		}
	}

	return B_BAD_VALUE;
}


status_t
PrintServerApp::_R5AddPrinter(BMessage* request)
{
	BString name = request->GetString("name", "");
	BString driver = request->GetString("driver", "");
	BString transport = request->GetString("transport", "");
	BString address = request->GetString("transport path", "");
	BString connection = request->GetString("connection", "Local");
	if (!valid_printer_name(name) || driver.Length() == 0
		|| transport.Length() == 0) {
		return B_BAD_VALUE;
	}

	BPath path(printers_path().String(), name.String());
	if (BEntry(path.Path()).Exists())
		return B_FILE_EXISTS;
			// CreatePrinter() would ask with an alert; the page asks itself

	status_t status = CreatePrinter(name.String(), driver.String(),
		connection.String(), transport.String(), address.String());
	if (status != B_OK)
		return status;

	// Register it now, not when the node monitor gets round to it, so it
	// can become the default below.
	BDirectory dir(path.Path());
	RegisterPrinter(&dir);

	if (request->GetBool("make default", false) || fDefaultPrinter == NULL)
		SelectPrinter(name.String());
	return B_OK;
}


status_t
PrintServerApp::_R5RemovePrinter(const BString& name)
{
	Printer* printer = Printer::Find(name);
	if (printer == NULL || !valid_printer_name(name))
		return B_ENTRY_NOT_FOUND;

	// Its waiting jobs go with it (the page asked first).
	BString path = printers_path();
	path << "/" << name;
	BDirectory dir(path.String());
	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK)
		entry.Remove();

	return printer->Remove();
}


status_t
PrintServerApp::_R5RenamePrinter(const BString& name, const BString& newName)
{
	if (!valid_printer_name(name) || !valid_printer_name(newName))
		return B_BAD_VALUE;
	Printer* printer = Printer::Find(name);
	if (printer == NULL)
		return B_ENTRY_NOT_FOUND;
	if (Printer::Find(newName) != NULL)
		return B_FILE_EXISTS;

	bool wasDefault = printer == fDefaultPrinter;

	BPath from(printers_path().String(), name.String());
	BPath to(printers_path().String(), newName.String());
	if (BEntry(to.Path()).Exists())
		return B_FILE_EXISTS;

	// Let the Printer object go, rename, and register the folder again.
	// An account that chose the old name gets the default for everyone
	// until it chooses again on the Printers page.
	if (wasDefault)
		fDefaultPrinter = NULL;
	UnregisterPrinter(printer);
	BEntry folder(from.Path());
	status_t status = folder.Rename(newName.String());
	if (status != B_OK) {
		BDirectory dir(from.Path());
		RegisterPrinter(&dir);
		return status;
	}

	BDirectory dir(to.Path());
	dir.WriteAttrString(PSRV_PRINTER_ATTR_PRT_NAME, &newName);
	RegisterPrinter(&dir);

	if (wasDefault)
		SelectPrinter(newName.String());
	return B_OK;
}


status_t
PrintServerApp::_R5CancelJob(BMessage* request, const r5_admin_sender& sender,
	bool admin)
{
	BString printer = request->GetString("printer", "");
	BString job = request->GetString("job", "");
	if (!valid_printer_name(printer) || !valid_printer_name(job))
		return B_BAD_VALUE;

	BString path = printers_path();
	path << "/" << printer << "/" << job;
	BNode node(path.String());
	if (node.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;

	// The job's owner: the attribute print_server wrote, else the file's
	// owner (an older job).
	int32 owner = -1;
	if (node.ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
			sizeof(owner)) != sizeof(owner)) {
		uid_t fileOwner;
		if (node.GetOwner(&fileOwner) == B_OK)
			owner = (int32)fileOwner;
	}
	if (!admin && owner != (int32)sender.uid)
		return B_PERMISSION_DENIED;

	BString status;
	node.ReadAttrString(PSRV_SPOOL_ATTR_STATUS, &status);
	node.Unset();
	if (status == PSRV_JOB_STATUS_PROCESSING)
		return B_BUSY;
			// already at the printer; Haiku cannot stop that yet

	return BEntry(path.String()).Remove();
}


/*!	A job file of \a printer that \a sender may change: its owner, or an
	administrator. B_OK with the path and the job's status.
*/
static status_t
own_job(const BString& printer, const BString& job,
	const r5_admin_sender& sender, bool admin, BPath& path, BString& status)
{
	if (!valid_printer_name(printer) || !valid_printer_name(job))
		return B_BAD_VALUE;
	path.SetTo(printers_path().String(), printer.String());
	path.Append(job.String());
	BEntry entry(path.Path(), false);
	if (!entry.Exists() || entry.IsSymLink())
		return B_ENTRY_NOT_FOUND;
	BNode node(&entry);
	if (node.InitCheck() != B_OK)
		return B_ENTRY_NOT_FOUND;
	int32 owner = -1;
	if (node.ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
			sizeof(owner)) != sizeof(owner)) {
		uid_t fileOwner;
		if (node.GetOwner(&fileOwner) == B_OK)
			owner = (int32)fileOwner;
	}
	if (!admin && owner != (int32)sender.uid)
		return B_PERMISSION_DENIED;
	node.ReadAttrString(PSRV_SPOOL_ATTR_STATUS, &status);
	return B_OK;
}


status_t
PrintServerApp::_R5RestartJob(BMessage* request,
	const r5_admin_sender& sender, bool admin)
{
	BPath path;
	BString status;
	status_t result = own_job(request->GetString("printer", ""),
		request->GetString("job", ""), sender, admin, path, status);
	if (result != B_OK)
		return result;
	if (status != PSRV_JOB_STATUS_FAILED)
		return B_NOT_ALLOWED;
	BNode node(path.Path());
	BString waiting(PSRV_JOB_STATUS_WAITING);
	result = node.WriteAttrString(PSRV_SPOOL_ATTR_STATUS, &waiting);
	if (result < B_OK)
		return result;
	HandleSpooledJobs();
	return B_OK;
}


status_t
PrintServerApp::_R5CancelAll(BMessage* request,
	const r5_admin_sender& sender, bool admin, BMessage* reply)
{
	BString printer = request->GetString("printer", "");
	if (!valid_printer_name(printer) || !printer_exists(printer.String()))
		return B_BAD_VALUE;
	BDirectory folder(BPath(printers_path().String(), printer.String())
		.Path());
	BStringList jobs;
	BEntry entry;
	while (folder.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) == B_OK)
			jobs.Add(name);
	}
	int32 cancelled = 0;
	for (int32 i = 0; i < jobs.CountStrings(); i++) {
		BPath path;
		BString status;
		if (own_job(printer, jobs.StringAt(i), sender, admin, path, status)
				!= B_OK
			|| status == PSRV_JOB_STATUS_PROCESSING) {
			continue;
				// not theirs, or already at the printer
		}
		if (BEntry(path.Path()).Remove() == B_OK)
			cancelled++;
	}
	reply->AddInt32("cancelled", cancelled);
	return B_OK;
}


status_t
PrintServerApp::_R5PausePrinter(const BString& name, bool paused)
{
	if (!valid_printer_name(name) || !printer_exists(name.String()))
		return B_BAD_VALUE;
	BNode folder(BPath(printers_path().String(), name.String()).Path());
	status_t status = folder.InitCheck();
	if (status != B_OK)
		return status;
	if (paused) {
		int32 value = 1;
		ssize_t written = folder.WriteAttr(R5_PSRV_PRINTER_ATTR_PAUSED,
			B_INT32_TYPE, 0, &value, sizeof(value));
		return written == sizeof(value) ? B_OK
			: (written < 0 ? (status_t)written : B_ERROR);
	}
	folder.RemoveAttr(R5_PSRV_PRINTER_ATTR_PAUSED);
	HandleSpooledJobs();
	return B_OK;
}


/*!	The printer in Deskbar while there are print jobs (printer_deskbar), as
	Windows shows its printer in the notification area. Deskbar loads that
	small add-on, never print_server.
*/
void
PrintServerApp::_R5UpdateTray()
{
	static const char* kTrayItem = "R5PrintingItem";
	BDeskbar deskbar;
	if (!deskbar.IsRunning())
		return;

	bool jobs = false;
	BDirectory printers(printers_path().String());
	BEntry printer;
	while (!jobs && printers.GetNextEntry(&printer) == B_OK) {
		BDirectory folder(&printer);
		BEntry job;
		while (!jobs && folder.GetNextEntry(&job) == B_OK) {
			BNode node(&job);
			char type[B_MIME_TYPE_LENGTH];
			jobs = BNodeInfo(&node).GetType(type) == B_OK
				&& strcmp(type, PSRV_SPOOL_FILETYPE) == 0;
		}
	}

	bool shown = deskbar.HasItem(kTrayItem);
	if (jobs && !shown) {
		BPath path;
		entry_ref ref;
		if (find_directory(B_SYSTEM_SERVERS_DIRECTORY, &path) == B_OK
			&& path.Append("printer_deskbar") == B_OK
			&& get_ref_for_path(path.Path(), &ref) == B_OK) {
			deskbar.AddItem(&ref);
		}
	} else if (!jobs && shown)
		deskbar.RemoveItem(kTrayItem);
}

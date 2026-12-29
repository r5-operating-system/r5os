/*****************************************************************************/
// Print to file transport add-on.
//
// Author
//   Philippe Houdoin
//
// This application and all source files used in its construction, except 
// where noted, are licensed under the MIT License, and have been written 
// and are:
//
// Copyright (c) 2001,2002 Haiku Project
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense, 
// and/or sell copies of the Software, and to permit persons to whom the 
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included 
// in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
// OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL 
// THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING 
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
// DEALINGS IN THE SOFTWARE.
/*****************************************************************************/

#include <stdio.h>

#include <StorageKit.h>
#include <SupportKit.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
#include <syslog.h>

#include <Alert.h>
#include <Catalog.h>
// SPDX-SnippetEnd

#include "FileSelector.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Print to file"


static BString
reason_text(status_t error)
{
	switch (error) {
		case B_PERMISSION_DENIED:
		case B_NOT_ALLOWED:
			return B_TRANSLATE("You are not allowed to save there.");
		case B_READ_ONLY_DEVICE:
			return B_TRANSLATE("The disk is read-only.");
		case B_DEVICE_FULL:
			return B_TRANSLATE("The disk is full.");
	}
	return strerror(error);
}


/*!	The file a job is written to. When it cannot be written (a full disk, a
	USB stick that was taken out), the drivers each say something else, such
	as "Printer not responding". So the rest of the job is dropped here, and
	Finish() tells the person which file it was and why.
*/
class PrintFile : public BFile {
public:
	PrintFile(const entry_ref& ref)
		:
		BFile(&ref, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE),
		fRef(ref),
		fError(B_OK)
	{
	}

	virtual ssize_t Write(const void* buffer, size_t size)
	{
		const uint8* data = (const uint8*)buffer;
		size_t written = 0;
		while (fError == B_OK && written < size) {
			ssize_t result = BFile::Write(data + written, size - written);
			if (result > 0)
				written += result;
			else
				fError = result < 0 ? (status_t)result : B_DEVICE_FULL;
		}
		return size;
	}

	void Finish()
	{
		if (InitCheck() != B_OK || fError == B_OK)
			return;

		BPath path(&fRef);
		syslog(LOG_ERR, "Print To File: writing %s: %s\n", path.Path(),
			strerror(fError));
		// Half a document is of no use.
		Unset();
		BEntry(&fRef).Remove();

		BString text(B_TRANSLATE("The document could not be saved as "
			"\"%file%\".\n\n%reason%"));
		text.ReplaceFirst("%reason%", reason_text(fError));
		text.ReplaceFirst("%file%", path.Path());
		BAlert* alert = new BAlert("Print to file", text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
	}

private:
	entry_ref	fRef;
	status_t	fError;
};


/*!	Tells which file could not be made and why. Returns whether the person
	wants to choose another place.
*/
static bool
choose_another_place(const entry_ref& ref, status_t error)
{
	BPath path(&ref);
	syslog(LOG_ERR, "Print To File: making %s: %s\n", path.Path(),
		strerror(error));

	BString text(B_TRANSLATE("The document could not be saved as "
		"\"%file%\".\n\n%reason%"));
	text.ReplaceFirst("%reason%", reason_text(error));
	text.ReplaceFirst("%file%", path.Path());
	BAlert* alert = new BAlert("Print to file", text.String(),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Choose another place"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	return alert->Go() == 1;
}
// SPDX-SnippetEnd

static BList *	gFiles 	= NULL;

status_t	AddFile(BFile * file);
status_t	RemoveFile();

static const int32 kStatusOk = 'okok';
static const int32 kStatusCancel = 'canc';

extern "C" _EXPORT void exit_transport()
{
	RemoveFile();
}

extern "C" _EXPORT BDataIO * init_transport(BMessage *	msg)
{	
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	entry_ref ref;
	BFile* file = NULL;
	while (file == NULL) {
		// The selector's window deletes itself at the end of Go().
		FileSelector* selector = new FileSelector();
		if (selector->Go(&ref) != B_OK) {
			// dialog cancelled
			break;
		}

		file = new PrintFile(ref);
		status_t status = file->InitCheck();
		if (status != B_OK) {
			delete file;
			file = NULL;
			if (!choose_another_place(ref, status))
				break;
		}
	}
	if (file == NULL) {
		if (msg != NULL)
			msg->what = kStatusCancel;

		// for backwards compatibility with BeOS R5 return an invalid BFile
		file = new BFile();
		AddFile(file);
		return file;
	}
// SPDX-SnippetEnd

	if (msg) {
		// Print transport add-ons should set to 'okok' the message on success
		msg->what = kStatusOk;	
		
		BPath path;
		path.SetTo(&ref);
		msg->AddString("path", path.Path()); 
	}
	AddFile(file);
	return file;
}

status_t AddFile(BFile * file)
{
	if (file == NULL)
		return B_ERROR;
		
	if (gFiles == NULL)
		gFiles = new BList();

	gFiles->AddItem(file);

	return B_OK;
}

status_t RemoveFile()
{
	if (gFiles == NULL)
		return B_OK;

	int32 n = gFiles->CountItems();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	for (int32 i = 0; i < n; i++) {
		BFile* file = (BFile*)gFiles->ItemAt(i);
		PrintFile* printFile = dynamic_cast<PrintFile*>(file);
		if (printFile != NULL)
			printFile->Finish();
		delete file;
	}
// SPDX-SnippetEnd
	
	delete gFiles;
	gFiles = NULL;
	return B_OK;
}

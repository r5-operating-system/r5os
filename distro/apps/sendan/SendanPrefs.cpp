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
#include "SendanPrefs.h"

#include "Sendan.h"

#include <Application.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Node.h>
#include <NodeInfo.h>
#include <ObjectList.h>
#include <Path.h>
#include <Window.h>
#include <DataIO.h>
#include <R5UI.h>

#include <mail_encoding.h>

#include <stdio.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SendanPrefs"


static const char* kPrefsName = "Sendan preferences";
// Haiku Mail's (Signature.h).
static const char* kSignatureAttribute = "_signature";


SendanPrefs&
sendan_prefs()
{
	static SendanPrefs sPrefs;
	static bool sReady = false;
	if (!sReady) {
		sendan_default_prefs(&sPrefs);
		sReady = true;
	}
	return sPrefs;
}


void
sendan_default_prefs(SendanPrefs* prefs)
{
	prefs->readingFamily = "";
	prefs->readingSize = 0;
	prefs->markRead = kMarkReadAfterDelay;
	prefs->colorQuotes = true;
	prefs->readReceipts = kReceiptAsk;
	prefs->toolbar = kToolbarIconsAndLabels;
	prefs->sendFrom = -1;
	prefs->replyFromMail = true;
	prefs->signature = "";
	prefs->replyLine = B_TRANSLATE("On %d, %n wrote:");
	prefs->spellCheck = true;
	prefs->encoding = B_MAIL_UTF8_CONVERSION;
	prefs->attachAttributes = false;
	prefs->typesVersion = 0;
}


static status_t
prefs_path(BPath* path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path);
	if (status == B_OK)
		status = path->Append(kPrefsName);
	return status;
}


status_t
sendan_load_prefs()
{
	SendanPrefs& prefs = sendan_prefs();
	BPath path;
	status_t status = prefs_path(&path);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if ((status = file.InitCheck()) != B_OK
		|| (status = settings.Unflatten(&file)) != B_OK)
		return status;

	prefs.readingFamily = settings.GetString("reading family",
		prefs.readingFamily.String());
	prefs.readingSize = settings.GetFloat("reading size", prefs.readingSize);
	prefs.markRead = settings.GetInt32("mark read", prefs.markRead);
	if (prefs.markRead < kMarkReadAtOnce || prefs.markRead > kMarkReadNever)
		prefs.markRead = kMarkReadAfterDelay;
	prefs.colorQuotes = settings.GetBool("color quotes", prefs.colorQuotes);
	prefs.readReceipts = settings.GetInt32("read receipts",
		prefs.readReceipts);
	if (prefs.readReceipts < kReceiptAsk || prefs.readReceipts > kReceiptNever)
		prefs.readReceipts = kReceiptAsk;
	prefs.toolbar = settings.GetInt32("toolbar", prefs.toolbar);
	if (prefs.toolbar < kToolbarIconsAndLabels || prefs.toolbar > kToolbarHidden)
		prefs.toolbar = kToolbarIconsAndLabels;
	prefs.sendFrom = settings.GetInt32("send from", prefs.sendFrom);
	prefs.replyFromMail = settings.GetBool("reply from mail",
		prefs.replyFromMail);
	prefs.signature = settings.GetString("signature",
		prefs.signature.String());
	prefs.replyLine = settings.GetString("reply line",
		prefs.replyLine.String());
	prefs.spellCheck = settings.GetBool("spell check", prefs.spellCheck);
	prefs.encoding = settings.GetUInt32("encoding", prefs.encoding);
	prefs.attachAttributes = settings.GetBool("attach attributes",
		prefs.attachAttributes);
	prefs.typesVersion = settings.GetInt32("types version",
		prefs.typesVersion);
	return B_OK;
}


status_t
sendan_save_prefs()
{
	const SendanPrefs& prefs = sendan_prefs();
	BMessage settings;
	settings.AddString("reading family", prefs.readingFamily);
	settings.AddFloat("reading size", prefs.readingSize);
	settings.AddInt32("mark read", prefs.markRead);
	settings.AddBool("color quotes", prefs.colorQuotes);
	settings.AddInt32("read receipts", prefs.readReceipts);
	settings.AddInt32("toolbar", prefs.toolbar);
	settings.AddInt32("send from", prefs.sendFrom);
	settings.AddBool("reply from mail", prefs.replyFromMail);
	settings.AddString("signature", prefs.signature);
	settings.AddString("reply line", prefs.replyLine);
	settings.AddBool("spell check", prefs.spellCheck);
	settings.AddUInt32("encoding", prefs.encoding);
	settings.AddBool("attach attributes", prefs.attachAttributes);
	settings.AddInt32("types version", prefs.typesVersion);

	// Every window shows the change at once.
	if (be_app != NULL && be_app->Lock()) {
		for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++)
			window->PostMessage(kMsgPrefsChanged);
		be_app->Unlock();
	}

	BPath path;
	status_t status = prefs_path(&path);
	if (status != B_OK)
		return status;
	// Written beside it and renamed over it: a crash or a full disk keeps
	// the old settings (code review L12, R2).
	BMallocIO flat;
	status = settings.Flatten(&flat);
	if (status != B_OK)
		return status;
	return r5_replace_file(path.Path(), flat.Buffer(), flat.BufferLength());
}


// #pragma mark - Signatures


static status_t
signature_directory(BDirectory* directory, bool create)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append("Mail/signatures");
	if (status != B_OK)
		return status;
	if (create)
		create_directory(path.Path(), 0700);
	return directory->SetTo(path.Path());
}


static status_t
read_signature(const entry_ref& ref, SendanSignature* signature)
{
	BFile file(&ref, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (file.ReadAttrString(kSignatureAttribute, &signature->name) != B_OK)
		return B_BAD_TYPE;
	off_t size = 0;
	file.GetSize(&size);
	if (size > 64 * 1024)
		size = 64 * 1024;
	char* buffer = signature->text.LockBuffer(size);
	ssize_t read = buffer != NULL ? file.Read(buffer, size) : B_NO_MEMORY;
	signature->text.UnlockBuffer(read > 0 ? read : 0);
	signature->ref = ref;
	return read < 0 ? (status_t)read : B_OK;
}


static int
compare_signatures(const SendanSignature* a, const SendanSignature* b)
{
	return a->name.ICompare(b->name);
}


status_t
sendan_get_signatures(BObjectList<SendanSignature, true>* signatures)
{
	signatures->MakeEmpty();
	BDirectory directory;
	status_t status = signature_directory(&directory, false);
	if (status != B_OK)
		return status;
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		SendanSignature* signature = new SendanSignature;
		if (read_signature(ref, signature) == B_OK)
			signatures->AddItem(signature);
		else
			delete signature;
	}
	signatures->SortItems(compare_signatures);
	return B_OK;
}


status_t
sendan_find_signature(const char* name, BString* text)
{
	BObjectList<SendanSignature, true> signatures(8);
	status_t status = sendan_get_signatures(&signatures);
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < signatures.CountItems(); i++) {
		if (signatures.ItemAt(i)->name == name) {
			*text = signatures.ItemAt(i)->text;
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
sendan_save_signature(entry_ref* ref, const char* name, const char* text)
{
	// The signature is written to a new file beside it, synced, and
	// renamed over it: a crash or a full disk keeps the old one (code
	// review L12, Dec 2026).
	BDirectory directory;
	BString fileName;
	bool reserved = false;
	status_t status;
	if (ref->name != NULL && ref->name[0] != '\0') {
		node_ref folder;
		folder.device = ref->device;
		folder.node = ref->directory;
		status = directory.SetTo(&folder);
		if (status != B_OK)
			return status;
		fileName = ref->name;
	} else {
		// A new file, named as Haiku Mail names them.
		status = signature_directory(&directory, true);
		if (status != B_OK)
			return status;
		for (int32 index = 0; ; index++) {
			char candidate[B_FILE_NAME_LENGTH];
			snprintf(candidate, sizeof(candidate), "signature_%" B_PRId32,
				index);
			BFile placeholder;
			status = directory.CreateFile(candidate, &placeholder, true);
			if (status == B_OK) {
				fileName = candidate;
				reserved = true;
				break;
			}
			if (status != B_FILE_EXISTS)
				return status;
		}
	}

	BString temporaryName;
	temporaryName << ".signature-" << system_time();
	BFile file;
	status = directory.CreateFile(temporaryName.String(), &file, true);
	size_t length = strlen(text);
	BString signatureName(name);
	if (status == B_OK && file.Write(text, length) != (ssize_t)length)
		status = B_IO_ERROR;
	if (status == B_OK)
		status = file.WriteAttrString(kSignatureAttribute, &signatureName);
	if (status == B_OK)
		status = BNodeInfo(&file).SetType("text/plain");
	if (status == B_OK)
		status = file.Sync();
	file.Unset();
	BEntry entry(&directory, temporaryName.String());
	if (status == B_OK)
		status = entry.Rename(fileName.String(), true);
	if (status != B_OK) {
		entry.Remove();
		if (reserved)
			BEntry(&directory, fileName.String()).Remove();
		return status;
	}
	return entry.GetRef(ref);
}


status_t
sendan_remove_signature(const entry_ref& ref)
{
	BEntry entry(&ref);
	return entry.Remove();
}

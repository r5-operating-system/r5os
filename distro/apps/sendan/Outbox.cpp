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


#include "Outbox.h"

#include "Sendan.h"

#include <Catalog.h>
#include <Directory.h>
#include <E-mail.h>
#include <File.h>
#include <FindDirectory.h>
#include <MailMessage.h>
#include <MailSettings.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <OS.h>
#include <Path.h>
#include <String.h>

#include <MailPrivate.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Outbox"


static const char* kLineEnd = "\r\n";


status_t
sendan_outbox_directory(const BMailAccountSettings* account,
	BDirectory* directory)
{
	BString path;
	if (account == NULL
		|| account->OutboundSettings().FindString("path", &path) != B_OK
		|| path.IsEmpty()) {
		BPath out;
		if (find_directory(B_USER_DIRECTORY, &out) != B_OK
			|| out.Append("mail/out") != B_OK)
			return B_ERROR;
		path = out.Path();
	}
	// The outbox holds mail: only its owner reads it.
	if (create_directory(path.String(), 0700) == B_OK)
		chmod(path.String(), 0700);
	return directory->SetTo(path.String());
}


// The address inside "Name <address>", or all of it.
static BString
bare_address(const char* text)
{
	BString address(text);
	int32 open = address.FindLast('<');
	int32 close = address.FindLast('>');
	if (open >= 0 && close > open)
		address.Truncate(close).Remove(0, open + 1);
	address.Trim();
	return address;
}


// One header line: no line break may come from another message.
static BString
header_value(const char* text)
{
	BString value(text);
	value.ReplaceAll('\r', ' ');
	value.ReplaceAll('\n', ' ');
	value.Trim();
	return value;
}


static BString
base64(const BString& text)
{
	static const char kAlphabet[]
		= "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	const unsigned char* in
		= reinterpret_cast<const unsigned char*>(text.String());
	int32 length = text.Length();
	BString out;
	for (int32 i = 0; i < length; i += 3) {
		uint32 group = in[i] << 16;
		if (i + 1 < length)
			group |= in[i + 1] << 8;
		if (i + 2 < length)
			group |= in[i + 2];
		out << kAlphabet[(group >> 18) & 63] << kAlphabet[(group >> 12) & 63]
			<< (i + 1 < length ? kAlphabet[(group >> 6) & 63] : '=')
			<< (i + 2 < length ? kAlphabet[group & 63] : '=');
	}
	return out;
}


// A header text: ASCII as it is, anything else as an RFC 2047 word.
static BString
header_text(const BString& text)
{
	for (int32 i = 0; i < text.Length(); i++) {
		if ((unsigned char)text.ByteAt(i) >= 128) {
			BString encoded("=?UTF-8?B?");
			encoded << base64(text) << "?=";
			return encoded;
		}
	}
	return text;
}


status_t
sendan_send_read_receipt(const entry_ref& original, bool automatic)
{
	BEmailMessage mail(&original);
	status_t status = mail.InitCheck();
	if (status != B_OK)
		return status;
	BString notifyTo = header_value(
		mail.HeaderField("Disposition-Notification-To"));
	if (notifyTo.IsEmpty())
		return B_BAD_VALUE;
	BString messageID = header_value(mail.HeaderField("Message-ID"));

	// From the account the message came to, else the default one.
	int32 accountID = -1;
	BNode node(&original);
	node.ReadAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &accountID,
		sizeof(accountID));
	BMailAccounts accounts;
	BMailAccountSettings* account = accounts.AccountByID(accountID);
	if (account == NULL || !account->HasOutbound()) {
		account = accounts.AccountByID(
			BMailSettings().DefaultOutboundAccount());
		if (account == NULL || !account->HasOutbound())
			return B_ERROR;
	}
	BString address = header_value(account->ReturnAddress());
	if (address.IsEmpty())
		return B_ERROR;
	BString from;
	BString name = header_value(account->RealName());
	name.ReplaceAll("\"", "'");
	if (name.IsEmpty())
		from = address;
	else
		from << "\"" << header_text(name) << "\" <" << address << ">";

	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	char date[64];
	strftime(date, sizeof(date), "%a, %d %b %Y %H:%M:%S %z", &local);
	BString domain(address);
	int32 at = domain.FindLast('@');
	domain.Remove(0, at >= 0 ? at + 1 : 0);
	if (domain.IsEmpty())
		domain = "localhost";
	BString id;
	id << "<" << (int64)now << "." << (int64)system_time() << ".receipt@"
		<< domain << ">";
	BString boundary;
	boundary << "receipt-" << (int64)system_time();

	BString subject(B_TRANSLATE("Read: %subject%"));
	subject.ReplaceFirst("%subject%", header_value(mail.Subject()));

	BString when;
	time_t sent = mail.Date();
	if (sent > 0) {
		struct tm then;
		localtime_r(&sent, &then);
		char text[64];
		strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &then);
		when = text;
	}
	BString human(B_TRANSLATE("This is a read receipt for the message "
		"\"%subject%\" that you sent on %date% to %to%.\n\nIt was shown on "
		"the screen of the person it went to. That does not say it was read "
		"or understood."));
	human.ReplaceFirst("%subject%", header_value(mail.Subject()));
	human.ReplaceFirst("%date%", when);
	human.ReplaceFirst("%to%", address);
	human.ReplaceAll("\n", kLineEnd);

	BString text;
	text << "From: " << from << kLineEnd
		<< "To: " << notifyTo << kLineEnd
		<< "Subject: " << header_text(subject) << kLineEnd
		<< "Date: " << date << kLineEnd
		<< "Message-ID: " << id << kLineEnd;
	if (!messageID.IsEmpty())
		text << "In-Reply-To: " << messageID << kLineEnd;
	if (automatic)
		text << "Auto-Submitted: auto-replied" << kLineEnd;
	text << "MIME-Version: 1.0" << kLineEnd
		<< "Content-Type: multipart/report; "
			"report-type=disposition-notification; boundary=\"" << boundary
			<< "\"" << kLineEnd
		<< kLineEnd
		<< "--" << boundary << kLineEnd
		<< "Content-Type: text/plain; charset=UTF-8" << kLineEnd
		<< "Content-Transfer-Encoding: 8bit" << kLineEnd
		<< kLineEnd
		<< human << kLineEnd
		<< kLineEnd
		<< "--" << boundary << kLineEnd
		<< "Content-Type: message/disposition-notification" << kLineEnd
		<< kLineEnd
		<< "Reporting-UA: Sendan; R5 Operating System" << kLineEnd
		<< "Final-Recipient: rfc822;" << address << kLineEnd;
	if (!messageID.IsEmpty())
		text << "Original-Message-ID: " << messageID << kLineEnd;
	text << "Disposition: " << (automatic
			? "automatic-action/MDN-sent-automatically"
			: "manual-action/MDN-sent-manually")
		<< "; displayed" << kLineEnd
		<< kLineEnd
		<< "--" << boundary << "--" << kLineEnd;

	BDirectory outbox;
	status = sendan_outbox_directory(account, &outbox);
	if (status != B_OK)
		return status;
	BString fileName("Read receipt ");
	fileName << (int64)system_time();
	BFile file(&outbox, fileName.String(),
		B_WRITE_ONLY | B_CREATE_FILE | B_FAIL_IF_EXISTS);
	if ((status = file.InitCheck()) != B_OK)
		return status;
	file.SetPermissions(0600);
	BEntry entry(&outbox, fileName.String());
	if (file.Write(text.String(), text.Length()) != text.Length()) {
		entry.Remove();
		return B_IO_ERROR;
	}
	// The attributes the mail daemon and the SMTP add-on read
	// (BEmailMessage::RenderToRFC822()); the flags last, as there.
	BNodeInfo(&file).SetType(B_MAIL_TYPE);
	BString recipient = bare_address(notifyTo);
	file.WriteAttrString(B_MAIL_ATTR_RECIPIENTS, &recipient);
	file.WriteAttrString(B_MAIL_ATTR_TO, &notifyTo);
	file.WriteAttrString(B_MAIL_ATTR_SUBJECT, &subject);
	file.WriteAttrString(B_MAIL_ATTR_FROM, &from);
	BString value("Pending");
	file.WriteAttrString(B_MAIL_ATTR_STATUS, &value);
	value = "1.0";
	file.WriteAttrString(B_MAIL_ATTR_MIME, &value);
	file.WriteAttr(B_MAIL_ATTR_WHEN, B_TIME_TYPE, 0, &now, sizeof(now));
	int32 id32 = account->AccountID();
	file.WriteAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &id32,
		sizeof(id32));
	int32 flags = B_MAIL_PENDING | B_MAIL_SAVE;
	file.WriteAttr(B_MAIL_ATTR_FLAGS, B_INT32_TYPE, 0, &flags, sizeof(flags));
	file.Unset();

	BMessenger daemon(B_MAIL_DAEMON_SIGNATURE);
	if (daemon.IsValid()) {
		BPath path;
		entry.GetPath(&path);
		BMessage send(BPrivate::kMsgSendMessages);
		send.AddInt32("account", id32);
		send.AddString("message_path", path.Path());
		daemon.SendMessage(&send);
	}
	return B_OK;
}

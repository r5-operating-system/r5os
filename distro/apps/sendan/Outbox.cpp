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
#include <DateTimeFormat.h>
#include <Directory.h>
#include <E-mail.h>
#include <File.h>
#include <FindDirectory.h>
#include <MailAttachment.h>
#include <MailContainer.h>
#include <MailMessage.h>
#include <MailSettings.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <OS.h>
#include <Path.h>
#include <String.h>

#include <MailPrivate.h>
#include <mail_encoding.h>
#include <mail_util.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <utility>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Outbox"


static const char* kLineEnd = "\r\n";


bool
sendan_can_send(BMailAccountSettings* account)
{
	return account != NULL && account->HasOutbound()
		&& account->IsOutboundEnabled();
}


BMailAccountSettings*
sendan_outbound_account(BMailAccounts& accounts, int32 id)
{
	BMailAccountSettings* account = accounts.AccountByID(id);
	if (sendan_can_send(account))
		return account;
	account = accounts.AccountByID(BMailSettings().DefaultOutboundAccount());
	return sendan_can_send(account) ? account : NULL;
}


status_t
sendan_outbox_directory(const BMailAccountSettings* account,
	BDirectory* directory)
{
	BPath out;
	if (find_directory(B_USER_DIRECTORY, &out) != B_OK
		|| out.Append("mail/out") != B_OK)
		return B_ERROR;
	BString path;
	if (account == NULL
		|| account->OutboundSettings().FindString("path", &path) != B_OK
		|| path.IsEmpty())
		path = out.Path();

	// The outbox holds mail: only its owner reads it. Only a folder made
	// here, or the default ~/mail/out, is made 0700: an account's path may
	// name a folder of the person's own, such as the Desktop, whose mode
	// is theirs (lead review F8, 11 Dec 2026). create_directory() returns
	// B_OK for a folder that exists, so that is looked at first.
	bool existed = BEntry(path.String()).Exists();
	status_t status = create_directory(path.String(), 0700);
	if (status != B_OK)
		return status;
	if (!existed || BPath(path.String()) == out)
		chmod(path.String(), 0700);
	return directory->SetTo(path.String());
}


status_t
sendan_create_private_file(const BDirectory& directory, const char* name,
	BFile* file)
{
	// Made 0600 at once, never through a link, and only when it is new: a
	// file that is made first and closed down after is readable for a
	// moment (code review P6, Dec 2026).
	BPath path;
	status_t status = path.SetTo(&directory, name);
	if (status != B_OK)
		return status;
	int fd = open(path.Path(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,
		0600);
	if (fd < 0)
		return errno;
	close(fd);
	status = file->SetTo(path.Path(), B_READ_WRITE);
	if (status != B_OK)
		BEntry(path.Path()).Remove();
	return status;
}


BString
sendan_fill_codes(const char* text, int32 count, const char* const codes[],
	const char* const values[])
{
	// One pass from left to right: a value is never searched for codes
	// again, so "%date%" in a subject stays as it is (code review W7).
	BString result;
	if (text == NULL)
		return result;
	const char* at = text;
	while (*at != '\0') {
		bool replaced = false;
		for (int32 i = 0; i < count; i++) {
			size_t length = strlen(codes[i]);
			if (length > 0 && strncmp(at, codes[i], length) == 0) {
				result << (values[i] != NULL ? values[i] : "");
				at += length;
				replaced = true;
				break;
			}
		}
		if (!replaced) {
			result.Append(at, 1);
			at++;
		}
	}
	return result;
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


// The address of a header field, in lower case, with libmail's parser.
static BString
bare_address(const char* text)
{
	BString address(text);
	extract_address(address);
	address.Trim();
	return address;
}


// A header text: ASCII as it is, anything else as RFC 2047 words, which
// libmail keeps under 75 characters each (RFC 2047, section 2).
static BString
header_text(const BString& text)
{
	bool ascii = true;
	for (int32 i = 0; i < text.Length(); i++) {
		if ((uint8)text.ByteAt(i) >= 128) {
			ascii = false;
			break;
		}
	}
	if (ascii)
		return text;
	ssize_t length = text.Length();
	char* buffer = (char*)malloc(length + 1);
	if (buffer == NULL)
		return text;
	memcpy(buffer, text.String(), length + 1);
	length = utf8_to_rfc2047(&buffer, length, B_MAIL_UTF8_CONVERSION,
		base64);
	BString encoded;
	if (length >= 0)
		encoded.SetTo(buffer, length);
	else
		encoded = text;
	free(buffer);
	return encoded;
}


/*!	\a text, whose lines end in CRLF, as a quoted-printable body (RFC 2045,
	6.7): 8-bit bytes, '=' and a space or tab at the end of a line are
	encoded, and a line longer than 76 characters gets a soft line break.
	libmail's encode_qp() makes no soft line breaks. A body in 7 bits needs
	no 8BITMIME from the server (lead review F5, 11 Dec 2026).
*/
static BString
encode_quoted_printable_lines(const BString& text)
{
	static const char kHex[] = "0123456789ABCDEF";
	BString encoded;
	int32 column = 0;
	const uint8* bytes = (const uint8*)text.String();
	int32 length = text.Length();
	for (int32 i = 0; i < length; i++) {
		if (bytes[i] == '\r' && i + 1 < length && bytes[i + 1] == '\n') {
			encoded << "\r\n";
			column = 0;
			i++;
			continue;
		}
		bool lineEnd = i + 1 == length
			|| (bytes[i + 1] == '\r' && i + 2 < length
				&& bytes[i + 2] == '\n');
		char piece[4];
		bool encode = bytes[i] >= 127 || bytes[i] == '='
			|| (bytes[i] < 32 && bytes[i] != '\t')
			|| ((bytes[i] == ' ' || bytes[i] == '\t') && lineEnd);
		int32 pieceLength = 1;
		if (encode) {
			piece[0] = '=';
			piece[1] = kHex[bytes[i] >> 4];
			piece[2] = kHex[bytes[i] & 0x0f];
			pieceLength = 3;
		} else
			piece[0] = (char)bytes[i];
		piece[pieceLength] = '\0';
		// 75 characters and the "=" of the soft line break.
		if (column + pieceLength > 75) {
			encoded << "=\r\n";
			column = 0;
		}
		encoded << piece;
		column += pieceLength;
	}
	return encoded;
}


// "Name: value" folded at 78 characters, with its CRLF (RFC 5322, 2.2.3).
static BString
header_line(const char* name, const BString& value)
{
	BString line(name);
	line << ": " << value;
	FoldLineAtWhiteSpaceAndAddCRLF(line);
	return line;
}


// The date as RFC 5322, 3.3 writes it: English names, whatever the locale.
static BString
rfc5322_date(time_t when)
{
	static const char* kDays[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri",
		"Sat" };
	static const char* kMonths[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
		"Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	struct tm local;
	localtime_r(&when, &local);
	long offset = local.tm_gmtoff / 60;
	char sign = offset < 0 ? '-' : '+';
	if (offset < 0)
		offset = -offset;
	char text[64];
	snprintf(text, sizeof(text), "%s, %02d %s %04d %02d:%02d:%02d %c%02ld%02ld",
		kDays[local.tm_wday % 7], local.tm_mday, kMonths[local.tm_mon % 12],
		local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec, sign,
		offset / 60, offset % 60);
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
	BMailAccountSettings* account
		= sendan_outbound_account(accounts, accountID);
	if (account == NULL)
		return B_ERROR;
	BString address = bare_address(header_value(account->ReturnAddress()));
	if (address.IsEmpty())
		return B_ERROR;
	BString recipient = bare_address(notifyTo);
	if (recipient.IsEmpty())
		return B_BAD_VALUE;
	// The name in quotes only when it is ASCII: an RFC 2047 word may not
	// stand in quotes (RFC 2047, section 5).
	BString from;
	BString name = header_value(account->RealName());
	if (name.IsEmpty())
		from = address;
	else {
		BString shown = header_text(name);
		if (shown == name) {
			shown.CharacterEscape("\"\\", '\\');
			from << "\"" << shown << "\" <" << address << ">";
		} else
			from << shown << " <" << address << ">";
	}

	time_t now = time(NULL);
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

	BString originalSubject = header_value(mail.Subject());
	const char* subjectCodes[] = { "%subject%" };
	const char* subjectValues[] = { originalSubject.String() };
	BString subject = sendan_fill_codes(B_TRANSLATE("Read: %subject%"), 1,
		subjectCodes, subjectValues);

	BString when;
	time_t sent = mail.Date();
	if (sent > 0) {
		// As the person's Locale shows a date and a time, 12- or 24-hour,
		// like the rest of the receipt text, which is in their language
		// too (issue #5221).
		BDateTimeFormat format;
		if (format.Format(when, sent, B_SHORT_DATE_FORMAT,
				B_SHORT_TIME_FORMAT) != B_OK) {
			when.Truncate(0);
		}
	}
	const char* codes[] = { "%subject%", "%date%", "%to%" };
	const char* values[] = { originalSubject.String(), when.String(),
		address.String() };
	BString human = sendan_fill_codes(B_TRANSLATE("This is a read receipt "
		"for the message \"%subject%\" that you sent on %date% to %to%.\n\n"
		"It was shown on the screen of the person it went to. That does not "
		"say it was read or understood."), 3, codes, values);
	human.ReplaceAll("\n", kLineEnd);

	BString text;
	text << header_line("From", from)
		<< header_line("To", header_text(notifyTo))
		<< header_line("Subject", header_text(subject))
		<< "Date: " << rfc5322_date(now) << kLineEnd
		<< "Message-ID: " << id << kLineEnd;
	if (!messageID.IsEmpty())
		text << header_line("In-Reply-To", messageID);
	if (automatic)
		text << "Auto-Submitted: auto-replied" << kLineEnd;
	text << "MIME-Version: 1.0" << kLineEnd
		<< "Content-Type: multipart/report; "
			"report-type=disposition-notification; boundary=\"" << boundary
			<< "\"" << kLineEnd
		<< kLineEnd
		<< "--" << boundary << kLineEnd
		<< "Content-Type: text/plain; charset=UTF-8" << kLineEnd
		<< "Content-Transfer-Encoding: quoted-printable" << kLineEnd
		<< kLineEnd
		<< encode_quoted_printable_lines(human) << kLineEnd
		<< kLineEnd
		<< "--" << boundary << kLineEnd
		<< "Content-Type: message/disposition-notification" << kLineEnd
		<< kLineEnd
		<< "Reporting-UA: Sendan; R5 Operating System" << kLineEnd
		<< "Final-Recipient: rfc822;" << address << kLineEnd;
	if (!messageID.IsEmpty())
		text << header_line("Original-Message-ID", messageID);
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
	BFile file;
	status = sendan_create_private_file(outbox, fileName.String(), &file);
	if (status != B_OK)
		return status;
	BEntry entry(&outbox, fileName.String());
	if (file.Write(text.String(), text.Length()) != text.Length()) {
		entry.Remove();
		return B_IO_ERROR;
	}
	// The attributes the mail daemon and the SMTP add-on read
	// (BEmailMessage::RenderToRFC822()); the flags last, as there. Each is
	// checked: a receipt without them is never sent.
	BString recipientAttribute;
	recipientAttribute << "<" << recipient << ">";
	BString pending("Pending");
	BString mime("1.0");
	int32 id32 = account->AccountID();
	int32 flags = B_MAIL_PENDING | B_MAIL_SAVE;
	if (BNodeInfo(&file).SetType(B_MAIL_TYPE) != B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_RECIPIENTS, &recipientAttribute)
			!= B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_TO, &notifyTo) != B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_SUBJECT, &subject) != B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_FROM, &from) != B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_STATUS, &pending) != B_OK
		|| file.WriteAttrString(B_MAIL_ATTR_MIME, &mime) != B_OK
		|| file.WriteAttr(B_MAIL_ATTR_WHEN, B_TIME_TYPE, 0, &now,
			sizeof(now)) != (ssize_t)sizeof(now)
		|| file.WriteAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &id32,
			sizeof(id32)) != (ssize_t)sizeof(id32)
		|| file.Sync() != B_OK
		|| file.WriteAttr(B_MAIL_ATTR_FLAGS, B_INT32_TYPE, 0, &flags,
			sizeof(flags)) != (ssize_t)sizeof(flags)) {
		file.Unset();
		entry.Remove();
		return B_IO_ERROR;
	}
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


void
sendan_get_attachments(BEmailMessage& mail,
	BObjectList<BMailAttachment>& list, BTextMailComponent** html)
{
	if (html != NULL)
		*html = NULL;
	// Every part that is not the text, also inside a multipart part (Haiku
	// Mail's TTextView::Reader::ParseMail() walks the same tree). The parts
	// are not decoded here, and a hostile message cannot make the walk
	// endless: at most kMaxDepth levels and kMaxParts parts (code review
	// S10, Dec 2026).
	static const int32 kMaxDepth = 8;
	static const int32 kMaxParts = 256;
	BMailComponent* body = mail.Body();
	std::vector<std::pair<BMailContainer*, int32> > containers;
	containers.push_back(std::make_pair((BMailContainer*)&mail, 0));
	int32 parts = 0;
	for (size_t next = 0; next < containers.size(); next++) {
		BMailContainer* container = containers[next].first;
		int32 depth = containers[next].second;
		for (int32 index = 0; index < container->CountComponents(); index++) {
			if (++parts > kMaxParts)
				return;
			BMailComponent* component = container->GetComponent(index, false);
			if (component == NULL)
				continue;
			BTextMailComponent* text
				= dynamic_cast<BTextMailComponent*>(component);
			BMimeType type;
			if (html != NULL && *html == NULL && text != NULL
				&& text->MIMEType(&type) == B_OK && type == "text/html") {
				*html = text;
			}
			if (component == body)
				continue;
			BMailContainer* inner = dynamic_cast<BMailContainer*>(component);
			if (inner != NULL) {
				if (depth + 1 < kMaxDepth)
					containers.push_back(std::make_pair(inner, depth + 1));
				continue;
			}
			BMailAttachment* attachment
				= dynamic_cast<BMailAttachment*>(component);
			if (attachment != NULL)
				list.AddItem(attachment);
		}
	}
}

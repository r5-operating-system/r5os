/*
 * Copyright 2007-2015, Haiku, Inc. All rights reserved.
 * Copyright 2001-2002 Dr. Zoidberg Enterprises. All rights reserved.
 * Copyright 2011, Clemens Zeidler <haiku@clemens-zeidler.de>
 *
 * Distributed under the terms of the MIT License.
 */


//!	Implementation of the SMTP protocol


#include "SMTP.h"

#include <map>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <strings.h>
// SPDX-SnippetEnd
#include <sys/time.h>
#include <unistd.h>

#include <Alert.h>
#include <Catalog.h>
#include <DataIO.h>
#include <Entry.h>
#include <File.h>
#include <MenuField.h>
#include <Message.h>
#include <Path.h>
#include <Socket.h>
#include <SecureSocket.h>
#include <TextControl.h>

#include <crypt.h>
#include <mail_encoding.h>
#include <MailSettings.h>
#include <NodeMessage.h>
#include <ProtocolConfigView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OnlineAccounts.h>
#include <R5Security.h>
#include <StartTLSSocket.h>
#include <E-mail.h>
#include <mail_util.h>
// SPDX-SnippetEnd

#include "md5.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "smtp"


#define CRLF "\r\n"
#define SMTP_RESPONSE_SIZE 8192
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The longest reply taken from a server (code review S8, Dec 2026).
static const int32 kMaxResponseLength = 64 * 1024;
// SPDX-SnippetEnd

//#define DEBUG
#ifdef DEBUG
#	define D(x) x
#	define bug printf
#else
#	define D(x) ;
#endif


// Authentication types recognized. Not all methods are implemented.
enum AuthType {
	LOGIN		= 1,
	PLAIN		= 1 << 2,
	CRAM_MD5	= 1 << 3,
	DIGEST_MD5	= 1 << 4
};


using namespace std;

/*
** Function: md5_hmac
** taken from the file rfc2104.txt
** written by Martin Schaaf <mascha@ma-scha.de>
*/
void
MD5Hmac(unsigned char *digest, const unsigned char* text, int text_len,
	const unsigned char* key, int key_len)
{
	MD5_CTX context;
	unsigned char k_ipad[64];
		// inner padding - key XORd with ipad
	unsigned char k_opad[64];
		// outer padding - key XORd with opad
	int i;

	/* start out by storing key in pads */
	memset(k_ipad, 0, sizeof k_ipad);
	memset(k_opad, 0, sizeof k_opad);
	if (key_len > 64) {
		/* if key is longer than 64 bytes reset it to key=MD5(key) */
		MD5_CTX tctx;

		MD5_Init(&tctx);
		MD5_Update(&tctx, (unsigned char*)key, key_len);
		MD5_Final(k_ipad, &tctx);
		MD5_Final(k_opad, &tctx);
	} else {
		memcpy(k_ipad, key, key_len);
		memcpy(k_opad, key, key_len);
	}

	/*
	 * the HMAC_MD5 transform looks like:
	 *
	 * MD5(K XOR opad, MD5(K XOR ipad, text))
	 *
	 * where K is an n byte key
	 * ipad is the byte 0x36 repeated 64 times
	 * opad is the byte 0x5c repeated 64 times
	 * and text is the data being protected
	 */

	/* XOR key with ipad and opad values */
	for (i = 0; i < 64; i++) {
		k_ipad[i] ^= 0x36;
		k_opad[i] ^= 0x5c;
	}

	/*
	 * perform inner MD5
	 */
	MD5_Init(&context);		      /* init context for 1st
					       * pass */
	MD5_Update(&context, k_ipad, 64);     /* start with inner pad */
	MD5_Update(&context, (unsigned char*)text, text_len); /* then text of datagram */
	MD5_Final(digest, &context);	      /* finish up 1st pass */
	/*
	 * perform outer MD5
	 */
	MD5_Init(&context);		      /* init context for 2nd
					       * pass */
	MD5_Update(&context, k_opad, 64);     /* start with outer pad */
	MD5_Update(&context, digest, 16);     /* then results of 1st
					       * hash */
	MD5_Final(digest, &context);	      /* finish up 2nd pass */
}


void
MD5HexHmac(char *hexdigest, const unsigned char* text, int text_len,
	const unsigned char* key, int key_len)
{
	unsigned char digest[16];
	int i;
	unsigned char c;

	MD5Hmac(digest, text, text_len, key, key_len);
  	for (i = 0;  i < 16;  i++) {
  		c = digest[i];
		*hexdigest++ = (c > 0x9F ? 'a'-10 : '0')+(c>>4);
		*hexdigest++ = ((c&0x0F) > 9 ? 'a'-10 : '0')+(c&0x0F);
  	}
  	*hexdigest = '\0';
}


/*
** Function: MD5Sum
** generates an MD5-sum from the given string
*/
void
MD5Sum (char* sum, unsigned char *text, int text_len) {
	MD5_CTX context;
	MD5_Init(&context);
	MD5_Update(&context, text, text_len);
	MD5_Final((unsigned char*)sum, &context);
	sum[16] = '\0';
}

/*
** Function: MD5Digest
** generates an MD5-digest from the given string
*/
void MD5Digest (char* hexdigest, unsigned char *text, int text_len) {
	int i;
	unsigned char digest[17];
	unsigned char c;

	MD5Sum((char*)digest, text, text_len);

  	for (i = 0;  i < 16;  i++) {
  		c = digest[i];
		*hexdigest++ = (c > 0x9F ? 'a'-10 : '0')+(c>>4);
		*hexdigest++ = ((c&0x0F) > 9 ? 'a'-10 : '0')+(c&0x0F);
  	}
  	*hexdigest = '\0';
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! Whether the EHLO reply \a reply lists the extension \a name (RFC 5321).
static bool
has_extension(const BString& reply, const char* name)
{
	int32 nameLength = strlen(name);
	int32 start = 0;
	while (start < reply.Length()) {
		int32 end = reply.FindFirst(CRLF, start);
		if (end < 0)
			end = reply.Length();
		// "250-NAME ..." or "250 NAME ..."
		if (end - start >= 4 + nameLength
			&& strncasecmp(reply.String() + start + 4, name, nameLength) == 0
			&& (end - start == 4 + nameLength
				|| reply[start + 4 + nameLength] == ' ')) {
			return true;
		}
		start = end + 2;
	}
	return false;
}


/*!	Wipes a string that held a password or a value made from one. Only for
	a string that alone holds its buffer and was never grown: BString is
	copy-on-write, and a grown string freed its earlier buffer unwiped
	(lead review F3, 11 Dec 2026). A secret that is put together goes in a
	BSecureBuffer.
*/
static void
wipe_string(BString& text)
{
	int32 length = text.Length();
	if (length <= 0)
		return;
	BSecurityKit::BSecureBuffer::WipeMemory(text.LockBuffer(length), length);
	text.UnlockBuffer(0);
}


/*!	The address of \a field ("Name" <address>, or the address alone) for
	MAIL FROM and RCPT TO: no line break, control character or angle
	bracket can reach the command (code review S3, W6, Dec 2026).
*/
static bool
smtp_address(const char* field, BString& address)
{
	address = field;
	extract_address(address);
	address.Trim();
	if (address.IsEmpty())
		return false;
	for (int32 i = 0; i < address.Length(); i++) {
		uint8 c = (uint8)address.ByteAt(i);
		if (c < 0x20 || c == 0x7f || c == '<' || c == '>')
			return false;
	}
	return true;
}
// SPDX-SnippetEnd


/*
** Function: SplitChallengeIntoMap
** splits a challenge-string into the given map (see RFC-2831)
*/
// :
static bool
SplitChallengeIntoMap(BString str, map<BString,BString>& m)
{
	m.clear();
	const char* key;
	const char* val;
	char* s = (char*)str.String();
	while(*s != 0) {
		while(isspace(*s))
			s++;
		key = s;
		while(isalpha(*s))
			s++;
		if (*s != '=')
			return false;
		*s++ = '\0';
		while(isspace(*s))
			s++;
		if (*s=='"') {
			val = ++s;
			while(*s!='"') {
				if (*s == 0)
					return false;
				s++;
			}
			*s++ = '\0';
		} else {
			val = s;
			while(*s!=0 && *s!=',' && !isspace(*s))
				s++;
			if (*s != 0)
				*s++ = '\0';
		}
		m[key] = val;
		while(isspace(*s))
			s++;
		if (*s != ',')
			return false;
		s++;
	}
	return true;
}


// #pragma mark -


SMTPProtocol::SMTPProtocol(const BMailAccountSettings& settings)
	:
	BOutboundMailProtocol("SMTP", settings),
	fAuthType(0)
{
	fSettingsMessage = settings.OutboundSettings();
}


SMTPProtocol::~SMTPProtocol()
{
}


status_t
SMTPProtocol::Connect()
{
	BString errorMessage;
	int32 authMethod = fSettingsMessage.FindInt32("auth_method");

	status_t status = B_ERROR;

	if (authMethod == 2) {
		// POP3 authentication is handled here instead of SMTPProtocol::Login()
		// because some servers obviously don't like establishing the connection
		// to the SMTP server first...
		status_t status = _POP3Authentication();
		if (status < B_OK) {
			errorMessage << B_TRANSLATE("POP3 authentication failed. The "
				"server said:\n") << fLog;
			ShowError(errorMessage.String());
			return status;
		}
	}

	status = Open(fSettingsMessage.FindString("server"),
		fSettingsMessage.FindInt32("port"), authMethod == 1);
	if (status < B_OK) {
		errorMessage << B_TRANSLATE("Error while opening connection to %serv");
		errorMessage.ReplaceFirst("%serv",
			fSettingsMessage.FindString("server"));

		if (fSettingsMessage.FindInt32("port") > 0)
			errorMessage << ":" << fSettingsMessage.FindInt32("port");

		if (fLog.Length() > 0)
			errorMessage << B_TRANSLATE(". The server says:\n") << fLog;
		else {
			errorMessage << ". " << strerror(status);
		}

		ShowError(errorMessage.String());

		return status;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// An account added in Settings > Online accounts keeps its password in
	// the key store, not in these settings (docs/design/MAIL.md).
	const char* onlineAccount
		= fSettingsMessage.GetString("online account", NULL);
	if (onlineAccount != NULL) {
		BString password;
		status = r5_online_get_password(onlineAccount, B_ONLINE_SERVICE_MAIL,
			&password);
		if (status == B_OK) {
			status = Login(fSettingsMessage.FindString("username"),
				password.String());
		}
		int32 length = password.Length();
		if (length > 0) {
			BSecurityKit::BSecureBuffer::WipeMemory(
				password.LockBuffer(length), length);
			password.UnlockBuffer(0);
		}
	} else {
// SPDX-SnippetEnd
	const char* password = get_passwd(&fSettingsMessage, "cpasswd");
	status = Login(fSettingsMessage.FindString("username"), password);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (password != NULL) {
		BSecurityKit::BSecureBuffer::WipeMemory((void*)password,
			strlen(password));
	}
// SPDX-SnippetEnd
	delete[] password;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	}
// SPDX-SnippetEnd

	if (status != B_OK) {
		errorMessage << B_TRANSLATE("Error while logging in to %serv")
			<< B_TRANSLATE(". The server said:\n") << fLog;
		errorMessage.ReplaceFirst("%serv",
			fSettingsMessage.FindString("server"));
		ShowError(errorMessage.String());

		Close();
		return status;
	}
	return B_OK;
}


void
SMTPProtocol::Disconnect()
{
	Close();
}


//! Process EMail to be sent
status_t
SMTPProtocol::HandleSendMessages(const BMessage& message, off_t totalBytes)
{
	type_code type;
	int32 count;
	status_t status = message.GetInfo("ref", &type, &count);
	if (status != B_OK)
		return status;

	// TODO: sort out already sent messages -- the request could
	// be issued while we're busy sending them already

	SetTotalItems(count);
	SetTotalItemsSize(totalBytes);

	status = Connect();
	if (status != B_OK)
		return status;

	entry_ref ref;
	for (int32 i = 0; message.FindRef("ref", i++, &ref) == B_OK;) {
		status = _SendMessage(ref);
		if (status != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BString error(B_TRANSLATE("An error occurred while sending the "
				"message %name (%error):\n"));
			error.ReplaceFirst("%name", ref.name);
			error.ReplaceFirst("%error", strerror(status));
			error << fLog;
// SPDX-SnippetEnd
			ShowError(error.String());

			ResetProgress();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A message the server refuses must not keep the ones after it in
			// the outbox: RSET makes the server forget it (RFC 5321, 4.1.1.5).
			// Not after another error: the connection can be gone then, or
			// stand in the middle of the message's text.
			if ((status != B_ERROR && status != B_BAD_VALUE)
				|| SendCommand("RSET" CRLF) != B_OK)
				break;
			// SPDX-SnippetEnd
		}
	}

	Disconnect();
	return B_ERROR;
}


//! Opens connection to server
status_t
SMTPProtocol::Open(const char *address, int port, bool esmtp)
{
	ReportProgress(0, 0, B_TRANSLATE("Connecting to server" B_UTF8_ELLIPSIS));

	use_ssl = (fSettingsMessage.FindInt32("flavor") == 1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Flavor 2: STARTTLS on the submission port (RFC 3207, RFC 6409).
	bool useStartTLS = (fSettingsMessage.FindInt32("flavor") == 2);

	if (port <= 0)
		port = use_ssl ? 465 : useStartTLS ? 587 : 25;
// SPDX-SnippetEnd

	BNetworkAddress addr(address);
	if (addr.InitCheck() != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BString str(B_TRANSLATE("Invalid network address for SMTP server: "
			"%error"));
		str.ReplaceFirst("%error", strerror(addr.InitCheck()));
// SPDX-SnippetEnd
		ShowError(str.String());
		return addr.InitCheck();
	}
		
	if (addr.Port() == 0)
		addr.SetPort(port);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BStartTLSSocket* startTLS = NULL;
	if (useStartTLS)
		fSocket = startTLS = new(std::nothrow) BStartTLSSocket;
	else if (use_ssl)
// SPDX-SnippetEnd
		fSocket = new(std::nothrow) BSecureSocket;
	else
		fSocket = new(std::nothrow) BSocket;
	
	if (!fSocket)
		return B_NO_MEMORY;
	
	if (fSocket->Connect(addr) != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BString error(B_TRANSLATE("Could not connect to SMTP server "
			"%server:%port"));
		error.ReplaceFirst("%server", fSettingsMessage.FindString("server"));
		BString port;
		port << addr.Port();
		error.ReplaceFirst("%port", port);
// SPDX-SnippetEnd
		ShowError(error.String());
		delete fSocket;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fSocket = NULL;
// SPDX-SnippetEnd
		return B_ERROR;
	}

	BString line;
	ReceiveResponse(line);

	char localhost[255];
	gethostname(localhost, 255);

	if (localhost[0] == 0)
		strcpy(localhost, "namethisbebox");

	char *cmd = new char[::strlen(localhost)+8];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// STARTTLS is an ESMTP extension: it needs EHLO.
	if (!esmtp && startTLS == NULL)
// SPDX-SnippetEnd
		::sprintf(cmd,"HELO %s" CRLF, localhost);
	else
		::sprintf(cmd,"EHLO %s" CRLF, localhost);

	if (SendCommand(cmd) != B_OK) {
		delete[] cmd;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		delete fSocket;
		fSocket = NULL;
// SPDX-SnippetEnd
		return B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (startTLS != NULL) {
		// RFC 3207: only when the server offers it, and then EHLO again
		// over TLS, forgetting what it said in the clear. No fallback to
		// sending in the clear.
		status_t status = B_OK;
		if (!has_extension(fLog, "STARTTLS")) {
			fLog = B_TRANSLATE("The server does not offer STARTTLS.");
			status = B_NOT_SUPPORTED;
		} else if (SendCommand("STARTTLS" CRLF) != B_OK
			|| atol(fLog.String()) != 220) {
			// fLog has the server's answer.
			status = B_ERROR;
		} else if (fLog.FindFirst(CRLF) + 2 != fLog.Length()) {
			// Anything after the 220 line came in the clear: refuse it.
			fLog = B_TRANSLATE("The server sent data before TLS started.");
			status = B_BAD_DATA;
		} else {
			status = startTLS->StartTLS();
			if (status != B_OK) {
				fLog = B_TRANSLATE("TLS could not start: ");
				fLog << strerror(status);
			}
		}
		if (status == B_OK) {
			fAuthType = 0;
			if (SendCommand(cmd) != B_OK)
				status = B_ERROR;
		}
		if (status != B_OK) {
			delete[] cmd;
			delete fSocket;
			fSocket = NULL;
			return status;
		}
	}
// SPDX-SnippetEnd

	delete[] cmd;

	// Check auth type
	if (esmtp) {
		const char *res = fLog.String();
		char *p;
		if ((p = ::strstr(res, "250-AUTH")) != NULL
				|| (p = ::strstr(res, "250 AUTH")) != NULL) {
			if(::strstr(p, "LOGIN"))
				fAuthType |= LOGIN;
			if(::strstr(p, "PLAIN"))
				fAuthType |= PLAIN;
			if(::strstr(p, "CRAM-MD5"))
				fAuthType |= CRAM_MD5;
			if(::strstr(p, "DIGEST-MD5")) {
				fAuthType |= DIGEST_MD5;
				fServerName = address;
			}
		}
	}
	return B_OK;
}


status_t
SMTPProtocol::_SendMessage(const entry_ref& ref)
{
	// open read write to be able to manipulate in MessageReadyToSend hook
	BFile file(&ref, B_READ_WRITE);
	status_t status = file.InitCheck();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A second request for the same message can be queued while it is
	// sent (a check, or another message to send later): it is sent once.
	// Once sent it is no longer pending, or no longer in the outbox (code
	// review L5, Dec 2026).
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;
	if (status != B_OK)
		return status;
	int32 flags = 0;
	if (file.ReadAttr(B_MAIL_ATTR_FLAGS, B_INT32_TYPE, 0, &flags,
			sizeof(flags)) != (ssize_t)sizeof(flags)
		|| (flags & B_MAIL_PENDING) == 0)
		return B_OK;
// SPDX-SnippetEnd

	BMessage header;
	file >> header;

	const char *from = header.FindString("MAIL:from");
	const char *to = header.FindString("MAIL:recipients");
	if (to == NULL)
		to = header.FindString("MAIL:to");

	if (to == NULL || from == NULL) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fLog = B_TRANSLATE("Invalid message headers");
// SPDX-SnippetEnd
		return B_ERROR;
	}

	NotifyMessageReadyToSend(ref, file);
	status = Send(to, from, &file);
	if (status != B_OK)
		return status;
	NotifyMessageSent(ref, file);

	off_t size = 0;
	file.GetSize(&size);
	ReportProgress(size, 1);

	return B_OK;
}


status_t
SMTPProtocol::_POP3Authentication()
{
	const entry_ref& entry = fAccountSettings.InboundAddOnRef();
	if (strcmp(entry.name, "POP3") != 0)
		return B_ERROR;

	status_t (*pop3_smtp_auth)(const BMailAccountSettings&);

	BPath path(&entry);
	image_id image = load_add_on(path.Path());
	if (image < 0)
		return B_ERROR;
	if (get_image_symbol(image, "pop3_smtp_auth",
			B_SYMBOL_TYPE_TEXT, (void **)&pop3_smtp_auth) != B_OK) {
		unload_add_on(image);
		image = -1;
		return B_ERROR;
	}
	status_t status = (*pop3_smtp_auth)(fAccountSettings);
	unload_add_on(image);
	return status;
}


status_t
SMTPProtocol::Login(const char *_login, const char *password)
{
	if (fAuthType == 0)
		return B_OK;

	const char *login = _login;
	char hex_digest[33];
	BString out;

	int32 loginlen = ::strlen(login);
	int32 passlen = ::strlen(password);

	if (fAuthType & DIGEST_MD5) {
		//******* DIGEST-MD5 Authentication ( tested. works fine [with Cyrus SASL] )
		// this implements only the subpart of DIGEST-MD5 which is
		// required for authentication to SMTP-servers. Integrity-
		// and confidentiality-protection are not implemented, as
		// they are provided by the use of OpenSSL.
		SendCommand("AUTH DIGEST-MD5" CRLF);
		const char *res = fLog.String();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// "334 " and the challenge after it (code review S8).
		if (fLog.Length() < 4 || strncmp(res, "334", 3) != 0)
			return B_ERROR;
// SPDX-SnippetEnd
		int32 baselen = ::strlen(&res[4]);
		char *base = new char[baselen+1];
		baselen = ::decode_base64(base, &res[4], baselen);
		base[baselen] = '\0';

		D(bug("base: %s\n", base));

		map<BString,BString> challengeMap;
		SplitChallengeIntoMap(base, challengeMap);

		delete[] base;

		BString rawResponse = BString("username=") << '"' << login << '"';
		rawResponse << ",realm=" << '"' << challengeMap["realm"] << '"';
		rawResponse << ",nonce=" << '"' << challengeMap["nonce"] << '"';
		rawResponse << ",nc=00000001";
		char temp[33];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The client nonce from the system's random source, not rand()
		// (code review P2, Dec 2026); no byte is 0.
		if (BSecurityKit::BRandom::Fill(temp, 32) != B_OK)
			return B_ERROR;
		for (int i = 0; i < 32; ++i)
			temp[i] = 1 + ((uint8)temp[i] % 254);
// SPDX-SnippetEnd
		temp[32] = '\0';
		BString rawCnonce(temp);
		BString cnonce;
		char* cnoncePtr = cnonce.LockBuffer(rawCnonce.Length()*2);
		baselen = ::encode_base64(cnoncePtr, rawCnonce.String(), rawCnonce.Length(), true /* headerMode */);
		cnoncePtr[baselen] = '\0';
		cnonce.UnlockBuffer(baselen);
		rawResponse << ",cnonce=" << '"' << cnonce << '"';
		rawResponse << ",qop=auth";
		BString digestUriValue	= BString("smtp/") << fServerName;
		rawResponse << ",digest-uri=" << '"' << digestUriValue << '"';
		char sum[17], hex_digest2[33];
		BString a1,a2,kd;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// user:realm:password, put together once in a buffer of its exact
		// size that is wiped (lead review F3).
		const BString& realm = challengeMap["realm"];
		size_t t1Length = loginlen + 1 + realm.Length() + 1 + passlen;
		BSecurityKit::BSecureBuffer t1;
		if (t1.Allocate(t1Length) != B_OK)
			return B_NO_MEMORY;
		uint8* t1Data = t1.Data();
		memcpy(t1Data, login, loginlen);
		t1Data[loginlen] = ':';
		memcpy(t1Data + loginlen + 1, realm.String(), realm.Length());
		t1Data[loginlen + 1 + realm.Length()] = ':';
		memcpy(t1Data + loginlen + 2 + realm.Length(), password, passlen);
		MD5Sum(sum, t1Data, t1Length);
// SPDX-SnippetEnd
		a1 << sum << ":" << challengeMap["nonce"] << ":" << cnonce;
		MD5Digest(hex_digest, (unsigned char*)a1.String(), a1.Length());
		a2 << "AUTHENTICATE:" << digestUriValue;
		MD5Digest(hex_digest2, (unsigned char*)a2.String(), a2.Length());
		kd << hex_digest << ':' << challengeMap["nonce"]
		   << ":" << "00000001" << ':' << cnonce << ':' << "auth"
		   << ':' << hex_digest2;
		MD5Digest(hex_digest, (unsigned char*)kd.String(), kd.Length());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		t1.Wipe();
		BSecurityKit::BSecureBuffer::WipeMemory(sum, sizeof(sum));
// SPDX-SnippetEnd

		rawResponse << ",response=" << hex_digest;
		BString postResponse;
		char *resp = postResponse.LockBuffer(rawResponse.Length() * 2 + 10);
		baselen = ::encode_base64(resp, rawResponse.String(), rawResponse.Length(), true /* headerMode */);
		resp[baselen] = 0;
		postResponse.UnlockBuffer();
		postResponse.Append(CRLF);

		SendCommand(postResponse.String());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		wipe_string(rawResponse);
		wipe_string(postResponse);
// SPDX-SnippetEnd

		res = fLog.String();
		if (atol(res) >= 500)
			return B_ERROR;
		// actually, we are supposed to check the rspauth sent back
		// by the SMTP-server, but that isn't strictly required,
		// so we skip that for now.
		SendCommand(CRLF);	// finish off authentication
		res = fLog.String();
		if (atol(res) == 235)
			return B_OK;
	}
	if (fAuthType & CRAM_MD5) {
		//******* CRAM-MD5 Authentication ( tested. works fine [with Cyrus SASL] )
		SendCommand("AUTH CRAM-MD5" CRLF);
		const char *res = fLog.String();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (fLog.Length() < 4 || strncmp(res, "334", 3) != 0)
			return B_ERROR;
// SPDX-SnippetEnd
		int32 baselen = ::strlen(&res[4]);
		char *base = new char[baselen+1];
		baselen = ::decode_base64(base, &res[4], baselen);
		base[baselen] = '\0';

		D(bug("base: %s\n", base));

		::MD5HexHmac(hex_digest, (const unsigned char *)base, (int)baselen,
			(const unsigned char *)password, (int)passlen);

		D(bug("%s\n%s\n", base, hex_digest));

		delete[] base;

		BString preResponse, postResponse;
		preResponse = login;
		preResponse << " " << hex_digest << CRLF;
		char *resp = postResponse.LockBuffer(preResponse.Length() * 2 + 10);
		baselen = ::encode_base64(resp, preResponse.String(), preResponse.Length(), true /* headerMode */);
		resp[baselen] = 0;
		postResponse.UnlockBuffer();
		postResponse.Append(CRLF);

		SendCommand(postResponse.String());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		wipe_string(preResponse);
		wipe_string(postResponse);
// SPDX-SnippetEnd

		res = fLog.String();
		if (atol(res) == 235)
			return B_OK;
	}
	if (fAuthType & LOGIN) {
		//******* LOGIN Authentication ( tested. works fine)
		ssize_t encodedsize; // required by our base64 implementation

		SendCommand("AUTH LOGIN" CRLF);
		const char *res = fLog.String();

		if (strncmp(res, "334", 3) != 0)
			return B_ERROR;

		// Send login name as base64
		char *login64 = new char[loginlen*3 + 6];
		encodedsize = ::encode_base64(login64, (char *)login, loginlen, true /* headerMode */);
		login64[encodedsize] = 0;
		strcat (login64, CRLF);
		SendCommand(login64);
		delete[] login64;

		res = fLog.String();
		if (strncmp(res,"334",3) != 0)
			return B_ERROR;

		// Send password as base64
		login64 = new char[passlen*3 + 6];
		encodedsize = ::encode_base64(login64, (char *)password, passlen, true /* headerMode */);
		login64[encodedsize] = 0;
		strcat (login64, CRLF);
		SendCommand(login64);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BSecurityKit::BSecureBuffer::WipeMemory(login64, passlen * 3 + 6);
// SPDX-SnippetEnd
		delete[] login64;

		res = fLog.String();
		if (atol(res) == 235)
			return B_OK;
	}
	if (fAuthType & PLAIN) {
		//******* PLAIN Authentication ( tested. works fine [with Cyrus SASL] )
		// format is:
		// 	authenticateID + \0 + username + \0 + password
		// 	(where authenticateID is always empty !?!)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Both buffers of their exact size, wiped after the send: a BString
		// that grows (Prepend, <<) freed its earlier buffer with the
		// encoded password in it (lead review F3, 11 Dec 2026).
		size_t plainLength = loginlen + passlen + 2;
		BSecurityKit::BSecureBuffer plain;
		if (plain.Allocate(plainLength) != B_OK)
			return B_NO_MEMORY;
		uint8* plainData = plain.Data();
		plainData[0] = '\0';
		memcpy(plainData + 1, login, loginlen);
		plainData[1 + loginlen] = '\0';
		memcpy(plainData + 2 + loginlen, password, passlen);

		static const char kPlainCommand[] = "AUTH PLAIN ";
		size_t prefixLength = sizeof(kPlainCommand) - 1;
		// encode_base64() writes at most 4 bytes for 3, plus its own end.
		size_t commandSize = prefixLength + (plainLength + 2) / 3 * 4 + 8;
		BSecurityKit::BSecureBuffer command;
		if (command.Allocate(commandSize) != B_OK)
			return B_NO_MEMORY;
		char* commandData = (char*)command.Data();
		memcpy(commandData, kPlainCommand, prefixLength);
		ssize_t encodedLength = ::encode_base64(commandData + prefixLength,
			(const char*)plainData, plainLength, true /* headerMode */);
		plain.Wipe();
		if (encodedLength < 0)
			return B_ERROR;
		size_t end = prefixLength + encodedLength;
		commandData[end++] = '\r';
		commandData[end++] = '\n';
		commandData[end] = '\0';

		SendCommand(commandData);
		command.Wipe();
// SPDX-SnippetEnd

		const char *res = fLog.String();
		if (atol(res) == 235)
			return B_OK;
	}
	return B_ERROR;
}


void
SMTPProtocol::Close()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Connect() closes after an error, and Disconnect() closes again
	// (code review C3, Dec 2026).
	if (fSocket == NULL)
		return;
// SPDX-SnippetEnd

	BString cmd = "QUIT";
	cmd += CRLF;

	if (SendCommand(cmd.String()) != B_OK) {
		// Error
	}

	delete fSocket;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSocket = NULL;
// SPDX-SnippetEnd
}


status_t
SMTPProtocol::Send(const char* to, const char* from, BPositionIO *message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The bare addresses in angle brackets (RFC 5321, 4.1.2): the address
	// alone, also without a name (Haiku cut its first letter then), and a
	// name with a comma in quotes stays one recipient (code review W6, S3).
	BString address;
	if (!smtp_address(from, address)) {
		fLog = B_TRANSLATE("The sender's address is not valid.");
		return B_BAD_VALUE;
	}
	BString cmd("MAIL FROM:<");
	cmd << address << ">" CRLF;
	if (SendCommand(cmd.String()) != B_OK)
		return B_ERROR;

	BList recipients;
	get_address_list(recipients, to, NULL);
	status_t status = B_OK;
	int32 sent = 0;
	for (int32 i = 0; i < recipients.CountItems(); i++) {
		char* recipient = (char*)recipients.ItemAt(i);
		if (status == B_OK && recipient[0] != '\0') {
			if (!smtp_address(recipient, address)) {
				fLog = B_TRANSLATE("A recipient's address is not valid.");
				status = B_BAD_VALUE;
			} else {
				cmd = "RCPT TO:<";
				cmd << address << ">" CRLF;
				if (SendCommand(cmd.String()) != B_OK)
					status = B_ERROR;
				else
					sent++;
			}
		}
		free(recipient);
	}
	if (status == B_OK && sent == 0) {
		fLog = B_TRANSLATE("The message has no recipient.");
		status = B_BAD_VALUE;
	}
	if (status != B_OK)
		return status;
// SPDX-SnippetEnd

	cmd = "DATA";
	cmd += CRLF;
	if (SendCommand(cmd.String()) != B_OK)
		return B_ERROR;

	// Send the message data.  Convert lines starting with a period to start
	// with two periods and so on.  The actual sequence is CR LF Period.  The
	// SMTP server will remove the periods.  Of course, the POP server may then
	// add some of its own, but the POP client should take care of them.

	ssize_t amountRead;
	ssize_t amountToRead;
	ssize_t amountUnread;
	ssize_t bufferLen = 0;
	const int bufferMax = 2000;
	bool foundCRLFPeriod;
	int i;
	bool messageEndedWithCRLF = false;

	message->Seek(0, SEEK_END);
	amountUnread = message->Position();
	message->Seek(0, SEEK_SET);
	char *data = new char[bufferMax];

	while (true) {
		// Fill the buffer if it is getting low, but not every time, to avoid
		// small reads.
		if (bufferLen < bufferMax / 2) {
			amountToRead = bufferMax - bufferLen;
			if (amountToRead > amountUnread)
				amountToRead = amountUnread;
			if (amountToRead > 0) {
				amountRead = message->Read (data + bufferLen, amountToRead);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// A message that cannot be read is not sent cut short.
				if (amountRead <= 0 || amountRead > amountToRead) {
					delete[] data;
					return amountRead < 0 ? (status_t)amountRead : B_IO_ERROR;
				}
// SPDX-SnippetEnd
				else {
					amountUnread -= amountRead;
					bufferLen += amountRead;
				}
			}
		}

		// Look for the next CRLFPeriod triple.
		foundCRLFPeriod = false;
		for (i = 0; i <= bufferLen - 3; i++) {
			if (data[i] == '\r' && data[i+1] == '\n' && data[i+2] == '.') {
				foundCRLFPeriod = true;
				// Send data up to the CRLF, and include the period too.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// A failed write ends the message with an error: the
				// final "." is never sent after it (code review L7).
				if (fSocket->Write(data, i + 3) != i + 3) {
					delete[] data;
					return B_IO_ERROR;
				}
// SPDX-SnippetEnd
				ReportProgress (i + 2 /* Don't include the double period here */,0);
				// Move the data over in the buffer, but leave the period there
				// so it gets sent a second time.
				memmove(data, data + (i + 2), bufferLen - (i + 2));
				bufferLen -= i + 2;
				break;
			}
		}

		if (!foundCRLFPeriod) {
			if (amountUnread <= 0) { // No more data, all we have is in the buffer.
				if (bufferLen > 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (fSocket->Write(data, bufferLen) != bufferLen) {
						delete[] data;
						return B_IO_ERROR;
					}
// SPDX-SnippetEnd
					ReportProgress(bufferLen, 0);
					if (bufferLen >= 2)
						messageEndedWithCRLF = (data[bufferLen-2] == '\r' &&
							data[bufferLen-1] == '\n');
				}
				break; // Finished!
			}

			// Send most of the buffer, except a few characters to overlap with
			// the next read, in case the CRLFPeriod is split between reads.
			if (bufferLen > 3) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				if (fSocket->Write(data, bufferLen - 3) != bufferLen - 3) {
					delete[] data;
					return B_IO_ERROR;
				}
// SPDX-SnippetEnd

				ReportProgress(bufferLen - 3, 0);
				memmove (data, data + bufferLen - 3, 3);
				bufferLen = 3;
			}
		}
	}
	delete [] data;

	if (messageEndedWithCRLF)
		cmd = "." CRLF; // The standard says don't add extra CRLF.
	else
		cmd = CRLF "." CRLF;

	if (SendCommand(cmd.String()) != B_OK)
		return B_ERROR;

	return B_OK;
}


//! Receives response from server.
int32
SMTPProtocol::ReceiveResponse(BString &out)
{
	out = "";
	int32 len = 0,r;
	char buf[SMTP_RESPONSE_SIZE];
	bigtime_t timeout = 1000000*180; // timeout 180 secs
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A reply ends with a line whose fourth character is not '-' (RFC
	// 5321, 4.2.1). Each read waits at most the timeout, and a reply has a
	// largest size: a server that stalls or never ends a line is dropped
	// (code review S8, Dec 2026).
	if (fSocket == NULL)
		return B_ERROR;
	while (true) {
		if (fSocket->WaitForReadable(timeout) != B_OK) {
			fLog = B_TRANSLATE("SMTP socket timeout.");
			return B_TIMED_OUT;
		}
		r = fSocket->Read(buf, SMTP_RESPONSE_SIZE - 1);
		if (r <= 0)
			break;
		len += r;
		out.Append(buf, r);
		if (out.Length() > kMaxResponseLength) {
			fLog = B_TRANSLATE("The SMTP server sent too long a reply.");
			return B_BAD_DATA;
		}
		if (!out.EndsWith(CRLF))
			continue;
		int32 lastLine = out.FindLast(CRLF, out.Length() - 2);
		lastLine = lastLine < 0 ? 0 : lastLine + 2;
		if (out.Length() - lastLine < 6 || out[lastLine + 3] != '-')
			break;
	}
// SPDX-SnippetEnd

	D(bug("S:%s\n", out.String()));
	return len;
}


// Sends SMTP command. Result kept in fLog

status_t
SMTPProtocol::SendCommand(const char *cmd)
{
	D(bug("C:%s\n", cmd));

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fSocket == NULL)
		return B_ERROR;
	ssize_t cmdLength = ::strlen(cmd);
	if (fSocket->Write(cmd, cmdLength) != cmdLength)
		return B_ERROR;
	fLog = "";

	int32 len = ReceiveResponse(fLog);
	if (len <= 0) {
		D(bug("SMTP: len == %" B_PRId32 "\n", len));
		return B_ERROR;
	}

	// Three digits; a reply the server cannot be understood by is an
	// error, not a reason to wait for another one.
	if (fLog.Length() < 3 || !isdigit((uint8)fLog.ByteAt(0))
		|| !isdigit((uint8)fLog.ByteAt(1)) || !isdigit((uint8)fLog.ByteAt(2)))
		return B_BAD_DATA;
	int32 num = atol(fLog.String());
	D(bug("ReplyNumber: %" B_PRId32 "\n", num));
	// 4xx is a temporary failure, 5xx a permanent one: in both the
	// message was not taken and stays in the outbox (RFC 5321, 4.2.1; code
	// review L1, Dec 2026).
	if (num >= 400)
		return B_ERROR;

	return B_OK;
// SPDX-SnippetEnd
}


// #pragma mark -


extern "C" BOutboundMailProtocol*
instantiate_outbound_protocol(const BMailAccountSettings& settings)
{
	return new SMTPProtocol(settings);
}

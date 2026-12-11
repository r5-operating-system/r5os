// Sun, 18 Jun 2000
// Y.Takagi
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#include <list>
#include <algorithm>
#include <cstring>
#include <strings.h>

#define stricmp	strcasecmp

#include "HttpURLConnection.h"
#include "Socket.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "IppTls.h"
// SPDX-SnippetEnd

using namespace std;

#define DEFAULT_PORT	80;

Field::Field(char *field)
{
	char *p = strtok(field, ": \t\r\n");
	key = p ? p : "";
	p = strtok(NULL,   " \t\r\n");
	value = p ? p : "";
}

Field::Field(const char *k, const char *v)
{
	key   = k ? k : "";
	value = v ? v : "";
}

Field::Field(const Field &o)
{
	key   = o.key;
	value = o.value;
}

Field &Field::operator = (const Field &o)
{
	key   = o.key;
	value = o.value;
	return *this;
}

bool Field::operator == (const Field &o)
{
	return (key == o.key) && (value == o.value);
}

HttpURLConnection::HttpURLConnection(const BUrl &Url)
	: connected(false), doInput(true), doOutput(false), url(Url)
{
	__sock     = NULL;
	__method   = "GET";
	__request  = NULL;
	__response = NULL;
	__response_code = HTTP_UNKNOWN;
}

HttpURLConnection::~HttpURLConnection()
{
	disconnect();

	if (__sock) {
		delete __sock;
	}

	if (__request) {
		delete __request;
	}

	if (__response) {
		delete __response;
	}
}

void HttpURLConnection::disconnect()
{
	if (connected) {
		connected = false;
		__sock->close();
	}
}

const char *HttpURLConnection::getRequestMethod() const
{
	return __method.c_str();
}

void HttpURLConnection::setRequestMethod(const char *method)
{
	__method = method;
}

void HttpURLConnection::setRequestProperty(const char *key, const char *value)
{
	if (__request == NULL) {
		__request = new Fields;
	}
	__request->push_back(Field(key, value));
}

istream &HttpURLConnection::getInputStream()
{
	if (!connected) {
		connect();
		setRequest();
	}
	return __sock->getInputStream();
}

ostream &HttpURLConnection::getOutputStream()
{
	if (!connected) {
		connect();
	}
	return __sock->getOutputStream();
}

void HttpURLConnection::setDoInput(bool doInput)
{
	this->doInput = doInput;
}

void HttpURLConnection::setDoOutput(bool doOutput)
{
	this->doOutput = doOutput;
}

void HttpURLConnection::connect()
{
	if (!connected) {
		int port = url.Port();
		if (port < 0) {
			const char *protocol = url.Protocol();
			if (!stricmp(protocol, "http")) {
				port = DEFAULT_PORT;
			} else if (!stricmp(protocol, "ipp")) {
				port = 631;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			} else if (!stricmp(protocol, "ipps")) {
				port = 631;
			} else if (!stricmp(protocol, "https")) {
				port = 443;
// SPDX-SnippetEnd
			} else {
				port = DEFAULT_PORT;
			}
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// ipps:// and https:// are IPP over TLS.
		const char *scheme = url.Protocol();
		if (!stricmp(scheme, "ipps") || !stricmp(scheme, "https")) {
			char error[256];
			SocketLayer *layer = ipp_tls_connect(url.Host(), port,
				__printer_folder.empty() ? NULL : __printer_folder.c_str(),
				error, sizeof(error));
			__sock = new Socket(layer);
			if (layer == NULL) {
				__error_msg = error;
				return;
			}
		} else
// SPDX-SnippetEnd
		__sock = new Socket(url.Host(), port);
		if (__sock->fail()) {
			__error_msg = __sock->getLastError();
		} else {
			connected = true;
		}
	}
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void HttpURLConnection::setPrinterFolder(const char *folder)
{
	__printer_folder = folder != NULL ? folder : "";
}
// SPDX-SnippetEnd

const char *HttpURLConnection::getContentType()
{
	return getHeaderField("Content-Type");
}

const char *HttpURLConnection::getContentEncoding()
{
	return getHeaderField("Content-Encoding");
}

int HttpURLConnection::getContentLength()
{
	const char *p = getHeaderField("Content-Length");
	return p ? atoi(p) : -1;
}

const char *HttpURLConnection::getHeaderField(const char *s)
{
	if (__response == NULL) {
		action();
	}
	if (__response) {
		for (Fields::iterator it = __response->begin(); it != __response->end(); it++) {
			if ((*it).key == s) {
				return (*it).value.c_str();
			}
		}
	}
	return NULL;
}

HTTP_RESPONSECODE HttpURLConnection::getResponseCode()
{
	if (__response == NULL) {
		action();
	}
	return __response_code;
}

const char *HttpURLConnection::getResponseMessage()
{
	if (__response == NULL) {
		action();
	}
	return __response_message.c_str();
}

void HttpURLConnection::action()
{
	if (!connected) {
		connect();
	}
	if (connected) {
		setRequest();
	}
	if (connected) {
		getResponse();
	}
}

void HttpURLConnection::setRequest()
{
	if (connected) {
		setRequestProperty("Host", url.Host());
		ostream &os = getOutputStream();
		os << __method << ' ' << url.Path() << " HTTP/1.1" << '\r' << '\n';
		for (Fields::iterator it = __request->begin(); it != __request->end(); it++) {
			os << (*it).key << ": " << (*it).value << '\r' << '\n';
		}
		os << '\r' << '\n';

		setContent();

		if (!doOutput) {
			os.flush();
		}

		if (__response) {
			delete __response;
			__response = NULL;
		}
	}
}

void HttpURLConnection::setContent()
{
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The printer writes the response, so the parser trusts nothing of it (N9
// of the network audit, Dec 2026):
// - a line loses its "\r" only where it has one; "buffer[gcount() - 2]"
//   wrote before buffer for a bare "\n";
// - "100 Continue" and a redirect are rounds of a loop with a limit; each
//   was a recursive call, and a printer that kept sending them ran the
//   stack of print_server out;
// - a redirect goes only to the same printer (same host), with an IPP or
//   HTTP scheme, and never from TLS to plain;
// - at most kMaxHeaderLines header lines are kept.

static const int kMaxResponseRounds = 8;
static const int kMaxHeaderLines = 100;


static void
strip_cr(char *line)
{
	size_t length = strlen(line);
	if (length > 0 && line[length - 1] == '\r')
		line[length - 1] = '\0';
}


static bool
is_tls_scheme(const char *scheme)
{
	return !stricmp(scheme, "ipps") || !stricmp(scheme, "https");
}


static bool
redirect_allowed(const BUrl &from, const BUrl &to)
{
	if (!to.IsValid() || !to.HasHost())
		return false;
	const char *scheme = to.Protocol();
	if (stricmp(scheme, "ipp") && stricmp(scheme, "ipps")
		&& stricmp(scheme, "http") && stricmp(scheme, "https"))
		return false;
	if (is_tls_scheme(from.Protocol()) && !is_tls_scheme(scheme))
		return false;
	return !stricmp(from.Host().String(), to.Host().String());
}


void HttpURLConnection::getResponse()
{
	for (int round = 0; connected && __response == NULL; round++) {
		__response = new Fields;
		if (round >= kMaxResponseRounds) {
			__error_msg = "too many interim responses or redirects";
			__response_code = HTTP_UNKNOWN;
			disconnect();
			return;
		}

		istream &is = getInputStream();

		char buffer[1024];

		if (!is.getline(buffer, sizeof(buffer))) {
			__error_msg = __sock->getLastError();
			return;
		}
		strip_cr(buffer);
		__response_message = buffer;
		strtok(buffer, " ");
		char *p = strtok(NULL, " ");
		__response_code = p ? (HTTP_RESPONSECODE)atoi(p) : HTTP_UNKNOWN;

		int lines = 0;
		while (is.getline(buffer, sizeof(buffer))) {
			strip_cr(buffer);
			if (buffer[0] == '\0') {
				break;
			}
			if (++lines > kMaxHeaderLines) {
				__error_msg = "too many header lines";
				__response_code = HTTP_UNKNOWN;
				disconnect();
				return;
			}
			__response->push_back(Field(buffer));
		}

		int size = getContentLength();
		if (size > 0) {
			getContent();
		}

		if (__response_code != HTTP_CONTINUE) {
			const char *s = getHeaderField("Connection");
			if (s == NULL) {
				connected = false;
				__error_msg = "cannot found \"Connection\" field";
			} else if (stricmp(s, "Keep-Alive")) {
				connected = false;
			}
		}

		switch (__response_code) {
		case HTTP_MOVED_TEMP:
			{
				const char *location = getHeaderField("Location");
				if (location == NULL) {
					break;
				}
				BUrl trueUrl(location, true);
				if (!redirect_allowed(url, trueUrl)) {
					__error_msg = "redirect to another printer refused";
					break;
				}
				url = trueUrl;
				delete __response;
				__response = NULL;
				// What action() did: the same request again, on a new
				// connection when the old one ended. The old socket goes.
				if (!connected) {
					delete __sock;
					__sock = NULL;
					connect();
				}
				if (connected) {
					setRequest();
				}
			}
			break;
		case HTTP_CONTINUE:
			delete __response;
			__response = NULL;
			break;
		default:
			break;
		}
	}
}

void HttpURLConnection::getContent()
{
	const int maxBufSize = 1024;
	if (connected) {
		int size = getContentLength();
		if (size > 0) {
			istream &is = getInputStream();
			char buf[maxBufSize];
			// Each read only what is left: a fixed 1024 read past the end
			// of the body into the next response.
			while (size > 0) {
				int bufsize = min(size, maxBufSize);
				if (!is.read(buf, bufsize)) {
					break;
				}
				size -= bufsize;
			}
		}
	}
}
// SPDX-SnippetEnd

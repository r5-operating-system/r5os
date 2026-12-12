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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <new>
#include <sstream>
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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	__body     = NULL;
// SPDX-SnippetEnd
}

HttpURLConnection::~HttpURLConnection()
{
	disconnect();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete __body;
// SPDX-SnippetEnd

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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (__body != NULL)
		return *__body;
// SPDX-SnippetEnd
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


enum {
	kTransferIdentity,
	kTransferChunked,
	kTransferUnsupported
};


// The Transfer-Encoding list (RFC 9112, section 6.1): codings separated by
// commas, chunked always the last one. R5 decodes only chunked, so chunked
// alone is read, no list is the plain body, and anything else (gzip before
// chunked, a coding without chunked) cannot be read and is refused. Case and
// white space do not count; empty list elements are skipped. "identity"
// (older HTTP/1.1, no coding) is skipped when it comes before the rest.
static int
transfer_coding(const string &list)
{
	int codings = 0;
	bool lastIsChunked = false;
	size_t start = 0;
	while (start <= list.length()) {
		size_t end = list.find(',', start);
		if (end == string::npos)
			end = list.length();
		size_t first = list.find_first_not_of(" \t", start);
		if (first != string::npos && first < end) {
			size_t last = list.find_last_not_of(" \t", end - 1);
			string coding = list.substr(first, last - first + 1);
			if (codings > 0 || stricmp(coding.c_str(), "identity")) {
				codings++;
				lastIsChunked = !stricmp(coding.c_str(), "chunked");
			}
		}
		start = end + 1;
	}
	if (codings == 0)
		return kTransferIdentity;
	if (codings == 1 && lastIsChunked)
		return kTransferChunked;
	return kTransferUnsupported;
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
		// A body decoded in an earlier round is done with; this round
		// reads from the socket again.
		delete __body;
		__body = NULL;
		__transfer_coding = "";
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
			if (!strncasecmp(buffer, "Transfer-Encoding:", 18)) {
				if (__transfer_coding.length() > 0)
					__transfer_coding += ", ";
				__transfer_coding += buffer + 18;
			}
			__response->push_back(Field(buffer));
		}

		// A chunked reply has no Content-Length, and the chunk sizes sit
		// between the pieces of the body. It was not read at all, so the
		// printer's answer was lost. It is decoded first, and getContent()
		// then reads the plain body.
		int coding = transfer_coding(__transfer_coding);
		if (coding == kTransferUnsupported) {
			__error_msg = "the printer's reply uses a transfer coding R5 "
				"cannot read: " + __transfer_coding;
			__response_code = HTTP_UNKNOWN;
			disconnect();
			return;
		}
		if (coding == kTransferChunked) {
			if (!readChunkedBody()) {
				__error_msg = "the printer's chunked reply is damaged";
				__response_code = HTTP_UNKNOWN;
				disconnect();
				return;
			}
			getContent();
		} else if (getContentLength() > 0) {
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


// A chunked body (RFC 9112, section 7.1): each piece is its size in hex on
// a line of its own, the bytes, and a line end; a piece of size 0 ends it,
// followed by optional trailer lines and an empty line. The printer writes
// the sizes, so each one is checked: hex digits only, no sign, and the
// whole body no larger than kMaxChunkedBody (a Get-Printer-Attributes
// answer is tens of KB).

static const size_t kMaxChunkedBody = 8 * 1024 * 1024;


static bool
parse_chunk_size(const char *line, size_t &size)
{
	size = 0;
	int digits = 0;
	const char *p = line;
	for (; *p != '\0' && *p != ';' && *p != ' ' && *p != '\t'; p++) {
		size_t value;
		if (*p >= '0' && *p <= '9')
			value = *p - '0';
		else if (*p >= 'a' && *p <= 'f')
			value = *p - 'a' + 10;
		else if (*p >= 'A' && *p <= 'F')
			value = *p - 'A' + 10;
		else
			return false;
		if (size > (kMaxChunkedBody >> 4))
			return false;
		size = (size << 4) | value;
		digits++;
	}
	// After the digits only white space and a chunk extension may follow.
	for (; *p == ' ' || *p == '\t'; p++)
		;
	return digits > 0 && (*p == '\0' || *p == ';');
}


bool HttpURLConnection::readChunkedBody()
{
	istream &is = getInputStream();
	string body;
	char line[1024];

	while (true) {
		if (!is.getline(line, sizeof(line)))
			return false;
		strip_cr(line);
		size_t size;
		if (!parse_chunk_size(line, size)
			|| size > kMaxChunkedBody - body.size()) {
			return false;
		}
		if (size == 0)
			break;

		size_t start = body.size();
		body.resize(start + size);
		if (!is.read(&body[start], size))
			return false;

		// The line end after the bytes.
		if (!is.getline(line, sizeof(line)))
			return false;
		strip_cr(line);
		if (line[0] != '\0')
			return false;
	}

	// Trailer lines, up to the empty line. The body is complete already,
	// so a printer that ends the connection here still gives its answer.
	for (int lines = 0; is.getline(line, sizeof(line)); lines++) {
		strip_cr(line);
		if (line[0] == '\0')
			break;
		if (lines >= kMaxHeaderLines)
			return false;
	}

	__body = new(std::nothrow) istringstream(body);
	return __body != NULL;
}
// SPDX-SnippetEnd

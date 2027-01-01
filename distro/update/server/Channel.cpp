/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Channel.h"

#include <errno.h>
#include <new>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <Certificate.h>
#include <DataIO.h>
#include <Message.h>
#include <Url.h>

#include <HttpHeaders.h>
#include <HttpRequest.h>
#include <HttpResult.h>
#include <Json.h>
#include <UrlContext.h>
#include <UrlProtocolListener.h>
#include <UrlProtocolRoster.h>

#include <R5Security.h>
#include <R5Update.h>


using namespace BPrivate::Network;


static const off_t kMaxChannelFileSize = 64 * 1024;
static const bigtime_t kRequestTimeout = 60000000;


// #pragma mark - helpers


BString
hex_string(const uint8* data, size_t size)
{
	static const char kDigits[] = "0123456789abcdef";
	BString result;
	char* buffer = result.LockBuffer(size * 2 + 1);
	if (buffer == NULL)
		return result;
	for (size_t i = 0; i < size; i++) {
		buffer[2 * i] = kDigits[data[i] >> 4];
		buffer[2 * i + 1] = kDigits[data[i] & 0x0f];
	}
	buffer[size * 2] = '\0';
	result.UnlockBuffer(size * 2);
	return result;
}


static int
hex_value(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}


bool
parse_hex(const char* text, uint8* data, size_t size)
{
	if (text == NULL || strlen(text) != size * 2)
		return false;
	for (size_t i = 0; i < size; i++) {
		int high = hex_value(text[2 * i]);
		int low = hex_value(text[2 * i + 1]);
		if (high < 0 || low < 0)
			return false;
		data[i] = (uint8)(high << 4 | low);
	}
	return true;
}


/*!	Reads a whole small file that only uid 0 can change. */
static status_t
read_trusted_file(const char* path, off_t maxSize, BString& contents)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno == ENOENT ? B_ENTRY_NOT_FOUND : B_NOT_ALLOWED;

	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
		close(fd);
		return B_NOT_ALLOWED;
	}
	if (st.st_size > maxSize) {
		close(fd);
		return B_BAD_DATA;
	}

	char* buffer = contents.LockBuffer(st.st_size + 1);
	if (buffer == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}
	ssize_t bytesRead = read(fd, buffer, st.st_size);
	close(fd);
	if (bytesRead != st.st_size) {
		contents.UnlockBuffer(0);
		return B_IO_ERROR;
	}
	buffer[bytesRead] = '\0';
	contents.UnlockBuffer(bytesRead);
	return B_OK;
}


static bool
valid_package_file_name(const BString& name)
{
	if (name.Length() < 6 || name.Length() > 250 || name.ByteAt(0) == '.'
		|| !name.EndsWith(".hpkg")) {
		return false;
	}
	for (int32 i = 0; i < name.Length(); i++) {
		char c = name.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'
				|| c == '~' || c == '+')) {
			return false;
		}
	}
	return true;
}


/*!	A Haiku package name (BPackageInfo::Parser::_IsValidResolvableName():
	no "-", "/", "<", ">", "=", "!" or white space), as far as it can be the
	start of a package file name above: letters, digits, "_", ".", "~" and
	"+", not starting with "." (HaikuPorts has "libavif1.0").
*/
static bool
valid_package_name(const BString& name)
{
	if (name.IsEmpty() || name.Length() > 200 || name.ByteAt(0) == '.')
		return false;
	for (int32 i = 0; i < name.Length(); i++) {
		char c = name.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '_' || c == '.'
				|| c == '~' || c == '+')) {
			return false;
		}
	}
	return true;
}


/*!	"https://host[:port]" with an optional path of plain characters: no
	query, fragment, user, "..", "//" or slash at the end. The service adds
	"/channel.json" and the package paths to it.
*/
static bool
valid_channel_url(const BString& url)
{
	if (!url.StartsWith("https://") || url.Length() < 9 || url.Length() > 512
		|| url.EndsWith("/") || url.FindFirst("..") >= 0
		|| url.FindFirst("//", 8) >= 0) {
		return false;
	}
	for (int32 i = 8; i < url.Length(); i++) {
		char c = url.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'
				|| c == '~' || c == '/' || c == ':')) {
			return false;
		}
	}
	// The host is up to the first slash; a ':' only there, for the port.
	int32 slash = url.FindFirst('/', 8);
	int32 colon = url.FindFirst(':', 8);
	if (colon >= 0 && slash >= 0 && colon > slash)
		return false;
	return slash != 8 && colon != 8;
}


/*!	A path below the channel URL for the packages: "packages", or segments
	of [a-z0-9_-] joined by single slashes.
*/
static bool
valid_packages_path(const BString& path)
{
	if (path.IsEmpty() || path.Length() > 128 || path.StartsWith("/")
		|| path.EndsWith("/") || path.FindFirst("//") >= 0) {
		return false;
	}
	for (int32 i = 0; i < path.Length(); i++) {
		char c = path.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'
				|| c == '-' || c == '/')) {
			return false;
		}
	}
	return true;
}


/*!	The build id becomes part of a file name (Install.cpp), so it is letters,
	digits, '.', '_' and '-' only, and does not start with a dot.
*/
static bool
valid_build_id(const BString& id)
{
	if (id.IsEmpty() || id.Length() > 128 || id.ByteAt(0) == '.')
		return false;
	for (int32 i = 0; i < id.Length(); i++) {
		char c = id.ByteAt(i);
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '.' || c == '_'
				|| c == '-')) {
			return false;
		}
	}
	return true;
}


// #pragma mark - channel file


status_t
load_channel_settings(ChannelSettings& settings, BString& error)
{
	return load_channel_settings(R5_UPDATE_CHANNEL_FILE, settings, error);
}


status_t
load_channel_settings(const char* path, ChannelSettings& settings,
	BString& error)
{
	BString text;
	status_t status = read_trusted_file(path, kMaxChannelFileSize, text);
	if (status == B_ENTRY_NOT_FOUND)
		return status;
	if (status != B_OK) {
		error = "The channel file is not owned by the system or can be "
			"changed by others.";
		return status;
	}

	BMessage json;
	if (BJson::Parse(text, json) != B_OK) {
		error = "The channel file is not valid JSON.";
		return B_BAD_DATA;
	}

	settings.url = json.GetString("url", "");
	settings.certificate = json.GetString("certificate", "");
	BString trust = json.GetString("trust", "pinned");
	settings.test = json.GetBool("test", false);
	double interval = json.GetDouble("interval", 30);
	double keepStates = json.GetDouble("keep_states", settings.test ? 10 : 3);

	if (!valid_channel_url(settings.url)) {
		error = "The channel URL must be https://host[:port][/path], "
			"without a slash at the end.";
		return B_BAD_DATA;
	}
	if (trust == "pinned") {
		settings.pinned = true;
		if (settings.certificate.FindFirst("-----BEGIN CERTIFICATE-----")
				< 0) {
			error = "The channel file has no pinned certificate.";
			return B_BAD_DATA;
		}
	} else if (trust == "ca") {
		settings.pinned = false;
		if (!settings.certificate.IsEmpty()) {
			error = "A channel that trusts the CA certificates has no "
				"pinned certificate.";
			return B_BAD_DATA;
		}
	} else {
		error = "The channel's trust must be \"pinned\" or \"ca\".";
		return B_BAD_DATA;
	}
	if (!parse_hex(json.GetString("public_key", ""), settings.publicKey,
			sizeof(settings.publicKey))) {
		error = "The channel file has no valid public key.";
		return B_BAD_DATA;
	}
	if (interval < 10 || interval > 7 * 24 * 3600) {
		error = "The channel interval must be 10 seconds to a week.";
		return B_BAD_DATA;
	}
	if (keepStates < 1 || keepStates > 50) {
		error = "keep_states must be 1 to 50.";
		return B_BAD_DATA;
	}

	settings.interval = (bigtime_t)interval * 1000000;
	settings.keepStates = (int32)keepStates;
	return B_OK;
}


// #pragma mark - PinnedListener


namespace {


class LimitedOutput : public BDataIO {
public:
	LimitedOutput(BDataIO* target, off_t maxSize)
		:
		fTarget(target),
		fMaxSize(maxSize),
		fWritten(0),
		fOverflow(false)
	{
	}

	virtual ssize_t Write(const void* buffer, size_t size)
	{
		if (fWritten + (off_t)size > fMaxSize) {
			fOverflow = true;
			return B_FILE_TOO_LARGE;
		}
		ssize_t written = fTarget->Write(buffer, size);
		if (written > 0)
			fWritten += written;
		return written;
	}

	bool Overflow() const
	{
		return fOverflow;
	}

private:
	BDataIO*	fTarget;
	off_t		fMaxSize;
	off_t		fWritten;
	bool		fOverflow;
};


class PinnedListener : public BUrlProtocolListener {
public:
	// An empty pinnedText (a CA channel) refuses every certificate that
	// failed the normal checks.
	PinnedListener(const BString& pinnedText)
		:
		fPinnedText(pinnedText),
		fMatched(false),
		fOther(false)
	{
	}

	virtual bool CertificateVerificationFailed(BUrlRequest*,
		BCertificate& certificate, const char*)
	{
		// The same OpenSSL call BCertificate::String() makes prints the
		// pinned certificate in ChannelClient(): equal text is the same
		// certificate, key and signature included.
		if (!fPinnedText.IsEmpty() && certificate.String() == fPinnedText) {
			fMatched = true;
			return true;
		}
		fOther = true;
		return false;
	}

	bool Pinned() const
	{
		return fMatched && !fOther;
	}

	bool SawOther() const
	{
		return fOther;
	}

private:
	BString		fPinnedText;
	bool		fMatched;
	bool		fOther;
};


}	// namespace


// #pragma mark - ChannelClient


ChannelClient::ChannelClient(const ChannelSettings& settings)
	:
	fInitStatus(B_NO_INIT),
	fBaseUrl(settings.url),
	fPinned(settings.pinned)
{
	if (!fPinned) {
		fInitStatus = B_OK;
		return;
	}

	BIO* input = BIO_new_mem_buf(settings.certificate.String(),
		settings.certificate.Length());
	if (input == NULL) {
		fInitStatus = B_NO_MEMORY;
		return;
	}
	X509* certificate = PEM_read_bio_X509(input, NULL, NULL, NULL);
	BIO_free(input);
	if (certificate == NULL) {
		fInitStatus = B_BAD_DATA;
		return;
	}

	BIO* output = BIO_new(BIO_s_mem());
	if (output != NULL
		&& X509_print_ex(output, certificate, XN_FLAG_COMPAT,
			X509_FLAG_COMPAT) == 1) {
		char* pointer;
		long length = BIO_get_mem_data(output, &pointer);
		fPinnedText.SetTo(pointer, length);
		fInitStatus = fPinnedText.IsEmpty() ? B_BAD_DATA : B_OK;
	} else
		fInitStatus = B_NO_MEMORY;
	BIO_free(output);
	X509_free(certificate);
}


status_t
ChannelClient::InitCheck() const
{
	return fInitStatus;
}


status_t
ChannelClient::Get(const char* path, BDataIO* output, off_t maxSize,
	BString& error)
{
	return _Run(B_HTTP_GET, path, output, maxSize, NULL, 0, NULL, 0, error);
}


status_t
ChannelClient::Post(const char* path, const void* data, size_t size,
	const char* const* headers, int32 headerCount, BString& error)
{
	BMallocIO reply;
	return _Run(B_HTTP_POST, path, &reply, 64 * 1024, data, size, headers,
		headerCount, error);
}


status_t
ChannelClient::_Run(const char* method, const char* path, BDataIO* output,
	off_t maxSize, const void* data, size_t size, const char* const* headers,
	int32 headerCount, BString& error)
{
	if (fInitStatus != B_OK) {
		error = "The pinned certificate in the channel file cannot be read.";
		return fInitStatus;
	}

	BString urlString(fBaseUrl);
	urlString << path;
	BUrl url(urlString.String(), true);
	if (!url.IsValid() || url.Protocol() != "https") {
		error.SetToFormat("Not a valid https URL: %s", urlString.String());
		return B_BAD_VALUE;
	}

	LimitedOutput limited(output, maxSize);
	PinnedListener listener(fPinnedText);
	// A new context for every request: a context remembers an accepted
	// certificate, and then the next request would not ask the listener.
	BUrlContext context;

	BUrlRequest* request = BUrlProtocolRoster::MakeRequest(url, &limited,
		&listener, &context);
	BHttpRequest* http = dynamic_cast<BHttpRequest*>(request);
	if (http == NULL) {
		delete request;
		error = "No HTTPS support.";
		return B_NOT_SUPPORTED;
	}

	http->SetMethod(method);
	http->SetMaxRedirections(0);
	http->SetStopOnError(true);
	http->SetTimeout(kRequestTimeout);

	if (headerCount > 0) {
		BHttpHeaders httpHeaders;
		for (int32 i = 0; i + 1 < headerCount * 2; i += 2)
			httpHeaders.AddHeader(headers[i], headers[i + 1]);
		http->SetHeaders(httpHeaders);
	}
	if (data != NULL) {
		BMallocIO* body = new(std::nothrow) BMallocIO();
		if (body == NULL || body->Write(data, size) != (ssize_t)size) {
			delete body;
			delete http;
			return B_NO_MEMORY;
		}
		body->Seek(0, SEEK_SET);
		http->AdoptInputData(body, size);
	}

	thread_id thread = http->Run();
	if (thread < 0) {
		delete http;
		error = "Cannot start the request.";
		return thread;
	}
	wait_for_thread(thread, NULL);

	status_t status = http->Status();
	int32 code = dynamic_cast<const BHttpResult&>(http->Result()).StatusCode();
	delete http;

	if (listener.SawOther()) {
		if (fPinned) {
			error.SetToFormat("%s: the server showed another certificate "
				"than the pinned one.", fBaseUrl.String());
		} else {
			error.SetToFormat("%s: the server's certificate is not trusted.",
				fBaseUrl.String());
		}
		return B_NOT_ALLOWED;
	}
	if (limited.Overflow()) {
		error.SetToFormat("%s is larger than expected.", path);
		return B_FILE_TOO_LARGE;
	}
	if (code >= B_HTTP_STATUS_CLASS_CLIENT_ERROR) {
		// SetStopOnError() ends such a request with B_INTERRUPTED, so the
		// answer of the server comes first.
		syslog(LOG_ERR, "update_service: %s %s: HTTP %" B_PRId32, method,
			urlString.String(), code);
		if (code == 404) {
			error.SetToFormat("The update server has no %s.", path + 1);
			return B_ENTRY_NOT_FOUND;
		}
		error.SetToFormat("The update server answered with an error (HTTP %"
			B_PRId32 ").", code);
		return B_ERROR;
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s %s: %s", method,
			urlString.String(), strerror(status));
		if (status == B_SERVER_NOT_FOUND) {
			error = "The update server cannot be found. Is there a network "
				"connection?";
		} else {
			error.SetToFormat("The connection to the update server failed: "
				"%s.", strerror(status));
		}
		return status;
	}
	if (fPinned && !listener.Pinned()) {
		// The connection was made with a certificate that passed the normal
		// checks without the listener: not the self-signed pinned one.
		error.SetToFormat("%s: the server did not show the pinned "
			"certificate.", fBaseUrl.String());
		return B_NOT_ALLOWED;
	}
	if (code != 200) {
		// A redirection, which is not followed.
		error.SetToFormat("%s %s: HTTP %" B_PRId32, method, path, code);
		return B_ERROR;
	}
	return B_OK;
}


// #pragma mark - the list


ChannelList::ChannelList()
	:
	build(0),
	loaderChanged(false),
	hasLoader(false),
	hasRequirements(false),
	packages(20)
{
	memset(loaderSha256, 0, sizeof(loaderSha256));
}


/*!	The strings of the array "name" (BJson makes a message of it with the
	fields "0", "1", ...). false when the entry has no such array.
*/
static bool
read_lines(const BMessage& entry, const char* name, BStringList& lines)
{
	BMessage array;
	if (entry.FindMessage(name, &array) != B_OK)
		return false;
	for (int32 i = 0; ; i++) {
		BString field;
		field << i;
		const char* text;
		if (array.FindString(field.String(), &text) != B_OK)
			return true;
		lines.Add(text);
	}
}


status_t
fetch_channel_list(ChannelClient& client, const ChannelSettings& settings,
	ChannelList& list, BString& error)
{
	BMallocIO listData;
	status_t status = client.Get("/channel.json", &listData, kMaxListSize,
		error);
	if (status == B_ENTRY_NOT_FOUND) {
		error = "There is nothing on this update channel yet. It has not "
			"been published.";
	}
	if (status != B_OK)
		return status;

	BMallocIO signatureData;
	status = client.Get("/channel.sig", &signatureData, kMaxSignatureSize,
		error);
	if (status != B_OK)
		return status;

	if (signatureData.BufferLength() != R5_ED25519_SIGNATURE_SIZE) {
		error = "channel.sig is not an Ed25519 signature.";
		return B_NOT_ALLOWED;
	}
	if (r5_security_ed25519_verify(settings.publicKey, listData.Buffer(),
			listData.BufferLength(),
			(const uint8*)signatureData.Buffer()) != B_OK) {
		error = "The signature of channel.json does not match the channel's "
			"key. Nothing was installed.";
		return B_NOT_ALLOWED;
	}

	// Only signed bytes from here on.
	BString text((const char*)listData.Buffer(), listData.BufferLength());
	BMessage json;
	if (BJson::Parse(text, json) != B_OK) {
		error = "channel.json is not valid JSON.";
		return B_BAD_DATA;
	}
	if (json.GetDouble("format", 0) != 1) {
		error = "channel.json has a format this service does not know.";
		return B_BAD_DATA;
	}

	list.build = (int32)json.GetDouble("build", 0);
	list.buildId = json.GetString("build_id", "");
	list.version = json.GetString("version", "");
	list.packagesPath = json.GetString("packages_path", "packages");
	if (!valid_packages_path(list.packagesPath)) {
		error = "channel.json has a bad packages_path.";
		return B_BAD_DATA;
	}
	list.loaderChanged = json.GetBool("loader_changed", false);
	const char* loaderSha = json.GetString("loader_sha256", NULL);
	if (loaderSha != NULL) {
		if (!parse_hex(loaderSha, list.loaderSha256,
				sizeof(list.loaderSha256))) {
			error = "channel.json has a bad loader_sha256.";
			return B_BAD_DATA;
		}
		list.hasLoader = true;
	}
	if (list.build <= 0 || !valid_build_id(list.buildId)) {
		error = "channel.json has no build or no valid build id.";
		return B_BAD_DATA;
	}

	BMessage packages;
	if (json.FindMessage("packages", &packages) != B_OK) {
		error = "channel.json lists no packages.";
		return B_BAD_DATA;
	}
	list.packages.MakeEmpty();
	list.hasRequirements = true;
	for (int32 i = 0; ; i++) {
		BString field;
		field << i;
		BMessage entry;
		if (packages.FindMessage(field.String(), &entry) != B_OK)
			break;

		ChannelPackage* package = new(std::nothrow) ChannelPackage;
		if (package == NULL || !list.packages.AddItem(package)) {
			delete package;
			return B_NO_MEMORY;
		}
		package->name = entry.GetString("name", "");
		package->file = entry.GetString("file", "");
		double size = entry.GetDouble("size", 0);
		package->size = (off_t)size;
		// The file is "<name>.hpkg", as the jam build leaves it, or
		// "<name>-<version>-<revision>-<arch>.hpkg"; a package name holds
		// no "-".
		BString plainFile(package->name);
		plainFile << ".hpkg";
		BString versionedPrefix(package->name);
		versionedPrefix << "-";
		if (!valid_package_name(package->name)
			|| !valid_package_file_name(package->file)
			|| (package->file != plainFile
				&& !package->file.StartsWith(versionedPrefix))
			|| size <= 0 || size > 4.0 * 1024 * 1024 * 1024
			|| !parse_hex(entry.GetString("sha256", ""), package->sha256,
				kSHA256Size)) {
			error.SetToFormat("channel.json: package %" B_PRId32
				" is not valid.", i);
			return B_BAD_DATA;
		}
		package->since = (int32)entry.GetDouble("since", 0);
		if (!read_lines(entry, "provides", package->provides)
			|| !read_lines(entry, "requires", package->requires_)) {
			list.hasRequirements = false;
		}
	}
	if (list.packages.IsEmpty()) {
		error = "channel.json lists no packages.";
		return B_BAD_DATA;
	}
	return B_OK;
}

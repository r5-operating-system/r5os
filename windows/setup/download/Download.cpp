/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "Download.h"

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <vector>

extern "C" {
#include "monocypher-ed25519.h"
}
#include "xz.h"
#include "SystemLibrary.h"

#include "Resources.h"


// Not linked: loaded from System32 only.
#define WinHttpCloseHandle R5_SYSTEM_CALL("winhttp.dll", WinHttpCloseHandle)
#define WinHttpConnect R5_SYSTEM_CALL("winhttp.dll", WinHttpConnect)
#define WinHttpCrackUrl R5_SYSTEM_CALL("winhttp.dll", WinHttpCrackUrl)
#define WinHttpOpen R5_SYSTEM_CALL("winhttp.dll", WinHttpOpen)
#define WinHttpOpenRequest R5_SYSTEM_CALL("winhttp.dll", WinHttpOpenRequest)
#define WinHttpQueryHeaders R5_SYSTEM_CALL("winhttp.dll", WinHttpQueryHeaders)
#define WinHttpReadData R5_SYSTEM_CALL("winhttp.dll", WinHttpReadData)
#define WinHttpReceiveResponse \
	R5_SYSTEM_CALL("winhttp.dll", WinHttpReceiveResponse)
#define WinHttpSendRequest R5_SYSTEM_CALL("winhttp.dll", WinHttpSendRequest)
#define WinHttpSetOption R5_SYSTEM_CALL("winhttp.dll", WinHttpSetOption)
#define BCryptCloseAlgorithmProvider \
	R5_SYSTEM_CALL("bcrypt.dll", BCryptCloseAlgorithmProvider)
#define BCryptCreateHash R5_SYSTEM_CALL("bcrypt.dll", BCryptCreateHash)
#define BCryptDestroyHash R5_SYSTEM_CALL("bcrypt.dll", BCryptDestroyHash)
#define BCryptFinishHash R5_SYSTEM_CALL("bcrypt.dll", BCryptFinishHash)
#define BCryptHashData R5_SYSTEM_CALL("bcrypt.dll", BCryptHashData)
#define BCryptOpenAlgorithmProvider \
	R5_SYSTEM_CALL("bcrypt.dll", BCryptOpenAlgorithmProvider)
#define CryptStringToBinaryA \
	R5_SYSTEM_CALL("crypt32.dll", CryptStringToBinaryA)


static const wchar_t* kLatestUrl
	= L"https://github.com/r5-operating-system/r5os/releases/latest";
static const char* kDownloadUrl
	= "https://github.com/r5-operating-system/r5os/releases/download/";

// An Ed25519 public key in a PEM file is this DER prefix and the 32 bytes
// of the key (RFC 8410).
static const uint8_t kEd25519Prefix[] = { 0x30, 0x2a, 0x30, 0x05, 0x06, 0x03,
	0x2b, 0x65, 0x70, 0x03, 0x21, 0x00 };

// The largest dictionary the unpacker accepts: xz -9 uses 64 MiB.
static const uint32_t kXzDictionaryMax = 1u << 26;
static const size_t kBufferSize = 1 << 20;


static std::wstring
wide(const std::string& text)
{
	if (text.empty())
		return std::wstring();
	int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(),
		NULL, 0);
	std::wstring result(size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), (int)text.size(), &result[0],
		size);
	return result;
}


static std::string
narrow(const std::wstring& text)
{
	if (text.empty())
		return std::string();
	int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(),
		NULL, 0, NULL, NULL);
	std::string result(size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &result[0],
		size, NULL, NULL);
	return result;
}


static std::string
windows_error(const char* what, DWORD code)
{
	char text[160];
	snprintf(text, sizeof(text), "%s (error %lu)", what, (unsigned long)code);
	return text;
}


// #pragma mark - HTTP


namespace {

class Http {
public:
	Http()
	{
		// The proxy Windows uses, as the browser does.
		fSession = WinHttpOpen(L"R5 Setup", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
		if (fSession == NULL) {
			fSession = WinHttpOpen(L"R5 Setup",
				WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
				WINHTTP_NO_PROXY_BYPASS, 0);
		}
		fConnection = NULL;
		fRequest = NULL;
	}

	~Http()
	{
		Close();
		if (fSession != NULL)
			WinHttpCloseHandle(fSession);
	}

	void Close()
	{
		if (fRequest != NULL)
			WinHttpCloseHandle(fRequest);
		if (fConnection != NULL)
			WinHttpCloseHandle(fConnection);
		fRequest = NULL;
		fConnection = NULL;
	}

	// Sends a GET; \a range is a Range header value or empty.
	bool Get(const std::wstring& url, const std::string& range,
		bool redirects, DWORD& status, std::string& error)
	{
		Close();
		if (fSession == NULL) {
			error = windows_error("Windows' HTTP service didn't start",
				GetLastError());
			return false;
		}
		URL_COMPONENTS parts = { sizeof(parts) };
		wchar_t host[256];
		wchar_t path[2048];
		parts.lpszHostName = host;
		parts.dwHostNameLength = 256;
		parts.lpszUrlPath = path;
		parts.dwUrlPathLength = 2048;
		parts.dwSchemeLength = (DWORD)-1;
		if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)
			|| parts.nScheme != INTERNET_SCHEME_HTTPS) {
			error = "not an https address: " + narrow(url);
			return false;
		}
		std::wstring fullPath = path;
		if (parts.lpszExtraInfo != NULL)
			fullPath += parts.lpszExtraInfo;
		fConnection = WinHttpConnect(fSession, host, parts.nPort, 0);
		fRequest = fConnection != NULL ? WinHttpOpenRequest(fConnection, L"GET",
			fullPath.c_str(), NULL, WINHTTP_NO_REFERER,
			WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
		if (fRequest == NULL) {
			error = windows_error("Can't reach GitHub", GetLastError());
			return false;
		}
		if (!redirects) {
			DWORD option = WINHTTP_DISABLE_REDIRECTS;
			WinHttpSetOption(fRequest, WINHTTP_OPTION_DISABLE_FEATURE, &option,
				sizeof(option));
		}
		std::wstring headers;
		if (!range.empty())
			headers = L"Range: " + wide(range) + L"\r\n";
		if (!WinHttpSendRequest(fRequest,
				headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS
					: headers.c_str(),
				headers.empty() ? 0 : (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0,
				0, 0)
			|| !WinHttpReceiveResponse(fRequest, NULL)) {
			error = windows_error("Can't reach GitHub. Check the internet "
				"connection", GetLastError());
			return false;
		}
		DWORD size = sizeof(status);
		WinHttpQueryHeaders(fRequest,
			WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
			WINHTTP_NO_HEADER_INDEX);
		return true;
	}

	std::string Header(DWORD which)
	{
		DWORD size = 0;
		WinHttpQueryHeaders(fRequest, which, WINHTTP_HEADER_NAME_BY_INDEX,
			NULL, &size, WINHTTP_NO_HEADER_INDEX);
		if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
			return std::string();
		std::wstring value(size / sizeof(wchar_t), L'\0');
		if (!WinHttpQueryHeaders(fRequest, which, WINHTTP_HEADER_NAME_BY_INDEX,
				&value[0], &size, WINHTTP_NO_HEADER_INDEX))
			return std::string();
		value.resize(size / sizeof(wchar_t));
		return narrow(value);
	}

	// Reads up to \a size bytes; 0 at the end, -1 on an error.
	int64_t Read(void* buffer, DWORD size)
	{
		DWORD read = 0;
		if (!WinHttpReadData(fRequest, buffer, size, &read))
			return -1;
		return read;
	}

	bool ReadAll(std::string& body, size_t limit)
	{
		char buffer[16384];
		int64_t read;
		while ((read = Read(buffer, sizeof(buffer))) > 0) {
			body.append(buffer, (size_t)read);
			if (body.size() > limit)
				return false;
		}
		return read == 0;
	}

private:
	HINTERNET	fSession;
	HINTERNET	fConnection;
	HINTERNET	fRequest;
};

}	// namespace


// "bytes 0-11/851329876" gives 851329876; so does "bytes */851329876".
static int64_t
content_range_total(const std::string& header)
{
	size_t slash = header.rfind('/');
	if (slash == std::string::npos)
		return -1;
	return _strtoi64(header.c_str() + slash + 1, NULL, 10);
}


// "bytes 12-851329875/851329876" gives 12.
static int64_t
content_range_start(const std::string& header)
{
	long long start;
	return sscanf(header.c_str(), "bytes %lld-", &start) == 1 ? start : -1;
}


static bool
read_varint(const uint8_t*& data, const uint8_t* end, uint64_t& value)
{
	value = 0;
	for (int i = 0; i < 9 && data < end; i++) {
		uint8_t byte = *data++;
		value |= (uint64_t)(byte & 0x7f) << (7 * i);
		if ((byte & 0x80) == 0)
			return true;
	}
	return false;
}


// The size of the unpacked image, from the index of its .xz.
static bool
index_image_bytes(const std::string& index, int64_t& imageBytes)
{
	imageBytes = 0;
	if (index.empty() || index[0] != 0)
		return false;
	const uint8_t* data = (const uint8_t*)index.data() + 1;
	const uint8_t* end = (const uint8_t*)index.data() + index.size();
	uint64_t records;
	if (!read_varint(data, end, records))
		return false;
	for (uint64_t i = 0; i < records; i++) {
		uint64_t unpadded;
		uint64_t unpacked;
		if (!read_varint(data, end, unpadded)
			|| !read_varint(data, end, unpacked)) {
			return false;
		}
		imageBytes += (int64_t)unpacked;
	}
	return imageBytes > 0;
}


static std::string
file_url(const std::string& tag, const char* name)
{
	return kDownloadUrl + tag + "/" + name;
}


// "alpha1" as the person reads it: "Alpha 1". "rc1" is "RC 1".
static std::string
release_name(const std::string& word)
{
	size_t digits = word.find_first_of("0123456789");
	std::string name = word.substr(0, digits);
	if (name == "rc")
		name = "RC";
	else if (!name.empty())
		name[0] = (char)toupper((unsigned char)name[0]);
	if (digits != std::string::npos)
		name += (name.empty() ? "" : " ") + word.substr(digits);
	return name;
}


int
r5_release_latest(ReleaseInfo& info, std::string& error)
{
	Http http;
	DWORD status = 0;
	if (!http.Get(kLatestUrl, "", false, status, error))
		return 1;
	std::string location = http.Header(WINHTTP_QUERY_LOCATION);
	size_t tagAt = location.rfind("/tag/");
	if (status / 100 != 3 || tagAt == std::string::npos) {
		error = "GitHub didn't name R5's newest release";
		return 1;
	}
	info.tag = location.substr(tagAt + 5);
	for (char c : info.tag) {
		if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_') {
			error = "GitHub named an odd release: " + info.tag;
			return 1;
		}
	}
	// "r5-2026.1-alpha1-build10102": the version after "r5-", the build
	// after "build".
	info.version.clear();
	info.build.clear();
	if (info.tag.compare(0, 3, "r5-") == 0) {
		size_t end = info.tag.find('-', 3);
		info.version = info.tag.substr(3, end == std::string::npos
			? std::string::npos : end - 3);
		// The name of the release is between the two, when it has one.
		if (end != std::string::npos) {
			size_t next = info.tag.find('-', end + 1);
			std::string word = info.tag.substr(end + 1,
				next == std::string::npos ? std::string::npos : next - end - 1);
			if (!word.empty() && word.compare(0, 5, "build") != 0)
				info.version += " " + release_name(word);
		}
	}
	size_t build = info.tag.rfind("build");
	if (build != std::string::npos)
		info.build = info.tag.substr(build + 5);

	// The image's size: the .xz's stream footer (12 bytes) gives the size
	// of its index, which lists each block's unpacked size. GitHub's file
	// store refuses a range from the end ("bytes=-12", 501), so the first
	// byte gives the file's size and the footer is asked for by offset.
	std::wstring url = wide(file_url(info.tag, R5_IMAGE_XZ_NAME));
	std::string first;
	if (!http.Get(url, "bytes=0-0", true, status, error))
		return 1;
	if (status != 206 || !http.ReadAll(first, 1)) {
		error = "The release has no image that R5 Setup can read";
		return 1;
	}
	info.xzBytes = content_range_total(http.Header(WINHTTP_QUERY_CONTENT_RANGE));
	if (info.xzBytes < 32) {
		error = "The release has no image that R5 Setup can read";
		return 1;
	}
	char footerRange[64];
	snprintf(footerRange, sizeof(footerRange), "bytes=%lld-%lld",
		(long long)(info.xzBytes - 12), (long long)(info.xzBytes - 1));
	std::string footer;
	if (!http.Get(url, footerRange, true, status, error))
		return 1;
	if (status != 206 || !http.ReadAll(footer, 12) || footer.size() != 12
		|| footer[10] != 'Y' || footer[11] != 'Z') {
		error = "The release has no image that R5 Setup can read";
		return 1;
	}
	uint32_t backward;
	memcpy(&backward, footer.data() + 4, 4);
	int64_t indexSize = ((int64_t)backward + 1) * 4;
	int64_t indexStart = info.xzBytes - 12 - indexSize;
	if (info.xzBytes <= 0 || indexStart < 12 || indexSize > (1 << 20)) {
		error = "The release's image has an index R5 Setup can't read";
		return 1;
	}
	char range[64];
	snprintf(range, sizeof(range), "bytes=%lld-%lld", (long long)indexStart,
		(long long)(info.xzBytes - 13));
	std::string index;
	if (!http.Get(url, range, true, status, error))
		return 1;
	if (status != 206 || !http.ReadAll(index, (size_t)indexSize)
		|| (int64_t)index.size() != indexSize
		|| !index_image_bytes(index, info.imageBytes)) {
		error = "The release's image has an index R5 Setup can't read";
		return 1;
	}
	return 0;
}


static int64_t
file_size(const std::string& path)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExW(wide(path).c_str(), GetFileExInfoStandard,
			&data))
		return -1;
	return ((int64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}


/*!	Downloads \a url to \a path, through \a path.part, which keeps what
	an earlier attempt got. \a total is the file's size when it is known, or
	0.
*/
static int
download_file(Http& http, const std::string& url, const std::string& path,
	int64_t& done, int64_t total, const ProgressFunction& progress,
	std::string& error)
{
	if (file_size(path) >= 0)
		return 0;
	std::string part = path + ".part";
	int64_t have = std::max<int64_t>(file_size(part), 0);
	DWORD status = 0;
	int64_t size = -1;
	while (true) {
		char range[48];
		snprintf(range, sizeof(range), "bytes=%lld-", (long long)have);
		if (!http.Get(wide(url), have > 0 ? range : "", true, status, error))
			return 1;
		if (status == 200) {
			// The whole file, also when only the rest was asked for.
			have = 0;
			std::string length = http.Header(WINHTTP_QUERY_CONTENT_LENGTH);
			size = length.empty() ? -1 : _strtoi64(length.c_str(), NULL, 10);
			break;
		}
		std::string answer = http.Header(WINHTTP_QUERY_CONTENT_RANGE);
		size = content_range_total(answer);
		if (status == 206 && content_range_start(answer) == have
			&& (total <= 0 || size == total)) {
			break;
		}
		// Nothing after what we have: the part is the whole file.
		if (status == 416 && size == have && (total <= 0 || size == total))
			break;
		if (have == 0 || (status != 206 && status != 416)) {
			char text[96];
			snprintf(text, sizeof(text), "GitHub answered %lu for ",
				(unsigned long)status);
			error = text + url;
			return 1;
		}
		// What we have doesn't fit this file: from the start.
		have = 0;
	}
	if (total > 0)
		size = total;

	if (status != 416) {
		HANDLE file = CreateFileW(wide(part).c_str(), GENERIC_WRITE, 0, NULL,
			have > 0 ? OPEN_EXISTING : CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL, NULL);
		LARGE_INTEGER position;
		position.QuadPart = have;
		if (file == INVALID_HANDLE_VALUE
			|| !SetFilePointerEx(file, position, NULL, FILE_BEGIN)
			|| !SetEndOfFile(file)) {
			error = windows_error(("Can't write " + part).c_str(),
				GetLastError());
			if (file != INVALID_HANDLE_VALUE)
				CloseHandle(file);
			return 1;
		}
		std::vector<char> buffer(kBufferSize);
		done += have;
		int64_t read;
		while ((read = http.Read(buffer.data(), (DWORD)buffer.size())) > 0) {
			DWORD written;
			if (!WriteFile(file, buffer.data(), (DWORD)read, &written, NULL)
				|| written != read) {
				error = windows_error(("Can't write " + part).c_str(),
					GetLastError());
				CloseHandle(file);
				return 1;
			}
			have += read;
			done += read;
			if (progress)
				progress("download", done, total);
		}
		DWORD readError = read < 0 ? GetLastError() : ERROR_SUCCESS;
		bool flushed = FlushFileBuffers(file) != 0;
		DWORD flushError = GetLastError();
		CloseHandle(file);
		if (read < 0 || (size >= 0 && have < size)) {
			error = windows_error("The download stopped. Try again to "
				"continue where it stopped", readError);
			return 1;
		}
		if (!flushed) {
			error = windows_error(("Can't write " + part).c_str(),
				flushError);
			return 1;
		}
	}
	if (!MoveFileExW(wide(part).c_str(), wide(path).c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = windows_error(("Can't rename " + part).c_str(),
			GetLastError());
		return 1;
	}
	return 0;
}


static bool
read_file(const std::string& path, std::string& data, size_t limit)
{
	HANDLE file = CreateFileW(wide(path).c_str(), GENERIC_READ,
		FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	char buffer[4096];
	DWORD read;
	bool ok;
	data.clear();
	while ((ok = ReadFile(file, buffer, sizeof(buffer), &read, NULL) != 0)
		&& read > 0) {
		data.append(buffer, read);
		if (data.size() > limit) {
			ok = false;
			break;
		}
	}
	CloseHandle(file);
	return ok;
}


/*!	The files in \a folder all have the same names in every release. The
	file RELEASE says which one they are from; those of another release are
	deleted, and so are the checksums: they are small, and a damaged one
	would refuse every image.
*/
static int
prepare_folder(const std::string& folder, const std::string& tag,
	std::string& error)
{
	std::string mark = folder + "\\RELEASE";
	std::string have;
	bool same = read_file(mark, have, 256) && have == tag;
	const std::string image = folder + "\\" + R5_IMAGE_NAME;
	const std::string xz = folder + "\\" + R5_IMAGE_XZ_NAME;
	const std::string sums = folder + "\\" + R5_SUMS_NAME;
	const std::string signature = folder + "\\" + R5_SUMS_SIG_NAME;
	std::vector<std::string> old = { sums, sums + ".part", signature,
		signature + ".part" };
	if (!same) {
		old.insert(old.end(), { mark, xz, xz + ".part", image,
			image + ".part" });
	}
	for (const std::string& path : old) {
		if (!DeleteFileW(wide(path).c_str())
			&& GetLastError() != ERROR_FILE_NOT_FOUND
			&& GetLastError() != ERROR_PATH_NOT_FOUND) {
			error = windows_error(("Can't delete " + path).c_str(),
				GetLastError());
			return 1;
		}
	}
	if (same)
		return 0;

	HANDLE file = CreateFileW(wide(mark).c_str(), GENERIC_WRITE, 0, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD written = 0;
	bool ok = file != INVALID_HANDLE_VALUE
		&& WriteFile(file, tag.data(), (DWORD)tag.size(), &written, NULL)
		&& written == tag.size();
	if (!ok) {
		error = windows_error(("Can't write " + mark).c_str(),
			GetLastError());
	}
	if (file != INVALID_HANDLE_VALUE)
		CloseHandle(file);
	return ok ? 0 : 1;
}


int64_t
r5_release_bytes_to_come(const ReleaseInfo& info, const std::string& folder)
{
	int64_t bytes = info.xzBytes + info.imageBytes;
	std::string have;
	if (!read_file(folder + "\\RELEASE", have, 256) || have != info.tag)
		return bytes;
	const std::string xz = folder + "\\" + R5_IMAGE_XZ_NAME;
	bytes -= std::max<int64_t>(std::max(file_size(xz),
		file_size(xz + ".part")), 0);
	bytes -= std::max<int64_t>(file_size(folder + "\\" + R5_IMAGE_NAME), 0);
	return std::max<int64_t>(bytes, 0);
}


int
r5_release_download(const ReleaseInfo& info, const std::string& folder,
	const ProgressFunction& progress, std::string& error)
{
	CreateDirectoryW(wide(folder).c_str(), NULL);
	if (prepare_folder(folder, info.tag, error) != 0)
		return 1;
	Http http;
	int64_t done = 0;
	int64_t total = info.xzBytes;
	const char* small[] = { R5_SUMS_NAME, R5_SUMS_SIG_NAME };
	for (const char* name : small) {
		int64_t ignored = 0;
		if (download_file(http, file_url(info.tag, name),
				folder + "\\" + name, ignored, 0, nullptr, error) != 0)
			return 1;
	}
	return download_file(http, file_url(info.tag, R5_IMAGE_XZ_NAME),
		folder + "\\" + R5_IMAGE_XZ_NAME, done, total, progress, error);
}


// #pragma mark - Checks


namespace {

class Sha256 {
public:
	Sha256()
		:
		fAlgorithm(NULL),
		fHash(NULL)
	{
		if (BCryptOpenAlgorithmProvider(&fAlgorithm, BCRYPT_SHA256_ALGORITHM,
				NULL, 0) == 0)
			BCryptCreateHash(fAlgorithm, &fHash, NULL, 0, NULL, 0, 0);
	}

	~Sha256()
	{
		if (fHash != NULL)
			BCryptDestroyHash(fHash);
		if (fAlgorithm != NULL)
			BCryptCloseAlgorithmProvider(fAlgorithm, 0);
	}

	bool InitCheck() const { return fHash != NULL; }

	void Add(const void* data, size_t size)
	{
		BCryptHashData(fHash, (PUCHAR)data, (ULONG)size, 0);
	}

	std::string Hex()
	{
		uint8_t digest[32];
		BCryptFinishHash(fHash, digest, sizeof(digest), 0);
		char text[65];
		for (int i = 0; i < 32; i++)
			snprintf(text + 2 * i, 3, "%02x", digest[i]);
		return std::string(text, 64);
	}

private:
	BCRYPT_ALG_HANDLE	fAlgorithm;
	BCRYPT_HASH_HANDLE	fHash;
};

}	// namespace


// The R5 release key, from distro/release/r5-release-key.pem, built into
// the program as it is.
static bool
release_key(uint8_t key[32])
{
	HRSRC resource = FindResourceW(NULL, MAKEINTRESOURCEW(IDR_RELEASE_KEY),
		MAKEINTRESOURCEW(10));
	HGLOBAL data = resource != NULL ? LoadResource(NULL, resource) : NULL;
	const char* text = data != NULL ? (const char*)LockResource(data) : NULL;
	if (text == NULL)
		return false;
	std::string pem(text, SizeofResource(NULL, resource));
	BYTE der[64];
	DWORD size = sizeof(der);
	if (!CryptStringToBinaryA(pem.c_str(), (DWORD)pem.size(),
			CRYPT_STRING_BASE64HEADER, der, &size, NULL, NULL)
		|| size != sizeof(kEd25519Prefix) + 32
		|| memcmp(der, kEd25519Prefix, sizeof(kEd25519Prefix)) != 0)
		return false;
	memcpy(key, der + sizeof(kEd25519Prefix), 32);
	return true;
}


// "<hex>  <name>" lines.
static std::map<std::string, std::string>
parse_sums(const std::string& text)
{
	std::map<std::string, std::string> sums;
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.size() > 66 && line[64] == ' ') {
			size_t name = line.find_first_not_of(" *", 64);
			if (name != std::string::npos)
				sums[line.substr(name)] = line.substr(0, 64);
		}
		start = end + 1;
	}
	return sums;
}


/*!	Hashes \a file from its start to its end, and writes what it hashes to
	\a copy unless that is INVALID_HANDLE_VALUE.
*/
static int
hash_file(HANDLE file, HANDLE copy, std::string& hex,
	const ProgressFunction& progress, std::string& error)
{
	Sha256 sha;
	LARGE_INTEGER start = {};
	LARGE_INTEGER total = {};
	if (!sha.InitCheck() || !SetFilePointerEx(file, start, NULL, FILE_BEGIN)
		|| !GetFileSizeEx(file, &total)) {
		error = windows_error("Can't read the file", GetLastError());
		return 1;
	}
	int64_t done = 0;
	std::vector<char> buffer(kBufferSize);
	while (true) {
		DWORD read;
		if (!ReadFile(file, buffer.data(), (DWORD)buffer.size(), &read,
				NULL)) {
			error = windows_error("Can't read the file", GetLastError());
			return 1;
		}
		if (read == 0)
			break;
		sha.Add(buffer.data(), read);
		DWORD written;
		if (copy != INVALID_HANDLE_VALUE
			&& (!WriteFile(copy, buffer.data(), read, &written, NULL)
				|| written != read)) {
			error = windows_error("Can't write the image", GetLastError());
			return 1;
		}
		done += read;
		if (progress)
			progress("check", done, total.QuadPart);
	}
	hex = sha.Hex();
	return 0;
}


/*!	Unpacks \a in, an open .xz, to \a imagePath. */
static int
unpack(HANDLE in, const std::string& imagePath, std::string& hex,
	const ProgressFunction& progress, std::string& error)
{
	xz_crc32_init();
	xz_crc64_init();
	struct xz_dec* decoder = xz_dec_init(XZ_DYNALLOC, kXzDictionaryMax);
	Sha256 sha;
	std::string part = imagePath + ".part";
	LARGE_INTEGER start = {};
	LARGE_INTEGER total = {};
	HANDLE out = CreateFileW(wide(part).c_str(), GENERIC_WRITE, 0, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (decoder == NULL || !sha.InitCheck() || out == INVALID_HANDLE_VALUE
		|| !SetFilePointerEx(in, start, NULL, FILE_BEGIN)
		|| !GetFileSizeEx(in, &total)) {
		error = windows_error("Can't unpack the image", GetLastError());
		if (decoder != NULL)
			xz_dec_end(decoder);
		if (out != INVALID_HANDLE_VALUE)
			CloseHandle(out);
		return 1;
	}
	int64_t done = 0;
	std::vector<uint8_t> input(kBufferSize);
	std::vector<uint8_t> output(kBufferSize);
	struct xz_buf buffer = {};
	buffer.in = input.data();
	buffer.out = output.data();
	buffer.out_size = output.size();
	enum xz_ret result = XZ_OK;
	bool failed = false;
	while (!failed) {
		if (buffer.in_pos == buffer.in_size) {
			DWORD read = 0;
			if (!ReadFile(in, input.data(), (DWORD)input.size(), &read,
					NULL)) {
				error = windows_error("Can't read the file", GetLastError());
				failed = true;
				break;
			}
			buffer.in_size = read;
			buffer.in_pos = 0;
			done += read;
			if (progress)
				progress("unpack", done, total.QuadPart);
		}
		result = xz_dec_run(decoder, &buffer);
		if (buffer.out_pos == buffer.out_size || result != XZ_OK) {
			DWORD written;
			sha.Add(output.data(), buffer.out_pos);
			if (!WriteFile(out, output.data(), (DWORD)buffer.out_pos,
					&written, NULL) || written != buffer.out_pos) {
				error = windows_error("Can't write the image", GetLastError());
				failed = true;
				break;
			}
			buffer.out_pos = 0;
		}
		if (result == XZ_STREAM_END)
			break;
		if (result == XZ_BUF_ERROR) {
			// The input ended before the stream did.
			error = "The file is not complete";
			failed = true;
		} else if (result != XZ_OK) {
			char text[64];
			snprintf(text, sizeof(text), "The image is damaged (xz %d)",
				(int)result);
			error = text;
			failed = true;
		}
	}
	xz_dec_end(decoder);
	if (!failed && !FlushFileBuffers(out)) {
		error = windows_error("Can't write the image", GetLastError());
		failed = true;
	}
	CloseHandle(out);
	if (failed) {
		DeleteFileW(wide(part).c_str());
		return 1;
	}
	if (!MoveFileExW(wide(part).c_str(), wide(imagePath).c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = windows_error("Can't rename the image", GetLastError());
		return 1;
	}
	hex = sha.Hex();
	return 0;
}


static bool
ends_with(const std::string& text, const char* end)
{
	size_t length = strlen(end);
	return text.size() >= length
		&& _stricmp(text.c_str() + text.size() - length, end) == 0;
}


static std::wstring
full_path(const std::string& path)
{
	std::wstring name = wide(path);
	DWORD size = GetFullPathNameW(name.c_str(), 0, NULL, NULL);
	std::wstring full(size, L'\0');
	if (size > 0)
		full.resize(GetFullPathNameW(name.c_str(), size, &full[0], NULL));
	return full;
}


static bool
is_in_folder(const std::string& file, const std::string& folder)
{
	std::wstring path = full_path(file);
	std::wstring parent = full_path(folder);
	while (!parent.empty() && parent.back() == L'\\')
		parent.pop_back();
	size_t slash = path.find_last_of(L'\\');
	return !parent.empty() && slash != std::wstring::npos
		&& _wcsicmp(path.substr(0, slash).c_str(), parent.c_str()) == 0;
}


/*!	The .iso the person has. One in \a workFolder is checked where it is;
	another is copied there, and what is copied is what is checked.
*/
static int
check_image(HANDLE file, const std::string& path,
	const std::string& workFolder, const std::string& expected,
	std::string& imagePath, const ProgressFunction& progress,
	std::string& error)
{
	bool inPlace = is_in_folder(path, workFolder);
	imagePath = inPlace ? path : workFolder + "\\" + R5_IMAGE_NAME;
	std::string part = imagePath + ".part";
	HANDLE copy = INVALID_HANDLE_VALUE;
	if (!inPlace) {
		copy = CreateFileW(wide(part).c_str(), GENERIC_WRITE, 0, NULL,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (copy == INVALID_HANDLE_VALUE) {
			error = windows_error("Can't write the image", GetLastError());
			return 1;
		}
	}
	std::string hex;
	int status = hash_file(file, copy, hex, progress, error);
	if (status == 0 && hex != expected) {
		error = "This file is not the R5 image of that release";
		status = 1;
	}
	if (inPlace)
		return status;

	if (status == 0 && !FlushFileBuffers(copy)) {
		error = windows_error("Can't write the image", GetLastError());
		status = 1;
	}
	CloseHandle(copy);
	if (status == 0
		&& !MoveFileExW(wide(part).c_str(), wide(imagePath).c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		error = windows_error("Can't rename the image", GetLastError());
		status = 1;
	}
	if (status != 0)
		DeleteFileW(wide(part).c_str());
	return status;
}


// \a size bytes at \a offset of \a file.
static bool
read_at(HANDLE file, int64_t offset, size_t size, std::string& data)
{
	LARGE_INTEGER where;
	where.QuadPart = offset;
	data.resize(size);
	DWORD read = 0;
	return size > 0 && SetFilePointerEx(file, where, NULL, FILE_BEGIN)
		&& ReadFile(file, &data[0], (DWORD)size, &read, NULL) && read == size;
}


int
r5_file_image_bytes(const std::string& path, int64_t& imageBytes,
	std::string& error)
{
	imageBytes = 0;
	int64_t size = file_size(path);
	if (size < 0) {
		error = windows_error(("Can't read " + path).c_str(), GetLastError());
		return 1;
	}
	if (ends_with(path, ".iso")) {
		imageBytes = size;
		return 0;
	}
	HANDLE file = CreateFileW(wide(path).c_str(), GENERIC_READ,
		FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		error = windows_error(("Can't read " + path).c_str(), GetLastError());
		return 1;
	}
	// As in r5_release_latest(): the footer, then the index before it.
	bool good = false;
	std::string footer;
	if (size >= 32 && read_at(file, size - 12, 12, footer)
		&& footer[10] == 'Y' && footer[11] == 'Z') {
		uint32_t backward;
		memcpy(&backward, footer.data() + 4, 4);
		int64_t indexSize = ((int64_t)backward + 1) * 4;
		int64_t indexStart = size - 12 - indexSize;
		std::string index;
		good = indexStart >= 12 && indexSize <= (1 << 20)
			&& read_at(file, indexStart, (size_t)indexSize, index)
			&& index_image_bytes(index, imageBytes);
	}
	CloseHandle(file);
	if (!good) {
		error = path + " is not a complete .xz file";
		return 1;
	}
	return 0;
}


int
r5_release_verify(const std::string& folder, const std::string& path,
	const std::string& workFolder, std::string& imagePath,
	const ProgressFunction& progress, std::string& error)
{
	std::string sums;
	std::string signature;
	if (!read_file(folder + "\\" + R5_SUMS_NAME, sums, 1 << 16)
		|| !read_file(folder + "\\" + R5_SUMS_SIG_NAME, signature, 64)
		|| signature.size() != 64) {
		error = "SHA256SUMS and SHA256SUMS.sig are needed next to the file. "
			"Download them from the same release.";
		return 1;
	}
	uint8_t key[32];
	if (!release_key(key)) {
		error = "R5 Setup's release key is damaged";
		return 1;
	}
	if (crypto_ed25519_check((const uint8_t*)signature.data(), key,
			(const uint8_t*)sums.data(), sums.size()) != 0) {
		error = "SHA256SUMS is not signed with the R5 release key";
		return 1;
	}
	std::map<std::string, std::string> hashes = parse_sums(sums);
	std::string xzHash = hashes[R5_IMAGE_XZ_NAME];
	std::string imageHash = hashes[R5_IMAGE_NAME];
	if (xzHash.empty() || imageHash.empty()) {
		error = "SHA256SUMS doesn't list R5's image";
		return 1;
	}

	// Open from the check to the end of the unpacking, and nobody else may
	// write it meanwhile.
	HANDLE file = CreateFileW(wide(path).c_str(), GENERIC_READ,
		FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (file == INVALID_HANDLE_VALUE) {
		error = windows_error(("Can't read " + path).c_str(), GetLastError());
		return 1;
	}
	if (ends_with(path, ".iso")) {
		// Already unpacked: only the image is checked.
		int status = check_image(file, path, workFolder, imageHash, imagePath,
			progress, error);
		CloseHandle(file);
		return status;
	}

	std::string hex;
	if (hash_file(file, INVALID_HANDLE_VALUE, hex, progress, error) != 0) {
		CloseHandle(file);
		return 1;
	}
	if (hex != xzHash) {
		CloseHandle(file);
		if (is_in_folder(path, workFolder)) {
			DeleteFileW(wide(path).c_str());
			error = "The download is damaged. R5 Setup deleted it; download "
				"it again";
		} else {
			error = "This file is damaged, or it is not the R5 image of that "
				"release";
		}
		return 1;
	}
	imagePath = workFolder + "\\" + R5_IMAGE_NAME;
	int status = unpack(file, imagePath, hex, progress, error);
	CloseHandle(file);
	if (status != 0)
		return 1;
	if (hex != imageHash) {
		DeleteFileW(wide(imagePath).c_str());
		error = "The unpacked image is damaged. R5 Setup deleted it";
		return 1;
	}
	return 0;
}

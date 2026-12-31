/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CastFileServer.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <new>


// How often a thread that waits looks whether it has to stop.
static const int kLookAgain = 250;
static const size_t kChunk = 64 * 1024;


#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif


/*!	What a path gives: an open file, or bytes in memory. The server has a
	reference, and so has every connection that reads it.
*/
struct CastFileServer::Item {
	int			references;
	bool		dropped;
	int			file;
	std::string	data;
	int64_t		size;
	std::string	type;
	std::string	secret;
};


static int64_t
now()
{
	struct timespec time;
	clock_gettime(CLOCK_MONOTONIC, &time);
	return time.tv_sec * 1000000LL + time.tv_nsec / 1000;
}


static bool
same_secret(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;
	unsigned char different = 0;
	for (size_t i = 0; i < a.size(); i++)
		different |= (unsigned char)(a[i] ^ b[i]);
	return different == 0;
}


/*!	The digits of \a text as a number. False when there is something else, or
	when it does not fit.
*/
static bool
parse_number(const std::string& text, int64_t& _value)
{
	if (text.empty() || text.size() > 18)
		return false;
	_value = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] < '0' || text[i] > '9')
			return false;
		_value = _value * 10 + (text[i] - '0');
	}
	return true;
}


/*!	The value of the header \a name. False when it is not there. */
static bool
header_value(const std::string& request, const char* name, std::string& _value)
{
	const size_t length = strlen(name);
	size_t line = request.find("\r\n");
	while (line != std::string::npos) {
		line += 2;
		size_t end = request.find("\r\n", line);
		if (end == std::string::npos)
			return false;
		if (end - line > length && request[line + length] == ':'
			&& strncasecmp(request.c_str() + line, name, length) == 0) {
			size_t from = line + length + 1;
			while (from < end && (request[from] == ' ' || request[from] == '\t'))
				from++;
			size_t to = end;
			while (to > from
				&& (request[to - 1] == ' ' || request[to - 1] == '\t')) {
				to--;
			}
			_value = request.substr(from, to - from);
			return true;
		}
		line = end;
	}
	return false;
}


// #pragma mark - CastFileServer


CastFileServer::CastFileServer()
	:
	fThread(),
	fRunning(false),
	fStopping(false),
	fListener(-1),
	fLocal(0),
	fPeer(0),
	fPort(0),
	fRequestTimeout(kCastRequestTimeout),
	fFile(NULL),
	fPicture(NULL),
	fSent(0)
{
	pthread_mutex_init(&fLock, NULL);
	pthread_cond_init(&fChanged, NULL);
	for (int i = 0; i < kCastMaxConnections; i++) {
		fConnections[i].socket = -1;
		fConnections[i].progress = 0;
		fConnections[i].item = NULL;
	}
}


CastFileServer::~CastFileServer()
{
	Stop();
	pthread_mutex_lock(&fLock);
	_DropItem(fFile);
	_DropItem(fPicture);
	pthread_mutex_unlock(&fLock);
	pthread_cond_destroy(&fChanged);
	pthread_mutex_destroy(&fLock);
}


int
CastFileServer::Start(in_addr_t local, in_addr_t peer, int64_t requestTimeout)
{
	if (fRunning)
		return EALREADY;
	// Never on all addresses, and never for everybody.
	if (local == htonl(INADDR_ANY) || peer == htonl(INADDR_ANY))
		return EINVAL;

	int listener = socket(AF_INET, SOCK_STREAM, 0);
	if (listener < 0)
		return errno;
	fcntl(listener, F_SETFD, FD_CLOEXEC);

	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = local;
	address.sin_port = 0;
	socklen_t length = sizeof(address);
	if (bind(listener, (struct sockaddr*)&address, sizeof(address)) != 0
		|| listen(listener, kCastMaxConnections) != 0
		|| getsockname(listener, (struct sockaddr*)&address, &length) != 0) {
		const int error = errno;
		close(listener);
		return error;
	}
	// A client that goes away between poll() and accept() must not leave this
	// thread waiting there.
	fcntl(listener, F_SETFL, fcntl(listener, F_GETFL, 0) | O_NONBLOCK);

	fListener = listener;
	fLocal = local;
	fPeer = peer;
	fPort = ntohs(address.sin_port);
	fRequestTimeout = requestTimeout;
	fStopping = false;
	const int error = pthread_create(&fThread, NULL, &_ListenEntry, this);
	if (error != 0) {
		close(listener);
		fListener = -1;
		return error;
	}
	fRunning = true;
	return 0;
}


void
CastFileServer::Stop()
{
	if (!fRunning)
		return;

	pthread_mutex_lock(&fLock);
	fStopping = true;
	for (int i = 0; i < kCastMaxConnections; i++) {
		if (fConnections[i].socket >= 0)
			shutdown(fConnections[i].socket, SHUT_RDWR);
	}
	pthread_mutex_unlock(&fLock);
	pthread_join(fThread, NULL);

	// Nobody adds a connection any more.
	pthread_mutex_lock(&fLock);
	for (int i = 0; i < kCastMaxConnections; i++) {
		while (fConnections[i].socket >= 0)
			pthread_cond_wait(&fChanged, &fLock);
	}
	pthread_mutex_unlock(&fLock);

	close(fListener);
	fListener = -1;
	fRunning = false;
}


int
CastFileServer::SetFile(int file, const char* type, const std::string& secret)
{
	struct stat info;
	if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode)) {
		close(file);
		return EINVAL;
	}
	Item* item = new(std::nothrow) Item;
	if (item == NULL) {
		close(file);
		return ENOMEM;
	}
	item->references = 1;
	item->dropped = false;
	item->file = file;
	item->size = info.st_size;
	item->type = type;
	item->secret = secret;

	pthread_mutex_lock(&fLock);
	_DropItem(fFile);
	fFile = item;
	fSent = 0;
	pthread_mutex_unlock(&fLock);
	return 0;
}


void
CastFileServer::SetPicture(const std::string& data, const char* type,
	const std::string& secret)
{
	Item* item = new(std::nothrow) Item;
	if (item == NULL)
		return;
	item->references = 1;
	item->dropped = false;
	item->file = -1;
	item->data = data;
	item->size = (int64_t)data.size();
	item->type = type;
	item->secret = secret;

	pthread_mutex_lock(&fLock);
	_DropItem(fPicture);
	fPicture = item;
	pthread_mutex_unlock(&fLock);
}


std::string
CastFileServer::FileURL()
{
	pthread_mutex_lock(&fLock);
	const std::string url = _URL(fFile);
	pthread_mutex_unlock(&fLock);
	return url;
}


std::string
CastFileServer::PictureURL()
{
	pthread_mutex_lock(&fLock);
	const std::string url = _URL(fPicture);
	pthread_mutex_unlock(&fLock);
	return url;
}


int64_t
CastFileServer::BytesSent()
{
	pthread_mutex_lock(&fLock);
	const int64_t sent = fSent;
	pthread_mutex_unlock(&fLock);
	return sent;
}


// #pragma mark - the listening thread


/*static*/ void*
CastFileServer::_ListenEntry(void* self)
{
	((CastFileServer*)self)->_Listen();
	return NULL;
}


void
CastFileServer::_Listen()
{
	for (;;) {
		pthread_mutex_lock(&fLock);
		const bool stop = fStopping;
		pthread_mutex_unlock(&fLock);
		if (stop)
			return;

		struct pollfd descriptor;
		descriptor.fd = fListener;
		descriptor.events = POLLIN;
		descriptor.revents = 0;
		if (poll(&descriptor, 1, kLookAgain) <= 0)
			continue;

		struct sockaddr_in address;
		memset(&address, 0, sizeof(address));
		socklen_t length = sizeof(address);
		const int client = accept(fListener, (struct sockaddr*)&address,
			&length);
		if (client < 0) {
			// Without memory or descriptors this comes back at once.
			if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
				usleep(kLookAgain * 1000);
			continue;
		}
		// Somebody else: closed before anything is read.
		if (address.sin_family != AF_INET || address.sin_addr.s_addr != fPeer) {
			close(client);
			continue;
		}
		fcntl(client, F_SETFD, FD_CLOEXEC);
		fcntl(client, F_SETFL, fcntl(client, F_GETFL, 0) | O_NONBLOCK);
		const int on = 1;
		setsockopt(client, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));

		pthread_mutex_lock(&fLock);
		int slot = -1;
		int slowest = 0;
		for (int i = 0; i < kCastMaxConnections; i++) {
			if (fConnections[i].socket < 0) {
				slot = i;
				break;
			}
			if (fConnections[i].progress < fConnections[slowest].progress)
				slowest = i;
		}
		if (slot < 0 || fStopping) {
			// The TV may leave old connections open when it seeks. The one that
			// has stood still the longest makes room for its next try.
			if (slot < 0)
				shutdown(fConnections[slowest].socket, SHUT_RDWR);
			pthread_mutex_unlock(&fLock);
			close(client);
			continue;
		}
		fConnections[slot].socket = client;
		fConnections[slot].progress = now();
		fConnections[slot].item = NULL;

		pthread_attr_t attributes;
		pthread_attr_init(&attributes);
		pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
		void** arguments = new(std::nothrow) void*[2];
		pthread_t thread;
		bool started = false;
		if (arguments != NULL) {
			arguments[0] = this;
			arguments[1] = (void*)(intptr_t)slot;
			started = pthread_create(&thread, &attributes, &_ClientEntry,
				arguments) == 0;
		}
		pthread_attr_destroy(&attributes);
		if (!started) {
			delete[] arguments;
			fConnections[slot].socket = -1;
			close(client);
		}
		pthread_mutex_unlock(&fLock);
	}
}


// #pragma mark - one connection


/*static*/ void*
CastFileServer::_ClientEntry(void* data)
{
	void** arguments = (void**)data;
	CastFileServer* self = (CastFileServer*)arguments[0];
	const int slot = (int)(intptr_t)arguments[1];
	delete[] arguments;

	self->_Serve(slot);

	pthread_mutex_lock(&self->fLock);
	close(self->fConnections[slot].socket);
	self->fConnections[slot].socket = -1;
	if (self->fConnections[slot].item != NULL) {
		_Release(self->fConnections[slot].item);
		self->fConnections[slot].item = NULL;
	}
	// The last use of "self": Stop() goes on when it has the lock.
	pthread_cond_broadcast(&self->fChanged);
	pthread_mutex_unlock(&self->fLock);
	return NULL;
}


/*!	One request for one connection: the answer says that it closes. */
void
CastFileServer::_Serve(int slot)
{
	std::string request;
	if (!_ReadRequest(slot, request))
		return;

	const size_t end = request.find("\r\n");
	const std::string line = request.substr(0, end);
	const size_t space = line.find(' ');
	const size_t last = line.rfind(' ');
	if (space == std::string::npos || last == space
		|| line.compare(last + 1, 7, "HTTP/1.") != 0) {
		_Answer(slot, "400 Bad Request");
		return;
	}
	const std::string method = line.substr(0, space);
	const bool head = method == "HEAD";
	if (!head && method != "GET") {
		_Answer(slot, "405 Method Not Allowed", "Allow: GET, HEAD\r\n");
		return;
	}
	Item* item = _Find(slot, line.substr(space + 1, last - space - 1));
	if (item == NULL) {
		_Answer(slot, "404 Not Found");
		return;
	}
	std::string range;
	header_value(request, "Range", range);
	_SendItem(slot, item, head, range);
}


bool
CastFileServer::_ReadRequest(int slot, std::string& _request)
{
	const int socket = fConnections[slot].socket;
	const int64_t deadline = now() + fRequestTimeout;
	char buffer[1024];
	while (now() < deadline) {
		if (_Stopped(slot))
			return false;
		struct pollfd descriptor;
		descriptor.fd = socket;
		descriptor.events = POLLIN;
		descriptor.revents = 0;
		if (poll(&descriptor, 1, kLookAgain) <= 0)
			continue;
		const ssize_t got = recv(socket, buffer, sizeof(buffer), 0);
		if (got < 0 && (errno == EINTR || errno == EAGAIN
				|| errno == EWOULDBLOCK)) {
			continue;
		}
		if (got <= 0)
			return false;
		_request.append(buffer, (size_t)got);
		const size_t end = _request.find("\r\n\r\n");
		if (end != std::string::npos) {
			_request.erase(end + 4);
			return end + 4 <= kCastMaxRequest
				&& _request.find('\0') == std::string::npos;
		}
		if (_request.size() > kCastMaxRequest)
			return false;
	}
	return false;
}


bool
CastFileServer::_Send(int slot, const char* data, size_t size)
{
	const int socket = fConnections[slot].socket;
	while (size > 0) {
		if (_Stopped(slot))
			return false;
		// A TV that is paused reads nothing, for as long as that takes.
		struct pollfd descriptor;
		descriptor.fd = socket;
		descriptor.events = POLLOUT;
		descriptor.revents = 0;
		if (poll(&descriptor, 1, kLookAgain) <= 0)
			continue;
		const ssize_t sent = send(socket, data, size, MSG_NOSIGNAL);
		if (sent < 0 && (errno == EINTR || errno == EAGAIN
				|| errno == EWOULDBLOCK)) {
			continue;
		}
		if (sent <= 0)
			return false;
		data += sent;
		size -= (size_t)sent;
		_Progress(slot, 0, false);
	}
	return true;
}


void
CastFileServer::_Answer(int slot, const char* status, const std::string& more)
{
	const std::string answer = std::string("HTTP/1.1 ") + status + "\r\n" + more
		+ "Content-Length: 0\r\nConnection: close\r\n\r\n";
	_Send(slot, answer.data(), answer.size());
}


void
CastFileServer::_SendItem(int slot, Item* item, bool head,
	const std::string& rangeText)
{
	const Range range = _ParseRange(rangeText, item->size);
	char text[128];
	if (!range.possible) {
		snprintf(text, sizeof(text), "Content-Range: bytes */%lld\r\n",
			(long long)item->size);
		_Answer(slot, "416 Range Not Satisfiable", text);
		return;
	}

	const int64_t length = range.to - range.from + 1;
	std::string answer = range.partial
		? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
	answer += "Content-Type: " + item->type + "\r\n";
	snprintf(text, sizeof(text), "Content-Length: %lld\r\n", (long long)length);
	answer += text;
	if (range.partial) {
		snprintf(text, sizeof(text), "Content-Range: bytes %lld-%lld/%lld\r\n",
			(long long)range.from, (long long)range.to, (long long)item->size);
		answer += text;
	}
	// The player on the TV is a web page of Google, so the browser there asks
	// for this line before it gives the page any bytes.
	answer += "Accept-Ranges: bytes\r\nAccess-Control-Allow-Origin: *\r\n"
		"Cache-Control: no-store\r\nConnection: close\r\n\r\n";
	if (!_Send(slot, answer.data(), answer.size()) || head)
		return;

	if (item->file < 0) {
		_Send(slot, item->data.data() + range.from, (size_t)length);
		return;
	}
	char* buffer = (char*)malloc(kChunk);
	if (buffer == NULL)
		return;
	int64_t at = range.from;
	while (at <= range.to) {
		const int64_t left = range.to - at + 1;
		const size_t want = left < (int64_t)kChunk ? (size_t)left : kChunk;
		const ssize_t got = pread(item->file, buffer, want, at);
		if (got < 0 && errno == EINTR)
			continue;
		// The file became shorter: the connection ends before its length, so
		// the TV sees that something is missing.
		if (got <= 0 || !_Send(slot, buffer, (size_t)got))
			break;
		at += got;
		_Progress(slot, got, true);
	}
	free(buffer);
}


/*!	The item behind \a path, with a reference for this connection. */
CastFileServer::Item*
CastFileServer::_Find(int slot, const std::string& path)
{
	if (path.empty() || path[0] != '/')
		return NULL;
	const std::string secret = path.substr(1);

	pthread_mutex_lock(&fLock);
	Item* item = NULL;
	if (fFile != NULL && same_secret(fFile->secret, secret))
		item = fFile;
	else if (fPicture != NULL && same_secret(fPicture->secret, secret))
		item = fPicture;
	if (item != NULL) {
		item->references++;
		fConnections[slot].item = item;
	}
	pthread_mutex_unlock(&fLock);
	return item;
}


void
CastFileServer::_Progress(int slot, int64_t sent, bool file)
{
	pthread_mutex_lock(&fLock);
	fConnections[slot].progress = now();
	if (file && fConnections[slot].item == fFile)
		fSent += sent;
	pthread_mutex_unlock(&fLock);
}


bool
CastFileServer::_Stopped(int slot)
{
	pthread_mutex_lock(&fLock);
	const Item* item = fConnections[slot].item;
	const bool stopped = fStopping || (item != NULL && item->dropped);
	pthread_mutex_unlock(&fLock);
	return stopped;
}


/*!	With the lock held. */
void
CastFileServer::_DropItem(Item*& item)
{
	if (item == NULL)
		return;
	item->dropped = true;
	for (int i = 0; i < kCastMaxConnections; i++) {
		if (fConnections[i].socket >= 0 && fConnections[i].item == item)
			shutdown(fConnections[i].socket, SHUT_RDWR);
	}
	_Release(item);
	item = NULL;
}


/*!	With the lock held. */
/*static*/ void
CastFileServer::_Release(Item* item)
{
	if (--item->references > 0)
		return;
	if (item->file >= 0)
		close(item->file);
	delete item;
}


/*!	One range, as RFC 9110 has it: "bytes=5-9", "bytes=5-" or "bytes=-5". A
	header that says something else, or asks for more than one range, is as if it
	was not there: the answer is then the whole file, which is allowed.
*/
/*static*/ CastFileServer::Range
CastFileServer::_ParseRange(const std::string& text, int64_t size)
{
	Range range;
	range.from = 0;
	range.to = size - 1;
	range.partial = false;
	range.possible = true;

	if (strncasecmp(text.c_str(), "bytes=", 6) != 0)
		return range;
	const std::string part = text.substr(6);
	const size_t dash = part.find('-');
	if (dash == std::string::npos)
		return range;
	const std::string first = part.substr(0, dash);
	const std::string last = part.substr(dash + 1);

	int64_t from;
	int64_t to = size - 1;
	if (first.empty()) {
		int64_t count;
		if (!parse_number(last, count))
			return range;
		if (count == 0 || size == 0) {
			range.possible = false;
			return range;
		}
		from = count < size ? size - count : 0;
	} else {
		if (!parse_number(first, from)
			|| (!last.empty() && !parse_number(last, to)) || (!last.empty()
				&& to < from)) {
			return range;
		}
		if (from >= size) {
			range.possible = false;
			return range;
		}
		if (to >= size)
			to = size - 1;
	}
	range.from = from;
	range.to = to;
	range.partial = true;
	return range;
}


/*!	With the lock held. */
std::string
CastFileServer::_URL(const Item* item)
{
	if (item == NULL || fPort == 0)
		return "";
	struct in_addr address;
	address.s_addr = fLocal;
	char host[INET_ADDRSTRLEN];
	if (inet_ntop(AF_INET, &address, host, sizeof(host)) == NULL)
		return "";
	char url[64];
	snprintf(url, sizeof(url), "http://%s:%u/", host, (unsigned)fPort);
	return url + item->secret;
}

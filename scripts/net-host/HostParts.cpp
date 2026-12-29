/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): what BHttpRequest and the
// Online Accounts Kit need from the system, on Linux.


#include "HostParts.h"

#include <FindDirectory.h>
#include <Invoker.h>
#include <KeyStore.h>
#include <Looper.h>
#include <OS.h>
#include <Path.h>
#include <openssl/sha.h>
#include <ProxySecureSocket.h>
#include <R5Admin.h>
#include <UnicodeChar.h>
#include <Url.h>

#include <HttpRequest.h>
#include <UrlProtocolRoster.h>

#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <map>
#include <mutex>
#include <condition_variable>
#include <vector>


uint16 gServerPort = 0;
void (*gBrowser)(const char* url) = NULL;
int32 gKeyCount = 0;
status_t gKeyStoreAnswer = B_OK;


// #pragma mark - threads


namespace {

struct Thread {
	pthread_t			thread;
	thread_func			function;
	void*				data;
	bool				started = false;
	bool				ended = false;
	status_t			result = B_OK;
};

std::mutex sThreadLock;
std::condition_variable sThreadEnded;
std::map<thread_id, Thread*> sThreads;
thread_id sNextThread = 1000;


void*
run_thread(void* _thread)
{
	Thread* thread = static_cast<Thread*>(_thread);
	status_t result = thread->function(thread->data);
	std::lock_guard<std::mutex> locker(sThreadLock);
	thread->result = result;
	thread->ended = true;
	sThreadEnded.notify_all();
	return NULL;
}

}	// namespace


extern "C" thread_id
spawn_thread(thread_func function, const char* name, int32 priority,
	void* data)
{
	std::lock_guard<std::mutex> locker(sThreadLock);
	Thread* thread = new Thread;
	thread->function = function;
	thread->data = data;
	sThreads[++sNextThread] = thread;
	return sNextThread;
}


extern "C" status_t
resume_thread(thread_id id)
{
	std::lock_guard<std::mutex> locker(sThreadLock);
	auto found = sThreads.find(id);
	if (found == sThreads.end())
		return B_BAD_THREAD_ID;
	found->second->started = true;
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	// As small as a thread's stack in R5, so that a stack that is used up
	// shows here too.
	pthread_attr_setstacksize(&attributes, 256 * 1024);
	pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
	return pthread_create(&found->second->thread, &attributes, run_thread,
		found->second) == 0 ? B_OK : B_ERROR;
}


extern "C" status_t
wait_for_thread_etc(thread_id id, uint32 flags, bigtime_t timeout,
	status_t* _result)
{
	std::unique_lock<std::mutex> locker(sThreadLock);
	auto found = sThreads.find(id);
	if (found == sThreads.end())
		return B_BAD_THREAD_ID;
	Thread* thread = found->second;
	if (!thread->started) {
		locker.unlock();
		resume_thread(id);
		locker.lock();
	}
	if (timeout == B_INFINITE_TIMEOUT)
		sThreadEnded.wait(locker, [thread] { return thread->ended; });
	else if (!sThreadEnded.wait_for(locker,
			std::chrono::microseconds(timeout),
			[thread] { return thread->ended; })) {
		return B_TIMED_OUT;
	}
	if (_result != NULL)
		*_result = thread->result;
	sThreads.erase(id);
	delete thread;
	return B_OK;
}


extern "C" status_t
wait_for_thread(thread_id id, status_t* _result)
{
	return wait_for_thread_etc(id, 0, B_INFINITE_TIMEOUT, _result);
}


extern "C" status_t
kill_thread(thread_id id)
{
	return B_OK;
}


extern "C" int
send_signal(thread_id id, unsigned int signal)
{
	// Disconnect() ends the read already.
	return 0;
}


extern "C" bigtime_t
real_time_clock_usecs()
{
	timeval now;
	gettimeofday(&now, NULL);
	return now.tv_sec * 1000000LL + now.tv_usec;
}


// #pragma mark - network


BNetworkAddress::BNetworkAddress()
	:
	fPort(0),
	fRealPort(0),
	fStatus(B_NO_INIT)
{
}


BNetworkAddress::BNetworkAddress(const char* host, uint16 port)
	:
	fHost(host),
	fPort(port),
	fRealPort(port),
	fStatus(B_OK)
{
	if (fHost == "127.0.0.1" || fHost == "localhost")
		return;
	if (fHost.EndsWith(".example") && fHost != "nowhere.example")
		fRealPort = gServerPort;
	else
		fStatus = B_NAME_NOT_FOUND;
}


BAbstractSocket::BAbstractSocket()
	:
	fSocket(-1),
	fTimeout(B_INFINITE_TIMEOUT)
{
}


BAbstractSocket::~BAbstractSocket()
{
	if (fSocket >= 0)
		close(fSocket);
}


status_t
BAbstractSocket::Connect(const BNetworkAddress& peer, bigtime_t timeout)
{
	fSocket = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = htons(peer.RealPort());
	if (connect(fSocket, (sockaddr*)&address, sizeof(address)) != 0)
		return B_ERROR;
	return SetTimeout(fTimeout);
}


void
BAbstractSocket::Disconnect()
{
	if (fSocket >= 0)
		shutdown(fSocket, SHUT_RDWR);
}


status_t
BAbstractSocket::SetTimeout(bigtime_t timeout)
{
	fTimeout = timeout;
	if (fSocket >= 0 && timeout != B_INFINITE_TIMEOUT) {
		timeval value = { (time_t)(timeout / 1000000),
			(suseconds_t)(timeout % 1000000) };
		setsockopt(fSocket, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof(value));
	}
	return B_OK;
}


ssize_t
BAbstractSocket::Read(void* buffer, size_t size)
{
	ssize_t bytes = recv(fSocket, buffer, size, 0);
	return bytes >= 0 ? bytes : B_TIMED_OUT;
}


ssize_t
BAbstractSocket::Write(const void* buffer, size_t size)
{
	ssize_t bytes = send(fSocket, buffer, size, MSG_NOSIGNAL);
	return bytes >= 0 ? bytes : B_ERROR;
}


status_t
BSecureSocket::Connect(const BNetworkAddress& peer, bigtime_t timeout)
{
	if (peer.HostName() == "badcert.example")
		return B_NOT_ALLOWED;
	return BSocket::Connect(peer, timeout);
}


bool
BSecureSocket::CertificateVerificationFailed(BCertificate&, const char*)
{
	return false;
}


/*static*/ BPrivate::Network::BUrlRequest*
BPrivate::Network::BUrlProtocolRoster::MakeRequest(const BUrl& url,
	BDataIO* output, BUrlProtocolListener* listener, BUrlContext* context)
{
	if (url.Protocol() == "http" || url.Protocol() == "https") {
		return new BHttpRequest(url, output, url.Protocol() == "https",
			"HTTP", listener, context);
	}
	return NULL;
}


status_t
BUrl::OpenWithPreferredApplication(bool) const
{
	if (gBrowser == NULL)
		return B_ERROR;
	gBrowser(UrlString().String());
	return B_OK;
}


status_t
BUrl::IDNAToAscii()
{
	return B_NOT_SUPPORTED;
}


/*static*/ void
BUnicodeChar::ToUTF8(uint32 c, char** out)
{
	char* text = *out;
	if (c < 0x80)
		*text++ = c;
	else {
		int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
		static const uint8 kStart[] = { 0, 0xc0, 0xe0, 0xf0 };
		*text++ = kStart[more] | c >> (6 * more);
		while (more-- > 0)
			*text++ = 0x80 | ((c >> (6 * more)) & 0x3f);
	}
	*out = text;
}


// #pragma mark - key store


static std::mutex sKeyLock;
static std::vector<BKey> sKeys;


status_t
BKeyStore::AddKeyring(const char*)
{
	return B_OK;
}


status_t
BKeyStore::GetKey(const char*, BKeyType, const char* identifier,
	const char* secondary, BKey& key)
{
	std::lock_guard<std::mutex> locker(sKeyLock);
	for (const BKey& other : sKeys) {
		if (other.fIdentifier == identifier
			&& other.fSecondaryIdentifier == secondary) {
			// a buffer of its own: the caller wipes it
			key.fIdentifier = other.fIdentifier;
			key.fSecondaryIdentifier = other.fSecondaryIdentifier;
			key.fData.SetTo(other.fData.String(), other.fData.Length());
			key.fData.LockBuffer(0);
			key.fData.UnlockBuffer();
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
BKeyStore::AddKey(const char*, const BKey& key)
{
	std::lock_guard<std::mutex> locker(sKeyLock);
	if (gKeyStoreAnswer != B_OK)
		return gKeyStoreAnswer;
	BKey copy;
	copy.fIdentifier = key.fIdentifier;
	copy.fSecondaryIdentifier = key.fSecondaryIdentifier;
	copy.fData.SetTo(key.fData.String(), key.fData.Length());
	copy.fData.LockBuffer(0);
	copy.fData.UnlockBuffer();
	sKeys.push_back(copy);
	gKeyCount = sKeys.size();
	return B_OK;
}


status_t
BKeyStore::RemoveKey(const char*, const BKey& key)
{
	std::lock_guard<std::mutex> locker(sKeyLock);
	for (size_t i = 0; i < sKeys.size(); i++) {
		if (sKeys[i].fIdentifier == key.fIdentifier
			&& sKeys[i].fSecondaryIdentifier == key.fSecondaryIdentifier) {
			sKeys.erase(sKeys.begin() + i);
			gKeyCount = sKeys.size();
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


// #pragma mark - files


status_t
find_directory(directory_which, BPath* path, bool, BVolume*)
{
	return path->SetTo(getenv("NET_HOST_HOME"));
}


status_t
r5_admin_replace_file(const char* path, const void* data, size_t size,
	mode_t mode, uid_t, gid_t, const char*)
{
	FILE* file = fopen(path, "wb");
	if (file == NULL)
		return errno;
	size_t written = fwrite(data, 1, size, file);
	fclose(file);
	return written == size ? B_OK : B_ERROR;
}


status_t
watch_node(const node_ref*, uint32, const BHandler*, const BLooper*)
{
	return B_OK;
}


status_t
stop_watching(const BHandler*, const BLooper*)
{
	return B_OK;
}


// #pragma mark - SHA-256 (FIPS 180-4)


unsigned char*
SHA256(const unsigned char* data, size_t size, unsigned char* digest)
{
	// The constants are the first 32 bits of the fractional parts of the
	// roots of the first primes.
	uint32 constants[64];
	uint32 state[8];
	int count = 0;
	for (int number = 2; count < 64; number++) {
		bool prime = true;
		for (int i = 2; i * i <= number; i++)
			prime = prime && number % i != 0;
		if (!prime)
			continue;
		long double root = cbrtl(number);
		constants[count] = (uint32)((root - floorl(root)) * 4294967296.0L);
		if (count < 8) {
			root = sqrtl(number);
			state[count] = (uint32)((root - floorl(root)) * 4294967296.0L);
		}
		count++;
	}

	std::vector<unsigned char> text(data, data + size);
	text.push_back(0x80);
	while (text.size() % 64 != 56)
		text.push_back(0);
	for (int i = 7; i >= 0; i--)
		text.push_back((unsigned char)((uint64)size * 8 >> (i * 8)));

	auto turn = [](uint32 x, int n) { return x >> n | x << (32 - n); };
	for (size_t block = 0; block < text.size(); block += 64) {
		uint32 w[64];
		for (int i = 0; i < 16; i++) {
			const unsigned char* p = &text[block + i * 4];
			w[i] = p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
		}
		for (int i = 16; i < 64; i++) {
			uint32 a = w[i - 15];
			uint32 b = w[i - 2];
			w[i] = w[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ a >> 3)
				+ w[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ b >> 10);
		}
		uint32 v[8];
		memcpy(v, state, sizeof(v));
		for (int i = 0; i < 64; i++) {
			uint32 first = v[7] + (turn(v[4], 6) ^ turn(v[4], 11)
				^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6]))
				+ constants[i] + w[i];
			uint32 second = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22))
				+ ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
			memmove(v + 1, v, 7 * sizeof(uint32));
			v[4] += first;
			v[0] = first + second;
		}
		for (int i = 0; i < 8; i++)
			state[i] += v[i];
	}
	for (int i = 0; i < 32; i++)
		digest[i] = (unsigned char)(state[i / 4] >> (24 - i % 4 * 8));
	return digest;
}

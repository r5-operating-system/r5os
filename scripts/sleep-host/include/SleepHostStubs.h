// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The little of libroot and libbe that the sleep code uses, for
// scripts/test-sleep-order.sh. The headers of the same names next to it
// include this one. A messenger's target is a function here, which gets a
// message as a looper would; the message is answered when it is deleted.
#ifndef SLEEP_HOST_STUBS_H
#define SLEEP_HOST_STUBS_H

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string.h>
#include <thread>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define B_INFINITE_TIMEOUT INT64_MAX

typedef int32_t int32;
typedef uint64_t uint64;
#define B_COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#ifndef min_c
#define min_c(a, b) ((a) > (b) ? (b) : (a))
#endif
#ifndef _PACKED
#define _PACKED __attribute__((packed))
#endif
typedef uint64_t phys_addr_t;

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef int32 sem_id;
typedef uint32_t uint32;
typedef int64_t bigtime_t;
typedef int32 status_t;
typedef int32 team_id;
typedef int32 thread_id;
static const int B_DEV_NOT_READY = -20;
enum { B_OK = 0, B_ERROR = -1, B_BUSY = -2, B_TIMED_OUT = -3,
	B_WOULD_BLOCK = -4, B_NOT_ALLOWED = -5, B_NOT_SUPPORTED = -30, B_BAD_PORT_ID = -6,
	B_NO_MEMORY = -7, B_BAD_SEM_ID = -8, B_CANCELED = -9, B_IO_ERROR = -10,
	B_DEV_NO_MEDIA = -11, B_DEV_MEDIA_CHANGED = -12,
	B_NO_INIT = -13 };
#define B_PAGE_SIZE 4096
enum { B_RELATIVE_TIMEOUT = 8 };
enum { B_NORMAL_PRIORITY = 10 };
#define B_PRId32 PRId32
#define B_PRId64 PRId64

static inline int32
atomic_test_and_set(int32* value, int32 newValue, int32 testAgainst)
{
	return __sync_val_compare_and_swap(value, testAgainst, newValue);
}

static inline int32
atomic_add(int32* value, int32 add) { return __sync_fetch_and_add(value, add); }

static inline int32
atomic_get(int32* value) { return __atomic_load_n(value, __ATOMIC_SEQ_CST); }

static inline void
atomic_set(int32* value, int32 to)
{
	__atomic_store_n(value, to, __ATOMIC_SEQ_CST);
}

static inline bigtime_t
system_time()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

static inline void
snooze(bigtime_t time)
{
	std::this_thread::sleep_for(std::chrono::microseconds(time));
}

struct host_thread {
	status_t	(*function)(void*);
	void*		data;
	std::thread	thread;
	bool		alone = false;
		// nobody waits for it
};

extern std::mutex gThreadLock;
extern std::map<thread_id, host_thread> gThreads;
extern thread_id gNextThread;
extern int32 gSpawnFails;
	// this many spawn_thread() calls fail

static inline thread_id
spawn_thread(status_t (*function)(void*), const char*, int32, void* data)
{
	std::lock_guard<std::mutex> lock(gThreadLock);
	if (gSpawnFails > 0) {
		gSpawnFails--;
		return B_ERROR;
	}
	host_thread& thread = gThreads[++gNextThread];
	thread.function = function;
	thread.data = data;
	return gNextThread;
}

static inline thread_id
spawn_kernel_thread(status_t (*function)(void*), const char* name,
	int32 priority, void* data)
{
	thread_id id = spawn_thread(function, name, priority, data);
	if (id >= 0) {
		std::lock_guard<std::mutex> lock(gThreadLock);
		gThreads[id].alone = true;
	}
	return id;
}

static inline status_t
resume_thread(thread_id id)
{
	std::lock_guard<std::mutex> lock(gThreadLock);
	host_thread& thread = gThreads[id];
	thread.thread = std::thread(thread.function, thread.data);
	if (thread.alone) {
		thread.thread.detach();
		gThreads.erase(id);
	}
	return B_OK;
}

struct host_sem {
	std::mutex				lock;
	std::condition_variable	changed;
	int32					count = 0;
	bool					deleted = false;
};

extern std::mutex gSemLock;
extern std::map<sem_id, std::shared_ptr<host_sem>> gSems;
extern sem_id gNextSem;

static inline std::shared_ptr<host_sem>
host_find_sem(sem_id id)
{
	std::lock_guard<std::mutex> lock(gSemLock);
	auto found = gSems.find(id);
	return found != gSems.end() ? found->second : nullptr;
}

static inline sem_id
create_sem(int32 count, const char*)
{
	std::lock_guard<std::mutex> lock(gSemLock);
	std::shared_ptr<host_sem> sem(new host_sem);
	sem->count = count;
	gSems[++gNextSem] = sem;
	return gNextSem;
}

static inline status_t
delete_sem(sem_id id)
{
	std::shared_ptr<host_sem> sem = host_find_sem(id);
	if (sem == nullptr)
		return B_BAD_SEM_ID;
	{
		std::lock_guard<std::mutex> lock(gSemLock);
		gSems.erase(id);
	}
	std::lock_guard<std::mutex> lock(sem->lock);
	sem->deleted = true;
	sem->changed.notify_all();
	return B_OK;
}

static inline status_t
release_sem(sem_id id)
{
	std::shared_ptr<host_sem> sem = host_find_sem(id);
	if (sem == nullptr)
		return B_BAD_SEM_ID;
	std::lock_guard<std::mutex> lock(sem->lock);
	sem->count++;
	sem->changed.notify_all();
	return B_OK;
}

static inline status_t
acquire_sem_etc(sem_id id, int32, uint32, bigtime_t timeout)
{
	std::shared_ptr<host_sem> sem = host_find_sem(id);
	if (sem == nullptr)
		return B_BAD_SEM_ID;
	std::unique_lock<std::mutex> lock(sem->lock);
	if (!sem->changed.wait_for(lock, std::chrono::microseconds(timeout),
			[&] { return sem->count > 0 || sem->deleted; })) {
		return B_TIMED_OUT;
	}
	if (sem->deleted)
		return B_BAD_SEM_ID;
	sem->count--;
	return B_OK;
}

static inline status_t
acquire_sem(sem_id id)
{
	return acquire_sem_etc(id, 1, 0, 3600000000LL);
}

static inline void
dprintf(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
}

static inline status_t kill_thread(thread_id) { return B_OK; }

static inline status_t
wait_for_thread(thread_id id, status_t*)
{
	std::thread thread;
	{
		std::lock_guard<std::mutex> lock(gThreadLock);
		if (gThreads.count(id) == 0)
			return B_ERROR;
		thread = std::move(gThreads[id].thread);
		gThreads.erase(id);
	}
	thread.join();
	return B_OK;
}

struct team_info { team_id team; char args[64]; };

static inline status_t
get_team_info(team_id team, team_info* info)
{
	info->team = team;
	strcpy(info->args, "test");
	return B_OK;
}

class BString {
public:
	BString& operator=(const char* text) { fText = text; return *this; }
	const char* String() const { return fText.c_str(); }
	int32 Length() const { return (int32)fText.size(); }
private:
	std::string fText;
};

struct host_answer {
	std::mutex				lock;
	std::condition_variable	changed;
	bool					answered = false;
};

class BMessage {
public:
	BMessage(uint32 _what = 0) : what(_what) {}
	BMessage(const BMessage& other) : what(other.what), numbers(other.numbers),
		strings(other.strings) {}
	BMessage& operator=(const BMessage& other)
	{
		what = other.what;
		numbers = other.numbers;
		strings = other.strings;
		return *this;
	}
	~BMessage()
	{
		if (answer == nullptr)
			return;
		std::lock_guard<std::mutex> lock(answer->lock);
		answer->answered = true;
		answer->changed.notify_all();
	}
	void AddInt32(const char* name, int32 value) { numbers[name] = value; }
	void AddString(const char* name, const char* value)
		{ strings[name] = value; }
	int32 GetInt32(const char* name, int32 other) const
	{
		auto found = numbers.find(name);
		return found != numbers.end() ? found->second : other;
	}

	uint32 what;
	std::map<std::string, int32> numbers;
	std::map<std::string, std::string> strings;
	std::shared_ptr<host_answer> answer;
};

class BHandler;

// Takes the message over, as MessageReceived() with DetachCurrentMessage()
typedef std::function<void(BMessage*)> host_target;

class BMessenger {
public:
	BMessenger() {}
	BMessenger(team_id team, host_target target) : fTeam(team),
		fTarget(target) {}
	team_id Team() const { return fTeam; }
	status_t SendMessage(BMessage* message, BHandler*, bigtime_t) const
	{
		if (!fTarget)
			return B_BAD_PORT_ID;
		fTarget(new BMessage(*message));
		return B_OK;
	}
	status_t SendMessage(BMessage* message, BMessage*, bigtime_t,
		bigtime_t timeout) const
	{
		if (!fTarget)
			return B_BAD_PORT_ID;
		std::shared_ptr<host_answer> answer(new host_answer);
		BMessage* copy = new BMessage(*message);
		copy->answer = answer;
		std::thread(fTarget, copy).detach();
			// the looper of the other program
		std::unique_lock<std::mutex> lock(answer->lock);
		return answer->changed.wait_for(lock,
			std::chrono::microseconds(timeout),
			[&] { return answer->answered; }) ? B_OK : B_TIMED_OUT;
	}
private:
	team_id fTeam = -1;
	host_target fTarget;
};

class BLocker {
public:
	BLocker(const char*) {}
	std::recursive_mutex lock;
};

template<typename Lock>
class AutoLocker {
public:
	AutoLocker(Lock& locker) : fLock(locker.lock) {}
private:
	std::lock_guard<std::recursive_mutex> fLock;
};

const uint32 kMsgPowerChanged = 1;
enum { B_POWER_WILL_SLEEP = 5, B_POWER_DID_WAKE = 6 };

extern "C" status_t _kern_r5_sleep(uint32 operation, uint32 wakeAfter,
	uint32 wakeSources, char* reason, size_t size);

#if !defined(__GLIBC__) || (__GLIBC__ == 2 && __GLIBC_MINOR__ < 38)
static inline size_t
strlcpy(char* target, const char* source, size_t size)
{
	size_t length = strlen(source);
	if (size > 0) {
		size_t copy = length < size - 1 ? length : size - 1;
		memcpy(target, source, copy);
		target[copy] = '\0';
	}
	return length;
}
#endif

#endif

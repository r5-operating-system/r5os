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
#include <stdint.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t bigtime_t;
typedef int32 status_t;
typedef int32 team_id;
typedef int32 thread_id;
enum { B_OK = 0, B_ERROR = -1, B_BUSY = -2, B_TIMED_OUT = -3,
	B_WOULD_BLOCK = -4, B_NOT_ALLOWED = -5, B_BAD_PORT_ID = -6 };
enum { B_NORMAL_PRIORITY = 10 };
#define B_PRId32 PRId32

static inline int32
atomic_test_and_set(int32* value, int32 newValue, int32 testAgainst)
{
	return __sync_val_compare_and_swap(value, testAgainst, newValue);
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

static inline status_t
resume_thread(thread_id id)
{
	std::lock_guard<std::mutex> lock(gThreadLock);
	host_thread& thread = gThreads[id];
	thread.thread = std::thread(thread.function, thread.data);
	return B_OK;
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
	char* reason, size_t size);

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

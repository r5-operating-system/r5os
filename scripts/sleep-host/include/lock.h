// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Stand-ins for the kernel's rw_lock and ConditionVariable, for
// r5_sleep_gate.h. As in the kernel, a waiting writer stops new readers, only
// the thread that has the lock may release it, and an entry that was added
// misses no notification after that.
#ifndef SLEEP_HOST_LOCK_H
#define SLEEP_HOST_LOCK_H

#include "SleepHostStubs.h"

#include <set>
#include <vector>

struct rw_lock {
	std::mutex					lock;
	std::condition_variable		changed;
	std::set<std::thread::id>	readers;
	std::thread::id				writer;
	int							waiting = 0;
};

static inline void rw_lock_init(rw_lock*, const char*) {}
static inline void rw_lock_destroy(rw_lock*) {}

static inline void
host_lock_check(bool ok, const char* what)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		abort();
	}
}

static inline status_t
rw_lock_read_lock(rw_lock* self)
{
	std::unique_lock<std::mutex> locker(self->lock);
	self->changed.wait(locker, [&] {
		return self->waiting == 0 && self->writer == std::thread::id();
	});
	host_lock_check(self->readers.insert(std::this_thread::get_id()).second,
		"a read lock is taken twice");
	return B_OK;
}

static inline void
rw_lock_read_unlock(rw_lock* self)
{
	std::lock_guard<std::mutex> locker(self->lock);
	host_lock_check(self->readers.erase(std::this_thread::get_id()) == 1,
		"a read lock is released by another thread");
	self->changed.notify_all();
}

static inline status_t
rw_lock_write_lock(rw_lock* self)
{
	std::unique_lock<std::mutex> locker(self->lock);
	self->waiting++;
	self->changed.wait(locker, [&] {
		return self->readers.empty() && self->writer == std::thread::id();
	});
	self->waiting--;
	self->writer = std::this_thread::get_id();
	return B_OK;
}

static inline void
rw_lock_write_unlock(rw_lock* self)
{
	std::lock_guard<std::mutex> locker(self->lock);
	host_lock_check(self->writer == std::this_thread::get_id(),
		"a write lock is released by another thread");
	self->writer = std::thread::id();
	self->changed.notify_all();
}

struct host_entry {
	std::mutex				lock;
	std::condition_variable	changed;
	bool					notified = false;
};

class ConditionVariableEntry {
public:
	status_t Wait()
	{
		std::unique_lock<std::mutex> locker(fEntry->lock);
		fEntry->changed.wait(locker, [&] { return fEntry->notified; });
		return B_OK;
	}
private:
	friend class ConditionVariable;
	std::shared_ptr<host_entry> fEntry = std::make_shared<host_entry>();
};

class ConditionVariable {
public:
	void Init(const void*, const char*) {}
	void Add(ConditionVariableEntry* entry)
	{
		std::lock_guard<std::mutex> locker(fLock);
		fEntries.push_back(entry->fEntry);
	}
	int32 NotifyAll()
	{
		std::vector<std::shared_ptr<host_entry>> entries;
		{
			std::lock_guard<std::mutex> locker(fLock);
			entries.swap(fEntries);
		}
		for (std::shared_ptr<host_entry>& entry : entries) {
			std::lock_guard<std::mutex> locker(entry->lock);
			entry->notified = true;
			entry->changed.notify_all();
		}
		return (int32)entries.size();
	}
private:
	std::mutex								fLock;
	std::vector<std::shared_ptr<host_entry>>	fEntries;
};

#endif

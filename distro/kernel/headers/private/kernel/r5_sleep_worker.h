/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Calls with a limit, for a sleep (r5_sleep.cpp). Apart from it, so that
 * scripts/test-sleep-order.sh can test them on any computer.
 *
 * A call runs in a worker, a kernel thread with its semaphores. A worker is
 * used again and again. Only a call that does not return in time keeps its
 * worker; the caller goes on without it. So with as many workers as there are
 * calls to come, every one of them runs, whatever the ones before it do, and
 * no memory, semaphore or thread is needed on the way. That matters after the
 * first device stopped: the disk that memory is swapped to may sleep.
 */
#ifndef _KERNEL_R5_SLEEP_WORKER_H
#define _KERNEL_R5_SLEEP_WORKER_H


#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>
#include <OS.h>


struct r5_sleep_call {
	void*	first;
	void*	second;
	bool	resume;
		// undo what the same call without it did
};

typedef status_t (*r5_sleep_function)(r5_sleep_call* call);


/*!	Prepare(), Call() and Retire() are for one thread at a time. */
class R5SleepWorkers {
public:
	/*!	Makes sure that \a count workers are ready. */
	status_t Prepare(int32 count)
	{
		while (fIdleCount < count) {
			worker* fresh = (worker*)calloc(1, sizeof(worker));
			if (fresh == NULL)
				return B_NO_MEMORY;
			fresh->owner = this;
			fresh->start = create_sem(0, "r5 sleep start");
			fresh->done = create_sem(0, "r5 sleep done");
			thread_id thread = fresh->start < 0 ? fresh->start
				: fresh->done < 0 ? fresh->done
				: spawn_kernel_thread(&_Run, "r5 sleep step",
					B_NORMAL_PRIORITY, fresh);
			if (thread < 0) {
				_Delete(fresh);
				return thread;
			}
			resume_thread(thread);
			_Keep(fresh);
		}
		return B_OK;
	}

	/*!	Calls \a function in a worker and waits for it, at most \a limit.
		After that it returns B_TIMED_OUT and the call goes on alone. With
		\a undoWhenLate, a call that does succeed after all is then undone
		by the same function with \c resume set. \a _uses is one higher until
		the worker is done with \a first and \a second, also when it is late.
	*/
	status_t Call(r5_sleep_function function, const char* name, void* first,
		void* second, bool resume, bool undoWhenLate, bigtime_t limit,
		int32* _uses = NULL)
	{
		status_t status = Prepare(1);
		if (status != B_OK)
			return status;
		worker* self = fIdle;
		fIdle = self->next;
		fIdleCount--;

		self->function = function;
		strlcpy(self->name, name, sizeof(self->name));
		self->call.first = first;
		self->call.second = second;
		self->call.resume = resume;
		self->undo_when_late = undoWhenLate;
		self->uses = _uses;
		if (_uses != NULL)
			atomic_add(_uses, 1);
		atomic_set(&self->state, kRuns);
		release_sem(self->start);

		if (acquire_sem_etc(self->done, 1, B_RELATIVE_TIMEOUT, limit)
				== B_OK) {
			status = self->status;
			_Keep(self);
			return status;
		}

		atomic_add(&fLate, 1);
			// before the worker can take it off again
		if (atomic_test_and_set(&self->state, kAbandoned, kRuns) == kRuns) {
			dprintf("sleep: %s did not finish in %" B_PRId64 " ms\n", name,
				limit / 1000);
			return B_TIMED_OUT;
		}

		// It finished just now after all. Its semaphore is released a moment
		// later, so this worker does no other call.
		atomic_add(&fLate, -1);
		status = self->status;
		_Dismiss(self);
		return status;
	}

	/*!	Lets the workers go that have nothing to do. */
	void Retire()
	{
		while (fIdle != NULL) {
			worker* self = fIdle;
			fIdle = self->next;
			fIdleCount--;
			_Dismiss(self);
		}
	}

	/*!	How many calls still run that nobody waits for. */
	int32 CountLate()
	{
		return atomic_get(&fLate);
	}

private:
	enum { kRuns = 0, kDone = 1, kAbandoned = 2 };

	struct worker {
		worker*				next;
		R5SleepWorkers*		owner;
		sem_id				start;
		sem_id				done;
		int32				state;
		status_t			status;
		r5_sleep_function	function;
			// NULL: go away
		r5_sleep_call		call;
		bool				undo_when_late;
		int32*				uses;
		char				name[64];
	};

	void _Keep(worker* self)
	{
		self->next = fIdle;
		fIdle = self;
		fIdleCount++;
	}

	static void _Dismiss(worker* self)
	{
		self->function = NULL;
		release_sem(self->start);
			// it deletes itself
	}

	static void _Delete(worker* self)
	{
		if (self->start >= 0)
			delete_sem(self->start);
		if (self->done >= 0)
			delete_sem(self->done);
		free(self);
	}

	static void _EndUse(worker* self)
	{
		if (self->uses != NULL)
			atomic_add(self->uses, -1);
	}

	static status_t _Run(void* data)
	{
		worker* self = (worker*)data;
		while (true) {
			if (acquire_sem(self->start) != B_OK)
				continue;
			if (self->function == NULL)
				break;

			self->status = self->function(&self->call);
			if (atomic_test_and_set(&self->state, kDone, kRuns) == kRuns) {
				_EndUse(self);
				release_sem(self->done);
				continue;
			}

			dprintf("sleep: %s was late: %s\n", self->name,
				strerror(self->status));
			if (self->undo_when_late && !self->call.resume
				&& self->status == B_OK) {
				self->call.resume = true;
				status_t status = self->function(&self->call);
				dprintf("sleep: undid %s: %s\n", self->name,
					strerror(status));
			}
			_EndUse(self);
			atomic_add(&self->owner->fLate, -1);
			break;
		}
		_Delete(self);
		return B_OK;
	}

	worker*	fIdle;
	int32	fIdleCount;
	int32	fLate;
};


#endif	/* _KERNEL_R5_SLEEP_WORKER_H */

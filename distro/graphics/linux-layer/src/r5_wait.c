/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Wait queues and completions. A thread puts itself in a queue and sets its
 * state, looks at what it waits for, and only then sleeps. Who wakes it changes
 * that state, so a wake-up between the look and the sleep is not lost.
 */


#include <lx/haiku.h>


/* #pragma mark - in and out of a queue */


/*	Called with the lock of the queue. Whether it is the first one there. */
static bool
join_locked(struct wait_queue_head* queue, struct wait_queue_entry* entry,
	int state)
{
	bool first = false;

	/* a second look at the condition finds it in the queue still */
	if (list_empty(&entry->entry)) {
		first = list_empty(&queue->head);
		if ((entry->flags & WQ_FLAG_EXCLUSIVE) != 0)
			list_add_tail(&entry->entry, &queue->head);
		else
			list_add(&entry->entry, &queue->head);
	}
	set_current_state(state);
	return first;
}


static bool
join(struct wait_queue_head* queue, struct wait_queue_entry* entry, int state,
	bool exclusive)
{
	bool first;

	spin_lock(&queue->lock);
	if (exclusive)
		entry->flags |= WQ_FLAG_EXCLUSIVE;
	else
		entry->flags &= ~WQ_FLAG_EXCLUSIVE;
	first = join_locked(queue, entry, state);
	spin_unlock(&queue->lock);
	return first;
}


void
prepare_to_wait(struct wait_queue_head* queue, struct wait_queue_entry* entry,
	int state)
{
	join(queue, entry, state, false);
}


bool
prepare_to_wait_exclusive(struct wait_queue_head* queue,
	struct wait_queue_entry* entry, int state)
{
	return join(queue, entry, state, true);
}


/*	For the macros wait_event*(). A signal ends the wait here, before the next
	sleep: that would return at once, again and again. */
long
prepare_to_wait_event(struct wait_queue_head* queue,
	struct wait_queue_entry* entry, int state)
{
	long result = 0;

	spin_lock(&queue->lock);
	if (signal_pending_state(state, current)) {
		/* out of the queue, so that no wake-up is spent on it */
		list_del_init(&entry->entry);
		result = -ERESTARTSYS;
	} else
		join_locked(queue, entry, state);
	spin_unlock(&queue->lock);
	return result;
}


void
finish_wait(struct wait_queue_head* queue, struct wait_queue_entry* entry)
{
	__set_current_state(TASK_RUNNING);
	/* who was woken is out already, and the queue can be gone by now */
	if (list_empty_careful(&entry->entry))
		return;
	spin_lock(&queue->lock);
	list_del_init(&entry->entry);
	spin_unlock(&queue->lock);
}


/*	For wait_event_interruptible_locked(): one sleep, with the lock of the queue
	before and after it. The entry is in the queue only meanwhile. */
int
lx_wait_locked(struct wait_queue_head* queue, struct wait_queue_entry* entry)
{
	if (signal_pending(current))
		return -ERESTARTSYS;
	join_locked(queue, entry, TASK_INTERRUPTIBLE);
	spin_unlock(&queue->lock);
	schedule();
	spin_lock(&queue->lock);
	__set_current_state(TASK_RUNNING);
	list_del_init(&entry->entry);
	return 0;
}


static void
add_to_queue(struct wait_queue_head* queue, struct wait_queue_entry* entry,
	bool exclusive)
{
	spin_lock(&queue->lock);
	if (exclusive) {
		entry->flags |= WQ_FLAG_EXCLUSIVE;
		list_add_tail(&entry->entry, &queue->head);
	} else {
		entry->flags &= ~WQ_FLAG_EXCLUSIVE;
		list_add(&entry->entry, &queue->head);
	}
	spin_unlock(&queue->lock);
}


void
add_wait_queue(struct wait_queue_head* queue, struct wait_queue_entry* entry)
{
	add_to_queue(queue, entry, false);
}


void
add_wait_queue_exclusive(struct wait_queue_head* queue,
	struct wait_queue_entry* entry)
{
	add_to_queue(queue, entry, true);
}


void
remove_wait_queue(struct wait_queue_head* queue, struct wait_queue_entry* entry)
{
	spin_lock(&queue->lock);
	list_del(&entry->entry);
	spin_unlock(&queue->lock);
}


void
init_wait_entry(struct wait_queue_entry* entry, int flags)
{
	*entry = (struct wait_queue_entry) {
		.flags = flags,
		.private = current,
		.func = autoremove_wake_function,
	};
	INIT_LIST_HEAD(&entry->entry);
}


/* #pragma mark - waking */


int
default_wake_function(struct wait_queue_entry* entry, unsigned int mode,
	int flags, void* key)
{
	return wake_up_state(entry->private, mode);
}


int
woken_wake_function(struct wait_queue_entry* entry, unsigned int mode,
	int flags, void* key)
{
	/* what the caller changed before the wake-up is seen by who sees the mark */
	smp_mb();
	__atomic_fetch_or(&entry->flags, WQ_FLAG_WOKEN, __ATOMIC_SEQ_CST);
	return default_wake_function(entry, mode, flags, key);
}


int
autoremove_wake_function(struct wait_queue_entry* entry, unsigned int mode,
	int flags, void* key)
{
	if (wake_up_state(entry->private, mode) == 0)
		return 0;
	/* finish_wait() reads this without the lock */
	list_del_init_careful(&entry->entry);
	return 1;
}


/*	Everybody who only looks, and "count" of those who want to be the only one.
	With 0 that is all of them. */
static void
wake_locked(struct wait_queue_head* queue, unsigned int mode, int count,
	void* key)
{
	struct wait_queue_entry* entry;
	struct wait_queue_entry* next;

	list_for_each_entry_safe(entry, next, &queue->head, entry) {
		/* the entry can be gone after the call */
		bool exclusive = (entry->flags & WQ_FLAG_EXCLUSIVE) != 0;
		int woken = entry->func(entry, mode, 0, key);

		if (woken < 0)
			return;
		if (woken > 0 && exclusive && count > 0 && --count == 0)
			return;
	}
}


void
__wake_up(struct wait_queue_head* queue, unsigned int mode, int count,
	void* key)
{
	spin_lock(&queue->lock);
	wake_locked(queue, mode, count, key);
	spin_unlock(&queue->lock);
}


void
__wake_up_locked(struct wait_queue_head* queue, unsigned int mode, int count)
{
	wake_locked(queue, mode, count, NULL);
}


void
__wake_up_locked_key(struct wait_queue_head* queue, unsigned int mode,
	void* key)
{
	wake_locked(queue, mode, 1, key);
}


/* #pragma mark - waiting for any value or bit */


enum { QUEUE_BITS = 8 };

static struct wait_queue_head sQueues[1 << QUEUE_BITS];
static bool sQueuesReady;
static DEFINE_MUTEX(sQueuesLock);


/*	Who waits for a value without a queue of its own shares one with others, and
	looks again when it was not for them. */
struct wait_queue_head*
lx_var_waitqueue(void* address)
{
	if (!smp_load_acquire(&sQueuesReady)) {
		mutex_lock(&sQueuesLock);
		if (!sQueuesReady) {
			int i;

			for (i = 0; i < ARRAY_SIZE(sQueues); i++)
				init_waitqueue_head(&sQueues[i]);
			smp_store_release(&sQueuesReady, true);
		}
		mutex_unlock(&sQueuesLock);
	}
	return sQueues + hash_ptr(address, QUEUE_BITS);
}


static struct wait_queue_head*
queue_of_bit(unsigned long* word, int bit)
{
	return lx_var_waitqueue((char*)word + bit);
}


void
wake_up_bit(void* word, int bit)
{
	wake_up_all(queue_of_bit(word, bit));
}


int
wait_on_bit(unsigned long* word, int bit, unsigned int mode)
{
	wait_event(*queue_of_bit(word, bit), !test_bit(bit, word));
	return 0;
}


int
wait_on_bit_timeout(unsigned long* word, int bit, unsigned int mode,
	unsigned long timeout)
{
	long left = wait_event_timeout(*queue_of_bit(word, bit),
		!test_bit(bit, word), timeout);

	return left > 0 ? 0 : -EAGAIN;
}


/* #pragma mark - completions */

/*	A completion counts how often it was completed, and each waiter takes one.
	It is often on the stack of who waits, so nobody leaves while complete() is
	still busy with it: also taking one needs the lock. */


/* the count of complete_all(), of which taking leaves as many */
#define ALWAYS_DONE		UINT_MAX


static void
add_done(struct completion* completion, bool always)
{
	spin_lock(&completion->wait.lock);
	if (always)
		completion->done = ALWAYS_DONE;
	else if (completion->done < ALWAYS_DONE - 1)
		completion->done++;
	/* they decide among themselves who gets it */
	wake_locked(&completion->wait, TASK_NORMAL, 0, NULL);
	spin_unlock(&completion->wait.lock);
}


void
complete(struct completion* completion)
{
	add_done(completion, false);
}


void
complete_all(struct completion* completion)
{
	add_done(completion, true);
}


bool
try_wait_for_completion(struct completion* completion)
{
	bool taken;

	spin_lock(&completion->wait.lock);
	taken = completion->done != 0;
	if (taken && completion->done != ALWAYS_DONE)
		completion->done--;
	spin_unlock(&completion->wait.lock);
	return taken;
}


bool
completion_done(struct completion* completion)
{
	bool done;

	spin_lock(&completion->wait.lock);
	done = completion->done != 0;
	spin_unlock(&completion->wait.lock);
	return done;
}


void
wait_for_completion(struct completion* completion)
{
	wait_event(completion->wait, try_wait_for_completion(completion));
}


unsigned long
wait_for_completion_timeout(struct completion* completion,
	unsigned long timeout)
{
	return wait_event_timeout(completion->wait,
		try_wait_for_completion(completion), timeout);
}


int
wait_for_completion_interruptible(struct completion* completion)
{
	return wait_event_interruptible(completion->wait,
		try_wait_for_completion(completion));
}


long
wait_for_completion_interruptible_timeout(struct completion* completion,
	unsigned long timeout)
{
	return wait_event_interruptible_timeout(completion->wait,
		try_wait_for_completion(completion), timeout);
}


int
wait_for_completion_killable(struct completion* completion)
{
	return wait_event_killable(completion->wait,
		try_wait_for_completion(completion));
}


long
wait_for_completion_killable_timeout(struct completion* completion,
	unsigned long timeout)
{
	return wait_event_killable_timeout(completion->wait,
		try_wait_for_completion(completion), timeout);
}

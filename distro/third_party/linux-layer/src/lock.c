/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	Locks: Linux's spinlocks and mutexes on Haiku mutexes, read/write
	semaphores on rw_locks, counting semaphores, wound/wait mutexes, RCU. */

#include <lx/haiku.h>


/* #pragma mark - spinlocks and mutexes */


/*	Waits for a lock that another thread is initializing right now: a few
	instructions, unless that thread lost the CPU in the middle of them.
	Then it has to get it back: a thread of a higher priority that only
	spun here - an interrupt thread that was woken on the same CPU - kept it
	from running for ever (Haiku moves a ready thread to no other CPU), and
	with it everything else in that CPU's queue. So after a few looks the
	wait sleeps. */
static void
lx_lock_wait_ready(int *state)
{
	int spins = 0;
	while (__atomic_load_n(state, __ATOMIC_ACQUIRE) != 2) {
		if (++spins < 64)
			cpu_relax();
		else
			lx_haiku_snooze(20);
	}
}


static void
lx_lock_init_slow(struct lx_lock *lock)
{
	int state = 0;
	if (__atomic_compare_exchange_n(&lock->state, &state, 1, false,
			__ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
		lx_haiku_mutex_init(lock->haiku, lock->name);
		__atomic_store_n(&lock->state, 2, __ATOMIC_RELEASE);
		return;
	}
	/* another thread is initializing it */
	lx_lock_wait_ready(&lock->state);
}


static inline void
lx_lock_ensure(struct lx_lock *lock)
{
	if (unlikely(__atomic_load_n(&lock->state, __ATOMIC_ACQUIRE) != 2))
		lx_lock_init_slow(lock);
}


extern int hung_wait_s;

/*	For the watchdog: which lock a thread is blocked on, by thread id
	(hashed; a collision only loses that information). Written only when a
	lock is contended. */
#define LX_LOCK_WAITERS 1024
static struct {
	long thread;
	struct lx_lock *lock;
} lx_lock_waiters[LX_LOCK_WAITERS];


/*	The lock \a thread is blocked on, or NULL. The lock stays valid while
	the thread waits for it (its holder has to release it first). */
struct lx_lock *
lx_lock_waited_for(long thread)
{
	unsigned long slot = (unsigned long)thread % LX_LOCK_WAITERS;
	struct lx_lock *lock = READ_ONCE(lx_lock_waiters[slot].lock);
	if (lock == NULL || READ_ONCE(lx_lock_waiters[slot].thread) != thread)
		return NULL;
	return lock;
}


void
lx_lock_lock(struct lx_lock *lock)
{
	unsigned long slot;
	long self;

	lx_lock_ensure(lock);
	if (lx_haiku_mutex_trylock(lock->haiku)) {
		WRITE_ONCE(lock->owner, lx_haiku_current_thread());
		WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
		return;
	}
	self = lx_haiku_current_thread();
	slot = (unsigned long)self % LX_LOCK_WAITERS;
	WRITE_ONCE(lx_lock_waiters[slot].lock, NULL);
	WRITE_ONCE(lx_lock_waiters[slot].thread, self);
	WRITE_ONCE(lx_lock_waiters[slot].lock, lock);
	if (hung_wait_s > 0) {
		if (lx_haiku_mutex_lock_timeout(lock->haiku,
				(long long)hung_wait_s * 1000000) != 0) {
			char what[96];
			snprintf(what, sizeof(what), "waiting for %d s for lock %s, owner "
				"thread %d", hung_wait_s, lock->name ? lock->name : "?",
				(int)READ_ONCE(lock->owner));
			lx_haiku_log_stack(what);
			lx_haiku_mutex_lock(lock->haiku);
			pr_info("lx: lock %s: got it\n", lock->name ? lock->name : "?");
		}
	} else
		lx_haiku_mutex_lock(lock->haiku);
	if (READ_ONCE(lx_lock_waiters[slot].thread) == self)
		WRITE_ONCE(lx_lock_waiters[slot].lock, NULL);
	WRITE_ONCE(lock->owner, self);
	WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Haiku's mutex cannot be left at a signal, so this looks for one now and
	then. The locks of a driver are held for a short time. */
int
lx_lock_lock_signal(struct lx_lock *lock, bool fatal_only)
{
	unsigned int state = fatal_only ? TASK_KILLABLE : TASK_INTERRUPTIBLE;

	if (lx_lock_trylock(lock))
		return 0;
	for (;;) {
		if (signal_pending_state(state, current))
			return -EINTR;
		if (lx_haiku_mutex_lock_timeout(lock->haiku, 20000) == 0)
			break;
	}
	WRITE_ONCE(lock->owner, lx_haiku_current_thread());
	WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
	return 0;
}
/* SPDX-SnippetEnd */


int
lx_lock_trylock(struct lx_lock *lock)
{
	lx_lock_ensure(lock);
	if (!lx_haiku_mutex_trylock(lock->haiku))
		return 0;
	WRITE_ONCE(lock->owner, lx_haiku_current_thread());
	WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
	return 1;
}


void
lx_lock_unlock(struct lx_lock *lock)
{
	WRITE_ONCE(lock->owner, 0);
	lx_haiku_mutex_unlock(lock->haiku);
}


void
lx_lock_destroy(struct lx_lock *lock)
{
	if (__atomic_load_n(&lock->state, __ATOMIC_ACQUIRE) == 2) {
		lx_haiku_mutex_destroy(lock->haiku);
		lock->state = 0;
	}
}


bool
lx_lock_held_by_current(const struct lx_lock *lock)
{
	return READ_ONCE(lock->owner) == lx_haiku_current_thread();
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	The lock is only taken when this is the last one. */
int
atomic_dec_and_mutex_lock(atomic_t *count, struct mutex *lock)
{
	int now = atomic_read(count);

	while (now != 1) {
		int found = atomic_cmpxchg(count, now, now - 1);

		if (found == now)
			return 0;
		now = found;
	}

	/* somebody can add one until the lock is there */
	mutex_lock(lock);
	if (atomic_dec_return(count) == 0)
		return 1;
	mutex_unlock(lock);
	return 0;
}
/* SPDX-SnippetEnd */


/* #pragma mark - read/write semaphores */


static void
rwsem_ensure(struct rw_semaphore *sem)
{
	int state = __atomic_load_n(&sem->state, __ATOMIC_ACQUIRE);
	if (likely(state == 2))
		return;
	state = 0;
	if (__atomic_compare_exchange_n(&sem->state, &state, 1, false,
			__ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
		lx_haiku_rwlock_init(sem->haiku, sem->name);
		__atomic_store_n(&sem->state, 2, __ATOMIC_RELEASE);
		return;
	}
	lx_lock_wait_ready(&sem->state);
}


void
down_read(struct rw_semaphore *sem)
{
	rwsem_ensure(sem);
	lx_haiku_rwlock_read_lock(sem->haiku);
}


int
down_read_trylock(struct rw_semaphore *sem)
{
	rwsem_ensure(sem);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* Haiku gives a writer the lock for reading, too; Linux does not */
	if (READ_ONCE(sem->writer) == lx_haiku_current_thread())
		return 0;
/* SPDX-SnippetEnd */
	return lx_haiku_rwlock_read_trylock(sem->haiku);
}


void
up_read(struct rw_semaphore *sem)
{
	lx_haiku_rwlock_read_unlock(sem->haiku);
}


void
down_write(struct rw_semaphore *sem)
{
	rwsem_ensure(sem);
	lx_haiku_rwlock_write_lock(sem->haiku);
	WRITE_ONCE(sem->writer, lx_haiku_current_thread());
}


int
down_write_trylock(struct rw_semaphore *sem)
{
	rwsem_ensure(sem);
	if (!lx_haiku_rwlock_write_trylock(sem->haiku))
		return 0;
	WRITE_ONCE(sem->writer, lx_haiku_current_thread());
	return 1;
}


void
up_write(struct rw_semaphore *sem)
{
	WRITE_ONCE(sem->writer, 0);
	lx_haiku_rwlock_write_unlock(sem->haiku);
}


void
downgrade_write(struct rw_semaphore *sem)
{
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* no other writer gets in between */
	WRITE_ONCE(sem->writer, 0);
	lx_haiku_rwlock_downgrade(sem->haiku);
/* SPDX-SnippetEnd */
}


bool
rwsem_is_locked(struct rw_semaphore *sem)
{
	if (READ_ONCE(sem->writer) != 0)
		return true;
	if (down_write_trylock(sem)) {
		up_write(sem);
		return false;
	}
	return true;
}


/* #pragma mark - counting semaphores */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	air/OS gave each one an event that is on or off. Of two waiters one could
	take the signals of two up() calls, and the other then slept although the
	count was not zero. */


int
down_trylock(struct semaphore *sem)
{
	int result = 1;

	lx_lock_lock(&sem->l);
	if (sem->count > 0) {
		sem->count--;
		result = 0;
	}
	lx_lock_unlock(&sem->l);
	return result;
}


void
down(struct semaphore *sem)
{
	wait_event(*lx_var_waitqueue(sem), down_trylock(sem) == 0);
}


int
down_interruptible(struct semaphore *sem)
{
	return wait_event_interruptible(*lx_var_waitqueue(sem),
		down_trylock(sem) == 0) == 0 ? 0 : -EINTR;
}


int
down_killable(struct semaphore *sem)
{
	return wait_event_killable(*lx_var_waitqueue(sem),
		down_trylock(sem) == 0) == 0 ? 0 : -EINTR;
}


int
down_timeout(struct semaphore *sem, long timeout)
{
	return wait_event_timeout(*lx_var_waitqueue(sem),
		down_trylock(sem) == 0, timeout) > 0 ? 0 : -ETIME;
}


void
up(struct semaphore *sem)
{
	/* who takes it may free it, so it is not touched after the unlock */
	struct wait_queue_head *queue = lx_var_waitqueue(sem);

	lx_lock_lock(&sem->l);
	sem->count++;
	lx_lock_unlock(&sem->l);
	wake_up_all(queue);
}


/* #pragma mark - sequence counters */


void
lx_seqcount_wait(const seqcount_t *s)
{
	int spins = 0;

	while ((READ_ONCE(s->sequence) & 1) != 0) {
		if (++spins < 100)
			cpu_relax();
		else
			lx_haiku_snooze(20);
	}
}
/* SPDX-SnippetEnd */


/* #pragma mark - wound/wait mutexes */

/*	Wait-die for both classes: a context that already holds locks and finds
	a lock held by an older context backs off with -EDEADLK; otherwise it
	waits. Waiting re-checks the holder after every unlock of the lock, so a
	context never waits for an older one while holding locks. */

static atomic_long_t ww_stamp = ATOMIC_LONG_INIT(0);

void
ww_acquire_init(struct ww_acquire_ctx *ctx, struct ww_class *ww_class)
{
	ctx->task = current;
	ctx->stamp = atomic_long_inc_return(&ww_stamp);
	ctx->acquired = 0;
	ctx->wounded = 0;
	ctx->is_wait_die = ww_class->is_wait_die;
	ctx->ww_class = ww_class;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	The holder's age is kept in the lock. air/OS read it from the holder's
	context, which is on the stack of another thread and can be gone. */
static void
ww_mutex_set_holder(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	WRITE_ONCE(lock->ctx, ctx);
	WRITE_ONCE(lock->lx_stamp, ctx != NULL ? (long)ctx->stamp : 0);
	if (ctx != NULL)
		ctx->acquired++;
}


/* whether an older context has the lock and this one has others already */
static bool
ww_mutex_must_back_off(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	long holder = READ_ONCE(lock->lx_stamp);
	return ctx != NULL && ctx->acquired > 0 && holder != 0
		&& holder - (long)ctx->stamp < 0;
}


static int
__ww_mutex_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx,
	bool interruptible)
{
	struct wait_queue_head *wq = lx_var_waitqueue(lock);

	for (;;) {
		if (mutex_trylock(&lock->base)) {
			ww_mutex_set_holder(lock, ctx);
			return 0;
		}
		if (ctx != NULL && READ_ONCE(lock->ctx) == ctx)
			return -EALREADY;
		if (ww_mutex_must_back_off(lock, ctx))
			return -EDEADLK;
		if (interruptible && signal_pending(current))
			return -EINTR;
		/* wait for an unlock, then look again */
		if (interruptible) {
			wait_event_interruptible_timeout(*wq,
				!mutex_is_locked(&lock->base)
					|| ww_mutex_must_back_off(lock, ctx),
				msecs_to_jiffies(50));
		} else {
			wait_event_timeout(*wq, !mutex_is_locked(&lock->base)
				|| ww_mutex_must_back_off(lock, ctx), msecs_to_jiffies(50));
		}
	}
}
/* SPDX-SnippetEnd */


int
ww_mutex_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	return __ww_mutex_lock(lock, ctx, false);
}


int
ww_mutex_lock_interruptible(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	return __ww_mutex_lock(lock, ctx, true);
}


int
ww_mutex_trylock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
	if (!mutex_trylock(&lock->base))
		return 0;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	ww_mutex_set_holder(lock, ctx);
	return 1;
/* SPDX-SnippetEnd */
}


void
ww_mutex_unlock(struct ww_mutex *lock)
{
	struct ww_acquire_ctx *ctx = lock->ctx;
	if (ctx != NULL && ctx->acquired > 0)
		ctx->acquired--;
	WRITE_ONCE(lock->ctx, NULL);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	WRITE_ONCE(lock->lx_stamp, 0);
/* SPDX-SnippetEnd */
	mutex_unlock(&lock->base);
	wake_up_all(lx_var_waitqueue(lock));
}


/* #pragma mark - RCU */

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Readers count themselves in one of two counters. synchronize_rcu() sends
	new readers to the other one and waits for the first to empty, twice, so
	readers that keep coming cannot hold it up. air/OS had one counter, which
	never reached zero while readers overlapped. call_rcu() queues callbacks
	for a thread that runs them in batches after a grace period. */

/*	Each reader counts in one of several places, so that readers on different
	processors do not wait for the same piece of memory. */
#define RCU_PLACES	64

struct rcu_place {
	long readers[2];
} __attribute__((aligned(64)));

static struct rcu_place rcu_places[RCU_PLACES];
static unsigned long rcu_index;
static DEFINE_MUTEX(rcu_sync_lock);

static inline long *
rcu_readers(const void *who, int index)
{
	unsigned long place = ((unsigned long)who >> 4) * 0x9e3779b97f4a7c15ul >> 58;

	return &rcu_places[place].readers[index];
}


static inline int
rcu_enter(const void *who)
{
	int index = (int)(__atomic_load_n(&rcu_index, __ATOMIC_SEQ_CST) & 1);

	__atomic_add_fetch(rcu_readers(who, index), 1, __ATOMIC_SEQ_CST);
	return index;
}


static inline void
rcu_leave(const void *who, int index)
{
	__atomic_sub_fetch(rcu_readers(who, index), 1, __ATOMIC_SEQ_CST);
}


void
lx_spin_lock(struct lx_lock *lock)
{
	lx_lock_lock(lock);
	WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
	lock->reader = rcu_enter(lock);
}


int
lx_spin_trylock(struct lx_lock *lock)
{
	if (!lx_lock_trylock(lock))
		return 0;
	WRITE_ONCE(lock->owner_site, __builtin_return_address(0));
	lock->reader = rcu_enter(lock);
	return 1;
}


/*	A reader until the lock is free: after that the lock may be gone, when it is
	part of something that RCU frees. */
void
lx_spin_unlock(struct lx_lock *lock)
{
	int index = lock->reader;

	lx_lock_unlock(lock);
	rcu_leave(lock, index);
}


void
lx_rcu_read_lock(void)
{
	struct task_struct *task = current;
	if (task->lx_rcu_nesting++ > 0)
		return;
	task->lx_rcu_index = rcu_enter(task);
}


void
lx_rcu_read_unlock(void)
{
	struct task_struct *task = current;
	if (--task->lx_rcu_nesting > 0)
		return;
	rcu_leave(task, task->lx_rcu_index);
}


/*	A reader that is not a thread: another one may let go of it. "who" is only a
	number here, and what it points to may be gone. */
int
lx_rcu_hold(const void *who)
{
	return rcu_enter(who);
}


void
lx_rcu_let_go(const void *who, int index, int count)
{
	__atomic_sub_fetch(rcu_readers(who, index), count, __ATOMIC_SEQ_CST);
}


void
synchronize_rcu(void)
{
	int pass;

	mutex_lock(&rcu_sync_lock);
	for (pass = 0; pass < 2; pass++) {
		unsigned long old = __atomic_fetch_add(&rcu_index, 1,
			__ATOMIC_SEQ_CST) & 1;
		int spins = 0;
		int i;

		for (i = 0; i < RCU_PLACES; i++) {
			while (__atomic_load_n(&rcu_places[i].readers[old],
					__ATOMIC_SEQ_CST) != 0) {
				if (++spins < 100)
					cpu_relax();
				else
					lx_haiku_snooze(20);
			}
		}
	}
	mutex_unlock(&rcu_sync_lock);
}
/* SPDX-SnippetEnd */


/* #pragma mark - SRCU (see lx/lock.h) */

int
lx_srcu_read_lock(struct srcu_struct *srcu)
{
	int index = (int)(__atomic_load_n(&srcu->index, __ATOMIC_SEQ_CST) & 1);
	__atomic_add_fetch(&srcu->readers[index], 1, __ATOMIC_SEQ_CST);
	return index;
}


void
lx_srcu_read_unlock(struct srcu_struct *srcu, int index)
{
	__atomic_sub_fetch(&srcu->readers[index & 1], 1, __ATOMIC_SEQ_CST);
}


void
lx_synchronize_srcu(struct srcu_struct *srcu)
{
	int pass;

	mutex_lock(&srcu->lx_sync);	/* R5: one per structure */
	for (pass = 0; pass < 2; pass++) {
		unsigned long old = __atomic_fetch_add(&srcu->index, 1,
			__ATOMIC_SEQ_CST) & 1;
		int spins = 0;
		while (__atomic_load_n(&srcu->readers[old], __ATOMIC_SEQ_CST) != 0) {
			if (++spins < 100)
				cpu_relax();
			else
				lx_haiku_snooze(spins < 1000 ? 20 : 1000);
		}
	}
	mutex_unlock(&srcu->lx_sync);
}


static DEFINE_SPINLOCK(rcu_lock);
static struct rcu_head *rcu_queue;
static struct rcu_head **rcu_queue_tail = &rcu_queue;
static unsigned long rcu_queued, rcu_done;
static DECLARE_WAIT_QUEUE_HEAD(rcu_done_wait);
static struct task_struct *rcu_thread;
static DECLARE_WAIT_QUEUE_HEAD(rcu_thread_wait);

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	kfree_rcu() gives no function but how far the head is into the object. Then
	it needs no memory, and it is also called when there is none left. air/OS
	waited for the readers in that case, and for ever if it was one itself. */
#define RCU_LARGEST_OFFSET	4096ul


static void
rcu_run_callback(struct rcu_head *head)
{
	unsigned long offset = (unsigned long)head->func;

	if (offset < RCU_LARGEST_OFFSET)
		kvfree((char *)head - offset);
	else
		head->func(head);
}


/*	Ends only when nothing is queued any more, also not by the last callback. */
static int
rcu_thread_main(void *unused)
{
	for (;;) {
		struct rcu_head *batch;
		unsigned long count = 0;

		wait_event_timeout(rcu_thread_wait, READ_ONCE(rcu_queue) != NULL
			|| kthread_should_stop(), msecs_to_jiffies(1000));

		spin_lock(&rcu_lock);
		batch = rcu_queue;
		WRITE_ONCE(rcu_queue, NULL);
		rcu_queue_tail = &rcu_queue;
		spin_unlock(&rcu_lock);
		if (batch == NULL) {
			if (kthread_should_stop())
				return 0;
			continue;
		}

		synchronize_rcu();
		while (batch != NULL) {
			struct rcu_head *next = batch->next;
			rcu_read_lock();	/* as on Linux */
			rcu_run_callback(batch);
			rcu_read_unlock();
			batch = next;
			count++;
		}

		spin_lock(&rcu_lock);
		rcu_done += count;
		spin_unlock(&rcu_lock);
		wake_up_all(&rcu_done_wait);
	}
}


int lx_rcu_init(void);

int
lx_rcu_init(void)
{
	struct task_struct *thread = kthread_run(rcu_thread_main, NULL, "linux rcu");

	if (IS_ERR(thread))
		return PTR_ERR(thread);
	rcu_thread = thread;
	return 0;
}
/* SPDX-SnippetEnd */


void
call_rcu(struct rcu_head *head, rcu_callback_t func)
{
	WARN_ON_ONCE(READ_ONCE(rcu_thread) == NULL);	/* R5: started by lx_rcu_init() */
	head->func = func;
	head->next = NULL;
	spin_lock(&rcu_lock);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	WRITE_ONCE(*rcu_queue_tail, head);	/* R5: read without the lock */
/* SPDX-SnippetEnd */
	rcu_queue_tail = &head->next;
	rcu_queued++;
	spin_unlock(&rcu_lock);
	wake_up(&rcu_thread_wait);
}


/* for a watchdog: call_rcu() callbacks queued but not run yet */
unsigned long
lx_rcu_backlog(void)
{
	unsigned long backlog;
	spin_lock(&rcu_lock);
	backlog = rcu_queued - rcu_done;
	spin_unlock(&rcu_lock);
	return backlog;
}


void
rcu_barrier(void)
{
	unsigned long target;
	spin_lock(&rcu_lock);
	target = rcu_queued;
	spin_unlock(&rcu_lock);
	if (READ_ONCE(rcu_thread) == NULL)
		return;
	wake_up(&rcu_thread_wait);
	wait_event(rcu_done_wait, ({
		unsigned long done;
		spin_lock(&rcu_lock);
		done = rcu_done;
		spin_unlock(&rcu_lock);
		(long)(done - target) >= 0;
	}));
}


void lx_rcu_exit(void);

void
lx_rcu_exit(void)
{
	struct task_struct *thread = READ_ONCE(rcu_thread);
	if (thread == NULL)
		return;
	rcu_barrier();
	kthread_stop(thread);
	rcu_thread = NULL;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
void
lx_kfree_rcu(void *object, struct rcu_head *head)
{
	unsigned long offset = (char *)head - (char *)object;

	if (object == NULL)
		return;
	BUG_ON(offset >= RCU_LARGEST_OFFSET);
	call_rcu(head, (rcu_callback_t)offset);
}
/* SPDX-SnippetEnd */

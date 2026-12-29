/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	Tasks, sleeping and waking, kernel threads.

	Each task has a binary event. A sleeping task sets its state, then
	schedule() waits on the event unless a waker has already set the state
	back to TASK_RUNNING (and signalled the event). A stale signal only causes
	a spurious wakeup, which Linux's wait loops tolerate. */

#include <lx/haiku.h>
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
#include <r5_layer_haiku.h>
/* SPDX-SnippetEnd */


struct lx_task_private {
	void *event;
	lx_thread_id thread;
};

struct kthread {
	int (*threadfn)(void *);
	void *data;
	unsigned long flags;
	struct completion exited;
	struct completion parked;
	int result;
	lx_thread_id thread;
	spinlock_t park_lock;	/* R5: for the two bits and "parked" */
};

#define KTHREAD_SHOULD_STOP	0
#define KTHREAD_SHOULD_PARK	1
#define KTHREAD_IS_PARKED	2

static struct pid lx_kernel_pid = { .count = REFCOUNT_INIT(1), .nr = 0 };


/* #pragma mark - teams' mms */

static LIST_HEAD(lx_team_mms);
static DEFINE_SPINLOCK(lx_team_mms_lock);


static struct mm_struct *
lx_team_mm_find(int team)
{
	struct mm_struct *mm;
	list_for_each_entry(mm, &lx_team_mms, lx_link) {
		if (mm->lx_team == team && atomic_inc_not_zero(&mm->mm_count))
			return mm;
	}
	return NULL;
}


/* the team's mm, with a reference */
static struct mm_struct *
lx_team_mm_get(int team)
{
	struct mm_struct *mm, *other;

	spin_lock(&lx_team_mms_lock);
	mm = lx_team_mm_find(team);
	spin_unlock(&lx_team_mms_lock);
	if (mm != NULL)
		return mm;

	mm = kzalloc(sizeof(*mm), GFP_KERNEL | __GFP_R5_WAIT);
	if (mm == NULL)
		return NULL;
	init_rwsem(&mm->mmap_lock);
	atomic_set(&mm->mm_users, 1);
	atomic_set(&mm->mm_count, 1);
	mm->lx_team = team;
	spin_lock(&lx_team_mms_lock);
	other = lx_team_mm_find(team);
	if (other == NULL)
		list_add(&mm->lx_link, &lx_team_mms);
	spin_unlock(&lx_team_mms_lock);
	if (other != NULL) {
		kfree(mm);
		return other;
	}
	return mm;
}


void
mmdrop(struct mm_struct *mm)
{
	bool last;

	spin_lock(&lx_team_mms_lock);
	last = atomic_dec_and_test(&mm->mm_count);
	if (last)
		list_del(&mm->lx_link);
	spin_unlock(&lx_team_mms_lock);
	if (last)
		kfree(mm);
}


/* #pragma mark - tasks */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
struct task_struct *
get_task_struct(struct task_struct *task)
{
	refcount_inc(&task->lx_usage);
	return task;
}


void
put_task_struct(struct task_struct *task)
{
	struct lx_task_private *priv = task->lx_private;

	if (!refcount_dec_and_test(&task->lx_usage))
		return;
	if (task->mm != NULL)
		mmdrop(task->mm);
	if (priv != NULL) {
		lx_haiku_event_delete(priv->event);
		kfree(priv);
	}
	if (task->thread_pid != NULL && task->thread_pid != &lx_kernel_pid)
		put_pid(task->thread_pid);
	kfree(task);
}


/* the thread has ended */
static void
lx_task_free(void *_task)
{
	struct task_struct *task = _task;

	/* the task of a kthread goes in kthread_stop() */
	if (task->lx_kthread == NULL)
		put_task_struct(task);
}
/* SPDX-SnippetEnd */


static struct task_struct *
lx_task_create(lx_thread_id thread, bool kernel_thread)
{
	struct task_struct *task = kzalloc(sizeof(*task), GFP_KERNEL | __GFP_R5_WAIT);
	struct lx_task_private *priv = kzalloc(sizeof(*priv), GFP_KERNEL | __GFP_R5_WAIT);
	if (task == NULL || priv == NULL)
		goto fail;
	priv->event = lx_haiku_event_create();
	if (priv->event == NULL)
		goto fail;
	priv->thread = thread;
	task->lx_private = priv;
	task->__state = TASK_RUNNING;
	refcount_set(&task->lx_usage, 1);
	task->pid = thread;
	task->group_leader = task;
	if (kernel_thread) {
		task->flags = PF_KTHREAD;
		task->tgid = 0;
		task->thread_pid = &lx_kernel_pid;
	} else {
		struct pid *pid = kzalloc(sizeof(*pid), GFP_KERNEL | __GFP_R5_WAIT);
		task->tgid = lx_haiku_current_team();
		if (pid != NULL) {
			refcount_set(&pid->count, 1);
			pid->nr = task->tgid;
		}
		task->thread_pid = pid != NULL ? pid : &lx_kernel_pid;
		/* Haiku's own kernel threads have no mm, as Linux kernel threads */
		if (task->tgid != LX_HAIKU_KERNEL_TEAM)
			task->mm = lx_team_mm_get(task->tgid);
		/* SPDX-SnippetBegin
		 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		 * SPDX-License-Identifier: MIT */
		/* it would count as a thread of the kernel */
		if (pid == NULL
			|| (task->tgid != LX_HAIKU_KERNEL_TEAM && task->mm == NULL)) {
			put_task_struct(task);
			return NULL;
		}
		/* SPDX-SnippetEnd */
	}
	lx_haiku_thread_name(thread, task->comm, sizeof(task->comm));
	if (!kernel_thread)
		lx_haiku_team_name(task->tgid, task->comm, sizeof(task->comm));
	return task;

fail:
	if (priv != NULL && priv->event != NULL)
		lx_haiku_event_delete(priv->event);
	kfree(priv);
	kfree(task);
	return NULL;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
int lx_sched_init(void);

int
lx_sched_init(void)
{
	return lx_haiku_set_task_exit_hook(lx_task_free);
}
/* SPDX-SnippetEnd */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Of the thread that calls, or NULL when there is no memory for it. */
static struct task_struct *
lx_task_of_caller(void)
{
	lx_thread_id thread = lx_haiku_current_thread();
	struct task_struct *task = lx_haiku_task_lookup(thread);

	if (likely(task != NULL))
		return task;
	task = lx_task_create(thread, false);
	/* unknown, it would be another task the next time, without its flags */
	if (task != NULL && lx_haiku_task_register(thread, task) != 0) {
		put_task_struct(task);
		return NULL;
	}
	return task;
}


/*	Where a thread comes in that may be new here. After a 0 lx_get_current()
	always has a task for it. */
int
lx_task_enter(void)
{
	return lx_task_of_caller() != NULL ? 0 : -ENOMEM;
}


/*	The same where nobody can be told that it failed. */
void
lx_task_enter_wait(void)
{
	while (lx_task_enter() != 0)
		lx_haiku_snooze(10000);
}


struct task_struct *
lx_get_current(void)
{
	struct task_struct *task = lx_task_of_caller();

	/* a way in that does not call lx_task_enter() */
	if (task == NULL)
		lx_haiku_panic("gpu layer: no memory for a task");
	return task;
}
/* SPDX-SnippetEnd */


/* #pragma mark - sleeping and waking */


/*	Bring-up aid: waits without a timeout that last longer than this many
	seconds get the waiting thread's stack logged (0: off). */
int hung_wait_s = 30;
module_param(hung_wait_s, int, 0644);


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	One sleep, that somebody who wakes this thread ends (0). It is also -EINTR
	or -ETIMEDOUT. A wait without an end is noted once in the log. */
static int
lx_sleep(struct task_struct *task, long long timeout_us, int interrupt,
	unsigned int state)
{
	struct lx_task_private *priv = task->lx_private;
	bool reported = false;
	int result;

	if (timeout_us >= 0 || hung_wait_s <= 0 || task->lx_idle)
		return lx_haiku_event_wait_etc(priv->event, timeout_us, interrupt);

	for (;;) {
		char what[96];

		result = lx_haiku_event_wait_etc(priv->event,
			(long long)hung_wait_s * 1000000, interrupt);
		if (result != -ETIMEDOUT)
			break;
		if (!reported) {
			snprintf(what, sizeof(what), "waiting for %d s (state %#x)",
				hung_wait_s, state);
			lx_haiku_log_stack(what);
			reported = true;
		}
	}
	if (reported)
		pr_info("lx: thread %d: the wait ended\n", task->pid);
	return result;
}


static long
lx_schedule_us(long long timeout_us)
{
	struct task_struct *task = current;
	long long start = lx_haiku_system_time();
	long long remaining = timeout_us;
	unsigned int state = READ_ONCE(task->__state);
	int interrupt;
	int result;

	if (state == TASK_RUNNING)
		return 1;

	/* a signal ends interruptible waits (the waiter checks signal_pending()) */
	interrupt = (state & TASK_INTERRUPTIBLE) ? LX_HAIKU_WAIT_INTERRUPTIBLE
		: (state & TASK_WAKEKILL) ? LX_HAIKU_WAIT_KILLABLE
		: LX_HAIKU_WAIT_UNINTERRUPTIBLE;

	/*	Who wakes a thread changes its state first and signals the event after
		that. A thread that did not sleep yet can be far away by then, and the
		signal waits for its next sleep. In air/OS that sleep ended at once. The
		state tells which of the two it is. */
	do {
		result = lx_sleep(task, remaining, interrupt, state);
		if (timeout_us >= 0) {
			remaining = max_t(long long, 0,
				timeout_us - (lx_haiku_system_time() - start));
		}
	} while (result == 0 && remaining != 0
		&& READ_ONCE(task->__state) != TASK_RUNNING);
	WRITE_ONCE(task->__state, TASK_RUNNING);
	return timeout_us < 0 ? 1 : remaining;
}
/* SPDX-SnippetEnd */


void
schedule(void)
{
	lx_schedule_us(-1);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	What is left is counted in whole jiffies, as on Linux. air/OS rounded it up,
	so a wait that was woken more than once per jiffy never ran out of time. */
long
schedule_timeout(long timeout)
{
	/* longer than any computer runs, and far from what 64 bits can hold */
	static const long kLongest = 1l << 50;
	unsigned long end;
	long left;

	if (timeout == MAX_SCHEDULE_TIMEOUT || timeout < 0) {
		schedule();
		return MAX_SCHEDULE_TIMEOUT;
	}
	if (READ_ONCE(current->__state) == TASK_RUNNING)
		return timeout;
	end = jiffies + timeout;
	lx_schedule_us((long long)min(timeout, kLongest) * (USEC_PER_SEC / HZ));
	left = (long)(end - jiffies);
	return left > 0 ? left : 0;
}
/* SPDX-SnippetEnd */


long
schedule_timeout_interruptible(long timeout)
{
	__set_current_state(TASK_INTERRUPTIBLE);
	return schedule_timeout(timeout);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
unsigned long
msleep_interruptible(unsigned int ms)
{
	long left = ms;	/* a jiffy is a millisecond */

	BUILD_BUG_ON(HZ != 1000);
	while (left > 0 && !signal_pending(current))
		left = schedule_timeout_interruptible(left);
	return max(left, 0l);
}
/* SPDX-SnippetEnd */


long
schedule_timeout_killable(long timeout)
{
	__set_current_state(TASK_KILLABLE);
	return schedule_timeout(timeout);
}


long
schedule_timeout_uninterruptible(long timeout)
{
	__set_current_state(TASK_UNINTERRUPTIBLE);
	return schedule_timeout(timeout);
}


long
schedule_timeout_idle(long timeout)
{
	__set_current_state(TASK_IDLE);
	return schedule_timeout(timeout);
}


int
schedule_hrtimeout_range(ktime_t *expires, u64 delta,
	const enum hrtimer_mode mode)
{
	long long timeout_us;
	if (expires == NULL) {
		schedule();
		return -EINTR;
	}
	timeout_us = (mode & HRTIMER_MODE_REL) ? ktime_to_us(*expires)
		: ktime_to_us(*expires - ktime_get());
	if (timeout_us <= 0) {
		__set_current_state(TASK_RUNNING);
		return 0;
	}
	return lx_schedule_us(timeout_us) > 0 ? -EINTR : 0;
}


int
schedule_hrtimeout(ktime_t *expires, const enum hrtimer_mode mode)
{
	return schedule_hrtimeout_range(expires, 0, mode);
}


int lx_kthread_start_if_new(struct task_struct *task);

int
wake_up_state(struct task_struct *task, unsigned int state)
{
	struct lx_task_private *priv = task->lx_private;
	unsigned int old;
	if (unlikely(task->lx_kthread != NULL) && lx_kthread_start_if_new(task))
		return 1;
	old = READ_ONCE(task->__state);
	do {
		if (!(old & state))
			return 0;
	} while (!__atomic_compare_exchange_n(&task->__state, &old, TASK_RUNNING,
		false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
	lx_haiku_event_signal(priv->event);
	return 1;
}


int
wake_up_process(struct task_struct *task)
{
	return wake_up_state(task, TASK_NORMAL);
}


void
yield(void)
{
	lx_haiku_yield();
}


void
sched_set_fifo(struct task_struct *task)
{
	struct lx_task_private *priv = task->lx_private;
	lx_haiku_set_priority(priv->thread, LX_HAIKU_PRIORITY_URGENT);
}


void
sched_set_fifo_low(struct task_struct *task)
{
	struct lx_task_private *priv = task->lx_private;
	lx_haiku_set_priority(priv->thread, LX_HAIKU_PRIORITY_DISPLAY);
}


void
sched_set_normal(struct task_struct *task, int nice)
{
	struct lx_task_private *priv = task->lx_private;
	lx_haiku_set_priority(priv->thread, LX_HAIKU_PRIORITY_NORMAL);
}


/* #pragma mark - pids */


struct pid *
get_pid(struct pid *pid)
{
	if (pid != NULL && pid != &lx_kernel_pid)
		refcount_inc(&pid->count);
	return pid;
}


void
put_pid(struct pid *pid)
{
	if (pid != NULL && pid != &lx_kernel_pid
		&& refcount_dec_and_test(&pid->count))
		kfree(pid);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/* Knows only the program that calls. For another one it says that it is gone,
 * which every caller has to expect. */
struct task_struct *
pid_task(struct pid *pid, enum pid_type type)
{
	struct task_struct *task = current;

	return pid != NULL && pid->nr == task->tgid ? task : NULL;
}


/* the caller gives it back with put_task_struct() */
struct task_struct *
get_pid_task(struct pid *pid, enum pid_type type)
{
	struct task_struct *task = pid_task(pid, type);

	return task != NULL ? get_task_struct(task) : NULL;
}
/* SPDX-SnippetEnd */


/* #pragma mark - kernel threads */


static int
kthread_main(void *_task)
{
	struct task_struct *task = _task;
	struct kthread *kthread = task->lx_kthread;
	struct lx_task_private *priv = task->lx_private;

	/* kthread_stop() frees the task, not the end of this thread: see
	 * lx_haiku_task_register_owned() */
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	 * SPDX-License-Identifier: MIT */
	if (lx_haiku_task_register_owned(priv->thread, task) != 0)
		lx_haiku_panic("linux compat: no memory for a task");
	/* SPDX-SnippetEnd */

	/* Linux threads start stopped until wake_up_process() */
	if (!test_bit(KTHREAD_SHOULD_STOP, &kthread->flags))
		kthread->result = kthread->threadfn(kthread->data);
	else
		kthread->result = -EINTR;

	complete_all(&kthread->exited);
	return 0;
}


struct task_struct *
kthread_create_on_node(int (*threadfn)(void *data), void *data, int node,
	const char namefmt[], ...)
{
	struct task_struct *task;
	struct kthread *kthread;
	char name[32];
	va_list args;
	lx_thread_id thread;

	va_start(args, namefmt);
	vsnprintf(name, sizeof(name), namefmt, args);
	va_end(args);

	kthread = kzalloc(sizeof(*kthread), GFP_KERNEL);
	if (kthread == NULL)
		return ERR_PTR(-ENOMEM);
	kthread->threadfn = threadfn;
	kthread->data = data;
	init_completion(&kthread->exited);
	init_completion(&kthread->parked);
	spin_lock_init(&kthread->park_lock);

	/* the task exists before the thread, so that wake_up_process() works */
	task = lx_task_create(0, true);
	if (task == NULL) {
		kfree(kthread);
		return ERR_PTR(-ENOMEM);
	}
	task->lx_kthread = kthread;
	strscpy(task->comm, name, sizeof(task->comm));

	thread = lx_haiku_spawn(kthread_main, name, LX_HAIKU_PRIORITY_NORMAL, task);
	if (thread < 0) {
		task->lx_kthread = NULL;
		lx_task_free(task);
		kfree(kthread);
		return ERR_PTR(-ENOMEM);
	}
	((struct lx_task_private *)task->lx_private)->thread = thread;
	kthread->thread = thread;
	task->pid = thread;
	/* not running yet: the first wake_up_process() resumes it */
	task->__state = TASK_UNINTERRUPTIBLE | TASK_NEW;
	return task;
}


/* wake_up_process() of a new kthread starts it */
int
lx_kthread_start_if_new(struct task_struct *task)
{
	unsigned int old = READ_ONCE(task->__state);
	if (task->lx_kthread == NULL || !(old & TASK_NEW))
		return 0;
	if (!__atomic_compare_exchange_n(&task->__state, &old, TASK_RUNNING,
			false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
		return 0;
	lx_haiku_resume(task->lx_kthread->thread);
	return 1;
}


static struct kthread *
to_kthread(struct task_struct *task)
{
	return task->lx_kthread;
}


bool
kthread_should_stop(void)
{
	struct kthread *kthread = to_kthread(current);
	return kthread != NULL && test_bit(KTHREAD_SHOULD_STOP, &kthread->flags);
}


bool
kthread_should_park(void)
{
	struct kthread *kthread = to_kthread(current);
	return kthread != NULL && test_bit(KTHREAD_SHOULD_PARK, &kthread->flags);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Both bits change together, with a lock. In air/OS a thread that was let go
	and parked again before it had run still counted as parked, said nothing,
	and who parked it waited for ever. */
void
kthread_parkme(void)
{
	struct kthread *kthread = to_kthread(current);
	bool park;

	if (kthread == NULL)
		return;
	for (;;) {
		set_current_state(TASK_PARKED);
		spin_lock(&kthread->park_lock);
		park = test_bit(KTHREAD_SHOULD_PARK, &kthread->flags);
		if (park && !test_and_set_bit(KTHREAD_IS_PARKED, &kthread->flags))
			complete(&kthread->parked);
		spin_unlock(&kthread->park_lock);
		if (!park)
			break;
		current->lx_idle = 1;
		schedule();
		current->lx_idle = 0;
	}
	__set_current_state(TASK_RUNNING);
}


int
kthread_park(struct task_struct *task)
{
	struct kthread *kthread = to_kthread(task);
	bool parked;

	if (kthread == NULL)
		return -ENOSYS;
	spin_lock(&kthread->park_lock);
	parked = test_and_set_bit(KTHREAD_SHOULD_PARK, &kthread->flags);
	spin_unlock(&kthread->park_lock);
	if (!parked && task != current) {
		wake_up_process(task);
		wait_for_completion(&kthread->parked);
	}
	return 0;
}


void
kthread_unpark(struct task_struct *task)
{
	struct kthread *kthread = to_kthread(task);

	if (kthread == NULL)
		return;
	spin_lock(&kthread->park_lock);
	clear_bit(KTHREAD_SHOULD_PARK, &kthread->flags);
	clear_bit(KTHREAD_IS_PARKED, &kthread->flags);
	reinit_completion(&kthread->parked);
	spin_unlock(&kthread->park_lock);
	wake_up_state(task, TASK_PARKED);
}
/* SPDX-SnippetEnd */


int
kthread_stop(struct task_struct *task)
{
	struct kthread *kthread = to_kthread(task);
	int result;

	if (kthread == NULL)
		return -EINVAL;

	set_bit(KTHREAD_SHOULD_STOP, &kthread->flags);
	kthread_unpark(task);
	if (!lx_kthread_start_if_new(task))
		wake_up_process(task);
	wait_for_completion(&kthread->exited);
	lx_haiku_wait_for_thread(kthread->thread);
	result = kthread->result;

	lx_haiku_task_unregister(kthread->thread);
	task->lx_kthread = NULL;
	kfree(kthread);
	put_task_struct(task);
	return result;
}


int
kthread_stop_put(struct task_struct *task)
{
	int result = kthread_stop(task);
	put_task_struct(task);	/* R5: that of who calls */
	return result;
}

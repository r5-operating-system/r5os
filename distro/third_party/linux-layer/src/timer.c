/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	Time and timers. timer_list and hrtimer callbacks run on one thread,
	in deadline order; each kind is kept on its own list sorted by deadline
	in nanoseconds. The thread sleeps until the earliest deadline.
	Once a callback has returned, the thread does not touch its timer again
	(unless an hrtimer asks to be restarted): the callback, or a thread it
	woke, may have freed it. Which callback runs is therefore kept here,
	not in the timer. */

#include <lx/haiku.h>


s64
lx_system_time_ns(void)
{
	return lx_haiku_system_time() * NSEC_PER_USEC;
}


s64
lx_real_time_ns(void)
{
	return lx_haiku_real_time() * NSEC_PER_USEC;
}


void
lx_spin_us(u64 us)
{
	lx_haiku_spin(us);
}


void
lx_sleep_us(u64 us)
{
	lx_haiku_snooze(us);
}


/* #pragma mark - the timer thread */


static DEFINE_SPINLOCK(timer_lock);
static LIST_HEAD(timer_list_head);		/* struct timer_list, by expires */
static LIST_HEAD(hrtimer_list_head);	/* struct hrtimer, by expires */
static struct task_struct *timer_thread;
static void *timer_event;
static DECLARE_WAIT_QUEUE_HEAD(timer_callback_done);
static struct timer_list *running_timer;	/* whose callback runs now */
static struct hrtimer *running_hrtimer;

static s64
timer_list_deadline(const struct timer_list *timer)
{
	return timer->lx_deadline;
}


static bool timer_thread_stop;

static int
timer_thread_main(void *unused)
{
	while (!READ_ONCE(timer_thread_stop)) {
		struct timer_list *timer = NULL;
		struct hrtimer *hrtimer = NULL;
		void (*function)(struct timer_list *) = NULL;
		s64 now = lx_system_time_ns();
		s64 next = S64_MAX;

		spin_lock(&timer_lock);
		if (!list_empty(&timer_list_head)) {
			struct timer_list *first = list_first_entry(&timer_list_head,
				struct timer_list, entry);
			if (timer_list_deadline(first) <= now)
				timer = first;
			else
				next = timer_list_deadline(first);
		}
		if (timer == NULL && !list_empty(&hrtimer_list_head)) {
			struct hrtimer *first = list_first_entry(&hrtimer_list_head,
				struct hrtimer, entry);
			if (first->node.expires <= now)
				hrtimer = first;
			else
				next = min(next, first->node.expires);
		}
		if (timer != NULL) {
			list_del_init(&timer->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
			/* timer_pending() reads it without the lock */
			WRITE_ONCE(timer->queued, 0);
/* SPDX-SnippetEnd */
			function = timer->function;
			WRITE_ONCE(running_timer, timer);
		} else if (hrtimer != NULL) {
			list_del_init(&hrtimer->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
			WRITE_ONCE(hrtimer->queued, 0);
/* SPDX-SnippetEnd */
			WRITE_ONCE(running_hrtimer, hrtimer);
		}
		spin_unlock(&timer_lock);

		if (timer != NULL) {
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
			rcu_read_lock();
			function(timer);
			rcu_read_unlock();
/* SPDX-SnippetEnd */
			spin_lock(&timer_lock);
			WRITE_ONCE(running_timer, NULL);
			spin_unlock(&timer_lock);
			wake_up_all(&timer_callback_done);
			continue;
		}
		if (hrtimer != NULL) {
			enum hrtimer_restart restart = HRTIMER_NORESTART;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
			rcu_read_lock();
			if (hrtimer->function != NULL)
				restart = hrtimer->function(hrtimer);
			rcu_read_unlock();
/* SPDX-SnippetEnd */
			spin_lock(&timer_lock);
			WRITE_ONCE(running_hrtimer, NULL);
			if (restart == HRTIMER_RESTART && !hrtimer->queued) {
				struct hrtimer *pos;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
				WRITE_ONCE(hrtimer->queued, 1);
/* SPDX-SnippetEnd */
				list_for_each_entry(pos, &hrtimer_list_head, entry) {
					if (pos->node.expires > hrtimer->node.expires)
						break;
				}
				list_add_tail(&hrtimer->entry, &pos->entry);
			}
			spin_unlock(&timer_lock);
			wake_up_all(&timer_callback_done);
			continue;
		}

		lx_haiku_event_wait(timer_event, next == S64_MAX ? -1
			: max_t(s64, (next - now) / NSEC_PER_USEC, 1));
	}
	return 0;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
int lx_timer_init(void);

int
lx_timer_init(void)
{
	struct task_struct *thread;

	timer_event = lx_haiku_event_create();
	if (timer_event == NULL)
		return -ENOMEM;
	thread = kthread_create(timer_thread_main, NULL, "linux timers");
	if (IS_ERR(thread)) {
		lx_haiku_event_delete(timer_event);
		timer_event = NULL;
		return PTR_ERR(thread);
	}
	lx_haiku_set_priority(thread->pid, LX_HAIKU_PRIORITY_URGENT);
	wake_up_process(thread);
	smp_store_release(&timer_thread, thread);
	return 0;
}
/* SPDX-SnippetEnd */


void lx_timer_exit(void);

void
lx_timer_exit(void)
{
	struct task_struct *thread = smp_load_acquire(&timer_thread);
	if (thread == NULL)
		return;
	WRITE_ONCE(timer_thread_stop, true);
	lx_haiku_event_signal(timer_event);
	kthread_stop(thread);
	timer_thread = NULL;
	timer_thread_stop = false;
	lx_haiku_event_delete(timer_event);
	timer_event = NULL;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static inline void
timer_kick(void)
{
	if (WARN_ON_ONCE(smp_load_acquire(&timer_thread) == NULL))
		return;
	lx_haiku_event_signal(timer_event);
}
/* SPDX-SnippetEnd */


/* #pragma mark - timer_list */


void
timer_setup(struct timer_list *timer, void (*func)(struct timer_list *),
	unsigned int flags)
{
	INIT_LIST_HEAD(&timer->entry);
	timer->function = func;
	timer->flags = flags;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* timer_pending() reads it without the lock */
	WRITE_ONCE(timer->queued, 0);
/* SPDX-SnippetEnd */
	timer->expires = 0;
}


static void
timer_enqueue_locked(struct timer_list *timer)
{
	struct timer_list *pos;
	list_for_each_entry(pos, &timer_list_head, entry) {
		if (pos->lx_deadline > timer->lx_deadline)
			break;
	}
	list_add_tail(&timer->entry, &pos->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* timer_pending() reads it without the lock */
	WRITE_ONCE(timer->queued, 1);
/* SPDX-SnippetEnd */
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
int
mod_timer(struct timer_list *timer, unsigned long expires)
{
	/* what is further away than this comes never; times 1000000 it fits */
	static const long kFurthest = 1l << 42;
	unsigned long now = jiffies;
	long distance = clamp((long)(expires - now), 0l, kFurthest);
	int was_pending;

	spin_lock(&timer_lock);
	if (timer->entry.next == NULL)
		INIT_LIST_HEAD(&timer->entry);
	was_pending = timer->queued;
	if (timer->function == NULL) {
		/* timer_shutdown() */
		spin_unlock(&timer_lock);
		return 0;
	}
	if (was_pending)
		list_del_init(&timer->entry);
	timer->expires = expires;
	timer->lx_deadline = (s64)(now + distance) * (NSEC_PER_SEC / HZ);
	timer_enqueue_locked(timer);
	spin_unlock(&timer_lock);
	timer_kick();
	return was_pending;
}
/* SPDX-SnippetEnd */


void
add_timer(struct timer_list *timer)
{
	mod_timer(timer, timer->expires);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static int
timer_stop(struct timer_list *timer, bool wait, bool shutdown)
{
	int was_pending = 0;

	for (;;) {
		bool running;

		spin_lock(&timer_lock);
		if (timer->queued) {
			list_del_init(&timer->entry);
			WRITE_ONCE(timer->queued, 0);
			was_pending = 1;
		}
		if (shutdown)
			timer->function = NULL;
		running = running_timer == timer;
		spin_unlock(&timer_lock);
		if (!wait || !running || current == timer_thread)
			return was_pending;
		/* its function may start it again, so look again after that */
		wait_event(timer_callback_done, READ_ONCE(running_timer) != timer);
	}
}


int
timer_delete(struct timer_list *timer)
{
	return timer_stop(timer, false, false);
}


int
timer_delete_sync(struct timer_list *timer)
{
	return timer_stop(timer, true, false);
}


int
timer_shutdown(struct timer_list *timer)
{
	return timer_stop(timer, false, true);
}


int
timer_shutdown_sync(struct timer_list *timer)
{
	return timer_stop(timer, true, true);
}
/* SPDX-SnippetEnd */


/* #pragma mark - hrtimer */


void
hrtimer_setup(struct hrtimer *timer,
	enum hrtimer_restart (*function)(struct hrtimer *), int clock_id,
	enum hrtimer_mode mode)
{
	memset(timer, 0, sizeof(*timer));
	INIT_LIST_HEAD(&timer->entry);
	timer->function = function;
	timer->clock = clock_id;
}


void
hrtimer_start_range_ns(struct hrtimer *timer, ktime_t tim, u64 range_ns,
	const enum hrtimer_mode mode)
{
	struct hrtimer *pos;
	ktime_t now = ktime_get();
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	if (READ_ONCE(timer->entry.next) == NULL)
		INIT_LIST_HEAD(&timer->entry);
/* SPDX-SnippetEnd */
	if (mode & HRTIMER_MODE_REL)
		tim = tim < KTIME_MAX - now ? now + tim : KTIME_MAX;	/* R5: "never" */
	else if (timer->clock == CLOCK_REALTIME)
		tim = tim - lx_real_time_ns() + now;

	spin_lock(&timer_lock);
	if (timer->queued)
		list_del_init(&timer->entry);
	timer->node.expires = tim;
	list_for_each_entry(pos, &hrtimer_list_head, entry) {
		if (pos->node.expires > tim)
			break;
	}
	list_add_tail(&timer->entry, &pos->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* hrtimer_active() reads it without the lock */
	WRITE_ONCE(timer->queued, 1);
/* SPDX-SnippetEnd */
	spin_unlock(&timer_lock);
	timer_kick();
}


int
hrtimer_try_to_cancel(struct hrtimer *timer)
{
	int result;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* another thread may cancel it at the same time */
	if (READ_ONCE(timer->entry.next) == NULL)
		return 0;
/* SPDX-SnippetEnd */
	spin_lock(&timer_lock);
	if (running_hrtimer == timer)
		result = -1;
	else if (timer->queued) {
		list_del_init(&timer->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
		/* hrtimer_active() reads it without the lock */
		WRITE_ONCE(timer->queued, 0);
/* SPDX-SnippetEnd */
		result = 1;
	} else
		result = 0;
	spin_unlock(&timer_lock);
	return result;
}


int
hrtimer_cancel(struct hrtimer *timer)
{
	for (;;) {
		int result = hrtimer_try_to_cancel(timer);
		if (result >= 0)
			return result;
		if (current == timer_thread)
			return 0;
		wait_event(timer_callback_done,
			READ_ONCE(running_hrtimer) != timer);
	}
}


int
lx_hrtimer_callback_running(const struct hrtimer *timer)
{
	return READ_ONCE(running_hrtimer) == timer;
}


u64
hrtimer_forward(struct hrtimer *timer, ktime_t now, ktime_t interval)
{
	u64 orun = 1;
	ktime_t delta = ktime_sub(now, timer->node.expires);

	if (delta < 0)
		return 0;
	if (interval < 1)
		interval = 1;
	if (unlikely(delta >= interval)) {
		s64 incr = interval;
		orun = ktime_divns(delta, incr);
		timer->node.expires = ktime_add_ns(timer->node.expires, incr * orun);
		if (timer->node.expires > now)
			return orun;
		orun++;
	}
	timer->node.expires = ktime_add(timer->node.expires, interval);
	return orun;
}

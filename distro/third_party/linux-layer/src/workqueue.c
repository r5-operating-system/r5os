/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	Tasklets and the work queues that every driver can use. The queues
	themselves are in r5_work.c. */

#include <lx/haiku.h>


struct workqueue_struct *system_wq;
struct workqueue_struct *system_highpri_wq;
struct workqueue_struct *system_long_wq;
struct workqueue_struct *system_unbound_wq;
struct workqueue_struct *system_freezable_wq;
struct workqueue_struct *system_power_efficient_wq;
struct workqueue_struct *system_freezable_power_efficient_wq;


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	On Linux this runs in an interrupt, and that is an RCU reader. The same goes
	for a tasklet and a timer. i915 counts on it. */
void
lx_irq_work_fn(struct work_struct *work)
{
	struct irq_work *irq_work = container_of(work, struct irq_work, work);

	rcu_read_lock();
	irq_work->func(irq_work);
	rcu_read_unlock();
}


static void
queue_irq_work(void *w)
{
	queue_work(system_highpri_wq, &((struct irq_work *)w)->work);
}


bool
irq_work_queue(struct irq_work *w)
{
	if (lx_after_interrupt(queue_irq_work, w))
		return !work_pending(&w->work);
	return queue_work(system_highpri_wq, &w->work);
}
/* SPDX-SnippetEnd */


/* #pragma mark - tasklets */

static struct workqueue_struct *sTaskletQueue;


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	A tasklet can also be run by its driver, in another thread. air/OS queued it
	again until that was over, and so kept a processor busy. */
static void
tasklet_work(struct work_struct *work)
{
	struct tasklet_struct *t = container_of(work, struct tasklet_struct,
		lx_work);

	while (test_bit(TASKLET_STATE_SCHED, &t->state)) {
		if (!tasklet_trylock(t)) {
			tasklet_unlock_wait(t);
			continue;
		}
		/* a disabled one is queued again by tasklet_enable() */
		if (atomic_read(&t->count) == 0
			&& test_and_clear_bit(TASKLET_STATE_SCHED, &t->state)) {
			rcu_read_lock();
			if (t->use_callback)
				t->callback(t);
			else
				t->func(t->data);
			rcu_read_unlock();
		}
		tasklet_unlock(t);
		return;
	}
}
/* SPDX-SnippetEnd */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static void
clear_tasklet(struct tasklet_struct *t)
{
	memset(t, 0, sizeof(*t));
	INIT_WORK(&t->lx_work, tasklet_work);
}


void
tasklet_setup(struct tasklet_struct *t,
	void (*callback)(struct tasklet_struct *))
{
	clear_tasklet(t);
	t->use_callback = true;
	t->callback = callback;
}


void
tasklet_init(struct tasklet_struct *t, void (*func)(unsigned long),
	unsigned long data)
{
	clear_tasklet(t);
	t->func = func;
	t->data = data;
}
/* SPDX-SnippetEnd */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static void
schedule_tasklet(void *_t)
{
	struct tasklet_struct *t = _t;

	/*	Also when it was asked for already. It may have been found disabled, and
		i915 counts it back by itself and then asks again; tasklet_enable() does
		not see that. One time too many does nothing. */
	set_bit(TASKLET_STATE_SCHED, &t->state);
	queue_work(sTaskletQueue, &t->lx_work);
}


void
tasklet_schedule(struct tasklet_struct *t)
{
	if (!lx_after_interrupt(schedule_tasklet, t))
		schedule_tasklet(t);
}
/* SPDX-SnippetEnd */


void
tasklet_enable(struct tasklet_struct *t)
{
	smp_mb__before_atomic();
	if (atomic_dec_and_test(&t->count)
		&& test_bit(TASKLET_STATE_SCHED, &t->state))
		queue_work(sTaskletQueue, &t->lx_work);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Who runs it may need this processor to get on, so this does not only spin. */
void
tasklet_unlock_wait(struct tasklet_struct *t)
{
	int spins = 0;

	while (test_bit(TASKLET_STATE_RUN, &t->state)) {
		if (++spins < 100)
			cpu_relax();
		else
			lx_haiku_snooze(20);
	}
}


void
tasklet_unlock_spin_wait(struct tasklet_struct *t)
{
	tasklet_unlock_wait(t);
}
/* SPDX-SnippetEnd */


void
tasklet_kill(struct tasklet_struct *t)
{
	/* let a scheduled run finish (unless disabled: then it is dropped) */
	while (test_bit(TASKLET_STATE_SCHED, &t->state)
		&& atomic_read(&t->count) == 0) {
		/* R5: not queued yet, or its driver runs it */
		if (!flush_work(&t->lx_work))
			lx_haiku_snooze(20);
	}
	set_bit(TASKLET_STATE_SCHED, &t->state);
	cancel_work_sync(&t->lx_work);
	tasklet_unlock_wait(t);
	clear_bit(TASKLET_STATE_SCHED, &t->state);
}


int lx_workqueue_init(void);
void lx_workqueue_exit(void);

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
int lx_sched_init(void);
int lx_timer_init(void);
void lx_timer_exit(void);
int lx_rcu_init(void);
void lx_rcu_exit(void);

/*	The threads of the timers and of RCU start here as well: later there is
	nobody to tell that they could not. When it fails, nothing is left. */
int
lx_workqueue_init(void)
{
	int error = lx_sched_init();

	if (error != 0)
		return error;
	error = lx_timer_init();
	if (error != 0)
		return error;
	error = lx_rcu_init();
	if (error != 0) {
		lx_timer_exit();
		return error;
	}

	sTaskletQueue = alloc_workqueue("linux tasklets", WQ_HIGHPRI, 2);
	system_wq = alloc_workqueue("linux events", 0, 4);
	system_highpri_wq = alloc_workqueue("linux events high", WQ_HIGHPRI, 2);
	system_long_wq = alloc_workqueue("linux events long", 0, 2);
	system_unbound_wq = alloc_workqueue("linux events unbound", WQ_UNBOUND, 4);
	system_freezable_wq = system_wq;
	system_power_efficient_wq = system_wq;
	system_freezable_power_efficient_wq = system_wq;
	if (system_wq != NULL && system_highpri_wq != NULL
		&& system_long_wq != NULL && system_unbound_wq != NULL
		&& sTaskletQueue != NULL) {
		return 0;
	}
	lx_rcu_exit();
	lx_workqueue_exit();
	lx_timer_exit();
	return -ENOMEM;
}
/* SPDX-SnippetEnd */


void
lx_workqueue_exit(void)
{
	destroy_workqueue(sTaskletQueue);
	destroy_workqueue(system_unbound_wq);
	destroy_workqueue(system_long_wq);
	destroy_workqueue(system_highpri_wq);
	destroy_workqueue(system_wq);
}

/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Workers with one thread. The rules for work are in r5_work.c.
 */


#include <lx/haiku.h>


/* #pragma mark - kthread workers */

/*	One thread with a row of its own, for drivers that choose its priority. The
	same rules, and simpler: what is in the row runs in that order. */


static int
kthread_worker_main(void* data)
{
	struct kthread_worker* worker = data;

	for (;;) {
		struct kthread_work* work;

		set_current_state(TASK_INTERRUPTIBLE);
		if (kthread_should_stop())
			break;
		spin_lock(&worker->lock);
		work = list_first_entry_or_null(&worker->work_list, struct kthread_work,
			node);
		if (work != NULL) {
			list_del_init(&work->node);
			worker->current_work = work;
			worker->lx_current_number = work->lx_number;
		}
		spin_unlock(&worker->lock);

		if (work == NULL) {
			current->lx_idle = 1;
			schedule();
			current->lx_idle = 0;
			continue;
		}
		__set_current_state(TASK_RUNNING);
		work->func(work);
		spin_lock(&worker->lock);
		worker->current_work = NULL;
		worker->lx_current_number = 0;
		spin_unlock(&worker->lock);
		wake_up_all(&worker->idle);
	}
	__set_current_state(TASK_RUNNING);
	return 0;
}


struct kthread_worker*
kthread_create_worker(unsigned int flags, const char format[], ...)
{
	struct kthread_worker* worker = kzalloc(sizeof(*worker), GFP_KERNEL);
	struct task_struct* task;
	char name[32];
	va_list args;

	if (worker == NULL)
		return ERR_PTR(-ENOMEM);
	va_start(args, format);
	vsnprintf(name, sizeof(name), format, args);
	va_end(args);
	spin_lock_init(&worker->lock);
	INIT_LIST_HEAD(&worker->work_list);
	INIT_LIST_HEAD(&worker->delayed_work_list);
	init_waitqueue_head(&worker->idle);
	worker->flags = flags;

	task = kthread_create(kthread_worker_main, worker, "%s", name);
	if (IS_ERR(task)) {
		kfree(worker);
		return ERR_CAST(task);
	}
	worker->task = task;
	wake_up_process(task);
	return worker;
}


bool
kthread_queue_work(struct kthread_worker* worker, struct kthread_work* work)
{
	bool queued;

	spin_lock(&worker->lock);
	queued = list_empty(&work->node) && work->canceling == 0;
	if (queued) {
		/* it is read without a lock */
		WRITE_ONCE(work->worker, worker);
		work->lx_number = ++worker->lx_number;
		list_add_tail(&work->node, &worker->work_list);
		wake_up_process(worker->task);
	}
	spin_unlock(&worker->lock);
	return queued;
}


/*	Whether something up to this number is in the row or runs. */
static bool
kthread_has_work(struct kthread_worker* worker, u64 up_to)
{
	struct kthread_work* first;
	bool found;

	spin_lock(&worker->lock);
	first = list_first_entry_or_null(&worker->work_list, struct kthread_work,
		node);
	found = (first != NULL && first->lx_number <= up_to)
		|| (worker->current_work != NULL
			&& worker->lx_current_number <= up_to);
	spin_unlock(&worker->lock);
	return found;
}


void
kthread_flush_worker(struct kthread_worker* worker)
{
	u64 number;

	spin_lock(&worker->lock);
	number = worker->lx_number;
	spin_unlock(&worker->lock);
	wait_event(worker->idle, !kthread_has_work(worker, number));
}


void
kthread_flush_work(struct kthread_work* work)
{
	struct kthread_worker* worker = READ_ONCE(work->worker);
	u64 number = 0;

	if (worker == NULL)
		return;
	spin_lock(&worker->lock);
	if (!list_empty(&work->node))
		number = work->lx_number;
	else if (worker->current_work == work)
		number = worker->lx_current_number;
	spin_unlock(&worker->lock);
	if (number != 0 && current != worker->task)
		wait_event(worker->idle, !kthread_has_work(worker, number));
}


bool
kthread_cancel_work_sync(struct kthread_work* work)
{
	struct kthread_worker* worker = READ_ONCE(work->worker);
	bool pending;

	if (worker == NULL)
		return false;
	spin_lock(&worker->lock);
	work->canceling++;
	pending = !list_empty(&work->node);
	list_del_init(&work->node);
	spin_unlock(&worker->lock);
	kthread_flush_work(work);
	spin_lock(&worker->lock);
	work->canceling--;
	spin_unlock(&worker->lock);
	return pending;
}


void
kthread_destroy_worker(struct kthread_worker* worker)
{
	kthread_flush_worker(worker);
	kthread_stop(worker->task);
	WARN_ON(!list_empty(&worker->work_list));
	kfree(worker);
}

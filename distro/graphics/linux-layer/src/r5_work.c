/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Work for later: work queues with up to four threads each, delayed work and
 * kthread workers. Three things that drivers count on instead of a lock:
 *  - a work item never runs twice at the same time;
 *  - to flush is to wait for what was queued before, not for what comes after;
 *  - after cancel_work_sync() the item is not queued and does not run, also
 *   when it queues itself again.
 * An item can be freed by its own function, so nothing here looks at it once
 * that has started. What waits for it waits for a number instead: each time
 * something is queued it gets the next one.
 */


#include <lx/haiku.h>


#define MAX_THREADS		4

struct worker {
	struct list_head link;			/* in sRunning */
	struct task_struct* task;
	struct workqueue_struct* queue;
	/* what it runs now */
	struct work_struct* work;
	work_func_t function;
	u64 number;
	/* this queue has the same item again and waits until it is done here */
	struct workqueue_struct* blocked;
};

struct workqueue_struct {
	char name[32];
	struct list_head items;
	struct wait_queue_head more;
	int thread_count;
	int draining;
	bool ordered;
	bool stopping;
	struct worker workers[MAX_THREADS];
};

/* somebody who waits until what has this number is done */
struct flusher {
	struct list_head link;
	u64 number;
	struct completion done;
};

/*	One lock for all queues and items: an item can move from one queue to
	another, and it is held for a few instructions only. The lock of the timers
	may be taken inside it, never the other way round. */
static DEFINE_SPINLOCK(sLock);
static LIST_HEAD(sRunning);
static LIST_HEAD(sFlushers);
static u64 sNumber;
static DECLARE_WAIT_QUEUE_HEAD(sDone);


static unsigned long*
bits_of(struct work_struct* work)
{
	return (unsigned long*)&work->data.counter;
}


/* All below that says "locked" is called with sLock held. */


static struct worker*
runner_of_locked(struct work_struct* work)
{
	struct worker* worker;

	list_for_each_entry(worker, &sRunning, link) {
		/* another item can have got the memory of one that freed itself */
		if (worker->work == work && worker->function == work->func)
			return worker;
	}
	return NULL;
}


static void
number_done_locked(u64 number)
{
	struct flusher* flusher;
	struct flusher* next;

	list_for_each_entry_safe(flusher, next, &sFlushers, link) {
		if (flusher->number == number) {
			list_del(&flusher->link);
			complete(&flusher->done);
		}
	}
}


/* gives up the lock while it waits */
static void
wait_for_number_locked(u64 number)
{
	struct flusher flusher = { .number = number };

	init_completion(&flusher.done);
	list_add(&flusher.link, &sFlushers);
	spin_unlock(&sLock);
	wait_for_completion(&flusher.done);
	/* with the lock, nobody is inside complete() any more */
	spin_lock(&sLock);
}


static struct worker*
this_worker(void)
{
	return current->lx_work;
}


/* #pragma mark - the threads */


/*	The first item that no thread runs at this moment. */
static struct work_struct*
next_item_locked(struct workqueue_struct* queue)
{
	struct work_struct* work;

	list_for_each_entry(work, &queue->items, entry) {
		struct worker* runner = runner_of_locked(work);

		if (runner == NULL)
			return work;
		runner->blocked = queue;
		if (queue->ordered)
			break;
	}
	return NULL;
}


static int
worker_main(void* data)
{
	struct worker* worker = data;
	struct workqueue_struct* queue = worker->queue;

	current->lx_work = worker;
	current->flags |= PF_WQ_WORKER;

	spin_lock(&sLock);
	for (;;) {
		struct work_struct* work = next_item_locked(queue);

		if (work == NULL) {
			DEFINE_WAIT(wait);

			if (queue->stopping)
				break;
			prepare_to_wait(&queue->more, &wait, TASK_UNINTERRUPTIBLE);
			spin_unlock(&sLock);
			current->lx_idle = 1;
			schedule();
			current->lx_idle = 0;
			finish_wait(&queue->more, &wait);
			spin_lock(&sLock);
			continue;
		}

		list_del_init(&work->entry);
		worker->work = work;
		worker->function = work->func;
		worker->number = work->lx_number;
		worker->blocked = NULL;
		list_add(&worker->link, &sRunning);
		/* from here on it can be queued again */
		clear_bit(WORK_STRUCT_PENDING_BIT, bits_of(work));
		spin_unlock(&sLock);

		worker->function(work);

		spin_lock(&sLock);
		list_del(&worker->link);
		worker->work = NULL;
		number_done_locked(worker->number);
		if (worker->blocked != NULL)
			wake_up_all(&worker->blocked->more);
		wake_up_all(&sDone);
	}
	spin_unlock(&sLock);
	return 0;
}


struct workqueue_struct*
alloc_workqueue(const char* format, unsigned int flags, int max_active, ...)
{
	struct workqueue_struct* queue = kzalloc(sizeof(*queue), GFP_KERNEL);
	int count = max_active <= 0 ? MAX_THREADS : min(max_active, MAX_THREADS);
	va_list args;

	if (queue == NULL)
		return NULL;
	va_start(args, max_active);
	vsnprintf(queue->name, sizeof(queue->name), format, args);
	va_end(args);
	INIT_LIST_HEAD(&queue->items);
	init_waitqueue_head(&queue->more);
	queue->ordered = (flags & __WQ_ORDERED) != 0;
	if (queue->ordered)
		count = 1;

	while (queue->thread_count < count) {
		struct worker* worker = &queue->workers[queue->thread_count];

		worker->queue = queue;
		worker->task = kthread_create(worker_main, worker, "%s", queue->name);
		if (IS_ERR(worker->task))
			break;
		if ((flags & WQ_HIGHPRI) != 0)
			sched_set_fifo_low(worker->task);
		wake_up_process(worker->task);
		queue->thread_count++;
	}
	if (queue->thread_count == 0) {
		kfree(queue);
		return NULL;
	}
	return queue;
}


static bool
has_items(struct workqueue_struct* queue, u64 up_to)
{
	struct work_struct* work;
	struct worker* worker;
	bool found = false;

	spin_lock(&sLock);
	/* they are in the order of their numbers */
	work = list_first_entry_or_null(&queue->items, struct work_struct, entry);
	if (work != NULL && work->lx_number <= up_to)
		found = true;
	list_for_each_entry(worker, &sRunning, link) {
		if (worker->queue == queue && worker->number <= up_to)
			found = true;
	}
	spin_unlock(&sLock);
	return found;
}


void
flush_workqueue(struct workqueue_struct* queue)
{
	struct worker* self = this_worker();
	u64 number;

	/* an item that waits for its own queue would wait for itself */
	if (queue == NULL || (self != NULL && self->queue == queue))
		return;
	spin_lock(&sLock);
	number = sNumber;
	spin_unlock(&sLock);
	wait_event(sDone, !has_items(queue, number));
}


/*	Until the queue is empty. Only its own items may queue more meanwhile. */
void
drain_workqueue(struct workqueue_struct* queue)
{
	spin_lock(&sLock);
	queue->draining++;
	spin_unlock(&sLock);
	wait_event(sDone, !has_items(queue, U64_MAX));
	spin_lock(&sLock);
	queue->draining--;
	spin_unlock(&sLock);
}


void
destroy_workqueue(struct workqueue_struct* queue)
{
	struct worker* worker;
	int i;

	if (queue == NULL)
		return;
	/* stays that way: nothing comes in after this */
	spin_lock(&sLock);
	queue->draining++;
	spin_unlock(&sLock);
	drain_workqueue(queue);

	spin_lock(&sLock);
	queue->stopping = true;
	list_for_each_entry(worker, &sRunning, link) {
		if (worker->blocked == queue)
			worker->blocked = NULL;
	}
	spin_unlock(&sLock);
	wake_up_all(&queue->more);
	for (i = 0; i < queue->thread_count; i++)
		kthread_stop(queue->workers[i].task);
	kfree(queue);
}


/* #pragma mark - items */


/*	The item is marked as pending already. */
static bool
insert_locked(struct workqueue_struct* queue, struct work_struct* work)
{
	struct worker* self = this_worker();

	if (queue->draining != 0 && (self == NULL || self->queue != queue)) {
		WARN_ONCE(1, "work for the queue %s, which is being emptied\n",
			queue->name);
		clear_bit(WORK_STRUCT_PENDING_BIT, bits_of(work));
		return false;
	}
	work->wq = queue;
	work->lx_number = ++sNumber;
	list_add_tail(&work->entry, &queue->items);
	wake_up(&queue->more);
	return true;
}


static bool
mark_pending_locked(struct work_struct* work)
{
	return work->lx_disabled == 0
		&& !test_and_set_bit(WORK_STRUCT_PENDING_BIT, bits_of(work));
}


bool
queue_work_on(int cpu, struct workqueue_struct* queue, struct work_struct* work)
{
	bool queued;

	spin_lock(&sLock);
	queued = mark_pending_locked(work)
		&& insert_locked(queue != NULL ? queue : system_wq, work);
	spin_unlock(&sLock);
	return queued;
}


void
lx_delayed_work_timer_fn(struct timer_list* timer)
{
	struct delayed_work* delayed = from_timer(delayed, timer, timer);

	spin_lock(&sLock);
	insert_locked(delayed->wq, &delayed->work);
	spin_unlock(&sLock);
}


static bool
queue_delayed_locked(struct workqueue_struct* queue,
	struct delayed_work* delayed, unsigned long delay)
{
	if (!mark_pending_locked(&delayed->work))
		return false;
	delayed->wq = queue != NULL ? queue : system_wq;
	if (delay == 0)
		return insert_locked(delayed->wq, &delayed->work);
	mod_timer(&delayed->timer, jiffies + delay);
	return true;
}


bool
queue_delayed_work_on(int cpu, struct workqueue_struct* queue,
	struct delayed_work* delayed, unsigned long delay)
{
	bool queued;

	spin_lock(&sLock);
	queued = queue_delayed_locked(queue, delayed, delay);
	spin_unlock(&sLock);
	return queued;
}


static bool
is_queued_locked(struct work_struct* work)
{
	return !list_empty(&work->entry);
}


/*	Takes an item off its timer. False when it was not there any more: it can be
	in a queue then, or have run. A caller that gets true has the item, still
	marked as pending. */
static bool
take_from_timer_locked(struct delayed_work* delayed)
{
	bool stopped;

	if (timer_delete(&delayed->timer))
		return true;
	/*	The timer goes off at this moment, and waits for our lock. The item can
		run then and start the timer again; if that is what was stopped here, the
		item is ours. */
	spin_unlock(&sLock);
	stopped = timer_delete_sync(&delayed->timer);
	spin_lock(&sLock);
	return stopped;
}


/*	Takes an item off its queue or its timer. Whether it was on one. */
static bool
take_back_locked(struct work_struct* work, struct delayed_work* delayed)
{
	while (test_bit(WORK_STRUCT_PENDING_BIT, bits_of(work))) {
		if (is_queued_locked(work)) {
			list_del_init(&work->entry);
			number_done_locked(work->lx_number);
			wake_up_all(&sDone);
		} else if (delayed == NULL) {
			/* it waits for RCU, and nobody takes it from there */
			return false;
		} else if (!take_from_timer_locked(delayed))
			continue;
		clear_bit(WORK_STRUCT_PENDING_BIT, bits_of(work));
		return true;
	}
	return false;
}


/*	Who waits in flush_work() for an item that gets another time here does not
	wait for that: it can be far away, and Linux only promises the end of what
	was queued when the wait began. An item that is in the queue and has to run
	at once stays there, so then the waiter gets that. It also stays in a queue
	that is being emptied: that takes nothing new, and the item would be lost. */
bool
mod_delayed_work_on(int cpu, struct workqueue_struct* queue,
	struct delayed_work* delayed, unsigned long delay)
{
	struct work_struct* work = &delayed->work;
	bool pending;

	if (queue == NULL)
		queue = system_wq;
	spin_lock(&sLock);
	if (is_queued_locked(work) && ((delay == 0 && work->wq == queue)
			|| work->wq->draining != 0)) {
		pending = true;
	} else {
		pending = take_back_locked(work, delayed);
		queue_delayed_locked(queue, delayed, delay);
	}
	spin_unlock(&sLock);
	return pending;
}


/*	While this waits the item cannot be queued, so one that queues itself again
	ends here, too. With "disable" that stays so until enable_work(). */
static bool
cancel(struct work_struct* work, struct delayed_work* delayed, bool wait,
	bool disable)
{
	struct worker* self = this_worker();
	struct worker* runner;
	bool pending;

	spin_lock(&sLock);
	work->lx_disabled++;
	pending = take_back_locked(work, delayed);
	/* an item that cancels itself does not wait for itself */
	while (wait && (runner = runner_of_locked(work)) != NULL && runner != self)
		wait_for_number_locked(runner->number);
	if (!disable)
		work->lx_disabled--;
	spin_unlock(&sLock);
	return pending;
}


bool
cancel_work(struct work_struct* work)
{
	return cancel(work, NULL, false, false);
}


bool
cancel_work_sync(struct work_struct* work)
{
	return cancel(work, NULL, true, false);
}


bool
cancel_delayed_work(struct delayed_work* delayed)
{
	return cancel(&delayed->work, delayed, false, false);
}


bool
cancel_delayed_work_sync(struct delayed_work* delayed)
{
	return cancel(&delayed->work, delayed, true, false);
}


bool
disable_work(struct work_struct* work)
{
	return cancel(work, NULL, false, true);
}


bool
disable_work_sync(struct work_struct* work)
{
	return cancel(work, NULL, true, true);
}


bool
disable_delayed_work(struct delayed_work* delayed)
{
	return cancel(&delayed->work, delayed, false, true);
}


bool
disable_delayed_work_sync(struct delayed_work* delayed)
{
	return cancel(&delayed->work, delayed, true, true);
}


/*	Whether it can be queued again. */
bool
enable_work(struct work_struct* work)
{
	bool enabled;

	spin_lock(&sLock);
	if (!WARN_ON(work->lx_disabled == 0))
		work->lx_disabled--;
	enabled = work->lx_disabled == 0;
	spin_unlock(&sLock);
	return enabled;
}


static bool
flush_locked(struct work_struct* work)
{
	struct worker* self = this_worker();
	struct worker* runner = runner_of_locked(work);

	if (runner != NULL && runner == self)
		return false;
	if (!list_empty(&work->entry))
		wait_for_number_locked(work->lx_number);
	else if (runner != NULL)
		wait_for_number_locked(runner->number);
	else
		return false;
	return true;
}


bool
flush_work(struct work_struct* work)
{
	bool waited;

	spin_lock(&sLock);
	waited = flush_locked(work);
	spin_unlock(&sLock);
	return waited;
}


/*	An item that is in its queue already stays there: somebody else may wait for
	it, and the queue may take nothing new. */
bool
flush_delayed_work(struct delayed_work* delayed)
{
	struct work_struct* work = &delayed->work;
	bool waited;

	spin_lock(&sLock);
	while (test_bit(WORK_STRUCT_PENDING_BIT, bits_of(work))
			&& !is_queued_locked(work)) {
		if (take_from_timer_locked(delayed)) {
			insert_locked(delayed->wq, work);
			break;
		}
	}
	waited = flush_locked(work);
	spin_unlock(&sLock);
	return waited;
}


bool
work_busy(struct work_struct* work)
{
	bool busy;

	spin_lock(&sLock);
	busy = test_bit(WORK_STRUCT_PENDING_BIT, bits_of(work))
		|| runner_of_locked(work) != NULL;
	spin_unlock(&sLock);
	return busy;
}


struct work_struct*
current_work(void)
{
	struct worker* self = this_worker();

	return self != NULL ? self->work : NULL;
}


static void
rcu_work_ready(struct rcu_head* head)
{
	struct rcu_work* rcu_work = container_of(head, struct rcu_work, rcu);

	spin_lock(&sLock);
	insert_locked(rcu_work->wq, &rcu_work->work);
	spin_unlock(&sLock);
}


bool
queue_rcu_work(struct workqueue_struct* queue, struct rcu_work* rcu_work)
{
	bool queued;

	spin_lock(&sLock);
	queued = mark_pending_locked(&rcu_work->work);
	if (queued)
		rcu_work->wq = queue != NULL ? queue : system_wq;
	spin_unlock(&sLock);
	if (queued)
		call_rcu(&rcu_work->rcu, rcu_work_ready);
	return queued;
}


bool
flush_rcu_work(struct rcu_work* rcu_work)
{
	if (test_bit(WORK_STRUCT_PENDING_BIT, bits_of(&rcu_work->work)))
		rcu_barrier();
	return flush_work(&rcu_work->work);
}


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

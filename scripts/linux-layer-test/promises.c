/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a driver counts on without a word about it: that something has really
 * stopped, that a wait ends in time, that nothing runs twice at once.
 */


#include <linux/scatterlist.h>

#include "test.h"


/* Runs entry() on a thread of its own. When it does not end, nothing after it
 * can be trusted, so the test stops there. */
static void
must_end(const char* what, int (*entry)(void*), void* data)
{
	struct completion* done = data;
	struct task_struct* task = kthread_run(entry, data, "must end");

	BUG_ON(IS_ERR(task));
	if (wait_for_completion_timeout(done, 5 * HZ) == 0)
		lx_panic("does not end: %s", what);
	kthread_stop(task);
}


/* #pragma mark - work */


struct again {
	/* first, for must_end() */
	struct completion done;
	struct work_struct work;
	struct delayed_work delayed;
	struct kthread_work kwork;
	struct kthread_worker* worker;
	struct workqueue_struct* queue;
	atomic_t runs;
	atomic_t inside;
	int most;
	int sleep;
	bool stop;
};


static void
enter(struct again* again)
{
	int inside = atomic_inc_return(&again->inside);

	if (inside > READ_ONCE(again->most))
		WRITE_ONCE(again->most, inside);
	atomic_inc(&again->runs);
	if (again->sleep != 0)
		msleep(again->sleep);
	atomic_dec(&again->inside);
}


static void
run_again(struct work_struct* work)
{
	struct again* again = container_of(work, struct again, work);

	enter(again);
	if (!READ_ONCE(again->stop))
		queue_work(again->queue, work);
}


static void
run_later_again(struct work_struct* work)
{
	struct again* again = container_of(to_delayed_work(work), struct again,
		delayed);

	enter(again);
	if (!READ_ONCE(again->stop))
		queue_delayed_work(again->queue, &again->delayed, 1);
}


static void
run_kwork_again(struct kthread_work* work)
{
	struct again* again = container_of(work, struct again, kwork);

	enter(again);
	if (!READ_ONCE(again->stop))
		kthread_queue_work(again->worker, work);
}


static int
flush_all(void* _again)
{
	struct again* again = _again;
	int i;

	for (i = 0; i < 20; i++) {
		flush_work(&again->work);
		flush_delayed_work(&again->delayed);
		flush_workqueue(again->queue);
		kthread_flush_work(&again->kwork);
		kthread_flush_worker(again->worker);
	}
	complete(&again->done);
	return 0;
}


static int
cancel_all(void* _again)
{
	struct again* again = _again;

	cancel_work_sync(&again->work);
	cancel_delayed_work_sync(&again->delayed);
	kthread_cancel_work_sync(&again->kwork);
	complete(&again->done);
	return 0;
}


static void
test_work_that_comes_back(void)
{
	struct again* again = kzalloc(sizeof(*again), GFP_KERNEL);
	int runs;
	int round;

	again->queue = alloc_workqueue("again", 0, 4);
	again->worker = kthread_run_worker(0, "again");
	INIT_WORK(&again->work, run_again);
	INIT_DELAYED_WORK(&again->delayed, run_later_again);
	kthread_init_work(&again->kwork, run_kwork_again);

	for (round = 0; round < 20; round++) {
		init_completion(&again->done);
		queue_work(again->queue, &again->work);
		queue_delayed_work(again->queue, &again->delayed, 0);
		kthread_queue_work(again->worker, &again->kwork);
		msleep(2);
		if (round == 0) {
			must_end("flush", flush_all, again);
			init_completion(&again->done);
		}
		must_end("cancel", cancel_all, again);
		runs = atomic_read(&again->runs);
		CHECK(runs > 0 && atomic_read(&again->inside) == 0);
		CHECK(!work_busy(&again->work) && !work_busy(&again->delayed.work));
		msleep(4);
		CHECK(atomic_read(&again->runs) == runs);
	}

	/* an item that is not queued has nothing to do with its last queue */
	kthread_destroy_worker(again->worker);
	destroy_workqueue(again->queue);
	CHECK(!cancel_work_sync(&again->work) && !flush_work(&again->work));
	/* nor has one that nobody set up */
	memset(&again->work, 0, sizeof(again->work));
	CHECK(!flush_work(&again->work) && !cancel_work_sync(&again->work));
	kfree(again);
}


static void
run_once(struct work_struct* work)
{
	enter(container_of(work, struct again, work));
}


static void
test_work_once_at_a_time(void)
{
	struct again* again = kzalloc(sizeof(*again), GFP_KERNEL);

	INIT_WORK(&again->work, run_once);
	again->sleep = 10;
	CHECK(schedule_work(&again->work));
	while (atomic_read(&again->inside) == 0)
		msleep(1);
	/* not pending any more, so it is taken; and also by another queue */
	CHECK(queue_work(system_unbound_wq, &again->work));
	flush_work(&again->work);
	CHECK(atomic_read(&again->runs) == 2 && again->most == 1);

	/* disabled as often as it is enabled */
	disable_work_sync(&again->work);
	disable_work_sync(&again->work);
	CHECK(!schedule_work(&again->work) && !enable_work(&again->work));
	CHECK(!schedule_work(&again->work) && enable_work(&again->work));
	CHECK(schedule_work(&again->work) && flush_work(&again->work));
	CHECK(atomic_read(&again->runs) == 3);
	kfree(again);
}


/* an item behind another one that takes long, and those who wait for it */
static struct {
	struct workqueue_struct* queue;
	struct work_struct first;
	struct delayed_work item;
	struct completion gate;
	struct completion inside;
	struct completion waited;
	struct completion drains;
	struct completion drained;
	struct completion flushed;
	int runs;
	int seen;
} sRow;


static void
run_first(struct work_struct* work)
{
	complete(&sRow.inside);
	wait_for_completion(&sRow.gate);
}


static void
run_item(struct work_struct* work)
{
	WRITE_ONCE(sRow.runs, sRow.runs + 1);
}


static int
wait_for_item(void* data)
{
	flush_work(&sRow.item.work);
	sRow.seen = READ_ONCE(sRow.runs);
	complete(&sRow.waited);
	return 0;
}


static int
drain_row(void* data)
{
	complete(&sRow.drains);
	drain_workqueue(sRow.queue);
	complete(&sRow.drained);
	return 0;
}


static int
flush_item(void* data)
{
	flush_delayed_work(&sRow.item);
	complete(&sRow.flushed);
	return 0;
}


/*	What is in its queue stays there when somebody wants it sooner: who waits for
	it gets it, and a queue that is being emptied does not lose it. */
static struct wait_queue_head sGuarded;
static int sGuardedValue;
static int sGuardedLooks;


/*	Only with the lock of the queue may this be read. */
static bool
guarded_is(int value)
{
	if (spin_trylock(&sGuarded.lock)) {
		spin_unlock(&sGuarded.lock);
		CHECK(!"the queue is locked");
	}
	sGuardedLooks++;
	return sGuardedValue >= value;
}


/* wakes the waiter, and not through the queue: it is still in there then */
static int
wake_guarded(void* waiter)
{
	msleep(20);
	spin_lock(&sGuarded.lock);
	sGuardedValue = 30;
	spin_unlock(&sGuarded.lock);
	wake_up_process(waiter);
	return 0;
}


static int
wait_guarded(void* data)
{
	int result;

	spin_lock(&sGuarded.lock);
	result = wait_event_interruptible_locked(sGuarded, guarded_is(2));
	/* the lock is still this thread's */
	sGuardedValue += result == 0 ? 10 : 100;
	spin_unlock(&sGuarded.lock);
	return result;
}


/*	Somebody who wants the lock while the waiter goes to sleep wakes it only once,
	so the waiter has to be in the queue before it gives the lock away. */
enum { WAKES = 3000 };
static atomic_t sGuardedRound;


static int
wait_many_times(void* done)
{
	int round;

	spin_lock(&sGuarded.lock);
	for (round = 1; round <= WAKES; round++) {
		CHECK(wait_event_interruptible_locked(sGuarded, guarded_is(round)) == 0);
		atomic_set(&sGuardedRound, round);
	}
	spin_unlock(&sGuarded.lock);
	complete(done);
	return 0;
}


static int
wake_many_times(void* unused)
{
	int round;

	for (round = 1; round <= WAKES && !kthread_should_stop(); round++) {
		spin_lock(&sGuarded.lock);
		sGuardedValue = round;
		wake_up_locked(&sGuarded);
		spin_unlock(&sGuarded.lock);
		/* it still has the lock then, until it sleeps for the next round */
		while (atomic_read(&sGuardedRound) != round && !kthread_should_stop())
			cond_resched();
	}
	return 0;
}


/*	The queue's own lock guards what is waited for. */
static void
test_guarded_queue(void)
{
	struct completion done;
	struct task_struct* task;
	int looks;

	init_waitqueue_head(&sGuarded);
	sGuardedValue = 0;
	sGuardedLooks = 0;
	task = kthread_run(wait_guarded, NULL, "guarded");
	for (looks = 1; looks <= 3; looks++) {
		int tries = 5000;
		bool waits = false;

		/* in vain, twice */
		while (!waits && tries-- > 0) {
			msleep(1);
			spin_lock(&sGuarded.lock);
			waits = sGuardedLooks == looks && !list_empty(&sGuarded.head);
			if (waits) {
				sGuardedValue = looks == 3 ? 2 : 1;
				wake_up_locked(&sGuarded);
			}
			spin_unlock(&sGuarded.lock);
		}
		CHECK(waits);
	}
	CHECK(kthread_stop(task) == 0 && sGuardedValue == 12);
	CHECK(list_empty(&sGuarded.head) && sGuardedLooks == 4);
	task = kthread_run(wake_guarded, current, "wakes");
	spin_lock(&sGuarded.lock);
	CHECK(wait_event_interruptible_locked(sGuarded, guarded_is(30)) == 0);
	CHECK(list_empty(&sGuarded.head));
	spin_unlock(&sGuarded.lock);
	kthread_stop(task);
#ifndef TEST_IN_KERNEL
	host_kill(true);
	spin_lock(&sGuarded.lock);
	CHECK(wait_event_interruptible_locked(sGuarded, guarded_is(40))
		== -ERESTARTSYS);
	CHECK(wait_event_interruptible_locked(sGuarded, guarded_is(2)) == 0);
	spin_unlock(&sGuarded.lock);
	host_kill(false);
	CHECK(list_empty(&sGuarded.head));
#endif
	sGuardedValue = 0;
	atomic_set(&sGuardedRound, 0);
	init_completion(&done);
	task = kthread_run(wake_many_times, NULL, "wakes");
	must_end("a wait with the lock", wait_many_times, &done);
	kthread_stop(task);
}


static void
test_work_wanted_sooner(void)
{
	enum { FLUSH, NOW, LATER, KINDS };
	struct task_struct* tasks[3];
	int round;

	sRow.queue = alloc_ordered_workqueue("row", 0);
	INIT_WORK(&sRow.first, run_first);
	INIT_DELAYED_WORK(&sRow.item, run_item);
	for (round = 0; round < 2 * KINDS; round++) {
		const int kind = round % KINDS;
		const bool drain = round >= KINDS;

		if (kind == LATER && !drain)
			continue;
		init_completion(&sRow.gate);
		init_completion(&sRow.inside);
		init_completion(&sRow.waited);
		init_completion(&sRow.drains);
		init_completion(&sRow.drained);
		init_completion(&sRow.flushed);
		sRow.runs = 0;
		sRow.seen = -1;
		queue_work(sRow.queue, &sRow.first);
		wait_for_completion(&sRow.inside);
		CHECK(queue_delayed_work(sRow.queue, &sRow.item, 0));
		tasks[0] = kthread_run(wait_for_item, NULL, "waits");
		tasks[1] = drain ? kthread_run(drain_row, NULL, "drains") : NULL;
		/* on a busy PC it can begin late, and then the item leaves its queue */
		if (drain)
			wait_for_completion(&sRow.drains);
		msleep(10);
		tasks[2] = NULL;
		if (kind == FLUSH)
			tasks[2] = kthread_run(flush_item, NULL, "flushes");
		else {
			CHECK(mod_delayed_work(sRow.queue, &sRow.item,
				kind == NOW ? 0 : 60 * HZ));
		}
		msleep(10);
		CHECK(!try_wait_for_completion(&sRow.waited));
		complete(&sRow.gate);
		wait_for_completion(&sRow.waited);
		if (tasks[1] != NULL)
			wait_for_completion(&sRow.drained);
		if (tasks[2] != NULL)
			wait_for_completion(&sRow.flushed);
		CHECK(sRow.runs == 1 && sRow.seen == 1);
		CHECK(!cancel_delayed_work_sync(&sRow.item));
		kthread_stop(tasks[0]);
		if (tasks[1] != NULL)
			kthread_stop(tasks[1]);
		if (tasks[2] != NULL)
			kthread_stop(tasks[2]);
	}
	/* on its timer it goes at once */
	sRow.runs = 0;
	queue_delayed_work(sRow.queue, &sRow.item, 60 * HZ);
	CHECK(flush_delayed_work(&sRow.item) && sRow.runs == 1);
	CHECK(!flush_delayed_work(&sRow.item));
	destroy_workqueue(sRow.queue);
}


static void
free_itself(struct work_struct* work)
{
	struct again* again = container_of(work, struct again, work);

	/* it may do this, and must not wait for itself */
	CHECK(current_work() == work && !cancel_work_sync(work));
	kfree(again);
}


static struct again* sCrowd[4];


static int
work_crowd(void* _index)
{
	struct workqueue_struct* const kQueues[] = { system_wq, system_unbound_wq,
		system_highpri_wq };
	unsigned long random = (long)_index * 7919 + 1;
	int i;

	for (i = 0; i < 3000; i++) {
		struct again* again;

		random = random * 6364136223846793005ul + 1442695040888963407ul;
		again = sCrowd[(random >> 33) % ARRAY_SIZE(sCrowd)];
		switch ((random >> 40) % 8) {
			case 0:
				flush_work(&again->work);
				break;
			case 1:
				cancel_work_sync(&again->work);
				break;
			case 2:
				disable_work_sync(&again->work);
				/* others may do this too, but it cannot run now */
				CHECK(atomic_read(&again->inside) == 0);
				enable_work(&again->work);
				break;
			default:
				queue_work(kQueues[(random >> 50) % ARRAY_SIZE(kQueues)],
					&again->work);
				break;
		}
	}
	return 0;
}


static void
test_work(void)
{
	struct workqueue_struct* queue;
	int i;

	test_work_that_comes_back();
	test_work_once_at_a_time();
	test_work_wanted_sooner();
	test_guarded_queue();

	queue = alloc_workqueue("free", 0, 4);
	for (i = 0; i < 500; i++) {
		struct again* again = kzalloc(sizeof(*again), GFP_KERNEL);

		INIT_WORK(&again->work, free_itself);
		queue_work(queue, &again->work);
	}
	destroy_workqueue(queue);

	for (i = 0; i < ARRAY_SIZE(sCrowd); i++) {
		sCrowd[i] = kzalloc(sizeof(*sCrowd[i]), GFP_KERNEL);
		INIT_WORK(&sCrowd[i]->work, run_once);
	}
	run_threads(8, work_crowd);
	for (i = 0; i < ARRAY_SIZE(sCrowd); i++) {
		flush_work(&sCrowd[i]->work);
		CHECK(!work_busy(&sCrowd[i]->work) && sCrowd[i]->most == 1);
		kfree(sCrowd[i]);
	}
}


/* #pragma mark - time */


static DECLARE_WAIT_QUEUE_HEAD(sQueue);
static bool sStop;
static atomic_t sFired;


static int
waker(void* unused)
{
	while (!READ_ONCE(sStop)) {
		atomic_inc(&sFired);
		wake_up_all(&sQueue);
		usleep_range(50, 100);
	}
	return 0;
}


static int
wake_task(void* task)
{
	msleep(20);
	wake_up_process(task);
	return 0;
}


/* sleeps with this timeout, is woken after a moment; what was left */
static long
woken_early(long timeout)
{
	struct task_struct* task = kthread_run(wake_task, current, "wakes");
	long left;

	set_current_state(TASK_UNINTERRUPTIBLE);
	left = schedule_timeout(timeout);
	kthread_stop(task);
	return left;
}


struct restarting {
	struct timer_list timer;
	bool slow;
};


static void
timer_restarts(struct timer_list* timer)
{
	struct restarting* restarting = from_timer(restarting, timer, timer);

	atomic_inc(&sFired);
	if (restarting->slow)
		msleep(5);
	mod_timer(timer, jiffies + 1);
}


static enum hrtimer_restart
hrtimer_fired(struct hrtimer* timer)
{
	atomic_inc(&sFired);
	return HRTIMER_NORESTART;
}


static void
fired(struct work_struct* work)
{
	atomic_inc(&sFired);
}


static void
test_time(void)
{
	/* more microseconds than 32 bits hold */
	static const long kLong = 4294968;
	struct task_struct* task;
	struct restarting restarting;
	struct delayed_work delayed;
	struct hrtimer precise;
	ktime_t start;
	long left;
	int count;

	/* somebody wakes it all the time, and still the time runs out */
	atomic_set(&sFired, 0);
	sStop = false;
	task = kthread_run(waker, NULL, "waker");
	while (atomic_read(&sFired) == 0)
		msleep(1);
	start = ktime_get();
	CHECK(wait_event_timeout(sQueue, false, 50) == 0);
	CHECK(ktime_ms_delta(ktime_get(), start) >= 45
		&& ktime_ms_delta(ktime_get(), start) < 2000);
	WRITE_ONCE(sStop, true);
	kthread_stop(task);

	/* woken before it slept: that belongs to this wait, not to the next one */
	set_current_state(TASK_UNINTERRUPTIBLE);
	wake_up_process(current);
	start = ktime_get();
	set_current_state(TASK_UNINTERRUPTIBLE);
	CHECK(schedule_timeout(30) == 0);
	CHECK(ktime_ms_delta(ktime_get(), start) >= 25);

	left = woken_early(kLong);
	CHECK(left < kLong && left > kLong - 5000);
	left = woken_early(MAX_SCHEDULE_TIMEOUT - 1);
	CHECK(left < MAX_SCHEDULE_TIMEOUT - 1
		&& left > MAX_SCHEDULE_TIMEOUT - 5000);

	/* a signal ends this one, and only this one */
	start = ktime_get();
	CHECK(msleep_interruptible(20) == 0);
	CHECK(ktime_ms_delta(ktime_get(), start) >= 19);
#ifndef TEST_IN_KERNEL
	host_kill(true);
	CHECK(msleep_interruptible(5000) > 4000);
	host_kill(false);
#endif

	/* "as late as possible" is not now */
	atomic_set(&sFired, 0);
	INIT_DELAYED_WORK(&delayed, fired);
	mod_delayed_work(system_wq, &delayed, MAX_SCHEDULE_TIMEOUT);
	hrtimer_setup(&precise, hrtimer_fired, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hrtimer_start(&precise, KTIME_MAX, HRTIMER_MODE_REL);
	msleep(30);
	CHECK(atomic_read(&sFired) == 0 && delayed_work_pending(&delayed));
	CHECK(hrtimer_cancel(&precise) == 1);
	/* and what comes earlier goes first */
	mod_delayed_work(system_wq, &delayed, 1);
	msleep(30);
	CHECK(atomic_read(&sFired) == 1);

	/* a timer whose function starts it again */
	restarting.slow = true;
	timer_setup(&restarting.timer, timer_restarts, 0);
	for (count = 0; count < 5; count++) {
		int before = atomic_read(&sFired);

		mod_timer(&restarting.timer, jiffies);
		while (atomic_read(&sFired) == before)
			usleep_range(50, 100);
		timer_delete_sync(&restarting.timer);
		before = atomic_read(&sFired);
		msleep(5);
		CHECK(atomic_read(&sFired) == before);
	}
	mod_timer(&restarting.timer, jiffies + 1000);
	CHECK(timer_shutdown_sync(&restarting.timer) == 1);
	count = atomic_read(&sFired);
	CHECK(mod_timer(&restarting.timer, jiffies) == 0);
	CHECK(!timer_pending(&restarting.timer));
	msleep(5);
	CHECK(atomic_read(&sFired) == count);
}


/* #pragma mark - locks */


struct pair {
	struct completion done;
	struct semaphore semaphore;
	struct semaphore answer;
};


static int
take_one(void* _pair)
{
	struct pair* pair = _pair;
	int i;

	for (i = 0; i < 2000; i++) {
		down(&pair->semaphore);
		up(&pair->answer);
	}
	return 0;
}


static int
give_two(void* _pair)
{
	struct pair* pair = _pair;
	int i;

	for (i = 0; i < 2000; i++) {
		up(&pair->semaphore);
		up(&pair->semaphore);
		down(&pair->answer);
		down(&pair->answer);
	}
	complete(&pair->done);
	return 0;
}


static DECLARE_RWSEM(sReadWrite);
static int sValue;
static atomic_t sWaiting;


static int
write_value(void* unused)
{
	atomic_inc(&sWaiting);
	down_write(&sReadWrite);
	WRITE_ONCE(sValue, sValue + 1);
	up_write(&sReadWrite);
	return 0;
}


static int
try_to_write(void* unused)
{
	return down_write_trylock(&sReadWrite);
}


static int
try_to_read(void* unused)
{
	int locked = down_read_trylock(&sReadWrite);

	if (locked)
		up_read(&sReadWrite);
	return locked;
}


static int
on_thread(int (*entry)(void*))
{
	return run_threads(1, entry);
}


static void
test_locks_again(void)
{
	struct pair* pair = kzalloc(sizeof(*pair), GFP_KERNEL);
	struct task_struct* takers[2];
	struct task_struct* writer;
	int round;
	int i;

	init_completion(&pair->done);
	sema_init(&pair->semaphore, 0);
	sema_init(&pair->answer, 0);
	CHECK(down_timeout(&pair->semaphore, 5) == -ETIME);
	CHECK(down_trylock(&pair->semaphore) == 1);
	for (i = 0; i < 2; i++)
		takers[i] = kthread_run(take_one, pair, "takes");
	must_end("semaphore", give_two, pair);
	for (i = 0; i < 2; i++)
		kthread_stop(takers[i]);
	kfree(pair);

	down_write(&sReadWrite);
	CHECK(down_read_trylock(&sReadWrite) == 0);
	CHECK(on_thread(try_to_read) == 0);
	downgrade_write(&sReadWrite);
	CHECK(on_thread(try_to_read) == 1);
	CHECK(on_thread(try_to_write) == 0);
	up_read(&sReadWrite);

	/* a writer that waits does not get in before the reader is done */
	for (round = 0; round < 20; round++) {
		int before;

		down_write(&sReadWrite);
		before = sValue;
		atomic_set(&sWaiting, 0);
		writer = kthread_run(write_value, NULL, "writes");
		while (atomic_read(&sWaiting) == 0)
			usleep_range(50, 100);
		usleep_range(500, 1000);
		downgrade_write(&sReadWrite);
		usleep_range(500, 1000);
		CHECK(READ_ONCE(sValue) == before);
		up_read(&sReadWrite);
		kthread_stop(writer);
		CHECK(sValue == before + 1);
	}
	CHECK(!rwsem_is_locked(&sReadWrite));
}


static seqcount_t sSequence = SEQCNT_ZERO(sSequence);


static int
slow_writer(void* unused)
{
	write_seqcount_begin(&sSequence);
	atomic_set(&sWaiting, 1);
	msleep(10);
	WRITE_ONCE(sValue, 1234);
	write_seqcount_end(&sSequence);
	return 0;
}


static int
parks(void* unused)
{
	while (!kthread_should_stop()) {
		if (kthread_should_park())
			kthread_parkme();
		else
			cpu_relax();
	}
	return 0;
}


struct parker {
	struct completion done;
	struct task_struct* task;
};


static int
park_often(void* _parker)
{
	struct parker* parker = _parker;
	int i;

	for (i = 0; i < 2000; i++) {
		kthread_park(parker->task);
		kthread_unpark(parker->task);
	}
	complete(&parker->done);
	return 0;
}


/* one of the two keeps the task, and a program that is gone has none */
static void
test_pids(void)
{
	struct pid gone = { .nr = -5 };
	struct pid* pid = task_tgid(current);
	const int before = refcount_read(&current->lx_usage);
	struct task_struct* task;

	CHECK(pid_task(pid, PIDTYPE_TGID) == current);
	CHECK(refcount_read(&current->lx_usage) == before);
	task = get_pid_task(pid, PIDTYPE_PID);
	CHECK(task == current && refcount_read(&current->lx_usage) == before + 1);
	put_task_struct(task);
	CHECK(refcount_read(&current->lx_usage) == before);
	CHECK(pid_task(&gone, PIDTYPE_PID) == NULL);
	CHECK(get_pid_task(&gone, PIDTYPE_PID) == NULL);
	CHECK(get_pid_task(NULL, PIDTYPE_PID) == NULL);
}


static void
test_threads(void)
{
	struct task_struct* task;
	struct parker parker;
	unsigned int sequence;
	int pid;

	atomic_set(&sWaiting, 0);
	task = kthread_run(slow_writer, NULL, "slow writer");
	while (atomic_read(&sWaiting) == 0)
		usleep_range(50, 100);
	do {
		sequence = read_seqcount_begin(&sSequence);
	} while (read_seqcount_retry(&sSequence, sequence));
	CHECK(READ_ONCE(sValue) == 1234);
	kthread_stop(task);

	init_completion(&parker.done);
	parker.task = kthread_run(parks, NULL, "parks");
	must_end("park", park_often, &parker);

	/* who keeps a task can read it after its thread is gone */
	task = get_task_struct(parker.task);
	pid = task->pid;
	kthread_stop(task);
	CHECK(task->pid == pid && strcmp(task->comm, "parks") == 0);
	put_task_struct(task);
}


/* #pragma mark - lists in pieces */


static void
test_lists_in_pieces(void)
{
	static const unsigned int kPiece = SG_MAX_SINGLE_ALLOC;
	const unsigned int counts[] = { 1, 2, kPiece - 1, kPiece, kPiece + 1,
		2 * kPiece - 2, 2 * kPiece - 1, 2 * kPiece, 5 * kPiece + 3 };
	struct scatterlist* entry;
	struct sg_table table;
	struct mutex mutex;
	atomic_t uses;
	int i;
	int at;

	for (i = 0; i < ARRAY_SIZE(counts); i++) {
		unsigned int seen = 0;

		CHECK(sg_alloc_table(&table, counts[i], GFP_KERNEL) == 0);
		CHECK(table.nents == counts[i] && table.orig_nents == counts[i]);
		for_each_sg(table.sgl, entry, counts[i], at) {
			CHECK((sg_is_last(entry) != 0) == (at == counts[i] - 1));
			seen++;
		}
		CHECK(seen == counts[i] && sg_nents(table.sgl) == counts[i]);
		sg_free_table(&table);
		CHECK(table.sgl == NULL);
	}
	CHECK(sg_alloc_table(&table, 0, GFP_KERNEL) == -EINVAL);

	/* there is no memory for one of the pieces: what it had is given back */
	host_refuse_memory(1);
	CHECK(sg_alloc_table(&table, 1, GFP_NOWAIT) == -ENOMEM);
	host_refuse_memory(0);
	CHECK(table.sgl == NULL);

	mutex_init(&mutex);
	atomic_set(&uses, 3);
	CHECK(atomic_dec_and_mutex_lock(&uses, &mutex) == 0);
	CHECK(atomic_dec_and_mutex_lock(&uses, &mutex) == 0);
	CHECK(!mutex_is_locked(&mutex) && atomic_read(&uses) == 1);
	CHECK(atomic_dec_and_mutex_lock(&uses, &mutex) == 1);
	CHECK(mutex_is_locked(&mutex) && atomic_read(&uses) == 0);
	mutex_unlock(&mutex);
	mutex_destroy(&mutex);
}


/* #pragma mark - RCU */


struct in_rcu {
	/* not at the start, so that the place of the head counts */
	long padding[5];
	struct rcu_head rcu;
};


static int
free_while_reading(void* done)
{
	/*	Without memory, inside a reader. It has to come back: waiting for the
		readers would be waiting for itself. */
	struct in_rcu* object = kzalloc(sizeof(*object), GFP_KERNEL);

	rcu_read_lock();
	host_refuse_memory(1000);
	kfree_rcu(object, rcu);
	host_refuse_memory(0);
	rcu_read_unlock();
	rcu_barrier();
	complete(done);
	return 0;
}


static struct srcu_struct sFirst, sSecond;


static int
wait_for_first(void* unused)
{
	atomic_set(&sWaiting, 1);
	synchronize_srcu(&sFirst);
	return 0;
}


static int
read_first_wait_for_second(void* done)
{
	int index = srcu_read_lock(&sFirst);
	struct task_struct* task;

	atomic_set(&sWaiting, 0);
	task = kthread_run(wait_for_first, NULL, "waits");
	while (atomic_read(&sWaiting) == 0)
		msleep(1);
	msleep(5);
	synchronize_srcu(&sSecond);
	srcu_read_unlock(&sFirst, index);
	kthread_stop(task);
	complete(done);
	return 0;
}


/*	Each of these is a reader without a word about it. What is given to RCU while
	one is busy has to stay until it is done. */
static struct {
	struct rcu_head rcu;
	int freed;
	int inside;
	int ended;
	spinlock_t lock;
	struct tasklet_struct tasklet;
	struct irq_work irq_work;
	struct timer_list timer;
	struct hrtimer hrtimer;
} sSilent;


static void
free_silent(struct rcu_head* head)
{
	WRITE_ONCE(sSilent.freed, 1);
}


static void
read_silently(void)
{
	WRITE_ONCE(sSilent.inside, 1);
	msleep(15);
	CHECK(READ_ONCE(sSilent.freed) == 0);
	WRITE_ONCE(sSilent.ended, 1);
}


static void
silent_tasklet(struct tasklet_struct* tasklet)
{
	read_silently();
}


static void
silent_irq_work(struct irq_work* work)
{
	read_silently();
}


static void
irq_work_that_sleeps(struct irq_work* work)
{
	msleep(20);
}


static void
silent_timer(struct timer_list* timer)
{
	read_silently();
}


static enum hrtimer_restart
silent_hrtimer(struct hrtimer* timer)
{
	read_silently();
	return HRTIMER_NORESTART;
}


static int
silent_part(void* _way)
{
	struct lx_after_interrupt after;
	unsigned long flags;

	switch ((long)_way) {
		case 0:
			spin_lock_irqsave(&sSilent.lock, flags);
			read_silently();
			spin_unlock_irqrestore(&sSilent.lock, flags);
			break;
		case 1:
			CHECK(spin_trylock(&sSilent.lock));
			read_silently();
			spin_unlock(&sSilent.lock);
			break;
		case 2:
			local_irq_save(flags);
			read_silently();
			local_irq_restore(flags);
			break;
		case 3:
			local_bh_disable();
			read_silently();
			local_bh_enable();
			break;
		case 4:
			lx_interrupt_begin(&after);
			read_silently();
			lx_interrupt_end();
			break;
	}
	return 0;
}


static void
test_silent_readers(void)
{
	long way;

	spin_lock_init(&sSilent.lock);
	tasklet_setup(&sSilent.tasklet, silent_tasklet);
	init_irq_work(&sSilent.irq_work, silent_irq_work);
	timer_setup(&sSilent.timer, silent_timer, 0);
	hrtimer_setup(&sSilent.hrtimer, silent_hrtimer, CLOCK_MONOTONIC,
		HRTIMER_MODE_REL);
	for (way = 0; way < 9; way++) {
		struct task_struct* task = NULL;

		sSilent.freed = sSilent.inside = sSilent.ended = 0;
		switch (way) {
			case 5:
				tasklet_schedule(&sSilent.tasklet);
				break;
			case 6:
				irq_work_queue(&sSilent.irq_work);
				break;
			case 7:
				mod_timer(&sSilent.timer, jiffies + 1);
				break;
			case 8:
				hrtimer_start(&sSilent.hrtimer, ms_to_ktime(1), HRTIMER_MODE_REL);
				break;
			default:
				task = kthread_run(silent_part, (void*)way, "reads");
				break;
		}
		while (READ_ONCE(sSilent.inside) == 0)
			msleep(1);
		call_rcu(&sSilent.rcu, free_silent);
		rcu_barrier();
		CHECK(READ_ONCE(sSilent.ended) == 1);
		if (task != NULL)
			kthread_stop(task);
	}
	tasklet_kill(&sSilent.tasklet);
	timer_delete_sync(&sSilent.timer);
	hrtimer_cancel(&sSilent.hrtimer);
}


/*	An irq_work that was asked for and has not begun: what is given to RCU after
	that has to stay until it is done, as if it had begun at once. */
static void
test_late_irq_work(void)
{
	struct lx_after_interrupt after;
	struct irq_work first[4];
	int way;
	int i;

	for (way = 0; way < 3; way++) {
		sSilent.freed = sSilent.inside = sSilent.ended = 0;
		/* these keep the threads busy, and the one that counts waits */
		for (i = 0; i < 4; i++) {
			init_irq_work(&first[i], irq_work_that_sleeps);
			irq_work_queue(&first[i]);
		}
		init_irq_work(&sSilent.irq_work, silent_irq_work);
		if (way == 1)
			lx_interrupt_begin(&after);
		else
			rcu_read_lock();
		irq_work_queue(&sSilent.irq_work);
		if (way == 2)
			irq_work_queue(&sSilent.irq_work);
		if (way == 1)
			lx_interrupt_end();
		else
			rcu_read_unlock();
		call_rcu(&sSilent.rcu, free_silent);
		rcu_barrier();
		CHECK(READ_ONCE(sSilent.ended) == 1);
		for (i = 0; i < 4; i++)
			irq_work_sync(&first[i]);
		irq_work_sync(&sSilent.irq_work);
		/* nothing is left that a grace period would wait for */
		synchronize_rcu();
	}
}


static void
test_readers(void)
{
	struct completion done;

	init_completion(&done);
	must_end("kfree_rcu", free_while_reading, &done);
	init_srcu_struct(&sFirst);
	init_srcu_struct(&sSecond);
	init_completion(&done);
	must_end("srcu", read_first_wait_for_second, &done);
	cleanup_srcu_struct(&sFirst);
	cleanup_srcu_struct(&sSecond);
	test_silent_readers();
	test_late_irq_work();
}


/* #pragma mark - text */


static __printf(1, 2) const char*
message(const char* format, ...)
{
	static char text[160];
	struct va_format inside;
	va_list args;

	va_start(args, format);
	inside.fmt = format;
	inside.va = &args;
	snprintf(text, sizeof(text), "[%s] %pV|%d", "card0", &inside, 7);
	va_end(args);
	return text;
}


/* the compiler checks formats as C knows them, and these are Linux's */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat"


static void
test_format(void)
{
	static const unsigned char kBytes[] = { 0x00, 0x1f, 0xab, 'z' };
	const u32 kFormat = 'X' | 'R' << 8 | '2' << 16 | '4' << 24;
	phys_addr_t address = 0x12345678;
	const char* volatile none = NULL;
	char text[128];
	char small[6];

#define IS(expected, ...) \
	(snprintf(text, sizeof(text), __VA_ARGS__) == strlen(expected) \
		&& strcmp(text, expected) == 0)
	CHECK(IS("a 12 -3 % x", "a %d %d %% %c", 12, -3, 'x'));
	CHECK(IS("00ff|0xff|FF|377", "%04x|%#x|%X|%o", 255, 255, 255, 255));
	CHECK(IS("[   7][7   ][  +7]", "[%4d][%-4d][%*s]", 7, 7, 4, "+7"));
	/* too large on purpose: only the last byte counts */
	// cppcheck-suppress [invalidPrintfArgType_uint, invalidPrintfArgType_sint]
	CHECK(IS("-1 18446744073709551615 255 -1", "%ld %llu %hhu %hhd", -1l, ~0ull,
		0x1ff, 0xff));
	CHECK(IS("4096 abc ab (null)", "%zu %s %.*s %s", (size_t)4096, "abc", 2,
		"abc", none));
	CHECK(IS("error -12", "error %pe", ERR_PTR(-ENOMEM)));
	CHECK(IS("00 1f ab|00:1f|00-1f|001f", "%*ph|%*phC|%*phD|%*phN", 3, kBytes,
		2, kBytes, 2, kBytes, 2, kBytes));
	CHECK(IS("\\x00\\x1f\\xabz", "%*pE", 4, kBytes));
	CHECK(IS("XR24 little-endian (0x34325258).", "%p4cc.", &kFormat));
	CHECK(IS("0x0000000012345678", "%pa", &address));
	CHECK(!strcmp(message("%s and %*ph", "text", 2, kBytes),
		"[card0] text and 00 1f|7"));
	CHECK(snprintf(small, sizeof(small), "%s%d", "abcd", 123) == 7);
	CHECK(!strcmp(small, "abcd1"));
	CHECK(snprintf(NULL, 0, "%d%pe", 10, ERR_PTR(-5)) == 4);
#undef IS
}


#pragma GCC diagnostic pop


void
test_promises(void)
{
	test_work();
	test_time();
	test_locks_again();
	test_pids();
	test_threads();
	test_lists_in_pieces();
	test_readers();
	test_format();
}


/*	A signal is pending for this thread, and stays. */
static DEFINE_MUTEX(sMutex);


static int
hold_mutex(void* unused)
{
	mutex_lock(&sMutex);
	atomic_set(&sWaiting, 1);
	while (!kthread_should_stop())
		msleep(1);
	mutex_unlock(&sMutex);
	return 0;
}


void
test_signal_and_locks(void)
{
	struct semaphore semaphore;
	struct task_struct* holder;

	sema_init(&semaphore, 1);
	CHECK(down_interruptible(&semaphore) == 0);
	CHECK(down_interruptible(&semaphore) == -EINTR);
	CHECK(down_timeout(&semaphore, 5) == -ETIME);

	/* a free lock is taken all the same */
	CHECK(mutex_lock_interruptible(&sMutex) == 0);
	mutex_unlock(&sMutex);
	atomic_set(&sWaiting, 0);
	holder = kthread_run(hold_mutex, NULL, "holds");
	while (atomic_read(&sWaiting) == 0)
		msleep(1);
	CHECK(mutex_lock_interruptible(&sMutex) == -EINTR);
	kthread_stop(holder);
	CHECK(mutex_lock_killable(&sMutex) == 0);
	mutex_unlock(&sMutex);
}


/*	A callback that queues the next one: also the last has to run. */
static atomic_t sLeft;


static void
queue_next(struct rcu_head* head)
{
	if (atomic_dec_return(&sLeft) > 0)
		call_rcu(head, queue_next);
}


void
start_rcu_row(void)
{
	static struct rcu_head head;

	atomic_set(&sLeft, 5);
	call_rcu(&head, queue_next);
}


void
check_rcu_row(void)
{
	CHECK(atomic_read(&sLeft) == 0);
}

/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tests of the Linux layer. They call it as a Linux driver does.
 */


#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>
#include <linux/dma-fence-chain.h>
#include <linux/dma-fence-unwrap.h>

#include "test.h"

int lx_workqueue_init(void);
void lx_workqueue_exit(void);
void lx_timer_exit(void);
void lx_rcu_exit(void);


/* #pragma mark - the small headers */


struct entry {
	int value;
	struct list_head link;
};


static void
test_base(void)
{
	struct entry entries[4], *at, *after;
	LIST_HEAD(list);
	LIST_HEAD(other);
	unsigned long bits[2] = { 0, 0 };
	char text[4];
	int i, sum = 0;

	for (i = 0; i < 4; i++) {
		entries[i].value = i;
		list_add_tail(&entries[i].link, &list);
	}
	list_for_each_entry(at, &list, link)
		sum = sum * 10 + at->value;
	CHECK(sum == 123);
	list_for_each_entry_safe(at, after, &list, link) {
		if (at->value % 2 == 0)
			list_del(&at->link);
	}
	CHECK(list_first_entry(&list, struct entry, link)->value == 1);
	list_add(&entries[0].link, &other);
	list_splice_init(&list, &other);
	CHECK(list_empty(&list) && list_empty_careful(&list));
	sum = 0;
	list_for_each_entry(at, &other, link)
		sum = sum * 10 + at->value;
	CHECK(sum == 130);
	list_replace_init(&other, &list);
	CHECK(list_empty(&other) && !list_empty(&list));

	set_bit(70, bits);
	CHECK(test_bit(70, bits) && bits[1] == 64 && bits[0] == 0);
	CHECK(test_and_clear_bit(70, bits) && !test_and_set_bit(3, bits));
	CHECK(!__test_and_set_bit(5, bits) && __test_and_set_bit(5, bits)
		&& test_bit(3, bits));
	CHECK(__test_and_clear_bit(5, bits) && !__test_and_clear_bit(5, bits)
		&& test_bit(3, bits));
	CHECK(GENMASK(7, 4) == 0xf0 && GENMASK_ULL(63, 0) == ~0ull);

	CHECK(IS_ERR(ERR_PTR(-ENOMEM)) && PTR_ERR(ERR_PTR(-ENOMEM)) == -ENOMEM);
	CHECK(!IS_ERR(&sum) && IS_ERR_OR_NULL(NULL));
	CHECK(kmalloc_array(SIZE_MAX / 2, 4, GFP_KERNEL) == NULL);
	CHECK(min(3, 2) == 2 && max_t(long, -1, 2) == 2 && ALIGN(9, 8) == 16);
	CHECK(strscpy(text, "abcdef", sizeof(text)) == -E2BIG && text[3] == '\0');
	CHECK(strscpy(text, "abc", sizeof(text)) == 3);
	CHECK(ns_to_timespec64(-1).tv_sec == -1
		&& ns_to_timespec64(-1).tv_nsec == 999999999);
}


/* #pragma mark - locks */


#define THREADS	8

static DEFINE_SPINLOCK(sLock);
static DECLARE_RWSEM(sReadWrite);
static DEFINE_WW_CLASS(sClass);
static struct ww_mutex sPair[3];
static long sCounter, sPairCounter[3];


static int
lock_thread(void* unused)
{
	int i;

	for (i = 0; i < 20000; i++) {
		unsigned long flags;
		spin_lock_irqsave(&sLock, flags);
		sCounter++;
		spin_unlock_irqrestore(&sLock, flags);
		if (i % 16 == 0) {
			down_write(&sReadWrite);
			sCounter += 0;
			up_write(&sReadWrite);
		} else if (i % 4 == 0) {
			down_read(&sReadWrite);
			up_read(&sReadWrite);
		}
	}
	return 0;
}


/* every thread takes all three, each in another order: only backing off
 * keeps that from standing still */
static int
ww_thread(void* _index)
{
	int index = (int)(long)_index;
	int round;

	for (round = 0; round < 400; round++) {
		struct ww_acquire_ctx context;
		int held = 0, i;

		ww_acquire_init(&context, &sClass);
		while (held < 3) {
			int which = (index + held) % 3;
			int error = ww_mutex_lock(&sPair[which], &context);
			if (error == 0) {
				held++;
				continue;
			}
			CHECK(error == -EDEADLK);
			while (held > 0)
				ww_mutex_unlock(&sPair[(index + --held) % 3]);
			ww_mutex_lock_slow(&sPair[which], &context);
			ww_mutex_unlock(&sPair[which]);
		}
		ww_acquire_done(&context);
		CHECK(ww_mutex_lock(&sPair[0], &context) == -EALREADY);
		for (i = 0; i < 3; i++)
			sPairCounter[i]++;
		for (i = 0; i < 3; i++)
			ww_mutex_unlock(&sPair[i]);
		ww_acquire_fini(&context);
	}
	return 0;
}


struct runner {
	int (*entry)(void*);
	int index;
	struct completion started;
};


static int
runner_main(void* _runner)
{
	struct runner* runner = _runner;
	complete(&runner->started);
	return runner->entry((void*)(long)runner->index);
}


/* starts them all, waits for them all; what they return is added up */
int
run_threads(int count, int (*entry)(void*))
{
	struct task_struct* tasks[16];
	/* not on the stack: in Haiku's kernel that has 16 KiB */
	struct runner* runners = kcalloc(count, sizeof(*runners), GFP_KERNEL);
	int i, result = 0;

	BUG_ON(count > ARRAY_SIZE(tasks) || runners == NULL);
	for (i = 0; i < count; i++) {
		runners[i].entry = entry;
		runners[i].index = i;
		init_completion(&runners[i].started);
		tasks[i] = kthread_run(runner_main, &runners[i], "test %d", i);
		BUG_ON(IS_ERR(tasks[i]));
	}
	/* a thread that is stopped before it began never runs */
	for (i = 0; i < count; i++)
		wait_for_completion(&runners[i].started);
	for (i = 0; i < count; i++)
		result += kthread_stop(tasks[i]);
	kfree(runners);
	return result;
}


static void
test_locks(void)
{
	int i;

	sCounter = 0;
	memset(sPairCounter, 0, sizeof(sPairCounter));
	run_threads(THREADS, lock_thread);
	CHECK(sCounter == THREADS * 20000);
	for (i = 0; i < 3; i++)
		ww_mutex_init(&sPair[i], &sClass);
	run_threads(THREADS, ww_thread);
	for (i = 0; i < 3; i++) {
		CHECK(sPairCounter[i] == THREADS * 400);
		ww_mutex_destroy(&sPair[i]);
	}
}


/* #pragma mark - waiting */


static DECLARE_WAIT_QUEUE_HEAD(sQueue);
static DECLARE_COMPLETION(sDone);
static int sReady, sWaiting;


static int
exclusive_thread(void* unused)
{
	int error;

	__atomic_add_fetch(&sWaiting, 1, __ATOMIC_SEQ_CST);
	error = wait_event_interruptible(sQueue, READ_ONCE(sReady) != 0);
	CHECK(error == 0);
	complete(&sDone);
	return 1;
}


static int
interrupted_thread(void* unused)
{
	return wait_event_interruptible(sQueue, READ_ONCE(sReady) == 77);
}


static void
wait_until_asleep(struct task_struct* task)
{
	while (READ_ONCE(task->__state) != TASK_INTERRUPTIBLE)
		msleep(1);
}


static void
test_waiting(void)
{
	struct task_struct* tasks[4];
	struct task_struct* task;
	ktime_t start = ktime_get();
	long left;
	int i;

	sReady = 0;
	sWaiting = 0;
	left = wait_event_timeout(sQueue, READ_ONCE(sReady), msecs_to_jiffies(30));
	CHECK(left == 0 && ktime_ms_delta(ktime_get(), start) >= 29);

	for (i = 0; i < 4; i++)
		tasks[i] = kthread_run(exclusive_thread, NULL, "waiter");
	while (__atomic_load_n(&sWaiting, __ATOMIC_SEQ_CST) < 4)
		msleep(1);
	WRITE_ONCE(sReady, 1);
	wake_up_all(&sQueue);
	for (i = 0; i < 4; i++)
		CHECK(wait_for_completion_timeout(&sDone, 5 * HZ) > 0);
	CHECK(!try_wait_for_completion(&sDone));
	for (i = 0; i < 4; i++)
		CHECK(kthread_stop(tasks[i]) == 1);
	CHECK(!waitqueue_active(&sQueue));

	task = kthread_run(interrupted_thread, NULL, "interrupted");
	wait_until_asleep(task);
	if (host_signal(task->pid)) {
		CHECK(kthread_stop(task) == -ERESTARTSYS);
	} else {
		WRITE_ONCE(sReady, 77);
		wake_up_all(&sQueue);
		CHECK(kthread_stop(task) == 0);
	}
	CHECK(!waitqueue_active(&sQueue));
}


static int
signal_thread(void* task)
{
	msleep(20);
	CHECK(host_signal(((struct task_struct*)task)->pid));
	return 0;
}


/* the thread of the program gets a signal; it stays pending, so this is last */
static void
test_signal(void)
{
	struct task_struct* sender;

	CHECK(!signal_pending(current));
	sender = kthread_run(signal_thread, current, "signal");
	CHECK(wait_event_interruptible_timeout(sQueue, READ_ONCE(sReady) == 78,
		5 * HZ) == -ERESTARTSYS);
	kthread_stop(sender);
	CHECK(signal_pending(current) && !fatal_signal_pending(current));
	/* only a signal that ends the program ends this one */
	CHECK(wait_event_killable_timeout(sQueue, READ_ONCE(sReady) == 78,
		msecs_to_jiffies(30)) == 0);
}


/* #pragma mark - timers and work */


struct timed {
	struct timer_list timer;
	int number;
	unsigned long fired;
};

static int sOrder;


static void
timer_fired(struct timer_list* timer)
{
	struct timed* timed = from_timer(timed, timer, timer);
	timed->fired = jiffies;
	sOrder = sOrder * 10 + timed->number;
}


struct job {
	struct work_struct work;
	atomic_t runs;
	int sleep;
};


static void
job_run(struct work_struct* work)
{
	struct job* job = container_of(work, struct job, work);
	if (job->sleep != 0)
		msleep(job->sleep);
	atomic_inc(&job->runs);
}


static atomic_t sDelayedRuns;


static void
delayed_run(struct work_struct* work)
{
	atomic_inc(&sDelayedRuns);
}


static void
test_timers_and_work(void)
{
	struct timed timers[3];
	unsigned long start = jiffies;
	struct workqueue_struct* queue;
	struct job job, slow;
	struct delayed_work delayed;
	int i;

	sOrder = 0;
	atomic_set(&sDelayedRuns, 0);
	for (i = 0; i < 3; i++) {
		timers[i].number = i + 1;
		timer_setup(&timers[i].timer, timer_fired, 0);
	}
	mod_timer(&timers[2].timer, start + 30);
	mod_timer(&timers[0].timer, start + 500);
	mod_timer(&timers[1].timer, start + 20);
	mod_timer(&timers[0].timer, start + 10);
	msleep(80);
	for (i = 0; i < 3; i++)
		timer_delete_sync(&timers[i].timer);
	CHECK(sOrder == 123);
	CHECK(time_after_eq(timers[2].fired, start + 30));
	mod_timer(&timers[0].timer, jiffies + 50);
	CHECK(timer_pending(&timers[0].timer));
	CHECK(timer_delete_sync(&timers[0].timer) == 1);

	queue = alloc_ordered_workqueue("test %s", 0, "queue");
	INIT_WORK(&job.work, job_run);
	INIT_WORK(&slow.work, job_run);
	atomic_set(&job.runs, 0);
	atomic_set(&slow.runs, 0);
	job.sleep = 0;
	slow.sleep = 30;
	CHECK(queue_work(queue, &slow.work));
	CHECK(queue_work(queue, &job.work));
	CHECK(!queue_work(queue, &job.work));
	CHECK(cancel_work_sync(&job.work));
	flush_work(&slow.work);
	CHECK(atomic_read(&slow.runs) == 1 && atomic_read(&job.runs) == 0);
	queue_work(queue, &job.work);
	flush_workqueue(queue);
	CHECK(atomic_read(&job.runs) == 1);

	INIT_DELAYED_WORK(&delayed, delayed_run);
	queue_delayed_work(queue, &delayed, 500);
	CHECK(cancel_delayed_work_sync(&delayed));
	queue_delayed_work(queue, &delayed, 5000);
	mod_delayed_work(queue, &delayed, 1);
	msleep(40);
	CHECK(atomic_read(&sDelayedRuns) == 1);
	CHECK(!cancel_delayed_work_sync(&delayed));
	destroy_workqueue(queue);
}


/* #pragma mark - RCU */


static int sReaders, sStopReading;


/* two threads that take turns, so that one of them always reads */
static int
overlapping_reader(void* _index)
{
	static int turn;
	int index = (int)(long)_index;

	while (!READ_ONCE(sStopReading)) {
		rcu_read_lock();
		__atomic_store_n(&turn, index, __ATOMIC_SEQ_CST);
		__atomic_add_fetch(&sReaders, 1, __ATOMIC_SEQ_CST);
		while (__atomic_load_n(&turn, __ATOMIC_SEQ_CST) == index
			&& !READ_ONCE(sStopReading)) {
			cpu_relax();
		}
		rcu_read_unlock();
	}
	return 0;
}


static int
grace_period_thread(void* unused)
{
	synchronize_rcu();
	complete(&sDone);
	return 0;
}


struct shared {
	int alive;
	struct rcu_head rcu;
};

static struct shared* sShared;


static int
rcu_reader(void* unused)
{
	int i, bad = 0;

	for (i = 0; i < 30000; i++) {
		struct shared* shared;
		rcu_read_lock();
		rcu_read_lock();
		shared = rcu_dereference(sShared);
		rcu_read_unlock();
		if (READ_ONCE(shared->alive) != 1)
			bad++;
		rcu_read_unlock();
	}
	return bad;
}


static int
rcu_writer(void* unused)
{
	int i;

	for (i = 0; i < 300; i++) {
		struct shared* fresh = kzalloc(sizeof(*fresh), GFP_KERNEL);
		struct shared* old;
		fresh->alive = 1;
		old = xchg(&sShared, fresh);
		kfree_rcu(old, rcu);
	}
	return 0;
}


static int
rcu_thread_of_test(void* index)
{
	return (long)index == 0 ? rcu_writer(index) : rcu_reader(index);
}


static void
test_rcu(void)
{
	struct task_struct* readers[2];
	struct task_struct* waiter;
	int i;

	sReaders = 0;
	sStopReading = 0;
	for (i = 0; i < 2; i++) {
		readers[i] = kthread_run(overlapping_reader, (void*)(long)i,
			"reader");
	}
	while (__atomic_load_n(&sReaders, __ATOMIC_SEQ_CST) < 10)
		msleep(1);
	waiter = kthread_run(grace_period_thread, NULL, "grace period");
	/* must end although at every moment somebody reads */
	CHECK(wait_for_completion_timeout(&sDone, 3 * HZ) > 0);
	WRITE_ONCE(sStopReading, 1);
	kthread_stop(waiter);
	for (i = 0; i < 2; i++)
		kthread_stop(readers[i]);

	sShared = kzalloc(sizeof(*sShared), GFP_KERNEL);
	sShared->alive = 1;
	CHECK(run_threads(5, rcu_thread_of_test) == 0);
	rcu_barrier();
	kfree(sShared);
}


/* #pragma mark - fences */


static DEFINE_SPINLOCK(sFenceLock);
static atomic_t sCallbacks;
static int sEnabled;


static const char*
test_name(struct dma_fence* fence)
{
	return "test";
}


static bool
test_enable(struct dma_fence* fence)
{
	__atomic_add_fetch(&sEnabled, 1, __ATOMIC_SEQ_CST);
	return true;
}


static const struct dma_fence_ops kTestOps = {
	.get_driver_name = test_name,
	.get_timeline_name = test_name,
	.enable_signaling = test_enable,
};


static struct dma_fence*
new_fence(u64 context, u64 number)
{
	struct dma_fence* fence = kzalloc(sizeof(*fence), GFP_KERNEL);
	dma_fence_init(fence, &kTestOps, &sFenceLock, context, number);
	return fence;
}


static void
count_callback(struct dma_fence* fence, struct dma_fence_cb* callback)
{
	atomic_inc(&sCallbacks);
}


static int
signal_later(void* fence)
{
	msleep(20);
	return dma_fence_signal(fence);
}


static void
test_fence(void)
{
	u64 context = dma_fence_context_alloc(2);
	struct dma_fence* fence = new_fence(context, 1);
	struct dma_fence* later = new_fence(context, 2);
	struct dma_fence* both[2] = { fence, later };
	struct dma_fence_cb callback, removed, late;
	struct task_struct* task;
	unsigned long flags;
	u32 which = 9;

	sEnabled = 0;
	atomic_set(&sCallbacks, 0);
	CHECK(!strcmp(dma_fence_driver_name(fence), "test"));
	CHECK(dma_fence_is_later(later, fence) && !dma_fence_is_later(fence, later));
	CHECK(dma_fence_get_status(fence) == 0 && !dma_fence_is_signaled(fence));
	CHECK(dma_fence_wait_timeout(fence, false, 5) == 0);
	CHECK(dma_fence_add_callback(fence, &callback, count_callback) == 0);
	CHECK(dma_fence_add_callback(fence, &removed, count_callback) == 0);
	CHECK(dma_fence_remove_callback(fence, &removed));
	dma_fence_enable_signaling(fence);
	CHECK(sEnabled == 1);

	dma_fence_lock_irqsave(fence, flags);
	dma_fence_assert_held(fence);
	dma_fence_unlock_irqrestore(fence, flags);

	task = kthread_run(signal_later, fence, "signal");
	CHECK(dma_fence_wait_any_timeout(both, 2, false, 5 * HZ, &which) > 0);
	/* the end of none of them would never come */
	CHECK(dma_fence_wait_any_timeout(both, 0, false, 5 * HZ, &which) == -EINVAL);
	CHECK(which == 0 && atomic_read(&sCallbacks) == 1);
	CHECK(kthread_stop(task) == 0);
	CHECK(dma_fence_signal(fence) == -EINVAL);
	CHECK(dma_fence_get_status(fence) == 1 && dma_fence_wait(fence, true) == 0);
	CHECK(dma_fence_add_callback(fence, &late, count_callback) == -ENOENT);
	CHECK(!dma_fence_remove_callback(fence, &callback));

	dma_fence_set_error(later, -EIO);
	dma_fence_signal_timestamp(later, 1234);
	CHECK(dma_fence_get_status(later) == -EIO);
	CHECK(dma_fence_timestamp(later) == 1234);
	dma_fence_put(fence);
	dma_fence_put(later);

	/* gone without a signal: who waits is told, and it says so in the log */
	fence = new_fence(context, 3);
	atomic_set(&sCallbacks, 0);
	CHECK(dma_fence_add_callback(fence, &callback, count_callback) == 0);
	host_expect_warnings(1);
	dma_fence_put(fence);
	host_expect_warnings(0);
	CHECK(atomic_read(&sCallbacks) == 1);

	fence = dma_fence_get_stub();
	CHECK(dma_fence_is_signaled(fence));
	dma_fence_put(fence);
	fence = dma_fence_allocate_private_stub(77);
	CHECK(dma_fence_is_signaled(fence) && dma_fence_timestamp(fence) == 77);
	dma_fence_put(fence);
}


static struct dma_fence*
new_array(struct dma_fence* a, struct dma_fence* b)
{
	struct dma_fence** fences = kmalloc_array(2, sizeof(*fences), GFP_KERNEL);
	fences[0] = dma_fence_get(a);
	fences[1] = dma_fence_get(b);
	return &dma_fence_array_create(2, fences, dma_fence_context_alloc(1),
		1)->base;
}


static void
test_fence_groups(void)
{
	u64 context = dma_fence_context_alloc(3);
	struct dma_fence* a = new_fence(context, 1);
	struct dma_fence* b = new_fence(context + 1, 1);
	struct dma_fence* c = new_fence(context, 2);
	struct dma_fence* all = new_array(a, b);
	struct dma_fence* merged = dma_fence_unwrap_merge(all, c);
	struct dma_fence_chain* first = dma_fence_chain_alloc();
	struct dma_fence_chain* second = dma_fence_chain_alloc();
	struct dma_fence* found;

	/* a and c have one context: only the later, c, is left, with b */
	CHECK(dma_fence_is_array(merged)
		&& to_dma_fence_array(merged)->num_fences == 2);

	dma_fence_chain_init(first, NULL, dma_fence_get(a), 5);
	dma_fence_chain_init(second, dma_fence_get(&first->base),
		dma_fence_get(b), 9);
	CHECK(dma_fence_is_chain(&second->base)
		&& dma_fence_is_container(&second->base));
	found = dma_fence_get(&second->base);
	CHECK(dma_fence_chain_find_seqno(&found, 4) == 0 && found == &first->base);
	dma_fence_put(found);
	found = dma_fence_get(&second->base);
	CHECK(dma_fence_chain_find_seqno(&found, 10) == -EINVAL);
	dma_fence_put(found);

	CHECK(dma_fence_wait_timeout(&second->base, false, 1) == 0);
	dma_fence_signal(a);
	CHECK(dma_fence_wait_timeout(all, false, 1) == 0);
	CHECK(dma_fence_wait_timeout(&second->base, false, 1) == 0);
	dma_fence_signal(b);
	CHECK(dma_fence_wait_timeout(all, false, 5 * HZ) > 0);
	CHECK(dma_fence_wait_timeout(&second->base, false, 5 * HZ) > 0);
	CHECK(!dma_fence_is_signaled(merged));
	dma_fence_signal(c);
	CHECK(dma_fence_wait_timeout(merged, true, 5 * HZ) > 0);

	/* a long chain goes without a stack per link */
	{
		struct dma_fence* last = NULL;
		struct dma_fence_unwrap cursor;
		struct dma_fence* one;
		int seen = 0;

		for (int i = 0; i < 100000; i++) {
			struct dma_fence_chain* link = dma_fence_chain_alloc();
			dma_fence_chain_init(link, last, dma_fence_get(b), i + 1);
			last = &link->base;
		}
		/* b is signalled: only the newest link is left in the walk */
		dma_fence_unwrap_for_each(one, &cursor, last) {
			CHECK(one == b);
			seen++;
		}
		CHECK(seen == 1 && cursor.chain == NULL);
		dma_fence_put(last);

		last = NULL;
		for (int i = 0; i < 100000; i++) {
			struct dma_fence_chain* link = dma_fence_chain_alloc();
			dma_fence_chain_init(link, last, dma_fence_get(b), i + 1);
			last = &link->base;
		}
		dma_fence_put(last);
	}

	/* all links of a chain are walked, also when the newest link is gone */
	{
		struct dma_fence* open[3];
		struct dma_fence* links[3];
		struct dma_fence_unwrap cursor;
		struct dma_fence* one;
		int seen = 0;

		for (int i = 0; i < 3; i++) {
			struct dma_fence_chain* link = dma_fence_chain_alloc();
			open[i] = new_fence(context + 2, 20 + i);
			dma_fence_chain_init(link, i > 0 ? dma_fence_get(links[i - 1]) : NULL,
				dma_fence_get(open[i]), i + 1);
			links[i] = &link->base;
		}
		dma_fence_unwrap_for_each(one, &cursor, links[2])
			CHECK(one == open[2 - seen++]);
		CHECK(seen == 3);
		dma_fence_put(links[2]);
		dma_fence_unwrap_for_each(one, &cursor, links[1])
			seen++;
		CHECK(seen == 5);
		dma_fence_put(links[1]);
		dma_fence_put(links[0]);
		for (int i = 0; i < 3; i++) {
			dma_fence_signal(open[i]);
			dma_fence_put(open[i]);
		}
	}

	/* no time: only a look; and the place of the one that is done */
	{
		struct dma_fence* open = new_fence(context + 2, 5);
		struct dma_fence* two[2] = { open, b };
		uint32_t which = 9;

		CHECK(dma_fence_wait_any_timeout(two, 1, false, 0, &which) == 0
			&& which == 9);
		CHECK(dma_fence_wait_any_timeout(two, 1, false, 1, &which) == 0
			&& which == 9 && list_empty(&open->cb_list));
		CHECK(dma_fence_wait_any_timeout(two, 2, false, 0, &which) == 1
			&& which == 1);
		CHECK(dma_fence_wait_timeout(b, false, 0) == 1);
		dma_fence_signal(open);
		dma_fence_put(open);
	}

	/* an error of one is the error of the array, however it is asked */
	{
		struct dma_fence* bad = new_fence(context + 2, 1);
		struct dma_fence* good = new_fence(context + 2, 2);
		struct dma_fence* asked = new_array(good, bad);
		struct dma_fence* waited = new_array(good, bad);
		struct dma_fence* late;

		CHECK(dma_fence_wait_timeout(waited, false, 1) == 0);
		dma_fence_set_error(bad, -EIO);
		dma_fence_signal(bad);
		dma_fence_signal(good);
		CHECK(dma_fence_is_signaled(asked)
			&& dma_fence_get_status(asked) == -EIO);
		CHECK(dma_fence_wait_timeout(waited, false, 5 * HZ) > 0
			&& dma_fence_get_status(waited) == -EIO);
		/* also right after the last one is done, before the array's own work */
		for (int i = 0; i < 200; i++) {
			struct dma_fence* failed = new_fence(context + 2, 10 + i);
			struct dma_fence* group = new_array(good, failed);

			dma_fence_enable_sw_signaling(group);
			dma_fence_set_error(failed, -EIO);
			dma_fence_signal(failed);
			CHECK(dma_fence_is_signaled(group)
				&& dma_fence_get_status(group) == -EIO);
			dma_fence_put(group);
			dma_fence_put(failed);
		}
		late = new_array(good, bad);
		CHECK(dma_fence_wait_timeout(late, false, 5 * HZ) > 0
			&& dma_fence_get_status(late) == -EIO);
		dma_fence_put(late);
		dma_fence_put(asked);
		dma_fence_put(waited);
		dma_fence_put(good);
		dma_fence_put(bad);
	}

	dma_fence_put(merged);
	dma_fence_put(&second->base);
	dma_fence_put(&first->base);
	dma_fence_put(all);
	dma_fence_put(c);
	dma_fence_put(b);
	dma_fence_put(a);
}


/* #pragma mark - all at once */


/*	Threads hand fences to each other through a few places under RCU: some
	replace and signal them, others wait for whatever is there. */

#define PLACES	8

static struct dma_fence* sPlaces[PLACES];
static unsigned long sEnd;
static long sRounds;


static int
crowd_thread(void* _index)
{
	unsigned long random = (long)_index * 7919 + 1;
	u64 context = dma_fence_context_alloc(1);
	u64 number = 0;
	int lost = 0;

	while (time_before(jiffies, sEnd)) {
		struct dma_fence** place;
		struct dma_fence* fence;

		random = random * 6364136223846793005ul + 1442695040888963407ul;
		place = &sPlaces[(random >> 33) % PLACES];
		if ((long)_index % 2 == 0) {
			struct dma_fence* fresh = new_fence(context, ++number);
			fence = xchg(place, dma_fence_get(fresh));
			if (random >> 63)
				yield();
			dma_fence_signal(fresh);
			dma_fence_put(fresh);
			dma_fence_put(fence);
		} else {
			struct dma_fence* other;
			struct dma_fence* group;

			rcu_read_lock();
			fence = dma_fence_get_rcu_safe(place);
			other = dma_fence_get_rcu_safe(&sPlaces[random % PLACES]);
			rcu_read_unlock();
			group = dma_fence_unwrap_merge(fence, other);
			if (dma_fence_wait_timeout(group, false, 10 * HZ) <= 0)
				lost++;
			if (dma_fence_wait_timeout(fence, false, 10 * HZ) <= 0)
				lost++;
			dma_fence_put(group);
			dma_fence_put(other);
			dma_fence_put(fence);
		}
		__atomic_add_fetch(&sRounds, 1, __ATOMIC_RELAXED);
	}
	return lost;
}


static void
test_crowd(int seconds)
{
	int i;

	for (i = 0; i < PLACES; i++)
		sPlaces[i] = dma_fence_get_stub();
	sRounds = 0;
	sEnd = jiffies + seconds * HZ;
	CHECK(run_threads(16, crowd_thread) == 0);
	for (i = 0; i < PLACES; i++)
		dma_fence_put(sPlaces[i]);
	pr_info("%ld rounds in %d s\n", sRounds, seconds);
}


/*	The parts run in rounds. What a round leaves behind once, like a cache of the
	kernel, is not a leak; what each round leaves behind is. */
/* What is in use after the heap gave back what it keeps grows with each stretch
   of equal length only when the part does not give everything back. */
static void
repeat_test(const char* name, void (*run)(void), int repeats)
{
	const unsigned int kStretch = 3000;	/* ms */
	unsigned long start = jiffies;
	unsigned long frames;
	char text[80];
	long blocks;
	int stretch, count, i;

	/* the first time makes what stays for good, and shows how long it takes */
	run();
	count = kStretch / (jiffies_to_msecs(jiffies - start) + 1);
	count = clamp(count, 2, repeats);

	for (stretch = 0; stretch <= 3; stretch++) {
		for (i = 0; stretch > 0 && i < count; i++)
			run();
		/* test_fence_groups() ends before the work of its arrays has run, and
		   that work gives the array to RCU */
		flush_workqueue(system_highpri_wq);
		rcu_barrier();
		if (stretch == 0) {
			blocks = host_allocations();
			frames = host_frames_used();
		}
		if (host_allocations() > blocks || host_frames_used() > frames) {
			pr_info("%s, %d times: from %ld blocks and %lu pages to %ld and %lu\n",
				name, stretch * count, blocks, frames, host_allocations(),
				host_frames_used());
			host_fail("a part leaves memory behind");
		}
		host_empty_heap();
		snprintf(text, sizeof(text), "again: %s, %d times", name,
			stretch * count);
		host_note_memory(stretch, text);
	}
}


void
layer_start(void)
{
	CHECK(lx_workqueue_init() == 0);
	CHECK(lx_memory_init() == 0);
	CHECK(lx_files_init() == 0);
}


void
layer_end(void)
{
	lx_files_exit();
	rcu_barrier();
	lx_memory_exit();
	start_rcu_row();
	lx_rcu_exit();
	check_rcu_row();
	lx_workqueue_exit();
	lx_timer_exit();
}


void
layer_buffers(bool all, int rounds)
{
	int round;

	for (round = 1; round <= rounds; round++) {
		if (all)
			test_mmap();
		else
			test_mmap_often();
		rcu_barrier();
		host_empty_heap();
		host_note_memory(round, all ? "mark: all tests with buffers"
			: "mark: buffers come and go");
	}
}


/* With repeats, each part also runs on its own, up to three times that often. */
void
layer_test(int seconds, int rounds, int repeats)
{
	int round, i;
	const struct {
		const char* name;
		void (*run)(void);
	} kTests[] = {
		{ "small headers", test_base },
		{ "memory and pages", test_memory },
		{ "scatter lists", test_scatterlist },
		{ "trees", test_tree },
		{ "bits, text and lists", test_names },
		{ "names for amdgpu", test_amd_names },
		{ "calculating", test_calculating },
		{ "tables", test_xarray },
#ifdef R5_WITH_LINUX
		{ "Linux's own drm_mm.c", test_linux },
		{ "what goes with a card", test_drm_device },
		{ "Linux's own drm_vma_manager.c", test_vma_manager },
#endif
		{ "locks", test_locks },
		{ "waiting", test_waiting },
		{ "timers and work", test_timers_and_work },
		{ "RCU", test_rcu },
		{ "what a driver counts on", test_promises },
		{ "tables with readers", test_xarray_readers },
		{ "fences", test_fence },
		{ "groups of fences", test_fence_groups },
#ifdef TEST_IN_KERNEL
		{ "devices", test_devices },
		{ "the card of QEMU", test_qemu_card },
#else
		{ "a card", test_card },
		{ "R5's shell and its programs", test_shell },
#endif
		{ "a program's memory", test_user_memory },
		{ "files", test_files },
		{ "numbers for files", test_file_numbers },
		{ "pages of files", test_file_pages },
		{ "pages of files, many threads", test_file_pages_crowd },
		{ "firmware", test_firmware },
		{ "buffers in a program's memory", test_mmap },
		{ "buffers that come and go", test_mmap_often },
		{ "lists of what may go", test_lru },
#ifdef R5_WITH_LINUX
		{ "sharing, on Linux's own dma-resv.c", test_share },
		{ "a driver on Linux's own DRM core", test_drm_core },
		{ "a card's memory, on Linux's own buddy.c", test_buddy },
		{ "a card with memory of its own, on Linux's own TTM", test_ttm },
		{ "i915 without a screen", test_no_screen },
#endif
	};

	layer_start();
	for (round = 1; round <= rounds; round++) {
		pr_info("round %d\n", round);
		host_note_memory(round, "the start");
		for (i = 0; i < ARRAY_SIZE(kTests); i++) {
			pr_info("%s\n", kTests[i].name);
			kTests[i].run();
			host_note_memory(round, kTests[i].name);
		}
		pr_info("all at once\n");
		test_crowd(DIV_ROUND_UP(seconds, rounds));
		/* what waits for its readers to finish goes, too */
		rcu_barrier();
		host_note_memory(round, "all at once");
	}
	for (i = 0; repeats > 0 && i < ARRAY_SIZE(kTests); i++)
		repeat_test(kTests[i].name, kTests[i].run, repeats);

	/* the program gets only one */
	pr_info("a signal\n");
	test_signal();
	test_signal_and_locks();
	layer_end();
}

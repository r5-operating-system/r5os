/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The threads behind r5_irq.h.
 */


#include <lx/haiku.h>

struct interrupt {
	struct list_head link;
	unsigned int irq;
	irq_handler_t handler;
	irq_handler_t slow;
	void* data;
	const char* name;
	void* hook;
	void* event;
	struct task_struct* thread;
	struct kref users;		/* the list, and who waits */
	struct wait_queue_head changed;
	/* how many came, and how many of those the handler has seen */
	unsigned long arrived;
	unsigned long seen;
	int disabled;
	bool running;
	bool stop;
};

static LIST_HEAD(sInterrupts);
static DEFINE_MUTEX(sInterruptsLock);


/* The caller is the handler of an interrupt from here to lx_interrupt_end(). */
void
lx_interrupt_begin(struct lx_after_interrupt* after)
{
	WARN_ON(current->lx_after != NULL);
	after->count = 0;
	current->lx_after = after;
	rcu_read_lock();	/* as on Linux */
}


void
lx_interrupt_end(void)
{
	struct lx_after_interrupt* after = current->lx_after;
	int i;

	rcu_read_unlock();
	current->lx_after = NULL;
	for (i = 0; i < after->count; i++)
		after->items[i].run(after->items[i].what);
}


/* true: the caller is such a handler, and run() is called when that is done */
bool
lx_after_interrupt(void (*run)(void* what), void* what)
{
	struct lx_after_interrupt* after = current->lx_after;
	int i;

	if (after == NULL)
		return false;
	for (i = 0; i < after->count; i++) {
		if (after->items[i].what == what)
			return true;
	}
	if (WARN_ON_ONCE(after->count == ARRAY_SIZE(after->items)))
		return false;
	after->items[after->count].run = run;
	after->items[after->count].what = what;
	after->count++;
	return true;
}


/* in the interrupt: no lock and no code of Linux */
static void
interrupt_arrived(void* data)
{
	struct interrupt* interrupt = data;

	__atomic_add_fetch(&interrupt->arrived, 1, __ATOMIC_SEQ_CST);
	lx_haiku_event_signal(interrupt->event);
}


static inline unsigned long
arrived(struct interrupt* interrupt)
{
	return __atomic_load_n(&interrupt->arrived, __ATOMIC_SEQ_CST);
}


static int
interrupt_thread(void* data)
{
	struct interrupt* interrupt = data;
	struct lx_after_interrupt after;

	for (;;) {
		lx_haiku_event_wait(interrupt->event, -1);
		if (READ_ONCE(interrupt->stop))
			return 0;
		/*	"running" first, then a look at "disabled"; disable_irq() does it
			the other way around, so one of the two sees the other */
		__atomic_store_n(&interrupt->running, true, __ATOMIC_SEQ_CST);
		if (__atomic_load_n(&interrupt->disabled, __ATOMIC_SEQ_CST) == 0) {
			unsigned long now = arrived(interrupt);
			irqreturn_t result = IRQ_NONE;

			if (now != interrupt->seen) {
				lx_interrupt_begin(&after);
				result = interrupt->handler != NULL
					? interrupt->handler(interrupt->irq, interrupt->data)
					: IRQ_WAKE_THREAD;
				lx_interrupt_end();
			}
			if (result == IRQ_WAKE_THREAD && interrupt->slow != NULL)
				interrupt->slow(interrupt->irq, interrupt->data);
			WRITE_ONCE(interrupt->seen, now);
		}
		__atomic_store_n(&interrupt->running, false, __ATOMIC_SEQ_CST);
		wake_up_all(&interrupt->changed);
	}
}


static void
free_interrupt(struct kref* users)
{
	struct interrupt* interrupt = container_of(users, struct interrupt, users);

	lx_haiku_event_delete(interrupt->event);
	kfree(interrupt);
}


/* data NULL: any handler of that interrupt */
static struct interrupt*
get_interrupt(unsigned int irq, void* data, bool remove)
{
	struct interrupt* interrupt;
	struct interrupt* found = NULL;

	mutex_lock(&sInterruptsLock);
	list_for_each_entry(interrupt, &sInterrupts, link) {
		// cppcheck-suppress uninitvar ; the loop sets "interrupt"
		if (interrupt->irq == irq
				&& (data == NULL || interrupt->data == data)) {
			found = interrupt;
			break;
		}
	}
	if (found != NULL && remove)
		list_del(&found->link);
	else if (found != NULL)
		kref_get(&found->users);
	mutex_unlock(&sInterruptsLock);
	return found;
}


static void
stop_interrupt(struct interrupt* interrupt)
{
	WRITE_ONCE(interrupt->stop, true);
	lx_haiku_event_signal(interrupt->event);
	kthread_stop(interrupt->thread);
	wake_up_all(&interrupt->changed);
	/* enable_irq() on another thread may still signal the event */
	kref_put(&interrupt->users, free_interrupt);
}


int
request_threaded_irq(unsigned int irq, irq_handler_t handler,
	irq_handler_t slow, unsigned long flags, const char* name, void* data)
{
	struct interrupt* interrupt;
	struct task_struct* thread;

	if (handler == NULL && slow == NULL)
		return -EINVAL;
	if (!lx_pci_irq_is_message(irq)) {
		pr_err("%s: interrupt %u is not a message of the card\n", name, irq);
		return -EOPNOTSUPP;
	}
	interrupt = kzalloc(sizeof(struct interrupt), GFP_KERNEL);
	if (interrupt == NULL)
		return -ENOMEM;
	interrupt->irq = irq;
	interrupt->handler = handler;
	interrupt->slow = slow;
	interrupt->data = data;
	interrupt->name = name;
	kref_init(&interrupt->users);
	init_waitqueue_head(&interrupt->changed);
	interrupt->event = lx_haiku_event_create();
	if (interrupt->event == NULL) {
		kfree(interrupt);
		return -ENOMEM;
	}
	thread = kthread_create(interrupt_thread, interrupt, "irq %u %s", irq, name);
	if (IS_ERR(thread)) {
		lx_haiku_event_delete(interrupt->event);
		kfree(interrupt);
		return PTR_ERR(thread);
	}
	interrupt->thread = thread;
	lx_haiku_set_priority(thread->pid, LX_HAIKU_PRIORITY_REALTIME);
	wake_up_process(thread);

	/* in the list before the first one can come: the handler may ask for it */
	mutex_lock(&sInterruptsLock);
	list_add_tail(&interrupt->link, &sInterrupts);
	mutex_unlock(&sInterruptsLock);
	interrupt->hook = lx_haiku_install_interrupt(irq, interrupt_arrived,
		interrupt);
	if (interrupt->hook == NULL) {
		/* this one, and not another with the same number and data */
		mutex_lock(&sInterruptsLock);
		list_del(&interrupt->link);
		mutex_unlock(&sInterruptsLock);
		stop_interrupt(interrupt);
		return -EBUSY;
	}
	return 0;
}


const void*
free_irq(unsigned int irq, void* data)
{
	struct interrupt* interrupt = get_interrupt(irq, data, true);
	const char* name;

	if (WARN_ON(interrupt == NULL))
		return NULL;
	name = interrupt->name;
	/* Haiku waits until its handler is not running any more */
	lx_haiku_remove_interrupt(interrupt->hook);
	stop_interrupt(interrupt);
	return name;
}


void
synchronize_irq(unsigned int irq)
{
	struct interrupt* interrupt = get_interrupt(irq, NULL, false);
	unsigned long until;

	if (interrupt == NULL)
		return;
	/*	An interrupt that came but whose thread has not started yet counts too:
		on Linux its handler would have run by now. */
	until = arrived(interrupt);
	if (interrupt->thread != current) {
		wait_event(interrupt->changed, READ_ONCE(interrupt->stop)
			|| (!__atomic_load_n(&interrupt->running, __ATOMIC_SEQ_CST)
				&& ((long)(READ_ONCE(interrupt->seen) - until) >= 0
					|| READ_ONCE(interrupt->disabled) != 0)));
	}
	kref_put(&interrupt->users, free_interrupt);
}


void
disable_irq_nosync(unsigned int irq)
{
	struct interrupt* interrupt = get_interrupt(irq, NULL, false);

	if (interrupt == NULL)
		return;
	__atomic_add_fetch(&interrupt->disabled, 1, __ATOMIC_SEQ_CST);
	kref_put(&interrupt->users, free_interrupt);
}


void
disable_irq(unsigned int irq)
{
	disable_irq_nosync(irq);
	synchronize_irq(irq);
}


void
enable_irq(unsigned int irq)
{
	struct interrupt* interrupt = get_interrupt(irq, NULL, false);
	int left;

	if (interrupt == NULL)
		return;
	left = __atomic_sub_fetch(&interrupt->disabled, 1, __ATOMIC_SEQ_CST);
	if (WARN_ON(left < 0))
		__atomic_add_fetch(&interrupt->disabled, 1, __ATOMIC_SEQ_CST);
	else if (left == 0)
		lx_haiku_event_signal(interrupt->event);
	kref_put(&interrupt->users, free_interrupt);
}

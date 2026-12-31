/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915's i915_irq.c as it is, with R5's way to an interrupt. The card has one
 * interrupt, and R5's driver of the screen has it (docs/design/GPU-LINUX-CORE.md,
 * section 5). So i915 does not ask for it and does not touch the master register
 * or that of the screen: it only sets up the banks of the engines, and its own
 * handler of those runs in a thread here.
 */


#include "i915_irq.h"

/*	What is written below gets another name in i915_irq.c. That file uses some of
	these itself, for the interrupts of the screen. */
#define OTHER_NAME(type, name) \
	static __maybe_unused type linux_##name(struct drm_i915_private* card)
OTHER_NAME(void, irq_fini);
OTHER_NAME(int, irq_install);
OTHER_NAME(void, irq_uninstall);
OTHER_NAME(void, irq_suspend);
OTHER_NAME(void, irq_resume);
OTHER_NAME(void, synchronize_irq);
OTHER_NAME(void, synchronize_hardirq);

#define intel_irq_fini				linux_irq_fini
#define intel_irq_install			linux_irq_install
#define intel_irq_uninstall			linux_irq_uninstall
#define intel_irq_suspend			linux_irq_suspend
#define intel_irq_resume			linux_irq_resume
#define intel_synchronize_irq		linux_synchronize_irq
#define intel_synchronize_hardirq	linux_synchronize_hardirq

#include "i915_irq.c"

#undef intel_irq_fini
#undef intel_irq_install
#undef intel_irq_uninstall
#undef intel_irq_suspend
#undef intel_irq_resume
#undef intel_synchronize_irq
#undef intel_synchronize_hardirq

#include <lx/haiku.h>

#include "r5_i915.h"
#include "r5_i915_private.h"


/* there is one card, so there is one of this */
static struct {
	void* event;
	struct task_struct* thread;
	struct wait_queue_head seen;
	unsigned int master;		/* what came and was not looked at yet */
	unsigned long came;			/* how many */
	unsigned long done;
	bool stop;
} sInterrupt;


void
r5_i915_interrupt(uint32_t master)
{
	/* in the interrupt: no lock and no code of Linux */
	__atomic_or_fetch(&sInterrupt.master, master, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&sInterrupt.came, 1, __ATOMIC_SEQ_CST);
	lx_haiku_event_signal(sInterrupt.event);
}


static void
look_at_engines(struct drm_i915_private* card, unsigned int master)
{
	struct lx_after_interrupt after;

	/*	After a reset of the banks there is nothing to look at, as in i915's own
		handlers. */
	if (!intel_irqs_enabled(card))
		return;
	/* what it asks for begins when it has cleared the banks (r5_irq.h) */
	lx_interrupt_begin(&after);
	/* on a Meteor Lake it finds the second part of the card by itself */
	if (GRAPHICS_VER(card) >= 11)
		gen11_gt_irq_handler(to_gt(card), master);
	else
		gen8_gt_irq_handler(to_gt(card), master);
	lx_interrupt_end();
}


static int
interrupt_thread(void* _card)
{
	for (;;) {
		unsigned long came;

		lx_haiku_event_wait(sInterrupt.event, -1);
		while ((came = __atomic_load_n(&sInterrupt.came, __ATOMIC_SEQ_CST))
				!= sInterrupt.done) {
			look_at_engines(_card, __atomic_exchange_n(&sInterrupt.master, 0,
				__ATOMIC_SEQ_CST));
			/* only one can be on its way: the master is off until here */
			gR5I915Host->interrupts_on(gR5I915Host->cookie);
			WRITE_ONCE(sInterrupt.done, came);
			wake_up_all(&sInterrupt.seen);
		}
		if (READ_ONCE(sInterrupt.stop))
			return 0;
	}
}


static void
reset_banks(struct drm_i915_private* card)
{
	struct intel_gt* part;
	unsigned int i;

	if (GRAPHICS_VER(card) < 11) {
		gen8_gt_irq_reset(to_gt(card));
		return;
	}
	for_each_gt(part, card, i)
		gen11_gt_irq_reset(part);
}


static void
set_up_banks(struct drm_i915_private* card)
{
	struct intel_gt* part;
	unsigned int i;

	if (GRAPHICS_VER(card) < 11) {
		gen8_gt_irq_postinstall(to_gt(card));
		return;
	}
	for_each_gt(part, card, i)
		gen11_gt_irq_postinstall(part);
}


/*	i915 makes a queue for the third small processor of a Meteor Lake (GSC) before it
	looks for its firmware, and forgets the queue when there is none. R5 gives none
	(start_card() in r5_i915.c). The queue has a thread, and that one may not outlive
	the add-on that has its code. This is where every stop comes by, and every start
	that fails after the queue was made (i915_driver_late_release()). */
void
intel_irq_fini(struct drm_i915_private* card)
{
	struct intel_gt* part;
	unsigned int i;

	for_each_gt(part, card, i) {
		struct intel_gsc_uc* small = &part->uc.gsc;

		if (small->wq != NULL)
			destroy_workqueue(small->wq);
		small->wq = NULL;
	}
	linux_irq_fini(card);
}


int
intel_irq_install(struct drm_i915_private* card)
{
	struct task_struct* thread;
	/* the first call into R5 when the card's memory is known */
	int status = r5_i915_leave_stolen(card);

	if (status != 0)
		return status;
	memset(&sInterrupt, 0, sizeof(sInterrupt));
	init_waitqueue_head(&sInterrupt.seen);
	sInterrupt.event = lx_haiku_event_create();
	if (sInterrupt.event == NULL) {
		r5_i915_return_stolen();
		return -ENOMEM;
	}
	thread = kthread_create(interrupt_thread, card, "i915 interrupts");
	if (IS_ERR(thread)) {
		r5_i915_return_stolen();
		lx_haiku_event_delete(sInterrupt.event);
		return PTR_ERR(thread);
	}
	sInterrupt.thread = thread;
	lx_haiku_set_priority(thread->pid, LX_HAIKU_PRIORITY_REALTIME);
	wake_up_process(thread);

	card->irqs_enabled = true;
	reset_banks(card);
	gR5I915Host->take_interrupts(gR5I915Host->cookie, 1);
	set_up_banks(card);
	return 0;
}


void
intel_irq_uninstall(struct drm_i915_private* card)
{
	reset_banks(card);
	gR5I915Host->take_interrupts(gR5I915Host->cookie, 0);
	/* the thread first sees to the last one, so the master is on again */
	WRITE_ONCE(sInterrupt.stop, true);
	lx_haiku_event_signal(sInterrupt.event);
	kthread_stop(sInterrupt.thread);
	lx_haiku_event_delete(sInterrupt.event);
	card->irqs_enabled = false;
	r5_i915_return_stolen();
}


void
intel_irq_suspend(struct drm_i915_private* card)
{
	reset_banks(card);
	card->irqs_enabled = false;
	intel_synchronize_irq(card);
}


void
intel_irq_resume(struct drm_i915_private* card)
{
	card->irqs_enabled = true;
	reset_banks(card);
	set_up_banks(card);
}


/*	What came before this call has been looked at when it returns. */
void
intel_synchronize_irq(struct drm_i915_private* card)
{
	unsigned long came = __atomic_load_n(&sInterrupt.came, __ATOMIC_SEQ_CST);

	if (sInterrupt.thread == current)
		return;
	wait_event(sInterrupt.seen, (long)(READ_ONCE(sInterrupt.done) - came) >= 0);
}


void
intel_synchronize_hardirq(struct drm_i915_private* card)
{
	intel_synchronize_irq(card);
}

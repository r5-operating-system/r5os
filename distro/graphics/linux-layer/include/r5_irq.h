/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Interrupts (Linux's interrupt.h). The interrupt itself only counts and
 * wakes a thread; the driver's handler runs in that thread, so it may take
 * the layer's locks. That needs an interrupt that a card sends as a message
 * (MSI). An interrupt over a line keeps coming until the handler has run, and
 * would never let that thread run: it is refused.
 */
#ifndef R5_IRQ_H
#define R5_IRQ_H


typedef enum irqreturn {
	IRQ_NONE = 0,
	IRQ_HANDLED = 1,
	IRQ_WAKE_THREAD = 2,
} irqreturn_t;

#define IRQ_RETVAL(handled)	((handled) ? IRQ_HANDLED : IRQ_NONE)
#define IRQF_SHARED		0x0080
#define IRQF_ONESHOT		0x2000

typedef irqreturn_t (*irq_handler_t)(int irq, void* data);

int request_threaded_irq(unsigned int irq, irq_handler_t handler,
	irq_handler_t slow, unsigned long flags, const char* name, void* data);
/* after it the handler does not run and will not run; gives the name */
const void* free_irq(unsigned int irq, void* data);
/* until the handler has seen every interrupt that came before the call */
void synchronize_irq(unsigned int irq);
/* each one needs an enable_irq(); what came in between is handled then */
void disable_irq_nosync(unsigned int irq);
void disable_irq(unsigned int irq);
void enable_irq(unsigned int irq);

/*	On Linux a tasklet or irq_work that a handler asks for begins after that
	handler, on the same processor. A handler counts on it: i915's clears what it
	has read of the interrupt after it asked, so what a tasklet causes before that
	is lost. Here they run in threads of their own, so between these two calls such
	a request only waits in the list. */
struct lx_after_interrupt {
	int count;
	struct {
		void (*run)(void* what);
		void* what;
	} items[64];
};
void lx_interrupt_begin(struct lx_after_interrupt* after);
void lx_interrupt_end(void);

#define request_irq(irq, handler, flags, name, data) \
	request_threaded_irq(irq, handler, NULL, flags, name, data)
#define synchronize_hardirq(irq)	({ synchronize_irq(irq); true; })


#endif	/* R5_IRQ_H */

/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Starts and stops the layer, for a driver; see r5_layer_haiku.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>


int lx_workqueue_init(void);
void lx_workqueue_exit(void);
void lx_timer_exit(void);
void lx_rcu_exit(void);


/* the order in which each part does without the ones that are gone */
static void
stop_queues(void)
{
	lx_rcu_exit();
	lx_workqueue_exit();
	lx_timer_exit();
}


int
lx_layer_start(void)
{
	int status = lx_task_enter();

	if (status == 0)
		status = lx_workqueue_init();
	if (status != 0)
		return status;
	status = lx_memory_init();
	if (status != 0) {
		stop_queues();
		return status;
	}
	status = lx_files_init();
	if (status != 0) {
		lx_memory_exit();
		stop_queues();
	}
	return status;
}


void
lx_layer_stop(void)
{
	lx_task_enter_wait();
	lx_files_exit();
	rcu_barrier();
	lx_memory_exit();
	stop_queues();
}

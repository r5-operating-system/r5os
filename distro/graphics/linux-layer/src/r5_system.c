/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a driver asks of the system around it; see r5_system.h.
 */


#include <r5_linux.h>
#include <r5_layer_haiku.h>


const char power_group_name[] = "power";


bool
lx_may_administer(void)
{
	return lx_haiku_is_root() != 0;
}


static bool
is_hexadecimal(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
		|| (c >= 'A' && c <= 'F');
}


bool
uuid_is_valid(const char* text)
{
	int i;

	for (i = 0; i < UUID_STRING_LEN; i++) {
		bool dash = i == 8 || i == 13 || i == 18 || i == 23;

		if (dash ? text[i] != '-' : !is_hexadecimal(text[i]))
			return false;
	}
	return true;
}


/* #pragma mark - not too many messages */


void
ratelimit_state_init(struct ratelimit_state* state, int interval, int burst)
{
	memset(state, 0, sizeof(*state));
	raw_spin_lock_init(&state->lock);
	state->interval = interval;
	state->burst = burst;
}


bool
___ratelimit(struct ratelimit_state* state, const char* function)
{
	unsigned long flags;
	int missed = 0;
	bool allowed;

	if (state->interval <= 0)
		return true;

	raw_spin_lock_irqsave(&state->lock, flags);
	/* also the first time; 0 is a tick like any other */
	if ((state->printed == 0 && state->missed == 0)
		|| time_after_eq(jiffies, state->begin + state->interval)) {
		state->begin = jiffies;
		state->printed = 0;
		if ((state->flags & RATELIMIT_MSG_ON_RELEASE) == 0) {
			missed = state->missed;
			state->missed = 0;
		}
	}
	allowed = state->printed < state->burst;
	if (allowed)
		state->printed++;
	else
		state->missed++;
	raw_spin_unlock_irqrestore(&state->lock, flags);

	if (missed > 0)
		pr_warn("%s: %d messages left out\n", function, missed);
	return allowed;
}


int
ratelimit_state_get_miss(struct ratelimit_state* state)
{
	unsigned long flags;
	int missed;

	raw_spin_lock_irqsave(&state->lock, flags);
	missed = state->missed;
	state->missed = 0;
	raw_spin_unlock_irqrestore(&state->lock, flags);
	return missed;
}


/* #pragma mark - who wants to be told */


int
atomic_notifier_chain_register(struct atomic_notifier_head* chain,
	struct notifier_block* block)
{
	struct notifier_block** place = &chain->head;
	unsigned long flags;

	spin_lock_irqsave(&chain->lock, flags);
	while (*place != NULL && (*place)->priority >= block->priority) {
		if (*place == block) {
			spin_unlock_irqrestore(&chain->lock, flags);
			return -EEXIST;
		}
		place = &(*place)->next;
	}
	block->next = *place;
	rcu_assign_pointer(*place, block);
	spin_unlock_irqrestore(&chain->lock, flags);
	return 0;
}


int
atomic_notifier_chain_unregister(struct atomic_notifier_head* chain,
	struct notifier_block* block)
{
	struct notifier_block** place = &chain->head;
	unsigned long flags;

	spin_lock_irqsave(&chain->lock, flags);
	while (*place != NULL && *place != block)
		place = &(*place)->next;
	if (*place == NULL) {
		spin_unlock_irqrestore(&chain->lock, flags);
		return -ENOENT;
	}
	WRITE_ONCE(*place, block->next);
	spin_unlock_irqrestore(&chain->lock, flags);
	synchronize_rcu();
	return 0;
}


int
atomic_notifier_call_chain(struct atomic_notifier_head* chain,
	unsigned long what, void* data)
{
	struct notifier_block* block;
	int result = NOTIFY_DONE;

	rcu_read_lock();
	block = rcu_dereference(chain->head);
	while (block != NULL) {
		/* the block can be taken away during its own call */
		struct notifier_block* next = rcu_dereference(block->next);

		result = block->notifier_call(block, what, data);
		if ((result & NOTIFY_STOP_MASK) != 0)
			break;
		block = next;
	}
	rcu_read_unlock();
	return result;
}

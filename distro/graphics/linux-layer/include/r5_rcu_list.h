/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Lists that are read without the lock (linux/rculist.h), and the end of a
 * reference that also takes a lock (linux/spinlock.h).
 *
 * Who changes a list still has its lock. A reader sees an entry only when it
 * is complete, and after an entry was removed the reader can go on from it, so
 * its memory stays until synchronize_rcu(). Only "next" may be followed.
 */
#ifndef R5_RCU_LIST_H
#define R5_RCU_LIST_H


static inline void
__r5_list_link_rcu(struct list_head* entry, struct list_head* before,
	struct list_head* after)
{
	/* one that was in the list before may still have a reader */
	WRITE_ONCE(entry->next, after);
	WRITE_ONCE(entry->prev, before);
	smp_store_release(&before->next, entry);
	WRITE_ONCE(after->prev, entry);
}


static inline void
list_add_rcu(struct list_head* entry, struct list_head* head)
{
	__r5_list_link_rcu(entry, head, head->next);
}


static inline void
list_add_tail_rcu(struct list_head* entry, struct list_head* head)
{
	__r5_list_link_rcu(entry, head->prev, head);
}


static inline void
list_del_rcu(struct list_head* entry)
{
	__r5_list_unlink(entry);
	WRITE_ONCE(entry->prev, LIST_POISON2);
}


#define __r5_next_rcu(at, type, member) \
	list_entry(READ_ONCE((at)->next), type, member)
#define list_for_each_rcu(at, head) \
	for (at = READ_ONCE((head)->next); at != (head); at = READ_ONCE(at->next))
/* the arguments after "member" say which lock would do as well */
#define list_for_each_entry_rcu(at, head, member, ...) \
	for (at = __r5_next_rcu(head, __typeof__(*at), member); \
		&at->member != (head); \
		at = __r5_next_rcu(&at->member, __typeof__(*at), member))
#define list_for_each_entry_lockless(at, head, member) \
	list_for_each_entry_rcu(at, head, member)

#define init_rcu_head(head)	((void)(head))
#define destroy_rcu_head(head)	((void)(head))


static inline bool
__r5_dec_and_lock(atomic_t* count, spinlock_t* lock)
{
	/* only the last one needs the lock */
	if (atomic_add_unless(count, -1, 1))
		return false;
	spin_lock(lock);
	if (atomic_dec_and_test(count))
		return true;
	spin_unlock(lock);
	return false;
}


/* true with the lock held when this was the last one */
#define atomic_dec_and_lock(count, lock)	__r5_dec_and_lock(count, lock)
#define atomic_dec_and_lock_irqsave(count, lock, flags) \
	((flags) = 0, __r5_dec_and_lock(count, lock))
#define refcount_dec_and_lock_irqsave(count, lock, flags) \
	(*(flags) = 0, __r5_dec_and_lock(&(count)->refs, lock))
#define raw_spin_trylock_irqsave(lock, flags)	spin_trylock_irqsave(lock, flags)


#endif	/* R5_RCU_LIST_H */

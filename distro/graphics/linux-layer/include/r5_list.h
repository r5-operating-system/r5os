/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Lists, for r5_linux.h.
 */
#ifndef R5_LIST_H
#define R5_LIST_H


/* #pragma mark - lists */

/*	A ring through the members themselves. The head is a member that belongs
	to no entry; an empty ring points at itself. */

struct list_head {
	struct list_head* next;
	struct list_head* prev;
};

#define LIST_HEAD_INIT(name)	{ &(name), &(name) }
#define LIST_HEAD(name)		struct list_head name = LIST_HEAD_INIT(name)
/* where a removed entry points: a use of it faults at once (not canonical) */
#define LIST_POISON1		((struct list_head*)0xdead000000000100ul)
#define LIST_POISON2		((struct list_head*)0xdead000000000122ul)


static inline void
INIT_LIST_HEAD(struct list_head* head)
{
	WRITE_ONCE(head->next, head);
	WRITE_ONCE(head->prev, head);
}


/*	i915 looks at both sides of an entry without the lock that its writer has. */
static inline void
__r5_list_link(struct list_head* entry, struct list_head* before,
	struct list_head* after)
{
	WRITE_ONCE(after->prev, entry);
	WRITE_ONCE(entry->next, after);
	WRITE_ONCE(entry->prev, before);
	WRITE_ONCE(before->next, entry);
}


static inline void
__r5_list_unlink(struct list_head* entry)
{
	WRITE_ONCE(entry->next->prev, entry->prev);
	WRITE_ONCE(entry->prev->next, entry->next);
}


static inline void
list_add(struct list_head* entry, struct list_head* head)
{
	__r5_list_link(entry, head, head->next);
}


static inline void
list_add_tail(struct list_head* entry, struct list_head* head)
{
	__r5_list_link(entry, head->prev, head);
}


static inline void
list_del(struct list_head* entry)
{
	__r5_list_unlink(entry);
	WRITE_ONCE(entry->next, LIST_POISON1);
	WRITE_ONCE(entry->prev, LIST_POISON2);
}


/* the entry still points at its neighbours, for who puts it back */
#define __list_del_entry(entry)	__r5_list_unlink(entry)


static inline void
list_del_init(struct list_head* entry)
{
	__r5_list_unlink(entry);
	INIT_LIST_HEAD(entry);
}


/*	The pair for a reader without the lock: when list_empty_careful() says
	true, everything the remover did before is visible to the reader, and the
	remover does not touch the entry any more. So next is written last. */
static inline void
list_del_init_careful(struct list_head* entry)
{
	__r5_list_unlink(entry);
	WRITE_ONCE(entry->prev, entry);
	__atomic_store_n(&entry->next, entry, __ATOMIC_RELEASE);
}


static inline bool
list_empty(const struct list_head* head)
{
	return READ_ONCE(head->next) == head;
}


static inline bool
list_empty_careful(const struct list_head* head)
{
	struct list_head* next = __atomic_load_n(&head->next, __ATOMIC_ACQUIRE);
	return next == head && next == READ_ONCE(head->prev);
}


/* the new head takes the place of the old one */
static inline void
list_replace(struct list_head* old, struct list_head* head)
{
	WRITE_ONCE(head->next, old->next);
	WRITE_ONCE(head->next->prev, head);
	/* in this order an empty list gives an empty list */
	WRITE_ONCE(head->prev, old->prev);
	WRITE_ONCE(head->prev->next, head);
}


static inline void
list_replace_init(struct list_head* old, struct list_head* head)
{
	list_replace(old, head);
	INIT_LIST_HEAD(old);
}


static inline void
list_move(struct list_head* entry, struct list_head* head)
{
	__r5_list_unlink(entry);
	list_add(entry, head);
}


static inline void
list_move_tail(struct list_head* entry, struct list_head* head)
{
	__r5_list_unlink(entry);
	list_add_tail(entry, head);
}


static inline void
list_splice_init(struct list_head* list, struct list_head* head)
{
	if (list_empty(list))
		return;
	WRITE_ONCE(list->next->prev, head);
	WRITE_ONCE(list->prev->next, head->next);
	WRITE_ONCE(head->next->prev, list->prev);
	WRITE_ONCE(head->next, list->next);
	INIT_LIST_HEAD(list);
}


/* puts them behind "head", or before it; the list itself is then of no use */
static inline void
list_splice(struct list_head* list, struct list_head* head)
{
	struct list_head copy = LIST_HEAD_INIT(copy);

	if (list_empty(list))
		return;
	list_replace(list, &copy);
	list_splice_init(&copy, head);
}


#define list_splice_tail(list, head)	list_splice(list, (head)->prev)
/* makes it the first; the head goes in front of it */
#define list_rotate_to_front(entry, head)	list_move_tail(head, entry)


/* to "first" goes what comes before "entry", which stays in "head" */
static inline void
list_cut_before(struct list_head* first, struct list_head* head,
	struct list_head* entry)
{
	INIT_LIST_HEAD(first);
	if (head->next == entry)
		return;
	WRITE_ONCE(first->next, head->next);
	WRITE_ONCE(first->next->prev, first);
	WRITE_ONCE(first->prev, entry->prev);
	WRITE_ONCE(first->prev->next, first);
	WRITE_ONCE(head->next, entry);
	WRITE_ONCE(entry->prev, head);
}


#define list_splice_tail_init(list, head)	list_splice_init(list, (head)->prev)


/* "first" up to and including "last", which are in one list, before "head" */
static inline void
list_bulk_move_tail(struct list_head* head, struct list_head* first,
	struct list_head* last)
{
	WRITE_ONCE(first->prev->next, last->next);
	WRITE_ONCE(last->next->prev, first->prev);

	WRITE_ONCE(head->prev->next, first);
	WRITE_ONCE(first->prev, head->prev);
	WRITE_ONCE(last->next, head);
	WRITE_ONCE(head->prev, last);
}


#define list_is_first(entry, head)	((entry)->prev == (head))
#define list_is_last(entry, head)	((entry)->next == (head))
#define list_is_head(entry, head)	((entry) == (head))
#define list_is_singular(head) \
	(!list_empty(head) && (head)->next == (head)->prev)
#define list_for_each(at, head) \
	for (at = (head)->next; at != (head); at = at->next)
#define list_for_each_prev(at, head) \
	for (at = (head)->prev; at != (head); at = at->prev)
#define list_for_each_prev_safe(at, before, head) \
	for (at = (head)->prev, before = at->prev; at != (head); \
		at = before, before = at->prev)
#define list_for_each_safe(at, after, head) \
	for (at = (head)->next, after = at->next; at != (head); \
		at = after, after = at->next)


static inline size_t
list_count_nodes(struct list_head* head)
{
	struct list_head* at;
	size_t count = 0;

	list_for_each(at, head)
		count++;
	return count;
}


/* more than 0 when a comes after b; the same ones stay in their order */
void list_sort(void* data, struct list_head* head,
	int (*compare)(void* data, const struct list_head* a,
		const struct list_head* b));

/* a loop that leaves some out, and may have an "else" after it */
#define for_each_if(condition)	if (!(condition)) { } else

#define list_entry(pointer, type, member)	container_of(pointer, type, member)
#define list_first_entry(head, type, member) \
	list_entry((head)->next, type, member)
#define list_first_entry_or_null(head, type, member) \
	(list_empty(head) ? NULL : list_first_entry(head, type, member))
#define list_last_entry(head, type, member) \
	list_entry((head)->prev, type, member)
#define list_last_entry_or_null(head, type, member) \
	(list_empty(head) ? NULL : list_last_entry(head, type, member))
#define list_next_entry(at, member) \
	list_entry((at)->member.next, __typeof__(*(at)), member)
#define list_prev_entry(at, member) \
	list_entry((at)->member.prev, __typeof__(*(at)), member)
#define list_for_each_entry_reverse(at, head, member) \
	for (at = list_last_entry(head, __typeof__(*at), member); \
		&at->member != (head); at = list_prev_entry(at, member))
#define list_for_each_entry(at, head, member) \
	for (at = list_first_entry(head, __typeof__(*at), member); \
		&at->member != (head); at = list_next_entry(at, member))
/* the loop may remove "at" itself, not the one after it */
#define list_for_each_entry_safe(at, after, head, member) \
	for (at = list_first_entry(head, __typeof__(*at), member), \
			after = list_next_entry(at, member); \
		&at->member != (head); \
		at = after, after = list_next_entry(after, member))
#define list_for_each_entry_safe_reverse(at, before, head, member) \
	for (at = list_last_entry(head, __typeof__(*at), member), \
			before = list_prev_entry(at, member); \
		&at->member != (head); \
		at = before, before = list_prev_entry(before, member))
/* after "at", or from it on */
/* the difference in that type, also when it went past the highest number */
#define wrapping_sub(type, a, b)	((type)((type)(a) - (type)(b)))
#define list_for_each_entry_continue(at, head, member) \
	for (at = list_next_entry(at, member); &at->member != (head); \
		at = list_next_entry(at, member))
#define list_for_each_entry_continue_reverse(at, head, member) \
	for (at = list_prev_entry(at, member); &at->member != (head); \
		at = list_prev_entry(at, member))
#define list_for_each_entry_safe_from(at, after, head, member) \
	for (after = list_next_entry(at, member); &at->member != (head); \
		at = after, after = list_next_entry(after, member))
#define list_for_each_entry_from(at, head, member) \
	for (; &at->member != (head); at = list_next_entry(at, member))
#define list_for_each_entry_from_reverse(at, head, member) \
	for (; &at->member != (head); at = list_prev_entry(at, member))
/* in a safe loop, after the lock was let go */
#define list_safe_reset_next(at, after, member) \
	((void)((after) = list_next_entry(at, member)))


/* a list with one link; the rest is in r5_tree.h */
struct llist_node {
	struct llist_node* next;
};


#endif	/* R5_LIST_H */

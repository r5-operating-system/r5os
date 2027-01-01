/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Ordered trees (Linux's rbtree and interval tree), hash tables and the list
 * with one link. The caller walks an ordered tree down itself, links its node
 * and calls rb_insert_color(); the tree only keeps itself in balance.
 */
#ifndef R5_TREE_H
#define R5_TREE_H


struct rb_node {
	/* the parent, with 1 in the lowest bit when this node is black */
	unsigned long lx_parent;
	struct rb_node* rb_left;
	struct rb_node* rb_right;
} __aligned(sizeof(long));

struct rb_root {
	struct rb_node* rb_node;
};

struct rb_root_cached {
	struct rb_root rb_root;
	struct rb_node* rb_leftmost;
};

/*	For a tree whose nodes also know something about all nodes below them,
	such as the highest end. propagate() works that out again from a node up
	to "stop"; copy() gives a node what another one had; rotate() is for a
	node that came to stand above another. */
struct rb_augment_callbacks {
	void (*propagate)(struct rb_node* node, struct rb_node* stop);
	void (*copy)(struct rb_node* old, struct rb_node* node);
	void (*rotate)(struct rb_node* old, struct rb_node* node);
};

#define RB_ROOT			((struct rb_root) { NULL })
#define RB_ROOT_CACHED		((struct rb_root_cached) { { NULL }, NULL })
#define rb_parent(node) \
	((struct rb_node*)(READ_ONCE((node)->lx_parent) & ~3ul))
#define rb_entry(pointer, type, member)	container_of(pointer, type, member)
#define rb_entry_safe(pointer, type, member) ({ \
	__typeof__(pointer) __node = (pointer); \
	__node != NULL ? rb_entry(__node, type, member) : NULL; \
})
#define RB_EMPTY_ROOT(root)	(READ_ONCE((root)->rb_node) == NULL)
/* a node that is in no tree points at itself */
#define RB_CLEAR_NODE(node)	((node)->lx_parent = (unsigned long)(node))
/* read once: rb_next() asks it without the lock of the tree */
#define RB_EMPTY_NODE(node) \
	(READ_ONCE((node)->lx_parent) == (unsigned long)(node))
#define rb_first_cached(root)	((root)->rb_leftmost)

void rb_insert_augmented(struct rb_node* node, struct rb_root* root,
	const struct rb_augment_callbacks* augment);
void rb_erase_augmented(struct rb_node* node, struct rb_root* root,
	const struct rb_augment_callbacks* augment);
struct rb_node* rb_first(const struct rb_root* root);
struct rb_node* rb_last(const struct rb_root* root);
struct rb_node* rb_next(const struct rb_node* node);
struct rb_node* rb_prev(const struct rb_node* node);
struct rb_node* rb_first_postorder(const struct rb_root* root);
struct rb_node* rb_next_postorder(const struct rb_node* node);
void rb_replace_node(struct rb_node* old, struct rb_node* node,
	struct rb_root* root);

#define rb_insert_color(node, root)	rb_insert_augmented(node, root, NULL)
#define rb_erase(node, root)		rb_erase_augmented(node, root, NULL)
#define rb_insert_color_cached(node, root, leftmost) \
	rb_insert_augmented_cached(node, root, leftmost, NULL)
#define rb_erase_cached(node, root)	rb_erase_augmented_cached(node, root, NULL)


static inline void
rb_link_node(struct rb_node* node, struct rb_node* parent,
	struct rb_node** link)
{
	node->lx_parent = (unsigned long)parent;
	node->rb_left = NULL;
	node->rb_right = NULL;
	WRITE_ONCE(*link, node);
}


static inline void
rb_insert_augmented_cached(struct rb_node* node, struct rb_root_cached* root,
	bool leftmost, const struct rb_augment_callbacks* augment)
{
	if (leftmost)
		root->rb_leftmost = node;
	rb_insert_augmented(node, &root->rb_root, augment);
}


/* behind the ones that are not greater; the node when it is now the first */
static inline struct rb_node*
rb_add_cached(struct rb_node* node, struct rb_root_cached* root,
	bool (*less)(struct rb_node*, const struct rb_node*))
{
	struct rb_node** place = &root->rb_root.rb_node;
	struct rb_node* above;
	struct rb_node* last = NULL;
	bool wentRight = false;

	for (above = *place; above != NULL; above = *place) {
		bool before = less(node, above);

		place = before ? &above->rb_left : &above->rb_right;
		wentRight |= !before;
		last = above;
	}
	rb_link_node(node, last, place);
	rb_insert_color_cached(node, root, !wentRight);
	return wentRight ? NULL : node;
}


/* gives the new first node if it was the first one that went */
static inline struct rb_node*
rb_erase_augmented_cached(struct rb_node* node, struct rb_root_cached* root,
	const struct rb_augment_callbacks* augment)
{
	struct rb_node* first = NULL;

	if (root->rb_leftmost == node)
		first = root->rb_leftmost = rb_next(node);
	rb_erase_augmented(node, &root->rb_root, augment);
	return first;
}


/* no caller of the loop may use a node after the next one is taken */
#define rbtree_postorder_for_each_entry_safe(at, after, root, member) \
	for (at = rb_entry_safe(rb_first_postorder(root), __typeof__(*at), \
				member); \
		at != NULL && ({ after = rb_entry_safe( \
				rb_next_postorder(&at->member), __typeof__(*at), member); \
			1; }); \
		at = after)


/*	The callbacks for a tree in which "above" is the highest value of a node
	and all below it. "value" gives the node's own. */
#define RB_DECLARE_CALLBACKS_MAX(_static, name, type, member, number, above, \
		value) \
	static inline bool \
	name##_compute(type* node) \
	{ \
		number highest = value(node); \
		if (node->member.rb_left != NULL) \
			highest = max(highest, \
				rb_entry(node->member.rb_left, type, member)->above); \
		if (node->member.rb_right != NULL) \
			highest = max(highest, \
				rb_entry(node->member.rb_right, type, member)->above); \
		if (node->above == highest) \
			return false; \
		node->above = highest; \
		return true; \
	} \
	static inline void \
	name##_propagate(struct rb_node* node, struct rb_node* stop) \
	{ \
		while (node != stop \
				&& name##_compute(rb_entry(node, type, member))) { \
			node = rb_parent(node); \
		} \
	} \
	static inline void \
	name##_copy(struct rb_node* old, struct rb_node* node) \
	{ \
		rb_entry(node, type, member)->above \
			= rb_entry(old, type, member)->above; \
	} \
	static void \
	name##_rotate(struct rb_node* old, struct rb_node* node) \
	{ \
		name##_copy(old, node); \
		name##_compute(rb_entry(old, type, member)); \
	} \
	_static const struct rb_augment_callbacks name = { \
		name##_propagate, name##_copy, name##_rotate \
	};


/*	A tree of ranges that finds the ones that touch [start, last]: in order of
	their starts, "above" the highest last number below a node. */
#define INTERVAL_TREE_DEFINE(type, member, number, above, START, LAST, \
		_static, name) \
	RB_DECLARE_CALLBACKS_MAX(static, name##_augment, type, member, number, \
		above, LAST) \
	__maybe_unused _static void \
	name##_insert(type* node, struct rb_root_cached* root) \
	{ \
		struct rb_node** link = &root->rb_root.rb_node; \
		struct rb_node* parent = NULL; \
		bool leftmost = true; \
		while (*link != NULL) { \
			type* at = rb_entry(*link, type, member); \
			parent = *link; \
			if (at->above < LAST(node)) \
				at->above = LAST(node); \
			if (START(node) < START(at)) \
				link = &parent->rb_left; \
			else { \
				link = &parent->rb_right; \
				leftmost = false; \
			} \
		} \
		node->above = LAST(node); \
		rb_link_node(&node->member, parent, link); \
		rb_insert_augmented_cached(&node->member, root, leftmost, \
			&name##_augment); \
	} \
	__maybe_unused _static void \
	name##_remove(type* node, struct rb_root_cached* root) \
	{ \
		rb_erase_augmented_cached(&node->member, root, &name##_augment); \
	} \
	/* the first range in or below "at" that touches; at->above >= start */ \
	static inline type* \
	name##_search(type* at, number start, number last) \
	{ \
		for (;;) { \
			struct rb_node* left = at->member.rb_left; \
			struct rb_node* right = at->member.rb_right; \
			if (left != NULL \
					&& rb_entry(left, type, member)->above >= start) { \
				at = rb_entry(left, type, member); \
				continue; \
			} \
			if (START(at) > last) \
				return NULL; \
			if (LAST(at) >= start) \
				return at; \
			if (right == NULL \
					|| rb_entry(right, type, member)->above < start) { \
				return NULL; \
			} \
			at = rb_entry(right, type, member); \
		} \
	} \
	__maybe_unused _static type* \
	name##_iter_first(struct rb_root_cached* root, number start, number last) \
	{ \
		type* top = rb_entry_safe(root->rb_root.rb_node, type, member); \
		if (top == NULL || top->above < start) \
			return NULL; \
		return name##_search(top, start, last); \
	} \
	__maybe_unused _static type* \
	name##_iter_next(type* node, number start, number last) \
	{ \
		struct rb_node* at = &node->member; \
		for (;;) { \
			struct rb_node* parent; \
			if (at->rb_right != NULL \
					&& rb_entry(at->rb_right, type, member)->above \
						>= start) { \
				return name##_search(rb_entry(at->rb_right, type, member), \
					start, last); \
			} \
			while ((parent = rb_parent(at)) != NULL \
					&& parent->rb_right == at) { \
				at = parent; \
			} \
			if (parent == NULL) \
				return NULL; \
			at = parent; \
			node = rb_entry(at, type, member); \
			if (START(node) > last) \
				return NULL; \
			if (LAST(node) >= start) \
				return node; \
		} \
	}


/* #pragma mark - hash tables */

struct hlist_head {
	struct hlist_node* first;
};

struct hlist_node {
	struct hlist_node* next;
	/* the pointer that points here; NULL when the node is in no list */
	struct hlist_node** pprev;
};

#define HLIST_HEAD_INIT		{ .first = NULL }
#define hlist_move_list(from, to) \
	do { \
		(to)->first = (from)->first; \
		if ((to)->first != NULL) \
			(to)->first->pprev = &(to)->first; \
		(from)->first = NULL; \
	} while (0)
#define HLIST_HEAD(name)	struct hlist_head name = HLIST_HEAD_INIT
#define INIT_HLIST_HEAD(head)	((head)->first = NULL)
#define hlist_empty(head)	(READ_ONCE((head)->first) == NULL)
#define hlist_entry(pointer, type, member)	container_of(pointer, type, member)
#define hlist_entry_safe(pointer, type, member)	rb_entry_safe(pointer, type, member)


static inline void
INIT_HLIST_NODE(struct hlist_node* node)
{
	node->next = NULL;
	node->pprev = NULL;
}


static inline bool
hlist_unhashed(const struct hlist_node* node)
{
	return READ_ONCE(node->pprev) == NULL;
}


static inline void
hlist_add_head(struct hlist_node* node, struct hlist_head* head)
{
	node->next = head->first;
	if (head->first != NULL)
		head->first->pprev = &node->next;
	node->pprev = &head->first;
	/* a reader under RCU sees a finished node */
	__atomic_store_n(&head->first, node, __ATOMIC_RELEASE);
}


static inline void
hlist_del_init(struct hlist_node* node)
{
	if (hlist_unhashed(node))
		return;
	WRITE_ONCE(*node->pprev, node->next);
	if (node->next != NULL)
		node->next->pprev = node->pprev;
	INIT_HLIST_NODE(node);
}


/* a reader under RCU may still go on from the node, so "next" stays */
static inline void
hlist_del_rcu(struct hlist_node* node)
{
	WRITE_ONCE(*node->pprev, node->next);
	if (node->next != NULL)
		node->next->pprev = node->pprev;
	node->pprev = (struct hlist_node**)LIST_POISON2;
}


#define hlist_del(node)		hlist_del_rcu(node)
#define hlist_add_head_rcu(node, head)	hlist_add_head(node, head)
#define hlist_for_each_entry(at, head, member) \
	for (at = hlist_entry_safe(READ_ONCE((head)->first), __typeof__(*at), \
			member); at != NULL; \
		at = hlist_entry_safe(READ_ONCE(at->member.next), __typeof__(*at), \
			member))
#define hlist_for_each_entry_rcu(at, head, member, ...) \
	hlist_for_each_entry(at, head, member)
#define hlist_for_each_entry_safe(at, node, head, member) \
	for (at = hlist_entry_safe((head)->first, __typeof__(*at), member); \
		at != NULL && ({ node = at->member.next; 1; }); \
		at = hlist_entry_safe(node, __typeof__(*at), member))

#define DECLARE_HASHTABLE(name, bits)	struct hlist_head name[1 << (bits)]
#define DEFINE_HASHTABLE(name, bits)	struct hlist_head name[1 << (bits)] = {}
#define HASH_SIZE(name)			ARRAY_SIZE(name)
#define HASH_BITS(name)			ilog2(HASH_SIZE(name))
#define hash_init(table)		memset(table, 0, sizeof(table))


static inline u32
hash_64(u64 value, unsigned int bits)
{
	return (value * 0x9e3779b97f4a7c15ull) >> (64 - bits);
}


#define hash_32(value, bits)	hash_64((u32)(value), bits)
#define hash_min(value, bits)	hash_64(value, bits)
#define hash_long(value, bits)	hash_64(value, bits)
#define hash_add(table, node, key) \
	hlist_add_head(node, &(table)[hash_min(key, HASH_BITS(table))])
#define hash_add_rcu(table, node, key)	hash_add(table, node, key)
#define hash_del(node)		hlist_del_init(node)
#define hash_del_rcu(node)	hlist_del_rcu(node)
#define hash_for_each_possible(table, at, member, key) \
	hlist_for_each_entry(at, &(table)[hash_min(key, HASH_BITS(table))], member)
#define hash_for_each_possible_rcu(table, at, member, key, ...) \
	hash_for_each_possible(table, at, member, key)
#define hash_for_each_safe(table, bucket, node, at, member) \
	for (bucket = 0; bucket < HASH_SIZE(table); bucket++) \
		hlist_for_each_entry_safe(at, node, &(table)[bucket], member)


/* #pragma mark - lists with one link */

/*	Any thread may add; whoever takes, takes all. The newest one is first. */

struct llist_head {
	struct llist_node* first;
};

#define LLIST_HEAD(name)	struct llist_head name = { NULL }
#define init_llist_head(head)	((head)->first = NULL)
#define llist_empty(head)	(READ_ONCE((head)->first) == NULL)
#define llist_entry(pointer, type, member)	container_of(pointer, type, member)


/* true when the list was empty */
static inline bool
llist_add_batch(struct llist_node* first, struct llist_node* last,
	struct llist_head* head)
{
	struct llist_node* before = READ_ONCE(head->first);

	do {
		last->next = before;
	} while (!__atomic_compare_exchange_n(&head->first, &before, first, false,
		__ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
	return before == NULL;
}


#define llist_add(node, head) ({ \
	struct llist_node* __added = (node); \
	llist_add_batch(__added, __added, head); \
})
#define llist_del_all(head) \
	({ __atomic_exchange_n(&(head)->first, NULL, __ATOMIC_ACQ_REL); })
#define llist_for_each_safe(at, after, node) \
	for (at = (node); at != NULL && ({ after = at->next; 1; }); at = after)
#define llist_for_each_entry(at, node, member) \
	for (at = rb_entry_safe(node, __typeof__(*at), member); at != NULL; \
		at = rb_entry_safe(at->member.next, __typeof__(*at), member))
#define llist_for_each_entry_safe(at, after, node, member) \
	for (at = rb_entry_safe(node, __typeof__(*at), member); \
		at != NULL && ({ after = rb_entry_safe(at->member.next, \
			__typeof__(*at), member); 1; }); \
		at = after)


#endif	/* R5_TREE_H */

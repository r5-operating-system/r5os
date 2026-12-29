/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The balance of r5_tree.h: a red-black tree. The root is black, a red node
 * has no red child, and every way down has as many black nodes. New nodes are
 * red, and NULL counts as black.
 */


#define BLACK	1ul


static inline bool
is_red(const struct rb_node* node)
{
	return node != NULL && (node->lx_parent & BLACK) == 0;
}


static inline void
set_parent(struct rb_node* node, struct rb_node* parent)
{
	WRITE_ONCE(node->lx_parent,
		(node->lx_parent & BLACK) | (unsigned long)parent);
}


static inline void
set_black(struct rb_node* node)
{
	WRITE_ONCE(node->lx_parent, node->lx_parent | BLACK);
}


static inline void
set_red(struct rb_node* node)
{
	WRITE_ONCE(node->lx_parent, node->lx_parent & ~BLACK);
}


/* "node" takes the place of "old" under its parent */
static void
change_child(struct rb_node* old, struct rb_node* node, struct rb_node* parent,
	struct rb_root* root)
{
	if (parent == NULL)
		WRITE_ONCE(root->rb_node, node);
	else if (parent->rb_left == old)
		WRITE_ONCE(parent->rb_left, node);
	else
		WRITE_ONCE(parent->rb_right, node);
}


/* the right child of "node" comes above it, or the left one */
static void
rotate(struct rb_node* node, bool left, struct rb_root* root,
	const struct rb_augment_callbacks* augment)
{
	struct rb_node* up = left ? node->rb_right : node->rb_left;
	struct rb_node* moved = left ? up->rb_left : up->rb_right;

	change_child(node, up, rb_parent(node), root);
	set_parent(up, rb_parent(node));
	set_parent(node, up);
	if (moved != NULL)
		set_parent(moved, node);
	if (left) {
		WRITE_ONCE(node->rb_right, moved);
		WRITE_ONCE(up->rb_left, node);
	} else {
		WRITE_ONCE(node->rb_left, moved);
		WRITE_ONCE(up->rb_right, node);
	}
	if (augment != NULL)
		augment->rotate(node, up);
}


void
rb_insert_augmented(struct rb_node* node, struct rb_root* root,
	const struct rb_augment_callbacks* augment)
{
	struct rb_node* parent;

	/* only this can be wrong now: the node and its parent are both red */
	while (is_red(parent = rb_parent(node))) {
		struct rb_node* above = rb_parent(parent);
		bool left = above->rb_left == parent;
		struct rb_node* uncle = left ? above->rb_right : above->rb_left;

		if (is_red(uncle)) {
			set_black(parent);
			set_black(uncle);
			set_red(above);
			node = above;
			continue;
		}
		if (node == (left ? parent->rb_right : parent->rb_left)) {
			rotate(parent, left, root, augment);
			parent = node;
		}
		set_black(parent);
		set_red(above);
		rotate(above, !left, root, augment);
		break;
	}
	set_black(root->rb_node);
}


void
rb_erase_augmented(struct rb_node* node, struct rb_root* root,
	const struct rb_augment_callbacks* augment)
{
	struct rb_node* child;	/* takes the place that comes free */
	struct rb_node* parent;	/* of that place */
	bool black;		/* the place loses a black node */

	if (node->rb_left != NULL && node->rb_right != NULL) {
		/* the next node takes this one's place and color */
		struct rb_node* next = node->rb_right;

		while (next->rb_left != NULL)
			next = next->rb_left;
		child = next->rb_right;
		parent = rb_parent(next);
		black = !is_red(next);
		if (parent == node)
			parent = next;
		else {
			WRITE_ONCE(parent->rb_left, child);
			if (child != NULL)
				set_parent(child, parent);
			WRITE_ONCE(next->rb_right, node->rb_right);
			set_parent(next->rb_right, next);
		}
		WRITE_ONCE(next->rb_left, node->rb_left);
		set_parent(next->rb_left, next);
		WRITE_ONCE(next->lx_parent, node->lx_parent);
		change_child(node, next, rb_parent(node), root);
		if (augment != NULL) {
			augment->copy(node, next);
			/* it stops where nothing changes, which can be below "next" */
			augment->propagate(parent, next);
			augment->propagate(next, NULL);
		}
	} else {
		child = node->rb_left != NULL ? node->rb_left : node->rb_right;
		parent = rb_parent(node);
		black = !is_red(node);
		change_child(node, child, parent, root);
		if (child != NULL)
			set_parent(child, parent);
		if (augment != NULL)
			augment->propagate(parent, NULL);
	}

	/* the ways through "child" have a black node too few */
	while (black && parent != NULL && !is_red(child)) {
		bool left = parent->rb_left == child;
		struct rb_node* other = left ? parent->rb_right : parent->rb_left;
		struct rb_node* near;
		struct rb_node* far;

		if (is_red(other)) {
			set_black(other);
			set_red(parent);
			rotate(parent, left, root, augment);
			other = left ? parent->rb_right : parent->rb_left;
		}
		near = left ? other->rb_left : other->rb_right;
		far = left ? other->rb_right : other->rb_left;
		if (!is_red(near) && !is_red(far)) {
			set_red(other);
			child = parent;
			parent = rb_parent(child);
			continue;
		}
		if (!is_red(far)) {
			set_black(near);
			set_red(other);
			rotate(other, !left, root, augment);
			far = other;
			other = near;
		}
		if (is_red(parent))
			set_red(other);
		else
			set_black(other);
		set_black(parent);
		set_black(far);
		rotate(parent, left, root, augment);
		return;
	}
	if (child != NULL && black)
		set_black(child);
}


/* #pragma mark - walking */


struct rb_node*
rb_first(const struct rb_root* root)
{
	struct rb_node* node = root->rb_node;

	while (node != NULL && node->rb_left != NULL)
		node = node->rb_left;
	return node;
}


struct rb_node*
rb_last(const struct rb_root* root)
{
	struct rb_node* node = root->rb_node;

	while (node != NULL && node->rb_right != NULL)
		node = node->rb_right;
	return node;
}


/*	i915 calls this without the lock of the tree, while another thread may change
	it. It may miss a node then, so each link is read once. */
struct rb_node*
rb_next(const struct rb_node* node)
{
	struct rb_node* parent;
	struct rb_node* child;

	if (RB_EMPTY_NODE(node))
		return NULL;
	child = READ_ONCE(node->rb_right);
	if (child != NULL) {
		struct rb_node* left;

		while ((left = READ_ONCE(child->rb_left)) != NULL)
			child = left;
		return child;
	}
	while ((parent = rb_parent(node)) != NULL
			&& READ_ONCE(parent->rb_right) == node)
		node = parent;
	return parent;
}


struct rb_node*
rb_prev(const struct rb_node* node)
{
	struct rb_node* parent;

	if (RB_EMPTY_NODE(node))
		return NULL;
	if (node->rb_left != NULL)
		return rb_last(&(struct rb_root) { node->rb_left });
	while ((parent = rb_parent(node)) != NULL && parent->rb_left == node)
		node = parent;
	return parent;
}


/* children before their parent */
struct rb_node*
rb_first_postorder(const struct rb_root* root)
{
	struct rb_node* node = root->rb_node;

	while (node != NULL && (node->rb_left != NULL || node->rb_right != NULL))
		node = node->rb_left != NULL ? node->rb_left : node->rb_right;
	return node;
}


struct rb_node*
rb_next_postorder(const struct rb_node* node)
{
	struct rb_node* parent = rb_parent(node);

	if (parent != NULL && parent->rb_left == node && parent->rb_right != NULL)
		return rb_first_postorder(&(struct rb_root) { parent->rb_right });
	return parent;
}


void
rb_replace_node(struct rb_node* old, struct rb_node* node,
	struct rb_root* root)
{
	*node = *old;
	if (node->rb_left != NULL)
		set_parent(node->rb_left, node);
	if (node->rb_right != NULL)
		set_parent(node->rb_right, node);
	change_child(old, node, rb_parent(old), root);
}


/* #pragma mark - lists */


/*	The list goes apart into two halves, each is sorted, and they go together
	again. The depth is that of the number of entries in base 2. */
void
list_sort(void* data, struct list_head* head,
	int (*compare)(void* data, const struct list_head* a,
		const struct list_head* b))
{
	LIST_HEAD(left);
	LIST_HEAD(right);
	struct list_head* slow = head->next;
	struct list_head* fast = head->next;

	if (list_empty(head) || list_is_singular(head))
		return;
	while (fast != head && fast->next != head) {
		slow = slow->next;
		fast = fast->next->next;
	}

	/* "slow" is where the second half begins */
	list_replace_init(head, &left);
	right.next = slow;
	right.prev = left.prev;
	left.prev = slow->prev;
	left.prev->next = &left;
	slow->prev = &right;
	right.prev->next = &right;

	list_sort(data, &left, compare);
	list_sort(data, &right, compare);
	while (!list_empty(&left) && !list_empty(&right)) {
		if (compare(data, left.next, right.next) > 0)
			list_move_tail(right.next, head);
		else
			list_move_tail(left.next, head);
	}
	list_splice_tail(&left, head);
	list_splice_tail(&right, head);
}

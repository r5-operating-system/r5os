/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	The driver model: devices and their managed resources (devres, with
	groups), kobjects and ksets (reference counts and release, no sysfs). */

#include <lx/haiku.h>


/* #pragma mark - devres */

struct devres {
	struct list_head entry;
	dr_release_t release;
	void *group;			/* a group marker when release is NULL */
	bool group_open;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	struct devres *end;		/* of a group: in the list once it is closed */
/* SPDX-SnippetEnd */
	unsigned long long data[];	/* aligned for any type */
};


static void
devres_ensure(struct device *dev)
{
	if (dev->devres_head.next == NULL) {
		spin_lock_init(&dev->devres_lock);
		INIT_LIST_HEAD(&dev->devres_head);
	}
}


void *
devres_alloc_node(dr_release_t release, size_t size, gfp_t gfp, int nid)
{
	struct devres *dr = kmalloc(sizeof(*dr) + size, gfp | __GFP_ZERO);
	if (dr == NULL)
		return NULL;
	INIT_LIST_HEAD(&dr->entry);
	dr->release = release;
	return dr->data;
}


static struct devres *
to_devres(void *res)
{
	return container_of(res, struct devres, data);
}


void
devres_free(void *res)
{
	if (res != NULL)
		kfree(to_devres(res));
}


void
devres_add(struct device *dev, void *res)
{
	struct devres *dr = to_devres(res);
	devres_ensure(dev);
	spin_lock(&dev->devres_lock);
	list_add_tail(&dr->entry, &dev->devres_head);
	spin_unlock(&dev->devres_lock);
}


static struct devres *
find_dr(struct device *dev, dr_release_t release, dr_match_t match,
	void *match_data)
{
	struct devres *dr;
	list_for_each_entry_reverse(dr, &dev->devres_head, entry) {
		// cppcheck-suppress uninitvar ; the loop sets "dr"
		if (dr->release != release)
			continue;
		if (match && !match(dev, dr->data, match_data))
			continue;
		return dr;
	}
	return NULL;
}


void *
devres_find(struct device *dev, dr_release_t release, dr_match_t match,
	void *match_data)
{
	struct devres *dr;
	devres_ensure(dev);
	spin_lock(&dev->devres_lock);
	dr = find_dr(dev, release, match, match_data);
	spin_unlock(&dev->devres_lock);
	return dr != NULL ? dr->data : NULL;
}


int
devres_destroy(struct device *dev, dr_release_t release, dr_match_t match,
	void *match_data)
{
	struct devres *dr;
	devres_ensure(dev);
	spin_lock(&dev->devres_lock);
	dr = find_dr(dev, release, match, match_data);
	if (dr != NULL)
		list_del_init(&dr->entry);
	spin_unlock(&dev->devres_lock);
	if (dr == NULL)
		return -ENOENT;
	kfree(dr);
	return 0;
}


int
devres_release(struct device *dev, dr_release_t release, dr_match_t match,
	void *match_data)
{
	struct devres *dr;
	devres_ensure(dev);
	spin_lock(&dev->devres_lock);
	dr = find_dr(dev, release, match, match_data);
	if (dr != NULL)
		list_del_init(&dr->entry);
	spin_unlock(&dev->devres_lock);
	if (dr == NULL)
		return -ENOENT;
	dr->release(dev, dr->data);
	kfree(dr);
	return 0;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/*	Releases what was added after "from" (all if NULL) and before "to" (the
	end if NULL), last added first. */
static void
release_between(struct device *dev, struct devres *from, struct devres *to)
{
	for (;;) {
		struct devres *dr = NULL;
		struct list_head *last;
		spin_lock(&dev->devres_lock);
		last = to != NULL ? to->entry.prev : dev->devres_head.prev;
		if (last != &dev->devres_head
			&& (from == NULL || last != &from->entry)) {
			dr = list_entry(last, struct devres, entry);
			list_del_init(&dr->entry);
		}
		spin_unlock(&dev->devres_lock);
		if (dr == NULL)
			break;
		if (dr->release != NULL)
			dr->release(dev, dr->data);
		if (dr->group_open)
			kfree(dr->end);
		kfree(dr);
	}
}
/* SPDX-SnippetEnd */


void
devres_release_all(struct device *dev)
{
	if (dev->devres_head.next == NULL)
		return;
	release_between(dev, NULL, NULL);
}


void *
devres_open_group(struct device *dev, void *id, gfp_t gfp)
{
	struct devres *dr = kzalloc(sizeof(*dr), gfp);
	if (dr == NULL)
		return NULL;
	INIT_LIST_HEAD(&dr->entry);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	dr->end = kzalloc(sizeof(*dr->end), gfp);
	if (dr->end == NULL) {
		kfree(dr);
		return NULL;
	}
	INIT_LIST_HEAD(&dr->end->entry);
/* SPDX-SnippetEnd */
	dr->group = id != NULL ? id : dr;
	dr->group_open = true;
	devres_ensure(dev);
	spin_lock(&dev->devres_lock);
	list_add_tail(&dr->entry, &dev->devres_head);
	spin_unlock(&dev->devres_lock);
	return dr->group;
}


static struct devres *
find_group(struct device *dev, void *id)
{
	struct devres *dr;
	list_for_each_entry_reverse(dr, &dev->devres_head, entry) {
		// cppcheck-suppress uninitvar ; the loop sets "dr"
		if (dr->release == NULL && dr->group != NULL
			&& (id == NULL ? dr->group_open : dr->group == id))
			return dr;
	}
	return NULL;
}


void
devres_close_group(struct device *dev, void *id)
{
	struct devres *dr;
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	 * SPDX-License-Identifier: MIT */
	devres_ensure(dev);
	/* SPDX-SnippetEnd */
	spin_lock(&dev->devres_lock);
	dr = find_group(dev, id);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	if (dr != NULL && dr->group_open) {
		dr->group_open = false;
		list_add_tail(&dr->end->entry, &dev->devres_head);
	}
/* SPDX-SnippetEnd */
	spin_unlock(&dev->devres_lock);
}


void
devres_remove_group(struct device *dev, void *id)
{
	struct devres *dr;
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	 * SPDX-License-Identifier: MIT */
	devres_ensure(dev);
	/* SPDX-SnippetEnd */
	spin_lock(&dev->devres_lock);
	dr = find_group(dev, id);
	if (dr != NULL) {
		list_del_init(&dr->entry);
		list_del_init(&dr->end->entry);
	}
	spin_unlock(&dev->devres_lock);
	if (dr != NULL)
		kfree(dr->end);
	kfree(dr);
}


int
devres_release_group(struct device *dev, void *id)
{
	struct devres *marker;
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	 * SPDX-License-Identifier: MIT */
	devres_ensure(dev);
	/* SPDX-SnippetEnd */
	spin_lock(&dev->devres_lock);
	marker = find_group(dev, id);
	spin_unlock(&dev->devres_lock);
	if (marker == NULL)
		return -ENOENT;
	release_between(dev, marker, marker->group_open ? NULL : marker->end);
	devres_remove_group(dev, marker->group);
	return 1;
}


struct action_devres {
	void (*action)(void *);
	void *data;
};


static void
devm_action_release(struct device *dev, void *res)
{
	struct action_devres *devres = res;
	devres->action(devres->data);
}


static int
devm_action_match(struct device *dev, void *res, void *p)
{
	struct action_devres *devres = res, *target = p;
	return devres->action == target->action && devres->data == target->data;
}


int
devm_add_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres *devres = devres_alloc(devm_action_release,
		sizeof(*devres), GFP_KERNEL);
	if (devres == NULL)
		return -ENOMEM;
	devres->action = action;
	devres->data = data;
	devres_add(dev, devres);
	return 0;
}


int
devm_add_action_or_reset(struct device *dev, void (*action)(void *),
	void *data)
{
	int error = devm_add_action(dev, action, data);
	if (error != 0)
		action(data);
	return error;
}


void
devm_remove_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres devres = { .action = action, .data = data };
	devres_destroy(dev, devm_action_release, devm_action_match, &devres);
}


void
devm_release_action(struct device *dev, void (*action)(void *), void *data)
{
	struct action_devres devres = { .action = action, .data = data };
	devres_release(dev, devm_action_release, devm_action_match, &devres);
}


static void
devm_kmalloc_release(struct device *dev, void *res)
{
}


static int
devm_kmalloc_match(struct device *dev, void *res, void *data)
{
	return res == data;
}


void *
devm_kmalloc(struct device *dev, size_t size, gfp_t gfp)
{
	void *res = devres_alloc(devm_kmalloc_release, size, gfp);
	if (res == NULL)
		return NULL;
	devres_add(dev, res);
	return res;
}


void
devm_kfree(struct device *dev, const void *p)
{
	devres_destroy(dev, devm_kmalloc_release, devm_kmalloc_match, (void *)p);
}


char *
devm_kstrdup(struct device *dev, const char *s, gfp_t gfp)
{
	size_t size;
	char *buf;
	if (s == NULL)
		return NULL;
	size = strlen(s) + 1;
	buf = devm_kmalloc(dev, size, gfp);
	if (buf != NULL)
		memcpy(buf, s, size);
	return buf;
}


char *
devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...)
{
	va_list args;
	int length;
	char *p;
	va_start(args, fmt);
	length = vsnprintf(NULL, 0, fmt, args);
	va_end(args);
	p = devm_kmalloc(dev, length + 1, gfp);
	if (p == NULL)
		return NULL;
	va_start(args, fmt);
	vsnprintf(p, length + 1, fmt, args);
	va_end(args);
	return p;
}


/* #pragma mark - devices */

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
void
_dev_printk(const char *level, const struct device *dev, const char *fmt, ...)
{
	char line[256];
	va_list args;
	size_t length;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line) - 1, fmt, args);
	va_end(args);
	/* Linux begins a new line for each message, and not every one ends its own */
	length = strlen(line);
	if (length == 0 || line[length - 1] != '\n')
		strcpy(line + length, "\n");
	if (dev == NULL)
		_printk("%s", line);
	else
		_printk("%s %s: %s", dev_driver_string(dev), dev_name(dev), line);
}
/* SPDX-SnippetEnd */


int
dev_set_name(struct device *dev, const char *fmt, ...)
{
	va_list args;
	char *name;
	va_start(args, fmt);
	name = kvasprintf(GFP_KERNEL, fmt, args);
	va_end(args);
	if (name == NULL)
		return -ENOMEM;
	kfree(dev->lx_name);
	dev->lx_name = name;
	dev->kobj.name = name;
	return 0;
}


static void
device_release(struct kobject *kobj)
{
	struct device *dev = kobj_to_dev(kobj);
	devres_release_all(dev);
	kfree(dev->lx_name);
	dev->lx_name = NULL;
	if (dev->release != NULL)
		dev->release(dev);
	else if (dev->type != NULL && dev->type->release != NULL)
		dev->type->release(dev);
}


static const struct kobj_type device_ktype = {
	.release = device_release,
};


void
device_initialize(struct device *dev)
{
	kobject_init(&dev->kobj, &device_ktype);
	devres_ensure(dev);
}


int
device_add(struct device *dev)
{
	if (dev->init_name != NULL && dev->lx_name == NULL)
		dev_set_name(dev, "%s", dev->init_name);
	get_device(dev->parent);
	dev->lx_registered = true;
	return 0;
}


void
device_del(struct device *dev)
{
	if (!dev->lx_registered)
		return;
	dev->lx_registered = false;
	put_device(dev->parent);
}


struct device *
get_device(struct device *dev)
{
	if (dev != NULL)
		kobject_get(&dev->kobj);
	return dev;
}


void
put_device(struct device *dev)
{
	if (dev != NULL)
		kobject_put(&dev->kobj);
}


/* #pragma mark - kobjects */


void
kobject_init(struct kobject *kobj, const struct kobj_type *ktype)
{
	kref_init(&kobj->kref);
	INIT_LIST_HEAD(&kobj->entry);
	kobj->ktype = ktype;
	kobj->state_initialized = 1;
}


int
kobject_add(struct kobject *kobj, struct kobject *parent, const char *fmt, ...)
{
	va_list args;
	char *name;
	va_start(args, fmt);
	name = kvasprintf(GFP_KERNEL, fmt, args);
	va_end(args);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	if (name == NULL)
		return -ENOMEM;
	kobj->name = name;
	kobj->lx_own_name = 1;
	/* a parent stays until its last child is gone; without one it is the set */
	if (parent == NULL && kobj->kset != NULL)
		parent = &kobj->kset->kobj;
	kobj->parent = kobject_get(parent);
/* SPDX-SnippetEnd */
	if (kobj->kset != NULL) {
		spin_lock(&kobj->kset->list_lock);
		list_add_tail(&kobj->entry, &kobj->kset->list);
		spin_unlock(&kobj->kset->list_lock);
	}
	kobj->state_in_sysfs = 1;
	return 0;
}


int
kobject_init_and_add(struct kobject *kobj, const struct kobj_type *ktype,
	struct kobject *parent, const char *fmt, ...)
{
	va_list args;
	char *name;
	int error;
	kobject_init(kobj, ktype);
	va_start(args, fmt);
	name = kvasprintf(GFP_KERNEL, fmt, args);
	va_end(args);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	if (name == NULL)
		return -ENOMEM;
	error = kobject_add(kobj, parent, "%s", name);
	kfree(name);
	return error;
/* SPDX-SnippetEnd */
}


struct kobject *
kobject_get(struct kobject *kobj)
{
	if (kobj != NULL && kobj->state_initialized)
		kref_get(&kobj->kref);
	return kobj;
}


static void
kobject_release(struct kref *kref)
{
	struct kobject *kobj = container_of(kref, struct kobject, kref);
	const struct kobj_type *ktype = kobj->ktype;
	const char *name = kobj->lx_own_name ? kobj->name : NULL;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* an object may live inside its parent, so the parent goes after it */
	struct kobject *parent = kobject_get(kobj->parent);
/* SPDX-SnippetEnd */
	if (kobj->state_in_sysfs)
		kobject_del(kobj);
	if (ktype != NULL && ktype->release != NULL)
		ktype->release(kobj);
	/* device names belong to the device */
	kfree(name);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	kobject_put(parent);
/* SPDX-SnippetEnd */
}


void
kobject_put(struct kobject *kobj)
{
	if (kobj != NULL && kobj->state_initialized)
		kref_put(&kobj->kref, kobject_release);
}


void
kobject_del(struct kobject *kobj)
{
	if (kobj->kset != NULL && !list_empty(&kobj->entry)) {
		spin_lock(&kobj->kset->list_lock);
		list_del_init(&kobj->entry);
		spin_unlock(&kobj->kset->list_lock);
	}
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	if (kobj->state_in_sysfs) {
		struct kobject *parent = kobj->parent;
		kobj->state_in_sysfs = 0;
		kobj->parent = NULL;
		kobject_put(parent);
	}
/* SPDX-SnippetEnd */
}


int
kset_register(struct kset *kset)
{
	INIT_LIST_HEAD(&kset->list);
	spin_lock_init(&kset->list_lock);
	if (!kset->kobj.state_initialized)
		kobject_init(&kset->kobj, kset->kobj.ktype);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
	/* a set is an object in a set or under a parent, like any other */
	if (kset->kobj.parent == NULL && kset->kobj.kset != NULL)
		kset->kobj.parent = &kset->kobj.kset->kobj;
	kobject_get(kset->kobj.parent);
	if (kset->kobj.kset != NULL) {
		spin_lock(&kset->kobj.kset->list_lock);
		list_add_tail(&kset->kobj.entry, &kset->kobj.kset->list);
		spin_unlock(&kset->kobj.kset->list_lock);
	}
/* SPDX-SnippetEnd */
	kset->kobj.state_in_sysfs = 1;
	return 0;
}


void
kset_unregister(struct kset *kset)
{
	kobject_del(&kset->kobj);
	kobject_put(&kset->kobj);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static void
created_release(struct kobject *kobj)
{
	kfree(kobj);
}


/*	A folder in /sys, for who only needs the object. i915 counts on it: without
	it, it gives its own object back twice. */
struct kobject *
kobject_create_and_add(const char *name, struct kobject *parent)
{
	static const struct kobj_type type = { .release = created_release };
	struct kobject *kobj = kzalloc(sizeof(*kobj), GFP_KERNEL);

	if (kobj == NULL)
		return NULL;
	if (kobject_init_and_add(kobj, &type, parent, "%s", name) != 0) {
		kobject_put(kobj);
		return NULL;
	}
	return kobj;
}
/* SPDX-SnippetEnd */


static ssize_t
kobj_attr_show(struct kobject *kobj, struct attribute *attr, char *buf)
{
	struct kobj_attribute *kattr = container_of(attr, struct kobj_attribute,
		attr);
	return kattr->show != NULL ? kattr->show(kobj, kattr, buf) : -EIO;
}


static ssize_t
kobj_attr_store(struct kobject *kobj, struct attribute *attr, const char *buf,
	size_t count)
{
	struct kobj_attribute *kattr = container_of(attr, struct kobj_attribute,
		attr);
	return kattr->store != NULL ? kattr->store(kobj, kattr, buf, count) : -EIO;
}


const struct sysfs_ops kobj_sysfs_ops = {
	.show = kobj_attr_show,
	.store = kobj_attr_store,
};


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
int
lx_pm_put(struct device *dev)
{
	if (WARN_ON(atomic_dec_return(&dev->power.usage_count) < 0))
		atomic_inc(&dev->power.usage_count);
	return 0;
}
/* SPDX-SnippetEnd */

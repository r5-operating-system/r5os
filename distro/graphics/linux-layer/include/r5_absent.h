/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What this layer does not have, by the names that driver files use for it.
 * Each says so to its caller, or does nothing where that is right.
 */
#ifndef R5_ABSENT_H
#define R5_ABSENT_H


/* #pragma mark - parts of a card that are devices of their own */

/*	Intel's separate cards have a security controller with a driver of its own
	(linux/auxiliary_bus.h, mei_aux.h, component.h, irq.h). R5 has none, so the
	graphics driver hears that there is no such device. */
struct auxiliary_device {
	struct device dev;
	const char* name;
	u32 id;
};
#define to_auxiliary_dev(device) \
	container_of(device, struct auxiliary_device, dev)
#define auxiliary_device_init(device)	((void)(device), -ENODEV)
#define auxiliary_device_add(device)	((void)(device), -ENODEV)
#define auxiliary_device_delete(device)	((void)(device))
#define auxiliary_device_uninit(device)	((void)(device))

struct mei_aux_device {
	struct auxiliary_device aux_dev;
	int irq;
	struct resource bar;
	struct resource ext_op_mem;
	bool slow_firmware;
};
#define auxiliary_dev_to_mei_aux_dev(device) \
	container_of(device, struct mei_aux_device, aux_dev)

struct component_ops {
	int (*bind)(struct device* device, struct device* other, void* data);
	void (*unbind)(struct device* device, struct device* other, void* data);
};
#define component_add_typed(device, operations, type) \
	((void)(device), (void)(operations), (void)(type), -ENODEV)
#define component_del(device, operations) \
	((void)(device), (void)(operations))

/* interrupts that a driver hands on to another one */
struct irq_data;
struct irq_chip {
	const char* name;
	void (*irq_mask)(struct irq_data* data);
	void (*irq_unmask)(struct irq_data* data);
};
#define handle_simple_irq	NULL
#define irq_alloc_desc(node)	((void)(node), -ENODEV)
#define irq_free_desc(number)	((void)(number))
#define irq_set_chip_data(number, data)	((void)(number), (void)(data), -ENODEV)
#define irq_set_chip_and_handler_name(number, chip, handler, name) \
	((void)(number), (void)(chip), (void)(handler), (void)(name))
#define generic_handle_irq_safe(number)	((void)(number), -ENODEV)

/* nothing comes on a bus or goes from it without the layer */
#define BUS_NOTIFY_BOUND_DRIVER		5
#define BUS_NOTIFY_UNBIND_DRIVER	6
#define BUS_NOTIFY_DRIVER_NOT_BOUND	8
#define bus_register_notifier(bus, block) \
	((void)(bus), (void)(block), -ENODEV)
#define bus_unregister_notifier(bus, block) \
	((void)(bus), (void)(block))

/* a function of another driver that may be there */
#define symbol_get(name)	NULL
#define symbol_put(name)	do { } while (0)


/* #pragma mark - files with the state of a driver */

/*	There are none (r5_system.h), so nobody opens one. The functions that a
	driver wrote for them stay referred to; otherwise the compiler complains. */
static inline int
single_open(struct file* file, int (*show)(struct seq_file* text, void* data),
	void* data)
{
	return -ENODEV;
}


#define single_open_size(file, show, data, size) \
	((void)(size), single_open(file, show, data))
#define single_release	NULL
#define seq_read	NULL
#define seq_lseek	NULL

#define DEFINE_SIMPLE_ATTRIBUTE(variable, get, set, format) \
	static int __maybe_unused \
	variable##_lx_unused(void* data, u64* value) \
	{ \
		int (*getter)(void*, u64*) = (get); \
		int (*setter)(void*, u64) = (set); \
		return getter != NULL ? getter(data, value) : setter(data, *value); \
	} \
	static const struct file_operations variable = { .owner = THIS_MODULE }

/* a log that a program reads while it is written */
struct rchan_buf;
struct rchan {
	size_t subbuf_size;
};
struct rchan_callbacks {
	int (*subbuf_start)(struct rchan_buf* buffer, void* part, void* last);
	struct dentry* (*create_buf_file)(const char* name, struct dentry* parent,
		umode_t mode, struct rchan_buf* buffer, int* isGlobal);
	int (*remove_buf_file)(struct dentry* entry);
};
#define relay_open(name, parent, size, count, callbacks, data) \
	((void)(parent), (void)(size), (void)(count), (void)(callbacks), \
		(void)(data), (struct rchan*)NULL)
#define relay_close(channel)		((void)(channel))
#define relay_flush(channel)		((void)(channel))
#define relay_reserve(channel, size) \
	({ (void)(channel); (void)(size); (void*)NULL; })
#define relay_buf_full(buffer)		((void)(buffer), 1)
static const struct file_operations relay_file_operations __maybe_unused;

/* settings of a driver that a person changes while it runs */
struct kernel_param;
struct kernel_param_ops {
	int (*set)(const char* text, const struct kernel_param* setting);
	int (*get)(char* text, const struct kernel_param* setting);
};
struct ctl_table {
	const char* procname;
	void* data;
	int maxlen;
	umode_t mode;
	int (*proc_handler)(const struct ctl_table* table, int write, void* buffer,
		size_t* size, loff_t* position);
	void* extra1;
	void* extra2;
};
#define proc_dointvec_minmax	NULL
#define SYSCTL_ZERO		NULL
#define SYSCTL_ONE		NULL
#define register_sysctl(path, table) \
	((void)(path), (void)(table), (struct ctl_table_header*)NULL)
#define unregister_sysctl_table(header)	((void)(header))


/* #pragma mark - who wants to hear that memory is short */

/*	Haiku tells the layer that itself, and the layer asks every shrinker
	(r5_memory.h). i915 has one that gives back the same memory. */
#define register_oom_notifier(block)	((void)(block), 0)
#define unregister_oom_notifier(block)	((void)(block), 0)
#define register_vmap_purge_notifier(block)	((void)(block), 0)
#define unregister_vmap_purge_notifier(block)	((void)(block), 0)


/* #pragma mark - places on a bus */

/*	Nobody gives out addresses here: the firmware and Haiku's PCI bus manager
	did. Only cards from before 2010 ask for one. */
#define PCIBIOS_MIN_MEM		0x10000000
#define pcibios_align_resource	NULL
#define pci_bus_alloc_resource(bus, place, size, align, first, mask, function, \
		data) \
	((void)(bus), (void)(place), (void)(function), (void)(data), -ENOMEM)
#define release_resource(place)	({ (void)(place); 0; })
#define pnp_range_reserved(first, end)	((void)(first), (void)(end), 0)
#define pci_rebar_size_supported(device, bar, size) \
	((void)(device), (void)(bar), (void)(size), false)

/* counters of a card for Linux's own program that measures */
struct pmu {
	int lx_unused;
};
/* a line in Linux's log of events */
#define trace_dma_fence_signaled(fence)	((void)(fence))

/* which messages for developers there are; they are chosen by a number here */
#define DECLARE_DYNDBG_CLASSMAP(name, kind, first, ...)	struct lx_nothing

/* looking for memory that nobody gave back */
#define kmemleak_update_trace(pointer)	((void)(pointer))

/* tests of Linux make these functions fail on purpose */
#define ALLOW_ERROR_INJECTION(function, kind)	struct lx_nothing


#endif	/* R5_ABSENT_H */

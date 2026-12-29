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
/*	As in Linux without a driver for the sound of a screen: the driver is on the list,
	and nobody ever binds to it. amdgpu does not start its screens after an error. */
#define component_add(device, operations) \
	((void)(device), (void)(operations), 0)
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


/* what a driver writes about such a file goes nowhere */
static inline struct inode*
d_inode(const struct dentry* entry)
{
	static struct inode sNowhere;
	struct inode* inode = &sNowhere;

	return inode;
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

#define DEFINE_SHOW_ATTRIBUTE(name) \
	static int __maybe_unused \
	name##_lx_unused(struct seq_file* text) \
	{ \
		return name##_show(text, NULL); \
	} \
	static const struct file_operations name##_fops __maybe_unused \
		= { .owner = THIS_MODULE }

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

/*	Interrupts that a card hands on to a driver for sound, on AMD's cards from
	before 2017. The list is made and nobody asks for one. */
struct irq_domain;
typedef unsigned long irq_hw_number_t;
struct irq_domain_ops {
	int (*map)(struct irq_domain* list, unsigned int number,
		irq_hw_number_t source);
};
struct irq_domain {
	const struct irq_domain_ops* ops;
	void* host_data;
};
#define irq_set_chip_and_handler(number, chip, handler) \
	((void)(number), (void)(chip), (void)(handler))
#define irq_create_mapping(list, source)	((void)(list), (void)(source), 0)
#define generic_handle_domain_irq(list, source) \
	((void)(list), (void)(source), -ENODEV)
#define irq_domain_remove(list)		kfree(list)


static inline struct irq_domain*
irq_domain_create_linear(void* node, unsigned int count,
	const struct irq_domain_ops* operations, void* data)
{
	struct irq_domain* list = kzalloc(sizeof(*list), GFP_KERNEL);

	if (list != NULL)
		*list = (struct irq_domain) { operations, data };
	return list;
}


/* Wi-Fi asking a graphics card to stay away from its frequencies */
#define MAX_NUM_OF_WBRF_RANGES	11
#define WBRF_CHANGED		0
struct freq_band_range {
	u64 start;
	u64 end;
};
struct wbrf_ranges_in_out {
	u64 num_of_ranges;
	struct freq_band_range band_list[MAX_NUM_OF_WBRF_RANGES];
};
#define acpi_amd_wbrf_supported_consumer(device)	((void)(device), false)
struct mmu_interval_notifier;
#define mmu_notifier_synchronize()	do { } while (0)
/* the files of sysfs that are there already */
struct kernfs_node;
#define kernfs_find_and_get(folder, name) \
	((void)(folder), (struct kernfs_node*)NULL)
#define kernfs_put(file)		((void)(file))
/* a program's addresses have no marks in them */
#define untagged_addr(address)		(address)
#define xen_initial_domain()		false
#define apple_gmux_detect(device, _kind)	false
#define pci_rebar_get_max_size(device, bar)	((void)(device), -ENOENT)

#define amd_wbrf_retrieve_freq_band(device, ranges) \
	((void)(device), (void)(ranges), -ENODEV)
#define amd_wbrf_register_notifier(block)	((void)(block), -ENODEV)
#define amd_wbrf_unregister_notifier(block)	((void)(block), 0)

/* a card that shows the memory of a program as it changes, and memory of a card
 * that the system uses as its own */
struct hmm_range {
	unsigned long* hmm_pfns;
};
#define hmm_pfn_to_page(frame)	pfn_to_page(frame)
struct dev_pagemap {
	int lx_unused;
};

/* looking for memory that nobody gave back */
#define kmemleak_update_trace(pointer)	((void)(pointer))

/* tests of Linux make these functions fail on purpose */
#define ALLOW_ERROR_INJECTION(function, kind)	struct lx_nothing


#endif	/* R5_ABSENT_H */

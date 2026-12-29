/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a driver asks of the system around it: who calls, the numbers of calls,
 * messages that do not flood the log, and what Linux has for finding faults
 * (linux/capability.h, ioctl.h, ratelimit.h, notifier.h, debugfs.h,
 * ref_tracker.h, kgdb.h).
 */
#ifndef R5_SYSTEM_H
#define R5_SYSTEM_H


/* #pragma mark - who calls */

#define CAP_SYS_ADMIN	21
#define CAP_SYS_NICE	23
#define CAP_PERFMON	38

/*	Linux divides what root may do in parts; Haiku has only root. A thread of the
	kernel may do everything. */
bool lx_may_administer(void);
#define capable(capability)	((void)(capability), lx_may_administer())
#define perfmon_capable()	lx_may_administer()

/* who is meant when nobody is */
#define overflowuid		65534


/* #pragma mark - numbers of calls */

/*	The number of a call says which way its data goes and how much it is. Linux's
	files and headers for programs count on these places on x86. */
#define _IOC_NONE	0u
#define _IOC_WRITE	1u
#define _IOC_READ	2u
#define _IOC(way, type, number, size) \
	((unsigned int)(way) << 30 | (unsigned int)(size) << 16 \
		| (unsigned int)(type) << 8 | (unsigned int)(number))
#define _IO(type, number)	_IOC(_IOC_NONE, type, number, 0)
#define _IOR(type, number, data) \
	_IOC(_IOC_READ, type, number, sizeof(data))
#define _IOW(type, number, data) \
	_IOC(_IOC_WRITE, type, number, sizeof(data))
#define _IOWR(type, number, data) \
	_IOC(_IOC_READ | _IOC_WRITE, type, number, sizeof(data))
#define _IOC_DIR(call)	((call) >> 30 & 3)
#define _IOC_SIZE(call)	((call) >> 16 & 0x3fff)
#define _IOC_TYPE(call)	((call) >> 8 & 0xff)
#define _IOC_NR(call)	((call) & 0xff)
#define IOC_IN		(_IOC_WRITE << 30)
#define IOC_OUT		(_IOC_READ << 30)
#define IOC_INOUT	(IOC_IN | IOC_OUT)


/* #pragma mark - not too many messages */

/* at most "burst" times in "interval" ticks */
struct ratelimit_state {
	raw_spinlock_t lock;
	int interval;
	int burst;
	int printed;
	int missed;
	unsigned long begin;
	unsigned long flags;
};

/* the caller says itself how many were left out */
#define RATELIMIT_MSG_ON_RELEASE	0x1ul
#define DEFAULT_RATELIMIT_INTERVAL	(5 * HZ)
#define DEFAULT_RATELIMIT_BURST		10

#define DEFINE_RATELIMIT_STATE(name, ticks, count) \
	struct ratelimit_state name = { \
		.lock = __RAW_SPIN_LOCK_UNLOCKED(name.lock), \
		.interval = (ticks), \
		.burst = (count) \
	}

void ratelimit_state_init(struct ratelimit_state* state, int interval,
	int burst);
/* whether this one may go ahead */
bool ___ratelimit(struct ratelimit_state* state, const char* function);
/* how many did not since the last time somebody asked */
int ratelimit_state_get_miss(struct ratelimit_state* state);
#define __ratelimit(state)	___ratelimit(state, __func__)
#define ratelimit_set_flags(state, value)	((void)((state)->flags = (value)))

#define printk_ratelimited(format, ...) \
	do { \
		static DEFINE_RATELIMIT_STATE(__state, DEFAULT_RATELIMIT_INTERVAL, \
			DEFAULT_RATELIMIT_BURST); \
		if (__ratelimit(&__state)) \
			_printk(format, ##__VA_ARGS__); \
	} while (0)
#define pr_err_ratelimited	printk_ratelimited
#define pr_warn_ratelimited	printk_ratelimited
#define pr_info_ratelimited	printk_ratelimited


/* #pragma mark - who wants to be told */

struct notifier_block;
typedef int (*notifier_fn_t)(struct notifier_block* block, unsigned long what,
	void* data);

struct notifier_block {
	notifier_fn_t notifier_call;
	struct notifier_block* next;
	int priority;
};

#define NOTIFY_DONE		0x0000
#define NOTIFY_OK		0x0001
#define NOTIFY_STOP_MASK	0x8000
#define NOTIFY_BAD		(NOTIFY_STOP_MASK | 0x0002)
#define NOTIFY_STOP		(NOTIFY_STOP_MASK | NOTIFY_OK)

/* the highest priority first; a call may not wait */
struct atomic_notifier_head {
	spinlock_t lock;
	struct notifier_block* head;
};

#define ATOMIC_INIT_NOTIFIER_HEAD(chain) \
	do { \
		spin_lock_init(&(chain)->lock); \
		(chain)->head = NULL; \
	} while (0)

int atomic_notifier_chain_register(struct atomic_notifier_head* chain,
	struct notifier_block* block);
/* when it returns, the block is not called any more */
int atomic_notifier_chain_unregister(struct atomic_notifier_head* chain,
	struct notifier_block* block);
int atomic_notifier_call_chain(struct atomic_notifier_head* chain,
	unsigned long what, void* data);


/* #pragma mark - names of 128 bits */

#define UUID_STRING_LEN		36
/* whether the text begins with one: 8-4-4-4-12 hexadecimal digits */
bool uuid_is_valid(const char* text);
/* the folder of a device where Linux shows what it does with power */
extern const char power_group_name[];


/* #pragma mark - a ring with a size that is a power of two */

#define CIRC_CNT(head, tail, size)	(((head) - (tail)) & ((size) - 1))
/* one place stays empty, because a full ring would look like an empty one */
#define CIRC_SPACE(head, tail, size)	CIRC_CNT(tail, (head) + 1, size)


/* #pragma mark - finding faults */

/*	Linux shows files with the state of a driver in a file system of its own.
	Nothing of Linux is visible in R5, so there are none. */
struct dentry;
struct fb_info;
struct debugfs_reg32 {
	char* name;
	unsigned long offset;
};
struct debugfs_regset32 {
	const struct debugfs_reg32* regs;
	int nregs;
	void __iomem* base;
	struct device* dev;
};

struct file_operations;


static inline struct dentry*
debugfs_create_dir(const char* name, struct dentry* parent)
{
	return ERR_PTR(-ENODEV);
}


static inline struct dentry*
debugfs_create_file(const char* name, umode_t mode, struct dentry* parent,
	void* data, const struct file_operations* operations)
{
	return ERR_PTR(-ENODEV);
}


#define debugfs_create_atomic_t(name, mode, parent, value) \
	((void)(parent), (void)(value))
#define debugfs_remove(entry)	((void)(entry))
#define debugfs_remove_recursive(entry)	((void)(entry))

/* who holds a reference, for a list of the forgotten ones */
struct ref_tracker;
struct ref_tracker_dir {
	int lx_unused;
};
#define ref_tracker_dir_init(place, quarantine, ...)	((void)(place))
#define ref_tracker_dir_exit(place)		((void)(place))
#define ref_tracker_dir_print(place, limit)	((void)(place))
#define ref_tracker_dir_print_locked(place, limit)	((void)(place))
#define ref_tracker_dir_snprint(place, text, size) \
	((void)(place), (void)(text), (void)(size), 0)


static inline int
ref_tracker_alloc(struct ref_tracker_dir* place, struct ref_tracker** _tracker,
	gfp_t flags)
{
	return 0;
}


static inline int
ref_tracker_free(struct ref_tracker_dir* place, struct ref_tracker** _tracker)
{
	return 0;
}


/* Haiku's kernel debugger does not call a driver */
#define in_dbg_master()		false
struct kmsg_dumper {
	int lx_unused;
};

/* what Linux adds to its log after a fault */
/* what fills memory that has no value yet, or not any more */
#define POISON_INUSE		0x5a
#define POISON_FREE		0x6b

#define TAINT_MACHINE_CHECK	4
#define TAINT_USER		6
#define TAINT_WARN		9
#define LOCKDEP_STILL_OK	1
#define LOCKDEP_NOW_UNRELIABLE	0
#define add_taint(flag, locks)	((void)(flag), (void)(locks))
#define trace_printk(format, ...) \
	do { if (0) _printk(format, ##__VA_ARGS__); } while (0)


/* #pragma mark - another machine around this one */

/* R5 does not run as a Xen guest, and does not encrypt its memory */
#define xen_pv_domain()		false
#define CC_ATTR_MEM_ENCRYPT		0
#define CC_ATTR_GUEST_MEM_ENCRYPT	2
#define cc_platform_has(attribute)	((void)(attribute), false)


#endif	/* R5_SYSTEM_H */

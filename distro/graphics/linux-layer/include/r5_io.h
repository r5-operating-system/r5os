/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Registers of a card: reading and writing them, mapping them, waiting for
 * one, and the "map" that is either memory or registers (Linux's io.h,
 * io-mapping.h, iopoll.h, iosys-map.h and ioport.h).
 */
#ifndef R5_IO_H
#define R5_IO_H


/* an error number in a pointer to a card's memory */
#define IOMEM_ERR_PTR(error)	((void __iomem*)ERR_PTR(error))

#ifndef R5_REGISTER_HOOKS
/*	One access of exactly this size. x86 keeps uncached accesses in order; the
	compiler must keep them in order with memory as well. */
#define __R5_REGISTER(suffix, type) \
	static __always_inline type \
	read##suffix(const volatile void __iomem* address) \
	{ \
		type value = READ_ONCE(*(const volatile type*)address); \
		barrier(); \
		return value; \
	} \
	static __always_inline void \
	write##suffix(type value, volatile void __iomem* address) \
	{ \
		barrier(); \
		WRITE_ONCE(*(volatile type*)address, value); \
	}
#else
/*	The test of i915 on a PC (scripts/test-linux-i915.sh) has a card that is a
	program: it must see each access, in order. Never in a driver. */
unsigned long long host_register_read(const volatile void* address,
	unsigned int size);
void host_register_write(volatile void* address, unsigned long long value,
	unsigned int size);
#define __R5_REGISTER(suffix, type) \
	static __always_inline type \
	read##suffix(const volatile void __iomem* address) \
	{ \
		return (type)host_register_read(address, sizeof(type)); \
	} \
	static __always_inline void \
	write##suffix(type value, volatile void __iomem* address) \
	{ \
		host_register_write(address, value, sizeof(type)); \
	}
#endif

__R5_REGISTER(b, u8)
__R5_REGISTER(w, u16)
__R5_REGISTER(l, u32)
__R5_REGISTER(q, u64)

#define readb_relaxed(address)	readb(address)
#define readw_relaxed(address)	readw(address)
#define readl_relaxed(address)	readl(address)
#define readq_relaxed(address)	readq(address)
#define writeb_relaxed(value, address)	writeb(value, address)
#define writew_relaxed(value, address)	writew(value, address)
#define writel_relaxed(value, address)	writel(value, address)
#define writeq_relaxed(value, address)	writeq(value, address)
#define __raw_readb(address)	readb(address)
#define __raw_readw(address)	readw(address)
#define __raw_readl(address)	readl(address)
#define __raw_readq(address)	readq(address)
#define __raw_writeb(value, address)	writeb(value, address)
#define __raw_writew(value, address)	writew(value, address)
#define __raw_writel(value, address)	writel(value, address)
#define __raw_writeq(value, address)	writeq(value, address)
#define ioread8(address)	readb(address)
#define ioread16(address)	readw(address)
#define ioread32(address)	readl(address)
#define iowrite8(value, address)	writeb(value, address)
#define iowrite16(value, address)	writew(value, address)
#define iowrite32(value, address)	writel(value, address)

#define memcpy_fromio(to, from, size)	memcpy(to, (const void*)(from), size)
#define memcpy_toio(to, from, size)	memcpy((void*)(to), from, size)
#define memset_io(to, value, size)	memset((void*)(to), value, size)


/* #pragma mark - mapping */

/* type: LX_HAIKU_MAP_* of lx/haiku.h. NULL when it does not work */
void __iomem* lx_ioremap(phys_addr_t physical, size_t size, int type);
void iounmap(const volatile void __iomem* address);

#define ioremap(physical, size)		lx_ioremap(physical, size, 0)
#define ioremap_uc(physical, size)	lx_ioremap(physical, size, 0)
#define ioremap_wc(physical, size)	lx_ioremap(physical, size, 1)
#define ioremap_cache(physical, size)	lx_ioremap(physical, size, 2)

#define MEMREMAP_WB	1
#define MEMREMAP_WT	2
#define MEMREMAP_WC	4
#define memremap(physical, size, flags) \
	((void*)lx_ioremap(physical, size, ((flags) & MEMREMAP_WB) != 0 ? 2 : 1))
#define memunmap(address)	iounmap(address)

/* the type of a mapping is in the mapping: no ranges to register */
#define arch_phys_wc_add(base, size)	0
#define arch_phys_wc_del(handle)	((void)(handle))
#define arch_io_reserve_memtype_wc(base, size)	0
#define arch_io_free_memtype_wc(base, size)	do { } while (0)

/* the window of a card on its memory, mapped as a whole */
struct io_mapping {
	resource_size_t base;
	unsigned long size;
	pgprot_t prot;
	void __iomem* iomem;
};

struct io_mapping* io_mapping_init_wc(struct io_mapping* mapping,
	resource_size_t base, unsigned long size);
void io_mapping_fini(struct io_mapping* mapping);


static inline void __iomem*
io_mapping_map_wc(struct io_mapping* mapping, unsigned long offset,
	unsigned long size)
{
	BUG_ON(offset >= mapping->size || size > mapping->size - offset);
	return (char*)mapping->iomem + offset;
}


#define io_mapping_map_atomic_wc(mapping, offset) \
	io_mapping_map_wc(mapping, offset, PAGE_SIZE)
#define io_mapping_map_local_wc(mapping, offset) \
	io_mapping_map_wc(mapping, offset, PAGE_SIZE)
#define io_mapping_unmap(address)		((void)(address))
#define io_mapping_unmap_atomic(address)	((void)(address))
#define io_mapping_unmap_local(address)		((void)(address))


/* #pragma mark - waiting for a register */

/*	Does "op" until "condition", with a pause in between; -ETIMEDOUT after
	"limit" microseconds, 0 for no limit. The condition gets a last look after
	the time is up, because this thread may have waited long for its turn. */
#define __R5_POLL(op, condition, pause, first, limit) ({ \
	u64 __limit = (limit); \
	ktime_t __end = ktime_add_us(ktime_get(), __limit); \
	bool __met; \
	if (first) \
		pause; \
	for (;;) { \
		bool __late = __limit != 0 && ktime_get() > __end; \
		op; \
		__met = !!(condition); \
		if (__met || __late) \
			break; \
		pause; \
		cpu_relax(); \
	} \
	__met ? 0 : -ETIMEDOUT; \
})
#define __R5_POLL_SLEEP(us) \
	do { if ((us) != 0) usleep_range(((us) >> 2) + 1, us); } while (0)
#define __R5_POLL_SPIN(us)	do { if ((us) != 0) udelay(us); } while (0)

#define poll_timeout_us(op, condition, sleep, limit, first) \
	__R5_POLL(op, condition, __R5_POLL_SLEEP(sleep), first, limit)
#define poll_timeout_us_atomic(op, condition, delay, limit, first) \
	__R5_POLL(op, condition, __R5_POLL_SPIN(delay), first, limit)
#define read_poll_timeout(op, value, condition, sleep, limit, first, args...) \
	poll_timeout_us((value) = op(args), condition, sleep, limit, first)
#define read_poll_timeout_atomic(op, value, condition, delay, limit, first, \
		args...) \
	poll_timeout_us_atomic((value) = op(args), condition, delay, limit, first)
#define readx_poll_timeout(op, address, value, condition, sleep, limit) \
	read_poll_timeout(op, value, condition, sleep, limit, false, address)
#define readl_poll_timeout(address, value, condition, sleep, limit) \
	read_poll_timeout(readl, value, condition, sleep, limit, false, address)
#define readl_poll_timeout_atomic(address, value, condition, delay, limit) \
	read_poll_timeout_atomic(readl, value, condition, delay, limit, false, \
		address)


/* #pragma mark - memory or registers */

struct iosys_map {
	union {
		void __iomem* vaddr_iomem;
		void* vaddr;
	};
	bool is_iomem;
};

#define IOSYS_MAP_INIT_VADDR(address)	{ .vaddr = (address), .is_iomem = false }
#define IOSYS_MAP_INIT_VADDR_IOMEM(address) \
	{ .vaddr_iomem = (address), .is_iomem = true }
#define IOSYS_MAP_INIT_OFFSET(map, offset) ({ \
	struct iosys_map __copy = *(map); \
	iosys_map_incr(&__copy, offset); \
	__copy; \
})


static inline void
iosys_map_set_vaddr(struct iosys_map* map, void* address)
{
	map->vaddr = address;
	map->is_iomem = false;
}


static inline void
iosys_map_set_vaddr_iomem(struct iosys_map* map, void __iomem* address)
{
	map->vaddr_iomem = address;
	map->is_iomem = true;
}


static inline void
iosys_map_incr(struct iosys_map* map, size_t offset)
{
	map->vaddr = (char*)map->vaddr + offset;
}


#define iosys_map_clear(map)	iosys_map_set_vaddr(map, NULL)
#define iosys_map_is_null(map)	((map)->vaddr == NULL)
#define iosys_map_is_set(map)	((map)->vaddr != NULL)
#define iosys_map_is_equal(a, b) \
	((a)->vaddr == (b)->vaddr && (a)->is_iomem == (b)->is_iomem)
/* x86 reaches both in the same way */
#define iosys_map_memcpy_to(map, offset, from, size) \
	memcpy((char*)(map)->vaddr + (offset), from, size)
#define iosys_map_memcpy_from(to, map, offset, size) \
	memcpy(to, (const char*)(map)->vaddr + (offset), size)
#define iosys_map_memset(map, offset, value, size) \
	memset((char*)(map)->vaddr + (offset), value, size)

#define iosys_map_rd(map, offset, type) ({ \
	const volatile void* __from = (char*)(map)->vaddr + (offset); \
	type __value; \
	_Static_assert(sizeof(type) <= 8 && (sizeof(type) & (sizeof(type) - 1)) \
		== 0, "a register has 1, 2, 4 or 8 bytes"); \
	if (sizeof(type) == 1) \
		__value = (type)readb(__from); \
	else if (sizeof(type) == 2) \
		__value = (type)readw(__from); \
	else if (sizeof(type) == 4) \
		__value = (type)readl(__from); \
	else \
		__value = (type)readq(__from); \
	__value; \
})
#define iosys_map_wr(map, offset, type, value) ({ \
	volatile void* __to = (char*)(map)->vaddr + (offset); \
	type __value = (value); \
	_Static_assert(sizeof(type) <= 8 && (sizeof(type) & (sizeof(type) - 1)) \
		== 0, "a register has 1, 2, 4 or 8 bytes"); \
	if (sizeof(type) == 1) \
		writeb((u8)__value, __to); \
	else if (sizeof(type) == 2) \
		writew((u16)__value, __to); \
	else if (sizeof(type) == 4) \
		writel((u32)__value, __to); \
	else \
		writeq((u64)__value, __to); \
})
#define iosys_map_rd_field(map, offset, type, field) \
	iosys_map_rd(map, (offset) + offsetof(type, field), \
		__typeof__(((type*)0)->field))
#define iosys_map_wr_field(map, offset, type, field, value) \
	iosys_map_wr(map, (offset) + offsetof(type, field), \
		__typeof__(((type*)0)->field), value)


/* #pragma mark - ranges */

struct resource {
	resource_size_t start;
	resource_size_t end;		/* the last one that belongs to it */
	const char* name;
	unsigned long flags;
	unsigned long desc;
	struct resource* parent;
	struct resource* sibling;
	struct resource* child;
};

#define IORESOURCE_IO		0x00000100
#define IORESOURCE_MEM		0x00000200
#define IORESOURCE_IRQ		0x00000400
#define IORESOURCE_PREFETCH	0x00002000
#define IORESOURCE_ROM_SHADOW	0x00000002
#define IORESOURCE_MEM_64	0x00100000
#define IORESOURCE_UNSET	0x20000000
#define IORES_DESC_NONE		0

/* its one child is RAM, from 0 to the last address */
extern struct resource iomem_resource;


/* whether all of the second is in the first */
static inline bool
resource_contains(const struct resource* one, const struct resource* other)
{
	return (one->flags & (IORESOURCE_IO | IORESOURCE_MEM))
			== (other->flags & (IORESOURCE_IO | IORESOURCE_MEM))
		&& ((one->flags | other->flags) & IORESOURCE_UNSET) == 0
		&& one->start <= other->start && one->end >= other->end;
}


/*	Says who uses these addresses, until the device goes. Haiku keeps no list of
	that, so nobody else is ever found there. */
struct device;
struct resource* devm_request_mem_region(struct device* device,
	resource_size_t start, resource_size_t size, const char* name);


#define DEFINE_RES_MEM(first, size) ((struct resource) { \
	.start = (first), .end = (first) + (size) - 1, .flags = IORESOURCE_MEM \
})


static inline resource_size_t
resource_size(const struct resource* resource)
{
	return resource->end - resource->start + 1;
}


#endif	/* R5_IO_H */

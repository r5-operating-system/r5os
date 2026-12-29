/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tests of the part of the layer that a driver reaches its card with, on
 * the made-up card of host_card.c.
 */


#include <linux/scatterlist.h>

#include <r5_layer_haiku.h>

#include "test.h"


/* #pragma mark - devices */


struct thing {
	struct kobject object;
	int number;
};

static int sOrder;


static void
release_thing(struct kobject* object)
{
	sOrder = sOrder * 10 + container_of(object, struct thing, object)->number;
}


static const struct kobj_type kThing = { .release = release_thing };


static void
note(void* number)
{
	sOrder = sOrder * 10 + (int)(long)number;
}


static void
release_device(struct device* device)
{
	note((void*)9);
}


static void
test_objects(void)
{
	struct kset set = { .kobj = { .ktype = &kThing } };
	struct thing parent = { .number = 1 };
	struct thing child = { .number = 2 };

	sOrder = 0;
	CHECK(kobject_init_and_add(&parent.object, &kThing, NULL, "parent %d", 7)
		== 0);
	CHECK(strcmp(parent.object.name, "parent 7") == 0);
	child.object.kset = &set;
	INIT_LIST_HEAD(&set.list);
	spin_lock_init(&set.list_lock);
	CHECK(kobject_init_and_add(&child.object, &kThing, &parent.object, "child")
		== 0);
	CHECK(!list_empty(&set.list));
	/* the parent waits for its child */
	kobject_put(&parent.object);
	CHECK(sOrder == 0);
	kobject_get(&child.object);
	kobject_del(&child.object);
	CHECK(sOrder == 1 && list_empty(&set.list));
	kobject_put(&child.object);
	CHECK(sOrder == 1);
	kobject_put(&child.object);
	CHECK(sOrder == 12);
}


static void
test_managed(void)
{
	struct device device = { .release = release_device };
	struct device child = { .parent = &device };
	struct resource* place;
	void* group;
	char* text;

	sOrder = 0;
	/* nothing was ever added to it, and each of them can be the first */
	devres_close_group(&device, NULL);
	memset(&device.devres_head, 0, sizeof(device.devres_head));
	devres_remove_group(&device, NULL);
	memset(&device.devres_head, 0, sizeof(device.devres_head));
	CHECK(devres_release_group(&device, NULL) == -ENOENT);
	device_initialize(&device);
	CHECK(dev_set_name(&device, "card%d", 0) == 0);
	CHECK(strcmp(dev_name(&device), "card0") == 0);
	dev_info(&device, "a message with %s\n", "a name");
	CHECK(devm_add_action_or_reset(&device, note, (void*)1) == 0);
	text = devm_kasprintf(&device, GFP_KERNEL, "%d and %s", 5, "six");
	CHECK(strcmp(text, "5 and six") == 0);
	CHECK(devm_kzalloc(&device, 100, GFP_KERNEL) != NULL);
	place = devm_request_mem_region(&device, 0x1000, 0x800, "a part");
	CHECK(place != NULL && place->start == 0x1000 && place->end == 0x17ff);
	CHECK(devm_request_mem_region(&device, 0x1000, 0, "none") == NULL);
	CHECK(devm_request_mem_region(&device, ~0ull, 2, "too far") == NULL);
	group = devres_open_group(&device, NULL, GFP_KERNEL);
	CHECK(group != NULL);
	CHECK(devm_add_action(&device, note, (void*)2) == 0);
	CHECK(devm_add_action(&device, note, (void*)3) == 0);
	devres_close_group(&device, group);
	CHECK(devm_add_action(&device, note, (void*)4) == 0);
	CHECK(devm_add_action(&device, note, (void*)5) == 0);
	devm_remove_action(&device, note, (void*)5);
	CHECK(sOrder == 0);
	/* the last one first, and only that group */
	CHECK(devres_release_group(&device, group) > 0);
	CHECK(sOrder == 32);
	CHECK(devres_open_group(&device, &group, GFP_KERNEL) == &group);
	CHECK(devm_add_action(&device, note, (void*)6) == 0);
	CHECK(devres_open_group(&device, NULL, GFP_KERNEL) != NULL);
	CHECK(devm_add_action(&device, note, (void*)7) == 0);
	CHECK(devres_release_group(&device, NULL) > 0);
	CHECK(sOrder == 327);
	CHECK(devres_open_group(&device, NULL, GFP_KERNEL) != NULL);
	devres_close_group(&device, NULL);
	CHECK(devres_release_group(&device, &group) > 0);
	CHECK(sOrder == 3276);
	CHECK(devres_open_group(&device, NULL, GFP_KERNEL) != NULL);

	device_initialize(&child);
	CHECK(device_add(&child) == 0);
	put_device(&device);
	CHECK(sOrder == 3276);
	device_del(&child);
	device_del(&child);
	CHECK(sOrder == 3276419);
	put_device(&child);
}


static void
test_in_use(void)
{
	struct pci_dev* card = pci_get_domain_bus_and_slot(0, 1, PCI_DEVFN(0, 0));
	struct device* device = &card->dev;

	CHECK(atomic_read(&device->power.usage_count) == 2);
	pm_runtime_forbid(device);
	pm_runtime_allow(device);
	pm_runtime_allow(device);
	CHECK(atomic_read(&device->power.usage_count) == 1);
	CHECK(pm_runtime_put_autosuspend(device) == 0);
	CHECK(pm_runtime_get_if_in_use(device) == 0);
	CHECK(pm_runtime_get_if_active(device) == 1);
	CHECK(pm_runtime_get_if_in_use(device) == 1);
	CHECK(pm_runtime_get_sync(device) == 0);
	pm_runtime_put(device);
	pm_runtime_put(device);
	pm_runtime_put(device);
	host_expect_warnings(1);
	pm_runtime_put(device);
	host_expect_warnings(0);
	CHECK(atomic_read(&device->power.usage_count) == 0);
	pci_dev_put(card);
}


/* #pragma mark - PCI */


static void
test_find(void)
{
	static const struct pci_device_id kCards[] = {
		{ PCI_DEVICE(PCI_VENDOR_ID_AMD, PCI_ANY_ID) },
		{ PCI_VDEVICE(INTEL, 0x1235) },
		{ PCI_VDEVICE(INTEL, 0x1234), .driver_data = 5 },
		{ }
	};
	struct pci_dev* card = pci_get_device(PCI_VENDOR_ID_INTEL, 0x1234, NULL);
	struct pci_dev* at = NULL;
	struct pci_dev* old;
	const struct pci_device_id* id;
	int count = 0;

	CHECK(card != NULL);
	CHECK(strcmp(pci_name(card), "0000:01:00.0") == 0);
	CHECK(card->class == 0x030000 && card->revision == 3);
	CHECK(card->subsystem_vendor == 0x8086 && card->subsystem_device == 0x2212);
	CHECK(dev_is_pci(&card->dev) && to_pci_dev(&card->dev) == card);
	CHECK(strcmp(dev_driver_string(&card->dev), "pci") == 0);
	id = pci_match_id(kCards, card);
	CHECK(id != NULL && id->driver_data == 5);

	for_each_pci_dev(at)
		count++;
	CHECK(count == 4);
	at = pci_get_class(PCI_CLASS_DISPLAY_VGA << 8, NULL);
	CHECK(at == card);
	at = pci_get_class(PCI_CLASS_DISPLAY_VGA << 8, at);
	CHECK(at != NULL && at != card && !pci_is_pcie(at));
	old = at;
	CHECK(pci_match_id(kCards, old) == NULL);
	CHECK(pci_get_class(PCI_CLASS_DISPLAY_VGA << 8, at) == NULL);
	at = pci_get_base_class(PCI_CLASS_DISPLAY_VGA >> 8, NULL);
	CHECK(at == card);
	pci_dev_put(at);
	CHECK(pci_get_base_class(PCI_CLASS_DISPLAY_VGA, NULL) == NULL);
	CHECK(pci_get_domain_bus_and_slot(1, 1, 0) == NULL);
	CHECK(pci_get_domain_bus_and_slot(0, 9, 0) == NULL);

	at = pci_upstream_bridge(card);
	CHECK(at != NULL && pci_is_bridge(at) && pci_is_root_port(at));
	CHECK(pcie_find_root_port(card) == at && at->subordinate == card->bus);
	CHECK(pci_upstream_bridge(at) == NULL && pci_is_root_bus(at->bus));
	pci_dev_put(card);
}


static void
test_config(void)
{
	struct pci_dev* card = pci_get_domain_bus_and_slot(0, 1, 0);
	struct pci_dev* slowest = NULL;
	enum pci_bus_speed speed;
	enum pcie_link_width width;
	void __iomem* rom;
	size_t size = 0;
	u16 word;
	u32 before;
	u32 after;

	CHECK(pci_resource_start(card, 0) == 0x6000000000ull);
	CHECK(pci_resource_len(card, 0) == 0x10000 && pci_resource_len(card, 1) == 0);
	CHECK(pci_resource_flags(card, 2)
		== (IORESOURCE_MEM | IORESOURCE_MEM_64 | IORESOURCE_PREFETCH));
	CHECK(resource_size(pci_resource_n(card, 2)) == 0x100000);

	CHECK(card->pcie_cap == 0x60 && card->msi_cap == 0x50);
	CHECK(pci_find_capability(card, PCI_CAP_ID_PM) == 0x40);
	CHECK(pci_find_capability(card, PCI_CAP_ID_MSIX) == 0);
	CHECK(pci_find_ext_capability(card, PCI_EXT_CAP_ID_LTR) == 0x140);
	CHECK(pci_find_ext_capability(card, PCI_EXT_CAP_ID_VNDR) == 0);

	CHECK(pcie_get_speed_cap(card) == PCIE_SPEED_16_0GT);
	CHECK(pcie_get_width_cap(card) == PCIE_LNK_X16);
	/* the port behind it has 8 lanes of 8 GT/s */
	CHECK(pcie_bandwidth_available(card, &slowest, &speed, &width)
		== 8 * (8000 * 128 / 130));
	CHECK(slowest == pci_upstream_bridge(card));
	CHECK(speed == PCIE_SPEED_8_0GT && width == PCIE_LNK_X8);

	CHECK(pcie_get_mps(card) == 256 && pcie_get_readrq(card) == 4096);
	CHECK(pcie_set_readrq(card, 512) == 0 && pcie_get_readrq(card) == 512);
	CHECK(pcie_set_readrq(card, 100) == -EINVAL);
	CHECK(pcie_get_mps(card) == 256);
	CHECK(pcie_set_readrq(card, 4096) == 0);

	CHECK(pci_enable_device(card) == 0 && pci_is_enabled(card));
	pci_set_master(card);
	pci_read_config_word(card, PCI_COMMAND, &word);
	CHECK(word
		== (PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER));

	pci_read_config_dword(card, PCI_ROM_ADDRESS, &before);
	rom = pci_map_rom(card, &size);
	CHECK(rom != NULL && size == 0x10000 && readw(rom) == 0xaa55);
	pci_unmap_rom(card, rom);
	pci_read_config_dword(card, PCI_ROM_ADDRESS, &after);
	CHECK(before == after);
	/* one that has an address and no size */
	host_card_rom(false);
	CHECK(pci_map_rom(card, &size) == NULL);
	host_card_rom(true);
	pci_read_config_dword(card, PCI_ROM_ADDRESS, &after);
	CHECK(before == after);

	CHECK(pci_wait_for_pending_transaction(card) == 1);
	host_card_busy(true);
	CHECK(pci_wait_for_pending_transaction(card) == 0);
	host_card_busy(false);
	pci_disable_device(card);
	pci_dev_put(card);
}


static void
read_config(struct pci_dev* card, u32 config[64])
{
	int i;

	for (i = 0; i < 64; i++)
		pci_read_config_dword(card, i * 4, &config[i]);
	config[1] &= 0xffff;	/* without the status */
}


static void
test_reset(void)
{
	struct pci_dev* card = pci_get_domain_bus_and_slot(0, 1, 0);
	struct pci_saved_state* state;
	u32 before[64];
	u32 after[64];
	u16 status;

	pci_restore_state(card);	/* nothing was saved: nothing happens */
	CHECK(pci_store_saved_state(card) == NULL);
	CHECK(pci_save_state(card) == 0);
	state = pci_store_saved_state(card);
	CHECK(state != NULL);
	/* switched on after the state was saved, and it must stay on */
	CHECK(pci_enable_msi(card) == 0);
	read_config(card, before);

	host_card_reset();
	pci_restore_state(card);
	read_config(card, after);
	CHECK(memcmp(before, after, sizeof(before)) == 0);
	pci_read_config_word(card, PCI_STATUS, &status);
	CHECK((status & 0x8000) != 0);

	/* once per save, until it is loaded again */
	host_card_reset();
	pci_restore_state(card);
	read_config(card, after);
	CHECK(after[4] == 0);
	CHECK(pci_load_saved_state(card, state) == 0);
	pci_restore_state(card);
	read_config(card, after);
	CHECK(memcmp(before, after, sizeof(before)) == 0);
	CHECK(pci_load_and_free_saved_state(card, &state) == 0 && state == NULL);
	CHECK(pci_load_saved_state(card, NULL) == 0);
	CHECK(pci_store_saved_state(card) == NULL);
	pci_disable_msi(card);
	CHECK(card->irq == 11);
	pci_dev_put(card);
}


/* #pragma mark - registers */


struct shared {
	u8 a;
	u16 b;
	u32 c;
	u64 d;
};


static int
later(void* address)
{
	msleep(20);
	writel(3, (void*)address);
	return 0;
}


static void
test_registers(void)
{
	struct pci_dev* card = pci_get_domain_bus_and_slot(0, 1, 0);
	phys_addr_t bar = pci_resource_start(card, 0);
	char* registers = ioremap(bar, 0x10000);
	char* part = ioremap(bar + 0x1234, 8);
	struct io_mapping window;
	struct iosys_map map = IOSYS_MAP_INIT_VADDR_IOMEM(registers + 0x100);
	struct iosys_map moved;
	struct task_struct* task;
	char text[8];
	char* page;
	ktime_t start;
	u32 value = 0;
	int looked = 0;

	CHECK(registers != NULL && part != NULL && host_map_type(registers) == 0);
	writel(0x11223344, registers + 0x1234);
	CHECK(readl(part) == 0x11223344 && readw(part) == 0x3344);
	writeb(0x55, part + 3);
	CHECK(readl(registers + 0x1234) == 0x55223344);
	writeq(0x0102030405060708ull, part + 4);
	CHECK(readq(registers + 0x1238) == 0x0102030405060708ull);
	iounmap(part);
	iounmap(NULL);
	CHECK(ioremap(bar, 0) == NULL && ioremap(~0ull - 100, 200) == NULL);
	CHECK(ioremap(bar + 0x10000, PAGE_SIZE) == NULL);

	/* a part of one, and no more than there is */
	part = pci_iomap_range(card, 0, 0x1234, 4);
	CHECK(part != NULL && readl(part) == readl(registers + 0x1234));
	pci_iounmap(card, part);
	part = pci_iomap_range(card, 0, 0x1000, 0);
	CHECK(part != NULL && readl(part + 0x234) == readl(registers + 0x1234));
	pci_iounmap(card, part);
	CHECK(pci_iomap_range(card, 0, pci_resource_len(card, 0), 4) == NULL);

	CHECK(io_mapping_init_wc(&window, pci_resource_start(card, 2), 0x100000)
		== &window);
	page = io_mapping_map_atomic_wc(&window, 0xff000);
	CHECK(host_map_type(page) == 1);
	memset_io(page, 7, PAGE_SIZE);
	CHECK(readb(page + PAGE_SIZE - 1) == 7);
	io_mapping_unmap_atomic(page);
	io_mapping_fini(&window);

	iosys_map_wr_field(&map, 16, struct shared, a, 1);
	iosys_map_wr_field(&map, 16, struct shared, b, 0x202);
	iosys_map_wr_field(&map, 16, struct shared, c, 0x3030303);
	iosys_map_wr_field(&map, 16, struct shared, d, 0x404040404040404ull);
	CHECK(iosys_map_rd_field(&map, 16, struct shared, a) == 1
		&& iosys_map_rd_field(&map, 16, struct shared, b) == 0x202
		&& iosys_map_rd_field(&map, 16, struct shared, c) == 0x3030303
		&& iosys_map_rd_field(&map, 16, struct shared, d)
			== 0x404040404040404ull);
	moved = IOSYS_MAP_INIT_OFFSET(&map, 16);
	CHECK(iosys_map_rd(&moved, offsetof(struct shared, c), u32) == 0x3030303);
	iosys_map_memcpy_to(&moved, 100, "seven..", 8);
	iosys_map_memcpy_from(text, &map, 116, 8);
	CHECK(strcmp(text, "seven..") == 0 && moved.is_iomem);
	iosys_map_clear(&moved);
	CHECK(iosys_map_is_null(&moved) && !moved.is_iomem);

	writel(0, registers);
	start = ktime_get();
	CHECK(readl_poll_timeout(registers, value, value == 3, 100, 5000)
		== -ETIMEDOUT);
	CHECK(ktime_get() - start >= 5 * NSEC_PER_MSEC);
	task = kthread_run(later, registers, "later");
	CHECK(readl_poll_timeout(registers, value, value == 3, 1000, 5000000) == 0);
	CHECK(value == 3);
	CHECK(readl_poll_timeout_atomic(registers, value, value == 3, 1, 10) == 0);
	CHECK(poll_timeout_us(looked++, looked == 3, 1, 0, true) == 0);
	CHECK(looked == 3);
	/* the time is up during the pause, but by then it is as it should be */
	looked = 0;
	CHECK(poll_timeout_us(({ msleep(5); looked++; }), looked == 2, 0, 1000,
		false) == 0);
	kthread_stop(task);
	iounmap(registers);
	pci_dev_put(card);
}


/* #pragma mark - memory for the card */


#ifdef R5_WITH_LINUX
static void
look_at_page(dma_addr_t address, void* memory)
{
	CHECK(host_card_sees(address, true) == memory);
}
#endif


static void
test_dma_mode(int mode)
{
	struct pci_dev* card;
	struct device* device;
	struct page* page = alloc_page(GFP_KERNEL);
	struct sg_table table;
	struct scatterlist* entry;
	dma_addr_t address;
	dma_addr_t second;
	char* memory;
	int i;
	bool translated = mode == LX_HAIKU_DMA_TRANSLATED;

	host_dma_mode(mode);
	card = pci_get_domain_bus_and_slot(0, 1, 0);
	device = &card->dev;
	CHECK(device_iommu_mapped(device) == (mode != LX_HAIKU_DMA_NO_IOMMU));
	/* the memory of this PC is above 4 GiB, and a card starts with 32 bits */
	address = dma_map_page(device, page, 0, PAGE_SIZE, DMA_TO_DEVICE);
	CHECK((dma_mapping_error(device, address) == 0) == translated);
	if (translated)
		dma_unmap_page(device, address, PAGE_SIZE, DMA_TO_DEVICE);
	CHECK(dma_set_mask_and_coherent(device, DMA_BIT_MASK(8)) == -EIO);
	CHECK(dma_set_mask_and_coherent(device, DMA_BIT_MASK(39)) == 0);

	/* one page, from the middle */
	memory = page_address(page);
	strscpy(memory + 100, "for the card", 20);
	address = dma_map_page(device, page, 100, 200, DMA_TO_DEVICE);
	CHECK(dma_mapping_error(device, address) == 0);
	CHECK((address == page_to_phys(page) + 100) == !translated);
	CHECK(strcmp(host_card_sees(address, false), "for the card") == 0);
	CHECK((host_card_sees(address, true) == NULL) == translated);
	second = dma_map_single(device, memory, PAGE_SIZE, DMA_FROM_DEVICE);
	CHECK(dma_mapping_error(device, second) == 0);
	*host_card_sees(second, true) = 'x';
	CHECK(memory[0] == 'x');
	dma_unmap_page(device, address, 200, DMA_TO_DEVICE);
	if (translated)
		CHECK(host_card_sees(address, false) == NULL);
	dma_unmap_single(device, second, PAGE_SIZE, DMA_FROM_DEVICE);
	__free_page(page);

	/* more than alloc_pages() gives at once */
	memory = dma_alloc_coherent(device, 8 * SZ_1M, &address, GFP_KERNEL);
	CHECK(memory != NULL && memory[8 * SZ_1M - 1] == 0);
	dma_free_coherent(device, 8 * SZ_1M, memory, address);
	CHECK(dma_alloc_coherent(device, ~0ul, &address, GFP_KERNEL) == NULL);

#ifdef R5_WITH_LINUX
	test_ttm_addresses(device, false, look_at_page);
#endif

	/* a list of pieces, and one that stops halfway */
	CHECK(sg_alloc_table(&table, 200, GFP_KERNEL) == 0);
	for_each_sgtable_sg(&table, entry, i) {
		sg_set_page(entry, alloc_pages(GFP_KERNEL, i % 3), PAGE_SIZE << i % 3,
			0);
		*(int*)sg_virt(entry) = i;
	}
	if (translated) {
		host_dma_allow(150);
		CHECK(dma_map_sgtable(device, &table, DMA_BIDIRECTIONAL, 0) == -ENOMEM);
		host_dma_allow(20);
		CHECK(dma_map_sg(device, table.sgl, 200, DMA_BIDIRECTIONAL) == 0);
		host_dma_allow(-1);
		/* what was mapped before it failed was given back */
		CHECK(host_dma_left() == 2);
	}
	CHECK(dma_map_sgtable(device, &table, DMA_BIDIRECTIONAL, 0) == 0);
	for_each_sgtable_dma_sg(&table, entry, i) {
		CHECK(sg_dma_len(entry) == entry->length);
		CHECK(*(int*)host_card_sees(sg_dma_address(entry), true) == i);
	}
	CHECK(i == 200);
	dma_unmap_sgtable(device, &table, DMA_BIDIRECTIONAL, 0);
	for_each_sgtable_sg(&table, entry, i)
		__free_pages(sg_page(entry), i % 3);
	sg_free_table(&table);

	/* memory that both use */
	memory = dma_alloc_coherent(device, 3 * PAGE_SIZE, &address, GFP_KERNEL);
	CHECK(memory != NULL && PAGE_ALIGNED(address));
	for (i = 0; i < 3 * PAGE_SIZE && memory[i] == 0; i++)
		;
	CHECK(i == 3 * PAGE_SIZE);
	strscpy(memory + 2 * PAGE_SIZE, "both", 8);
	CHECK(strcmp(host_card_sees(address + 2 * PAGE_SIZE, true), "both") == 0);
	dma_free_coherent(device, 3 * PAGE_SIZE, memory, address);
	dma_free_coherent(device, PAGE_SIZE, NULL, 0);
	if (translated) {
		host_dma_allow(0);
		CHECK(dma_alloc_coherent(device, PAGE_SIZE, &address, GFP_KERNEL)
			== NULL);
		host_dma_allow(-1);
	}
	pci_dev_put(card);
	lx_pci_exit();
	CHECK(host_dma_left() == 0);
}


/* #pragma mark - interrupts */


static struct {
	struct mutex lock;
	int handled;
	int slow;
	int pause;		/* ms */
	int alive;
	int inside;
	bool from_handler;
	bool stop;
	/* asked for by the handler; then "inside" must be 0 */
	struct tasklet_struct tasklet;
	struct irq_work work;
	int asks;
	int tasklets;
	int works;
} sState;


static void
after_handler(struct tasklet_struct* tasklet)
{
	CHECK(READ_ONCE(sState.inside) == 0);
	WRITE_ONCE(sState.tasklets, sState.tasklets + 1);
}


static void
work_after_handler(struct irq_work* work)
{
	CHECK(READ_ONCE(sState.inside) == 0);
	WRITE_ONCE(sState.works, sState.works + 1);
}


static irqreturn_t
handle(int irq, void* data)
{
	/* a lock and a pause: this must be a thread */
	CHECK(atomic_inc_return((atomic_t*)&sState.inside) == 1);
	CHECK(READ_ONCE(sState.alive) == 1 && data == &sState);
	mutex_lock(&sState.lock);
	for (int i = 0; i < sState.asks; i++) {
		tasklet_schedule(&sState.tasklet);
		CHECK(irq_work_queue(&sState.work));
	}
	if (sState.pause != 0)
		msleep(sState.pause);
	sState.handled++;
	mutex_unlock(&sState.lock);
	if (sState.from_handler) {
		synchronize_irq(irq);
		disable_irq_nosync(irq);
		enable_irq(irq);
	}
	atomic_dec((atomic_t*)&sState.inside);
	return sState.slow >= 0 ? IRQ_WAKE_THREAD : IRQ_HANDLED;
}


static irqreturn_t
handle_slow(int irq, void* data)
{
	sState.slow++;
	return IRQ_HANDLED;
}


static int
handled(void)
{
	int count;

	mutex_lock(&sState.lock);
	count = sState.handled;
	mutex_unlock(&sState.lock);
	return count;
}


static int
keep_interrupting(void* data)
{
	long* sent = data;

	while (!READ_ONCE(sState.stop)) {
		if (host_card_interrupt())
			WRITE_ONCE(*sent, *sent + 1);
		cond_resched();
	}
	return 0;
}


static int
switch_on_slowly(void* irq)
{
	host_slow_signals(30);
	enable_irq((long)irq);
	host_slow_signals(0);
	return 0;
}


static void
test_interrupts(void)
{
	struct pci_dev* card = pci_get_domain_bus_and_slot(0, 1, 0);
	struct task_struct* task;
	int irq;
	int before;
	int i;
	long sent = 0;

	mutex_init(&sState.lock);
	sState.slow = -1;
	sState.alive = 1;
	CHECK(request_irq(card->irq, handle, IRQF_SHARED, "line", &sState)
		== -EOPNOTSUPP);
	CHECK(pci_alloc_irq_vectors(card, 2, 4, PCI_IRQ_ALL_TYPES) == -ENOSPC);
	CHECK(pci_alloc_irq_vectors(card, 1, 4, PCI_IRQ_ALL_TYPES) == 1);
	irq = pci_irq_vector(card, 0);
	CHECK(irq > 0 && pci_irq_vector(card, 1) == -EINVAL);
	CHECK(pci_dev_msi_enabled(card));
	CHECK(request_irq(irq, NULL, 0, "none", &sState) == -EINVAL);
	CHECK(request_irq(irq, handle, 0, "card", &sState) == 0);
	CHECK(request_irq(irq, handle, 0, "twice", &sState) == -EBUSY);

	/* what came before the call has been handled after it */
	for (i = 0; i < 300; i++) {
		sState.pause = i % 100 == 0 ? 5 : 0;
		before = handled();
		CHECK(host_card_interrupt());
		synchronize_irq(irq);
		CHECK(handled() == before + 1);
	}
	sState.pause = 0;

	/* what the handler asks for, also twice, begins once and after it */
	tasklet_setup(&sState.tasklet, after_handler);
	init_irq_work(&sState.work, work_after_handler);
	sState.tasklets = sState.works = 0;
	sState.asks = 2;
	sState.pause = 5;
	for (i = 1; i <= 20; i++) {
		CHECK(host_card_interrupt());
		synchronize_irq(irq);
		irq_work_sync(&sState.work);
		tasklet_unlock_wait(&sState.tasklet);
		for (before = 0; READ_ONCE(sState.tasklets) < i && before < 1000; before++)
			msleep(1);
		CHECK(READ_ONCE(sState.tasklets) == i && READ_ONCE(sState.works) == i);
	}
	sState.asks = sState.pause = 0;

	/* asked for while it is off; the driver counts it back by itself, as i915 */
	tasklet_disable(&sState.tasklet);
	tasklet_schedule(&sState.tasklet);
	msleep(10);
	CHECK(READ_ONCE(sState.tasklets) == 20);
	atomic_dec(&sState.tasklet.count);
	tasklet_schedule(&sState.tasklet);
	for (before = 0; READ_ONCE(sState.tasklets) < 21 && before < 1000; before++)
		msleep(1);
	CHECK(READ_ONCE(sState.tasklets) == 21);
	/* and with the layer's own call */
	tasklet_disable(&sState.tasklet);
	tasklet_schedule(&sState.tasklet);
	msleep(10);
	CHECK(READ_ONCE(sState.tasklets) == 21);
	tasklet_enable(&sState.tasklet);
	for (before = 0; READ_ONCE(sState.tasklets) < 22 && before < 1000; before++)
		msleep(1);
	CHECK(READ_ONCE(sState.tasklets) == 22);
	tasklet_kill(&sState.tasklet);

	/* switched off twice: what comes waits until it is on again */
	before = handled();
	disable_irq(irq);
	disable_irq_nosync(irq);
	CHECK(host_card_interrupt() && host_card_interrupt());
	msleep(10);
	synchronize_irq(irq);
	enable_irq(irq);
	msleep(10);
	CHECK(handled() == before);
	enable_irq(irq);
	synchronize_irq(irq);
	CHECK(handled() == before + 1);
	/* on again without anything new */
	disable_irq(irq);
	enable_irq(irq);
	msleep(5);
	CHECK(handled() == before + 1);
	host_expect_warnings(1);
	enable_irq(irq);
	host_expect_warnings(0);

	/* the handler itself uses these calls */
	sState.from_handler = true;
	CHECK(host_card_interrupt());
	synchronize_irq(irq);
	CHECK(handled() == before + 2);
	sState.from_handler = false;
	CHECK(strcmp(free_irq(irq, &sState), "card") == 0);
	CHECK(!host_card_interrupt());

	/* it goes while another thread is switching it on */
	for (i = 0; i < 3; i++) {
		CHECK(request_irq(irq, handle, 0, "card", &sState) == 0);
		disable_irq(irq);
		task = kthread_run(switch_on_slowly, (void*)(long)irq, "slow");
		msleep(10);
		free_irq(irq, &sState);
		msleep(40);
		kthread_stop(task);
	}

	/* the second handler, for slow work */
	sState.slow = 0;
	CHECK(request_threaded_irq(irq, handle, handle_slow, IRQF_ONESHOT, "slow",
		&sState) == 0);
	CHECK(host_card_interrupt());
	synchronize_irq(irq);
	CHECK(sState.slow == 1);
	free_irq(irq, &sState);
	CHECK(request_threaded_irq(irq, NULL, handle_slow, IRQF_ONESHOT, "slow",
		&sState) == 0);
	CHECK(host_card_interrupt());
	synchronize_irq(irq);
	CHECK(sState.slow == 2);
	free_irq(irq, &sState);
	sState.slow = -1;

	/* the card goes on while handlers come and go */
	sState.stop = false;
	task = kthread_create(keep_interrupting, &sent, "card");
	wake_up_process(task);
	for (i = 0; i < 200; i++) {
		WRITE_ONCE(sState.alive, 1);
		CHECK(request_irq(irq, handle, 0, "card", &sState) == 0);
		if (i % 4 == 0)
			usleep_range(200, 300);
		if (i % 4 == 1) {
			disable_irq(irq);
			before = handled();
			usleep_range(50, 100);
			CHECK(handled() == before);
			enable_irq(irq);
		}
		if (i % 4 == 2)
			synchronize_irq(irq);
		free_irq(irq, &sState);
		WRITE_ONCE(sState.alive, 0);
	}
	/* its thread may not have had a processor yet */
	for (i = 0; READ_ONCE(sent) == 0 && i < 5000; i++)
		msleep(1);
	WRITE_ONCE(sState.stop, true);
	kthread_stop(task);
	CHECK(sent > 0 && sState.inside == 0);
	pci_free_irq_vectors(card);
	CHECK(pci_irq_vector(card, 0) == -EINVAL && !pci_dev_msi_enabled(card));
	pci_dev_put(card);
}


void
test_devices(void)
{
	test_objects();
	test_managed();
}


#ifndef TEST_IN_KERNEL
void
test_card(void)
{
	host_card_plug();
	host_dma_mode(LX_HAIKU_DMA_NO_IOMMU);
	test_devices();
	test_find();
	test_in_use();
	test_config();
	test_reset();
	test_registers();
	lx_pci_exit();
	test_dma_mode(LX_HAIKU_DMA_NO_IOMMU);
	test_dma_mode(LX_HAIKU_DMA_PASS_THROUGH);
	test_dma_mode(LX_HAIKU_DMA_TRANSLATED);
	test_interrupts();
	lx_pci_exit();
	CHECK(host_maps() == 0 && host_dma_left() == 0);
}
#endif	/* TEST_IN_KERNEL */

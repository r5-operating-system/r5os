/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The layer on a card that is really on the PCI bus: QEMU's "edu" device, made
 * to write drivers for (https://www.qemu.org/docs/master/specs/edu.html). It
 * has registers, one interrupt and a copy from and to memory.
 *   -device edu,dma_mask=0xffffffff
 */


#include <linux/scatterlist.h>

#include "test.h"

#define CARD_ID				0x00		/* 0xRRrr00ed */
#define CARD_INVERT			0x04
#define CARD_FACTORIAL		0x08
#define CARD_STATUS			0x20
#define STATUS_BUSY				0x01
#define STATUS_INTERRUPT		0x80
#define CARD_INTERRUPT		0x24		/* what the interrupt is for */
#define CARD_RAISE			0x60
#define CARD_ACKNOWLEDGE	0x64
#define CARD_COPY_FROM		0x80
#define CARD_COPY_TO		0x88
#define CARD_COPY_SIZE		0x90
#define CARD_COPY			0x98
#define COPY_START				0x01
#define COPY_TO_MEMORY			0x02
#define COPY_INTERRUPT			0x04
#define INTERRUPT_COPIED	0x100
#define CARD_BUFFER			0x40000		/* 4096 bytes, only for copies */

/* not the whole page: a copy that is too long shows */
#define COPY_SIZE			(PAGE_SIZE - 64)

static struct {
	void __iomem* registers;
	struct completion came;
	u32 reasons;
	int count;
} sCard;


static irqreturn_t
card_interrupt(int irq, void* data)
{
	u32 reasons = readl(sCard.registers + CARD_INTERRUPT);

	CHECK(data == &sCard);
	if (reasons == 0)
		return IRQ_NONE;
	writel(reasons, sCard.registers + CARD_ACKNOWLEDGE);
	sCard.reasons = reasons;
	sCard.count++;
	complete(&sCard.came);
	return IRQ_HANDLED;
}


/* the next interrupt, and what it is for */
static u32
wait_for_card(void)
{
	if (wait_for_completion_timeout(&sCard.came, 2 * HZ) == 0)
		return 0;
	return sCard.reasons;
}


static void
test_card_registers(struct pci_dev* card)
{
	u32 id = readl(sCard.registers + CARD_ID);
	u32 value;
	u16 command;

	CHECK((id & 0xff) == 0xed);
	writel(0x12345678, sCard.registers + CARD_INVERT);
	CHECK(readl(sCard.registers + CARD_INVERT) == ~0x12345678u);
	writel(5, sCard.registers + CARD_FACTORIAL);
	CHECK(readl_poll_timeout(sCard.registers + CARD_STATUS, value,
		(value & STATUS_BUSY) == 0, 100, 2000000) == 0);
	CHECK(readl(sCard.registers + CARD_FACTORIAL) == 120);

	CHECK(pci_read_config_word(card, PCI_VENDOR_ID, &command) == 0
		&& command == 0x1234);
	pci_read_config_word(card, PCI_COMMAND, &command);
	CHECK((command & PCI_COMMAND_MASTER) != 0
		&& (command & PCI_COMMAND_MEMORY) != 0);
}


static void
test_card_interrupts(int irq)
{
	int before;
	int i;

	for (i = 1; i <= 200; i++) {
		writel(i, sCard.registers + CARD_RAISE);
		CHECK(wait_for_card() == i);
	}
	CHECK(sCard.count == 200);

	/* what comes while it is off is handled when it is on again */
	before = sCard.count;
	disable_irq(irq);
	writel(7, sCard.registers + CARD_RAISE);
	msleep(20);
	CHECK(sCard.count == before);
	enable_irq(irq);
	CHECK(wait_for_card() == 7 && sCard.count == before + 1);

	writel(STATUS_INTERRUPT, sCard.registers + CARD_STATUS);
	writel(6, sCard.registers + CARD_FACTORIAL);
	CHECK(wait_for_card() != 0);
	CHECK(readl(sCard.registers + CARD_FACTORIAL) == 720);
	writel(0, sCard.registers + CARD_STATUS);
}


static void
copy(dma_addr_t from, dma_addr_t to, size_t size, u32 direction)
{
	writeq(from, sCard.registers + CARD_COPY_FROM);
	writeq(to, sCard.registers + CARD_COPY_TO);
	writeq(size, sCard.registers + CARD_COPY_SIZE);
	writel(COPY_START | COPY_INTERRUPT | direction,
		sCard.registers + CARD_COPY);
	CHECK((wait_for_card() & INTERRUPT_COPIED) != 0);
}


/* memory that the card and the processor both keep */
static void
test_card_memory(struct pci_dev* card)
{
	dma_addr_t address;
	u8* memory = dma_alloc_coherent(&card->dev, 2 * PAGE_SIZE, &address,
		GFP_KERNEL);
	int wrong = 0;
	int i;

	CHECK(memory != NULL);
	if (memory == NULL)
		return;
	CHECK(address + 2 * PAGE_SIZE <= 1ull << 32);
	for (i = 0; i < COPY_SIZE; i++)
		memory[i] = i * 7 + 1;
	copy(address, CARD_BUFFER, COPY_SIZE, 0);
	copy(CARD_BUFFER, address + PAGE_SIZE, COPY_SIZE, COPY_TO_MEMORY);
	for (i = 0; i < COPY_SIZE; i++) {
		if (memory[PAGE_SIZE + i] != (u8)(i * 7 + 1))
			wrong++;
	}
	for (; i < PAGE_SIZE; i++) {
		if (memory[PAGE_SIZE + i] != 0)
			wrong++;
	}
	CHECK(wrong == 0);
	dma_free_coherent(&card->dev, 2 * PAGE_SIZE, memory, address);
}


/* loose pages in a list, seen by the processor through a mapping of a type */
static void
test_card_pages(struct pci_dev* card, pgprot_t type)
{
	enum { COUNT = 8 };
	struct page* pages[COUNT];
	struct scatterlist* entry;
	struct sg_table table;
	u32* mapped;
	int wrong = 0;
	int i, j;

	for (i = 0; i < COUNT; i++) {
		pages[i] = alloc_page(GFP_KERNEL | __GFP_DMA32 | __GFP_ZERO);
		CHECK(pages[i] != NULL);
	}
	mapped = vmap(pages, COUNT, VM_MAP, type);
	CHECK(mapped != NULL);
	if (mapped == NULL)
		goto free;
	CHECK(sg_alloc_table(&table, COUNT, GFP_KERNEL) == 0);
	/* the last page first */
	for_each_sg(table.sgl, entry, COUNT, i)
		sg_set_page(entry, pages[COUNT - 1 - i], PAGE_SIZE, 0);
	CHECK(dma_map_sgtable(&card->dev, &table, DMA_BIDIRECTIONAL, 0) == 0);

	/* page 0 goes to all the others */
	for (i = 0; i < COPY_SIZE / 4; i++)
		mapped[i] = i * 0x01010101u + 3;
	wmb();
	copy(sg_dma_address(&table.sgl[COUNT - 1]), CARD_BUFFER, COPY_SIZE, 0);
	for_each_sg(table.sgl, entry, COUNT - 1, i)
		copy(CARD_BUFFER, sg_dma_address(entry), COPY_SIZE, COPY_TO_MEMORY);
	for (j = 1; j < COUNT; j++) {
		for (i = 0; i < PAGE_SIZE / 4; i++) {
			u32 expected = i < COPY_SIZE / 4 ? i * 0x01010101u + 3 : 0;

			if (mapped[j * PAGE_SIZE / 4 + i] != expected)
				wrong++;
		}
	}
	CHECK(wrong == 0);
	dma_unmap_sgtable(&card->dev, &table, DMA_BIDIRECTIONAL, 0);
	sg_free_table(&table);
	vunmap(mapped);
	/* the pages are as usual again */
	for (j = 1; j < COUNT; j++)
		CHECK(((u32*)page_address(pages[j]))[1] == 0x01010101 + 3);

free:
	for (i = 0; i < COUNT; i++)
		__free_page(pages[i]);
}


#ifdef R5_WITH_LINUX
/* the card finds the page that TTM says, and writes in it */
static void
look_at_page(dma_addr_t address, void* memory)
{
	static u32 sNumber;
	u32* words = memory;
	int wrong = 0;
	int i;

	sNumber += 1000;
	for (i = 0; i < 16; i++)
		words[i] = sNumber + i;
	wmb();
	copy(address, CARD_BUFFER, 64, 0);
	copy(CARD_BUFFER, address + PAGE_SIZE / 2, 64, COPY_TO_MEMORY);
	for (i = 0; i < 16; i++)
		wrong += words[PAGE_SIZE / 8 + i] != sNumber + i;
	CHECK(wrong == 0);
}
#endif


void
test_qemu_card(void)
{
	struct pci_dev* card = pci_get_device(0x1234, 0x11e8, NULL);
	void __iomem* part;
	int irq;

	CHECK(card != NULL);
	if (card == NULL) {
		pr_info("no card: start QEMU with -device edu,dma_mask=0xffffffff\n");
		return;
	}
	CHECK(pci_enable_device(card) == 0);
	pci_set_master(card);
	CHECK(pci_resource_len(card, 0) == SZ_1M);
	CHECK(dma_set_mask_and_coherent(&card->dev, DMA_BIT_MASK(32)) == 0);
	pr_info("the card is at %s, its addresses are %s\n", pci_name(card),
		dma_max_mapping_size(&card->dev) == SIZE_MAX ? "the memory's own"
			: "translated");
	sCard.registers = ioremap(pci_resource_start(card, 0),
		pci_resource_len(card, 0));
	CHECK(sCard.registers != NULL);
	if (sCard.registers == NULL)
		goto out;
	init_completion(&sCard.came);
	sCard.count = 0;
	sCard.reasons = 0;
	test_card_registers(card);

	CHECK(pci_alloc_irq_vectors(card, 1, 1, PCI_IRQ_ALL_TYPES) == 1);
	irq = pci_irq_vector(card, 0);
	CHECK(request_irq(irq, card_interrupt, 0, "edu", &sCard) == 0);
	test_card_interrupts(irq);
	test_card_memory(card);
	test_card_pages(card, PAGE_KERNEL);
	test_card_pages(card, pgprot_writecombine(PAGE_KERNEL));
	test_card_pages(card, pgprot_noncached(PAGE_KERNEL));
	/* the same place in another order of types */
	test_card_pages(card, PAGE_KERNEL);
#ifdef R5_WITH_LINUX
	test_ttm_addresses(&card->dev, true, look_at_page);
#endif
	free_irq(irq, &sCard);
	pci_free_irq_vectors(card);
	/* registers that do not begin at a page: the mapping goes all the same */
	part = ioremap(pci_resource_start(card, 0) + CARD_INVERT, 4);
	CHECK(part != NULL);
	if (part != NULL) {
		writel(0x12345678, part);
		CHECK(readl(sCard.registers + CARD_INVERT) == ~0x12345678u);
		iounmap(part);
	}
	iounmap(sCard.registers);

out:
	pci_disable_device(card);
	pci_dev_put(card);
	lx_pci_exit();
}

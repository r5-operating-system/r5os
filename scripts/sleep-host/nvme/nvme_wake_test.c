/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The real nvme_ctrlr.c through starts, sleeps and wakes, with a controller
 * that is played here: that another disk is never taken for the first one, and
 * that a wake allocates nothing. The commands themselves (nvme_admin.c,
 * nvme_qpair.c) and nvme_disk.cpp are not run. Start:
 * scripts/test-sleep-order.sh, which compiles nvme_ctrlr.c with malloc() and
 * calloc() renamed to the counted ones below.
 */

#include "nvme_internal.h"

#include <stdio.h>


struct disk {
	const char*	serial;
	const char*	model;
	uint32_t	namespaces;
	uint64_t	blocks;
	uint32_t	sector_size;
};

static struct nvme_registers sRegisters;
static struct pci_device sDevice;
static struct disk sDisk;
static bool sIdentifyFails;
static bool sIntel;
static int sAllocations;
static int sAllocationsLeft = -1;
	// this many succeed; -1: all
static int sLive;
static int sFailedQueues;
static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s nvme: %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


//	#pragma mark - memory


static bool
may_allocate(void)
{
	sAllocations++;
	if (sAllocationsLeft == 0)
		return false;
	if (sAllocationsLeft > 0)
		sAllocationsLeft--;
	return true;
}


void*
host_malloc(size_t size)
{
	// struct nvme_ctrlr has to start on a page
	void* memory = NULL;
	if (!may_allocate() || posix_memalign(&memory, PAGE_SIZE, size) != 0)
		return NULL;
	return memory;
}


void*
host_calloc(size_t count, size_t size)
{
	return may_allocate() ? calloc(count, size) : NULL;
}


void*
nvme_malloc_node(size_t size, size_t align, unsigned int node)
{
	void* memory = NULL;
	if (!may_allocate())
		return NULL;
	if (posix_memalign(&memory, align < 64 ? 64 : align, size) != 0)
		return NULL;
	sLive++;
	return memory;
}


void
nvme_free(void* memory)
{
	if (memory != NULL)
		sLive--;
	free(memory);
}


//	#pragma mark - the controller


void
host_register_written(void)
{
	sRegisters.csts.bits.rdy = sRegisters.cc.bits.en;
	sRegisters.csts.bits.shst = sRegisters.cc.bits.shn != 0
		? NVME_SHST_COMPLETE : 0;
}


static void
lose_power(void)
{
	sRegisters.cc.raw = 0;
	host_register_written();
}


int
nvme_admin_identify_ctrlr(struct nvme_ctrlr* controller,
	struct nvme_ctrlr_data* data)
{
	if (sIdentifyFails)
		return EIO;
	memset(data->sn, ' ', sizeof(data->sn));
	memcpy(data->sn, sDisk.serial, strlen(sDisk.serial));
	memset(data->mn, ' ', sizeof(data->mn));
	memcpy(data->mn, sDisk.model, strlen(sDisk.model));
	data->nn = sDisk.namespaces;
	data->vid = sIntel ? NVME_PCI_VID_INTEL : 0x1234;
	return 0;
}


int
nvme_ns_construct(struct nvme_ctrlr* controller, struct nvme_ns* ns,
	unsigned int id)
{
	ns->ctrlr = controller;
	ns->id = id;
	ns->sector_size = sDisk.sector_size;
	controller->nsdata[id - 1].nsze = sDisk.blocks;
	return 0;
}


int
nvme_admin_get_feature(struct nvme_ctrlr* controller, enum nvme_feat_sel sel,
	enum nvme_feat feature, uint32_t cdw11, uint32_t* attributes)
{
	*attributes = 3 << 16 | 3;
	return 0;
}


int
nvme_admin_set_feature(struct nvme_ctrlr* controller, bool save,
	enum nvme_feat feature, uint32_t cdw11, uint32_t cdw12, uint32_t cdw13,
	uint32_t cdw14, uint32_t cdw15, void* buffer, uint32_t length,
	uint32_t* attributes)
{
	if (attributes != NULL)
		*attributes = 3 << 16 | 3;
	return 0;
}


int
nvme_admin_get_log_page(struct nvme_ctrlr* controller, uint8_t page,
	uint32_t nsid, void* payload, uint32_t size)
{
	memset(payload, 0xff, size);
	return 0;
}


int
nvme_admin_create_ioq(struct nvme_ctrlr* controller, struct nvme_qpair* queue,
	enum nvme_io_queue_type type)
{
	return 0;
}


int
nvme_admin_delete_ioq(struct nvme_ctrlr* controller, struct nvme_qpair* queue,
	enum nvme_io_queue_type type)
{
	return 0;
}


int
nvme_qpair_construct(struct nvme_ctrlr* controller, struct nvme_qpair* queue,
	enum nvme_qprio priority, uint16_t entries, uint16_t trackers)
{
	queue->ctrlr = controller;
	queue->entries = entries;
	return 0;
}


void nvme_qpair_destroy(struct nvme_qpair* queue) {}
void nvme_qpair_enable(struct nvme_qpair* queue) { queue->enabled = true; }
void nvme_qpair_disable(struct nvme_qpair* queue) { queue->enabled = false; }
void nvme_qpair_reset(struct nvme_qpair* queue) {}


void
nvme_qpair_fail(struct nvme_qpair* queue)
{
	sFailedQueues++;
}


int
nvme_qpair_submit_request(struct nvme_qpair* queue, struct nvme_request* request)
{
	return 0;
}


struct nvme_request*
nvme_request_allocate_null(struct nvme_qpair* queue, nvme_cmd_cb callback,
	void* argument)
{
	static struct nvme_request sRequest;
	return &sRequest;
}


unsigned int
nvme_ctrlr_get_quirks(struct pci_device* device)
{
	return 0;
}


int
nvme_pcicfg_map_bar(void* device, unsigned int bar, bool readOnly,
	void** address)
{
	*address = &sRegisters;
	return 0;
}


int
nvme_pcicfg_unmap_bar(void* device, unsigned int bar, void* address)
{
	return 0;
}


int
nvme_pcicfg_read32(struct pci_device* device, uint32_t* value, uint32_t offset)
{
	*value = 0;
	return 0;
}


int
nvme_pcicfg_write32(struct pci_device* device, uint32_t value, uint32_t offset)
{
	return 0;
}


void
nvme_log(enum nvme_log_level level, const char* format, ...)
{
}


void
__nvme_panic(const char* function, const char* format, ...)
{
	printf("FAIL nvme: panic in %s\n", function);
	exit(1);
}


// What is only used to change a disk, or with a memory buffer in the controller.
int nvme_pcicfg_map_bar_write_combine(void* device, unsigned int bar,
	void** address) { return EIO; }
void nvme_pcicfg_get_bar_addr_len(void* device, unsigned int bar,
	uint64_t* address, uint64_t* size) { *address = *size = 0; }
int nvme_admin_attach_ns(struct nvme_ctrlr* controller, uint32_t nsid,
	struct nvme_ctrlr_list* list) { return EIO; }
int nvme_admin_detach_ns(struct nvme_ctrlr* controller, uint32_t nsid,
	struct nvme_ctrlr_list* list) { return EIO; }
int nvme_admin_create_ns(struct nvme_ctrlr* controller,
	struct nvme_ns_data* data, unsigned int* nsid) { return EIO; }
int nvme_admin_delete_ns(struct nvme_ctrlr* controller, unsigned int nsid)
	{ return EIO; }
int nvme_admin_format_nvm(struct nvme_ctrlr* controller, unsigned int nsid,
	struct nvme_format* format) { return EIO; }
int nvme_admin_fw_commit(struct nvme_ctrlr* controller,
	const struct nvme_fw_commit* commit) { return EIO; }
int nvme_admin_fw_image_dl(struct nvme_ctrlr* controller, void* firmware,
	uint32_t size, uint32_t offset) { return EIO; }
struct nvme_request* nvme_request_allocate_contig(struct nvme_qpair* queue,
	void* buffer, uint32_t size, nvme_cmd_cb callback, void* argument)
	{ return NULL; }


//	#pragma mark - the tests


static const struct disk kFirst = { "S1", "Disk", 2, 1000, 512 };


static struct nvme_ctrlr*
start(void)
{
	sDisk = kFirst;
	lose_power();
	struct nvme_ctrlr* controller = nvme_ctrlr_attach(&sDevice, NULL);
	if (controller == NULL)
		return NULL;
	return controller;
}


static int
sleep_and_wake(struct nvme_ctrlr* controller, struct disk disk)
{
	if (nvme_ctrlr_suspend(controller) != 0)
		return -2;
	lose_power();
	sDisk = disk;
	return nvme_ctrlr_resume(controller);
}


static void
test_other(const char* what, struct disk other)
{
	char text[200];
	struct nvme_ctrlr* controller = start();
	nvme_ioqp_get(controller, 0, 0);

	sFailedQueues = 0;
	int first = sleep_and_wake(controller, other);
	snprintf(text, sizeof(text), "%s: not taken for the first disk", what);
	check(first == -1 && controller->failed && sFailedQueues >= 2, text);

	int second = sleep_and_wake(controller, other);
	snprintf(text, sizeof(text), "%s: nor after a second sleep", what);
	check(second == -1 && controller->failed, text);

	int back = sleep_and_wake(controller, kFirst);
	snprintf(text, sizeof(text), "%s: nor when the first one is back", what);
	check(back == -1 && controller->failed, text);
	nvme_ctrlr_detach(controller);
}


int
main()
{
	struct nvme_ctrlr* controller = start();
	check(controller != NULL && nvme_ioqp_get(controller, 0, 0) != NULL,
		"starts");
	sAllocations = 0;
	sAllocationsLeft = 0;
	check(sleep_and_wake(controller, kFirst) == 0 && !controller->failed,
		"the same disk wakes when there is no memory");
	check(sleep_and_wake(controller, kFirst) == 0 && !controller->failed,
		"and once more");
	check(sAllocations == 0, "a wake asks for no memory");

	sIdentifyFails = true;
	check(sleep_and_wake(controller, kFirst) == -1 && controller->failed,
		"a disk that does not tell what it is fails");
	sIdentifyFails = false;
	check(sleep_and_wake(controller, kFirst) == 0 && !controller->failed,
		"and works again after the next wake");
	sAllocationsLeft = -1;
	nvme_ctrlr_detach(controller);

	sIntel = true;
	controller = start();
	sAllocations = 0;
	check(sleep_and_wake(controller, kFirst) == 0 && sAllocations == 0,
		"a disk with Intel's log pages asks for no memory either");
	nvme_ctrlr_detach(controller);
	sIntel = false;

	struct disk other = kFirst;
	other.serial = "S2";
	test_other("another serial number", other);
	other = kFirst;
	other.model = "Disc";
	test_other("another model", other);
	other = kFirst;
	other.blocks++;
	test_other("another size", other);
	other = kFirst;
	other.sector_size = 4096;
	test_other("another block size", other);

	// No memory at the start: no controller, and nothing left behind.
	int tries = 0;
	do {
		sAllocationsLeft = tries++;
		controller = start();
	} while (controller == NULL && tries < 50);
	sAllocationsLeft = -1;
	check(controller != NULL && tries > 2,
		"starts only with all memory it needs");
	nvme_ctrlr_detach(controller);
	check(sLive == 0, "gives all its memory back");
	return sFailures == 0 ? 0 : 1;
}

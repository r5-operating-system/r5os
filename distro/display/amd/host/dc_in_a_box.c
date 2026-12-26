/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * "Display Core in a box": runs libr5display with the AMD engine on the PC
 * against a fake 5625U (Green Sardine, DCN 2.1). The fake chip answers
 * register reads from a Linux register dump of the same laptop, models the
 * few status bits Display Core waits on, and records every register access
 * in the mmiotrace format of the Linux capture, so the two can be compared
 * with the same tools.
 *
 *   dc-in-a-box <data dir> <out dir> [iommu|noiommu]
 *
 * <data dir>: vbios-15e7.rom, edid-hdmi-*.bin, edid-edp-*.bin,
 * linux-first-reads.txt (the first read of each register in the Linux
 * trace), linux-state-<mode>.txt and firmware/amdgpu/green_sardine_dmcub.bin.
 * <out dir> gets trace.txt (all accesses), log.txt (the engine's log) and
 * state.txt (the end state of every register written or read).
 */
#include "R5Display.h"
#include "R5DisplayAmd.h"

#include "renoir_ip_offset.h"
#include "dcn/dcn_2_1_0_offset.h"
#include "mp/mp_12_0_0_offset.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BAR_BASE 0xd0500000u	/* BAR 5 of the 5625U, as in the Linux trace */
#define BAR_SIZE (1u << 20)

#define DCN_REG(name) ((DCN_BASE__INST0_SEG2 + mm##name) * 4u)
#define DCN_REG0(name) ((DCN_BASE__INST0_SEG0 + mm##name) * 4u)
#define DCN_REG1(name) ((DCN_BASE__INST0_SEG1 + mm##name) * 4u)
/* Display Core addresses the SMU mailbox through MP0_BASE (0x16000);
 * renoir_ip_offset.h's MP1_BASE__INST0_SEG0 macro says 0x16200. */
/* The segment table Display Core itself uses for DCN 2.1 (DMU_BASE in
 * renoir_ip_offset.h, dcn21_resource.c BASE_INNER); DCN_BASE there gives
 * segment 3 as 0. */
#define DCN_REGX(name) 	((DMU_BASE.instance[0].segment[mm##name##_BASE_IDX] + mm##name) * 4u)
#define MP1_REG(name) ((MP0_BASE__INST0_SEG0 + mm##name) * 4u)

struct chip {
	uint32_t value[BAR_SIZE / 4];
	uint8_t known[BAR_SIZE / 4];	/* 1: Linux dump, 2: written */
	uint64_t timeNs;
	FILE *trace;
	FILE *log;
	uint32_t writes, reads, smuMessages;

	/* GPU memory: a bump allocator in the VRAM window */
	uint64_t fbStart;
	uint64_t nextVram;
	bool dead;	/* the GPU fell off the bus (BOX_SLEEP_DEAD) */

	const char *dataDir;
	uint8_t vbios[1 << 17];
	size_t vbiosSize;
	uint8_t edidHdmi[512], edidEdp[512];
	uint8_t dpcd[0x100000];		/* the panel's DPCD, from the Linux trace */
	uint32_t dpcdWrites;
	uint8_t edidSegment, edidOffset;
	uint32_t i2cAuxRequests;
	size_t edidHdmiSize, edidEdpSize;
	const char *mode;
};

static struct chip *sChip;


static void
chip_log(struct chip *c, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vfprintf(c->log, fmt, args);
	va_end(args);
	fputc('\n', c->log);
}


static void
trace(struct chip *c, char kind, uint32_t byte, uint32_t value)
{
	fprintf(c->trace, "%c 4 %llu.%06llu 1 0x%x 0x%x 0x0 0\n", kind,
		(unsigned long long)(c->timeNs / 1000000000ull),
		(unsigned long long)((c->timeNs / 1000ull) % 1000000ull),
		BAR_BASE + byte, value);
}


/* --- Behaviour of the registers Display Core waits on ---------------------- */

static uint32_t
model_read(struct chip *c, uint32_t byte, uint32_t stored)
{
	/* Power domains: status follows POWER_GATE of the config register.
	 * DOMAINn_PG_CONFIG at 0xd500 + 8n, status 4 bytes later (n 0..7),
	 * and 16..18 (DSC) at 0xd584 + 8(n-16). On: 0x10000000, gated:
	 * 0x80000000 (the values in the Linux trace). */
	if (byte >= 0xd504 && byte <= 0xd53c && (byte & 7) == 4) {
		uint32_t config = c->value[(byte - 4) / 4];
		return (config & 0x100) ? 0x80000000u : 0x10000000u;
	}
	if (byte >= 0xd588 && byte <= 0xd598 && (byte & 7) == 0) {
		uint32_t config = c->value[(byte - 4) / 4];
		return (config & 0x100) ? 0x80000000u : 0x10000000u;
	}

	/* R5 has no IOMMU driver: the display's rIOMMU path is never active
	 * (R5's own stick logs: "riommu NOT ACTIVE"). The Linux trace had it
	 * on. In noiommu mode the box answers as R5's hardware does. */
	if (byte == DCN_REGX(DCHVM_RIOMMU_STAT0) && strcmp(c->mode, "noiommu") == 0)
		return 0;

	/* The DMCUB is there on Green Sardine (fuse DC_DMCUB_ENABLE); the Linux
	 * dumps do not hold this register. */
	if (byte == DCN_REG(CC_DC_PIPE_DIS))
		return stored | (1u << 16);

	/* DMCUB: the firmware takes every command at once and has finished
	 * its auto load (SCRATCH0 3) once it is enabled. */
	if (byte == DCN_REG(DMCUB_INBOX1_RPTR))
		return c->value[DCN_REG(DMCUB_INBOX1_WPTR) / 4];
	if (byte == DCN_REG(DMCUB_SCRATCH0)) {
		uint32_t cntl = c->value[DCN_REG(DMCUB_CNTL) / 4];
		return (cntl & (1u << 16)) ? 3u : stored;
	}
	return stored;
}


static void
model_write(struct chip *c, uint32_t byte, uint32_t value)
{
	/* The SMU's VBIOS mailbox (rn_clk_mgr_vbios_smu.c): message 67,
	 * parameter 83, answer 91. Answer OK; the parameter comes back as the
	 * value set, except for the two questions. */
	if (byte == MP1_REG(MP1_SMN_C2PMSG_67)) {
		static const char *names[] = { "?", "Test", "GetSmuVersion",
			"PowerUpGfx", "SetDispclk", "SetDprefclk", "PowerDownGfx",
			"SetDppclk", "SetHardMinDcfclk", "SetMinDeepSleepDcfclk",
			"SetPhyclkVoltageByFreq", "GetFclkFrequency", "SetDisplayCount",
			"EnableTmdp48MHzRefclkPwrDown", "UpdatePmeRestore",
			"IsPeriodicRetrainingDisabled" };
		uint32_t param = c->value[MP1_REG(MP1_SMN_C2PMSG_83) / 4];
		chip_log(c, "smu: %s(%u) at %llu us",
			value < 16 ? names[value] : "?", param,
			(unsigned long long)(c->timeNs / 1000));
		c->smuMessages++;
		if (value == 2)
			c->value[MP1_REG(MP1_SMN_C2PMSG_83) / 4] = 0x404800;
		else if (value == 15)
			c->value[MP1_REG(MP1_SMN_C2PMSG_83) / 4] = 1;
		c->value[MP1_REG(MP1_SMN_C2PMSG_91) / 4] = 1;
	}
}


/* --- Host services ----------------------------------------------------------- */

static uint32_t
host_read32(void *cookie, uint32_t byte)
{
	struct chip *c = cookie;
	c->timeNs += 1000;
	if (byte >= BAR_SIZE || c->dead)
		return 0xffffffff;
	uint32_t v = model_read(c, byte, c->value[byte / 4]);
	c->reads++;
	trace(c, 'R', byte, v);
	return v;
}


static void
host_write32(void *cookie, uint32_t byte, uint32_t value)
{
	struct chip *c = cookie;
	c->timeNs += 1000;
	if (byte >= BAR_SIZE || c->dead)
		return;
	c->value[byte / 4] = value;
	c->known[byte / 4] = 2;
	c->writes++;
	trace(c, 'W', byte, value);
	model_write(c, byte, value);
}


static uint64_t
host_now(void *cookie)
{
	return ((struct chip *)cookie)->timeNs;
}


static void
host_delay(void *cookie, uint32_t us)
{
	((struct chip *)cookie)->timeNs += (uint64_t)us * 1000;
}


static void
host_log(void *cookie, int level, const char *line)
{
	static const char *names[] = { "E", "W", "I", "D" };
	struct chip *c = cookie;
	fprintf(c->log, "%s %llu.%06llu %s\n", names[level & 3],
		(unsigned long long)(c->timeNs / 1000000000ull),
		(unsigned long long)((c->timeNs / 1000) % 1000000), line);
	if (level <= R5_DISPLAY_LOG_WARN)
		fprintf(stderr, "%s %s\n", names[level & 3], line);
}


static int
host_gpu_alloc(void *cookie, uint64_t size, uint64_t alignment,
	uint64_t *gpuAddress, void **cpu)
{
	struct chip *c = cookie;
	if (alignment < 4096)
		alignment = 4096;
	c->nextVram = (c->nextVram + alignment - 1) & ~(alignment - 1);
	*gpuAddress = c->fbStart + c->nextVram;
	c->nextVram += size;
	*cpu = calloc(1, size);
	chip_log(c, "host: %llu bytes of VRAM at 0x%llx",
		(unsigned long long)size, (unsigned long long)*gpuAddress);
	return *cpu != NULL ? 0 : -ENOMEM;
}


static void
host_gpu_free(void *cookie, uint64_t gpuAddress, void *cpu)
{
	(void)cookie;
	(void)gpuAddress;
	free(cpu);
}


static size_t
read_file(const char *path, void *buffer, size_t size)
{
	FILE *f = fopen(path, "rb");
	if (f == NULL)
		return 0;
	size_t n = fread(buffer, 1, size, f);
	fclose(f);
	return n;
}


static int
host_firmware_load(void *cookie, const char *name, const void **data,
	size_t *size)
{
	struct chip *c = cookie;
	char path[1024];
	snprintf(path, sizeof(path), "%s/firmware/%s", c->dataDir, name);
	FILE *f = fopen(path, "rb");
	if (f == NULL)
		return -ENOENT;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *buffer = malloc(n);
	if (fread(buffer, 1, n, f) != (size_t)n) {
		fclose(f);
		free(buffer);
		return -EIO;
	}
	fclose(f);
	*data = buffer;
	*size = n;
	return 0;
}


static void
host_firmware_release(void *cookie, const void *data)
{
	(void)cookie;
	free((void *)data);
}


/* AtomBIOS: the master command table lists every table's offset; each
 * table starts with its size, format and content revision. */
static uint16_t
rom16(struct chip *c, size_t at)
{
	return at + 1 < c->vbiosSize ? c->vbios[at] | (c->vbios[at + 1] << 8) : 0;
}


static bool
host_bios_revision(void *cookie, int index, uint8_t *frev, uint8_t *crev)
{
	struct chip *c = cookie;
	uint16_t romHeader = rom16(c, 0x48);
	uint16_t master = rom16(c, romHeader + 0x1e);	/* masterhwfunction_offset */
	uint16_t table = rom16(c, master + 4 + 2 * index);
	if (master == 0 || table == 0)
		return false;
	*frev = c->vbios[table + 2];
	*crev = c->vbios[table + 3];
	return true;
}


static int
host_bios_execute(void *cookie, int index, uint32_t *params, int paramsSize)
{
	struct chip *c = cookie;
	uint8_t frev = 0, crev = 0;
	host_bios_revision(c, index, &frev, &crev);
	char hex[256] = "";
	for (int i = 0; i < paramsSize / 4 && i < 16; i++) {
		char word[12];
		snprintf(word, sizeof(word), "%08x ", params[i]);
		strcat(hex, word);
	}
	chip_log(c, "bios: table %d v%u.%u at %llu us: %s", index, frev, crev,
		(unsigned long long)(c->timeNs / 1000), hex);
	return 0;
}


static int
host_read_edid(void *cookie, uint32_t connector, uint32_t type,
	uint8_t *buffer, size_t size)
{
	struct chip *c = cookie;
	const uint8_t *edid = NULL;
	size_t n = 0;
	if (type == R5_DISPLAY_CONNECTOR_HDMI) {
		edid = c->edidHdmi;
		n = c->edidHdmiSize;
	} else if (type == R5_DISPLAY_CONNECTOR_EDP
		&& getenv("BOX_EDP_AUX_EDID") == NULL) {
		edid = c->edidEdp;
		n = c->edidEdpSize;
	}
	chip_log(c, "host: EDID for link %u (type %u): %zu bytes", connector, type,
		n);
	if (n == 0 || n > size)
		return -ENOENT;
	memcpy(buffer, edid, n);
	return (int)n;
}


/* The eDP panel's DPCD: the bytes Linux read (dpcd-edp.txt), writable.
 * Link training finds every lane done (0x202-0x204), as on the panel. */
static int
host_dp_aux(void *cookie, uint32_t connector, uint32_t flags, uint32_t address,
	uint8_t *data, uint32_t size)
{
	struct chip *c = cookie;
	if (flags & R5_DISPLAY_AUX_I2C) {
		/* The panel's EDID over I2C: segment pointer 0x30, offset 0x50 */
		if (flags & R5_DISPLAY_AUX_WRITE) {
			if (address == 0x30 && size >= 1)
				c->edidSegment = data[0];
			else if (address == 0x50 && size >= 1)
				c->edidOffset = data[0];
			else
				return -1;
			c->i2cAuxRequests++;
			return (int)size;
		}
		if (address != 0x50)
			return -1;
		size_t at = (size_t)c->edidSegment * 256 + c->edidOffset;
		if (at + size > c->edidEdpSize)
			return -1;
		memcpy(data, c->edidEdp + at, size);
		c->edidOffset = (uint8_t)(c->edidOffset + size);
		c->i2cAuxRequests++;
		if (!(flags & R5_DISPLAY_AUX_MOT))
			c->edidSegment = 0;
		return (int)size;
	}
	if (address + size > sizeof(c->dpcd))
		return -EINVAL;
	if (flags & R5_DISPLAY_AUX_WRITE) {
		memcpy(c->dpcd + address, data, size);
		c->dpcdWrites++;
		char hex[64] = "";
		for (uint32_t i = 0; i < size && i < 16; i++)
			snprintf(hex + i * 3, 4, "%02x ", data[i]);
		chip_log(c, "aux: link %u write 0x%05x: %s", connector, address, hex);
		return (int)size;
	}
	c->dpcd[0x202] = 0x77;
	c->dpcd[0x203] = 0x77;
	c->dpcd[0x204] = 0x81;
	memcpy(data, c->dpcd + address, size);
	return (int)size;
}


static void
load_dpcd(struct chip *c, const char *path)
{
	FILE *f = fopen(path, "r");
	if (f == NULL)
		return;
	unsigned int address, value, n = 0;
	while (fscanf(f, "%x %x", &address, &value) == 2) {
		if (address < sizeof(c->dpcd)) {
			c->dpcd[address] = (uint8_t)value;
			n++;
		}
	}
	fclose(f);
	chip_log(c, "chip: %u DPCD bytes from %s", n, path);
}


/* --- Setup -------------------------------------------------------------------- */

static void
load_state(struct chip *c, const char *path)
{
	FILE *f = fopen(path, "r");
	if (f == NULL) {
		fprintf(stderr, "no %s\n", path);
		exit(1);
	}
	char name[128];
	unsigned int byte, value;
	unsigned int count = 0;
	while (fscanf(f, "%127s %x %x", name, &byte, &value) == 3) {
		if (byte < BAR_SIZE && c->known[byte / 4] == 0) {
			c->value[byte / 4] = value;
			c->known[byte / 4] = 1;
			count++;
		}
	}
	fclose(f);
	chip_log(c, "chip: %u registers from %s", count, path);
}


static size_t
load_prefixed(struct chip *c, const char *prefix, uint8_t *buffer, size_t size)
{
	DIR *dir = opendir(c->dataDir);
	if (dir == NULL)
		return 0;
	struct dirent *entry;
	size_t n = 0;
	while ((entry = readdir(dir)) != NULL) {
		if (strncmp(entry->d_name, prefix, strlen(prefix)) == 0) {
			char path[1024];
			snprintf(path, sizeof(path), "%s/%s", c->dataDir, entry->d_name);
			n = read_file(path, buffer, size);
			chip_log(c, "chip: %s, %zu bytes", entry->d_name, n);
			break;
		}
	}
	closedir(dir);
	return n;
}


static void
write_state(struct chip *c, const char *path)
{
	FILE *f = fopen(path, "w");
	for (uint32_t i = 0; i < BAR_SIZE / 4; i++) {
		if (c->known[i] == 2)
			fprintf(f, "0x%05x 0x%08x\n", i * 4, c->value[i]);
	}
	fclose(f);
}


int
main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: %s <data dir> <out dir> [iommu|noiommu]\n",
			argv[0]);
		return 2;
	}
	struct chip *c = calloc(1, sizeof(*c));
	sChip = c;
	c->dataDir = argv[1];
	c->mode = argc > 3 ? argv[3] : "iommu";
	char path[1024];
	snprintf(path, sizeof(path), "%s/trace.txt", argv[2]);
	c->trace = fopen(path, "w");
	snprintf(path, sizeof(path), "%s/log.txt", argv[2]);
	c->log = fopen(path, "w");
	if (c->trace == NULL || c->log == NULL) {
		fprintf(stderr, "cannot write to %s\n", argv[2]);
		return 1;
	}
	c->timeNs = 70ull * 1000000000ull;	/* near the Linux trace's start */

	/* First what the firmware left before amdgpu wrote anything (the first
	 * read of each register in the Linux trace), then Linux's end state for
	 * the registers the trace never read. */
	snprintf(path, sizeof(path), "%s/linux-first-reads.txt", c->dataDir);
	load_state(c, path);
	snprintf(path, sizeof(path), "%s/linux-state-%s.txt", c->dataDir, c->mode);
	load_state(c, path);
	c->vbiosSize = load_prefixed(c, "vbios-", c->vbios, sizeof(c->vbios));
	c->edidHdmiSize = load_prefixed(c, "edid-hdmi-", c->edidHdmi,
		sizeof(c->edidHdmi));
	c->edidEdpSize = load_prefixed(c, "edid-edp-", c->edidEdp,
		sizeof(c->edidEdp));
	snprintf(path, sizeof(path), "%s/dpcd-edp.txt", c->dataDir);
	load_dpcd(c, path);

	/* The 5625U's memory as Linux saw it (dmesg, linux-state): VRAM
	 * 0xf400000000-0xf41fffffff at physical 0x810000000, GART
	 * 0-0x3fffffff with its table at 0x82fc00000, AGP off. */
	c->fbStart = 0xf400000000ull;
	c->nextVram = 0x1e000000;

	struct r5_display_host host = {0};
	host.size = sizeof(host);
	host.cookie = c;
	host.read32 = host_read32;
	host.write32 = host_write32;
	host.now_ns = host_now;
	host.delay_us = host_delay;
	host.log = host_log;
	host.gpu_alloc = host_gpu_alloc;
	host.gpu_free = host_gpu_free;
	host.firmware_load = host_firmware_load;
	host.firmware_release = host_firmware_release;
	host.bios_execute = host_bios_execute;
	host.bios_table_revision = host_bios_revision;
	host.read_edid = host_read_edid;
	host.dp_aux = host_dp_aux;

	struct r5_display_device device = {0};
	device.vendor = 0x1002;
	device.device = 0x15e7;
	device.subsystemVendor = 0x103c;
	device.subsystemDevice = 0x8a31;
	device.revision = 0xc2;
	device.internalRevision = 0xa1;	/* Green Sardine A0 (dal_asic_id.h) */
	device.videoBios = c->vbios;
	device.videoBiosSize = c->vbiosSize;
	device.fbStart = 0xf400000000ull;
	device.fbEnd = 0xf41fffffffull;
	device.fbPhysical = 0x810000000ull;
	device.gartStart = 0;
	device.gartEnd = 0x3fffffffull;
	device.gartPageTable = 0x82fc00001ull;
	device.agpStart = 0xffffff000000ull;
	device.agpEnd = 0;
	device.memoryWidth = 64;
	device.scanoutFromSystemMemory = strcmp(c->mode, "iommu") == 0
		|| getenv("BOX_VM") != NULL;

	if (getenv("BOX_NO_DMUB") != NULL) {
		/* As on R5 today: the PSP has not loaded the DMCUB code, so the
		 * VBIOS tables run in the host's interpreter. */
		host.firmware_load = NULL;
		host.firmware_release = NULL;
	}
	r5_display_register_engine(&r5_display_engine_amd);
	struct r5_display *display = r5_display_open(&host, &device);
	if (display == NULL) {
		fprintf(stderr, "open failed, see %s/log.txt\n", argv[2]);
		return 1;
	}
	printf("engine: %s\n", r5_display_engine_name(display));
	chip_log(c, "=== start");
	if (r5_display_start(display) != 0) {
		fprintf(stderr, "start failed\n");
		return 1;
	}

	int hdmi = -1, edp = -1;
	struct r5_display_connector_info info;
	chip_log(c, "=== detect");
	for (uint32_t i = 0; i < r5_display_connector_count(display); i++) {
		r5_display_detect(display, i, &info);
		printf("connector %u: type %u %s, EDID %u bytes\n", i, info.type,
			info.connected ? "connected" : "empty", info.edidSize);
		if (info.connected && info.type == R5_DISPLAY_CONNECTOR_HDMI)
			hdmi = (int)i;
		if (info.connected && info.type == R5_DISPLAY_CONNECTOR_EDP)
			edp = (int)i;
	}
	if (hdmi < 0 && edp < 0) {
		fprintf(stderr, "no screen found\n");
		return 1;
	}

	struct r5_display_output out[2];
	uint32_t count = 0;
	struct r5_display_mode mode;
	if (!r5_display_edid_preferred_mode(c->edidHdmi, c->edidHdmiSize, &mode)) {
		fprintf(stderr, "HDMI EDID has no preferred mode\n");
		return 1;
	}
	printf("HDMI mode %ux%u total %ux%u %u kHz vic %u\n", mode.hActive,
		mode.vActive, mode.hTotal, mode.vTotal, mode.pixelClockKHz,
		mode.hdmiVic);
	/* Linux's fbcon showed one 1920x1080 buffer at 0xf41f000000 on both
	 * screens; the box does the same so the two can be compared. */
	struct r5_display_buffer buffer = { 0xf41f000000ull, mode.hActive,
		mode.vActive, mode.hActive * 4, R5_DISPLAY_FORMAT_XRGB8888 };
	if (edp >= 0 && getenv("BOX_HDMI_ONLY") == NULL) {
		struct r5_display_mode panel;
		if (r5_display_edid_preferred_mode(c->edidEdp, c->edidEdpSize, &panel)) {
			out[count].connector = (uint32_t)edp;
			out[count].mode = panel;
			out[count].buffer = buffer;
			count++;
		}
	}
	/* BOX_PANEL_ONLY: as in the recording of a sleep in Linux */
	if (hdmi >= 0 && (count == 0 || getenv("BOX_PANEL_ONLY") == NULL)) {
		out[count].connector = (uint32_t)hdmi;
		out[count].mode = mode;
		out[count].buffer = buffer;
		count++;
	}

	chip_log(c, "=== commit");
	int status = r5_display_commit(display, out, count);
	printf("commit: %d\n", status);

	/*
	 * BOX_EXTENDED: the extended desktop as the radeon_hd accelerant does
	 * it (r5_display_core.cpp). After the boot commit (the same buffer on
	 * both screens) the HDMI screen gets a buffer of its own, in one commit
	 * that keeps the panel; then HDMI goes off again (unplug or
	 * multi_screen off). The state after the extended commit is
	 * state-extended.txt.
	 */
	if (status == 0 && getenv("BOX_EXTENDED") != NULL) {
		struct r5_display_mode modes[8];
		uint32_t n = r5_display_edid_modes(c->edidHdmi, c->edidHdmiSize,
			modes, 8);
		for (uint32_t i = 0; i < n; i++)
			printf("HDMI EDID mode %u: %ux%u total %ux%u %u kHz\n", i,
				modes[i].hActive, modes[i].vActive, modes[i].hTotal,
				modes[i].vTotal, modes[i].pixelClockKHz);
		for (uint32_t i = 0; i < r5_display_connector_count(display); i++)
			printf("connector %u: hpd %d\n", i, r5_display_hpd(display, i));

		uint32_t hdmiOut = count - 1;
		out[hdmiOut].buffer.gpuAddress = 0xf41e000000ull;
		uint32_t writesBefore = c->writes;
		chip_log(c, "=== extended commit (HDMI buffer 0x%llx)",
			(unsigned long long)out[hdmiOut].buffer.gpuAddress);
		status = r5_display_commit(display, out, count);
		printf("extended commit: %d, %u writes\n", status,
			c->writes - writesBefore);
		snprintf(path, sizeof(path), "%s/state-extended.txt", argv[2]);
		write_state(c, path);

		if (status == 0 && count > 1) {
			writesBefore = c->writes;
			chip_log(c, "=== HDMI off (panel only)");
			status = r5_display_commit(display, out, count - 1);
			printf("HDMI off commit: %d, %u writes\n", status,
				c->writes - writesBefore);
		}
	}
	/*
	 * BOX_DARK: only the screens off, and on again, as the radeon_hd
	 * accelerant does it for B_SET_DPMS_MODE. The engine runs on, so in between
	 * the chip keeps its registers and the engine finds the monitors.
	 */
	if (status == 0 && getenv("BOX_DARK") != NULL) {
		snprintf(path, sizeof(path), "%s/state-lit.txt", argv[2]);
		write_state(c, path);
		chip_log(c, "=== dark");
		status = r5_display_commit(display, NULL, 0);
		printf("dark: %d\n", status);
		struct r5_display_scanout where;
		if (r5_display_scanout_position(display, out[0].connector, &where) == 0
			|| r5_display_flip_pending(display, out[0].connector) >= 0) {
			fprintf(stderr, "a screen still answers in the dark\n");
			status = -1;
		}
		snprintf(path, sizeof(path), "%s/state-dark.txt", argv[2]);
		write_state(c, path);
		if (hdmi >= 0) {
			int hpd = r5_display_hpd(display, (uint32_t)hdmi);
			int found = r5_display_detect(display, (uint32_t)hdmi, &info);
			printf("HDMI in the dark: hpd %d, detect %d, %s\n", hpd, found,
				info.connected ? "connected" : "empty");
		}
		chip_log(c, "=== lit");
		int lit = r5_display_commit(display, out, count);
		printf("lit again: %d\n", lit);
		if (lit != 0)
			status = -1;
		snprintf(path, sizeof(path), "%s/state-lit-again.txt", argv[2]);
		write_state(c, path);
	}
	/*
	 * BOX_SLEEP: all screens off for a sleep and on again, as the radeon_hd
	 * accelerant does it. In between the registers get the values that Linux
	 * found after the same sleep (linux-wake-reads.txt, when it is there).
	 */
	if (status == 0 && getenv("BOX_SLEEP") != NULL) {
		chip_log(c, "=== screens off");
		status = r5_display_power(display, false);
		printf("screens off: %d\n", status);
		struct r5_display_scanout where;
		if (r5_display_scanout_position(display, out[0].connector, &where) == 0
			|| r5_display_flip_pending(display, out[0].connector) >= 0) {
			fprintf(stderr, "a screen still answers after power off\n");
			status = -1;
		}
		snprintf(path, sizeof(path), "%s/state-asleep.txt", argv[2]);
		write_state(c, path);
		snprintf(path, sizeof(path), "%s/linux-wake-reads.txt", c->dataDir);
		if (access(path, R_OK) == 0) {
			memset(c->known, 0, sizeof(c->known));
			load_state(c, path);
		}
		if (getenv("BOX_SLEEP_DEAD") != NULL)
			c->dead = true;
		chip_log(c, "=== screens on");
		int on = r5_display_power(display, true);
		printf("screens on: %d\n", on);
		if (c->dead) {
			/* a GPU that is gone reads as all ones; the call has to say so */
			c->dead = false;
			if (on == 0)
				status = -1;
			on = r5_display_power(display, true);
			printf("screens on, second time: %d\n", on);
		}
		if (getenv("BOX_SLEEP_SECOND") != NULL && count > 1) {
			/* a second screen that fails: twice all of them, then the first
			 * alone, and the second one again when it works */
			struct r5_display_mode good = out[count - 1].mode;
			out[count - 1].mode.pixelClockKHz = 9000000;
			for (int i = 0; i < 2; i++) {
				int both = r5_display_commit(display, out, count);
				printf("commit with a screen that fails: %d\n", both);
				if (both == 0)
					status = -1;
			}
			int alone = r5_display_commit(display, out, 1);
			printf("the first screen alone: %d\n", alone);
			if (alone != 0 || r5_display_scanout_position(display,
					out[0].connector, &where) != 0
				|| r5_display_flip_pending(display,
					out[count - 1].connector) >= 0) {
				status = -1;
			}
			snprintf(path, sizeof(path), "%s/state-alone.txt", argv[2]);
			write_state(c, path);
			out[count - 1].mode = good;
		}
		chip_log(c, "=== commit after the sleep");
		int again = r5_display_commit(display, out, count);
		printf("commit after the sleep: %d\n", again);
		if (on != 0 || again != 0)
			status = -1;
	}
	chip_log(c, "=== done: %u writes, %u reads, %u SMU messages", c->writes,
		c->reads, c->smuMessages);
	printf("%u writes, %u reads, %u SMU messages\n", c->writes, c->reads,
		c->smuMessages);

	snprintf(path, sizeof(path), "%s/state.txt", argv[2]);
	write_state(c, path);
	r5_display_close(display);
	fclose(c->trace);
	fclose(c->log);
	return status == 0 ? 0 : 1;
}

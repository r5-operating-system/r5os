/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The screen side of the made-up Comet Lake; a part of intel_card.c. It has a
 * built-in panel on port A, and nothing in the other sockets. What the driver asks
 * for is done at once: power, clocks, the cable. The beam is a thread that takes a
 * new picture at the end of a frame, as the card does, and looks whether every page
 * of the picture is there.
 *
 * What a real card and a real panel do with timing is not seen here: how long a
 * clock takes, how a cable is trained, and a picture that comes too late.
 */

#ifdef R5_I915_SCREEN

#define BIT(n)			(1u << (n))

#define PIPE_A_IRQ		0x44400		/* pipes B and C are 0x10 and 0x20 further */
#define PORT_IRQ		0x44440
#define MISC_IRQ		0x44460
#define UNIT_IRQ		0x444e0
#define BRIDGE_IRQ		0xc4000
#define REFRESH_IRQ		0x64838		/* of the panel that refreshes itself */
#define IRQ_AUX_A		BIT(0)
#define IRQ_GMBUS		BIT(23)
#define IRQ_FRAME		BIT(0)
#define IRQ_FLIP		BIT(3)

#define FUSE_STATUS		0x42000
#define PICTURE_MEMORY	0x45008
#define WELLS			0x45400		/* BIOS, driver, KVM, debug */
#define CLOCK_1			0x46010
#define CLOCK_2			0x46014
#define CLOCK_3			0x46040
#define CLOCK_4			0x46060
#define CLOCKS_LOCKED	0x6c060
#define SIZE_ALL_Y		0x6f00c		/* of the panel's own transcoder */
#define SCALER_CONTROL	0x68180		/* the first of pipe A */
#define SCALER_SIZE		0x68174
#define SCAN_LINE		0x70000
/* FBC and PSR, 1 and 2, of the built-in panel */
#define SMALLER_COPY	0x43208
#define PANEL_KEEPS_1	0x6f800
#define PANEL_KEEPS_2	0x6f900
#define FRAMES			0x70040
#define PANEL_PIPE		0x7f008
#define POINTER_CONTROL	0x70080
#define POINTER_ADDRESS	0x70084
#define POINTER_PLACE	0x70088
#define PLANE_CONTROL	0x70180
#define PLANE_ROW		0x70188
#define PLANE_SIZE		0x70190
#define PLANE_ADDRESS	0x7019c
#define PLANE_SHOWS		0x701ac
#define PORT_A			0x64000
#define PORT_STATUS		0x64044
#define AUX_A			0x64010
#define GMBUS_COMMAND	0xc5104
#define GMBUS_STATUS	0xc5108
#define PANEL_STATUS	0xc7200
#define PANEL_CONTROL	0xc7204
#define LIGHT_CONTROL	0xc8250		/* then a whole period, and how long it is on */
#define MEMORY_ROOM		0x14500c	/* of the computer: two channels */
#define MAILBOX_DATA	0x138128
#define MAILBOX_DATA_1	0x13812c

#define PANEL_WIDTH		1920
#define PANEL_HEIGHT	1200
#define FRAME_NS		16666667ull

/*	The page of the firmware for the driver (ACPI OpRegion). It has no list of the
	sockets, so i915 takes those that this card usually has. */
#define FIRMWARE_PAGE	0x7f000000u
#define FIRMWARE_SIZE	0x2000

/* what the beam shows; what was written waits for the end of the frame */
struct picture {
	uint32_t control, row, size, address;
};

static struct {
	struct picture shown;
	unsigned char said[0x800];	/* the panel's own registers (DPCD) */
	unsigned char edid[128];
	unsigned int edidPlace;
	unsigned long long start;
	unsigned int frames;
	bool isNew;
	pthread_t beam;
} sPanel;

static bool sPictureUncached;

/* it has both numbers of the light in one register, 16 bits each */
static bool sOldBridge;

static void (*sHook)(void* data);
static void* sHookData;
static bool sHookRuns, sLine, sMessage;


static unsigned long long
now_ns(void)
{
	struct timespec time;

	clock_gettime(CLOCK_MONOTONIC, &time);
	return time.tv_sec * 1000000000ull + time.tv_nsec;
}


static void
raise_screen(unsigned int bank, uint32_t bits)
{
	bits &= ~get(bank + 4);
	set(bank + 8, get(bank + 8) | bits);
	if (bits != 0)
		pthread_cond_broadcast(&sChanged);
}


static uint32_t
screen_level(void)
{
	static const unsigned int kBanks[][2] = {
		{ PIPE_A_IRQ, 16 }, { PIPE_A_IRQ + 0x10, 17 },
		{ PIPE_A_IRQ + 0x20, 18 }, { PORT_IRQ, 20 }, { MISC_IRQ, 22 },
		{ BRIDGE_IRQ, 23 }, { UNIT_IRQ, 30 } };
	uint32_t level = 0;
	unsigned int i;

	for (i = 0; i < sizeof(kBanks) / sizeof(kBanks[0]); i++) {
		if ((get(kBanks[i][0] + 8) & get(kBanks[i][0] + 12)) != 0)
			level |= BIT(kBanks[i][1]);
	}
	return level;
}


/* #pragma mark - the panel */


/* one size, 60 times a second */
static void
make_edid(unsigned char* edid)
{
	static const unsigned char kHeader[] = {
		0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
	const int blankX = 160, blankY = 35;
	const int clock = (PANEL_WIDTH + blankX) * (PANEL_HEIGHT + blankY) * 60
		/ 10000;
	unsigned char* timing = edid + 54;
	unsigned char sum = 0;
	int i;

	memset(edid, 0, 128);
	memcpy(edid, kHeader, sizeof(kHeader));
	edid[8] = 0x4a;
	edid[9] = 0x8b;
	edid[17] = 36;
	edid[18] = 1;
	edid[19] = 4;
	edid[20] = 0xa5;
	edid[24] = 0x02;
	for (i = 38; i < 54; i++)
		edid[i] = 1;
	timing[0] = clock & 0xff;
	timing[1] = clock >> 8;
	timing[2] = PANEL_WIDTH & 0xff;
	timing[3] = blankX;
	timing[4] = (PANEL_WIDTH >> 8) << 4;
	timing[5] = PANEL_HEIGHT & 0xff;
	timing[6] = blankY;
	timing[7] = (PANEL_HEIGHT >> 8) << 4;
	timing[8] = 48;
	timing[9] = 32;
	timing[10] = 3 << 4 | 6;
	timing[17] = 0x1a;
	for (i = 72; i < 126; i += 18)
		edid[i + 3] = 0x10;
	for (i = 0; i < 127; i++)
		sum += edid[i];
	edid[127] = -sum;
}


/* a message over the thin pair of wires to the panel */
static void
talk_to_panel(uint32_t control)
{
	unsigned char message[20], answer[20] = { 0 };
	const unsigned int size = control >> 20 & 0x1f;
	unsigned int address, count, i;
	unsigned int length = 1;

	/* on by itself, or only for these wires */
	if ((get(PANEL_CONTROL) & (BIT(0) | BIT(3))) == 0) {
		wrong("it talks to a panel without power", NULL, control);
		set(AUX_A, BIT(30) | BIT(28));
		raise_screen(PORT_IRQ, IRQ_AUX_A);
		return;
	}
	if ((get(WELLS + 4) & BIT(2 * 1)) == 0
			&& (get(WELLS + 4) & BIT(2 * 14)) == 0)
		wrong("it talks to the panel without the power for it", NULL, control);
	for (i = 0; i < 20; i++)
		message[i] = get(AUX_A + 4 + i / 4 * 4) >> (24 - i % 4 * 8);
	address = (message[0] & 0xf) << 16 | message[1] << 8 | message[2];
	count = size > 3 ? message[3] + 1u : 0;
	if (count > 16)
		wrong("a message to the panel that is too long", NULL, count);
	else if (message[0] >> 4 == 8) {
		for (i = 0; i < count && address + i < sizeof(sPanel.said); i++)
			sPanel.said[address + i] = message[4 + i];
	} else if (message[0] >> 4 == 9) {
		for (i = 0; i < count && address + i < sizeof(sPanel.said); i++)
			answer[1 + i] = sPanel.said[address + i];
		/* the lanes are good as soon as there is something on them */
		if (address <= 0x207 && address + count > 0x202
				&& (get(PORT_A) & BIT(31)) != 0) {
			static const unsigned char kGood[] = { 0x77, 0x77, 0x81, 0, 0, 0 };

			for (i = 0; i < count; i++) {
				if (address + i >= 0x202 && address + i < 0x208)
					answer[1 + i] = kGood[address + i - 0x202];
			}
		}
		length = 1 + count;
	} else if (address != 0x50)
		answer[0] = 0x40;		/* nobody has that number */
	else if ((message[0] >> 4 & 1) == 0) {
		if (count > 0)
			sPanel.edidPlace = message[4];
	} else {
		for (i = 0; i < count; i++)
			answer[1 + i] = sPanel.edid[sPanel.edidPlace++ % 128];
		length = 1 + count;
	}
	for (i = 0; i < 20; i += 4) {
		set(AUX_A + 4 + i, (uint32_t)answer[i] << 24 | answer[i + 1] << 16
			| answer[i + 2] << 8 | answer[i + 3]);
	}
	set(AUX_A, (control & 0x3ff) | BIT(30) | length << 20);
	raise_screen(PORT_IRQ, IRQ_AUX_A);
}


static void*
firmware_page(void)
{
	unsigned char* page = calloc(1, FIRMWARE_SIZE);

	if (page == NULL)
		abort();
	memcpy(page, "IntelGraphicsMem", 16);
	page[16] = FIRMWARE_SIZE / 1024;
	page[22] = 1;					/* version 2.1 */
	page[23] = 2;
	page[88] = BIT(0) | BIT(2);		/* what it has: ACPI and the light */
	return page;
}


/* #pragma mark - registers */


static bool
screen_written(unsigned int offset, uint32_t value)
{
	unsigned int i;

	/* interrupts that were seen */
	if ((offset >= PIPE_A_IRQ && offset < UNIT_IRQ + 0x10 && offset % 0x10 == 8)
			|| offset == BRIDGE_IRQ + 8 || offset == REFRESH_IRQ) {
		set(offset, get(offset) & ~value);
		return true;
	}
	switch (offset) {
		case SMALLER_COPY:
		case PANEL_KEEPS_1:
		case PANEL_KEEPS_2:
			if ((value & BIT(31)) != 0)
				wrong("the screen would not see what is drawn", NULL, offset);
			return false;
		case WELLS:
		case WELLS + 4:
		case WELLS + 8:
		case WELLS + 12:
		{
			uint32_t asked = 0;

			set(offset, value & 0xaaaaaaaa);
			for (i = 0; i < 4; i++)
				asked |= get(WELLS + i * 4) & 0xaaaaaaaa;
			for (i = 0; i < 4; i++) {
				set(WELLS + i * 4, (get(WELLS + i * 4) & 0xaaaaaaaa)
					| asked >> 1);
			}
			return true;
		}
		case PICTURE_MEMORY:
		case CLOCK_1:
		case CLOCK_2:
		case CLOCK_3:
		case CLOCK_4:
		case PANEL_PIPE:
		case SCAN_LINE + 8:
		case SCAN_LINE + 0x1008:
		case SCAN_LINE + 0x2008:
			/* what it asks for in bit 31, bit 30 says is there */
			set(offset, (value & ~BIT(30)) | (value >> 1 & BIT(30)));
			set(CLOCKS_LOCKED, get(CLOCK_1) >> 31 | get(CLOCK_2) >> 31 << 8
				| get(CLOCK_3) >> 31 << 16 | get(CLOCK_4) >> 31 << 24);
			if (offset == PANEL_PIPE && (value & BIT(31)) != 0
					&& (get(PANEL_STATUS) & BIT(31)) == 0)
				wrong("a picture for a panel that is off", NULL, value);
			return true;
		case PORT_A:
		case PORT_A + 0x100:
		case PORT_A + 0x200:
		case PORT_A + 0x300:
		case PORT_A + 0x400:
			/* bit 7: nothing goes out */
			set(offset, (value & ~BIT(7)) | (~value >> 24 & BIT(7)));
			return true;
		case AUX_A:
			if ((value & BIT(31)) != 0)
				talk_to_panel(value);
			else
				set(offset, value & ~(BIT(30) | BIT(28) | BIT(25)));
			return true;
		case GMBUS_COMMAND:
			set(offset, value);
			if ((value & BIT(31)) != 0)
				set(GMBUS_STATUS, 0);
			else if ((value & BIT(30)) != 0 && (value >> 25 & 7) != 0) {
				/* nothing is plugged in, so nobody answers */
				set(GMBUS_STATUS, BIT(10));
				raise_screen(BRIDGE_IRQ, IRQ_GMBUS);
			}
			return true;
		case PANEL_CONTROL:
			set(offset, value);
			set(PANEL_STATUS, (value & BIT(0)) != 0 ? BIT(31) | 8 : 0);
			return true;
		case MAILBOX:
			if ((value & MAILBOX_READY) != 0 && (value & 0xff) == 6) {
				/* how long memory takes, in microseconds: 8 levels */
				const bool second = get(MAILBOX_DATA) != 0;

				set(MAILBOX_DATA, second ? 0x64635855 : 0x140a0502);
			} else if ((value & MAILBOX_READY) != 0 && (value & 0xff) == 0x21)
				set(MAILBOX_DATA, 1);	/* memory keeps its speed */
			return false;
		case PLANE_ADDRESS:
			set(offset, value);
			sPanel.isNew = true;
			return true;
	}
	return false;
}


static bool
screen_read(unsigned int offset, uint32_t* _value)
{
	const unsigned long long time = now_ns() - sPanel.start;

	if (offset == FRAMES)
		*_value = sPanel.frames;
	else if (offset == SCAN_LINE) {
		if ((get(PANEL_PIPE) & BIT(31)) == 0)
			*_value = 0;
		else
			*_value = time % FRAME_NS * ((get(SIZE_ALL_Y) >> 16) + 1) / FRAME_NS;
	} else
		return false;
	return true;
}


/* #pragma mark - the beam */


/*	A program uses this place through its own table. With both bits for the caches off
	the card keeps what is written there. */
static void
check_caches(const struct engine* engine, uint64_t entry, uint64_t physical)
{
	const struct picture* shown = &sPanel.shown;
	unsigned long long place;

	if (!sPictureUncached || (entry & 0x18) != 0
			|| (shown->control & BIT(31)) == 0)
		return;
	for (place = 0; place < (unsigned long long)shown->row
			* ((shown->size >> 16) + 1); place += PAGE) {
		const uint64_t of = __atomic_load_n((uint64_t*)(sRegisters + TABLE
			+ (shown->address + place) / PAGE * 8), __ATOMIC_ACQUIRE);

		if ((of & ADDRESS_BITS) / PAGE == physical / PAGE)
			wrong("the picture on the screen stays in the caches", engine, entry);
	}
}


static void
end_of_frame(void)
{
	struct picture* shown = &sPanel.shown;
	const uint32_t enabled = get(PANEL_PIPE) & BIT(31);
	unsigned long long place, end;

	if (enabled == 0) {
		memset(shown, 0, sizeof(*shown));
		sPanel.isNew = false;
		return;
	}
	sPanel.frames++;
	if (sPanel.isNew) {
		shown->control = get(PLANE_CONTROL);
		shown->row = (get(PLANE_ROW) & 0xfff) * 64;
		shown->size = get(PLANE_SIZE);
		shown->address = get(PLANE_ADDRESS) & ~0xfffu;
		set(PLANE_SHOWS, shown->address);
	}
	if ((shown->control & BIT(31)) != 0) {
		end = shown->address
			+ (unsigned long long)shown->row * ((shown->size >> 16) + 1);
		for (place = shown->address; place < end; place += PAGE) {
			if (own_place(NULL, place) == NULL)
				break;
		}
	}
	raise_screen(PIPE_A_IRQ, IRQ_FRAME | (sPanel.isNew ? IRQ_FLIP : 0));
	sPanel.isNew = false;
}


static void*
beam_main(void* unused)
{
	unsigned long long seen = 0;

	pthread_mutex_lock(&sLock);
	while (!sQuit) {
		const unsigned long long time = now_ns() - sPanel.start;
		struct timespec wait = { 0, 0 };

		if (time / FRAME_NS != seen) {
			seen = time / FRAME_NS;
			end_of_frame();
		}
		wait.tv_nsec = FRAME_NS - time % FRAME_NS + 1000;
		pthread_mutex_unlock(&sLock);
		nanosleep(&wait, NULL);
		pthread_mutex_lock(&sLock);
	}
	pthread_mutex_unlock(&sLock);
	return NULL;
}


/*	The card sends a message each time that its line goes up. The driver lets it go
	down and up faster than a thread sees, so every write of a register looks. */
static void
screen_line(uint32_t level)
{
	const bool line = level != 0 && (get(MASTER_IRQ) & MASTER_ENABLE) != 0;

	if (line && !sLine)
		sMessage = true;
	sLine = line;
}


static bool
screen_interrupt(uint32_t level)
{
	screen_line(level);
	if (!sMessage || sHook == NULL)
		return false;
	sMessage = false;
	sCounts.interrupts++;
	sHookRuns = true;
	pthread_mutex_unlock(&sLock);
	gHostInterrupt = 1;
	sHook(sHookData);
	gHostInterrupt = 0;
	pthread_mutex_lock(&sLock);
	sHookRuns = false;
	pthread_cond_broadcast(&sChanged);
	return true;
}


/* what the registers have after a start; also after a sleep without power */
static void
screen_first_values(void)
{
	static const unsigned int kBanks[] = { PIPE_A_IRQ, PIPE_A_IRQ + 0x10,
		PIPE_A_IRQ + 0x20, PORT_IRQ, MISC_IRQ, UNIT_IRQ, BRIDGE_IRQ };
	unsigned int i;

	sLine = sMessage = false;
	for (i = 0; i < sizeof(kBanks) / sizeof(kBanks[0]); i++)
		set(kBanks[i] + 4, ~0u);
	set(FUSE_STATUS, BIT(31) | BIT(27) | BIT(26) | BIT(25));
	/* a panel is there, and it may have four lanes; nothing goes out */
	set(PORT_A, BIT(7) | BIT(4) | BIT(0));
	for (i = 1; i < 5; i++)
		set(PORT_A + i * 0x100, BIT(7));
	for (i = 0; i < 5; i++)
		set(PORT_STATUS + i * 0x100, BIT(25));
	/* the bridge drives nothing on the two pins of each socket */
	for (i = 0; i < 4; i++)
		set(0xc5010 + i * 4, BIT(12) | BIT(4));
	/* 8 GB in each channel */
	set(MEMORY_ROOM, 0x00000008);
	set(MEMORY_ROOM + 4, 0x00000008);
}


static void
screen_plug(void)
{
	memset(&sPanel, 0, sizeof(sPanel));
	make_edid(sPanel.edid);
	/* version 1.2, two lanes of 2.7 GHz */
	sPanel.said[0x000] = 0x12;
	sPanel.said[0x001] = 0x0a;
	sPanel.said[0x002] = 0x82;
	sPanel.said[0x003] = 0x01;
	sPanel.said[0x006] = 0x01;
	sPanel.said[0x200] = 0x01;
	sPanel.start = now_ns();
	sHook = NULL;
	sOldBridge = false;
	screen_first_values();
	/* the light as the firmware leaves it, at 60%: i915 goes on with that */
	set(LIGHT_CONTROL + 4, 96000);
	set(LIGHT_CONTROL + 8, 57600);
	pthread_create(&sPanel.beam, NULL, beam_main, NULL);
}


static void
screen_unplug(void)
{
	pthread_join(sPanel.beam, NULL);
	if (sHook != NULL)
		host_fail("the driver kept the interrupt");
	if ((get(PANEL_PIPE) & BIT(31)) != 0 || (get(PORT_A) & BIT(31)) != 0)
		wrong("the driver left the screen on", NULL, get(PANEL_PIPE));
}


static void
screen_away(void)
{
	if ((get(PANEL_PIPE) & BIT(31)) != 0 || (get(PORT_A) & BIT(31)) != 0
			|| (get(PLANE_CONTROL) & BIT(31)) != 0)
		wrong("it goes to sleep with a picture", NULL, get(PANEL_PIPE));
	if ((get(PANEL_STATUS) & BIT(31)) != 0
			|| (get(LIGHT_CONTROL) & BIT(31)) != 0)
		wrong("it goes to sleep with the panel on", NULL, get(PANEL_STATUS));
	if (screen_level() != 0)
		wrong("it goes to sleep with interrupts of the screen", NULL,
			screen_level());
}


/* #pragma mark - for the test */


/* Skylake and Kaby Lake have an older bridge than the other cards. */
static void
screen_set_device(unsigned short device)
{
	sOldBridge = (device & 0xff00) == 0x1900 || (device & 0xff00) == 0x5900;
	if (sOldBridge) {
		*(uint16_t*)&sConfig[CHIPSET][0x02] = 0x9d48;
		set(LIGHT_CONTROL + 4, 1000 << 16 | 600);
	}
}


/* what the beam shows there, or 0xdead0000 and why when there is no picture */
unsigned int
intel_card_pixel(unsigned int x, unsigned int y)
{
	const struct picture* shown = &sPanel.shown;
	unsigned int value = 0xdead0000;
	const char* place;

	pthread_mutex_lock(&sLock);
	if ((get(PANEL_PIPE) & BIT(31)) == 0)
		value |= 1;
	else if ((shown->control & BIT(31)) == 0)
		value |= 2;
	else if ((shown->control >> 10 & 7) != 0 || (shown->control >> 24 & 7) != 4)
		value |= 3;			/* in blocks, or not 32 bits */
	else if (x > (shown->size & 0xffff) || y > shown->size >> 16)
		value |= 4;
	else {
		place = own_place(NULL, shown->address
			+ (unsigned long long)y * shown->row + x * 4);
		if (place != NULL)
			value = *(const volatile unsigned int*)place;
	}
	pthread_mutex_unlock(&sLock);
	return value;
}


unsigned int
intel_card_pointer(int* _x, int* _y, int* _side)
{
	const char* first = NULL;
	unsigned int value = 0;
	uint32_t control, place;

	pthread_mutex_lock(&sLock);
	control = get(POINTER_CONTROL);
	place = get(POINTER_PLACE);
	*_side = (control & 0x27) == 0x27 ? 64 : (control & 0x27) == 0x22 ? 128
		: (control & 0x27) == 0x23 ? 256 : 0;
	*_x = (int)(place & 0x7fff) * ((place & BIT(15)) != 0 ? -1 : 1);
	*_y = (int)(place >> 16 & 0x7fff) * ((place & BIT(31)) != 0 ? -1 : 1);
	if (*_side != 0)
		first = own_place(NULL, get(POINTER_ADDRESS) & ~0xfffu);
	if (first != NULL)
		value = *(const volatile unsigned int*)first;
	pthread_mutex_unlock(&sLock);
	return value;
}


unsigned int
intel_card_scales(void)
{
	unsigned int size;

	pthread_mutex_lock(&sLock);
	size = (get(SCALER_CONTROL) & BIT(31)) != 0 ? get(SCALER_SIZE) : 0;
	pthread_mutex_unlock(&sLock);
	return size;
}


void
intel_card_picture_uncached(int checks)
{
	pthread_mutex_lock(&sLock);
	sPictureUncached = checks != 0;
	pthread_mutex_unlock(&sLock);
}


/* whether the panel has power, and how bright its light is, in 1/1000 */
int
intel_card_panel(int* _light)
{
	int isOn;
	uint32_t whole, on;

	pthread_mutex_lock(&sLock);
	isOn = (get(PANEL_STATUS) & BIT(31)) != 0;
	whole = get(LIGHT_CONTROL + 4);
	on = get(LIGHT_CONTROL + 8);
	if (sOldBridge) {
		on = whole & 0xffff;
		whole >>= 16;
	}
	*_light = (get(LIGHT_CONTROL) & BIT(31)) == 0 || whole == 0
			|| (get(PANEL_CONTROL) & BIT(2)) == 0
		? 0 : (int)(on * 1000ull / whole);
	pthread_mutex_unlock(&sLock);
	return isOn;
}

#endif	/* R5_I915_SCREEN */
